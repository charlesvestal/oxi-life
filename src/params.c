#include "params.h"

#include <stdio.h>
#include <string.h>

#include "swing.h"
#include "synth/pk.h"
#include "synth/synth.h"
#include "transport.h"

const page_t pages[] = {
    { "HOME",    GROUP_GLOBAL, { P_TEMPO, P_SWING, P_SCALE, P_ROOT } },
    { "WORLD",   GROUP_GLOBAL, { P_GEN_RATE, P_RULE, P_LOOP, P_OCTAVE } },
    { "ALIVE",   GROUP_GLOBAL, { P_FLOOR, P_SEED_AMOUNT, P_STALL, P_SWING_PATTERN } },
    { "FX",      GROUP_GLOBAL, { P_REVERB, P_SPACE, P_ECHO, P_ECHO_TIME } },
    { "PLAY",    GROUP_VOICE,  { P_RATE, P_PICK, P_ORDER, P_PITCH } },
    { "SHAPE",   GROUP_VOICE,  { P_LENGTH, P_ACCENT, P_CHANNEL, P_EVERY } },
    { "CHANCE",  GROUP_VOICE,  { P_CHANCE, P_RATCHET, P_TIE, P_KEYS_VEL } },
    { "SOUND",   GROUP_VOICE,  { P_SOUND, P_SHAPE, P_LEVEL, P_NONE } },
    { "ENV",     GROUP_VOICE,  { P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE } },
    { "OUTPUT",  GROUP_CONFIG, { P_PORTS, P_CV_RANGE, P_GATE_LEVEL, P_CV_WORLD } },
    { "CLOCK",   GROUP_CONFIG, { P_CLOCK_SRC, P_CLOCK_IN, P_CLOCK_OUT, P_MIDI_CLOCK } },
    { "CONTROL", GROUP_CONFIG, { P_SIM_CC, P_CC_IN, P_CC_ECHO, P_NOTE_IN } },
    { "AUDIO",   GROUP_CONFIG, { P_SYNTH, P_JACK_RATE, P_JACK_LEVEL, P_JACK_MODE } },
    { "SYSTEM",  GROUP_CONFIG, { P_SYS_CHANNEL, P_SAVE_SETTINGS, P_BOOTLOADER, P_NONE } },
};
#define PAGE_COUNT ((int)(sizeof(pages) / sizeof(pages[0])))

int pages_in_group(int group)
{
    int n = 0;
    for (int i = 0; i < PAGE_COUNT; ++i) n += pages[i].group == group;
    return n;
}

const page_t *page_get(int group, int index)
{
    for (int i = 0; i < PAGE_COUNT; ++i)
        if (pages[i].group == group && index-- == 0) return &pages[i];
    return &pages[0];
}

typedef struct {
    const char *label;
    short min, max, def;
} param_info_t;

