#include <stdio.h>
#include <string.h>

#include "mirror.h"
#include "output.h"
#include "store.h"
#include "system.h"
#include "ui.h"

#define BIG_VIEW_MS 1200
#define TOAST_MS    1600
#define REPEAT_DELAY_MS 400
#define REPEAT_MS       100

void ui_init(ui_t *u, engine_t *e, transport_t *t)
{
    memset(u, 0, sizeof(*u));
    u->e = e;
    u->t = t;
    u->group = GROUP_GLOBAL;
    u->window = 4;   /* rows 4-11, the middle of the world */
    u->big_enc = -1;
    u->held = BTN_COUNT;
}

const page_t *ui_page(const ui_t *u)
{
    return page_get(u->group, u->page[u->group]);
}

void ui_toast(ui_t *u, const char *text, uint32_t now_ms)
{
    snprintf(u->toast, sizeof(u->toast), "%s", text);
    u->toast_until = now_ms + TOAST_MS;
}

static void open_group(ui_t *u, int group)
{
    u->group = (uint8_t)group;
    u->mode = MODE_PAGES;
    u->confirm = false;
    u->big_enc = -1;
}

static void turn_page(ui_t *u, int dir)
{
    int n = pages_in_group(u->group);
    u->page[u->group] = (uint8_t)((u->page[u->group] + dir + n) % n);
    u->confirm = false;
    u->big_enc = -1;
}

static void set_keyboard(ui_t *u, bool on)
{
    if (u->keyboard && !on) engine_keys_release(u->e);
    u->keyboard = on;
}

static void panic(ui_t *u)
{
    engine_panic(u->e);
    output_panic();
}

static void load_slot(ui_t *u, uint32_t now_ms)
{
    life_scene_t s;
    if (!store_load_scene(u->slot, &s)) {
        ui_toast(u, "SLOT IS EMPTY", now_ms);
        return;
    }
    u->e->s = s;
    engine_scene_loaded(u->e);
    if (u->t->running) engine_start(u->e, u->t->phase);
    char msg[24];
    snprintf(msg, sizeof(msg), "LOADED %02d", u->slot + 1);
    ui_toast(u, msg, now_ms);
    open_group(u, GROUP_GLOBAL);
}

static void report_save(ui_t *u, store_result_t r, const char *what, uint32_t now_ms)
{
    char msg[40];
    switch (r) {
    case STORE_OK: snprintf(msg, sizeof(msg), "%s SAVED", what); break;
    case STORE_REFUSED: snprintf(msg, sizeof(msg), "SAVE REFUSED, TRY LATER"); break;
    case STORE_NO_FLASH: snprintf(msg, sizeof(msg), "NO FLASH"); break;
    default: snprintf(msg, sizeof(msg), "SAVE FAILED"); break;
    }
    ui_toast(u, msg, now_ms);
}

static void save_slot(ui_t *u, uint32_t now_ms)
{
    char what[12];
    snprintf(what, sizeof(what), "SLOT %02d", u->slot + 1);
    report_save(u, store_save_scene(u->slot, &u->e->s), what, now_ms);
}

/* An encoder push on a page. */
static void push(ui_t *u, int enc, uint32_t now_ms)
{
    if (u->mode != MODE_PAGES) {
        if (enc != 0) return;
        if (u->mode == MODE_LOAD) {
            load_slot(u, now_ms);
        } else if (!u->confirm) {
            u->confirm = true;   /* saving overwrites the slot: ask twice */
        } else {
            u->confirm = false;
            save_slot(u, now_ms);
        }
        return;
    }

    param_t p = (param_t)ui_page(u)->p[enc];
    if (p == P_NONE) return;
    if (param_is_action(p)) {
        if (!u->confirm || u->confirm_param != p) {
            u->confirm = true;
            u->confirm_param = p;
            return;
        }
        u->confirm = false;
        if (p == P_SAVE_SETTINGS) report_save(u, store_save_settings(&u->e->cfg), "SETTINGS", now_ms);
        if (p == P_BOOTLOADER) {
            panic(u);
            system_delay_ms(100);   /* let the note-offs leave before the reset */
            system_enter_bootloader();
        }
        return;
    }
    if (p == P_LOOP) {
        /* the Plinky's tap on the lit loop pad: arm, take a new loop, or cancel */
        engine_loop_tap(u->e);
    } else {
        param_set(u->e, p, u->voice, param_reset_value(u->e, p, u->voice));
    }
    u->big_enc = (int8_t)enc;
    u->big_until = now_ms + BIG_VIEW_MS;
}

static void scroll(ui_t *u, int dir)
{
    int w = u->window + dir;
    u->window = (uint8_t)(w < 0 ? 0 : w > 8 ? 8 : w);
}

