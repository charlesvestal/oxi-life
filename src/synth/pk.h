/* SPDX-License-Identifier: MIT
 * The synth engine of Plinky (github.com/plinkysynth/plinky_public, sw/Core/Src/plinky.c, params.h,
 * lfo.h), Copyright (c) 2019-2023 mmalex (Alex Evans), MIT License; ported to the FM-1 for Life
 * (Copyright (c) 2026 Charles Vestal, MIT). See LICENSING.md. */
/* Plinky's voice, as Life plays it: eight voices of four oscillators (two detuned pairs, polyBLEP saws,
 * pulses or one of 17 wavetables), a two-pole low-pass gate opened by the envelope, noise and drive; two
 * envelopes and four LFOs (A, B, X, Y) modulating any parameter through Plinky's matrix; then the shared
 * chain: high-pass, the compressor, the soft clipper, the wobbling tape delay and the shimmer reverb.
 *
 * What changed from Plinky: notes come from Life, not from fingers (Plinky's MIDI path: a note's velocity
 * is the finger's pressure); four timbres instead of one preset (each voice plays the timbre of the Life
 * voice that started it; the effects take theirs from a fifth set, pk_fx); no sampler, arp or sequencer;
 * the knobs, CV inputs and accelerometer read zero; Plinky's random table is a hash. The sound is Plinky's.
 *
 * Runs at Plinky's rate (31250 Hz) in blocks of 64 samples, all of it in the audio interrupt (the caller
 * resamples). Float and 16-bit fixed point, as Plinky; no libm. */
#pragma once
#include <stdint.h>

#define PK_SR 31250
#define PK_BLOCK 64
#define PK_NVOICE 8
#define PK_NTIMBRE 4

/* Plinky's parameters (its "new layout"): 16 pages of 6 */
enum {
    PK_PWM = 0, PK_DRIVE, PK_PITCH, PK_OCT, PK_GLIDE, PK_INTERVAL,          /* sound 1 */
    PK_NOISE, PK_MIXRESO, PK_ROTATE, PK_SCALE, PK_MICROTUNE, PK_STRIDE,      /* sound 2 */
    PK_SENS, PK_A, PK_D, PK_S, PK_R, PK_ENV1_UNUSED,                        /* envelope 1 (the VCA) */
    PK_ENV_LEVEL, PK_A2, PK_D2, PK_S2, PK_R2, PK_ENV2_UNUSED,               /* envelope 2 (a mod source) */
    PK_DLSEND, PK_DLTIME, PK_DLRATIO, PK_DLWOB, PK_DLFB, PK_TEMPO,          /* delay */
    PK_RVSEND, PK_RVTIME, PK_RVSHIM, PK_RVWOB, PK_RVUNUSED, PK_SWING,       /* reverb */
    PK_ARPONOFF, PK_ARPMODE, PK_ARPDIV, PK_ARPPROB, PK_ARPLEN, PK_ARPOCT,   /* arp (unused here) */
    PK_LATCHONOFF, PK_SEQMODE, PK_SEQDIV, PK_SEQPROB, PK_SEQLEN, PK_GATE_LENGTH,
    PK_SMP_POS, PK_SMP_GRAINSIZE, PK_SMP_RATE, PK_SMP_TIME, PK_SAMPLE, PK_SEQPAT,
    PK_JIT_POS, PK_JIT_GRAINSIZE, PK_JIT_RATE, PK_JIT_PULSE, PK_JIT_UNUSED, PK_SEQSTEP,
    PK_ASCALE, PK_AOFFSET, PK_ADEPTH, PK_AFREQ, PK_ASHAPE, PK_AWARP,        /* LFO A */
    PK_BSCALE, PK_BOFFSET, PK_BDEPTH, PK_BFREQ, PK_BSHAPE, PK_BWARP,
    PK_XSCALE, PK_XOFFSET, PK_XDEPTH, PK_XFREQ, PK_XSHAPE, PK_XWARP,
    PK_YSCALE, PK_YOFFSET, PK_YDEPTH, PK_YFREQ, PK_YSHAPE, PK_YWARP,
    PK_MIXSYNTH, PK_MIXWETDRY, PK_MIXHPF, PK_MIDI_CH_IN, PK_CV_QUANT, PK_HEADPHONE,
    PK_MIXINPUT, PK_MIXINWETDRY, PK_SYS_UNUSED1, PK_MIDI_CH_OUT, PK_ACCEL_SENS, PK_MIX_WIDTH,
    PK_NPARAMS
};
/* modulation sources: each parameter is base + env * a + pressure * b + lfo A * c ... (Plinky's order) */
enum { PK_M_BASE, PK_M_ENV, PK_M_PRESSURE, PK_M_A, PK_M_B, PK_M_X, PK_M_Y, PK_M_RND, PK_M_NSRC };
#define PK_FULL 1024                   /* a parameter's full scale (signed ones: -FULL .. FULL) */
enum { PK_LFO_TRI, PK_LFO_SIN, PK_LFO_SMOOTHNOISE, PK_LFO_STEPNOISE, PK_LFO_BISQUARE, PK_LFO_SQUARE,
       PK_LFO_SANDCASTLE, PK_LFO_SAW, PK_LFO_BITRIGS, PK_LFO_TRIGS, PK_LFO_ENV, PK_LFO_NSHAPES };

/* a sound: Plinky's preset, as its flash holds it */
typedef struct {
    int16_t params[PK_NPARAMS][PK_M_NSRC];
    uint8_t flags;
    int8_t loopstart_step_no_offset, looplen_step;
    uint8_t paddy[3];
    uint8_t version, category;
    char name[8];
} pk_preset_t;

/* the factory sounds, written for Life in Plinky's terms */
int pk_nsounds(void);
const char *pk_sound_name(int i);
void pk_sound(int i, pk_preset_t *out);
/* a parameter's value as a 0..100 (or -100..100) knob, and back */
int pk_knob_get(const pk_preset_t *p, int param);
void pk_knob_set(pk_preset_t *p, int param, int knob);
int pk_param_signed(int param);

/* ---- render context only (the audio interrupt: Life's sequencer calls these) ---- */
void pk_init(void);
pk_preset_t *pk_timbre(int t);         /* the four timbres: write them freely between blocks */
extern pk_preset_t pk_fx;              /* the effects and the mix (delay, reverb, high-pass, width) */
void pk_note_on(int t, int note, int vel);   /* note 0..127, vel 1..127; retriggers if it is already sounding */
void pk_note_off(int t, int note);
void pk_timbre_off(int t);             /* every note of a timbre released */
void pk_panic(void);                   /* everything silent at once */
void pk_set_level(int t, float g);     /* a timbre's output level, 0..1 */
void pk_set_bpm(float bpm);            /* for the synced delay */
void pk_block(int16_t *lr);            /* PK_BLOCK stereo frames, interleaved */

/* for the screen (written by the render) */
extern volatile float pk_level[PK_NVOICE];   /* each voice's loudness, 0..1 */
extern volatile int8_t pk_owner[PK_NVOICE];  /* the timbre it plays, -1 idle */
extern volatile uint8_t pk_vnote[PK_NVOICE];
