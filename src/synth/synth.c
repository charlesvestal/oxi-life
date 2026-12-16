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

static bool was_streaming;
static uint32_t busy_us, window_start;
static volatile int load_pct;

void TIM4_IRQHandler(void)
{
    TIM4->SR = ~TIM_SR_UIF;
    uint32_t start = system_micros();

    drain();
    bool streaming = usb_audio_streaming();
    if (!streaming) {
        /* nobody listens: keep the engine silent rather than rendering */
        if (was_streaming) pk_panic();
        was_streaming = false;
        ring_tail = ring_head;
    } else {
        was_streaming = true;
        while (ring_head - ring_tail < TARGET_FRAMES) {
            ring[ring_head & (RING_FRAMES - 1)] = next_frame();
            __atomic_thread_fence(__ATOMIC_RELEASE);
            ring_head = ring_head + 1;
        }
    }

    uint32_t end = system_micros();
    busy_us += end - start;
    if (end - window_start >= 1000000u) {
        load_pct = (int)(busy_us / ((end - window_start) / 100u));
        busy_us = 0;
        window_start = end;
    }
}

/* USB interrupt, every millisecond while the computer records: hand over a
   millisecond of frames. The render follows the computer's clock (it tops the
   ring up to the same level every millisecond), so it is always 48. */
static uint16_t fill(int16_t *buf, uint16_t max_frames)
{
    uint32_t tail = ring_tail;
    uint32_t avail = ring_head - tail;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint32_t n = OUT_RATE / 1000u;
    if (n > max_frames) n = max_frames;
    if (n > avail) n = avail;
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

bool synth_streaming(void) { return usb_audio_streaming(); }
int synth_load(void) { return load_pct; }
