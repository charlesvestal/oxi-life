#include "output.h"

#include <string.h>

#include "clock.h"
#include "cv.h"
#include "cvmap.h"
#include "midi.h"
#include "notecount.h"
#include "swing.h"
#include "synth/pk.h"
#include "synth/synth.h"
#include "system.h"

#define RETRIGGER_US   2000u   /* gate low this long between back-to-back notes */
#define MIN_HIGH_US    2000u   /* a gate stays up at least this long */
#define CLOCK_PULSE_US 5000u
#define TICK_BURST     4       /* most MIDI clocks sent in one pass */

/* The two outputs: index 0 TRS, 1 USB. */
#define OUT_PORTS 2
static const midi_port_t out_port[OUT_PORTS] = { MIDI_TRS_OUT, MIDI_USB };

static engine_t *eng;
static bool cv_on;
static notecount_t midi_notes;
static notecount_t synth_notes;   /* by timbre rather than channel: two sources, one note */

/* Note-offs that did not fit in an output's buffer, retried every pass: a
   dropped note-off is a stuck note. One bit per channel and note. */
static uint32_t pending_off[OUT_PORTS][16][4];
static int pending_count[OUT_PORTS];

/* CV and gates, per voice */
static uint8_t held[LIFE_VOICES][128];   /* sources holding each note, per voice */
static uint8_t held_total[LIFE_VOICES];
static bool gate_high[LIFE_VOICES];
static bool rise_pending[LIFE_VOICES];
static uint32_t rise_at[LIFE_VOICES];
static bool fall_pending[LIFE_VOICES];
static uint32_t fall_at[LIFE_VOICES];
static uint32_t rose_at[LIFE_VOICES];
static uint32_t fell_at[LIFE_VOICES];
static bool gate_10v_now;
static uint8_t cv_world_now;

/* clocks */
static bool clock_started[OUT_PORTS];   /* this output got a Start and no Stop since */
static bool was_running;
static uint32_t seen_starts;
static int64_t last_midi_tick;
static int64_t last_jack_tick;
static bool jack_high;
static uint32_t jack_edge_at;          /* when the jack last went high or low */
static uint32_t jack_width;

static bool port_enabled(int i)
{
    switch (eng->cfg.ports) {
    case PORTS_BOTH: return true;
    case PORTS_USB: return i == 1;
    case PORTS_TRS: return i == 0;
    default: return false;
    }
}

static bool port_live(int i)
{
    return out_port[i] != MIDI_USB || midi_usb_connected();
}

static bool is_pending(int i, int ch, int note)
{
    return pending_off[i][ch][note >> 5] & (1u << (note & 31));
}

static void set_pending(int i, int ch, int note, bool on)
{
    uint32_t bit = 1u << (note & 31);
    uint32_t *w = &pending_off[i][ch][note >> 5];
    if (on && !(*w & bit)) { *w |= bit; ++pending_count[i]; }
    else if (!on && (*w & bit)) { *w &= ~bit; --pending_count[i]; }
}

static bool write_off(int i, int ch, int note)
{
    uint8_t off[3] = { (uint8_t)(0x80 | ch), (uint8_t)note, 0 };
    return midi_write(out_port[i], off, 3);
}

/* Send what is waiting, in order; stop at the first that still does not fit. */
static void retry_pending(int i)
{
    if (!pending_count[i]) return;
    if (!port_live(i)) {
        memset(pending_off[i], 0, sizeof(pending_off[i]));   /* nobody to tell */
        pending_count[i] = 0;
        return;
    }
    for (int ch = 0; ch < 16; ++ch)
        for (int note = 0; note < 128; ++note) {
            if (!is_pending(i, ch, note)) continue;
            if (!write_off(i, ch, note)) return;
            set_pending(i, ch, note, false);
            if (!pending_count[i]) return;
        }
}

static void send_note_off(int ch, int note)
{
    for (int i = 0; i < OUT_PORTS; ++i) {
        if (!port_enabled(i) || !port_live(i)) continue;
        retry_pending(i);
        if (pending_count[i] || !write_off(i, ch, note)) set_pending(i, ch, note, true);
    }
}

