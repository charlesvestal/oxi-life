/* Scenes and settings on the external flash.

   The flash also holds the official firmware's projects, and saving here can
   overwrite some of them. Oxi Life only uses the last 17 sectors (68 KB) of
   the chip: one for settings, then one per scene slot, so saving a slot
   erases only that slot. It writes only when the user saves. */
#ifndef STORE_H
#define STORE_H

#include <stdbool.h>

#include "engine.h"

#define STORE_SLOTS 16

typedef enum {
    STORE_OK = 0,
    STORE_REFUSED,   /* the SDK refused the erase (too many in a row): try later */
    STORE_FAILED,    /* written but did not read back */
    STORE_NO_FLASH,
} store_result_t;

bool store_init(void);
bool store_slot_used(int slot);

store_result_t store_save_scene(int slot, const life_scene_t *s);
bool store_load_scene(int slot, life_scene_t *s);

store_result_t store_save_settings(const life_settings_t *c);
bool store_load_settings(life_settings_t *c);

#endif
