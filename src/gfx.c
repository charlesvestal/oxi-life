#include "gfx.h"

#include <stdint.h>
#include <string.h>

#include "display.h"
#include "font.h"

/* Same layout as the display's memory: frame[page][column], bit 0 at the top. */
static uint8_t frame[DISPLAY_PAGES][DISPLAY_WIDTH];

const uint8_t (*gfx_frame(void))[DISPLAY_WIDTH] { return frame; }

void gfx_clear(void) { memset(frame, 0, sizeof(frame)); }

void gfx_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) return;
    uint8_t bit = (uint8_t)(1u << (y % 8));
    if (on) frame[y / 8][x] |= bit;
    else frame[y / 8][x] &= (uint8_t)~bit;
}

void gfx_rect(int x, int y, int w, int h, bool on)
{
    for (int i = 0; i < w; ++i)
        for (int j = 0; j < h; ++j) gfx_pixel(x + i, y + j, on);
}

int gfx_text_width(const char *s, int scale)
{
    return (int)strlen(s) * GFX_CHAR_W * scale;
}

int gfx_text(int x, int y, const char *s, bool on, int scale)
{
    for (; *s; ++s, x += GFX_CHAR_W * scale) {
        char c = (*s < FONT_FIRST || *s > FONT_LAST) ? '?' : *s;
        for (int col = 0; col < FONT_WIDTH; ++col) {
            uint8_t bits = font[c - FONT_FIRST][col];
            for (int row = 0; row < FONT_HEIGHT; ++row)
                if (bits & (1u << row)) gfx_rect(x + col * scale, y + row * scale, scale, scale, on);
        }
    }
    return x;
}

void gfx_flush(void)
{
    for (int page = 0; page < DISPLAY_PAGES; ++page) display_write(page, 0, frame[page], DISPLAY_WIDTH);
}
