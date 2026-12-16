/* Where notes leave the firmware: MIDI (USB and TRS), CV and gates, and the
   clock outputs. The only module that writes MIDI or CV. */
#ifndef OUTPUT_H
#define OUTPUT_H

#include <stdbool.h>
#include <stdint.h>

#include "engine.h"
#include "transport.h"

extern const engine_sink_t output_sink;

/* cv_ok: the DACs answered. Without them CV and gates stay off. */
void output_init(engine_t *e, bool cv_ok);

/* Each main-loop pass: clock outputs, gate retriggers, clock pulse widths. */
void output_update(const transport_t *t, uint32_t now);

/* All notes off on every channel and port, gates low. */
void output_panic(void);

#endif
