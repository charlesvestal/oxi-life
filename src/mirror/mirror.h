/* The mirror on the device: the OLED, the pads and the button lights go to a
   computer that asks for them, and the computer can press pads and buttons
   and turn the encoders. The protocol is in mirror_core.h.

   Anything that can send MIDI to the OXI ONE over USB can watch and drive it
   while this is built in (the CMake option OXI_MIRROR, on by default). */
#ifndef MIRROR_H
#define MIRROR_H

#include <stdbool.h>
#include <stdint.h>

#include "controls.h"
#include "leds.h"
#include "midi.h"

/* A message from midi_read(): true if it was the mirror's (don't use it). */
bool mirror_midi(const midi_msg_t *msg);

/* Report the panel's inputs as they happen. */
void mirror_control(const control_event_t *ev);
void mirror_turned(int enc, int steps);

/* The computer's presses, as control events; false when there are none. */
bool mirror_take(control_event_t *ev);
/* The computer's encoder steps since the last call. */
int mirror_take_turn(int enc);

/* Whether the computer holds a button or pad down now. For a firmware that
   asks the SDK whether something is held (button_pressed(), pad_pressed()):
   ask these too, or use button_down() / pad_down(). */
bool mirror_button_held(button_t b);
bool mirror_pad_held(int x, int y);
static inline bool button_down(button_t b) { return button_pressed(b) || mirror_button_held(b); }
static inline bool pad_down(int x, int y) { return pad_pressed(x, y) || mirror_pad_held(x, y); }

/* Send what changed. oled: 8 pages of 128 columns; pads: rgb[y][x];
   lights: on/off per button_led_t. Call from the main loop. */
void mirror_poll(const uint8_t oled[8][128], const uint8_t pads[8][16][3], const bool lights[LED_BUTTON_COUNT],
                 const char *name, const char *version);

#endif