static const param_info_t info[P_COUNT] = {
    [P_NONE]          = { "",      0, 0, 0 },
    [P_TEMPO]         = { "TEMPO", LIFE_BPM_MIN, LIFE_BPM_MAX, 120 },
    [P_SWING]         = { "SWING", 0, 100, 0 },
    [P_SCALE]         = { "SCALE", 0, LIFE_NUM_SCALES - 1, 9 },
    [P_ROOT]          = { "ROOT",  0, 11, 0 },
    [P_GEN_RATE]      = { "GEN",   0, LIFE_NUM_RATES - 1, 8 },
    [P_RULE]          = { "RULE",  0, LIFE_NUM_RULESETS - 1, 0 },
    [P_LOOP]          = { "LOOP",  0, LIFE_NUM_LOOPS - 1, 0 },
    [P_OCTAVE]        = { "OCT",   1, 7, 3 },
    [P_FLOOR]         = { "FLOOR", 0, 64, 12 },
    [P_SEED_AMOUNT]   = { "SEED",  1, 64, 10 },
    [P_STALL]         = { "STALL", 0, 32, 4 },
    [P_SWING_PATTERN] = { "SHUFL", 0, SWING_PATTERNS - 1, 0 },
    [P_RATE]          = { "RATE",  0, LIFE_NUM_RATES - 1, 4 },
    [P_PICK]          = { "PICK",  0, SEL_COUNT - 1, 0 },
    [P_ORDER]         = { "ORDER", 0, TRAV_COUNT - 1, 0 },
    [P_PITCH]         = { "PITCH", -LIFE_PITCH_RANGE, LIFE_PITCH_RANGE, 0 },
    [P_LENGTH]        = { "LEN",   1, 10, 6 },
    [P_ACCENT]        = { "ACCNT", 0, 100, 60 },
    [P_CHANNEL]       = { "CHAN",  1, 16, 1 },
    [P_EVERY]         = { "EVERY", 1, 4, 1 },
    [P_CHANCE]        = { "SKIP",  0, 100, 0 },
    [P_RATCHET]       = { "RATCH", 0, 100, 0 },
    [P_TIE]           = { "TIE",   0, 100, 0 },
    [P_KEYS_VEL]      = { "KEYVL", 1, 127, 100 },
    [P_SOUND]         = { "SOUND", 0, 9, 0 },
    [P_SHAPE]         = { "SHAPE", -100, 100, 0 },
    [P_LEVEL]         = { "LEVEL", 0, 100, 80 },
    [P_ATTACK]        = { "ATTCK", 0, 100, 0 },
    [P_DECAY]         = { "DECAY", 0, 100, 40 },
    [P_SUSTAIN]       = { "SUST",  0, 100, 50 },
    [P_RELEASE]       = { "REL",   0, 100, 20 },
    [P_REVERB]        = { "REVRB", 0, 100, 25 },
    [P_SPACE]         = { "SPACE", 0, 100, 50 },
    [P_ECHO]          = { "ECHO",  0, 100, 15 },
    [P_ECHO_TIME]     = { "TIME",  0, SYNTH_ECHO_TIMES - 1, 2 },
    [P_SYNTH]         = { "SYNTH", 0, 3, 1 },
    [P_JACK_RATE]     = { "CARRY", 0, 4, 0 },
    [P_JACK_MODE]     = { "MODE",  0, 2, 0 },
    [P_JACK_LEVEL]    = { "J LVL", 0, 2, 1 },
    [P_PORTS]         = { "MIDI",  0, PORTS_COUNT - 1, PORTS_BOTH },
    [P_CV_RANGE]      = { "CV",    0, CVR_COUNT - 1, CVR_0_5 },
    [P_GATE_LEVEL]    = { "GATE",  0, 1, 0 },
    [P_CV_WORLD]      = { "CV5-8", 0, 1, 0 },
    [P_CLOCK_SRC]     = { "SOURCE", 0, CLK_COUNT - 1, CLK_INTERNAL },
    [P_CLOCK_IN]      = { "IN PQ", 0, CLOCK_PPQN_COUNT - 1, 2 },
    [P_CLOCK_OUT]     = { "OUTPQ", 0, CLOCK_PPQN_COUNT, 3 },
    [P_MIDI_CLOCK]    = { "MCLK",  0, 1, 1 },
    [P_SIM_CC]        = { "SIMCC", 0, 1, 1 },
    [P_CC_IN]         = { "CC IN", 0, 127 - (CC_PARAM_COUNT - 1), CC_IN_DEFAULT_BASE },
    [P_CC_ECHO]       = { "ECHO",  0, 1, 1 },
    [P_NOTE_IN]       = { "NOTES", 0, 1, 1 },
    [P_SYS_CHANNEL]   = { "SYSCH", 1, 16, 16 },
    [P_SAVE_SETTINGS] = { "SAVE",  0, 0, 0 },
    [P_BOOTLOADER]    = { "BOOT",  0, 0, 0 },
};

const char *param_label(param_t p) { return p < P_COUNT ? info[p].label : ""; }
int param_min(param_t p) { return p < P_COUNT ? info[p].min : 0; }
int param_max(param_t p) { return p < P_COUNT ? info[p].max : 0; }
bool param_is_action(param_t p) { return p == P_SAVE_SETTINGS || p == P_BOOTLOADER; }

int param_default(param_t p)
{
    return p < P_COUNT ? info[p].def : 0;
}

