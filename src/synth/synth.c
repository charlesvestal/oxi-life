#include "synth.h"

#include "board.h"
#include "pk.h"
#include "system.h"
#include "usb_audio.h"

#define OUT_RATE      48000u
#define RING_FRAMES   512u    /* power of two; 10.7 ms */
#define TARGET_FRAMES 192u    /* the render keeps 4 ms ready */
#define EVENTS        256u    /* power of two */
#define RENDER_PRIORITY 9

/* 31250 / 48000 as a Q32 step through the engine's samples */
#define STEP_Q32 2796202667u

/* the engine's synced divisions (32nds of a bar) for each, by index */
static const uint8_t echo_division_index[SYNTH_ECHO_TIMES] = { 1, 2, 3, 5, 6, 8, 9, 12 };

/* --- events: main loop to the render interrupt, one writer each side ---- */

enum { EV_ON, EV_OFF, EV_PANIC, EV_SOUND, EV_KNOB, EV_LEVEL, EV_FX };

typedef struct {
    uint8_t type, timbre, a;
    int8_t b;
} event_t;

static event_t events[EVENTS];
static volatile uint32_t ev_head, ev_tail;
static volatile int bpm_now = 120;

static void post(uint8_t type, int timbre, int a, int b)
{
    uint32_t head = ev_head;
    if (head - ev_tail >= EVENTS) return;   /* full: 256 events in a millisecond does not happen */
    events[head & (EVENTS - 1)] = (event_t){ type, (uint8_t)timbre, (uint8_t)a, (int8_t)b };
    __atomic_thread_fence(__ATOMIC_RELEASE);
    ev_head = head + 1;
}

void synth_note_on(int t, int note, int vel) { post(EV_ON, t, note, vel > 127 ? 127 : vel); }
void synth_note_off(int t, int note) { post(EV_OFF, t, note, 0); }
void synth_panic(void) { post(EV_PANIC, 0, 0, 0); }
void synth_load_sound(int t, int sound) { post(EV_SOUND, t, sound, 0); }
void synth_set_knob(int t, int param, int knob) { post(EV_KNOB, t, param, knob); }
void synth_set_level(int t, int percent) { post(EV_LEVEL, t, 0, percent); }
void synth_set_bpm(int bpm) { bpm_now = bpm; }

void synth_set_fx(int reverb, int space, int echo, int echo_time)
{
    post(EV_FX, 0, PK_RVSEND, reverb);
    post(EV_FX, 0, PK_RVTIME, space);
    post(EV_FX, 0, PK_DLSEND, echo);
    post(EV_FX, 1, PK_DLTIME, echo_time);
}

static void apply(const event_t *ev)
{
    int t = ev->timbre & (SYNTH_TIMBRES - 1);
    switch (ev->type) {
    case EV_ON: pk_note_on(t, ev->a, ev->b < 1 ? 1 : ev->b); break;
    case EV_OFF: pk_note_off(t, ev->a); break;
    case EV_PANIC: pk_panic(); break;
    case EV_SOUND: pk_sound(ev->a, pk_timbre(t)); break;
    case EV_KNOB: pk_knob_set(pk_timbre(t), ev->a, ev->b); break;
    case EV_LEVEL: pk_set_level(t, (float)ev->b * 0.01f); break;
    case EV_FX:
        if (ev->a == PK_DLTIME) {
            /* the middle of the engine's step for that division */
            int i = echo_division_index[(unsigned)ev->b < SYNTH_ECHO_TIMES ? ev->b : 2];
            pk_fx.params[PK_DLTIME][PK_M_BASE] = (int16_t)(-((2 * i + 1) * PK_FULL) / 26);
        } else {
            pk_knob_set(&pk_fx, ev->a, ev->b);
        }
        break;
    default: break;
    }
}

static void drain(void)
{
    uint32_t tail = ev_tail;
    uint32_t head = ev_head;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    while (tail != head) {
        apply(&events[tail & (EVENTS - 1)]);
        ++tail;
    }
    ev_tail = tail;
}

/* --- render: the engine's blocks, resampled into the ring --------------- */

static uint32_t ring[RING_FRAMES];          /* L in the low half, R in the high */
static volatile uint32_t ring_head, ring_tail;

static int16_t block[PK_BLOCK * 2];
static uint32_t block_pos = PK_BLOCK;
static uint32_t frac;
static float hist[4][2];                    /* the last four engine samples */

