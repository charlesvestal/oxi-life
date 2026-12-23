#include "leds.h"
#include "mirror.h"
#include "ui.h"

/* what the pads and button lights show, for the mirror */
uint8_t ui_pad_rgb[8][16][3];
bool ui_lights[LED_BUTTON_COUNT];

#define FLASH_US 120000u   /* how long a sounding cell shows magenta */

typedef struct { uint8_t r, g, b; } rgb_t;

/* Voice colours: red, green, blue, yellow, as on the Plinky. Blue gets a
   little extra: the blue LEDs are weaker. */
static const rgb_t voice_dim[LIFE_VOICES] = {
    { 9, 0, 0 }, { 0, 9, 0 }, { 0, 1, 12 }, { 8, 6, 0 },
};
static const rgb_t voice_bright[LIFE_VOICES] = {
    { 60, 8, 8 }, { 10, 60, 10 }, { 14, 14, 70 }, { 60, 46, 0 },
};
static const rgb_t alive = { 22, 22, 26 };
static const rgb_t sounding = { 60, 0, 66 };
static const rgb_t pressed = { 50, 50, 58 };

static void set(int x, int y, rgb_t c)
{
    leds_set(x, y, c.r, c.g, c.b);
    ui_pad_rgb[y][x][0] = c.r, ui_pad_rgb[y][x][1] = c.g, ui_pad_rgb[y][x][2] = c.b;
}

static void draw_world(const ui_t *u, uint32_t now_us)
{
    const engine_t *e = u->e;

    /* which audible voice stands on each column, the lowest-numbered first */
    int8_t on_col[16];
    for (int x = 0; x < 16; ++x) on_col[x] = -1;
    for (int v = LIFE_VOICES - 1; v >= 0; --v)
        if (engine_voice_audible(e, v) && e->playing) on_col[engine_voice_column(e, v)] = (int8_t)v;

    for (int y = 0; y < 8; ++y) {
        int wy = u->window + y;
        for (int x = 0; x < 16; ++x) {
            bool live = life_get(&e->s.world, x, wy);
            int v = on_col[x];
            rgb_t c = { 0, 0, 0 };
            if (v >= 0) {
                c = live ? voice_bright[v] : voice_dim[v];
                /* the cell this voice just took */
                if ((e->last_played[v] & (1u << wy)) && (now_us - e->played_at_us[v]) < FLASH_US) c = sounding;
            } else if (live) {
                c = alive;
            }
            set(x, y, c);
        }
    }
}

/* Each column a string one degree above the last, pitch up each column.
   Roots are bright, the rest dim, in the voice's colour. */
static void draw_keyboard(const ui_t *u)
{
    const engine_t *e = u->e;
    int root = engine_root_note(e) % 12;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 16; ++x) {
            int note = engine_key_note(e, u->voice, x, y);
            rgb_t c = ((note - root) % 12 == 0) ? voice_bright[u->voice] : voice_dim[u->voice];
            if (e->key_note[y * 16 + x] != 0xFF) c = pressed;
            set(x, y, c);
        }
}

void ui_draw_grid(const ui_t *u, uint32_t now_us)
{
    if (leds_busy()) return;
    if (u->keyboard) draw_keyboard(u);
    else draw_world(u, now_us);
    leds_show();
}

void ui_draw_buttons(const ui_t *u, uint32_t now_ms)
{
    static int8_t shown[LED_BUTTON_COUNT];
    static bool primed;
    bool want[LED_BUTTON_COUNT] = { false };
    const engine_t *e = u->e;
    bool blink = (now_ms / 250) & 1;

    want[LED_PLAY] = u->t->running;
    want[LED_STOP] = !u->t->running;
    want[LED_REC] = e->s.freeze;
    want[LED_KEYBOARD] = true;          /* always usable, like Random */
    want[LED_PREVIEW] = u->keyboard;    /* the second label: keyboard mode is on */
    want[LED_SAVE] = !(u->mode == MODE_SAVE && u->confirm) || blink;   /* blinks to ask again */
    want[LED_LOAD] = true;
    want[LED_SHIFT] = button_down(BTN_SHIFT);
    want[LED_MUTE] = button_down(BTN_MUTE);
    want[LED_BACK] = !(u->group == GROUP_GLOBAL && u->page[GROUP_GLOBAL] == 0 && u->mode == MODE_PAGES);
    want[LED_CONFIG] = u->group == GROUP_CONFIG;
    want[LED_UP] = u->window > 0;
    want[LED_DOWN] = u->window < 8;
    want[LED_LEFT] = want[LED_RIGHT] = true;
    want[LED_RANDOM] = true;

    static const button_led_t num[LIFE_VOICES] = { LED_SEQ1, LED_SEQ2, LED_SEQ3, LED_SEQ4 };
    static const button_led_t sel[LIFE_VOICES] = { LED_SEQ1_SEL, LED_SEQ2_SEL, LED_SEQ3_SEL, LED_SEQ4_SEL };
    for (int v = 0; v < LIFE_VOICES; ++v) {
        /* a soloed voice blinks, so a solo is never forgotten */
        bool solo = e->solo_mask & (1u << v);
        want[num[v]] = engine_voice_audible(e, v) && (!solo || blink);
        want[sel[v]] = (u->group == GROUP_VOICE || u->keyboard) && u->voice == v;
    }

    for (int i = 0; i < LED_BUTTON_COUNT; ++i) {
        if (primed && shown[i] == (int8_t)want[i]) continue;
        shown[i] = (int8_t)want[i];
        ui_lights[i] = want[i];
        leds_button((button_led_t)i, want[i]);
    }
    primed = true;
}