/* A note-on that does not fit is dropped: its later note-off is harmless. */
static void send_note_on(int ch, int note, int vel)
{
    uint8_t on[3] = { (uint8_t)(0x90 | ch), (uint8_t)note, (uint8_t)vel };
    for (int i = 0; i < OUT_PORTS; ++i) {
        if (!port_enabled(i) || !port_live(i)) continue;
        retry_pending(i);
        if (is_pending(i, ch, note)) continue;   /* its note-off has to go first */
        midi_write(out_port[i], on, 3);
    }
}

static void send_bytes(const uint8_t *bytes, size_t len)
{
    for (int i = 0; i < OUT_PORTS; ++i)
        if (port_enabled(i) && port_live(i)) midi_write(out_port[i], bytes, len);
}

static void set_gate(int v, bool high)
{
    uint32_t now = system_micros();
    if (high && !gate_high[v]) rose_at[v] = now;
    if (!high && gate_high[v]) fell_at[v] = now;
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
    if (!eng->cfg.cv_world && !synth_on_cv()) cv_set_mv(v + 4, cv_level_mv(vel, 127));

    /* Every new note gets a fresh gate, so envelopes downstream retrigger: a
       note over a held gate, or one right after a gate fell (a note at 100%
       length ends in the same pass as the next begins), waits out a short low
       gap. The other notes of a chord arrive within that time and leave the
       gate alone. */
    uint32_t now = system_micros();
    fall_pending[v] = false;
    if (rise_pending[v]) return;
    if (gate_high[v]) {
        if ((uint32_t)(now - rose_at[v]) < RETRIGGER_US) return;
        set_gate(v, false);
        rise_pending[v] = true;
        rise_at[v] = now + RETRIGGER_US;
    } else if ((uint32_t)(now - fell_at[v]) < RETRIGGER_US) {
        rise_pending[v] = true;
        rise_at[v] = fell_at[v] + RETRIGGER_US;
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
    /* CV stays on the last note. A note shorter than the minimum still gets
       a gate of the minimum length. */
    uint32_t now = system_micros();
    if (rise_pending[v]) {
        fall_pending[v] = true;
        fall_at[v] = rise_at[v] + MIN_HIGH_US;
    } else if (gate_high[v] && (uint32_t)(now - rose_at[v]) < MIN_HIGH_US) {
        fall_pending[v] = true;
        fall_at[v] = rose_at[v] + MIN_HIGH_US;
    } else {
        set_gate(v, false);
    }
}

static void sink_note_on(void *ctx, int v, int ch, int note, int vel)
{
    (void)ctx;
    ch &= 15;
    note &= 127;
    if (notecount_on(&midi_notes, ch, note) == NC_RETRIGGER) send_note_off(ch, note);
    send_note_on(ch, note, vel & 127);
    cv_note_on(v, note, vel);
    if (eng->cfg.synth && v >= 0 && v < LIFE_VOICES) {
        notecount_on(&synth_notes, v, note);
        synth_note_on(v, note, vel);
    }
}

static void sink_note_off(void *ctx, int v, int ch, int note)
{
    (void)ctx;
    if (notecount_off(&midi_notes, ch & 15, note & 127)) send_note_off(ch & 15, note & 127);
    cv_note_off(v, note);
    if (v >= 0 && v < LIFE_VOICES && notecount_off(&synth_notes, v, note & 127)) synth_note_off(v, note & 127);
}

static void sink_cc(void *ctx, int ch, int cc, int value)
{
    (void)ctx;
    uint8_t msg[3] = { (uint8_t)(0xB0 | (ch & 15)), (uint8_t)(cc & 127), (uint8_t)(value & 127) };
    send_bytes(msg, 3);
}

/* With CV 5-8 on the world: 5 how full, 6 how much changed, 7 births, 8 deaths. */
static void sink_world(void *ctx, const life_stats_t *st)
{
    (void)ctx;
    if (!cv_on || !eng->cfg.cv_world || synth_on_cv()) return;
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
    notecount_clear(&synth_notes);
    memset(held, 0, sizeof(held));
    memset(held_total, 0, sizeof(held_total));
    memset(pending_off, 0, sizeof(pending_off));
    memset(pending_count, 0, sizeof(pending_count));
    for (int v = 0; v < LIFE_VOICES; ++v) {
        gate_high[v] = false;
        rise_pending[v] = fall_pending[v] = false;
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
        send_bytes(all_off, 3);
        send_bytes(sound_off, 3);
    }
    /* all notes off covers anything still waiting */
    memset(pending_off, 0, sizeof(pending_off));
    memset(pending_count, 0, sizeof(pending_count));
    notecount_clear(&midi_notes);
    memset(held, 0, sizeof(held));
    memset(held_total, 0, sizeof(held_total));
    for (int v = 0; v < LIFE_VOICES; ++v) {
        rise_pending[v] = fall_pending[v] = false;
        set_gate(v, false);
    }
    notecount_clear(&synth_notes);
    synth_panic();
}

/* --- the synth's sounds follow the scene --------------------------------- */

typedef struct {
    uint8_t sound, level, attack, decay, sustain, release;
    int8_t shape;
} voice_sound_t;

static voice_sound_t applied[LIFE_VOICES];
static uint8_t fx_applied[4];
static uint8_t synth_on_applied;
static bool sound_primed;

static void sync_synth(const transport_t *t)
{
    const life_scene_t *s = &eng->s;
    if (sound_primed && synth_on_applied && !eng->cfg.synth) {
        notecount_clear(&synth_notes);
        synth_panic();
    }
    synth_on_applied = eng->cfg.synth;
    bool was_cv = synth_on_cv();
    synth_set_jack(eng->cfg.jack_rate, eng->cfg.jack_level, eng->cfg.jack_mode);
    synth_set_outputs(eng->cfg.synth);
    if (was_cv && !synth_on_cv() && cv_on)
        for (int ch = 4; ch < 8; ++ch) cv_set_mv(ch, 0);   /* CV 5-8 are the SDK's again */

    for (int v = 0; v < LIFE_VOICES; ++v) {
        voice_sound_t *a = &applied[v];
        bool all = !sound_primed || a->sound != s->sound[v];
        if (all) {
            synth_load_sound(v, s->sound[v]);
            a->sound = s->sound[v];
        }
        if (all || a->shape != s->shape[v]) synth_set_knob(v, PK_PWM, a->shape = s->shape[v]);
        if (all || a->attack != s->attack[v]) synth_set_knob(v, PK_A, a->attack = s->attack[v]);
        if (all || a->decay != s->decay[v]) synth_set_knob(v, PK_D, a->decay = s->decay[v]);
        if (all || a->sustain != s->sustain[v]) synth_set_knob(v, PK_S, a->sustain = s->sustain[v]);
        if (all || a->release != s->release[v]) synth_set_knob(v, PK_R, a->release = s->release[v]);
        if (all || a->level != s->level[v]) synth_set_level(v, a->level = s->level[v]);
    }
    uint8_t fx[4] = { s->reverb, s->space, s->echo, s->echo_time };
    if (!sound_primed || memcmp(fx, fx_applied, sizeof(fx)) != 0) {
        memcpy(fx_applied, fx, sizeof(fx));
        synth_set_fx(fx[0], fx[1], fx[2], fx[3]);
    }
    synth_set_bpm((int)(60000000u / transport_us_per_qn(t)));
    sound_primed = true;
}

/* MIDI clock goes to outputs that got a Start. Clock out is wanted while
   running, switched on, and not following MIDI clock (which would echo it). */
static bool clock_wanted(int i, bool running)
{
    return running && eng->cfg.midi_clock_out && eng->cfg.clock_src != CLK_MIDI &&
           port_enabled(i) && port_live(i);
}

static void clock_byte(int i, uint8_t status) { midi_write(out_port[i], &status, 1); }

static void update_midi_clock(const transport_t *t, bool restarted)
{
    int64_t tick = t->phase * 24 / PHASE_QN;

    for (int i = 0; i < OUT_PORTS; ++i) {
        bool want = clock_wanted(i, t->running);
        if (want && (!clock_started[i] || restarted)) {
            if (t->phase == 0) {
                clock_byte(i, 0xFA);
            } else {
                /* join mid-song: say where, then continue */
                int sixteenths = (int)(t->phase / (PHASE_QN / 4));
                uint8_t spp[3] = { 0xF2, (uint8_t)(sixteenths & 127), (uint8_t)((sixteenths >> 7) & 127) };
                if (clock_started[i]) clock_byte(i, 0xFC);
                midi_write(out_port[i], spp, 3);
                clock_byte(i, 0xFB);
            }
            clock_started[i] = true;
        } else if (!want && clock_started[i]) {
            clock_byte(i, 0xFC);
            clock_started[i] = false;
        }
    }

    if (!t->running) return;
    if (restarted) {
        /* at the very start the first tick goes out now; on a continue that
           tick already went out before the stop */
        last_midi_tick = t->phase == 0 ? tick - 1 : tick;
    }
    if (tick - last_midi_tick > 96) last_midi_tick = tick;   /* hopelessly behind: resync */
    for (int sent = 0; last_midi_tick < tick && sent < TICK_BURST; ++sent) {
        ++last_midi_tick;
        for (int i = 0; i < OUT_PORTS; ++i)
            if (clock_started[i]) clock_byte(i, 0xF8);
    }
}

static void update_jack_clock(const transport_t *t, bool restarted, uint32_t now)
{
    if ((eng->cfg.synth & SYNTH_OUT_JACK) && eng->cfg.jack_mode != 2) {
        jack_high = false;   /* the clock jack carries the synth: no clock */
        return;
    }
    start_stop_out(t->running);
    uint8_t ppqn = clock_out_ppqn_values[eng->cfg.clock_out_ppqn <= CLOCK_PPQN_COUNT ? eng->cfg.clock_out_ppqn : 0];
    if (!t->running || !ppqn) {
        if (jack_high) { clock_out(false); jack_high = false; jack_edge_at = now; }
        return;
    }
    int64_t tick = t->phase * ppqn / PHASE_QN;
    if (restarted) last_jack_tick = t->phase == 0 ? tick - 1 : tick;
    if (tick - last_jack_tick > 8) last_jack_tick = tick - 1;

    if (jack_high) {
        if ((uint32_t)(now - jack_edge_at) >= jack_width) {
            clock_out(false);
            jack_high = false;
            jack_edge_at = now;
        }
        return;
    }
    /* a pulse that is due goes out once the line has been low long enough,
       so a backlog after a jump goes out as separate pulses */
    if (last_jack_tick < tick && (uint32_t)(now - jack_edge_at) >= jack_width) {
        ++last_jack_tick;
        uint32_t half = transport_us_per_qn(t) / ppqn / 2;
        jack_width = half < CLOCK_PULSE_US ? half : CLOCK_PULSE_US;
        if (jack_width < 500) jack_width = 500;
        clock_out(true);
        jack_high = true;
        jack_edge_at = now;
    }
}

void output_update(const transport_t *t, uint32_t now)
{
    /* settings that act on the hardware directly */
    if (cv_on && gate_10v_now != eng->cfg.gate_10v) {
        gate_10v_now = eng->cfg.gate_10v;
        gates_10v(gate_10v_now);
    }
    if (cv_on && cv_world_now != eng->cfg.cv_world && !synth_on_cv()) {
        cv_world_now = eng->cfg.cv_world;
        for (int ch = 4; ch < 8; ++ch) cv_set_mv(ch, 0);
    }

    for (int i = 0; i < OUT_PORTS; ++i) retry_pending(i);
    sync_synth(t);

    /* gates: delayed rises and minimum-length falls */
    for (int v = 0; v < LIFE_VOICES; ++v) {
        if (rise_pending[v] && (int32_t)(now - rise_at[v]) >= 0) {
            rise_pending[v] = false;
            if (held_total[v] || fall_pending[v]) set_gate(v, true);
        }
        if (fall_pending[v] && !rise_pending[v] && (int32_t)(now - fall_at[v]) >= 0) {
            fall_pending[v] = false;
            if (!held_total[v]) set_gate(v, false);
        }
    }

    bool restarted = t->running && (!was_running || t->starts != seen_starts);
    was_running = t->running;
    seen_starts = t->starts;
    update_midi_clock(t, restarted);
    update_jack_clock(t, restarted, now);
}