int param_reset_value(const engine_t *e, param_t p, int v)
{
    if (p == P_SHAPE || p == P_ATTACK || p == P_DECAY || p == P_SUSTAIN || p == P_RELEASE) {
        life_scene_t s;
        engine_pick_sound(&s, 0, e->s.sound[v < 0 || v >= LIFE_VOICES ? 0 : v]);
        switch (p) {
        case P_SHAPE: return s.shape[0];
        case P_ATTACK: return s.attack[0];
        case P_DECAY: return s.decay[0];
        case P_SUSTAIN: return s.sustain[0];
        default: return s.release[0];
        }
    }
    if (p == P_SOUND) return e->s.sound[v < 0 || v >= LIFE_VOICES ? 0 : v];
    return param_default(p);
}

static const uint8_t every_values[4] = { 0, 34, 67, 100 };

int param_get(const engine_t *e, param_t p, int v)
{
    const life_scene_t *s = &e->s;
    const life_settings_t *c = &e->cfg;
    if (v < 0 || v >= LIFE_VOICES) v = 0;
    switch (p) {
    case P_TEMPO: return s->bpm;
    case P_SWING: return s->swing;
    case P_SCALE: return c->scale;
    case P_ROOT: return c->root;
    case P_GEN_RATE: return s->gen_rate;
    case P_RULE: return s->rule;
    case P_LOOP: return s->loop_len;
    case P_OCTAVE: return c->octave;
    case P_FLOOR: return s->floor;
    case P_SEED_AMOUNT: return s->seed_amount;
    case P_STALL: return s->stall;
    case P_SWING_PATTERN: return s->swing_pattern;
    case P_RATE: return s->rate[v];
    case P_PICK: return s->pick[v];
    case P_ORDER: return s->order[v];
    case P_PITCH: return s->pitch[v];
    case P_LENGTH: return s->length[v] / 10;
    case P_ACCENT: return s->accent[v];
    case P_CHANNEL: return s->channel[v];
    case P_EVERY: return chance_pass_divisor(s->every[v]);
    case P_CHANCE: return s->chance[v];
    case P_RATCHET: return s->ratchet[v];
    case P_TIE: return s->tie[v];
    case P_KEYS_VEL: return c->keys_vel;
    case P_SOUND: return s->sound[v];
    case P_SHAPE: return s->shape[v];
    case P_LEVEL: return s->level[v];
    case P_ATTACK: return s->attack[v];
    case P_DECAY: return s->decay[v];
    case P_SUSTAIN: return s->sustain[v];
    case P_RELEASE: return s->release[v];
    case P_REVERB: return s->reverb;
    case P_SPACE: return s->space;
    case P_ECHO: return s->echo;
    case P_ECHO_TIME: return s->echo_time;
    case P_SYNTH: return c->synth;
    case P_JACK_RATE: return c->jack_rate;
    case P_JACK_LEVEL: return c->jack_level;
    case P_JACK_MODE: return c->jack_mode;
    case P_PORTS: return c->ports;
    case P_CV_RANGE: return c->cv_range;
    case P_GATE_LEVEL: return c->gate_10v;
    case P_CV_WORLD: return c->cv_world;
    case P_CLOCK_SRC: return c->clock_src;
    case P_CLOCK_IN: return c->clock_in_ppqn;
    case P_CLOCK_OUT: return c->clock_out_ppqn;
    case P_MIDI_CLOCK: return c->midi_clock_out;
    case P_SIM_CC: return c->send_cc;
    case P_CC_IN: return c->cc_in;
    case P_CC_ECHO: return c->cc_echo;
    case P_NOTE_IN: return c->note_in;
    case P_SYS_CHANNEL: return c->sys_channel;
    default: return 0;
    }
}

