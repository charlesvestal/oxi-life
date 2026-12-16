#include "engine.h"

#include <string.h>

#include "swing.h"
#include "synth/pk.h"
#include "synth/synth.h"

const life_rate_t life_rates[LIFE_NUM_RATES] = {
    { 8, 1 }, { 6, 1 }, { 4, 1 }, { 3, 1 }, { 2, 1 }, { 3, 2 },
    { 1, 1 }, { 1, 2 }, { 1, 4 }, { 1, 8 }, { 1, 16 }, { 1, 32 },
};

const char *const life_rate_names[LIFE_NUM_RATES] = {
    "32nd", "16T", "16th", "8T", "8th", "4T", "1/4", "1/2", "1BAR", "2BAR", "4BAR", "8BAR",
};

/* Counted in generations, never note values: the musical length follows the
   generation rate. Index 0 is off. */
const unsigned char life_loop_lens[LIFE_NUM_LOOPS] = { 0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 };

#define SIM_CC_DENSITY   20
#define SIM_CC_BIRTHS    21
#define SIM_CC_DEATHS    22
#define SIM_CC_STABILITY 23
#define SIM_CC_VOICE     24

/* --- defaults ----------------------------------------------------------- */

void engine_default_scene(life_scene_t *s)
{
    memset(s, 0, sizeof(*s));
    for (int v = 0; v < LIFE_VOICES; ++v) {
        s->rate[v] = (uint8_t)(4 + v);   /* 8th, 4T, 1/4, 1/2: different rates make the groove */
        s->order[v] = TRAV_FORWARD;
        s->pick[v] = (uint8_t)(v == 0 ? SEL_FIRST : v == 1 ? SEL_WALK : v == 2 ? SEL_RANDOM : SEL_LAST);
        s->pitch[v] = (int8_t)(v * -3);
        s->length[v] = 60;
        s->accent[v] = 60;
        s->channel[v] = (uint8_t)(v + 1);
    }
    static const uint8_t def_sound[LIFE_VOICES] = { 0, 1, 2, 3 };   /* Glass, Pluck, Pad, Bass */
    static const uint8_t def_level[LIFE_VOICES] = { 80, 70, 55, 75 };
    for (int v = 0; v < LIFE_VOICES; ++v) {
        engine_pick_sound(s, v, def_sound[v]);
        s->level[v] = def_level[v];
    }
    s->reverb = 25;
    s->space = 50;
    s->echo = 15;
    s->echo_time = 2;   /* 8th */
    s->gen_rate = 8;   /* 1 bar */
    s->floor = 12;
    s->seed_amount = 10;
    s->stall = 4;
    s->bpm = 120;
}

void engine_pick_sound(life_scene_t *s, int v, int sound)
{
    static pk_preset_t p;   /* 1.6 KB: not on the stack */
    if (sound < 0 || sound >= pk_nsounds()) sound = 0;
    pk_sound(sound, &p);
    s->sound[v] = (uint8_t)sound;
    s->shape[v] = (int8_t)pk_knob_get(&p, PK_PWM);
    s->attack[v] = (uint8_t)pk_knob_get(&p, PK_A);
    s->decay[v] = (uint8_t)pk_knob_get(&p, PK_D);
    s->sustain[v] = (uint8_t)pk_knob_get(&p, PK_S);
    s->release[v] = (uint8_t)pk_knob_get(&p, PK_R);
}

void engine_default_settings(life_settings_t *c)
{
    memset(c, 0, sizeof(*c));
    c->scale = 9;      /* minor pentatonic: forgiving by default */
    c->octave = 3;
    c->ports = PORTS_BOTH;
    c->cv_range = CVR_0_5;
    c->clock_src = CLK_INTERNAL;
    c->clock_in_ppqn = 2;   /* 4 PPQN */
    c->clock_out_ppqn = 3;  /* 4 PPQN */
    c->midi_clock_out = 1;
    c->send_cc = 1;
    c->cc_in = CC_IN_DEFAULT_BASE;
    c->cc_echo = 1;
    c->note_in = 1;
    c->keys_vel = 100;
    c->sys_channel = 16;
    c->synth = 1;
    c->jack_rate = 0;   /* 48 kHz: the jack's output stage blurs faster carriers */
    c->jack_level = 1;
}

