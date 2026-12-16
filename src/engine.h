/* The sequencer: the world, its clock, and four voices reading it.

   Ported from plinky-life's panel.cpp. No hardware calls: notes, CCs and the
   world's statistics leave through an engine_sink_t, so the desktop tests can
   record them and the firmware can send them to MIDI and CV.

   Time comes in as a transport phase in Q16 quarter notes (65536 = one quarter
   note) plus a microsecond clock for note lengths and ratchets. */
#ifndef ENGINE_H
#define ENGINE_H

#include <stdbool.h>
#include <stdint.h>

#include "lifecore.h"

#define LIFE_VOICES      4
#define LIFE_NUM_RATES   12
#define LIFE_NUM_LOOPS   11
#define LIFE_PITCH_RANGE 15
#define LIFE_MAX_CATCHUP 4
#define LIFE_BPM_MIN     20
#define LIFE_BPM_MAX     300

typedef struct {
    short num;   /* steps per quarter note is num/den */
    short den;
} life_rate_t;

extern const life_rate_t life_rates[LIFE_NUM_RATES];
extern const char *const life_rate_names[LIFE_NUM_RATES];
extern const unsigned char life_loop_lens[LIFE_NUM_LOOPS];

enum { LOOP_OFF = LOOP_STATE_OFF, LOOP_ARMED = LOOP_STATE_ARMED, LOOP_LOCKED = LOOP_STATE_LOCKED,
       LOOP_RETAKE = LOOP_STATE_RETAKE };

enum { PORTS_BOTH = 0, PORTS_USB, PORTS_TRS, PORTS_OFF, PORTS_COUNT };
enum { CVR_0_5 = 0, CVR_M3_5, CVR_COUNT };
enum { CLK_INTERNAL = 0, CLK_MIDI, CLK_JACK, CLK_COUNT };

/* Preferences: shared by every scene, saved only from Config > Storage. */
typedef struct {
    uint8_t root;           /* 0-11 */
    uint8_t scale;          /* index into life_scale_masks */
    uint8_t octave;         /* base octave 1-7 */
    uint8_t ports;          /* PORTS_* */
    uint8_t cv_range;       /* CVR_* */
    uint8_t gate_10v;
    uint8_t clock_src;      /* CLK_* */
    uint8_t clock_in_ppqn;  /* index into clock_ppqn_values */
    uint8_t clock_out_ppqn; /* index into clock_ppqn_values, 0 = off */
    uint8_t midi_clock_out;
    uint8_t send_cc;        /* simulation CCs 20-27 */
    uint8_t cc_in;          /* base of the CC block, 0 = off */
    uint8_t cc_echo;        /* mirror parameter changes back out */
    uint8_t cv_world;       /* CV 5-8 follow the world instead of velocity */
    uint8_t note_in;        /* played notes draw cells */
    uint8_t keys_vel;       /* keyboard velocity 1-127 */
    uint8_t sys_channel;    /* 1-16, for CCs in and out */
    uint8_t synth;          /* where the synth plays: 0 off, 1 USB, 2 the clock-out jack, 3 both */
    uint8_t jack_rate;      /* the jack's PWM carrier: 48, 82, 96, 164, 192 kHz */
    uint8_t jack_level;     /* the jack's level: 0 1x, 1 1.6x, 2 2.5x */
    uint8_t jack_mode;      /* 0 stereo on the clock jack, 1 balanced mono there, 2 mono on CV 5 */
} life_settings_t;

/* Everything a scene saves. */
typedef struct {
    life_world_t world;
    uint8_t muted[LIFE_VOICES];
    uint8_t rate[LIFE_VOICES];      /* index into life_rates */
    uint8_t order[LIFE_VOICES];     /* traversal_order_t */
    uint8_t pick[LIFE_VOICES];      /* selection_rule_t */
    int8_t pitch[LIFE_VOICES];      /* -7..7 scale degrees */
    uint8_t length[LIFE_VOICES];    /* 10..100 percent of a step */
    uint8_t accent[LIFE_VOICES];    /* 0..100 */
    uint8_t chance[LIFE_VOICES];    /* 0..100, how much lone cells are skipped */
    uint8_t ratchet[LIFE_VOICES];   /* 0..100 */
    uint8_t tie[LIFE_VOICES];       /* 0..100 */
    uint8_t every[LIFE_VOICES];     /* 0..100, see chance_pass_divisor */
    uint8_t channel[LIFE_VOICES];   /* MIDI channel 1-16 */
    uint8_t gen_rate;
    uint8_t floor;                  /* respawn below this many cells */
    uint8_t seed_amount;
    uint8_t stall;                  /* still generations before a respawn */
    uint8_t freeze;
    uint8_t rule;                   /* index into life_rulesets */
    uint8_t swing;                  /* 0..100 */
    uint8_t swing_pattern;
    uint8_t loop_len;               /* index into life_loop_lens, 0 = off */
    uint16_t bpm;
    /* the synth: each voice's sound and its controls, then the shared effects */
    uint8_t sound[LIFE_VOICES];     /* one of the factory sounds */
    int8_t shape[LIFE_VOICES];      /* -100..100 */
    uint8_t attack[LIFE_VOICES];    /* 0..100 */
    uint8_t decay[LIFE_VOICES];
    uint8_t sustain[LIFE_VOICES];
    uint8_t release[LIFE_VOICES];
    uint8_t level[LIFE_VOICES];
    uint8_t reverb;                 /* 0..100 */
    uint8_t space;
    uint8_t echo;
    uint8_t echo_time;              /* index into synth_echo_time_names */
} life_scene_t;

