/* The front panel: pads, buttons, encoders, button LEDs and the OLED.

   ui_input.c turns presses and turns into engine and transport actions,
   ui_grid.c draws the pads, ui_screen.c draws the OLED. */
#ifndef UI_H
#define UI_H

#include <stdbool.h>
#include <stdint.h>

#include "controls.h"
#include "leds.h"
#include "engine.h"
#include "params.h"
#include "transport.h"

/* what the pads and button lights show (ui_grid.c), for the mirror */
extern uint8_t ui_pad_rgb[8][16][3];
extern bool ui_lights[LED_BUTTON_COUNT];

typedef enum { MODE_PAGES = 0, MODE_SAVE, MODE_LOAD } ui_mode_t;

typedef struct {
    engine_t *e;
    transport_t *t;
    bool cv_ok;
    bool cv_calibrated;
    bool flash_ok;

    uint8_t group;               /* page_group_t */
    uint8_t page[GROUP_COUNT];   /* the page shown in each group */
    uint8_t voice;               /* the voice the voice pages and keyboard use */
    bool keyboard;
    uint8_t window;              /* the world row at the top of the pads, 0-8 */

    ui_mode_t mode;
    uint8_t slot;                /* scene slot on the save and load pages */
    bool confirm;                /* a save, or an action, waits for a second push */
    param_t confirm_param;

    int8_t big_enc;              /* the encoder last turned, shown large; -1 none */
    uint32_t big_until;
    button_t held;               /* Up or Down held, for key repeat; BTN_COUNT none */
    uint32_t repeat_at;
    char toast[48];
    uint32_t toast_until;
} ui_t;

void ui_init(ui_t *u, engine_t *e, transport_t *t);

void ui_event(ui_t *u, const control_event_t *ev, uint32_t now_ms);
void ui_encoders(ui_t *u, uint32_t now_ms);
/* Every pass: key repeat for held buttons. */
void ui_tick(ui_t *u, uint32_t now_ms);
void ui_toast(ui_t *u, const char *text, uint32_t now_ms);

void ui_draw_grid(const ui_t *u, uint32_t now_us);
void ui_draw_buttons(const ui_t *u, uint32_t now_ms);
void ui_draw_screen(const ui_t *u, uint32_t now_ms);

/* The page on screen, and the voice its per-voice values belong to. */
const page_t *ui_page(const ui_t *u);

#endif
