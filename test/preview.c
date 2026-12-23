/* Renders the OLED and the pads to a picture, on the desktop, from the real
   UI code: the SDK's display, LED and control calls are replaced by stand-ins
   that record what they are given. Run with test/preview.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "controls.h"
#include "display.h"
#include "engine.h"
#include "leds.h"
#include "mirror.h"
#include "output.h"
#include "store.h"
#include "synth/synth.h"
#include "system.h"
#include "ui.h"

/* --- stand-ins for the SDK ------------------------------------------------ */

static uint8_t oled[DISPLAY_PAGES][DISPLAY_WIDTH];
static uint8_t pads[8][16][3];
static bool held_buttons[BTN_COUNT];
static uint32_t fake_us;

void display_write(int page, int column, const uint8_t *data, size_t len)
{
    memcpy(&oled[page][column], data, len);
}
void leds_set(int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
    pads[y][x][0] = r;
    pads[y][x][1] = g;
    pads[y][x][2] = b;
}
bool leds_busy(void) { return false; }
bool leds_show(void) { return true; }
void leds_button(button_led_t led, bool on) { (void)led; (void)on; }
bool button_pressed(button_t b) { return held_buttons[b]; }
int enc_read(int i) { (void)i; return 0; }
bool store_slot_used(int slot) { return slot == 0 || slot == 2; }
bool store_load_scene(int slot, life_scene_t *s) { (void)slot; (void)s; return false; }
store_result_t store_save_scene(int slot, const life_scene_t *s) { (void)slot; (void)s; return STORE_OK; }
store_result_t store_save_settings(const life_settings_t *c) { (void)c; return STORE_OK; }
void output_panic(void) {}
uint32_t system_micros(void) { return fake_us; }
void system_enter_bootloader(void) { exit(0); }
void system_delay_ms(uint32_t ms) { (void)ms; }
bool synth_streaming(void) { return true; }
int synth_load(void) { return 34; }
bool mirror_button_held(button_t b) { (void)b; return false; }
int mirror_take_turn(int enc) { (void)enc; return 0; }
void mirror_turned(int enc, int steps) { (void)enc; (void)steps; }

/* --- the picture ------------------------------------------------------------ */

#define SCALE 3
#define OLED_W (DISPLAY_WIDTH * SCALE)
#define OLED_H (DISPLAY_HEIGHT * SCALE)
#define PAD 22
#define GRID_W (16 * PAD)
#define FRAME_W (OLED_W + 24 + GRID_W)
#define FRAME_H (OLED_H > 8 * PAD ? OLED_H : 8 * PAD)
#define FRAMES 6
#define IMG_W (FRAME_W + 32)
#define IMG_H ((FRAME_H + 40) * FRAMES + 16)

static uint8_t img[IMG_H][IMG_W][3];

static void put(int x, int y, int r, int g, int b)
{
    if (x < 0 || y < 0 || x >= IMG_W || y >= IMG_H) return;
    img[y][x][0] = (uint8_t)r;
    img[y][x][1] = (uint8_t)g;
    img[y][x][2] = (uint8_t)b;
}

static void capture(int frame)
{
    int ox = 16, oy = 16 + frame * (FRAME_H + 40);
    for (int y = 0; y < DISPLAY_HEIGHT; ++y)
        for (int x = 0; x < DISPLAY_WIDTH; ++x) {
            bool on = oled[y / 8][x] & (1u << (y % 8));
            for (int i = 0; i < SCALE; ++i)
                for (int j = 0; j < SCALE; ++j)
                    put(ox + x * SCALE + i, oy + y * SCALE + j, on ? 235 : 8, on ? 240 : 10, on ? 255 : 14);
        }
    int gx = ox + OLED_W + 24;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x) {
            /* LEDs top out at 76: scale up so the picture reads like the panel */
            int r = pads[y][x][0] * 3, g = pads[y][x][1] * 3, b = pads[y][x][2] * 3;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            bool off = !r && !g && !b;
            for (int i = 2; i < PAD - 2; ++i)
                for (int j = 2; j < PAD - 2; ++j)
                    put(gx + x * PAD + i, oy + y * PAD + j, off ? 34 : r, off ? 34 : g, off ? 38 : b);
        }
}

static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n%d %d\n255\n", IMG_W, IMG_H);
    fwrite(img, sizeof(img), 1, f);
    fclose(f);
}

/* --- scenes --------------------------------------------------------------- */

static engine_t eng;
static transport_t tr;
static ui_t ui;
static const engine_sink_t quiet = { 0, 0, 0, 0 };

static void run_ms(int ms)
{
    for (int i = 0; i < ms; ++i) {
        fake_us += 1000;
        int64_t ph = transport_update(&tr, fake_us);
        if (tr.running && !eng.playing) engine_start(&eng, ph);
        engine_set_us_per_qn(&eng, transport_us_per_qn(&tr));
        engine_update(&eng, ph, fake_us);
    }
}

static void draw(int frame, uint32_t now_ms)
{
    ui_draw_grid(&ui, fake_us);
    ui_draw_screen(&ui, now_ms);
    capture(frame);
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "preview.ppm";
    for (int y = 0; y < IMG_H; ++y)
        for (int x = 0; x < IMG_W; ++x) put(x, y, 20, 20, 24);

    fake_us = 1000;
    engine_init(&eng, &quiet, NULL);
    eng.s.gen_rate = 6;   /* a generation a beat, so the world moves in the preview */
    transport_init(&tr, CLK_INTERNAL, 120, 4);
    ui_init(&ui, &eng, &tr);
    ui.flash_ok = true;
    transport_play(&tr, fake_us);
    run_ms(2210);

    uint32_t now_ms = 5000;
    draw(0, now_ms);                       /* home page, running */

    ui.voice = 1;
    ui.group = GROUP_VOICE;
    draw(1, now_ms);                       /* voice 2, play page */

    ui.group = GROUP_GLOBAL;
    ui.page[GROUP_GLOBAL] = 1;
    engine_set_loop(&eng, 8);
    ui.big_enc = 2;
    ui.big_until = now_ms + 1000;
    draw(2, now_ms);                       /* turning the loop encoder */

    ui.big_enc = -1;
    ui.window = 0;
    ui.group = GROUP_VOICE;
    ui.page[GROUP_VOICE] = 2;
    ui.keyboard = true;
    engine_key_on(&eng, 1, 4, 5);
    draw(3, now_ms);                       /* keyboard mode, voice 2 */

    ui.keyboard = false;
    ui.mode = MODE_SAVE;
    ui.slot = 2;
    ui.confirm = true;
    draw(4, now_ms);                       /* save page, confirming */

    ui.mode = MODE_PAGES;
    ui.group = GROUP_CONFIG;
    ui.page[GROUP_CONFIG] = 1;
    ui.window = 8;
    draw(5, now_ms);                       /* config, clock page */

    write_ppm(out);
    return 0;
}
