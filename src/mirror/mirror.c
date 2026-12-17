/* The mirror's device glue: mirror.h. */
#include "mirror.h"

#include <string.h>

#include "debug.h"
#include "leds.h"
#include "mirror_core.h"
#include "system.h"

#if OXI_MIRROR

_Static_assert(BTN_COUNT == MR_BUTTONS, "button count");
_Static_assert(LED_BUTTON_COUNT <= MR_LIGHT_BYTES * 8, "light count");

static mr_t mr = { .next = MR_SEGS + MR_PAD_ROWS + 1 };

static bool usb_write(const uint8_t *msg, size_t len)
{
    return midi_write(MIDI_USB, msg, len);
}

bool mirror_midi(const midi_msg_t *msg)
{
    if (msg->port != MIDI_USB || msg->data[0] != 0xF0) return false;
    bool was = mr.on;
    bool mine = mr_handle(&mr, msg->data, msg->len, system_millis());
    if (mr.on != was) debug_printf("mirror: %s", mr.on ? "on" : "off");
    return mine;
}

void mirror_control(const control_event_t *ev)
{
    if (ev->is_pad) mr_event(&mr, MR_PAD, ev->x, ev->y, ev->pressed, false);
    else mr_event(&mr, MR_BUTTON, ev->button, 0, ev->pressed, false);
}

void mirror_turned(int enc, int steps)
{
    if (steps) mr_event(&mr, MR_TURN, enc, 0, steps, false);
}

bool mirror_take(control_event_t *ev)
{
    mr_event_t e;
    if (!mr_take(&mr, &e)) return false;
    memset(ev, 0, sizeof *ev);
    ev->is_pad = e.kind == MR_PAD;
    ev->pressed = e.v != 0;
    ev->x = e.a;
    ev->y = e.b;
    ev->button = e.kind == MR_BUTTON ? (button_t)e.a : BTN_COUNT;
    ev->time = system_millis();
    mr_event(&mr, e.kind, e.a, e.b, e.v, true);
    return true;
}

int mirror_take_turn(int enc)
{
    int n = mr_take_turn(&mr, enc);
    if (n) mr_event(&mr, MR_TURN, enc, 0, n, true);
    return n;
}

bool mirror_button_held(button_t b) { return mr_button_held(&mr, (int)b); }
bool mirror_pad_held(int x, int y) { return mr_pad_held(&mr, x, y); }

void mirror_poll(const uint8_t oled[8][128], const uint8_t pads[8][16][3], const bool lights[LED_BUTTON_COUNT],
                 const char *name, const char *version)
{
    if (!mr.on) return;
    if (!midi_usb_connected()) { /* unplugged */
        mr_handle(&mr, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x21, 0xF7 }, 5, system_millis());
        debug_printf("mirror: off (USB gone)");
        return;
    }
    uint8_t bits[MR_LIGHT_BYTES] = { 0 };
    for (int i = 0; i < LED_BUTTON_COUNT; i++)
        if (lights[i]) bits[i >> 3] |= (uint8_t)(1u << (i & 7));
    mr_src_t src = { &oled[0][0], pads, bits, name, version, usb_write };
    bool was = mr.on;
    mr_poll(&mr, system_millis(), &src);
    if (was && !mr.on) debug_printf("mirror: off (no keepalive)");
}

#else /* built without the mirror */

bool mirror_midi(const midi_msg_t *msg) { (void)msg; return false; }
void mirror_control(const control_event_t *ev) { (void)ev; }
void mirror_turned(int enc, int steps) { (void)enc, (void)steps; }
bool mirror_take(control_event_t *ev) { (void)ev; return false; }
int mirror_take_turn(int enc) { (void)enc; return 0; }
bool mirror_button_held(button_t b) { (void)b; return false; }
bool mirror_pad_held(int x, int y) { (void)x, (void)y; return false; }
void mirror_poll(const uint8_t oled[8][128], const uint8_t pads[8][16][3], const bool lights[LED_BUTTON_COUNT],
                 const char *name, const char *version)
{
    (void)oled, (void)pads, (void)lights, (void)name, (void)version;
}

#endif
