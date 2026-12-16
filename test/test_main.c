/* Desktop tests for the hardware-free parts: engine, swing, transport,
   records, params and the CV mapping. Run with test/run.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvmap.h"
#include "engine.h"
#include "notecount.h"
#include "params.h"
#include "record.h"
#include "swing.h"
#include "synth/pk.h"
#include "transport.h"

static int checks, failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++checks;                                                                      \
        if (!(cond)) {                                                                 \
            ++failures;                                                                \
            if (failures < 30) fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
        }                                                                              \
    } while (0)

/* --- a sink that records and checks note balance --------------------------- */

typedef struct {
    int on[16][128];        /* sounding count per channel and note */
    int note_ons[LIFE_VOICES];
    int note_offs;
    int double_ons;         /* a note-on for a note already sounding */
    int stray_offs;         /* a note-off for a note not sounding */
    int ccs;
    int last_cc[128];
    int worlds;
    int last_note[LIFE_VOICES];
} rec_t;

static void rec_on(void *ctx, int v, int ch, int note, int vel)
{
    rec_t *r = ctx;
    (void)vel;
    if (r->on[ch][note]) ++r->double_ons;
    ++r->on[ch][note];
    if (v >= 0 && v < LIFE_VOICES) { ++r->note_ons[v]; r->last_note[v] = note; }
}

static void rec_off(void *ctx, int v, int ch, int note)
{
    rec_t *r = ctx;
    (void)v;
    if (!r->on[ch][note]) ++r->stray_offs;
    else --r->on[ch][note];
    ++r->note_offs;
}

static void rec_cc(void *ctx, int ch, int cc, int value)
{
    rec_t *r = ctx;
    (void)ch;
    ++r->ccs;
    r->last_cc[cc] = value;
}

static void rec_world(void *ctx, const life_stats_t *st)
{
    (void)st;
    ++((rec_t *)ctx)->worlds;
}

static const engine_sink_t rec_sink = { rec_on, rec_off, rec_cc, rec_world };

static int sounding(const rec_t *r)
{
    int n = 0;
    for (int c = 0; c < 16; ++c)
        for (int k = 0; k < 128; ++k) n += r->on[c][k];
    return n;
}

/* Run the engine at bpm from phase `from` for `qn` quarter notes in 1 ms steps. */
static int64_t run(engine_t *e, int64_t from, double qn, int bpm, uint32_t *now)
{
    double us_per_qn = 60000000.0 / bpm;
    engine_set_us_per_qn(e, (uint32_t)us_per_qn);
    int64_t steps = (int64_t)(qn * us_per_qn / 1000.0);
    int64_t phase = from;
    for (int64_t i = 0; i < steps; ++i) {
        *now += 1000;
        phase = from + (int64_t)((double)(i + 1) * 1000.0 / us_per_qn * PHASE_QN);
        engine_update(e, phase, *now);
    }
    return phase;
}

static void fill_world(engine_t *e)
{
    for (int i = 0; i < LIFE_CELLS; ++i) e->s.world.cell[i] = 1;
    e->s.freeze = 1;
}

/* --- tests ------------------------------------------------------------- */

static void test_swing(void)
{
    for (int pat = 0; pat < SWING_PATTERNS; ++pat)
        for (int amt = 0; amt <= 100; amt += 10) {
            int64_t prev = swing_warp(-PHASE_QN, pat, amt);
            int mono = 1;
            for (int64_t p = -PHASE_QN + 64; p < 9 * PHASE_QN; p += 64) {
                int64_t w = swing_warp(p, pat, amt);
                if (w < prev) mono = 0;
                prev = w;
            }
            CHECK(mono);
            for (int q = 0; q < 9; ++q) CHECK(swing_warp((int64_t)q * PHASE_QN, pat, amt) == (int64_t)q * PHASE_QN);
        }
    /* 75% swing at full amount: the offbeat 16th starts half a 16th late */
    int64_t s16 = PHASE_QN / 4;
    CHECK(swing_warp(s16 + s16 / 2, 0, 100) == s16);
    CHECK(swing_warp(s16 + s16 / 2 - 1, 0, 100) < s16);
    CHECK(swing_warp(s16, 0, 0) == s16);
}