/* Held Up or Down keeps scrolling. */
void ui_tick(ui_t *u, uint32_t now_ms)
{
    if (u->held == BTN_COUNT) return;
    if (!button_down(u->held)) { u->held = BTN_COUNT; return; }
    if ((int32_t)(now_ms - u->repeat_at) < 0) return;
    scroll(u, u->held == BTN_UP ? -1 : 1);
    u->repeat_at = now_ms + REPEAT_MS;
}

static void voice_button(ui_t *u, int v)
{
    if (button_down(BTN_MUTE)) {
        engine_set_mute(u->e, v, !u->e->s.muted[v]);
    } else if (button_down(BTN_SHIFT)) {
        engine_toggle_solo(u->e, v);
    } else {
        if (u->keyboard && v != u->voice) engine_keys_release(u->e);
        u->voice = (uint8_t)v;
        open_group(u, GROUP_VOICE);
    }
}

static void button(ui_t *u, button_t b, uint32_t now_ms)
{
    bool shift = button_down(BTN_SHIFT);
    engine_t *e = u->e;

    switch (b) {
    case BTN_PLAY: transport_play(u->t, system_micros()); break;
    case BTN_STOP:
        if (shift) { panic(u); ui_toast(u, "ALL NOTES OFF", now_ms); }
        else transport_stop(u->t);
        break;
    case BTN_UP:
    case BTN_DOWN:
        if (shift) {
            u->window = b == BTN_UP ? 0 : 8;
        } else {
            scroll(u, b == BTN_UP ? -1 : 1);
            u->held = b;
            u->repeat_at = now_ms + REPEAT_DELAY_MS;
        }
        break;
    case BTN_LEFT:
        if (u->mode != MODE_PAGES) { u->slot = (uint8_t)((u->slot + STORE_SLOTS - 1) % STORE_SLOTS); u->confirm = false; }
        else turn_page(u, -1);
        break;
    case BTN_RIGHT:
        if (shift) engine_request_step(e);
        else if (u->mode != MODE_PAGES) { u->slot = (uint8_t)((u->slot + 1) % STORE_SLOTS); u->confirm = false; }
        else turn_page(u, 1);
        break;
    case BTN_BACK: open_group(u, shift ? GROUP_CONFIG : GROUP_GLOBAL); break;
    case BTN_SEQ1: voice_button(u, 0); break;
    case BTN_SEQ2: voice_button(u, 1); break;
    case BTN_SEQ3: voice_button(u, 2); break;
    case BTN_SEQ4: voice_button(u, 3); break;
    case BTN_RANDOM:
        if (shift) engine_fresh_world(e);
        else engine_seed(e);
        break;
    case BTN_PASTE:
        if (shift) engine_clear(e);
        break;
    case BTN_REC: engine_set_freeze(e, !e->s.freeze); break;
    case BTN_KEYBOARD: set_keyboard(u, !u->keyboard); break;
    case BTN_SAVE:
    case BTN_LOAD: {
        ui_mode_t m = b == BTN_SAVE ? MODE_SAVE : MODE_LOAD;
        if (!u->flash_ok) { ui_toast(u, "NO FLASH", now_ms); break; }
        u->mode = u->mode == m ? MODE_PAGES : m;
        u->confirm = false;
        u->big_enc = -1;
        break;
    }
    case BTN_ENC1: push(u, 0, now_ms); break;
    case BTN_ENC2: push(u, 1, now_ms); break;
    case BTN_ENC3: push(u, 2, now_ms); break;
    case BTN_ENC4: push(u, 3, now_ms); break;
    default: break;
    }
}

void ui_event(ui_t *u, const control_event_t *ev, uint32_t now_ms)
{
    if (ev->is_pad) {
        if (u->keyboard) {
            if (ev->pressed) engine_key_on(u->e, u->voice, ev->x, ev->y);
            else engine_key_off(u->e, ev->x, ev->y);
        } else if (ev->pressed) {
            engine_toggle_cell(u->e, ev->x, u->window + ev->y);
        }
        return;
    }
    if (ev->pressed) button(u, ev->button, now_ms);
}

void ui_encoders(ui_t *u, uint32_t now_ms)
{
    bool shift = button_down(BTN_SHIFT);
    for (int i = 0; i < ENC_COUNT; ++i) {
        int d = enc_read(i);
        mirror_turned(i, d);
        d += mirror_take_turn(i);
        if (!d) continue;

        if (u->mode != MODE_PAGES) {
            if (i == 0) {
                u->slot = (uint8_t)(((int)u->slot + d % STORE_SLOTS + STORE_SLOTS) % STORE_SLOTS);
                u->confirm = false;
            }
            continue;
        }

        param_t p = (param_t)ui_page(u)->p[i];
        if (p == P_NONE || param_is_action(p)) continue;
        int range = param_max(p) - param_min(p);
        if (shift && range > 32) d *= 10;
        param_set(u->e, p, u->voice, param_get(u->e, p, u->voice) + d);
        u->confirm = false;
        u->big_enc = (int8_t)i;
        u->big_until = now_ms + BIG_VIEW_MS;
    }
}