static void clamp_scene(life_scene_t *s)
{
    for (int v = 0; v < LIFE_VOICES; ++v) {
        s->muted[v] = s->muted[v] ? 1 : 0;
        if (s->rate[v] >= LIFE_NUM_RATES) s->rate[v] = 4;
        if (s->order[v] >= TRAV_COUNT) s->order[v] = TRAV_FORWARD;
        if (s->pick[v] >= SEL_COUNT) s->pick[v] = SEL_FIRST;
        if (s->pitch[v] < -LIFE_PITCH_RANGE) s->pitch[v] = -LIFE_PITCH_RANGE;
        if (s->pitch[v] > LIFE_PITCH_RANGE) s->pitch[v] = LIFE_PITCH_RANGE;
        if (s->length[v] < 10) s->length[v] = 10;
        if (s->length[v] > 100) s->length[v] = 100;
        if (s->accent[v] > 100) s->accent[v] = 60;
        if (s->chance[v] > 100) s->chance[v] = 0;
        if (s->ratchet[v] > 100) s->ratchet[v] = 0;
        if (s->tie[v] > 100) s->tie[v] = 0;
        if (s->every[v] > 100) s->every[v] = 0;
        if (s->channel[v] < 1 || s->channel[v] > 16) s->channel[v] = (uint8_t)(v + 1);
    }
    for (int i = 0; i < LIFE_CELLS; ++i) s->world.cell[i] = s->world.cell[i] ? 1 : 0;
    if (s->gen_rate >= LIFE_NUM_RATES) s->gen_rate = 8;
    if (s->floor > 64) s->floor = 12;
    if (s->seed_amount < 1 || s->seed_amount > 64) s->seed_amount = 10;
    if (s->stall > 32) s->stall = 4;
    s->freeze = s->freeze ? 1 : 0;
    if (s->rule >= LIFE_NUM_RULESETS) s->rule = 0;
    if (s->swing > 100) s->swing = 0;
    if (s->swing_pattern >= SWING_PATTERNS) s->swing_pattern = 0;
    if (s->loop_len >= LIFE_NUM_LOOPS) s->loop_len = 0;
    if (s->bpm < LIFE_BPM_MIN || s->bpm > LIFE_BPM_MAX) s->bpm = 120;
    for (int v = 0; v < LIFE_VOICES; ++v) {
        if (s->sound[v] >= pk_nsounds()) s->sound[v] = 0;
        if (s->shape[v] < -100 || s->shape[v] > 100) s->shape[v] = 0;
        if (s->attack[v] > 100) s->attack[v] = 0;
        if (s->decay[v] > 100) s->decay[v] = 50;
        if (s->sustain[v] > 100) s->sustain[v] = 50;
        if (s->release[v] > 100) s->release[v] = 20;
        if (s->level[v] > 100) s->level[v] = 70;
    }
    if (s->reverb > 100) s->reverb = 25;
    if (s->space > 100) s->space = 50;
    if (s->echo > 100) s->echo = 15;
    if (s->echo_time >= SYNTH_ECHO_TIMES) s->echo_time = 2;
}

void engine_clamp_settings(life_settings_t *c)
{
    if (c->root > 11) c->root = 0;
    if (c->scale >= LIFE_NUM_SCALES) c->scale = 9;
    if (c->octave < 1 || c->octave > 7) c->octave = 3;
    if (c->ports >= PORTS_COUNT) c->ports = PORTS_BOTH;
    if (c->cv_range >= CVR_COUNT) c->cv_range = CVR_0_5;
    c->gate_10v = c->gate_10v ? 1 : 0;
    if (c->clock_src >= CLK_COUNT) c->clock_src = CLK_INTERNAL;
    if (c->clock_in_ppqn > 3) c->clock_in_ppqn = 2;
    if (c->clock_out_ppqn > 4) c->clock_out_ppqn = 3;
    c->midi_clock_out = c->midi_clock_out ? 1 : 0;
    c->send_cc = c->send_cc ? 1 : 0;
    if (c->cc_in > 127 - (CC_PARAM_COUNT - 1)) c->cc_in = 0;
    c->cc_echo = c->cc_echo ? 1 : 0;
    c->cv_world = c->cv_world ? 1 : 0;
    c->note_in = c->note_in ? 1 : 0;
    if (c->keys_vel < 1 || c->keys_vel > 127) c->keys_vel = 100;
    if (c->sys_channel < 1 || c->sys_channel > 16) c->sys_channel = 16;
    if (c->synth > 3) c->synth = 1;
    if (c->jack_rate > 4) c->jack_rate = 0;
    if (c->jack_mode > 2) c->jack_mode = 0;
    if (c->jack_level > 2) c->jack_level = 1;
}