static void test_rates(void)
{
    for (int rate = 0; rate < LIFE_NUM_RATES; ++rate) {
        rec_t r;
        memset(&r, 0, sizeof(r));
        engine_t e;
        engine_init(&e, &rec_sink, &r);
        fill_world(&e);
        for (int v = 1; v < LIFE_VOICES; ++v) e.s.muted[v] = 1;
        e.s.rate[0] = (uint8_t)rate;
        e.s.pick[0] = SEL_FIRST;
        uint32_t now = 1;
        engine_start(&e, 0);
        /* 32 quarter notes covers 8BAR exactly; stop just short of the next step */
        double steps_per_qn = (double)life_rates[rate].num / life_rates[rate].den;
        run(&e, 0, 32.0 - 0.01, 120, &now);
        int expected = (int)(32.0 * steps_per_qn - 1e-9) + 1;   /* step 0 at the downbeat */
        CHECK(r.note_ons[0] == expected);
        if (r.note_ons[0] != expected)
            fprintf(stderr, "  rate %s: %d notes, expected %d\n", life_rate_names[rate], r.note_ons[0], expected);
        CHECK(r.double_ons == 0);
        CHECK(r.stray_offs == 0);
    }
}

static void test_first_step_and_columns(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    life_clear(&e.s.world);
    e.s.freeze = 1;
    for (int v = 1; v < LIFE_VOICES; ++v) e.s.muted[v] = 1;
    e.s.rate[0] = 2;   /* 16th */
    e.s.pitch[0] = 0;
    life_set(&e.s.world, 0, 15, 1);   /* column 0, lowest degree */
    life_set(&e.s.world, 1, 14, 1);
    uint32_t now = 1;
    engine_start(&e, 0);
    engine_update(&e, 0, now);
    CHECK(r.note_ons[0] == 1);
    CHECK(engine_voice_column(&e, 0) == 0);
    CHECK(r.last_note[0] == engine_root_note(&e));
    run(&e, 0, 0.25, 120, &now);   /* one 16th later: column 1 */
    CHECK(engine_voice_column(&e, 0) == 1);
    CHECK(r.note_ons[0] == 2);
    CHECK(r.last_note[0] == life_degree_to_note(1, engine_root_note(&e), engine_scale_mask(&e)));
}

static void test_no_stuck_notes(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    for (int v = 0; v < LIFE_VOICES; ++v) {
        e.s.length[v] = 100;
        e.s.ratchet[v] = 100;
        e.s.tie[v] = 50;
    }
    e.s.pick[3] = SEL_ALL;
    e.s.gen_rate = 2;
    uint32_t now = 1;
    int64_t ph = 0;
    engine_start(&e, ph);

    ph = run(&e, ph, 3.3, 140, &now);
    engine_stop(&e);
    CHECK(sounding(&r) == 0);

    engine_start(&e, ph);
    ph = run(&e, ph, 2.7, 140, &now);
    engine_set_mute(&e, 3, true);
    engine_set_rate(&e, 0, 0);
    engine_set_channel(&e, 1, 9);
    engine_toggle_solo(&e, 2);
    ph = run(&e, ph, 2.1, 140, &now);
    engine_toggle_solo(&e, 2);
    engine_set_mute(&e, 3, false);
    ph = run(&e, ph, 4.0, 140, &now);
    CHECK(r.double_ons == 0);

    /* the keyboard on top of the sequence: the same note can now sound twice on
       one channel, which output's note counter resolves for MIDI */
    engine_key_on(&e, 0, 3, 4);
    engine_key_on(&e, 1, 5, 2);
    engine_key_on(&e, 1, 5, 2);
    ph = run(&e, ph, 1.0, 140, &now);
    engine_key_off(&e, 3, 4);

    /* a scene load mid-play */
    life_scene_t s = e.s;
    s.rate[2] = 0;
    e.s = s;
    engine_scene_loaded(&e);
    engine_start(&e, ph);
    run(&e, ph, 2.0, 140, &now);
    engine_panic(&e);
    CHECK(sounding(&r) == 0);
    CHECK(r.stray_offs == 0);
    CHECK(r.note_ons[0] > 0 && r.note_ons[3] > 0);
}

static void test_mute_keeps_walking(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t a, b;
    engine_init(&a, &rec_sink, &r);
    engine_init(&b, &rec_sink, &r);
    b.s = a.s;
    uint32_t na = 1, nb = 1;
    engine_start(&a, 0);
    engine_start(&b, 0);
    engine_set_mute(&b, 1, true);
    run(&a, 0, 5.3, 120, &na);
    run(&b, 0, 5.3, 120, &nb);
    CHECK(engine_voice_column(&a, 1) == engine_voice_column(&b, 1));
}

