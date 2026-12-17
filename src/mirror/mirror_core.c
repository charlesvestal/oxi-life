/* The mirror's protocol: mirror_core.h. */
#include "mirror_core.h"

#include <string.h>

#define H0 0xF0
#define H1 0x7D
#define H2 0x4F
#define IN_REMOTE 0x10
#define IN_SUB 0x20
#define IN_UNSUB 0x21
#define OUT_STATE 0x70
#define OUT_OLED 0x71
#define OUT_ROW 0x72
#define OUT_EVENT 0x73
#define OUT_SYNC 0x74
#define OUT_LIGHTS 0x75

/* scan positions */
#define POS_ROWS MR_SEGS
#define POS_LIGHTS (MR_SEGS + MR_PAD_ROWS)
#define POS_IDLE (POS_LIGHTS + 1)

void mr_init(mr_t *m)
{
    memset(m, 0, sizeof *m);
    m->next = POS_IDLE;
}

uint32_t mr_hash(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u; /* FNV-1a */
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

size_t mr_pack7(const uint8_t *in, size_t n, uint8_t *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i += 7) {
        size_t k = n - i < 7 ? n - i : 7;
        uint8_t top = 0;
        for (size_t j = 0; j < k; j++) top |= (uint8_t)((in[i + j] >> 7) << j);
        out[o++] = top;
        for (size_t j = 0; j < k; j++) out[o++] = in[i + j] & 0x7F;
    }
    return o;
}

static void refresh_all(mr_t *m, uint32_t now)
{
    m->seg_ok = m->row_ok = 0;
    m->light_ok = m->state_ok = false;
    m->full_t0 = now;
}

static bool bit(const uint8_t *bits, int i) { return bits[i >> 3] >> (i & 7) & 1; }
static void set_bit(uint8_t *bits, int i, bool on)
{
    if (on) bits[i >> 3] |= (uint8_t)(1u << (i & 7));
    else bits[i >> 3] &= (uint8_t)~(1u << (i & 7));
}

static void queue_in(mr_t *m, int kind, int a, int b, int v)
{
    if (m->in_n == MR_EVENTS) return;
    mr_event_t *e = &m->in[(m->in_head + m->in_n++) % MR_EVENTS];
    *e = (mr_event_t){ (uint8_t)kind, (uint8_t)a, (uint8_t)b, 1, (int8_t)v };
}

/* let go of everything the computer holds */
static void release_all(mr_t *m)
{
    for (int y = 0; y < MR_PAD_ROWS; y++)
        for (int x = 0; x < MR_PAD_COLS; x++)
            if (bit(m->held_pad[y], x)) {
                set_bit(m->held_pad[y], x, false);
                queue_in(m, MR_PAD, x, y, 0);
            }
    for (int b = 0; b < MR_BUTTONS; b++)
        if (bit(m->held_btn, b)) {
            set_bit(m->held_btn, b, false);
            queue_in(m, MR_BUTTON, b, 0, 0);
        }
}

static void remote(mr_t *m, const uint8_t *p)
{
    int kind = p[0], a = p[1], b = p[2], v = p[3];
    if (kind == MR_PAD && a < MR_PAD_COLS && b < MR_PAD_ROWS && v <= 1) {
        if (bit(m->held_pad[b], a) == (v != 0)) return; /* already so */
        set_bit(m->held_pad[b], a, v != 0);
        queue_in(m, MR_PAD, a, b, v);
    } else if (kind == MR_BUTTON && a < MR_BUTTONS && v <= 1) {
        if (bit(m->held_btn, a) == (v != 0)) return;
        set_bit(m->held_btn, a, v != 0);
        queue_in(m, MR_BUTTON, a, 0, v);
    } else if (kind == MR_TURN && a < MR_ENCS && v >= 1) {
        m->enc[a] += v - 64;
    }
}

bool mr_handle(mr_t *m, const uint8_t *msg, size_t len, uint32_t now)
{
    if (len < 5 || msg[0] != H0 || msg[1] != H1 || msg[2] != H2 || msg[len - 1] != 0xF7) return false;
    switch (msg[3]) {
    case IN_SUB:
        m->keepalive_ms = now;
        if (!m->on) {
            m->on = true;
            m->ev_n = 0;
            m->next = POS_IDLE;
            m->frame_t0 = now - MR_FRAME_MS;
            refresh_all(m, now);
        } else if (len == 6 && (msg[4] & 1)) {
            refresh_all(m, now);
        }
        return true;
    case IN_UNSUB:
        m->on = false;
        release_all(m);
        return true;
    case IN_REMOTE:
        if (len == 9) remote(m, msg + 4);
        return true;
    default:
        return true; /* ours, but not one we know */
    }
}

void mr_event(mr_t *m, int kind, int a, int b, int v, bool rem)
{
    if (!m->on) return;
    if (kind == MR_TURN && m->ev_n > 0) { /* add to the last turn of the same encoder */
        mr_event_t *e = &m->ev[(m->ev_head + m->ev_n - 1) % MR_EVENTS];
        int sum = e->v + v;
        if (e->kind == MR_TURN && e->a == a && e->src == rem && sum >= -63 && sum <= 63) {
            e->v = (int8_t)sum;
            return;
        }
    }
    if (m->ev_n == MR_EVENTS) return;
    if (v > 63) v = 63;
    if (v < -63) v = -63;
    m->ev[(m->ev_head + m->ev_n++) % MR_EVENTS] = (mr_event_t){ (uint8_t)kind, (uint8_t)a, (uint8_t)b, rem, (int8_t)v };
}

