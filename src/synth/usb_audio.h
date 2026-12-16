/* A USB audio input next to USB MIDI: the OXI ONE shows up on the computer
   as a sound card with one input. 16-bit PCM, USB Audio Class 2.0, an
   asynchronous isochronous IN endpoint (EP2).

   Adapted from the E16 SDK's usb_audio.c to the OXI ONE SDK's usb.h, which
   lets a firmware add a USB function with its own TinyUSB class driver. */
#ifndef USB_AUDIO_H
#define USB_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t sample_rate;   /* Hz, 48000 */
    uint8_t channels;       /* 1 or 2 */
    /* Copy up to max_frames frames (interleaved) into buf and return how many.
       Called every millisecond from the USB interrupt while the computer
       records; 0 sends a packet of silence. Keep it short. */
    uint16_t (*fill)(int16_t *buf, uint16_t max_frames);
} usb_audio_source_t;

/* Call before midi_init(), which starts USB. */
bool usb_audio_add(const usb_audio_source_t *source);

/* True while the computer records. */
bool usb_audio_streaming(void);

#endif