static void next_input(void)
{
    if (block_pos >= PK_BLOCK) {
        pk_set_bpm((float)bpm_now);
        pk_block(block);
        block_pos = 0;
    }
    for (int k = 0; k < 3; ++k) {
        hist[k][0] = hist[k + 1][0];
        hist[k][1] = hist[k + 1][1];
    }
    hist[3][0] = (float)block[2 * block_pos];
    hist[3][1] = (float)block[2 * block_pos + 1];
    ++block_pos;
}

/* One 48 kHz frame: a cubic through the four engine samples around it. */
static uint32_t next_frame(void)
{
    uint32_t f = frac + STEP_Q32;
    if (f < frac) next_input();   /* wrapped: past the next engine sample */
    frac = f;
    float t = (float)(frac >> 8) * (1.0f / 16777216.0f);
    int16_t out[2];
    for (int ch = 0; ch < 2; ++ch) {
        float p0 = hist[0][ch], p1 = hist[1][ch], p2 = hist[2][ch], p3 = hist[3][ch];
        float a = -0.5f * p0 + 1.5f * p1 - 1.5f * p2 + 0.5f * p3;
        float b = p0 - 2.5f * p1 + 2.0f * p2 - 0.5f * p3;
        float c = -0.5f * p0 + 0.5f * p2;
        float y = ((a * t + b) * t + c) * t + p1;
        out[ch] = (int16_t)(y > 32767.f ? 32767.f : y < -32768.f ? -32768.f : y);
    }
    return (uint16_t)out[0] | ((uint32_t)(uint16_t)out[1] << 16);
}

/* --- outputs ------------------------------------------------------------

   USB: the ring fill() reads. The jack: a ring a 48 kHz PWM interrupt reads,
   one frame per sample, on the clock-out jack (tip left, ring right). With
   the jack on, the jack's clock sets the pace and USB adjusts its packet
   sizes to the drift; with USB alone, the render tops the USB ring up to the
   computer's clock. */

/* The jack: PWM at 192 kHz, four PWM periods per 48 kHz frame. 84 MHz over
   192 kHz is 437.5 counts, so periods alternate between 437 and 438, which
   keeps the frame rate at exactly 48 kHz. Each period's value is the frame
   interpolated to 192 kHz with third-order noise shaping, which moves the
   PWM's coarse steps (437 of them, under 9 bits) out of the audible band:
   about 14 dB less hiss there than 48 kHz PWM with 1750 steps. */
#define PWM_COUNTS    437     /* steps: the CCR runs 0..PWM_COUNTS */
#define PWM_PRIORITY  3       /* short, and its timing is the sound */
#define PWM_SUBFRAMES 4
#define JACK_GAIN     1.6f    /* the engine peaks near -6 dBFS: louder, still clear of the knee */
#define JACK_KNEE     0.85f   /* linear below this, limited smoothly above */
#define SLACK_FRAMES  16u

static uint32_t jring[RING_FRAMES];
static volatile uint32_t jring_head, jring_tail;
static volatile uint8_t outputs;         /* SYNTH_OUT_* bits, set by the main loop */
static bool usb_primed;

static void push(uint32_t *buf, volatile uint32_t *head, volatile uint32_t *tail, uint32_t frame)
{
    uint32_t h = *head;
    if (h - *tail >= RING_FRAMES) return;   /* full: drop */
    buf[h & (RING_FRAMES - 1)] = frame;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    *head = h + 1;
}

/* JACK_GAIN times the level, exactly linear up to JACK_KNEE of full scale,
   then a smooth limit towards full scale, so rare peaks never clip hard. */
static int16_t soft(int16_t x)
{
    float v = (float)x * (JACK_GAIN / 32768.0f);
    float a = v < 0.0f ? -v : v;
    if (a > JACK_KNEE) {
        float k = (a - JACK_KNEE) / (1.0f - JACK_KNEE);
        a = JACK_KNEE + (1.0f - JACK_KNEE) * k / (1.0f + k);
        v = v < 0.0f ? -a : a;
    }
    return (int16_t)(v * 32767.0f);
}

static uint32_t jack_level(uint32_t f)
{
    return (uint16_t)soft((int16_t)(f & 0xFFFF)) | ((uint32_t)(uint16_t)soft((int16_t)(f >> 16)) << 16);
}

