#include "record.h"

#include <string.h>

uint32_t record_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

typedef struct {
    uint8_t *buf;
    size_t len;
} writer_t;

static void put8(writer_t *w, uint8_t v) { w->buf[w->len++] = v; }
static void put16(writer_t *w, uint16_t v) { put8(w, (uint8_t)v); put8(w, (uint8_t)(v >> 8)); }
static void put32(writer_t *w, uint32_t v) { put16(w, (uint16_t)v); put16(w, (uint16_t)(v >> 16)); }
static void putn(writer_t *w, const uint8_t *v, size_t n) { memcpy(w->buf + w->len, v, n); w->len += n; }

typedef struct {
    const uint8_t *buf;
    size_t len, pos;
    bool ok;
} reader_t;

static uint8_t get8(reader_t *r)
{
    if (r->pos >= r->len) { r->ok = false; return 0; }
    return r->buf[r->pos++];
}
static uint16_t get16(reader_t *r) { uint16_t lo = get8(r); return (uint16_t)(lo | (get8(r) << 8)); }
static void getn(reader_t *r, uint8_t *v, size_t n) { for (size_t i = 0; i < n; ++i) v[i] = get8(r); }

static void begin(writer_t *w, uint8_t *buf, uint8_t kind)
{
    w->buf = buf;
    w->len = 0;
    putn(w, (const uint8_t *)"OXLF", 4);
    put8(w, RECORD_VERSION);
    put8(w, kind);
    put16(w, 0);   /* payload length, filled in by finish */
}

static size_t finish(writer_t *w)
{
    uint16_t payload = (uint16_t)(w->len - RECORD_HEADER);
    w->buf[6] = (uint8_t)payload;
    w->buf[7] = (uint8_t)(payload >> 8);
    put32(w, record_crc32(w->buf, w->len));
    return w->len;
}

/* Checks everything around the payload and leaves r at its start. */
static bool open_record(reader_t *r, const uint8_t *buf, size_t len, uint8_t kind)
{
    r->buf = buf;
    r->len = len;
    r->pos = 0;
    r->ok = true;
    if (len < RECORD_HEADER + 4 || memcmp(buf, "OXLF", 4) != 0) return false;
    if (buf[4] < 1 || buf[4] > RECORD_VERSION || buf[5] != kind) return false;
    size_t payload = (size_t)buf[6] | ((size_t)buf[7] << 8);
    size_t total = RECORD_HEADER + payload + 4;
    if (total > len || total > RECORD_MAX) return false;
    uint32_t stored = (uint32_t)buf[total - 4] | ((uint32_t)buf[total - 3] << 8) |
                      ((uint32_t)buf[total - 2] << 16) | ((uint32_t)buf[total - 1] << 24);
    if (stored != record_crc32(buf, total - 4)) return false;
    r->len = total - 4;
    r->pos = RECORD_HEADER;
    return true;
}

size_t record_encode_scene(const life_scene_t *s, uint8_t *buf)
{
    writer_t w;
    begin(&w, buf, RECORD_SCENE);
    for (int x = 0; x < LIFE_W; ++x) put16(&w, life_column_mask(&s->world, x));
    putn(&w, s->muted, LIFE_VOICES);
    putn(&w, s->rate, LIFE_VOICES);
    putn(&w, s->order, LIFE_VOICES);
    putn(&w, s->pick, LIFE_VOICES);
    putn(&w, (const uint8_t *)s->pitch, LIFE_VOICES);
    putn(&w, s->length, LIFE_VOICES);
    putn(&w, s->accent, LIFE_VOICES);
    putn(&w, s->chance, LIFE_VOICES);
    putn(&w, s->ratchet, LIFE_VOICES);
    putn(&w, s->tie, LIFE_VOICES);
    putn(&w, s->every, LIFE_VOICES);
    putn(&w, s->channel, LIFE_VOICES);
    put8(&w, s->gen_rate);
    put8(&w, s->floor);
    put8(&w, s->seed_amount);
    put8(&w, s->stall);
    put8(&w, s->freeze);
    put8(&w, s->rule);
    put8(&w, s->swing);
    put8(&w, s->swing_pattern);
    put8(&w, s->loop_len);
    put16(&w, s->bpm);
    putn(&w, s->sound, LIFE_VOICES);
    putn(&w, (const uint8_t *)s->shape, LIFE_VOICES);
    putn(&w, s->attack, LIFE_VOICES);
    putn(&w, s->decay, LIFE_VOICES);
    putn(&w, s->sustain, LIFE_VOICES);
    putn(&w, s->release, LIFE_VOICES);
    putn(&w, s->level, LIFE_VOICES);
    put8(&w, s->reverb);
    put8(&w, s->space);
    put8(&w, s->echo);
    put8(&w, s->echo_time);
    return finish(&w);
}

