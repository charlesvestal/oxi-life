/* The synth on CV 5, as audio: mono, 12 to 24 kHz, 12-bit, dithered.

   CV 5-8 come from an MCP4728 DAC on I2C2 at 400 kHz. The SDK's CV driver
   writes all four channels per transfer when something changes, about 200 us
   each. Here one channel (A, which is CV 5) is written per transfer instead,
   a "fast write" of two bytes, about 70 us at 400 kHz, started by TIM8: the
   48 kHz frames are low-passed and every n-th one is sent (see the tiers).

   The SDK owns the I2C2 interrupt handlers, so while this runs the vector
   table is copied to RAM and I2C2's entries point here; stopping puts them
   back. Meanwhile CV 5-8 must not be set through cv.h (output.c skips them):
   that would start an SDK transfer on the same bus. */
#include "cv_audio.h"

#include <string.h>

#include "board.h"

/* Speed tiers: 400 kHz I2C (the DAC's rating) at 12 kHz, or 1 MHz (the GD32's
   Fast-mode Plus; beyond the DAC's rating) at 24 or 16 kHz. cv_tier_request
   picks one; it is a plain variable so it can be changed over the debug link
   while listening. */
typedef struct {
    uint16_t ccr;          /* I2C clock divider (duty 2:1: one SCL period is 3 x ccr PCLK1 cycles) */
    uint8_t trise;
    bool fmp;              /* GD32 Fast-mode Plus */
    uint8_t frames;        /* 48 kHz frames per sample */
} tier_t;
static const tier_t tiers[3] = {
    { 35, 13, false, 4 },  /* 400 kHz, 12 kHz */
    { 14, 13, true, 2 },   /* 1 MHz, 24 kHz */
    { 14, 13, true, 3 },   /* 1 MHz, 16 kHz */
};
volatile uint8_t cv_tier_request = 1;
static uint8_t tier;
/* The DAC's whole range, -3 V to +5 V (codes 4095 to 0), centred at +1 V:
   full scale is +-4 V, all 12 bits. A line input blocks the offset. */
#define CENTRE_CODE   2047.5f
#define CODES_PER_FS  2048.0f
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
static const biquad_t lps[3][2] = {
    { { 0.066130223f, 0.132260446f, 0.066130223f, -1.015542825f, 0.280063717f }, { 0.083800842f, 0.167601684f, 0.083800842f, -1.286905447f, 0.622108815f } },   /* 5 kHz */
    { { 0.195831037f, 0.391662073f, 0.195831037f, -0.273535371f, 0.056859517f }, { 0.270574347f, 0.541148695f, 0.270574347f, -0.377936285f, 0.460233675f } },   /* 10 kHz */
    { { 0.105407638f, 0.210815275f, 0.105407638f, -0.747743155f, 0.169373706f }, { 0.139296316f, 0.278592632f, 0.139296316f, -0.988143450f, 0.545328714f } },   /* 6.7 kHz */
};
static const biquad_t *lp = lps[0];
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

#define I2C2_FMPCFG (*(volatile uint32_t *)(I2C2_BASE + 0x90))   /* GD32F4 only: bit 0 enables Fast-mode Plus */

/* Between transfers: the bus speed, sample rate and filter of a tier. */
static void set_tier(uint8_t t)
{
    if (t > 2) t = 0;
    const tier_t *c = &tiers[t];
    I2C2->CR1 &= ~I2C_CR1_PE;
    I2C2->CCR = I2C_CCR_FS | c->ccr;
    I2C2->TRISE = c->trise;
    I2C2_FMPCFG = c->fmp ? 1u : 0u;
    I2C2->CR1 |= I2C_CR1_PE;
    TIM8->ARR = HAL_RCC_GetPCLK2Freq() * 2 / (48000u / c->frames) - 1;   /* APB2 timers run at 168 MHz */
    lp = lps[t];
    tier = t;
}

/* Every sample: the next one, sent if the last transfer is done. */
static void cv_sample(void)
{
    TIM8->SR = ~TIM_SR_UIF;
    if (cv_tier_request != tier && state == 0) set_tier(cv_tier_request);
    float y = 0.0f;
    for (uint32_t i = 0; i < tiers[tier].frames; ++i) {
        uint32_t f = take();
        y = lowpass(0.5f * (float)((int16_t)(f & 0xFFFF) + (int16_t)(f >> 16)));   /* mono */
    }
    /* every n-th filtered frame, with triangular dither of +-1 step: rounding
       to 12 bits then leaves a faint even hiss instead of grain that follows
       the music. Codes fall as volts rise. */
    static uint32_t rng = 0x12345678u;
    rng = rng * 1664525u + 1013904223u;
    float d1 = (float)(rng >> 8) * (1.0f / 16777216.0f);
    rng = rng * 1664525u + 1013904223u;
    float d2 = (float)(rng >> 8) * (1.0f / 16777216.0f);
    int32_t code = (int32_t)(CENTRE_CODE - y * (CODES_PER_FS / 32768.0f) + (d1 - d2));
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
    set_tier(cv_tier_request);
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
    /* back to the SDK's 400 kHz */
    I2C2->CR1 &= ~I2C_CR1_PE;
    I2C2->CCR = I2C_CCR_FS | tiers[0].ccr;
    I2C2->TRISE = tiers[0].trise;
    I2C2_FMPCFG = 0;
    I2C2->CR1 |= I2C_CR1_PE;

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
