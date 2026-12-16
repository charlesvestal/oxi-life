/* Plays the default scene through the synth on the desktop for a few seconds
   and writes a WAV at the engine's 31250 Hz: a check that it makes sound
   without clipping or NaNs, and something to listen to. test/render.sh. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "swing.h"
#include "synth/pk.h"

static void on(void *c, int v, int ch, int note, int vel)
{
    (void)c;
    (void)ch;
    if (v >= 0) pk_note_on(v, note, vel);
}
static void off(void *c, int v, int ch, int note)
{
    (void)c;
    (void)ch;
    if (v >= 0) pk_note_off(v, note);
}
static const engine_sink_t sink = { on, off, 0, 0 };

static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void put16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "render.wav";
    const int seconds = 12;
    const int blocks = seconds * PK_SR / PK_BLOCK;

    engine_t e;
    engine_init(&e, &sink, NULL);
    pk_init();
    for (int v = 0; v < LIFE_VOICES; ++v) {
        pk_sound(e.s.sound[v], pk_timbre(v));
        pk_knob_set(pk_timbre(v), PK_PWM, e.s.shape[v]);
        pk_knob_set(pk_timbre(v), PK_A, e.s.attack[v]);
        pk_knob_set(pk_timbre(v), PK_D, e.s.decay[v]);
        pk_knob_set(pk_timbre(v), PK_S, e.s.sustain[v]);
        pk_knob_set(pk_timbre(v), PK_R, e.s.release[v]);
        pk_set_level(v, e.s.level[v] * 0.01f);
    }
    pk_knob_set(&pk_fx, PK_RVSEND, e.s.reverb);
    pk_knob_set(&pk_fx, PK_RVTIME, e.s.space);
    pk_knob_set(&pk_fx, PK_DLSEND, e.s.echo);
    pk_set_bpm(e.s.bpm);
    e.s.gen_rate = 6;
    engine_set_us_per_qn(&e, 60000000u / e.s.bpm);
    engine_start(&e, 0);

    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return 1; }
    uint32_t data = (uint32_t)blocks * PK_BLOCK * 4;
    fwrite("RIFF", 1, 4, f); put32(f, 36 + data); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, 2); put32(f, PK_SR); put32(f, PK_SR * 4); put16(f, 4); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, data);

    int16_t block[PK_BLOCK * 2];
    double sum = 0;
    int peak = 0, silent_blocks = 0;
    uint64_t us = 0;
    for (int b = 0; b < blocks; ++b) {
        us += (uint64_t)PK_BLOCK * 1000000u / PK_SR;
        int64_t phase = (int64_t)((double)us * e.s.bpm / 60e6 * PHASE_QN);
        engine_update(&e, phase, (uint32_t)us);
        pk_block(block);
        int bp = 0;
        for (int i = 0; i < PK_BLOCK * 2; ++i) {
            int a = abs(block[i]);
            if (a > peak) peak = a;
            if (a > bp) bp = a;
            sum += (double)block[i] * block[i];
        }
        silent_blocks += bp < 8;
        fwrite(block, sizeof(block), 1, f);
    }
    fclose(f);
    double rms = sqrt(sum / ((double)blocks * PK_BLOCK * 2));
    printf("%s: %d s, peak %d (%.1f dBFS), rms %.1f dBFS, %d%% silent blocks\n", path, seconds, peak,
           20 * log10(peak / 32768.0), 20 * log10(rms / 32768.0), silent_blocks * 100 / blocks);
    int ok = peak > 1000 && peak < 32767 && silent_blocks < blocks / 2;
    printf("%s\n", ok ? "ok" : "SUSPICIOUS");
    return ok ? 0 : 1;
}
