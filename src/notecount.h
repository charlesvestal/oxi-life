/* Shared MIDI notes. Two sources can play the same note on the same channel:
   two voices on one channel, or the keyboard over its own voice. MIDI has no
   way to say which note-off belongs to which, so the first release would cut
   the other short. Counting holders fixes that: a second note-on becomes a
   retrigger (off, then on) and only the last release sends the note-off. */
#ifndef NOTECOUNT_H
#define NOTECOUNT_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint8_t n[16][128];
} notecount_t;

enum { NC_ON = 1, NC_RETRIGGER = 2 };

static inline void notecount_clear(notecount_t *c) { memset(c, 0, sizeof(*c)); }

/* What to send for a note-on: NC_ON, or NC_RETRIGGER for off then on. */
static inline int notecount_on(notecount_t *c, int ch, int note)
{
    uint8_t *k = &c->n[ch & 15][note & 127];
    if (*k) {
        if (*k < 255) ++*k;
        return NC_RETRIGGER;
    }
    *k = 1;
    return NC_ON;
}

/* True when this release is the last holder's, so the note-off goes out. */
static inline bool notecount_off(notecount_t *c, int ch, int note)
{
    uint8_t *k = &c->n[ch & 15][note & 127];
    if (!*k) return false;
    return --*k == 0;
}

#endif
