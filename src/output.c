#include "output.h"

#include <string.h>

#include "clock.h"
#include "cv.h"
#include "cvmap.h"
#include "midi.h"
#include "notecount.h"
#include "swing.h"
#include "system.h"

#define RETRIGGER_US   2000u   /* gate low this long between back-to-back notes */
#define CLOCK_PULSE_US 5000u

static engine_t *eng;
static bool cv_on;
static notecount_t midi_notes;

/* CV and gates, per voice */
static uint8_t held[LIFE_VOICES][128];   /* sources holding each note, per voice */
static uint8_t held_total[LIFE_VOICES];
static bool gate_high[LIFE_VOICES];
static bool gate_pending[LIFE_VOICES];
static uint32_t gate_raise_at[LIFE_VOICES];
static uint32_t gate_fell_at[LIFE_VOICES];
static bool gate_10v_now;
static uint8_t cv_world_now;

/* clocks */
static bool was_running;
static uint32_t seen_starts;
static int64_t last_midi_tick;
static int64_t last_jack_tick;
static bool jack_high;
static uint32_t jack_low_at;

static void midi_send(const uint8_t *bytes, size_t len)
{
    switch (eng->cfg.ports) {
    case PORTS_BOTH:
        midi_write(MIDI_TRS_OUT, bytes, len);
        midi_write(MIDI_USB, bytes, len);
        break;
    case PORTS_USB: midi_write(MIDI_USB, bytes, len); break;
    case PORTS_TRS: midi_write(MIDI_TRS_OUT, bytes, len); break;
    default: break;
    }
}

static void set_gate(int v, bool high)
{
    if (gate_high[v] && !high) gate_fell_at[v] = system_micros();
    gate_high[v] = high;
    if (cv_on) gate_set(v, high);
}

static int lowest_held(int v)
{
    for (int n = 0; n < 128; ++n)
        if (held[v][n]) return n;
    return -1;
}

static void cv_note_on(int v, int note, int vel)
{
    if (v < 0 || v >= LIFE_VOICES) return;
    if (held[v][note] < 255) ++held[v][note];
    if (held_total[v] < 255) ++held_total[v];
    if (!cv_on) return;

    cv_set_mv(v, cv_note_mv(lowest_held(v), eng->cfg.cv_range == CVR_M3_5));
    if (!eng->cfg.cv_world) cv_set_mv(v + 4, cv_level_mv(vel, 127));

    /* Every new note gets a fresh gate, so envelopes downstream retrigger: a
       note over a held gate, or one right after a gate fell (a note at 100%
       length ends in the same pass as the next begins), waits out a short low
       gap. Chord notes after the first find the gap already pending. */
    if (gate_pending[v]) return;
    uint32_t now = system_micros();
    if (gate_high[v]) {
        set_gate(v, false);
        gate_pending[v] = true;
        gate_raise_at[v] = now + RETRIGGER_US;
    } else if ((uint32_t)(now - gate_fell_at[v]) < RETRIGGER_US) {
        gate_pending[v] = true;
        gate_raise_at[v] = gate_fell_at[v] + RETRIGGER_US;
    } else {
        set_gate(v, true);
    }
}

static void cv_note_off(int v, int note)
{
    if (v < 0 || v >= LIFE_VOICES) return;
    if (!held[v][note]) return;
    --held[v][note];
    if (held_total[v]) --held_total[v];
    if (!cv_on) return;
    if (held_total[v]) {
        cv_set_mv(v, cv_note_mv(lowest_held(v), eng->cfg.cv_range == CVR_M3_5));
        return;
    }
    gate_pending[v] = false;
    set_gate(v, false);   /* CV stays on the last note */
}

static void sink_note_on(void *ctx, int v, int ch, int note, int vel)
{
    (void)ctx;
    uint8_t on[3] = { (uint8_t)(0x90 | (ch & 15)), (uint8_t)(note & 127), (uint8_t)(vel & 127) };
    if (notecount_on(&midi_notes, ch, note) == NC_RETRIGGER) {
        uint8_t off[3] = { (uint8_t)(0x80 | (ch & 15)), (uint8_t)(note & 127), 0 };
        midi_send(off, 3);
    }
    midi_send(on, 3);
    cv_note_on(v, note, vel);
}

static void sink_note_off(void *ctx, int v, int ch, int note)
{
    (void)ctx;
    if (notecount_off(&midi_notes, ch, note)) {
        uint8_t off[3] = { (uint8_t)(0x80 | (ch & 15)), (uint8_t)(note & 127), 0 };
        midi_send(off, 3);
    }
    cv_note_off(v, note);
}

static void sink_cc(void *ctx, int ch, int cc, int value)
{
    (void)ctx;
    uint8_t msg[3] = { (uint8_t)(0xB0 | (ch & 15)), (uint8_t)(cc & 127), (uint8_t)(value & 127) };
    midi_send(msg, 3);
}