bool record_decode_scene(const uint8_t *buf, size_t len, life_scene_t *out)
{
    reader_t r;
    if (!open_record(&r, buf, len, RECORD_SCENE)) return false;
    life_scene_t s;
    engine_default_scene(&s);   /* a version-1 scene keeps the default sounds */
    life_clear(&s.world);
    for (int x = 0; x < LIFE_W; ++x) {
        uint16_t col = get16(&r);
        for (int y = 0; y < LIFE_H; ++y) life_set(&s.world, x, y, (col >> y) & 1u);
    }
    getn(&r, s.muted, LIFE_VOICES);
    getn(&r, s.rate, LIFE_VOICES);
    getn(&r, s.order, LIFE_VOICES);
    getn(&r, s.pick, LIFE_VOICES);
    getn(&r, (uint8_t *)s.pitch, LIFE_VOICES);
    getn(&r, s.length, LIFE_VOICES);
    getn(&r, s.accent, LIFE_VOICES);
    getn(&r, s.chance, LIFE_VOICES);
    getn(&r, s.ratchet, LIFE_VOICES);
    getn(&r, s.tie, LIFE_VOICES);
    getn(&r, s.every, LIFE_VOICES);
    getn(&r, s.channel, LIFE_VOICES);
    s.gen_rate = get8(&r);
    s.floor = get8(&r);
    s.seed_amount = get8(&r);
    s.stall = get8(&r);
    s.freeze = get8(&r);
    s.rule = get8(&r);
    s.swing = get8(&r);
    s.swing_pattern = get8(&r);
    s.loop_len = get8(&r);
    s.bpm = get16(&r);
    if (buf[4] >= 2) {
        getn(&r, s.sound, LIFE_VOICES);
        getn(&r, (uint8_t *)s.shape, LIFE_VOICES);
        getn(&r, s.attack, LIFE_VOICES);
        getn(&r, s.decay, LIFE_VOICES);
        getn(&r, s.sustain, LIFE_VOICES);
        getn(&r, s.release, LIFE_VOICES);
        getn(&r, s.level, LIFE_VOICES);
        s.reverb = get8(&r);
        s.space = get8(&r);
        s.echo = get8(&r);
        s.echo_time = get8(&r);
    }
    if (!r.ok) return false;
    *out = s;
    return true;
}

size_t record_encode_settings(const life_settings_t *c, uint8_t *buf)
{
    writer_t w;
    begin(&w, buf, RECORD_SETTINGS);
    put8(&w, c->root);
    put8(&w, c->scale);
    put8(&w, c->octave);
    put8(&w, c->ports);
    put8(&w, c->cv_range);
    put8(&w, c->gate_10v);
    put8(&w, c->clock_src);
    put8(&w, c->clock_in_ppqn);
    put8(&w, c->clock_out_ppqn);
    put8(&w, c->midi_clock_out);
    put8(&w, c->send_cc);
    put8(&w, c->cc_in);
    put8(&w, c->cc_echo);
    put8(&w, c->cv_world);
    put8(&w, c->note_in);
    put8(&w, c->keys_vel);
    put8(&w, c->sys_channel);
    put8(&w, c->synth);
    put8(&w, c->jack_rate);
    put8(&w, c->jack_level);
    put8(&w, c->jack_mode);
    return finish(&w);
}

bool record_decode_settings(const uint8_t *buf, size_t len, life_settings_t *out)
{
    reader_t r;
    if (!open_record(&r, buf, len, RECORD_SETTINGS)) return false;
    life_settings_t c;
    engine_default_settings(&c);
    c.root = get8(&r);
    c.scale = get8(&r);
    c.octave = get8(&r);
    c.ports = get8(&r);
    c.cv_range = get8(&r);
    c.gate_10v = get8(&r);
    c.clock_src = get8(&r);
    c.clock_in_ppqn = get8(&r);
    c.clock_out_ppqn = get8(&r);
    c.midi_clock_out = get8(&r);
    c.send_cc = get8(&r);
    c.cc_in = get8(&r);
    c.cc_echo = get8(&r);
    c.cv_world = get8(&r);
    c.note_in = get8(&r);
    c.keys_vel = get8(&r);
    c.sys_channel = get8(&r);
    if (buf[4] >= 2) c.synth = get8(&r);
    if (buf[4] >= 3) {
        c.jack_rate = get8(&r);
        c.jack_level = get8(&r);
    }
    if (buf[4] >= 4) c.jack_mode = get8(&r);
    if (!r.ok) return false;
    *out = c;
    return true;
}