void param_set(engine_t *e, param_t p, int v, int value)
{
    life_scene_t *s = &e->s;
    life_settings_t *c = &e->cfg;
    if (p == P_NONE || p >= P_COUNT || param_is_action(p)) return;
    if (v < 0 || v >= LIFE_VOICES) v = 0;
    if (value < info[p].min) value = info[p].min;
    if (value > info[p].max) value = info[p].max;
    uint8_t u = (uint8_t)value;
    switch (p) {
    case P_TEMPO: s->bpm = (uint16_t)value; break;
    case P_SWING: s->swing = u; break;
    case P_SCALE: c->scale = u; break;
    case P_ROOT: c->root = u; break;
    case P_GEN_RATE: s->gen_rate = u; break;
    case P_RULE: s->rule = u; break;
    case P_LOOP: engine_set_loop(e, value); break;
    case P_OCTAVE: c->octave = u; break;
    case P_FLOOR: s->floor = u; break;
    case P_SEED_AMOUNT: s->seed_amount = u; break;
    case P_STALL: s->stall = u; break;
    case P_SWING_PATTERN: s->swing_pattern = u; break;
    case P_RATE: engine_set_rate(e, v, value); break;
    case P_PICK: s->pick[v] = u; break;
    case P_ORDER: s->order[v] = u; break;
    case P_PITCH: s->pitch[v] = (int8_t)value; break;
    case P_LENGTH: s->length[v] = (uint8_t)(value * 10); break;
    case P_ACCENT: s->accent[v] = u; break;
    case P_CHANNEL: engine_set_channel(e, v, value); break;
    case P_EVERY: s->every[v] = every_values[value - 1]; break;
    case P_CHANCE: s->chance[v] = u; break;
    case P_RATCHET: s->ratchet[v] = u; break;
    case P_TIE: s->tie[v] = u; break;
    case P_KEYS_VEL: c->keys_vel = u; break;
    case P_SOUND: engine_pick_sound(s, v, value); break;
    case P_SHAPE: s->shape[v] = (int8_t)value; break;
    case P_LEVEL: s->level[v] = u; break;
    case P_ATTACK: s->attack[v] = u; break;
    case P_DECAY: s->decay[v] = u; break;
    case P_SUSTAIN: s->sustain[v] = u; break;
    case P_RELEASE: s->release[v] = u; break;
    case P_REVERB: s->reverb = u; break;
    case P_SPACE: s->space = u; break;
    case P_ECHO: s->echo = u; break;
    case P_ECHO_TIME: s->echo_time = u; break;
    case P_SYNTH: c->synth = u; break;
    case P_JACK_RATE: c->jack_rate = u; break;
    case P_JACK_LEVEL: c->jack_level = u; break;
    case P_JACK_MODE: c->jack_mode = u; break;
    case P_PORTS: engine_panic(e); c->ports = u; break;
    case P_CV_RANGE: c->cv_range = u; break;
    case P_GATE_LEVEL: c->gate_10v = u; break;
    case P_CV_WORLD: c->cv_world = u; break;
    case P_CLOCK_SRC: c->clock_src = u; break;
    case P_CLOCK_IN: c->clock_in_ppqn = u; break;
    case P_CLOCK_OUT: c->clock_out_ppqn = u; break;
    case P_MIDI_CLOCK: c->midi_clock_out = u; break;
    case P_SIM_CC: c->send_cc = u; break;
    case P_CC_IN: c->cc_in = u; break;
    case P_CC_ECHO: c->cc_echo = u; break;
    case P_NOTE_IN: c->note_in = u; break;
    case P_SYS_CHANNEL: c->sys_channel = u; break;
    default: break;
    }
}

static const char *const note_names[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B",
};
static const char *const off_on[2] = { "OFF", "ON" };
static const char *const echo_time_names[SYNTH_ECHO_TIMES] = {
    "16th", "16D", "8th", "8D", "1/4", "1/4D", "1/2", "1BAR",
};

/* the 4-char names from the shared headers carry padding */
static void copy_trim(char *buf, int n, const char *s)
{
    snprintf(buf, (size_t)n, "%s", s);
    for (int i = (int)strlen(buf) - 1; i >= 0 && buf[i] == ' '; --i) buf[i] = 0;
}

