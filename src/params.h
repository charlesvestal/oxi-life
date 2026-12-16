/* The pages, and every value an encoder can edit.

   One table says what each encoder does on each page, its range, its default
   and how it reads on the screen. Pure: values live in the engine. */
#ifndef PARAMS_H
#define PARAMS_H

#include <stdbool.h>

#include "engine.h"

typedef enum {
    P_NONE = 0,
    /* global */
    P_TEMPO, P_SWING, P_SCALE, P_ROOT,
    P_GEN_RATE, P_RULE, P_LOOP, P_OCTAVE,
    P_FLOOR, P_SEED_AMOUNT, P_STALL, P_SWING_PATTERN,
    /* per voice */
    P_RATE, P_PICK, P_ORDER, P_PITCH,
    P_LENGTH, P_ACCENT, P_CHANNEL, P_EVERY,
    P_CHANCE, P_RATCHET, P_TIE, P_KEYS_VEL,
    P_SOUND, P_SHAPE, P_LEVEL,
    P_ATTACK, P_DECAY, P_SUSTAIN, P_RELEASE,
    /* the synth's effects, shared */
    P_REVERB, P_SPACE, P_ECHO, P_ECHO_TIME,
    /* config */
    P_PORTS, P_CV_RANGE, P_GATE_LEVEL, P_CV_WORLD,
    P_CLOCK_SRC, P_CLOCK_IN, P_CLOCK_OUT, P_MIDI_CLOCK,
    P_SIM_CC, P_CC_IN, P_CC_ECHO, P_NOTE_IN,
    P_SYS_CHANNEL, P_SAVE_SETTINGS, P_BOOTLOADER, P_SYNTH,
    P_JACK_RATE, P_JACK_LEVEL, P_JACK_MODE,
    P_COUNT
} param_t;

typedef enum { GROUP_GLOBAL = 0, GROUP_VOICE, GROUP_CONFIG, GROUP_COUNT } page_group_t;

typedef struct {
    const char *name;
    uint8_t group;
    uint8_t p[4];   /* param_t per encoder, P_NONE for an unused one */
} page_t;

extern const page_t pages[];
int pages_in_group(int group);
const page_t *page_get(int group, int index);

const char *param_label(param_t p);
int param_min(param_t p);
int param_max(param_t p);
int param_default(param_t p);
/* The value an encoder push returns to: for a voice's shape and envelope, its
   sound's own value; otherwise param_default. */
int param_reset_value(const engine_t *e, param_t p, int v);
bool param_is_action(param_t p);     /* pushed, not turned */

/* v is the voice for per-voice params. */
int param_get(const engine_t *e, param_t p, int v);
void param_set(engine_t *e, param_t p, int v, int value);
void param_format(const engine_t *e, param_t p, int v, char *buf, int n);

/* A longer description of the current value, for the big view; "" if none. */
void param_detail(const engine_t *e, param_t p, int v, char *buf, int n);

#endif
