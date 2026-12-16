/* The transport: turns time, MIDI clock or clock-jack pulses into a phase in
   Q16 quarter notes (65536 = one quarter note) and a running flag.

   No hardware calls: the main loop feeds it MIDI real-time bytes, the jack's
   pulse count and system_micros(). */
#ifndef TRANSPORT_H
#define TRANSPORT_H

#include <stdbool.h>
#include <stdint.h>

#define CLOCK_PPQN_COUNT 4
extern const uint8_t clock_in_ppqn_values[CLOCK_PPQN_COUNT];       /* 1 2 4 24 */
extern const uint8_t clock_out_ppqn_values[CLOCK_PPQN_COUNT + 1];  /* off 1 2 4 24 */

/* An external clock that stops for this long stops the transport. */
#define TRANSPORT_TIMEOUT_US 2000000u

typedef struct {
    uint8_t source;          /* CLK_* from engine.h */
    bool running;
    int64_t phase;
    uint32_t starts;         /* counts every start or jump, so the caller can re-place voices */

    /* internal */
    uint16_t bpm;
    uint64_t acc;            /* remainder of phase not yet whole */
    uint32_t last_us;
    bool have_last;

    /* external: MIDI clock or the jack */
    int32_t pulses;          /* pulses since the start, -1 before the first */
    uint32_t pulse_us;
    uint32_t interval_us;    /* smoothed time between pulses */
    uint8_t ppqn;            /* 24 for MIDI */
    bool armed;              /* jack: start from 0 at the next pulse */
    uint32_t jack_seen;      /* the jack's pulse count already handled */
} transport_t;

void transport_init(transport_t *t, uint8_t source, uint16_t bpm, uint8_t jack_ppqn);
void transport_set_source(transport_t *t, uint8_t source, uint8_t jack_ppqn);
void transport_set_bpm(transport_t *t, uint16_t bpm);

/* The buttons. Stop while already stopped returns to the start. */
void transport_play(transport_t *t, uint32_t now);
void transport_stop(transport_t *t);

/* MIDI real-time and song position; ignored unless the source is MIDI. */
void transport_midi(transport_t *t, uint8_t status, uint32_t now);
void transport_song_position(transport_t *t, int sixteenths);

/* The jack's running pulse count and the time of its last pulse. */
void transport_jack(transport_t *t, uint32_t count, uint32_t last_us, uint32_t now);

/* Advance to now and return the phase. */
int64_t transport_update(transport_t *t, uint32_t now);

/* The current tempo, as microseconds per quarter note. */
uint32_t transport_us_per_qn(const transport_t *t);

#endif