/* --- runtime ------------------------------------------------------------ */

static void reset_runtime(engine_t *e)
{
    for (int v = 0; v < LIFE_VOICES; ++v) {
        traversal_reset(&e->trav[v], (traversal_order_t)e->s.order[v], LIFE_W, 0x1000u + (unsigned)v * 977u);
        selection_reset(&e->sel[v], 0x2000u + (unsigned)v * 613u);
        chance_reset(&e->chance_st[v], 0x3000u + (unsigned)v * 271u);
        voice_notes_init(&e->notes[v]);
        e->note_channel[v] = (uint8_t)(e->s.channel[v] - 1);
        e->rat_left[v] = 0;
        e->last_played[v] = 0;
        e->voice_dev[v] = 0;
        e->fresh[v] = true;
        e->resync[v] = false;
    }
    life_clear(&e->prev_world);
    life_respawn_init(&e->respawn, 0x5eed1234u);
    e->last_stats.alive = life_population(&e->s.world);
    e->last_stats.births = e->last_stats.deaths = 0;
    e->last_stats.unchanged = LIFE_CELLS;
    loop_buf_init(&e->loop_buf);
    e->loop_state = e->s.loop_len ? LOOP_ARMED : LOOP_OFF;
    e->sim_cc_primed = false;
}

void engine_init(engine_t *e, const engine_sink_t *sink, void *ctx)
{
    memset(e, 0, sizeof(*e));
    e->sink = sink;
    e->ctx = ctx;
    engine_default_scene(&e->s);
    engine_default_settings(&e->cfg);
    e->us_per_qn = 500000;
    memset(e->key_note, 0xFF, sizeof(e->key_note));
    reset_runtime(e);
    /* An empty Game of Life stays empty forever, so start with something. */
    life_respawn_apply(&e->s.world, &e->respawn, 60);
}

void engine_scene_loaded(engine_t *e)
{
    engine_release_all(e);
    clamp_scene(&e->s);
    reset_runtime(e);
    e->solo_mask = 0;
}

/* --- small helpers ------------------------------------------------------ */

uint16_t engine_scale_mask(const engine_t *e)
{
    return life_scale_masks[e->cfg.scale < LIFE_NUM_SCALES ? e->cfg.scale : 0];
}

int engine_root_note(const engine_t *e)
{
    return (int)e->cfg.octave * 12 + (int)(e->cfg.root % 12);
}

bool engine_voice_audible(const engine_t *e, int v)
{
    if (e->s.muted[v]) return false;
    if (e->solo_mask && !(e->solo_mask & (1u << v))) return false;
    return true;
}

int engine_voice_column(const engine_t *e, int v)
{
    return traversal_position(&e->trav[v], LIFE_W);
}

static void note_on(engine_t *e, int v, int note, int vel)
{
    if (e->sink && e->sink->note_on) e->sink->note_on(e->ctx, v, e->note_channel[v], note, vel);
}

static void note_off(engine_t *e, int v, int note)
{
    if (e->sink && e->sink->note_off) e->sink->note_off(e->ctx, v, e->note_channel[v], note);
}

static void send_cc(engine_t *e, int cc, int value)
{
    if (e->sink && e->sink->cc) e->sink->cc(e->ctx, e->cfg.sys_channel - 1, cc, value);
}

/* The one way a voice's notes end early. */
static void release_voice(engine_t *e, int v)
{
    unsigned char released[LIFE_MAX_HELD];
    e->rat_left[v] = 0;
    int n = voice_release_all(&e->notes[v], released);
    for (int i = 0; i < n; ++i) note_off(e, v, released[i]);
    e->last_played[v] = 0;
    e->note_channel[v] = (uint8_t)(e->s.channel[v] - 1);
}

void engine_release_all(engine_t *e)
{
    for (int v = 0; v < LIFE_VOICES; ++v) release_voice(e, v);
    engine_keys_release(e);
}

void engine_panic(engine_t *e)
{
    engine_release_all(e);
}