static void test_loop(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    e.s.gen_rate = 2;   /* 4 generations per quarter note */
    e.s.floor = 0;
    e.s.stall = 0;
    life_clear(&e.s.world);
    /* an R-pentomino keeps changing for a long time */
    life_set(&e.s.world, 6, 5, 1);
    life_set(&e.s.world, 7, 5, 1);
    life_set(&e.s.world, 5, 6, 1);
    life_set(&e.s.world, 6, 6, 1);
    life_set(&e.s.world, 6, 7, 1);
    uint32_t now = 1;
    engine_start(&e, 0);
    int64_t ph = run(&e, 0, 3.0, 120, &now);   /* 12 generations recorded */
    engine_set_loop(&e, 4);                     /* 4 generations */
    CHECK(e.loop_state == LOOP_ARMED);
    ph = run(&e, ph, 1.0, 120, &now);
    CHECK(e.loop_state == LOOP_LOCKED);

    /* sample at every generation for 3 loop lengths: period 4 */
    life_world_t seen[12];
    for (int i = 0; i < 12; ++i) {
        ph = run(&e, ph, 0.25, 120, &now);
        seen[i] = e.s.world;
    }
    for (int i = 0; i < 8; ++i) CHECK(memcmp(&seen[i], &seen[i + 4], sizeof(life_world_t)) == 0);
    int changes = 0;
    for (int i = 0; i < 3; ++i) changes += memcmp(&seen[i], &seen[i + 1], sizeof(life_world_t)) != 0;
    CHECK(changes > 0);

    engine_loop_tap(&e);
    CHECK(e.loop_state == LOOP_RETAKE);
    run(&e, ph, 1.0, 120, &now);
    CHECK(e.loop_state == LOOP_LOCKED);
    engine_set_loop(&e, 0);
    CHECK(e.loop_state == LOOP_OFF);
}

static void test_freeze_and_step(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    e.s.gen_rate = 2;
    engine_set_freeze(&e, true);
    life_world_t before = e.s.world;
    uint32_t now = 1;
    engine_start(&e, 0);
    int64_t ph = run(&e, 0, 4.0, 120, &now);
    CHECK(memcmp(&before, &e.s.world, sizeof(before)) == 0);
    engine_stop(&e);
    engine_request_step(&e);
    engine_update(&e, ph, now += 1000);
    CHECK(r.worlds == 1);
}

static void test_cc(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    engine_send_param_ccs(&e);
    int sent = r.ccs;
    CHECK(sent > 0);
    engine_send_param_ccs(&e);
    CHECK(r.ccs == sent);   /* nothing changed, nothing sent */

    /* every echo of what we sent decodes to what we hold */
    life_scene_t before = e.s;
    for (int p = 0; p < CC_PARAM_COUNT; ++p) {
        int cc = e.cfg.cc_in + p;
        if (p == CC_CLEAR || p == CC_SEED_NOW || p == CC_STEP) continue;
        engine_midi_cc(&e, e.cfg.sys_channel - 1, cc, r.last_cc[cc]);
    }
    CHECK(memcmp(&before, &e.s, sizeof(before)) == 0);
    engine_send_param_ccs(&e);
    CHECK(r.ccs == sent);

    /* a mute on the CC block */
    engine_midi_cc(&e, e.cfg.sys_channel - 1, e.cfg.cc_in + CC_MUTE_1 + 2, 127);
    CHECK(e.s.muted[2] == 1);
    /* the wrong channel is ignored */
    engine_midi_cc(&e, 0, e.cfg.cc_in + CC_MUTE_1 + 2, 0);
    CHECK(e.s.muted[2] == 1);
    /* momentary: clear fires once on the rising edge */
    engine_midi_cc(&e, e.cfg.sys_channel - 1, e.cfg.cc_in + CC_CLEAR, 127);
    CHECK(life_population(&e.s.world) == 0);
}

static void test_note_input(void)
{
    rec_t r;
    memset(&r, 0, sizeof(r));
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    life_clear(&e.s.world);
    engine_midi_note(&e, engine_root_note(&e));
    CHECK(life_get(&e.s.world, 0, 15) == 1);
    engine_midi_note(&e, life_degree_to_note(3, engine_root_note(&e), engine_scale_mask(&e)));
    CHECK(life_get(&e.s.world, 1, 12) == 1);
    e.cfg.note_in = 0;
    engine_midi_note(&e, engine_root_note(&e));
    CHECK(life_population(&e.s.world) == 2);
}

