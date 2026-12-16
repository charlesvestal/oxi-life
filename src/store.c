#include "store.h"

#include <string.h>

#include "record.h"
#include "storage.h"

static bool ready;
static uint32_t base;
static bool used[STORE_SLOTS];

static uint32_t settings_addr(void) { return base; }
static uint32_t slot_addr(int slot) { return base + (uint32_t)(1 + slot) * STORAGE_SECTOR_SIZE; }

static bool read_scene(uint32_t addr, life_scene_t *s)
{
    uint8_t buf[RECORD_MAX];
    storage_read(addr, buf, sizeof(buf));
    return record_decode_scene(buf, sizeof(buf), s);
}

bool store_init(void)
{
    ready = storage_init();
    if (!ready) return false;
    uint32_t size = storage_size();
    if (size < (STORE_SLOTS + 1) * STORAGE_SECTOR_SIZE + STORAGE_PROTECTED_END) {
        ready = false;
        return false;
    }
    base = size - (STORE_SLOTS + 1) * STORAGE_SECTOR_SIZE;
    for (int i = 0; i < STORE_SLOTS; ++i) {
        life_scene_t s;
        used[i] = read_scene(slot_addr(i), &s);
    }
    return true;
}

bool store_slot_used(int slot)
{
    return ready && slot >= 0 && slot < STORE_SLOTS && used[slot];
}

/* Erase the sector, write the record, read it back. A refused erase leaves the
   sector untouched: nothing is written to it. */
static store_result_t write_record(uint32_t addr, const uint8_t *rec, size_t len)
{
    if (!ready) return STORE_NO_FLASH;
    if (!storage_erase(addr, STORAGE_SECTOR_SIZE)) return STORE_REFUSED;
    if (!storage_write(addr, rec, len)) return STORE_FAILED;
    uint8_t back[RECORD_MAX];
    storage_read(addr, back, len);
    return memcmp(back, rec, len) == 0 ? STORE_OK : STORE_FAILED;
}

store_result_t store_save_scene(int slot, const life_scene_t *s)
{
    if (slot < 0 || slot >= STORE_SLOTS) return STORE_FAILED;
    uint8_t rec[RECORD_MAX];
    size_t len = record_encode_scene(s, rec);
    store_result_t r = write_record(slot_addr(slot), rec, len);
    if (r == STORE_OK) used[slot] = true;
    else if (r == STORE_FAILED) used[slot] = false;
    return r;
}

bool store_load_scene(int slot, life_scene_t *s)
{
    if (!ready || slot < 0 || slot >= STORE_SLOTS) return false;
    return read_scene(slot_addr(slot), s);
}

store_result_t store_save_settings(const life_settings_t *c)
{
    uint8_t rec[RECORD_MAX];
    size_t len = record_encode_settings(c, rec);
    return write_record(settings_addr(), rec, len);
}

bool store_load_settings(life_settings_t *c)
{
    if (!ready) return false;
    uint8_t buf[RECORD_MAX];
    storage_read(settings_addr(), buf, sizeof(buf));
    return record_decode_settings(buf, sizeof(buf), c);
}