static int64_t div_index(int64_t phase, const life_rate_t *r)
{
    /* floor(phase * num / (den * 65536)), phase never negative here */
    if (phase < 0) return -1;
    return (phase * r->num) / ((int64_t)r->den * PHASE_QN);
}

static uint32_t step_us_for(const engine_t *e, int rate)
{
    const life_rate_t *r = &life_rates[rate];
    uint64_t us = (uint64_t)e->us_per_qn * (uint64_t)r->den / (uint64_t)r->num;
    if (us < 1000) us = 1000;
    if (us > 60000000u) us = 60000000u;
    return (uint32_t)us;
}

void engine_set_us_per_qn(engine_t *e, uint32_t us)
{
    if (us < 100000) us = 100000;       /* 600 BPM */
    if (us > 6000000) us = 6000000;     /* 10 BPM */
    e->us_per_qn = us;
}

/* --- the world ---------------------------------------------------------- */

static void send_sim_cc(engine_t *e, int idx, int cc, int value)
{
    if (value < 0) value = 0;
    if (value > 127) value = 127;
    if (e->sim_cc_primed && e->sim_cc_last[idx] == (uint8_t)value) return;
    e->sim_cc_last[idx] = (uint8_t)value;
    send_cc(e, cc, value);
}

static void step_generation(engine_t *e)
{
    life_stats_t st;
    e->prev_world = e->s.world;
    life_step_rule(&e->s.world, &e->scratch, &st, e->s.rule);
    e->s.world = e->scratch;
    e->last_stats = st;

    if (life_respawn_tick(&e->respawn, &st, e->s.floor, e->s.stall))
        life_respawn_apply(&e->s.world, &e->respawn, e->s.seed_amount);

    if (e->cfg.send_cc) {
        send_sim_cc(e, 0, SIM_CC_DENSITY, st.alive * 127 / LIFE_CELLS);
        send_sim_cc(e, 1, SIM_CC_BIRTHS, st.births * 127 / 64);
        send_sim_cc(e, 2, SIM_CC_DEATHS, st.deaths * 127 / 64);
        send_sim_cc(e, 3, SIM_CC_STABILITY, st.unchanged * 127 / LIFE_CELLS);
        for (int v = 0; v < LIFE_VOICES; ++v)
            send_sim_cc(e, 4 + v, SIM_CC_VOICE + v, e->voice_dev[v]);
        e->sim_cc_primed = true;
    }
    if (e->sink && e->sink->world) e->sink->world(e->ctx, &st);
}

/* --- the voices --------------------------------------------------------- */

static void fire_voice(engine_t *e, int v, uint32_t now)
{
    life_scene_t *s = &e->s;

    /* Every Nth crossing: a voice sitting this pass out does not consult the world. */
    if (!chance_pass_ok(s->every[v], &e->chance_st[v])) { e->last_played[v] = 0; return; }

    int col = traversal_position(&e->trav[v], LIFE_W);
    uint16_t col_mask = life_column_mask(&s->world, col);
    int prev = e->sel[v].prev_row;
    uint16_t chosen = selection_pick(&e->sel[v], col_mask, (selection_rule_t)s->pick[v]);

    e->last_played[v] = chosen;
    e->played_at_us[v] = now;
    if (!chosen) return;   /* an empty column is a rest */

    e->voice_dev[v] = (uint8_t)selection_deviation(&e->sel[v], prev);

    uint32_t step_us = step_us_for(e, s->rate[v]);
    int ticks = voice_length_ticks((int)step_us, s->length[v]);
    e->rat_left[v] = 0;

    /* A channel change takes effect between notes, never under a held one. */
    if (!voice_num_held(&e->notes[v])) e->note_channel[v] = (uint8_t)(s->channel[v] - 1);

    /* Lowest pitch first, so CV (which carries the lowest note) settles first. */
    for (int y = LIFE_H - 1; y >= 0; --y) {
        if (!(chosen & (1u << y))) continue;
        int degree = (15 - y) + s->pitch[v];
        int note = life_degree_to_note(degree, engine_root_note(e), engine_scale_mask(e));
        int n = life_neighbours(&s->world, col, y);

        if (!chance_should_fire(s->chance[v], n, &e->chance_st[v])) continue;

        int survived = e->prev_world.cell[y * LIFE_W + col] ? 1 : 0;
        if (voice_num_held(&e->notes[v]) && chance_should_tie(s->tie[v], survived, &e->chance_st[v])) {
            for (int i = 0; i < LIFE_MAX_HELD; ++i)
                if (e->notes[v].held[i].active) e->notes[v].held[i].ticks_left = ticks;
            continue;
        }

        int depth = s->accent[v];
        int velocity = 100 - (depth * 32) / 100 + (n * 7 * depth) / 100;
        if (velocity < 1) velocity = 1;
        if (velocity > 127) velocity = 127;

        /* A re-armed note that is already sounding is struck again: end it first
           so the receiver sees a new note rather than two note-ons. */
        bool was_held = false;
        for (int i = 0; i < LIFE_MAX_HELD; ++i)
            if (e->notes[v].held[i].active && e->notes[v].held[i].note == note) was_held = true;
        if (voice_arm(&e->notes[v], note, velocity, ticks) >= 0) {
            if (was_held) note_off(e, v, note);
            note_on(e, v, note, velocity);

            /* Crowding rolls the note, single-note picks only. */
            if (s->pick[v] != SEL_ALL) {
                int reps = chance_ratchets(s->ratchet[v], n);
                if (reps > 1) {
                    e->rat_left[v] = (uint8_t)(reps - 1);
                    e->rat_gap_us[v] = step_us / (uint32_t)reps;
                    e->rat_next_us[v] = now + e->rat_gap_us[v];
                    e->rat_note[v] = (uint8_t)note;
                    e->rat_vel[v] = (uint8_t)velocity;
                }
            }
        }
    }
}

