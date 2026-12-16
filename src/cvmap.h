/* Note and velocity to millivolts. Pure, so the tests check the ranges. */
#ifndef CVMAP_H
#define CVMAP_H

#include <stdint.h>

#define CV_ZERO_NOTE 36   /* MIDI note 36 (C2) is 0 V */

/* 1 V per octave. Notes outside the range fold back by octaves, so the
   output never leaves it: 0..5 V, or -3..+5 V when wide is set. */
static inline int32_t cv_note_mv(int note, int wide)
{
    int32_t lo = wide ? -3000 : 0;
    int32_t hi = 5000;
    int32_t mv = (int32_t)(note - CV_ZERO_NOTE) * 1000 / 12;
    while (mv > hi) mv -= 1000;
    while (mv < lo) mv += 1000;
    return mv;
}

static inline int32_t cv_level_mv(int value, int max)
{
    if (value < 0) value = 0;
    if (value > max) value = max;
    return (int32_t)value * 5000 / (max ? max : 1);
}

#endif
