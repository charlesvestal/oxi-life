/* Swing: warps the transport phase that the voices read, so every voice
   shuffles together while the world keeps straight time.

   The Plinky took this from its firmware (warp_clock_swing and
   warp_clock_stolper), which the OXI ONE does not have, so these are our own.
   Pattern 0 is plain 16th-note swing. Patterns 1-7 are shuffles over a bar of
   sixteen 16ths: each delays some 16ths by part of a 16th.

   Phases are Q16 quarter notes: 65536 is one quarter note. */
#ifndef SWING_H
#define SWING_H

#include <stdint.h>

#define SWING_PATTERNS 8
#define PHASE_QN 65536

extern const char *const swing_pattern_names[SWING_PATTERNS];

/* amount 0-100. Monotonic in phase for every pattern and amount, and leaves
   every quarter note where it was, so it never moves a beat. */
int64_t swing_warp(int64_t phase, int pattern, int amount);

#endif