static void expire_notes(engine_t *e, uint32_t now)
{
    if (!e->have_now) { e->last_now_us = now; e->have_now = true; }
    int delta = (int)(now - e->last_now_us);
    e->last_now_us = now;
    if (delta <= 0) return;
    for (int v = 0; v < LIFE_VOICES; ++v) {
        unsigned char released[LIFE_MAX_HELD];
        int n = voice_tick(&e->notes[v], delta, released);
        for (int i = 0; i < n; ++i) note_off(e, v, released[i]);
    }
}

void engine_start(engine_t *e, int64_t phase)
{
    if (phase < 0) phase = 0;
    e->playing = true;
    int64_t swung = swing_warp(phase, e->s.swing_pattern, e->s.swing);
    for (int v = 0; v < LIFE_VOICES; ++v) {
        e->last_index[v] = div_index(swung, &life_rates[e->s.rate[v]]) - 1;
        e->fresh[v] = true;
        e->resync[v] = false;
    }
    /* The world as it stands plays first; it evolves at the next generation edge. */
    e->gen_last = div_index(phase, &life_rates[e->s.gen_rate]);
    e->generation = (uint32_t)e->gen_last;
    if (e->loop_state != LOOP_OFF) e->loop_state = LOOP_ARMED;
}

void engine_stop(engine_t *e)
{
    e->playing = false;
    for (int v = 0; v < LIFE_VOICES; ++v) release_voice(e, v);
}

