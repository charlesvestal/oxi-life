/* The synth on CV 5 as audio: mono, about 12 kHz, +-2 V. See cv_audio.c. */
#ifndef CV_AUDIO_H
#define CV_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

/* next_frame: the next 48 kHz frame (L low, R high), 0 for silence; called
   four times a sample from the sample interrupt. False if the DAC did not
   answer: CV 5-8 stay with the SDK. */
bool cv_audio_start(uint32_t (*next_frame)(void));
void cv_audio_stop(void);
bool cv_audio_running(void);

/* For checking it works: transfers that failed, and samples dropped because
   the previous transfer was still going. */
uint32_t cv_audio_errors(void);
uint32_t cv_audio_skipped(void);

#endif
