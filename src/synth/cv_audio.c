/* The synth on CV 5, as audio: mono, about 12 kHz, 12-bit.

   CV 5-8 come from an MCP4728 DAC on I2C2 at 400 kHz. The SDK's CV driver
   writes all four channels per transfer when something changes, about 200 us
   each. Here one channel (A, which is CV 5) is written per transfer instead,
   a "fast write" of two bytes, about 70 us, started by TIM8 at 12 kHz: the
   48 kHz frames are low-passed at 5 kHz and every fourth one is sent.

   The SDK owns the I2C2 interrupt handlers, so while this runs the vector
   table is copied to RAM and I2C2's entries point here; stopping puts them
   back. Meanwhile CV 5-8 must not be set through cv.h (output.c skips them):
   that would start an SDK transfer on the same bus. */
#include "cv_audio.h"

#include <string.h>

#include "board.h"

#define SAMPLE_HZ     12000u
#define FRAMES_PER    4u        /* 48 kHz frames per sample */
#define ZERO_CODE     2559      /* 0 V: the codes run from 4095 at -3 V to 0 at +5 V */
#define CODES_PER_V   512       /* about 4095 / 8 V */
#define SWING_V       2         /* full scale is +-2 V */
#define I2C_PRIORITY  4         /* bytes go every 22 us: answer promptly */
#define VECTORS       (16 + 82) /* the core's, then the STM32F405's interrupts */

typedef void (*vector_t)(void);

static vector_t ram_vectors[128] __attribute__((aligned(512)));
static uint32_t flash_vtor;
static bool running;
static uint8_t address;          /* 8-bit form */
static uint32_t (*take)(void);   /* the next 48 kHz frame, 0 when none */

static volatile uint8_t state;   /* 0 idle, 1 start sent, 2 first byte loaded, 3 second loaded */
static uint8_t bytes[2];
static volatile uint32_t errors, skipped;

/* --- the I2C2 transfer, one sample --------------------------------------- */

static void cv_i2c_ev(void)
{
    uint32_t sr1 = I2C2->SR1;
    if (sr1 & I2C_SR1_SB) {
        I2C2->DR = address;                       /* reading SR1 then writing DR clears SB */
        state = 1;
    } else if (sr1 & I2C_SR1_ADDR) {
        (void)I2C2->SR2;                          /* reading SR1 then SR2 clears ADDR */
        I2C2->DR = bytes[0];
        I2C2->DR = bytes[1];                      /* the data register is double-buffered */
        state = 3;
        I2C2->CR2 &= ~I2C_CR2_ITBUFEN;            /* only BTF from here */
    } else if ((sr1 & I2C_SR1_BTF) && state == 3) {
        I2C2->CR1 |= I2C_CR1_STOP;
        (void)I2C2->DR;
        state = 0;
    } else if ((sr1 & I2C_SR1_TXE) && state == 3) {
        I2C2->CR2 &= ~I2C_CR2_ITBUFEN;
    }
}

static void cv_i2c_er(void)
{
    I2C2->SR1 &= ~(I2C_SR1_AF | I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_OVR);
    I2C2->CR1 |= I2C_CR1_STOP;
    state = 0;
    ++errors;
}

/* The anti-alias filter before 12 kHz: a 4th-order Butterworth low-pass at
   5 kHz, two biquads at 48 kHz. Without it, everything above 6 kHz folds back
   down as grit. */
typedef struct { float b0, b1, b2, a1, a2; } biquad_t;
static const biquad_t lp[2] = {
    { 0.066130223f, 0.132260446f, 0.066130223f, -1.015542825f, 0.280063717f },
    { 0.083800842f, 0.167601684f, 0.083800842f, -1.286905447f, 0.622108815f },
};
static float z1[2], z2[2];

static float lowpass(float x)
{
    for (int i = 0; i < 2; ++i) {   /* transposed direct form II */
        float y = lp[i].b0 * x + z1[i];
        z1[i] = lp[i].b1 * x - lp[i].a1 * y + z2[i];
        z2[i] = lp[i].b2 * x - lp[i].a2 * y;
        x = y;
    }
    return x;
}

/* 12 kHz: the next sample, sent if the last transfer is done. */
static void cv_sample(void)
{
    TIM8->SR = ~TIM_SR_UIF;
    float y = 0.0f;
    for (uint32_t i = 0; i < FRAMES_PER; ++i) {
        uint32_t f = take();
        y = lowpass(0.5f * (float)((int16_t)(f & 0xFFFF) + (int16_t)(f >> 16)));   /* mono */
    }
    int32_t s = (int32_t)y;   /* every fourth filtered frame: 12 kHz */
    int32_t code = ZERO_CODE - s * (CODES_PER_V * SWING_V) / 32768;   /* codes fall as volts rise */
    if (code < 0) code = 0;
    if (code > 4095) code = 4095;
    if (state != 0) { ++skipped; return; }
    bytes[0] = (uint8_t)((code >> 8) & 0x0F);     /* fast write, channel A: power on, upper 4 bits */
    bytes[1] = (uint8_t)code;
    state = 1;
    I2C2->CR2 |= I2C_CR2_ITEVTEN | I2C_CR2_ITBUFEN | I2C_CR2_ITERREN;
    I2C2->CR1 |= I2C_CR1_START;
}

