/* The synth: Plinky's engine (pk.c), played by the sequencer, heard over USB
   audio as a 48 kHz stereo input on the computer.

   It can also play on the clock-out jack as PWM (synth_set_outputs).

   The engine renders in a timer interrupt (TIM4, 1 kHz, priority 9: below the
   TRS MIDI UART, USB and CV, above the main loop), at Plinky's 31250 Hz,
   resampled to 48 kHz into a ring the USB audio function reads every
   millisecond. It renders only while the computer records.

   The main loop never touches the engine: these calls queue events that the
   interrupt applies between blocks. */
#ifndef SYNTH_H
#define SYNTH_H

#include <stdbool.h>
#include <stdint.h>

#define SYNTH_TIMBRES 4
/* Echo times, synced to the tempo: 16th, dotted 16th, 8th, dotted 8th, 1/4,
   dotted 1/4, 1/2, a bar. */
#define SYNTH_ECHO_TIMES 8

/* Before midi_init(): adds the USB audio function. */
void synth_init(void);

void synth_note_on(int timbre, int note, int velocity);
void synth_note_off(int timbre, int note);
void synth_panic(void);

void synth_load_sound(int timbre, int sound);
void synth_set_knob(int timbre, int param, int knob);   /* pk_knob_set on the timbre */
void synth_set_level(int timbre, int percent);
void synth_set_fx(int reverb, int space, int echo, int echo_time);
void synth_set_bpm(int bpm);

/* Where the synth plays: USB audio, the "jack" (the clock-out jack as PWM,
   which then stops carrying clock, or CV 5, by synth_set_jack's mode), or
   both. 0 is off. */
#define SYNTH_OUT_USB  1
#define SYNTH_OUT_JACK 2
void synth_set_outputs(uint8_t mask);
/* The jack's PWM carrier (0 48, 1 82, 2 96, 3 164, 4 192 kHz) and level (0 1x,
   1 1.6x, 2 2.5x). */
void synth_set_jack(uint8_t rate, uint8_t level, uint8_t mode);   /* mode: 0 stereo, 1 balanced, 2 CV 5 */
/* The synth is playing on CV 5: CV 5-8 must be left alone (cv_audio.c). */
bool synth_on_cv(void);

/* The synth is rendering: the computer records, or the jack plays. */
bool synth_streaming(void);
/* Share of the CPU the render took over the last second, 0-100. */
int synth_load(void);

#endif
