#include "swing.h"

#define SIXTEENTH (PHASE_QN / 4)
#define BAR       (PHASE_QN * 4)

const char *const swing_pattern_names[SWING_PATTERNS] = {
    "16TH", "8TH", "E", "A", "LAZY", "2+4", "DRAG", "HALF",
};

/* How late each 16th of the bar lands, in percent of the largest delay (half
   a 16th). The first 16th of every beat is 0, so beats never move. At the
   largest delay, pattern 0 is 75% swing. */
static const uint8_t delay_pct[SWING_PATTERNS][16] = {
    { 0, 100, 0, 100, 0, 100, 0, 100, 0, 100, 0, 100, 0, 100, 0, 100 },
    { 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100, 0 },
    { 0, 100, 0, 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100, 0, 0 },
    { 0, 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100 },
    { 0, 100, 50, 100, 0, 100, 50, 100, 0, 100, 50, 100, 0, 100, 50, 100 },
    { 0, 0, 0, 0, 0, 100, 0, 100, 0, 0, 0, 0, 0, 100, 0, 100 },
    { 0, 60, 100, 60, 0, 60, 100, 60, 0, 60, 100, 60, 0, 60, 100, 60 },
    { 0, 100, 0, 100, 0, 0, 0, 0, 0, 100, 0, 100, 0, 0, 0, 0 },
};

static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b) && ((a < 0) != (b < 0))) --q;
    return q;
}

/* Where 16th k of the bar actually starts, in phase within the bar. */
static int64_t boundary(int pattern, int amount, int k)
{
    if (k >= 16) return BAR;
    int64_t delay = (int64_t)delay_pct[pattern][k] * amount * (SIXTEENTH / 2) / 10000;
    return (int64_t)k * SIXTEENTH + delay;
}

int64_t swing_warp(int64_t phase, int pattern, int amount)
{
    if (amount <= 0 || pattern < 0 || pattern >= SWING_PATTERNS) return phase;
    if (amount > 100) amount = 100;

    int64_t bar = floor_div(phase, BAR);
    int64_t t = phase - bar * BAR;

    /* The real-time boundaries are increasing, so the 16th t falls in is the
       last one whose boundary it has passed. */
    int k = 0;
    while (k < 15 && t >= boundary(pattern, amount, k + 1)) ++k;
    int64_t from = boundary(pattern, amount, k);
    int64_t to = boundary(pattern, amount, k + 1);
    if (t < from) {
        /* Only possible before the first boundary, which is 0: cannot happen,
           but stay monotonic if a table ever changes. */
        return bar * BAR + (int64_t)k * SIXTEENTH;
    }
    return bar * BAR + (int64_t)k * SIXTEENTH + (t - from) * SIXTEENTH / (to - from);
}