/* With CV 5-8 on the world: 5 how full, 6 how much changed, 7 births, 8 deaths. */
static void sink_world(void *ctx, const life_stats_t *st)
{
    (void)ctx;
    if (!cv_on || !eng->cfg.cv_world) return;
    cv_set_mv(4, cv_level_mv(st->alive, LIFE_CELLS));
    cv_set_mv(5, cv_level_mv(st->births + st->deaths, 64));
    cv_set_mv(6, cv_level_mv(st->births, 64));
    cv_set_mv(7, cv_level_mv(st->deaths, 64));
}

const engine_sink_t output_sink = { sink_note_on, sink_note_off, sink_cc, sink_world };

void output_init(engine_t *e, bool cv_ok)
{
    eng = e;
    cv_on = cv_ok;
    notecount_clear(&midi_notes);
    memset(held, 0, sizeof(held));
    memset(held_total, 0, sizeof(held_total));
    for (int v = 0; v < LIFE_VOICES; ++v) {
        gate_high[v] = false;
        gate_pending[v] = false;
    }
    gate_10v_now = e->cfg.gate_10v;
    cv_world_now = e->cfg.cv_world;
    if (cv_on) {
        gates_set(0);
        gates_10v(gate_10v_now);
    }
    clock_out(false);
    start_stop_out(false);
}

void output_panic(void)
{
    for (int ch = 0; ch < 16; ++ch) {
        uint8_t all_off[3] = { (uint8_t)(0xB0 | ch), 123, 0 };
        uint8_t sound_off[3] = { (uint8_t)(0xB0 | ch), 120, 0 };
        midi_send(all_off, 3);
        midi_send(sound_off, 3);
    }
    notecount_clear(&midi_notes);
    memset(held, 0, sizeof(held));
    memset(held_total, 0, sizeof(held_total));
    for (int v = 0; v < LIFE_VOICES; ++v) {
        gate_pending[v] = false;
        set_gate(v, false);
    }
}

static void realtime(uint8_t status)
{
    if (eng->cfg.midi_clock_out && eng->cfg.clock_src != CLK_MIDI) midi_send(&status, 1);
}

void output_update(const transport_t *t, uint32_t now)
{
    /* settings that act on the hardware directly */
    if (cv_on && gate_10v_now != eng->cfg.gate_10v) {
        gate_10v_now = eng->cfg.gate_10v;
        gates_10v(gate_10v_now);
    }
    if (cv_on && cv_world_now != eng->cfg.cv_world) {
        cv_world_now = eng->cfg.cv_world;
        for (int ch = 4; ch < 8; ++ch) cv_set_mv(ch, 0);
    }

    /* gate retriggers */
    for (int v = 0; v < LIFE_VOICES; ++v) {
        if (!gate_pending[v] || (int32_t)(now - gate_raise_at[v]) < 0) continue;
        gate_pending[v] = false;
        if (held_total[v]) set_gate(v, true);
    }

    /* transport: start, stop, and position jumps */
    bool running = t->running;
    int64_t phase = t->phase;
    int64_t midi_tick = phase * 24 / PHASE_QN;
    uint8_t ppqn = clock_out_ppqn_values[eng->cfg.clock_out_ppqn <= CLOCK_PPQN_COUNT ? eng->cfg.clock_out_ppqn : 0];
    int64_t jack_tick = ppqn ? phase * ppqn / PHASE_QN : 0;

    if (running && (!was_running || t->starts != seen_starts)) {
        if (!was_running) realtime(phase == 0 ? 0xFA : 0xFB);
        last_midi_tick = midi_tick - 1;   /* this tick goes out now */
        last_jack_tick = jack_tick - 1;
    } else if (!running && was_running) {
        realtime(0xFC);
    }
    was_running = running;
    seen_starts = t->starts;
    start_stop_out(running);

    if (!running) {
        if (jack_high) { clock_out(false); jack_high = false; }
        return;
    }

    int sent = 0;
    while (last_midi_tick < midi_tick && sent < 4) {
        ++last_midi_tick;
        ++sent;
        realtime(0xF8);
    }
    last_midi_tick = midi_tick;

    if (ppqn && jack_tick != last_jack_tick) {
        last_jack_tick = jack_tick;
        clock_out(true);
        jack_high = true;
        /* never longer than half a pulse */
        uint32_t half = transport_us_per_qn(t) / ppqn / 2;
        jack_low_at = now + (half < CLOCK_PULSE_US ? half : CLOCK_PULSE_US);
    }
    if (jack_high && (int32_t)(now - jack_low_at) >= 0) {
        clock_out(false);
        jack_high = false;
    }
}