/* --- taking over the bus, and giving it back ----------------------------- */

static bool wait_idle(void)
{
    for (int i = 0; i < 100000; ++i)
        if (!(I2C2->SR2 & I2C_SR2_BUSY)) return true;
    return false;
}

/* A blocking address probe, before the interrupts are ours. */
static bool probe(uint8_t addr)
{
    I2C2->CR1 |= I2C_CR1_START;
    for (int i = 0; i < 20000 && !(I2C2->SR1 & I2C_SR1_SB); ++i) {}
    I2C2->DR = addr;
    bool ack = false;
    for (int i = 0; i < 20000; ++i) {
        uint32_t sr1 = I2C2->SR1;
        if (sr1 & I2C_SR1_ADDR) { (void)I2C2->SR2; ack = true; break; }
        if (sr1 & I2C_SR1_AF) { I2C2->SR1 &= ~I2C_SR1_AF; break; }
    }
    I2C2->CR1 |= I2C_CR1_STOP;
    wait_idle();
    return ack;
}

bool cv_audio_start(uint32_t (*next_frame)(void))
{
    if (running) return true;
    take = next_frame;

    /* Let any SDK transfer finish, then keep the SDK's handlers out. */
    if (!wait_idle()) return false;
    HAL_NVIC_DisableIRQ(I2C2_EV_IRQn);
    HAL_NVIC_DisableIRQ(I2C2_ER_IRQn);
    I2C2->CR2 &= ~(I2C_CR2_ITEVTEN | I2C_CR2_ITBUFEN | I2C_CR2_ITERREN);

    address = 0;
    for (uint8_t a = 0x60; a <= 0x67 && !address; ++a)
        if (probe((uint8_t)(a << 1))) address = (uint8_t)(a << 1);
    if (!address) {
        HAL_NVIC_EnableIRQ(I2C2_EV_IRQn);
        HAL_NVIC_EnableIRQ(I2C2_ER_IRQn);
        return false;
    }

    flash_vtor = SCB->VTOR;
    memcpy(ram_vectors, (const void *)flash_vtor, VECTORS * sizeof(vector_t));
    ram_vectors[16 + I2C2_EV_IRQn] = cv_i2c_ev;
    ram_vectors[16 + I2C2_ER_IRQn] = cv_i2c_er;
    ram_vectors[16 + TIM8_UP_TIM13_IRQn] = cv_sample;
    __disable_irq();
    SCB->VTOR = (uint32_t)ram_vectors;
    __DSB();
    __enable_irq();

    state = 0;
    HAL_NVIC_SetPriority(I2C2_EV_IRQn, I2C_PRIORITY, 0);
    HAL_NVIC_SetPriority(I2C2_ER_IRQn, I2C_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(I2C2_EV_IRQn);
    HAL_NVIC_EnableIRQ(I2C2_ER_IRQn);

    __HAL_RCC_TIM8_CLK_ENABLE();
    TIM8->CR1 = 0;
    TIM8->PSC = 0;
    TIM8->ARR = HAL_RCC_GetPCLK2Freq() * 2 / SAMPLE_HZ - 1;   /* APB2 timers run at 168 MHz */
    TIM8->EGR = TIM_EGR_UG;
    TIM8->SR = ~TIM_SR_UIF;
    TIM8->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM8_UP_TIM13_IRQn, I2C_PRIORITY + 1, 0);
    HAL_NVIC_EnableIRQ(TIM8_UP_TIM13_IRQn);
    TIM8->CR1 = TIM_CR1_CEN;
    running = true;
    return true;
}

void cv_audio_stop(void)
{
    if (!running) return;
    TIM8->CR1 = 0;
    HAL_NVIC_DisableIRQ(TIM8_UP_TIM13_IRQn);
    for (int i = 0; i < 100000 && state != 0; ++i) {}
    HAL_NVIC_DisableIRQ(I2C2_EV_IRQn);
    HAL_NVIC_DisableIRQ(I2C2_ER_IRQn);
    I2C2->CR2 &= ~(I2C_CR2_ITEVTEN | I2C_CR2_ITBUFEN | I2C_CR2_ITERREN);
    wait_idle();

    __disable_irq();
    SCB->VTOR = flash_vtor;
    __DSB();
    __enable_irq();

    /* The SDK's handlers again; it switches its own interrupt sources on per transfer. */
    HAL_NVIC_SetPriority(I2C2_EV_IRQn, 8, 0);
    HAL_NVIC_SetPriority(I2C2_ER_IRQn, 8, 0);
    HAL_NVIC_EnableIRQ(I2C2_EV_IRQn);
    HAL_NVIC_EnableIRQ(I2C2_ER_IRQn);
    running = false;
}

bool cv_audio_running(void) { return running; }
uint32_t cv_audio_errors(void) { return errors; }
uint32_t cv_audio_skipped(void) { return skipped; }
