/* A frame buffer for the 128 x 64 OLED, with the SDK examples' 5x7 font. */
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include <stdbool.h>

#define GFX_CHAR_W 6   /* 5 pixels plus a space */

void gfx_clear(void);
void gfx_pixel(int x, int y, bool on);
void gfx_rect(int x, int y, int w, int h, bool on);
/* scale 1 or 2. Returns the x after the text. */
int gfx_text(int x, int y, const char *s, bool on, int scale);
int gfx_text_width(const char *s, int scale);
void gfx_flush(void);
/* the frame buffer: [page][column], as the display takes it */
const uint8_t (*gfx_frame(void))[128];

#endif