static void test_records(void)
{
    rec_t r;
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    e.s.pitch[2] = -5;
    e.s.bpm = 173;
    e.s.loop_len = 7;
    e.s.every[1] = 67;
    uint8_t buf[RECORD_MAX];
    size_t n = record_encode_scene(&e.s, buf);
    CHECK(n <= RECORD_MAX);
    life_scene_t back;
    CHECK(record_decode_scene(buf, n, &back));
    CHECK(memcmp(&back, &e.s, sizeof(back)) == 0);

    for (size_t i = 0; i < n; ++i) {
        uint8_t bad[RECORD_MAX];
        memcpy(bad, buf, n);
        bad[i] ^= 0x10;
        CHECK(!record_decode_scene(bad, n, &back));
    }
    CHECK(!record_decode_settings(buf, n, &e.cfg));   /* wrong kind */
    uint8_t erased[RECORD_MAX];
    memset(erased, 0xFF, sizeof(erased));
    CHECK(!record_decode_scene(erased, sizeof(erased), &back));

    /* a version-1 scene (before the synth): its world and voices load, with
       the default sounds. Rebuild one from a version-2 record. */
    {
        life_scene_t s1 = e.s, def, got;
        engine_default_scene(&def);
        size_t n2 = record_encode_scene(&s1, buf);
        size_t synth_bytes = 7 * LIFE_VOICES + 4;
        uint8_t old[RECORD_MAX];
        size_t n1 = n2 - 4 - synth_bytes;   /* without the CRC and the synth's fields */
        memcpy(old, buf, n1);
        old[4] = 1;
        old[6] = (uint8_t)(n1 - RECORD_HEADER);
        old[7] = (uint8_t)((n1 - RECORD_HEADER) >> 8);
        uint32_t crc = record_crc32(old, n1);
        memcpy(old + n1, &crc, 4);   /* little-endian host */
        CHECK(record_decode_scene(old, n1 + 4, &got));
        CHECK(memcmp(&got.world, &s1.world, sizeof(got.world)) == 0);
        CHECK(got.bpm == 173 && got.pitch[2] == -5);
        CHECK(memcmp(got.sound, def.sound, sizeof(got.sound)) == 0 && got.reverb == def.reverb);
    }

    life_settings_t c = e.cfg, c2;
    c.root = 5;
    c.cc_in = 70;
    n = record_encode_settings(&c, buf);
    CHECK(record_decode_settings(buf, n, &c2));
    CHECK(memcmp(&c, &c2, sizeof(c)) == 0);
}

static void test_transport(void)
{
    transport_t t;
    transport_init(&t, CLK_INTERNAL, 120, 4);
    uint32_t now = 1000;
    transport_play(&t, now);
    for (int i = 0; i < 500; ++i) transport_update(&t, now += 1000);
    CHECK(t.phase == PHASE_QN);   /* 500 ms at 120 BPM is one quarter note */
    transport_stop(&t);
    CHECK(!t.running);
    CHECK(t.phase == PHASE_QN);
    transport_stop(&t);
    CHECK(t.phase == 0);

    /* MIDI clock: 24 pulses a quarter note, interpolated in between */
    transport_set_source(&t, CLK_MIDI, 4);
    transport_midi(&t, 0xFA, now);
    CHECK(t.running);
    int64_t prev = 0;
    int mono = 1;
    for (int p = 0; p < 48; ++p) {
        transport_midi(&t, 0xF8, now);
        for (int k = 0; k < 20; ++k) {
            int64_t ph = transport_update(&t, now += 1000);
            if (ph < prev) mono = 0;
            prev = ph;
        }
    }
    CHECK(mono);
    CHECK(t.phase >= 2 * PHASE_QN - PHASE_QN / 24 && t.phase < 2 * PHASE_QN);
    CHECK(transport_us_per_qn(&t) == 480000);
    transport_midi(&t, 0xFC, now);
    CHECK(!t.running);
    transport_midi(&t, 0xFB, now);
    CHECK(t.running);
    transport_update(&t, now += TRANSPORT_TIMEOUT_US + 1000);
    CHECK(!t.running);   /* the clock went away */

    /* the jack, 4 PPQN: starts on the first pulse, stops after the timeout */
    transport_set_source(&t, CLK_JACK, 4);
    uint32_t count = 0;
    transport_jack(&t, count, now, now);
    CHECK(!t.running);
    for (int p = 0; p < 8; ++p) {
        now += 125000;
        transport_jack(&t, ++count, now, now);
        transport_update(&t, now);
    }
    CHECK(t.running);
    CHECK(t.phase == 7 * PHASE_QN / 4);
    transport_update(&t, now += TRANSPORT_TIMEOUT_US + 1000);
    CHECK(!t.running);
    now += 125000;
    transport_jack(&t, ++count, now, now);
    CHECK(t.running && t.phase == 0);   /* came back: from the start */

    /* 1 PPQN at 20 BPM: pulses 3 s apart must not time out */
    transport_set_source(&t, CLK_JACK, 1);
    transport_stop(&t);
    transport_stop(&t);
    for (int p = 0; p < 4; ++p) {
        now += 3000000;
        transport_jack(&t, ++count, now, now);
        transport_update(&t, now + 1000);
    }
    CHECK(t.running && t.phase == 3 * PHASE_QN);
}

