#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "store.h"
#include "synth/synth.h"
#include "ui.h"

#define RIGHT_X 64
#define RIGHT_W 64
#define RIGHT_EDGE 128

/* The whole world at 4 px a cell. Rows on the pads draw as full cells, the
   rest as small ones; a bar on the right edge marks the pads' window. The
   columns voices stand on show dots in their empty cells. */
static void draw_minimap(const ui_t *u)
{
    const engine_t *e = u->e;
    bool head[16] = { false };
    for (int v = 0; v < LIFE_VOICES; ++v)
        if (e->playing && engine_voice_audible(e, v)) head[engine_voice_column(e, v)] = true;

    for (int y = 0; y < LIFE_H; ++y) {
        bool in_window = y >= u->window && y < u->window + 8;
        for (int x = 0; x < LIFE_W; ++x) {
            int px = x * 4, py = y * 4;
            if (life_get(&e->s.world, x, y)) {
                if (in_window) gfx_rect(px, py, 3, 3, true);
                else gfx_rect(px + 1, py + 1, 2, 2, true);
            } else if (head[x]) {
                gfx_pixel(px + 1, py + 1, true);
            }
        }
    }
    gfx_rect(63, u->window * 4, 1, 31, true);
}

/* Up to two lines of about 10 characters, split at a space where possible. */
static void draw_wrapped(int x, int y, const char *s)
{
    char line[11];
    int max = RIGHT_W / GFX_CHAR_W;
    for (int row = 0; row < 2 && *s; ++row) {
        int n = (int)strlen(s);
        if (n > max) {
            n = max;
            for (int i = max; i > 0; --i)
                if (s[i] == ' ') { n = i; break; }
        }
        memcpy(line, s, (size_t)n);
        line[n] = 0;
        gfx_text(x, y + row * 9, line, true, 1);
        s += n;
        while (*s == ' ') ++s;
    }
}

static void draw_title(const char *text)
{
    gfx_rect(RIGHT_X + 1, 0, RIGHT_W - 1, 9, true);
    gfx_text(RIGHT_X + 3, 1, text, false, 1);
}

static void draw_page_title(const ui_t *u)
{
    const page_t *pg = ui_page(u);
    char title[16];
    if (u->group == GROUP_VOICE) snprintf(title, sizeof(title), "V%d %s", u->voice + 1, pg->name);
    else snprintf(title, sizeof(title), "%s", pg->name);
    draw_title(title);
    /* running: a small triangle at the right of the title, where it fits */
    if (u->t->running && RIGHT_X + 3 + gfx_text_width(title, 1) < RIGHT_EDGE - 8)
        for (int i = 0; i < 3; ++i) gfx_rect(RIGHT_EDGE - 7 + i, 2 + i, 1, 5 - 2 * i, false);
}

static void draw_slots(const ui_t *u)
{
    const page_t *pg = ui_page(u);
    for (int i = 0; i < 4; ++i) {
        param_t p = (param_t)pg->p[i];
        if (p == P_NONE) continue;
        int y = 12 + i * 13;
        char value[16];
        param_format(u->e, p, u->voice, value, sizeof(value));
        if (u->confirm && u->confirm_param == p) snprintf(value, sizeof(value), "AGAIN");
        /* while the computer records, the synth's share of the CPU */
        if (p == P_SYNTH && u->e->cfg.synth && synth_streaming())
            snprintf(value, sizeof(value), "%d%%", synth_load());
        gfx_text(RIGHT_X + 3, y, param_label(p), true, 1);
        int w = gfx_text_width(value, 1);
        gfx_text(RIGHT_EDGE - w, y, value, true, 1);
    }
}

static void draw_big(const ui_t *u)
{
    param_t p = (param_t)ui_page(u)->p[u->big_enc];
    char value[16], detail[40];
    param_format(u->e, p, u->voice, value, sizeof(value));
    param_detail(u->e, p, u->voice, detail, sizeof(detail));
    draw_title(param_label(p));
    int w = gfx_text_width(value, 2);
    int x = RIGHT_X + (RIGHT_W - w) / 2;
    if (x < RIGHT_X + 1) x = RIGHT_X + 1;
    gfx_text(x, 15, value, true, 2);
    draw_wrapped(RIGHT_X + 3, 36, detail);
}

static void draw_store(const ui_t *u)
{
    bool save = u->mode == MODE_SAVE;
    draw_title(save ? "SAVE SCENE" : "LOAD SCENE");
    char slot[8];
    snprintf(slot, sizeof(slot), "%02d", u->slot + 1);
    gfx_text(RIGHT_X + (RIGHT_W - gfx_text_width(slot, 2)) / 2, 14, slot, true, 2);
    const char *state = store_slot_used(u->slot) ? "USED" : "EMPTY";
    gfx_text(RIGHT_X + (RIGHT_W - gfx_text_width(state, 1)) / 2, 32, state, true, 1);
    const char *hint = !save ? "PUSH 1 LOAD" : u->confirm ? "PUSH AGAIN" : "PUSH 1 SAVE";
    gfx_text(RIGHT_X + 3, 50, hint, true, 1);
}

static void draw_toast(const ui_t *u)
{
    draw_title("OXI LIFE");
    draw_wrapped(RIGHT_X + 3, 20, u->toast);
}

void ui_draw_screen(const ui_t *u, uint32_t now_ms)
{
    gfx_clear();
    draw_minimap(u);

    if ((int32_t)(u->toast_until - now_ms) > 0) draw_toast(u);
    else if (u->mode != MODE_PAGES) draw_store(u);
    else if (u->big_enc >= 0 && (int32_t)(u->big_until - now_ms) > 0) draw_big(u);
    else {
        draw_page_title(u);
        draw_slots(u);
    }
    gfx_flush();
}