void engine_update(engine_t *e, int64_t phase, uint32_t now)
{
    /* Expire first, so a note ending as the next begins frees its slot. */
    expire_notes(e, now);

    if (e->step_once) {
        e->step_once = false;
        step_generation(e);
    }

    if (!e->playing) return;

    const life_rate_t *gr = &life_rates[e->s.gen_rate];
    int64_t gidx = div_index(phase, gr);
    int64_t gedges = gidx - e->gen_last;
    if (gedges < 0) { e->gen_last = gidx; gedges = 0; }   /* the rate changed */
    if (gedges > 0) {
        e->gen_last = gidx;
        if (!e->s.freeze) {
            if (gedges > LIFE_MAX_CATCHUP) gedges = LIFE_MAX_CATCHUP;
            for (int64_t i = 0; i < gedges; ++i) {
                step_generation(e);
                e->loop_state = (uint8_t)loop_on_generation(
                    &e->loop_buf, e->loop_state, life_loop_lens[e->s.loop_len],
                    (unsigned int)(gidx - (gedges - 1 - i)), &e->s.world, &e->respawn, &e->prev_world);
            }
        }
        e->generation = (uint32_t)gidx;
    }

    /* Ratchets land between edges, so they get their own pass. */
    for (int v = 0; v < LIFE_VOICES; ++v) {
        if (!e->rat_left[v]) continue;
        if (!engine_voice_audible(e, v)) { e->rat_left[v] = 0; continue; }
        if ((int32_t)(now - e->rat_next_us[v]) < 0) continue;
        int ticks = voice_length_ticks((int)e->rat_gap_us[v], e->s.length[v]);
        bool was_held = false;
        for (int i = 0; i < LIFE_MAX_HELD; ++i)
            if (e->notes[v].held[i].active && e->notes[v].held[i].note == e->rat_note[v]) was_held = true;
        if (voice_arm(&e->notes[v], e->rat_note[v], e->rat_vel[v], ticks) >= 0) {
            if (was_held) note_off(e, v, e->rat_note[v]);
            note_on(e, v, e->rat_note[v], e->rat_vel[v]);
        }
        e->rat_next_us[v] += e->rat_gap_us[v];
        --e->rat_left[v];
    }

    int64_t swung = swing_warp(phase, e->s.swing_pattern, e->s.swing);
    for (int v = 0; v < LIFE_VOICES; ++v) {
        const life_rate_t *r = &life_rates[e->s.rate[v]];
        int64_t idx = div_index(swung, r);
        if (e->resync[v]) {
            e->resync[v] = false;
            e->last_index[v] = idx;
            continue;
        }
        int64_t edges = idx - e->last_index[v];
        if (edges <= 0) {
            if (edges < 0) e->last_index[v] = idx;
            continue;
        }
        e->last_index[v] = idx;

        /* Everything up to the audibility check runs while muted, so an unmuted
           voice drops back in where it would have been. */
        if (e->fresh[v]) {
            e->fresh[v] = false;
            traversal_seek(&e->trav[v], (traversal_order_t)e->s.order[v], LIFE_W, (unsigned)idx);
        } else {
            int steps = edges > LIFE_MAX_CATCHUP ? LIFE_MAX_CATCHUP : (int)edges;
            for (int i = 0; i < steps; ++i) {
                int before = traversal_position(&e->trav[v], LIFE_W);
                int after = traversal_advance(&e->trav[v], (traversal_order_t)e->s.order[v], LIFE_W);
                if (after <= before) ++e->chance_st[v].pass;   /* wrapping is one crossing */
            }
        }

        if (!engine_voice_audible(e, v)) {
            if (voice_num_held(&e->notes[v])) release_voice(e, v);
            e->rat_left[v] = 0;
            e->last_played[v] = 0;
            continue;
        }
        fire_voice(e, v, now);
    }
}

/* --- actions ------------------------------------------------------------ */

void engine_toggle_cell(engine_t *e, int x, int y) { life_toggle(&e->s.world, x, y); }
void engine_clear(engine_t *e) { life_clear(&e->s.world); }
void engine_seed(engine_t *e) { life_respawn_apply(&e->s.world, &e->respawn, e->s.seed_amount); }

void engine_fresh_world(engine_t *e)
{
    life_clear(&e->s.world);
    life_respawn_apply(&e->s.world, &e->respawn, 60);
}

void engine_request_step(engine_t *e) { e->step_once = true; }
void engine_set_freeze(engine_t *e, bool on) { e->s.freeze = on ? 1 : 0; }

void engine_set_mute(engine_t *e, int v, bool on)
{
    e->s.muted[v] = on ? 1 : 0;
    if (!engine_voice_audible(e, v)) release_voice(e, v);
}

void engine_toggle_solo(engine_t *e, int v)
{
    e->solo_mask ^= (uint8_t)(1u << v);
    for (int i = 0; i < LIFE_VOICES; ++i)
        if (!engine_voice_audible(e, i)) release_voice(e, i);
}

void engine_set_rate(engine_t *e, int v, int rate)
{
    if (rate < 0) rate = 0;
    if (rate >= LIFE_NUM_RATES) rate = LIFE_NUM_RATES - 1;
    if (e->s.rate[v] == rate) return;
    release_voice(e, v);   /* held notes were timed for the old step */
    e->s.rate[v] = (uint8_t)rate;
    e->resync[v] = true;
}

void engine_set_channel(engine_t *e, int v, int channel)
{
    if (channel < 1) channel = 1;
    if (channel > 16) channel = 16;
    if (e->s.channel[v] == channel) return;
    release_voice(e, v);
    e->s.channel[v] = (uint8_t)channel;
    e->note_channel[v] = (uint8_t)(channel - 1);
}

