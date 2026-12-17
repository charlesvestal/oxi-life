/* Mac tests for the mirror's protocol (src/mirror_core.c). */
#include <stdio.h>
#include <string.h>

#include "mirror_core.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* what the "computer" got */
static uint8_t sent[4096][MR_MSG_MAX];
static size_t sent_len[4096], nsent;
static int room = 1 << 30; /* messages that still fit */

static bool wr(const uint8_t *msg, size_t len)
{
    if (room <= 0) return false;
    room--;
    memcpy(sent[nsent], msg, len);
    sent_len[nsent++] = len;
    return true;
}

static int count(uint8_t cmd)
{
    int n = 0;
    for (size_t i = 0; i < nsent; i++) n += sent[i][3] == cmd;
    return n;
}

static size_t unpack7(const uint8_t *in, size_t n, uint8_t *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i += 8)
        for (size_t j = 1; j < 8 && i + j < n; j++) out[o++] = (uint8_t)(in[i + j] | ((in[i] >> (j - 1) & 1) << 7));
    return o;
}

static uint8_t oled[MR_OLED_BYTES], pads[MR_PAD_ROWS][MR_PAD_COLS][3], lights[MR_LIGHT_BYTES];
static mr_src_t src = { oled, pads, lights, "Oxi LOOM", "0.2", wr };

static void sysex(mr_t *m, const uint8_t *b, size_t n, uint32_t t) { CHECK(mr_handle(m, b, n, t)); }
static const uint8_t SUB[] = { 0xF0, 0x7D, 0x4F, 0x20, 0xF7 };

/* poll until a frame is done */
static void frame(mr_t *m, uint32_t *t)
{
    for (int i = 0; i < 20; i++) mr_poll(m, (*t)++, &src);
    *t += MR_FRAME_MS;
}

int main(void)
{
    mr_t m;
    mr_init(&m);
    uint32_t t = 1000;

    /* pack and unpack */
    uint8_t raw[48], packed[64], back[48];
    for (int i = 0; i < 48; i++) raw[i] = (uint8_t)(i * 37 + 200);
    size_t pn = mr_pack7(raw, 48, packed);
    CHECK(pn == 48 + 7);
    for (size_t i = 0; i < pn; i++) CHECK(packed[i] < 0x80);
    CHECK(unpack7(packed, pn, back) == 48 && !memcmp(raw, back, 48));

    /* not ours */
    CHECK(!mr_handle(&m, (const uint8_t[]){ 0xF0, 0x00, 0x21, 0x5B, 0xF7 }, 5, t));

    /* nothing goes out before a subscribe */
    mr_poll(&m, t, &src);
    CHECK(nsent == 0);

    /* subscribe: state, 32 segments, 8 rows, lights, sync */
    sysex(&m, SUB, sizeof SUB, t);
    frame(&m, &t);
    CHECK(count(0x70) == 1);
    CHECK(count(0x71) == 32);
    CHECK(count(0x72) == 8);
    CHECK(count(0x75) == 1);
    CHECK(count(0x74) == 1);
    for (size_t i = 0; i < nsent; i++) {
        CHECK(sent_len[i] <= MR_MSG_MAX && sent[i][sent_len[i] - 1] == 0xF7);
        for (size_t j = 1; j < sent_len[i] - 1; j++) CHECK(sent[i][j] < 0x80);
    }

    /* nothing changed: nothing sent */
    nsent = 0;
    frame(&m, &t);
    CHECK(nsent == 0);

    /* one pixel and one pad change: one segment, one row */
    oled[3 * 128 + 70] = 0x81;
    pads[5][9][1] = 76;
    frame(&m, &t);
    CHECK(count(0x71) == 1 && count(0x72) == 1 && count(0x74) == 1);
    for (size_t i = 0; i < nsent; i++) {
        if (sent[i][3] == 0x71) {
            CHECK(sent[i][4] == 3 && sent[i][5] == 64);
            uint8_t seg[32];
            CHECK(unpack7(&sent[i][6], sent_len[i] - 7, seg) == 32 && seg[6] == 0x81);
        }
        if (sent[i][3] == 0x72) {
            uint8_t row[48];
            CHECK(sent[i][4] == 5);
            CHECK(unpack7(&sent[i][5], sent_len[i] - 6, row) == 48 && row[9 * 3 + 1] == 76);
        }
    }

    /* a full USB queue: carries on where it stopped */
    nsent = 0;
    memset(oled, 0x55, sizeof oled);
    room = 3;
    frame(&m, &t);
    CHECK(count(0x71) == 3);
    room = 1 << 30;
    frame(&m, &t);
    CHECK(count(0x71) == 32);

    /* inputs: panel events go out, turns add up */
    nsent = 0;
    mr_event(&m, MR_PAD, 2, 3, 1, false);
    mr_event(&m, MR_TURN, 1, 0, 2, false);
    mr_event(&m, MR_TURN, 1, 0, -5, false);
    mr_poll(&m, t, &src);
    CHECK(count(0x73) == 2);
    CHECK(sent[0][4] == MR_PAD && sent[0][5] == 2 && sent[0][6] == 3 && sent[0][7] == 1 && sent[0][8] == 0);
    CHECK(sent[1][4] == MR_TURN && sent[1][7] == 64 - 3);

    /* remote: a pad down and up, a button, a turn */
    mr_event_t e;
    sysex(&m, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x10, 0, 15, 7, 1, 0xF7 }, 9, t);
    sysex(&m, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x10, 0, 15, 7, 1, 0xF7 }, 9, t); /* again: ignored */
    sysex(&m, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x10, 1, 25, 0, 1, 0xF7 }, 9, t);
    sysex(&m, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x10, 2, 3, 0, 64 + 4, 0xF7 }, 9, t);
    sysex(&m, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x10, 0, 16, 0, 1, 0xF7 }, 9, t); /* x out of range */
    CHECK(mr_take(&m, &e) && e.kind == MR_PAD && e.a == 15 && e.b == 7 && e.v == 1);
    CHECK(mr_take(&m, &e) && e.kind == MR_BUTTON && e.a == 25 && e.v == 1);
    CHECK(!mr_take(&m, &e));
    CHECK(mr_pad_held(&m, 15, 7) && !mr_pad_held(&m, 14, 7) && mr_button_held(&m, 25) && !mr_button_held(&m, 24));
    CHECK(mr_take_turn(&m, 3) == 4 && mr_take_turn(&m, 3) == 0);

    /* the keepalive runs out: stops, and lets go of what the computer held */
    t += MR_KEEPALIVE_MS;
    mr_poll(&m, t, &src);
    CHECK(!m.on);
    CHECK(mr_take(&m, &e) && e.kind == MR_PAD && e.a == 15 && e.b == 7 && e.v == 0);
    CHECK(mr_take(&m, &e) && e.kind == MR_BUTTON && e.a == 25 && e.v == 0);
    CHECK(!mr_take(&m, &e));
    CHECK(!mr_pad_held(&m, 15, 7) && !mr_button_held(&m, 25));

    /* subscribing again sends everything */
    nsent = 0;
    sysex(&m, SUB, sizeof SUB, t);
    frame(&m, &t);
    CHECK(count(0x71) == 32 && count(0x72) == 8 && count(0x70) == 1);

    /* unsubscribe */
    sysex(&m, (const uint8_t[]){ 0xF0, 0x7D, 0x4F, 0x21, 0xF7 }, 5, t);
    nsent = 0;
    frame(&m, &t);
    CHECK(!m.on && nsent == 0);

    printf("mirror: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
