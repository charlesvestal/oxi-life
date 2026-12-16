#include "transport.h"

#include "engine.h"
#include "swing.h"

const uint8_t clock_in_ppqn_values[CLOCK_PPQN_COUNT] = { 1, 2, 4, 24 };
const uint8_t clock_out_ppqn_values[CLOCK_PPQN_COUNT + 1] = { 0, 1, 2, 4, 24 };

static bool external(const transport_t *t) { return t->source != CLK_INTERNAL; }

void transport_init(transport_t *t, uint8_t source, uint16_t bpm, uint8_t jack_ppqn)
{
    t->running = false;
    t->phase = 0;
    t->starts = 0;
    t->bpm = bpm;
    t->acc = 0;
    t->have_last = false;
    t->pulses = -1;
    t->pulse_us = 0;
    t->interval_us = 0;
    t->armed = true;
    t->jack_seen = 0;
    transport_set_source(t, source, jack_ppqn);
}

void transport_set_source(transport_t *t, uint8_t source, uint8_t jack_ppqn)
{
    if (source >= CLK_COUNT) source = CLK_INTERNAL;
    uint8_t ppqn = source == CLK_JACK ? jack_ppqn : 24;
    if (ppqn < 1) ppqn = 1;
    if (t->source == source && t->ppqn == ppqn) return;
    t->source = source;
    t->ppqn = ppqn;
    t->running = false;
    t->pulses = -1;
    t->interval_us = 0;
    t->armed = true;
}

void transport_set_bpm(transport_t *t, uint16_t bpm) { t->bpm = bpm; }

static void start_at(transport_t *t, int64_t phase, uint32_t now)
{
    t->phase = phase;
    t->acc = 0;
    t->running = true;
    t->last_us = now;
    t->have_last = true;
    ++t->starts;
}

void transport_play(transport_t *t, uint32_t now)
{
    if (t->running) return;
    if (t->source == CLK_JACK) {
        /* follow the jack again; the next pulse starts from where we are */
        t->armed = false;
        t->pulses = (int32_t)(t->phase * t->ppqn / PHASE_QN) - 1;
        t->pulse_us = now;
    } else if (t->source == CLK_MIDI) {
        t->pulses = (int32_t)(t->phase * 24 / PHASE_QN) - 1;
        t->pulse_us = now;
    }
    start_at(t, t->phase, now);
}

void transport_stop(transport_t *t)
{
    if (!t->running) {
        t->phase = 0;
        t->acc = 0;
        t->pulses = -1;
        if (t->source == CLK_JACK) t->armed = true;
        return;
    }
    t->running = false;
    if (t->source == CLK_JACK) t->armed = false;   /* stays stopped until Play */
}

static void pulse(transport_t *t, uint32_t at)
{
    if (t->pulses >= 0 && t->pulse_us) {
        uint32_t dt = at - t->pulse_us;
        if (dt > 0 && dt < TRANSPORT_TIMEOUT_US) {
            /* smooth over about four pulses: jitter shows up as tempo wobble */
            t->interval_us = t->interval_us ? (t->interval_us * 3 + dt) / 4 : dt;
        }
    }
    ++t->pulses;
    t->pulse_us = at;
    int64_t base = (int64_t)t->pulses * PHASE_QN / t->ppqn;
    if (base > t->phase) t->phase = base;
}

void transport_midi(transport_t *t, uint8_t status, uint32_t now)
{
    if (t->source != CLK_MIDI) return;
    switch (status) {
    case 0xFA:   /* start */
        t->pulses = -1;
        t->pulse_us = now;
        start_at(t, 0, now);
        break;
    case 0xFB:   /* continue */
        if (!t->running) {
            t->pulse_us = now;
            start_at(t, t->phase, now);
        }
        break;
    case 0xFC:   /* stop */
        t->running = false;
        break;
    case 0xF8:   /* clock */
        if (t->running) pulse(t, now);
        else t->pulse_us = now;
        break;
    default:
        break;
    }
}

void transport_song_position(transport_t *t, int sixteenths)
{
    if (t->source != CLK_MIDI || sixteenths < 0) return;
    /* the next clock lands on this position */
    t->pulses = sixteenths * 6 - 1;
    t->phase = (int64_t)sixteenths * (PHASE_QN / 4);
    ++t->starts;
}

void transport_jack(transport_t *t, uint32_t count, uint32_t last_us, uint32_t now)
{
    if (t->source != CLK_JACK) { t->jack_seen = count; return; }
    uint32_t fresh = count - t->jack_seen;
    t->jack_seen = count;
    if (!fresh) return;
    if (fresh > 4) fresh = 4;   /* never jump far after a stall */

    if (!t->running) {
        if (!t->armed) return;  /* stopped with Stop: wait for Play */
        t->armed = false;
        t->pulses = -1;
        t->interval_us = 0;
        start_at(t, 0, now);
    }
    for (uint32_t i = 0; i < fresh; ++i) pulse(t, last_us);
}

int64_t transport_update(transport_t *t, uint32_t now)
{
    if (!t->running) { t->last_us = now; t->have_last = true; return t->phase; }

    if (!external(t)) {
        uint32_t dt = t->have_last ? now - t->last_us : 0;
        t->last_us = now;
        t->have_last = true;
        if (dt > 1000000u) dt = 1000000u;   /* a stall never jumps more than a second */
        t->acc += (uint64_t)dt * t->bpm * PHASE_QN;
        t->phase += (int64_t)(t->acc / 60000000u);
        t->acc %= 60000000u;
        return t->phase;
    }

    /* external: interpolate between pulses, never past the next one */
    /* slow jack clocks (1 or 2 PPQN below 30 BPM) get longer to arrive */
    uint32_t timeout = TRANSPORT_TIMEOUT_US;
    if (t->ppqn < 4) timeout = TRANSPORT_TIMEOUT_US / t->ppqn * 4;
    if (t->pulse_us && (uint32_t)(now - t->pulse_us) > timeout && t->pulses >= 0) {
        t->running = false;
        if (t->source == CLK_JACK) t->armed = true;   /* restart from 0 when pulses return */
        return t->phase;
    }
    if (t->pulses < 0 || !t->interval_us) return t->phase;
    int64_t step = PHASE_QN / t->ppqn;
    int64_t base = (int64_t)t->pulses * PHASE_QN / t->ppqn;
    uint32_t since = now - t->pulse_us;
    if (since > t->interval_us) since = t->interval_us;
    int64_t p = base + step * since / t->interval_us;
    if (p > base + step - 1) p = base + step - 1;
    if (p > t->phase) t->phase = p;
    return t->phase;
}

uint32_t transport_us_per_qn(const transport_t *t)
{
    if (external(t) && t->interval_us) return t->interval_us * t->ppqn;
    return 60000000u / (t->bpm ? t->bpm : 120);
}