bool mr_take(mr_t *m, mr_event_t *e)
{
    if (!m->in_n) return false;
    *e = m->in[m->in_head];
    m->in_head = (uint8_t)((m->in_head + 1) % MR_EVENTS);
    m->in_n--;
    return true;
}

int mr_take_turn(mr_t *m, int enc)
{
    int n = m->enc[enc];
    m->enc[enc] = 0;
    return n;
}

bool mr_button_held(const mr_t *m, int b) { return b >= 0 && b < MR_BUTTONS && bit(m->held_btn, b); }
bool mr_pad_held(const mr_t *m, int x, int y)
{
    return x >= 0 && x < MR_PAD_COLS && y >= 0 && y < MR_PAD_ROWS && bit(m->held_pad[y], x);
}

static bool send(mr_t *m, const mr_src_t *src, const uint8_t *msg, size_t len)
{
    if (!src->write(msg, len)) return false;
    m->bytes += (uint32_t)len;
    return true;
}

static size_t text(uint8_t *out, const char *s, size_t max)
{
    size_t n = 0;
    for (; s && *s && n < max; s++) out[n++] = (uint8_t)(*s >= 0x20 && *s < 0x7F ? *s : '?');
    return n;
}

/* one packed message: header, cmd, up to two argument bytes, data */
static bool send_packed(mr_t *m, const mr_src_t *src, uint8_t cmd, int a, int b, const uint8_t *data, size_t n)
{
    uint8_t msg[MR_MSG_MAX];
    size_t k = 0;
    msg[k++] = H0, msg[k++] = H1, msg[k++] = H2, msg[k++] = cmd;
    if (a >= 0) msg[k++] = (uint8_t)a;
    if (b >= 0) msg[k++] = (uint8_t)b;
    k += mr_pack7(data, n, msg + k);
    msg[k++] = 0xF7;
    return send(m, src, msg, k);
}

static bool send_sync(mr_t *m, const mr_src_t *src)
{
    uint8_t msg[] = { H0, H1, H2, OUT_SYNC, m->seq, 0xF7 };
    if (!send(m, src, msg, sizeof msg)) return false;
    m->seq = (m->seq + 1) & 0x7F;
    m->sync_due = false;
    return true;
}

void mr_poll(mr_t *m, uint32_t now, const mr_src_t *src)
{
    if (!m->on) return;
    if (now - m->keepalive_ms >= MR_KEEPALIVE_MS) {
        m->on = false;
        release_all(m);
        return;
    }
    if (now - m->full_t0 >= MR_FULL_MS) refresh_all(m, now);

    /* inputs first, at once */
    while (m->ev_n) {
        const mr_event_t *e = &m->ev[m->ev_head];
        uint8_t v = (uint8_t)(e->kind == MR_TURN ? e->v + 64 : e->v != 0);
        uint8_t msg[] = { H0, H1, H2, OUT_EVENT, e->kind, e->a, e->b, v, e->src, 0xF7 };
        if (!send(m, src, msg, sizeof msg)) return;
        m->ev_head = (uint8_t)((m->ev_head + 1) % MR_EVENTS);
        m->ev_n--;
    }
    if (!m->state_ok) {
        uint8_t msg[4 + 1 + 24 + 1 + 12 + 1];
        size_t k = 0;
        msg[k++] = H0, msg[k++] = H1, msg[k++] = H2, msg[k++] = OUT_STATE, msg[k++] = MR_PROTO;
        k += text(msg + k, src->name, 24);
        msg[k++] = 0;
        k += text(msg + k, src->version, 12);
        msg[k++] = 0xF7;
        if (!send(m, src, msg, k)) return;
        m->state_ok = true;
    }
    if (m->sync_due && !send_sync(m, src)) return;

    if (m->next == POS_IDLE) {
        if (now - m->frame_t0 < MR_FRAME_MS) return;
        m->frame_t0 = now;
        m->next = 0;
        m->any = false;
    }
    for (int budget = MR_SEGS_PER_POLL; m->next < POS_IDLE && budget > 0; budget--, m->next++) {
        int s = m->next;
        if (s < POS_ROWS) {
            int page = s / (MR_OLED_W / MR_SEG_COLS), col = s % (MR_OLED_W / MR_SEG_COLS) * MR_SEG_COLS;
            const uint8_t *p = src->oled + page * MR_OLED_W + col;
            uint32_t h = mr_hash(p, MR_SEG_COLS);
            if ((m->seg_ok >> s & 1) && h == m->seg_hash[s]) continue;
            if (!send_packed(m, src, OUT_OLED, page, col, p, MR_SEG_COLS)) return;
            m->seg_hash[s] = h;
            m->seg_ok |= 1u << s;
        } else if (s < POS_LIGHTS) {
            int y = s - POS_ROWS;
            const uint8_t *p = &src->pads[y][0][0];
            uint32_t h = mr_hash(p, MR_ROW_BYTES);
            if ((m->row_ok >> y & 1) && h == m->row_hash[y]) continue;
            if (!send_packed(m, src, OUT_ROW, y, -1, p, MR_ROW_BYTES)) return;
            m->row_hash[y] = h;
            m->row_ok |= 1u << y;
        } else {
            uint32_t h = mr_hash(src->lights, MR_LIGHT_BYTES);
            if (m->light_ok && h == m->light_hash) continue;
            if (!send_packed(m, src, OUT_LIGHTS, -1, -1, src->lights, MR_LIGHT_BYTES)) return;
            m->light_hash = h;
            m->light_ok = true;
        }
        m->any = true;
    }
    if (m->next == POS_IDLE && m->any) {
        m->any = false;
        m->frames++;
        m->sync_due = true;
        send_sync(m, src);
    }
}