void param_format(const engine_t *e, param_t p, int v, char *buf, int n)
{
    int x = param_get(e, p, v);
    switch (p) {
    case P_NONE: buf[0] = 0; return;
    case P_SCALE: copy_trim(buf, n, life_scale_names[x]); return;
    case P_ROOT: snprintf(buf, (size_t)n, "%s", note_names[x]); return;
    case P_GEN_RATE:
    case P_RATE: snprintf(buf, (size_t)n, "%s", life_rate_names[x]); return;
    case P_RULE: copy_trim(buf, n, life_rulesets[x].name); return;
    case P_LOOP:
        if (!x) snprintf(buf, (size_t)n, "OFF");
        else snprintf(buf, (size_t)n, "%dg", life_loop_lens[x]);
        return;
    case P_SWING_PATTERN: snprintf(buf, (size_t)n, "%s", swing_pattern_names[x]); return;
    case P_PICK: copy_trim(buf, n, life_sel_names[x]); return;
    case P_ORDER: copy_trim(buf, n, life_trav_names[x]); return;
    case P_PITCH: snprintf(buf, (size_t)n, "%+d", x); return;
    case P_SOUND: snprintf(buf, (size_t)n, "%.6s", pk_sound_name(x)); return;
    case P_SHAPE: snprintf(buf, (size_t)n, "%+d", x); return;
    case P_LEVEL:
    case P_ATTACK:
    case P_DECAY:
    case P_SUSTAIN:
    case P_RELEASE:
    case P_SPACE: snprintf(buf, (size_t)n, "%d", x); return;
    case P_REVERB:
    case P_ECHO: snprintf(buf, (size_t)n, x ? "%d" : "OFF", x); return;
    case P_ECHO_TIME: snprintf(buf, (size_t)n, "%s", echo_time_names[x]); return;
    case P_LENGTH: snprintf(buf, (size_t)n, "%d%%", x * 10); return;
    case P_ACCENT:
    case P_CHANCE:
    case P_RATCHET:
    case P_TIE:
    case P_SWING: snprintf(buf, (size_t)n, x ? "%d%%" : "OFF", x); return;
    case P_EVERY: snprintf(buf, (size_t)n, x == 1 ? "ALL" : "1/%d", x); return;
    case P_STALL:
    case P_FLOOR: snprintf(buf, (size_t)n, x ? "%d" : "OFF", x); return;
    case P_PORTS: {
        static const char *const names[PORTS_COUNT] = { "BOTH", "USB", "TRS", "OFF" };
        snprintf(buf, (size_t)n, "%s", names[x]);
        return;
    }
    case P_CV_RANGE: snprintf(buf, (size_t)n, "%s", x ? "-3..5V" : "0..5V"); return;
    case P_GATE_LEVEL: snprintf(buf, (size_t)n, "%s", x ? "10V" : "5V"); return;
    case P_CV_WORLD: snprintf(buf, (size_t)n, "%s", x ? "WORLD" : "VEL"); return;
    case P_CLOCK_SRC: {
        static const char *const names[CLK_COUNT] = { "INT", "MIDI", "JACK" };
        snprintf(buf, (size_t)n, "%s", names[x]);
        return;
    }
    case P_CLOCK_IN: snprintf(buf, (size_t)n, "%d", clock_in_ppqn_values[x]); return;
    case P_CLOCK_OUT:
        snprintf(buf, (size_t)n, x ? "%d" : "OFF", clock_out_ppqn_values[x]);
        return;
    case P_SYNTH: {
        static const char *const names[4] = { "OFF", "USB", "JACK", "BOTH" };
        snprintf(buf, (size_t)n, "%s", names[x & 3]);
        return;
    }
    case P_JACK_RATE: {
        static const char *const names[5] = { "48K", "82K", "96K", "164K", "192K" };
        snprintf(buf, (size_t)n, "%s", names[x % 5]);
        return;
    }
    case P_JACK_LEVEL: {
        static const char *const names[3] = { "1X", "1.6X", "2.5X" };
        snprintf(buf, (size_t)n, "%s", names[x % 3]);
        return;
    }
    case P_JACK_MODE: {
        static const char *const names[3] = { "STEREO", "BAL", "CV5" };
        snprintf(buf, (size_t)n, "%s", names[x % 3]);
        return;
    }
    case P_MIDI_CLOCK:
    case P_SIM_CC:
    case P_CC_ECHO:
    case P_NOTE_IN: snprintf(buf, (size_t)n, "%s", off_on[x ? 1 : 0]); return;
    case P_CC_IN: snprintf(buf, (size_t)n, x ? "%d" : "OFF", x); return;
    case P_SAVE_SETTINGS:
    case P_BOOTLOADER: snprintf(buf, (size_t)n, "PUSH"); return;
    default: snprintf(buf, (size_t)n, "%d", x); return;
    }
}

