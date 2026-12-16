/* Scenes and settings as bytes, for the external flash.

   A record is: "OXLF", a version byte, a kind byte, the payload length (2
   bytes, little-endian), the payload, then a CRC-32 of everything before it.
   Anything that fails a check reads as nothing. Pure, so the tests can
   round-trip it. */
#ifndef RECORD_H
#define RECORD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "engine.h"

#define RECORD_VERSION   4   /* 2 added the synth, 3 and 4 the jack settings; older ones still read */
#define RECORD_SCENE     1
#define RECORD_SETTINGS  2
#define RECORD_HEADER    8
#define RECORD_MAX       256

uint32_t record_crc32(const uint8_t *data, size_t len);

/* Encode into buf (RECORD_MAX bytes); returns the record's length. */
size_t record_encode_scene(const life_scene_t *s, uint8_t *buf);
size_t record_encode_settings(const life_settings_t *c, uint8_t *buf);

/* False and nothing changed if the record is missing, damaged or of another
   kind or version. Values are not range-checked here: the engine clamps them. */
bool record_decode_scene(const uint8_t *buf, size_t len, life_scene_t *s);
bool record_decode_settings(const uint8_t *buf, size_t len, life_settings_t *c);

#endif