/* Set a voice's sound, and its shape and envelope to that sound's own values. */
void engine_pick_sound(life_scene_t *s, int v, int sound);

typedef struct {
    /* voice 0-3, or -1 for a keyboard note of no voice; channel 0-15 */
    void (*note_on)(void *ctx, int voice, int channel, int note, int velocity);
    void (*note_off)(void *ctx, int voice, int channel, int note);
    void (*cc)(void *ctx, int channel, int cc, int value);
    /* once per generation */
    void (*world)(void *ctx, const life_stats_t *stats);
} engine_sink_t;

typedef struct {
    life_scene_t s;
    life_settings_t cfg;

    const engine_sink_t *sink;
    void *ctx;

    /* the simulation */
    life_world_t scratch;
    life_world_t prev_world;
    life_respawn_t respawn;
    life_stats_t last_stats;
    loop_buf_t loop_buf;
    uint8_t loop_state;
    uint32_t generation;           /* generations since the transport started */

    /* the voices */
    traversal_state_t trav[LIFE_VOICES];
    selection_state_t sel[LIFE_VOICES];
    chance_state_t chance_st[LIFE_VOICES];
    voice_notes_t notes[LIFE_VOICES];
    uint8_t note_channel[LIFE_VOICES];   /* the channel held notes went out on */
    int64_t last_index[LIFE_VOICES];
    bool fresh[LIFE_VOICES];             /* next edge places the playhead, not advances it */
    bool resync[LIFE_VOICES];            /* rate changed: re-base without an edge */
    uint8_t rat_left[LIFE_VOICES];
    uint8_t rat_note[LIFE_VOICES];
    uint8_t rat_vel[LIFE_VOICES];
    uint32_t rat_gap_us[LIFE_VOICES];
    uint32_t rat_next_us[LIFE_VOICES];
    uint16_t last_played[LIFE_VOICES];   /* rows that sounded, for the display */
    uint32_t played_at_us[LIFE_VOICES];
    uint8_t voice_dev[LIFE_VOICES];
    uint8_t solo_mask;

    /* the clock */
    bool playing;
    int64_t gen_last;
    uint32_t last_now_us;
    bool have_now;
    uint32_t us_per_qn;
    bool step_once;

    /* the keyboard: the note each pad is sounding, 0xFF for none */
    uint8_t key_note[16 * 8];
    uint8_t key_voice[16 * 8];
    uint8_t key_channel[16 * 8];

    /* MIDI in */
    uint8_t note_write_x;
    uint8_t cc_in_last[CC_PARAM_COUNT];
    uint8_t cc_out_last[CC_PARAM_COUNT];
    bool cc_out_primed;
    uint8_t sim_cc_last[8];
    bool sim_cc_primed;
} engine_t;

void engine_init(engine_t *e, const engine_sink_t *sink, void *ctx);
void engine_default_scene(life_scene_t *s);
void engine_default_settings(life_settings_t *c);

/* After a scene was loaded into e->s: clamp it and reset the runtime. */
void engine_scene_loaded(engine_t *e);
void engine_clamp_settings(life_settings_t *c);

/* Transport. engine_start places every voice where the phase says it is,
   so a continue lands in step. */
void engine_start(engine_t *e, int64_t phase);
void engine_stop(engine_t *e);

/* Call every main-loop pass. */
void engine_update(engine_t *e, int64_t phase, uint32_t now_us);

/* The tempo the transport is running at, for note lengths and ratchets. */
void engine_set_us_per_qn(engine_t *e, uint32_t us);

/* Actions */
void engine_toggle_cell(engine_t *e, int x, int y);
void engine_clear(engine_t *e);
void engine_seed(engine_t *e);
void engine_fresh_world(engine_t *e);
void engine_request_step(engine_t *e);
void engine_set_freeze(engine_t *e, bool on);
void engine_set_mute(engine_t *e, int v, bool on);
void engine_toggle_solo(engine_t *e, int v);
void engine_set_rate(engine_t *e, int v, int rate);
void engine_set_channel(engine_t *e, int v, int channel);
void engine_set_loop(engine_t *e, int len_index);
void engine_loop_tap(engine_t *e);   /* the Plinky's tap on the lit loop pad */
void engine_panic(engine_t *e);
void engine_release_all(engine_t *e);

bool engine_voice_audible(const engine_t *e, int v);
int engine_voice_column(const engine_t *e, int v);
uint16_t engine_scale_mask(const engine_t *e);
int engine_root_note(const engine_t *e);

/* Keyboard: pad (x, y) on the 16 x 8 grid plays voice v. */
int engine_key_note(const engine_t *e, int v, int x, int y);
void engine_key_on(engine_t *e, int v, int x, int y);
void engine_key_off(engine_t *e, int x, int y);
void engine_keys_release(engine_t *e);

/* MIDI in */
void engine_midi_note(engine_t *e, int note);
void engine_midi_cc(engine_t *e, int channel, int cc, int value);

/* Echo parameter values out on the CC block, those that changed. */
void engine_send_param_ccs(engine_t *e);

#endif