static void test_cv(void)
{
    CHECK(cv_note_mv(36, 0) == 0);
    CHECK(cv_note_mv(48, 0) == 1000);
    CHECK(cv_note_mv(96, 0) == 5000);
    CHECK(cv_note_mv(24, 1) == -1000);
    CHECK(cv_note_mv(24, 0) == 0);
    for (int n = 0; n < 128; ++n) {
        int32_t a = cv_note_mv(n, 0), b = cv_note_mv(n, 1);
        CHECK(a >= 0 && a <= 5000);
        CHECK(b >= -3000 && b <= 5000);
    }
    CHECK(cv_level_mv(127, 127) == 5000);
    CHECK(cv_level_mv(0, 127) == 0);
}

static void test_notecount(void)
{
    static notecount_t c;
    notecount_clear(&c);
    CHECK(notecount_on(&c, 0, 60) == NC_ON);
    CHECK(notecount_on(&c, 0, 60) == NC_RETRIGGER);
    CHECK(notecount_on(&c, 1, 60) == NC_ON);
    CHECK(!notecount_off(&c, 0, 60));
    CHECK(notecount_off(&c, 0, 60));
    CHECK(!notecount_off(&c, 0, 60));   /* a stray release sends nothing */
    CHECK(notecount_off(&c, 1, 60));
}

static void test_params(void)
{
    rec_t r;
    engine_t e;
    engine_init(&e, &rec_sink, &r);
    for (int p = 1; p < P_COUNT; ++p) {
        if (param_is_action((param_t)p)) continue;
        int lo = param_min((param_t)p), hi = param_max((param_t)p);
        int def = param_default((param_t)p);
        CHECK(def >= lo && def <= hi);
        for (int x = lo - 2; x <= hi + 2; ++x) {
            param_set(&e, (param_t)p, 1, x);
            int got = param_get(&e, (param_t)p, 1);
            int want = x < lo ? lo : x > hi ? hi : x;
            CHECK(got == want);
            if (got != want) fprintf(stderr, "  %s: set %d got %d\n", param_label((param_t)p), x, got);
            char buf[16], detail[32];
            param_format(&e, (param_t)p, 1, buf, sizeof(buf));
            param_detail(&e, (param_t)p, 1, detail, sizeof(detail));
            CHECK(strlen(buf) > 0 && strlen(buf) <= 6);
        }
    }
    for (int g = 0; g < GROUP_COUNT; ++g) CHECK(pages_in_group(g) >= 3);
    CHECK(param_max(P_SOUND) == pk_nsounds() - 1);
    /* picking a sound brings its own envelope; a push on it returns there */
    param_set(&e, P_SOUND, 2, 2);
    int attack = param_get(&e, P_ATTACK, 2);
    param_set(&e, P_ATTACK, 2, attack == 0 ? 50 : 0);
    CHECK(param_reset_value(&e, P_ATTACK, 2) == attack);
}

int main(void)
{
    test_swing();
    test_rates();
    test_first_step_and_columns();
    test_no_stuck_notes();
    test_mute_keeps_walking();
    test_loop();
    test_freeze_and_step();
    test_cc();
    test_note_input();
    test_records();
    test_transport();
    test_cv();
    test_notecount();
    test_params();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
