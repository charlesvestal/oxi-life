/* The mirror: a live view of the OXI ONE on a computer, and remote control of
   it, over USB MIDI SysEx. A port of the E16 launcher's mirror.

   Plain C with no SDK calls, so the Mac tests drive it; mirror.c is the
   device glue. tools/mirror/index.html shows it in a browser and
   tools/mirror.py on the command line.

   Messages are F0 7D 4F <cmd> ... F7 (7D: the non-commercial ID, 4F: "O").

   Computer -> OXI ONE:
     20 [01]          subscribe, and keepalive (01: also send everything now).
                      Without one for 3 s the stream stops by itself.
     21               unsubscribe
     10 0 x y v       remote pad x 0-15, y 0-7: v 1 down, 0 up
     10 1 b 0 v       remote button b (button_t in controls.h): v 1 down, 0 up
     10 2 e 0 v       remote turn of encoder e 0-3 by v - 64 steps
   Remote control works without subscribing. Anything the computer holds
   down is let go when the stream stops or the computer sends 21.

   OXI ONE -> computer, while subscribed:
     70 proto name 00 version     state, on subscribe and every 5 s
     71 page col <packed 32>      32 OLED columns of one 8-pixel page
                                  (bit 0 = top), when they change
     72 y <packed 48>             pad row y: 16 x (r, g, b), levels 0-76
     75 <packed 7>                the button lights: bit n of the 7 bytes
                                  (little-endian) = button_led_t n
     73 kind a b v src            an input: kind 0 pad (a x, b y, v 1/0),
                                  1 button (a button_t, v 1/0), 2 turn
                                  (a encoder, v steps + 64); src 0 the
                                  panel, 1 remote
     74 seq                       end of a frame that changed something

   "packed" is 7-bit packing in groups of up to 7 bytes: a byte with the
   group's top bits (bit i = byte i's), then the bytes with the top bit
   clear. */
#ifndef MIRROR_CORE_H
#define MIRROR_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MR_PROTO 1
#define MR_OLED_W 128
#define MR_OLED_PAGES 8
#define MR_OLED_BYTES (MR_OLED_W * MR_OLED_PAGES)
#define MR_SEG_COLS 32
#define MR_SEGS (MR_OLED_BYTES / MR_SEG_COLS) /* 32 */
#define MR_PAD_COLS 16
#define MR_PAD_ROWS 8
#define MR_ROW_BYTES (MR_PAD_COLS * 3)
#define MR_LIGHT_BYTES 7 /* 56 bits, for the SDK's 55 button LEDs */
#define MR_BUTTONS 33    /* button_t's BTN_COUNT */
#define MR_ENCS 4
#define MR_EVENTS 32
#define MR_MSG_MAX 64

#define MR_KEEPALIVE_MS 3000u
#define MR_FRAME_MS 33u /* ~30 fps at most */
#define MR_FULL_MS 5000u
#define MR_SEGS_PER_POLL 8

enum { MR_PAD, MR_BUTTON, MR_TURN };

typedef struct {
    uint8_t kind, a, b, src;
    int8_t v;
} mr_event_t;

/* all-or-nothing write of one message: false when there's no room (tried again later) */
typedef bool (*mr_write_fn)(const uint8_t *msg, size_t len);

/* what to show, read at each mr_poll() */
typedef struct {
    const uint8_t *oled;                   /* MR_OLED_BYTES, page after page */
    const uint8_t (*pads)[MR_PAD_COLS][3]; /* [MR_PAD_ROWS] */
    const uint8_t *lights;                 /* MR_LIGHT_BYTES */
    const char *name, *version;
    mr_write_fn write;
} mr_src_t;

typedef struct {
    bool on;
    uint32_t keepalive_ms, frame_t0, full_t0;
    uint32_t seg_hash[MR_SEGS], row_hash[MR_PAD_ROWS], light_hash;
    uint32_t seg_ok, row_ok; /* bit set: what was sent is current */
    bool light_ok, state_ok, any, sync_due;
    uint8_t next; /* scan position: segments, then rows, then lights; past them = idle */
    uint8_t seq;
    mr_event_t ev[MR_EVENTS]; /* inputs to report */
    uint8_t ev_head, ev_n;
    /* remote control */
    mr_event_t in[MR_EVENTS]; /* pad and button presses waiting for the app */
    uint8_t in_head, in_n;
    int enc[MR_ENCS];       /* remote steps waiting */
    uint8_t held_pad[MR_PAD_ROWS][MR_PAD_COLS / 8];
    uint8_t held_btn[(MR_BUTTONS + 7) / 8];
    uint32_t bytes, frames;
} mr_t;

void mr_init(mr_t *m);

/* A whole SysEx message from the computer. True if it was the mirror's. */
bool mr_handle(mr_t *m, const uint8_t *msg, size_t len, uint32_t now);

/* Report an input (only while subscribed). */
void mr_event(mr_t *m, int kind, int a, int b, int v, bool remote);

/* The next remote pad or button press for the app; false when none. */
bool mr_take(mr_t *m, mr_event_t *e);
/* Remote encoder steps since the last call. */
int mr_take_turn(mr_t *m, int enc);
/* Whether the computer holds a button or pad down now. */
bool mr_button_held(const mr_t *m, int b);
bool mr_pad_held(const mr_t *m, int x, int y);

/* Send what's due. */
void mr_poll(mr_t *m, uint32_t now, const mr_src_t *src);

size_t mr_pack7(const uint8_t *in, size_t n, uint8_t *out);
uint32_t mr_hash(const uint8_t *p, size_t n);

#endif