void engine_set_loop(engine_t *e, int len_index)
{
    if (len_index < 0) len_index = 0;
    if (len_index >= LIFE_NUM_LOOPS) len_index = LIFE_NUM_LOOPS - 1;
    if (len_index == 0) {
        /* leaving needs no alignment, so off is immediate */
        e->s.loop_len = 0;
        e->loop_state = LOOP_OFF;
    } else if (len_index != e->s.loop_len || e->loop_state == LOOP_OFF) {
        e->s.loop_len = (uint8_t)len_index;
        e->loop_state = LOOP_ARMED;
    }
}

/* While locked the last N generations ARE the loop, so taking it again means
   running free for one length, then locking onto that. */
void engine_loop_tap(engine_t *e)
{
    if (!e->s.loop_len) return;
    switch (e->loop_state) {
    case LOOP_LOCKED: e->loop_state = LOOP_RETAKE; break;
    case LOOP_ARMED:  e->loop_state = LOOP_OFF;    break;
    case LOOP_RETAKE: e->loop_state = LOOP_ARMED;  break;
    default:          e->loop_state = LOOP_ARMED;  break;
    }
}

/* --- keyboard ----------------------------------------------------------- */

/* Each column is a string one degree above the one to its left; pitch rises
   one degree per pad going up a column. Bottom-left is the voice's lowest. */
int engine_key_note(const engine_t *e, int v, int x, int y)
{
    int degree = x + (7 - y) + e->s.pitch[v];
    return life_degree_to_note(degree, engine_root_note(e), engine_scale_mask(e));
}

void engine_key_on(engine_t *e, int v, int x, int y)
{
    if (x < 0 || x > 15 || y < 0 || y > 7) return;
    int pad = y * 16 + x;
    if (e->key_note[pad] != 0xFF) return;
    int note = engine_key_note(e, v, x, y);
    /* a pad already sounding this note from another pad would be cut short by
       either release, so the note is shared: only the first pad sounds it */
    for (int i = 0; i < 16 * 8; ++i)
        if (e->key_note[i] == note) { e->key_note[pad] = 0xFE; return; }
    e->key_note[pad] = (uint8_t)note;
    e->key_voice[pad] = (uint8_t)v;
    e->key_channel[pad] = (uint8_t)(e->s.channel[v] - 1);
    if (e->sink && e->sink->note_on)
        e->sink->note_on(e->ctx, v, e->key_channel[pad], note, e->cfg.keys_vel);
}

void engine_key_off(engine_t *e, int x, int y)
{
    if (x < 0 || x > 15 || y < 0 || y > 7) return;
    int pad = y * 16 + x;
    uint8_t note = e->key_note[pad];
    e->key_note[pad] = 0xFF;
    if (note >= 0x80) return;
    if (e->sink && e->sink->note_off) e->sink->note_off(e->ctx, e->key_voice[pad], e->key_channel[pad], note);
}

void engine_keys_release(engine_t *e)
{
    for (int pad = 0; pad < 16 * 8; ++pad)
        if (e->key_note[pad] != 0xFF) engine_key_off(e, pad % 16, pad / 16);
}

/* --- MIDI in ------------------------------------------------------------ */

/* A played note draws a cell: the note picks the row (snapping to the nearest
   degree) and a write head moves one column per note. */
void engine_midi_note(engine_t *e, int note)
{
    if (!e->cfg.note_in) return;
    int degree = life_note_to_degree(note, engine_root_note(e), engine_scale_mask(e));
    int row = 15 - degree;
    if (row < 0 || row >= LIFE_H) return;
    life_set(&e->s.world, e->note_write_x, row, 1);
    e->note_write_x = (uint8_t)((e->note_write_x + 1) & (LIFE_W - 1));
}