static bool was_rendering;
static uint32_t busy_us, window_start;
static volatile int load_pct;
static volatile bool rendering;

void TIM4_IRQHandler(void)
{
    TIM4->SR = ~TIM_SR_UIF;
    uint32_t start = system_micros();

    drain();
    uint8_t out = outputs;
    bool usb = (out & SYNTH_OUT_USB) && usb_audio_streaming();
    bool jack = out & SYNTH_OUT_JACK;
    rendering = usb || jack;

    if (!usb) ring_tail = ring_head;
    if (!rendering) {
        /* nobody listens: keep the engine silent rather than rendering */
        if (was_rendering) pk_panic();
        was_rendering = false;
    } else if (jack) {
        was_rendering = true;
        while (jring_head - jring_tail < TARGET_FRAMES) {
            uint32_t f = next_frame();
            push(jring, &jring_head, &jring_tail, jack_level(f));
            if (usb) push(ring, &ring_head, &ring_tail, f);
        }
    } else {
        was_rendering = true;
        while (ring_head - ring_tail < TARGET_FRAMES) push(ring, &ring_head, &ring_tail, next_frame());
    }

    uint32_t end = system_micros();
    busy_us += end - start;
    if (end - window_start >= 1000000u) {
        load_pct = (int)(busy_us / ((end - window_start) / 100u));
        busy_us = 0;
        window_start = end;
    }
}

/* One channel of the jack: the frame being played, the one before, and the
   noise shaper's last three errors. Levels in 1/256 of a PWM step. */
typedef struct {
    int32_t from, to;
    int32_t e1, e2, e3;
} jack_ch_t;

static jack_ch_t jl, jr;
static uint32_t sub;

static inline int32_t to_level(int16_t s)
{
    /* -32768..32767 to 0..PWM_COUNTS steps, centred, in 1/256 steps */
    return ((int32_t)s + 32768) * PWM_COUNTS / 256;
}

/* Third-order error feedback: the steps' error comes out shaped by (1 - z^-1)^3,
   pushed towards 96 kHz. Error feedback is stable for any input: the added
   noise stays within +-4 steps. */
static inline uint32_t shape(jack_ch_t *c, int32_t x)
{
    int32_t v = x - 3 * c->e1 + 3 * c->e2 - c->e3;
    int32_t q = (v + 128) >> 8;
    if (q < 0) q = 0;
    if (q > PWM_COUNTS) q = PWM_COUNTS;
    c->e3 = c->e2;
    c->e2 = c->e1;
    c->e1 = (q << 8) - v;
    return (uint32_t)q;
}

/* 192 kHz: the next PWM value on each side of the jack. */
void TIM3_IRQHandler(void)
{
    TIM3->SR = ~TIM_SR_UIF;
    if (sub == 0) {
        uint32_t f = 0;   /* silence: the midpoint */
        uint32_t tail = jring_tail;
        if (jring_head != tail) {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            f = jring[tail & (RING_FRAMES - 1)];
            jring_tail = tail + 1;
        }
        jl.from = jl.to;
        jr.from = jr.to;
        jl.to = to_level((int16_t)(f & 0xFFFF));
        jr.to = to_level((int16_t)(f >> 16));
    }
    ++sub;
    /* the frame, reached in four steps from the one before */
    int32_t l = jl.from + (jl.to - jl.from) * (int32_t)sub / PWM_SUBFRAMES;
    int32_t r = jr.from + (jr.to - jr.from) * (int32_t)sub / PWM_SUBFRAMES;
    if (sub == PWM_SUBFRAMES) sub = 0;
    TIM3->CCR2 = shape(&jl, l);   /* PC7, the tip */
    TIM3->CCR1 = shape(&jr, r);   /* PC6, the ring */
    /* 437 and 438 counts in turn: 437.5 on average, exactly 192 kHz */
    TIM3->ARR = (TIM3->ARR == PWM_COUNTS - 1) ? PWM_COUNTS : PWM_COUNTS - 1;
}