void param_detail(const engine_t *e, param_t p, int v, char *buf, int n)
{
    int x = param_get(e, p, v);
    buf[0] = 0;
    switch (p) {
    case P_SCALE: snprintf(buf, (size_t)n, "%s", life_scale_long_names[x]); return;
    case P_LOOP: {
        if (!x) return;
        const life_rate_t *r = &life_rates[e->s.gen_rate];
        loop_phrase_t ph = loop_phrase(life_loop_lens[x], r->num, r->den);
        const char *state = e->loop_state == LOOP_LOCKED ? "LOCKED"
                          : e->loop_state == LOOP_RETAKE ? "RETAKE"
                          : e->loop_state == LOOP_ARMED ? "ARMED" : "";
        if (ph.unit == LOOP_UNIT_BAR)
            snprintf(buf, (size_t)n, "%d BAR%s %s", ph.num, ph.num == 1 ? "" : "S", state);
        else if (ph.den == 1)
            snprintf(buf, (size_t)n, "%d BEAT%s %s", ph.num, ph.num == 1 ? "" : "S", state);
        else
            snprintf(buf, (size_t)n, "%d/%d BEAT %s", ph.num, ph.den, state);
        return;
    }
    case P_PICK: {
        static const char *const d[SEL_COUNT] = {
            "highest cell", "lowest cell", "climbs", "descends", "up then down",
            "down then up", "any cell", "nearest note", "next above", "next below",
            "whole column",
        };
        snprintf(buf, (size_t)n, "%s", d[x]);
        return;
    }
    case P_RULE: {
        static const char *const d[] = {
            "Conway", "HighLife", "Maze", "Coral", "34 Life", "Seeds",
        };
        snprintf(buf, (size_t)n, "%s", d[x]);
        return;
    }
    case P_EVERY: snprintf(buf, (size_t)n, x == 1 ? "every crossing" : "every %d crossings", x); return;
    case P_CHANCE: snprintf(buf, (size_t)n, "lone cells skipped"); return;
    case P_RATCHET: snprintf(buf, (size_t)n, "crowded cells roll"); return;
    case P_TIE: snprintf(buf, (size_t)n, "survivors hold"); return;
    case P_ACCENT: snprintf(buf, (size_t)n, "crowding = louder"); return;
    case P_FLOOR: snprintf(buf, (size_t)n, "reseed below this"); return;
    case P_STALL: snprintf(buf, (size_t)n, "still gens to reseed"); return;
    case P_SEED_AMOUNT: snprintf(buf, (size_t)n, "cells per reseed"); return;
    case P_CV_WORLD: snprintf(buf, (size_t)n, x ? "CV5 full CV6 change" : "CV5-8 velocity"); return;
    case P_CC_IN: if (x) snprintf(buf, (size_t)n, "CC %d-%d", x, cc_last_number(x)); return;
    case P_SAVE_SETTINGS: snprintf(buf, (size_t)n, "write settings"); return;
    case P_SOUND: snprintf(buf, (size_t)n, "%s", pk_sound_name(x)); return;
    case P_SHAPE: snprintf(buf, (size_t)n, "wave or pulse"); return;
    case P_SYNTH: {
        static const char *const d[4] = { "MIDI and CV only", "USB audio in", "clock jack, no clock",
                                          "USB, clock jack" };
        snprintf(buf, (size_t)n, "%s", d[x & 3]);
        return;
    }
    case P_SPACE: snprintf(buf, (size_t)n, "reverb length"); return;
    case P_JACK_RATE: snprintf(buf, (size_t)n, "jack PWM carrier"); return;
    case P_JACK_MODE: {
        static const char *const d[3] = { "clock jack: tip L ring R", "clock jack, balanced mono",
                                          "CV 5, mono, +-4 V max" };
        snprintf(buf, (size_t)n, "%s", d[x % 3]);
        return;
    }
    case P_JACK_LEVEL: snprintf(buf, (size_t)n, x == 2 ? "loud, limits peaks" : "jack audio level"); return;
    case P_ECHO_TIME: snprintf(buf, (size_t)n, "synced to tempo"); return;
    case P_BOOTLOADER: snprintf(buf, (size_t)n, "firmware update"); return;
    default: return;
    }
}