static void apply_cc(engine_t *e, int p, int v)
{
    int prev = e->cc_in_last[p];
    e->cc_in_last[p] = (uint8_t)v;
    life_scene_t *s = &e->s;

    int voice = cc_voice_for_param(p);
    if (voice >= 0) {
        switch (cc_group_for_param(p)) {
        case 0: engine_set_mute(e, voice, v >= 64); return;
        case 1: engine_set_rate(e, voice, cc_to_index(v, LIFE_NUM_RATES)); return;
        case 2: s->pick[voice] = (uint8_t)cc_to_index(v, SEL_COUNT); return;
        case 3: s->order[voice] = (uint8_t)cc_to_index(v, TRAV_COUNT); return;
        case 4: s->pitch[voice] = (int8_t)cc_to_range(v, -LIFE_PITCH_RANGE, LIFE_PITCH_RANGE); return;
        case 5: s->length[voice] = (uint8_t)(cc_to_range(v, 1, 10) * 10); return;
        default: return;
        }
    }

    switch (p) {
    case CC_KEY: e->cfg.root = (uint8_t)cc_to_index(v, 12); break;
    case CC_SCALE: e->cfg.scale = (uint8_t)cc_to_index(v, LIFE_NUM_SCALES); break;
    case CC_OCTAVE: e->cfg.octave = (uint8_t)cc_to_range(v, 1, 7); break;
    case CC_GEN_RATE: s->gen_rate = (uint8_t)cc_to_index(v, LIFE_NUM_RATES); break;
    case CC_FLOOR: s->floor = (uint8_t)cc_to_range(v, 0, 64); break;
    case CC_SEED_AMOUNT: s->seed_amount = (uint8_t)cc_to_range(v, 1, 64); break;
    case CC_STALL: s->stall = (uint8_t)cc_to_range(v, 0, 32); break;
    case CC_FREEZE: s->freeze = v >= 64 ? 1 : 0; break;
    case CC_CLEAR: if (cc_is_press(prev, v)) engine_clear(e); break;
    case CC_SEED_NOW: if (cc_is_press(prev, v)) engine_seed(e); break;
    case CC_STEP: if (cc_is_press(prev, v)) engine_request_step(e); break;
    default: break;
    }
}

/* The controller value for a parameter's current setting; the mirror of
   apply_cc. -1 for the momentary controls, which have no state. */
static int cc_current_value(const engine_t *e, int p)
{
    const life_scene_t *s = &e->s;
    int voice = cc_voice_for_param(p);
    if (voice >= 0) {
        switch (cc_group_for_param(p)) {
        case 0: return s->muted[voice] ? 127 : 0;
        case 1: return cc_from_index(s->rate[voice], LIFE_NUM_RATES);
        case 2: return cc_from_index(s->pick[voice], SEL_COUNT);
        case 3: return cc_from_index(s->order[voice], TRAV_COUNT);
        case 4: return cc_from_range(s->pitch[voice], -LIFE_PITCH_RANGE, LIFE_PITCH_RANGE);
        case 5: return cc_from_range(s->length[voice] / 10, 1, 10);
        default: return 0;
        }
    }
    switch (p) {
    case CC_KEY: return cc_from_index(e->cfg.root, 12);
    case CC_SCALE: return cc_from_index(e->cfg.scale, LIFE_NUM_SCALES);
    case CC_OCTAVE: return cc_from_range(e->cfg.octave, 1, 7);
    case CC_GEN_RATE: return cc_from_index(s->gen_rate, LIFE_NUM_RATES);
    case CC_FLOOR: return cc_from_range(s->floor, 0, 64);
    case CC_SEED_AMOUNT: return cc_from_range(s->seed_amount, 1, 64);
    case CC_STALL: return cc_from_range(s->stall, 0, 32);
    case CC_FREEZE: return s->freeze ? 127 : 0;
    default: return -1;
    }
}

void engine_midi_cc(engine_t *e, int channel, int cc, int value)
{
    if (channel != e->cfg.sys_channel - 1) return;
    int p = cc_param_for_number(cc, e->cfg.cc_in);
    if (p < 0) return;
    apply_cc(e, p, value);
    /* The sender already knows: do not echo it back. */
    int now = cc_current_value(e, p);
    if (now >= 0) e->cc_out_last[p] = (uint8_t)now;
}

void engine_send_param_ccs(engine_t *e)
{
    if (!e->cfg.cc_echo || !e->cfg.cc_in) return;
    for (int p = 0; p < CC_PARAM_COUNT; ++p) {
        int v = cc_current_value(e, p);
        if (v < 0) continue;
        if (e->cc_out_primed && e->cc_out_last[p] == (uint8_t)v) continue;
        e->cc_out_last[p] = (uint8_t)v;
        send_cc(e, e->cfg.cc_in + p, v);
    }
    e->cc_out_primed = true;
}