static void pins(bool pwm)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = CLOCK_OUT_PIN | START_STOP_OUT_PIN;
    gpio.Pull = GPIO_NOPULL;
    if (pwm) {
        gpio.Mode = GPIO_MODE_AF_PP;
        gpio.Speed = GPIO_SPEED_FREQ_HIGH;
        gpio.Alternate = GPIO_AF2_TIM3;
    } else {
        HAL_GPIO_WritePin(GPIOC, CLOCK_OUT_PIN | START_STOP_OUT_PIN, GPIO_PIN_RESET);
        gpio.Mode = GPIO_MODE_OUTPUT_PP;
        gpio.Speed = GPIO_SPEED_FREQ_LOW;
    }
    HAL_GPIO_Init(GPIOC, &gpio);
}

void synth_set_outputs(uint8_t mask)
{
    uint8_t was = outputs;
    if (mask == was) return;
    if ((mask & SYNTH_OUT_JACK) && !(was & SYNTH_OUT_JACK)) {
        jring_tail = jring_head;
        __HAL_RCC_TIM3_CLK_ENABLE();
        TIM3->CR1 = 0;
        TIM3->PSC = 0;
        TIM3->ARR = PWM_COUNTS - 1;
        sub = 0;
        jl = (jack_ch_t){ to_level(0), to_level(0), 0, 0, 0 };
        jr = jl;
        TIM3->CCMR1 = (6u << TIM_CCMR1_OC1M_Pos) | TIM_CCMR1_OC1PE | (6u << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE;
        TIM3->CCR1 = TIM3->CCR2 = PWM_COUNTS / 2;
        TIM3->CCER = TIM_CCER_CC1E | TIM_CCER_CC2E;
        TIM3->EGR = TIM_EGR_UG;
        TIM3->SR = ~TIM_SR_UIF;
        TIM3->DIER = TIM_DIER_UIE;
        HAL_NVIC_SetPriority(TIM3_IRQn, PWM_PRIORITY, 0);
        HAL_NVIC_EnableIRQ(TIM3_IRQn);
        TIM3->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
        pins(true);
    } else if (!(mask & SYNTH_OUT_JACK) && (was & SYNTH_OUT_JACK)) {
        pins(false);
        HAL_NVIC_DisableIRQ(TIM3_IRQn);
        TIM3->CR1 = 0;
    }
    outputs = mask;
}

/* USB interrupt, every millisecond while the computer records: hand over a
   millisecond of frames, 48 normally, one more or less when the ring drifts
   from its level (only with the jack setting the pace). Nothing until the
   ring has filled up to its level once. */
static uint16_t fill(int16_t *buf, uint16_t max_frames)
{
    uint32_t tail = ring_tail;
    uint32_t avail = ring_head - tail;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (!usb_primed) {
        if (avail < TARGET_FRAMES - OUT_RATE / 1000u) return 0;
        usb_primed = true;
    }
    uint32_t n = OUT_RATE / 1000u;
    if (avail > TARGET_FRAMES + SLACK_FRAMES) ++n;
    else if (avail + SLACK_FRAMES < TARGET_FRAMES - OUT_RATE / 1000u) --n;
    if (n > max_frames) n = max_frames;
    if (n > avail) {
        n = avail;
        if (!n) { usb_primed = false; return 0; }
    }
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t f = ring[(tail + i) & (RING_FRAMES - 1)];
        buf[2 * i] = (int16_t)(f & 0xFFFF);
        buf[2 * i + 1] = (int16_t)(f >> 16);
    }
    ring_tail = tail + n;
    return (uint16_t)n;
}

static const usb_audio_source_t source = { .sample_rate = OUT_RATE, .channels = 2, .fill = fill };

void synth_init(void)
{
    pk_init();
    usb_audio_add(&source);

    __HAL_RCC_TIM4_CLK_ENABLE();
    TIM4->PSC = HAL_RCC_GetPCLK1Freq() * 2 / 1000000 - 1;   /* 1 MHz */
    TIM4->ARR = 999;                                          /* 1 kHz */
    TIM4->EGR = TIM_EGR_UG;
    TIM4->SR = ~TIM_SR_UIF;
    TIM4->DIER = TIM_DIER_UIE;
    HAL_NVIC_SetPriority(TIM4_IRQn, RENDER_PRIORITY, 0);
    HAL_NVIC_EnableIRQ(TIM4_IRQn);
    window_start = system_micros();
    TIM4->CR1 = TIM_CR1_CEN;
}

bool synth_streaming(void) { return rendering; }
int synth_load(void) { return load_pct; }
