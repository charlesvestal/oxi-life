/* Oxi Life: a Game of Life sequencer for the OXI ONE, ported from plinky-life.

   One loop, no RTOS: read MIDI and controls, advance the transport, run the
   engine, send what it played, redraw. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "clock.h"
#include "controls.h"
#include "cv.h"
#include "display.h"
#include "engine.h"
#include "gfx.h"
#include "leds.h"
#include "midi.h"
#include "mirror.h"
#include "output.h"
#include "store.h"
#include "synth/synth.h"
#include "system.h"
#include "transport.h"
#include "ui.h"

#ifdef OXI_LIFE_DEBUG
#include "debug.h"
#endif

#define GRID_FRAME_MS   16
#define SCREEN_FRAME_MS 33

static engine_t eng;
static transport_t tr;
static ui_t ui;

/* The SDK debug tool's "restart into the bootloader" (oxi_one_debug.py
   bootloader), answered even without the debugger built in, so a new build
   can be installed without holding Mute. Only from USB: whoever can send it
   could install firmware anyway. */
static const uint8_t bootloader_sysex[] = { 0xF0, 0x00, 0x21, 0x5B, 0x00, 0x01, 0x7D, 0x04, 0xF7 };

static void enter_bootloader(void)
{
    engine_stop(&eng);
    engine_panic(&eng);
    output_panic();
    system_delay_ms(100);   /* let the note-offs leave */
    system_enter_bootloader();
}

static void read_midi(uint32_t now_us)
{
    midi_msg_t m;
    while (midi_read(&m)) {
        uint8_t status = m.data[0];
        if (status == 0xF0) {
            if (mirror_midi(&m)) continue;
            if (m.port == MIDI_USB && m.len == sizeof(bootloader_sysex) &&
                memcmp(m.data, bootloader_sysex, sizeof(bootloader_sysex)) == 0)
                enter_bootloader();
            continue;
        }
        if (status >= 0xF8) {
            transport_midi(&tr, status, now_us);
            continue;
        }
        if (status == 0xF2 && m.len == 3) {
            transport_song_position(&tr, m.data[1] | (m.data[2] << 7));
            continue;
        }
        if (status >= 0xF0 || m.len < 3) continue;
        int ch = status & 15;
        switch (status & 0xF0) {
        case 0x90:
            if (m.data[2]) engine_midi_note(&eng, m.data[1]);
            break;
        case 0xB0: engine_midi_cc(&eng, ch, m.data[1], m.data[2]); break;
        default: break;
        }
    }
}

int main(void)
{
    system_init();
    controls_init();
    leds_init();
    display_init();
    synth_init();   /* before midi_init(), which starts USB: it adds the audio function */
    midi_init();
    clock_init();
    bool cv_ok = cv_init();
    bool flash_ok = store_init();
#ifdef OXI_LIFE_DEBUG
    debug_init();
#endif

    engine_init(&eng, &output_sink, NULL);
    life_settings_t saved;
    if (store_load_settings(&saved)) {
        eng.cfg = saved;
        engine_clamp_settings(&eng.cfg);
    }
    output_init(&eng, cv_ok);
    transport_init(&tr, eng.cfg.clock_src, eng.s.bpm, clock_in_ppqn_values[eng.cfg.clock_in_ppqn]);
    ui_init(&ui, &eng, &tr);
    ui.cv_ok = cv_ok;
    ui.flash_ok = flash_ok;

    uint32_t now_ms = system_millis();
    if (!cv_ok) ui_toast(&ui, "CV AND GATES OFF: NO DAC", now_ms);
    else if (!cv_calibrated()) ui_toast(&ui, "CV NOT CALIBRATED", now_ms);

    uint32_t seen_starts = tr.starts;
    uint32_t next_grid = 0, next_screen = 0;

    for (;;) {
        uint32_t now_us = system_micros();
        now_ms = system_millis();

        read_midi(now_us);
        transport_jack(&tr, clock_in_count(), clock_in_last_us(), now_us);

        control_event_t ev;
        for (;;) {   /* the panel's presses, then the computer's */
            if (controls_read(&ev)) mirror_control(&ev);
            else if (!mirror_take(&ev)) break;
            ui_event(&ui, &ev, now_ms);
        }
        ui_encoders(&ui, now_ms);
        ui_tick(&ui, now_ms);

        /* settings the transport follows */
        transport_set_bpm(&tr, eng.s.bpm);
        transport_set_source(&tr, eng.cfg.clock_src, clock_in_ppqn_values[eng.cfg.clock_in_ppqn]);

        int64_t phase = transport_update(&tr, now_us);
        if (tr.running && (!eng.playing || tr.starts != seen_starts)) engine_start(&eng, phase);
        else if (!tr.running && eng.playing) engine_stop(&eng);
        seen_starts = tr.starts;

        engine_set_us_per_qn(&eng, transport_us_per_qn(&tr));
        engine_update(&eng, phase, now_us);
        engine_send_param_ccs(&eng);
        output_update(&tr, now_us);

        if ((int32_t)(now_ms - next_grid) >= 0) {
            next_grid = now_ms + GRID_FRAME_MS;
            ui_draw_grid(&ui, now_us);
            ui_draw_buttons(&ui, now_ms);
        }
        if ((int32_t)(now_ms - next_screen) >= 0) {
            next_screen = now_ms + SCREEN_FRAME_MS;
            ui_draw_screen(&ui, now_ms);
        }
        mirror_poll(gfx_frame(), (const uint8_t (*)[16][3])ui_pad_rgb, ui_lights, "Oxi Life", OXI_LIFE_VERSION);
    }
}
