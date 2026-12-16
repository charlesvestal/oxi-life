/* SPDX-License-Identifier: MIT
 * The synth engine of Plinky (github.com/plinkysynth/plinky_public, sw/Core/Src: plinky.c RunVoice,
 * UpdateEnvelope, update_params, Reverb2, DoAudio; params.h; lfo.h; audiointrin.h), Copyright (c)
 * 2019-2023 mmalex (Alex Evans), MIT License; ported to the FM-1 for Life, Copyright (c) 2026 Charles
 * Vestal, MIT; brought to the OXI ONE for Oxi Life. See pk.h for what changed, LICENSING.md for the licence text. One compilation unit, -O2. */
#include "pk.h"
#include "pk_tables.h"

/* On the OXI ONE: the reverb's buffer in CCM RAM (32 KB; only the CPU reads
   it), the delay's in main RAM (64 KB). The desktop build puts both anywhere. */
#ifdef PK_HOST
#define PK_CCM
#else
#define PK_CCM __attribute__((section(".ccmram")))
#endif

/* Flush values too small to matter to zero: denormals are slow, and filters
   decaying towards silence produce them. */
static inline float fm_flush(float x)
{
    float a = x < 0.0f ? -x : x;
    return a < 1e-20f ? 0.0f : x;
}

typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define BLOCK_SAMPLES PK_BLOCK
#define FULL PK_FULL
#define FULLBITS 10
#define HALF (FULL / 2)
#define QUARTER (FULL / 4)
#define EIGHTH (FULL / 8)
#define QUANT(v, m) (((v) * FULL + FULL / 2) / (m))
#define FLAG_SIGNED 128
#define FLAG_MASK 127
#define RVMASK 16383
#define DLMASK 32767

static inline int mini(int a, int b) { return a < b ? a : b; }
static inline int maxi(int a, int b) { return a > b ? a : b; }
static inline int clampi(int x, int a, int b) { return mini(maxi(x, a), b); }
static inline float minf(float a, float b) { return a < b ? a : b; }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static inline float clampf(float x, float a, float b) { return minf(maxf(x, a), b); }
static inline float squaref(float x) { return x * x; }

/* ------------------------------------------------ audiointrin.h (its C paths) --- */
static inline s16 SATURATE16(s32 a) { return (s16)(a < -32768 ? -32768 : a > 32767 ? 32767 : a); }
static inline s32 SATURATE17(s32 a) { return a < -65536 ? -65536 : a > 65535 ? 65535 : a; }
static inline u16 SATURATEU16(s32 a) { return (u16)(a < 0 ? 0 : a > 65535 ? 65535 : a); }
#define FLOAT2FIXED(x, bits) ((int)((x) * (1 << (bits))))
#define STEREOUNPACK(lr) int lr##l = (s16)(lr), lr##r = (s16)((lr) >> 16);
static inline u32 STEREOPACK(s16 l, s16 r) { return (u32)(u16)l + ((u32)(u16)r << 16); }
static inline u32 STEREOADDAVERAGE(u32 a, u32 b)
{
    STEREOUNPACK(a);
    STEREOUNPACK(b);
    return STEREOPACK((s16)((al + bl) >> 1), (s16)((ar + br) >> 1));
}
static inline u32 STEREOADDSAT(u32 a, u32 b)
{
    STEREOUNPACK(a);
    STEREOUNPACK(b);
    return STEREOPACK(SATURATE16(al + bl), SATURATE16(ar + br));
}
static inline u32 STEREOSCALE(u32 in, int scale)
{
    STEREOUNPACK(in);
    return STEREOPACK((s16)((inl * scale) >> 16), (s16)((inr * scale) >> 16));
}
static inline u32 MIDSIDESCALE(u32 in, int midscale, int sidescale)
{
    STEREOUNPACK(in);
    int mid = inl + inr, side = inl - inr;
    mid = (mid * midscale) >> 17;
    side = (side * sidescale) >> 17;
    return STEREOPACK((s16)(mid + side), (s16)(mid - side));
}
static inline s16 LINEARINTERPDL(const s16 *buf, int basei, int wobpos)
{
    basei -= wobpos >> 12;
    wobpos &= 0xfff;
    s16 a0 = buf[basei & DLMASK], a1 = buf[(basei - 1) & DLMASK];
    return (s16)((a0 * (0x1000 - wobpos) + a1 * wobpos) >> 12);
}
static inline s16 LINEARINTERPRV(const s16 *buf, int basei, int wobpos)
{
    basei -= wobpos >> 12;
    wobpos &= 0xfff;
    s16 a0 = buf[basei & RVMASK], a1 = buf[(basei - 1) & RVMASK];
    return (s16)((a0 * (0x1000 - wobpos) + a1 * wobpos) >> 12);
}
#define SMUAD(o, a, b) o = (int)(((s16)(a)) * ((s16)(b)) + ((s16)((a) >> 16)) * ((s16)((b) >> 16)))

/* the soft clipper: Plinky's 64K-entry table, read at 4K with interpolation */
static inline s16 sigmoid(s16 x)
{
    u32 i = (u32)(x + 32768), k = i >> 4, f = i & 15u;
    return (s16)(pk_sigmoid[k] + (((pk_sigmoid[k + 1] - pk_sigmoid[k]) * (int)f) >> 4));
}
static inline u32 STEREOSIGMOID(u32 in) { return STEREOPACK(sigmoid((s16)in), sigmoid((s16)(in >> 16))); }
static inline s16 MONOSIGMOID(int in) { return sigmoid(SATURATE16(in)); }

/* Plinky's 64 KB table of random bytes, indexed by 16 bits: a hash of the index */
static inline u8 rnd8(u32 i)
{
    i = (i & 0xFFFFu) * 0x9E3779B1u;
    i ^= i >> 15;
    i *= 0x85EBCA77u;
    i ^= i >> 13;
    return (u8)(i >> 24);
}
static u32 rng = 0x12345678u;
static inline u32 xrand(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static inline float table_interp(const float *table, int x)   /* 16-bit in, 1025 entries */
{
    x = SATURATEU16(x);
    table += x >> 6;
    x &= 63;
    return table[0] + (table[1] - table[0]) * ((float)x * (1.f / 64.f));
}
static inline float lpf_k(int x) { return table_interp(pk_lpf_ks, x); }

/* ------------------------------------------------------------------ lfo.h --- */
typedef struct { float r, i, a; } lfo;
#define LFOINIT(f) {1.f, 0.f, (f) + (f)}
static inline float lfo_next(lfo *l)
{
    l->r -= l->a * l->i;
    l->i += l->a * l->r;
    return l->r;
}
static inline float lfohashf(u32 step) { return (float)rnd8(step) * (2.f / 256.f) - 1.f; }
static inline float triggy(float t)
{
    t = 1.f - (t + t);
    t = t * t;
    return t * t;
}
static float lfo_shape(int shape, float t, u32 step)
{
    switch (shape) {
    default:
    case PK_LFO_TRI: return 1.f - (t + t);
    case PK_LFO_SIN: t = t * t * (3.f - t - t); return 1.f - (t + t);
    case PK_LFO_SMOOTHNOISE: {
        float n0 = lfohashf(step + (step & 1u)), n1 = lfohashf(step | 1u);
        return n0 + (n1 - n0) * t;
    }
    case PK_LFO_STEPNOISE: return lfohashf(step);
    case PK_LFO_BISQUARE: return (step & 1u) ? -1.f : 1.f;
    case PK_LFO_SQUARE: return (step & 1u) ? 0.f : 1.f;
    case PK_LFO_SANDCASTLE: return (step & 1u) ? ((t < 0.5f) ? 0.f : -1.f) : ((t < 0.5f) ? 1.f : 0.f);
    case PK_LFO_SAW: return (step & 1u) ? t - 1.f : 1.f - t;
    case PK_LFO_BITRIGS: return (step & 1u) ? ((t < 0.5f) ? 0.f : -triggy(1.f - t)) : ((t < 0.5f) ? triggy(t) : 0.f);
    case PK_LFO_TRIGS: return (step & 1u) ? ((t < 0.5f) ? 0.f : triggy(1.f - t)) : ((t < 0.5f) ? triggy(t) : 0.f);
    case PK_LFO_ENV:
        if (step & 1u) {
            t *= t;
            return t * t;
        }
        t = 1.f - t;
        t *= t;
        return 1.f - t * t;
    }
}
static float lfo_eval(u32 ti, float warp, unsigned shape)
{
    u32 step = (ti >> 16) << 1;
    float t = (float)(ti & 65535u) * (1.f / 65536.f);
    if (t < warp)
        t /= warp;
    else {
        step++;
        t = (1.f - t) / (1.f - warp);
    }
    return lfo_shape(shape >= PK_LFO_NSHAPES ? 0 : (int)shape, t, step);
}

/* --------------------------------------------------------------- params.h --- */
#define DIVISIONS_MAX 22
static const u16 divisions[DIVISIONS_MAX] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256};
static const u8 param_flags[PK_NPARAMS] = {
    [PK_PWM] = FLAG_SIGNED, [PK_ARPMODE] = 15, [PK_ARPDIV] = FLAG_SIGNED, [PK_ARPLEN] = 17 + FLAG_SIGNED,
    [PK_ARPOCT] = 4, [PK_TEMPO] = FLAG_SIGNED, [PK_SWING] = FLAG_SIGNED, [PK_ACCEL_SENS] = FLAG_SIGNED,
    [PK_MIX_WIDTH] = FLAG_SIGNED, [PK_MIXWETDRY] = FLAG_SIGNED, [PK_MIXINWETDRY] = FLAG_SIGNED,
    [PK_SEQMODE] = 6, [PK_SEQDIV] = DIVISIONS_MAX + 1, [PK_SEQPROB] = FLAG_SIGNED, [PK_SEQLEN] = 17 + FLAG_SIGNED,
    [PK_SEQPAT] = 24, [PK_SEQSTEP] = FLAG_SIGNED + 64, [PK_DLTIME] = FLAG_SIGNED, [PK_DRIVE] = FLAG_SIGNED,
    [PK_OCT] = 4 + FLAG_SIGNED, [PK_PITCH] = FLAG_SIGNED, [PK_INTERVAL] = FLAG_SIGNED, [PK_SCALE] = 27,
    [PK_ROTATE] = FLAG_SIGNED + 24, [PK_STRIDE] = 13,
    [PK_ASCALE] = FLAG_SIGNED, [PK_AOFFSET] = FLAG_SIGNED, [PK_ADEPTH] = FLAG_SIGNED, [PK_AFREQ] = FLAG_SIGNED,
    [PK_ASHAPE] = PK_LFO_NSHAPES, [PK_AWARP] = FLAG_SIGNED,
    [PK_BSCALE] = FLAG_SIGNED, [PK_BOFFSET] = FLAG_SIGNED, [PK_BDEPTH] = FLAG_SIGNED, [PK_BFREQ] = FLAG_SIGNED,
    [PK_BSHAPE] = PK_LFO_NSHAPES, [PK_BWARP] = FLAG_SIGNED,
    [PK_XSCALE] = FLAG_SIGNED, [PK_XOFFSET] = FLAG_SIGNED, [PK_XDEPTH] = FLAG_SIGNED, [PK_XFREQ] = FLAG_SIGNED,
    [PK_XSHAPE] = PK_LFO_NSHAPES, [PK_XWARP] = FLAG_SIGNED,
    [PK_YSCALE] = FLAG_SIGNED, [PK_YOFFSET] = FLAG_SIGNED, [PK_YDEPTH] = FLAG_SIGNED, [PK_YFREQ] = FLAG_SIGNED,
    [PK_YSHAPE] = PK_LFO_NSHAPES, [PK_YWARP] = FLAG_SIGNED,
    [PK_SAMPLE] = 9, [PK_SMP_RATE] = FLAG_SIGNED, [PK_SMP_TIME] = FLAG_SIGNED, [PK_CV_QUANT] = 3,
    [PK_JIT_PULSE] = FLAG_SIGNED, [PK_MIDI_CH_IN] = 16, [PK_MIDI_CH_OUT] = 16,
};
int pk_param_signed(int p) { return p >= 0 && p < PK_NPARAMS && (param_flags[p] & FLAG_SIGNED); }

/* a timbre: its sound, and what its modulation is doing now */
typedef struct {
    int premod[PK_NPARAMS];            /* base + the LFOs, pre-mixed (Plinky's params_premod) */
    int mod_cur[PK_M_NSRC];            /* 16-bit fixed point */
    uint64_t lfo_pos[4];
    u16 any_rnd;
    int env16, pressure16;             /* the loudest of its voices: what its LFOs see */
    float level;
} timbre_t;
static pk_preset_t timbres[PK_NTIMBRE] PK_CCM;
static timbre_t tim[PK_NTIMBRE] PK_CCM;
pk_preset_t pk_fx PK_CCM;
static int fx_premod[PK_NPARAMS];

static inline int premod(const pk_preset_t *pr, timbre_t *t, int p)
{
    const s16 *pp = pr->params[p];
    int tv = pp[PK_M_BASE] << 16;
    tv += t->mod_cur[PK_M_A] * pp[PK_M_A];
    tv += t->mod_cur[PK_M_B] * pp[PK_M_B];
    tv += t->mod_cur[PK_M_X] * pp[PK_M_X];
    tv += t->mod_cur[PK_M_Y] * pp[PK_M_Y];
    return t->premod[p] = tv;
}
static inline int eval_noscale(const pk_preset_t *pr, const int *pm, int p, int rnd, int env16, int pressure16)
{
    const s16 *pp = pr->params[p];
    int tv = pm[p];
    if (pp[PK_M_RND]) {
        u16 ri = (u16)(rnd + p);
        if (pp[PK_M_RND] > 0)
            tv += (rnd8(ri) * pp[PK_M_RND]) << 8;                 /* uniform */
        else {
            ri = (u16)(ri + ri);                                  /* signed: triangular */
            tv += (((int)rnd8(ri) - (int)rnd8((u16)(ri - 1))) * pp[PK_M_RND]) << 8;
        }
    }
    tv += env16 * pp[PK_M_ENV];
    tv += maxi(0, pressure16) * pp[PK_M_PRESSURE];
    {
        u8 flags = param_flags[p], mx = flags & FLAG_MASK;
        return clampi(tv >> FULLBITS, (flags & FLAG_SIGNED) ? -65536 : 0, mx ? 65535 : 65536);
    }
}
static inline int eval_int(const pk_preset_t *pr, const int *pm, int p, int rnd, int env16, int pressure16)
{
    u8 mx = param_flags[p] & FLAG_MASK;
    int tv = eval_noscale(pr, pm, p, rnd, env16, pressure16);
    return mx ? (tv * mx) >> 16 : tv;
}
static inline int fx_int(int p) { return eval_int(&pk_fx, fx_premod, p, 0, 0, 0); }
static inline float fx_float(int p) { return (float)fx_int(p) * (1.f / 65536.f); }

/* --------------------------------------------------------------- voices --- */
typedef struct {
    u32 phase, prevsample;
    s32 dphase, targetdphase;
    int pitch;
} Osc;
typedef struct {
    float vol;
    float y[4];
    Osc theosc[4];
    u8 decaying;
    int env_cur16;
    float noise;
    float env_level;
    int env_decaying;
    /* Life */
    s8 timbre;                         /* -1: idle */
    u8 note, vel, gate, trig, down;
    u8 release_pending;                /* let go before it sounded: released after its first block */
    u16 rnd;                           /* Plinky's finger_rnd */
    u32 age;
    int pressure;                      /* Plinky's finger pressure: velocity while held, 0 after */
} Voice;
static Voice voices[PK_NVOICE] PK_CCM;
static u32 age_counter;
volatile float pk_level[PK_NVOICE];
volatile int8_t pk_owner[PK_NVOICE];
volatile uint8_t pk_vnote[PK_NVOICE];

static inline int vparam(Voice *v, int vi, int p)    /* Plinky's param_eval_finger */
{
    (void)vi;
    return eval_int(&timbres[v->timbre], tim[v->timbre].premod, p, v->rnd, v->env_cur16, v->pressure * 32);
}

/* Plinky's UpdateEnvelope (synth path) */
static float update_envelope(Voice *v, int vi, float targetvol, int trig)
{
    float sens = (float)vparam(v, vi, PK_SENS) * (2.f / 65536.f);
    float sustain, attack, decay, release, vol, decay_or_release, attack_threshvol, dvol;
    targetvol *= sens * sens;
    sustain = squaref((float)vparam(v, vi, PK_S) * (1.f / 65536.f));
    attack = lpf_k(vparam(v, vi, PK_A));
    decay = lpf_k(vparam(v, vi, PK_D));
    release = lpf_k(vparam(v, vi, PK_R));
    if (targetvol < 0.f)
        targetvol = 0.f;
    targetvol *= targetvol;
    targetvol *= 1.f + ((float)(v->theosc[2].pitch - 43000) * (1.f / 65536.f));   /* pitch compensation */
    vol = v->vol;
    if (trig) {
        vol *= sustain;
        v->decaying = 0;
    }
    decay_or_release = decay;
    if (targetvol <= 0.f) {
        v->decaying = 0;
        decay_or_release = release;
    } else if (v->decaying)
        targetvol *= sustain;
    attack_threshvol = targetvol;
    dvol = targetvol - vol;
    dvol *= (dvol > 0.f) ? attack : decay_or_release;
    targetvol = vol + dvol;
    if (targetvol > attack_threshvol * 0.95f)
        v->decaying = 1;
    if (targetvol > 1.f) {
        targetvol = 1.f;
        v->decaying = 1;
    }
    return targetvol;
}

static const u16 wavetable_octave_offset[17] = {0, 0, 0, 0, 0, 0, 0, 0, 513, 513 + 257, 513 + 257 + 129,
    513 + 257 + 129 + 65, 513 + 257 + 129 + 65 + 33, 513 + 257 + 129 + 65 + 33 + 17,
    513 + 257 + 129 + 65 + 33 + 17 + 9, 513 + 257 + 129 + 65 + 33 + 17 + 9 + 5,
    513 + 257 + 129 + 65 + 33 + 17 + 9 + 5 + 3};

static inline u32 clz32(u32 x) { return x ? (u32)__builtin_clz(x) : 32u; }

/* Plinky's RunVoice, the synth path: two pairs of oscillators into a two-pole low-pass gate, the pairs
 * panned left and right */
static void run_voice(Voice *v, int vi, float targetvol, u32 *outbuf)
{
    const pk_preset_t *pr = &timbres[v->timbre];
    int trig = v->trig;
    float noise = v->noise;
    targetvol = update_envelope(v, vi, targetvol, trig);
    {
        float glide = lpf_k(vparam(v, vi, PK_GLIDE) >> 2) * (0.5f / BLOCK_SAMPLES);
        int drivelvl = vparam(v, vi, PK_DRIVE);
        float fdrive = table_interp(pk_pitches, ((32768 - 2048) + drivelvl / 2));
        float drive, targetnoise, dnoise, resonance;
        int resonancei;
        s32 pwm_base = pr->params[PK_PWM][0], pwm = vparam(v, vi, PK_PWM);
        if (drivelvl < -65536 + 2048)
            fdrive *= (float)(drivelvl + 65536) * (1.f / 2048.f);
        drive = fdrive * (0.75f / 65536.f);
        targetnoise = (float)vparam(v, vi, PK_NOISE) * (1.f / 65536.f);
        targetnoise *= targetnoise;
        if (drivelvl > 0)
            targetnoise *= fdrive;
        dnoise = (targetnoise - v->noise) * (1.f / BLOCK_SAMPLES);
        resonancei = 65536 - vparam(v, vi, PK_MIXRESO);
        resonance = 2.1f - (table_interp(pk_pitches, resonancei) * (2.1f / pk_pitches[1024]));
        drive *= 2.f / (resonance + 2.f);
        if (pwm_base >= -8 && pwm_base < 8)
            pwm = 0;
        else if (pwm_base > 0)
            pwm = clampi(pwm, 1, 65535);
        else
            pwm = clampi(pwm, -65535, -1);

        for (int osci = 0; osci < 2; osci++) {
            s16 *dst = ((s16 *)outbuf) + (osci & 1);
            float y1 = v->y[0 + osci], y2 = v->y[2 + osci];
            float vol = v->vol;
            float dvol = (targetvol - vol) * (1.f / BLOCK_SAMPLES);
            Osc *o = &v->theosc[osci];
            u32 flippity = 0;
            int ddphase1, ddphase2;
            u32 phase1, phase2, prevsample1, prevsample2;
            s32 dphase1, dphase2;
            noise = v->noise;
            if (pwm != 0) {
                u32 avgdp;
                flippity = ~0u;
                avgdp = (u32)(o[0].dphase + o[2].dphase) / 2u;
                o[0].dphase = (s32)avgdp;
                o[2].dphase = (s32)avgdp;
                avgdp = (u32)(o[0].targetdphase + o[2].targetdphase) / 2u;
                o[0].targetdphase = (s32)avgdp;
                o[2].targetdphase = (s32)avgdp;
                if (pwm < 0) {
                    s32 phase0fix = (s32)(o[2].phase - o[0].phase - ((u32)pwm << 16) + (1u << 31)) / BLOCK_SAMPLES;
                    o[0].dphase += phase0fix;
                    o[0].targetdphase += phase0fix;
                }
            }
            ddphase1 = (int)((float)(o->targetdphase - o->dphase) * glide);
            phase1 = o->phase;
            dphase1 = o->dphase;
            prevsample1 = o->prevsample;
            o += 2;
            ddphase2 = (int)((float)(o->targetdphase - o->dphase) * glide);
            phase2 = o->phase;
            dphase2 = o->dphase;
            prevsample2 = o->prevsample;
            o -= 2;

            if (pwm > 0) {                                     /* a wavetable, blended into the next */
                int shift1 = 16 - (int)clz32((u32)maxi(dphase1, 1 << 22));
                u32 subwave = ((u32)pwm & 4095u) << 1;
                const s16 *table1;
                subwave = subwave | ((8191u - subwave) << 16);
                table1 = pk_wavetable[pwm >> 12] + wavetable_octave_offset[shift1];
                for (int i = 0; i < BLOCK_SAMPLES; ++i) {
                    u32 ii, i2;
                    int s0, s1;
                    s32 out0, out1, out;
                    u32 packed;
                    s16 n;
                    dphase1 += ddphase1;
                    ii = (phase1 += (u32)dphase1) >> shift1;
                    i2 = ii >> 16;
                    s0 = table1[i2], s1 = table1[i2 + 1];
                    out0 = s0 * 65536 + (s1 - s0) * (int)(u16)ii;
                    i2 += PK_WT_SIZE;
                    s0 = table1[i2], s1 = table1[i2 + 1];
                    out1 = s0 * 65536 + (s1 - s0) * (int)(u16)ii;
                    packed = STEREOPACK((s16)(out1 >> 16), (s16)(out0 >> 16));
                    SMUAD(out, packed, subwave);
                    n = (s16)(xrand() >> 16);
                    noise += dnoise;
                    vol += dvol;
                    y1 += ((float)out * drive + (float)n * noise - (y2 - y1) * resonance - y1) * vol;
                    y1 *= 0.999f;
                    y2 += (y1 - y2) * vol;
                    y2 *= 0.999f;
                    *dst = SATURATE16(*dst + FLOAT2FIXED(y2, 0));
                    dst += 2;
                }
            } else {                                           /* polyBLEP saws (a pulse when flipped) */
                for (int i = 0; i < BLOCK_SAMPLES; ++i) {
                    u32 newsample1, newsample2;
                    s32 out;
                    s16 n;
                    dphase1 += ddphase1;
                    phase1 += (u32)dphase1;
                    newsample1 = phase1;
                    if (phase1 < (u32)dphase1) {
                        u32 fractime = (u32)mini(65535, (int)(phase1 / (u32)maxi(dphase1 >> 16, 1)));
                        prevsample1 -= (fractime * fractime) >> 1;
                        fractime = 65535u - fractime;
                        newsample1 += (fractime * fractime) >> 1;
                    }
                    out = (s32)(prevsample1 >> 4);
                    prevsample1 = newsample1;
                    dphase2 += ddphase2;
                    phase2 += (u32)dphase2;
                    newsample2 = phase2;
                    if (phase2 < (u32)dphase2) {
                        u32 fractime = (u32)mini(65535, (int)(phase2 / (u32)maxi(dphase2 >> 16, 1)));
                        prevsample2 -= (fractime * fractime) >> 1;
                        fractime = 65535u - fractime;
                        newsample2 += (fractime * fractime) >> 1;
                    }
                    out += (s32)((prevsample2 ^ flippity) >> 4) - (2 << (31 - 4));
                    prevsample2 = newsample2;
                    n = (s16)(xrand() >> 16);
                    noise += dnoise;
                    vol += dvol;
                    y1 += ((float)out * drive + (float)n * noise - (y2 - y1) * resonance - y1) * vol;
                    y1 *= 0.999f;
                    y2 += (y1 - y2) * vol;
                    y2 *= 0.999f;
                    *dst = SATURATE16(*dst + FLOAT2FIXED(y2, 0));
                    dst += 2;
                }
            }
            o[0].phase = phase1;
            o[0].dphase = dphase1;
            o[0].prevsample = prevsample1;
            o[2].phase = phase2;
            o[2].dphase = dphase2;
            o[2].prevsample = prevsample2;
            v->y[osci] = fm_flush(y1);
            v->y[osci + 2] = fm_flush(y2);
        }
    }
    v->vol = targetvol;
    v->noise = noise;
}

/* ---------------------------------------------------------------- reverb --- */
static s16 reverbbuf[RVMASK + 1] PK_CCM;
static s16 delaybuf[DLMASK + 1];
static int reverbpos;
static int k_reverb_fade = 240, k_reverb_shim = 240, k_reverbsend;
static float k_reverb_wob = 0.5f;
static int shimmerpos1 = 2000, shimmerpos2 = 1000, shimmerfade, dshimmerfade = 32768 / 4096;
static lfo aplfo = LFOINIT(1.f / 32777.f * 9.4f);
static lfo aplfo2 = LFOINIT(1.3f / 32777.f * 3.15971f);

static u32 reverb2(u32 input, s16 *buf)
{
    int i = reverbpos, outl = 0, outr = 0;
    float wob = lfo_next(&aplfo) * k_reverb_wob;
    int apwobpos = FLOAT2FIXED((wob + 1.f), 12 + 6), delaywobpos, acc, reinject;
    static int fb1;
    static float lpf, dc, lpf2;
    wob = lfo_next(&aplfo2) * k_reverb_wob;
    delaywobpos = FLOAT2FIXED((wob + 1.f), 12 + 6);
#define RVDIV / 2
#define AP(len)                                                                                              \
    {                                                                                                         \
        int j = (i + len RVDIV) & RVMASK;                                                                     \
        s16 d = buf[j];                                                                                       \
        acc -= d >> 1;                                                                                        \
        buf[i] = SATURATE16(acc);                                                                             \
        acc = (acc >> 1) + d;                                                                                 \
        i = j;                                                                                                \
    }
#define AP_WOBBLE(len, wobpos)                                                                               \
    {                                                                                                         \
        int j = (i + len RVDIV) & RVMASK;                                                                     \
        s16 d = LINEARINTERPRV(buf, j, wobpos);                                                               \
        acc -= d >> 1;                                                                                        \
        buf[i] = SATURATE16(acc);                                                                             \
        acc = (acc >> 1) + d;                                                                                 \
        i = j;                                                                                                \
    }
#define DELAY(len)                                                                                           \
    {                                                                                                         \
        int j = (i + len RVDIV) & RVMASK;                                                                     \
        buf[i] = SATURATE16(acc);                                                                             \
        acc = buf[j];                                                                                         \
        i = j;                                                                                                \
    }
    acc = ((s16)(input)) * k_reverbsend >> 17;
    AP(142);
    AP(379);
    acc += ((s16)(input >> 16)) * k_reverbsend >> 17;
    AP(107);
    AP(277);
    reinject = acc;
    acc += fb1;
    AP_WOBBLE(672, apwobpos);
    AP(1800);
    DELAY(4453);
    {   /* shimmer: two read heads walking back through the buffer, crossfaded */
#define SHIMMER_FADE_LEN 32768
        u32 shim1, shim2, shim;
        s32 shimo;
        shimmerfade += dshimmerfade;
        if (shimmerfade >= SHIMMER_FADE_LEN) {
            shimmerfade -= SHIMMER_FADE_LEN;
            shimmerpos1 = shimmerpos2;
            shimmerpos2 = (int)(xrand() & 4095u) + 8192;
            dshimmerfade = (int)(xrand() & 7u) + 8;
        }
        shim1 = STEREOPACK(buf[(i + shimmerpos1) & RVMASK], buf[(i + shimmerpos2) & RVMASK]);
        shim2 = STEREOPACK(buf[(i + shimmerpos1 + 1) & RVMASK], buf[(i + shimmerpos2 + 1) & RVMASK]);
        shim = STEREOADDAVERAGE(shim1, shim2);
        {
            STEREOUNPACK(shim);
            shimo = shiml * ((SHIMMER_FADE_LEN - 1) - shimmerfade) + shimr * shimmerfade;
        }
        shimo >>= 15;
        shimo *= k_reverb_shim;
        shimo >>= 8;
        shimo >>= 1;
        acc += shimo;
        outl = shimo;
        outr = shimo;
        shimmerpos1--;
        shimmerpos2--;
    }
    lpf += ((float)((acc * k_reverb_fade) >> 8) - lpf) * 0.95f;
    dc += (lpf - dc) * 0.005f;
    acc = (int)(lpf - dc);
    outl += acc;
    acc += reinject;
    AP_WOBBLE(908, delaywobpos);
    AP(2656);
    DELAY(3163);
    lpf2 += ((float)((acc * k_reverb_fade) >> 8) - lpf2) * 0.95f;
    acc = (int)lpf2;
    outr += acc;
    reverbpos = (reverbpos - 1) & RVMASK;
    fb1 = (acc * k_reverb_fade) >> 8;
    lpf = fm_flush(lpf);
    dc = fm_flush(dc);
    lpf2 = fm_flush(lpf2);
    return STEREOPACK(SATURATE16(outl), SATURATE16(outr));
#undef AP
#undef AP_WOBBLE
#undef DELAY
}

/* --------------------------------------------------------------- timbres --- */
pk_preset_t *pk_timbre(int t) { return &timbres[t & (PK_NTIMBRE - 1)]; }
void pk_set_level(int t, float g) { tim[t & (PK_NTIMBRE - 1)].level = clampf(g, 0.f, 1.f); }
static float bpm = 120.f;
void pk_set_bpm(float b) { bpm = clampf(b, 20.f, 400.f); }

/* Plinky's update_params, per timbre: the envelopes 2 of its voices, its four LFOs, the rest pre-mixed */
static void update_timbre(int ti)
{
    const pk_preset_t *pr = &timbres[ti];
    timbre_t *t = &tim[ti];
    int vi, maxenv = 0, maxp = 0, i;
    premod(pr, t, PK_ENV_LEVEL);
    premod(pr, t, PK_A2);
    premod(pr, t, PK_D2);
    premod(pr, t, PK_S2);
    premod(pr, t, PK_R2);
    for (vi = 0; vi < PK_NVOICE; ++vi) {
        Voice *v = &voices[vi];
        float target, dlevel, k;
        if (v->timbre != ti)
            continue;
        if (v->trig) {
            v->env_level = 0.f;
            v->env_decaying = 0;
            v->rnd = (u16)(v->rnd + 4813);
            t->any_rnd = (u16)(t->any_rnd + 4813);
        }
        target = v->down ? (v->env_decaying ? 2.f * ((float)vparam(v, vi, PK_S2) * (1.f / 65536.f)) : 2.2f) : 0.f;
        dlevel = target - v->env_level;
        k = lpf_k(vparam(v, vi, (dlevel > 0.f) ? PK_A2 : (v->env_decaying && v->down) ? PK_D2 : PK_R2));
        v->env_level += (target - v->env_level) * k;
        if (v->env_level >= 2.f && v->down)
            v->env_decaying = 1;
        v->env_cur16 = SATURATE17((int)(v->env_level * (float)vparam(v, vi, PK_ENV_LEVEL)));
        maxenv = maxi(maxenv, v->env_cur16);
        maxp = maxi(maxp, v->pressure);
    }
    t->env16 = maxenv;
    t->pressure16 = maxp * (65536 / 2048);
    for (i = 0; i < 4; ++i) {                    /* LFOs A, B, X, Y (the knobs and CVs read zero) */
        int i6 = i * 6, lfofreq, cvval;
        u32 dlfo;
        float lfowarp, lfoval;
        int lfoshape;
        t->mod_cur[PK_M_A + i] = 0;
        premod(pr, t, PK_AFREQ + i6);
        premod(pr, t, PK_AWARP + i6);
        premod(pr, t, PK_ASHAPE + i6);
        premod(pr, t, PK_ADEPTH + i6);
        premod(pr, t, PK_AOFFSET + i6);
        premod(pr, t, PK_ASCALE + i6);
        lfofreq = eval_int(pr, t->premod, PK_AFREQ + i6, t->any_rnd, t->env16, t->pressure16);
        dlfo = (u32)(table_interp(pk_pitches, 32768 + (lfofreq >> 1)) * (float)(1 << 24));
        lfowarp = (float)eval_int(pr, t->premod, PK_AWARP + i6, t->any_rnd, t->env16, t->pressure16) * (1.f / 65536.f) * 0.49f + 0.5f;
        lfoshape = eval_int(pr, t->premod, PK_ASHAPE + i6, t->any_rnd, t->env16, t->pressure16);
        lfoval = lfo_eval((u32)((t->lfo_pos[i] += dlfo) >> 16), lfowarp, (unsigned)lfoshape);
        lfoval *= (float)eval_int(pr, t->premod, PK_ADEPTH + i6, t->any_rnd, t->env16, t->pressure16) * (1.f / 65536.f);
        cvval = eval_int(pr, t->premod, PK_AOFFSET + i6, t->any_rnd, t->env16, t->pressure16);
        t->mod_cur[PK_M_A + i] = (int)(lfoval * 65536.f) + cvval;
    }
    for (i = 0; i < PK_NPARAMS; ++i) {
        if (i >= PK_ASCALE && i <= PK_YWARP) {
            i = PK_YWARP;
            continue;
        }
        premod(pr, t, i);
    }
}

/* Plinky's MIDI-note path: four oscillators at the note, the pairs an interval apart, spread by microtune */
#define PITCH_BASE ((32768 - (12 << 9)) + (1 * 512) + 101)
static void voice_pitch(Voice *v, int vi, int snap)
{
    int octave = vparam(v, vi, PK_OCT);
    int pitchbase = 12 * ((octave << 9) + (vparam(v, vi, PK_PITCH) >> 7));
    int interval = (vparam(v, vi, PK_INTERVAL) * 12) >> 7;
    int micro = vparam(v, vi, PK_MICROTUNE);
    int midinote = ((int)v->note - 12 * 2) << 9;
    for (int i = 0; i < 4; ++i) {
        int fine_pitch = ((i - 2) * 64 * micro) >> 16;
        int pitch = pitchbase + ((i & 1) ? interval : 0) + fine_pitch + midinote;
        v->theosc[i].pitch = pitch;
        v->theosc[i].targetdphase = maxi(65536, (int)(table_interp(pk_pitches, pitch + PITCH_BASE) * (65536.f * 128.f)));
        if (snap)
            v->theosc[i].dphase = v->theosc[i].targetdphase;
    }
}

/* ----------------------------------------------------------------- notes --- */
void pk_note_on(int t, int note, int vel)
{
    int vi, best = -1;
    float bestscore = 1e9f;
    t &= PK_NTIMBRE - 1;
    for (vi = 0; vi < PK_NVOICE; ++vi)            /* the same note again: strike it again */
        if (voices[vi].timbre == t && voices[vi].note == note && voices[vi].gate) {
            best = vi;
            break;
        }
    if (best < 0)
        for (vi = 0; vi < PK_NVOICE; ++vi) {      /* a free voice: the quietest, its own timbre's first */
            Voice *v = &voices[vi];
            float s;
            if (v->gate)
                continue;
            s = v->vol + (v->timbre == t ? 0.f : 0.001f) + (float)(age_counter - v->age) * -1e-9f;
            if (s < bestscore) {
                bestscore = s;
                best = vi;
            }
        }
    if (best < 0) {                               /* all held: the oldest goes */
        u32 oldest = 0;
        for (vi = 0; vi < PK_NVOICE; ++vi)
            if (age_counter - voices[vi].age >= oldest) {
                oldest = age_counter - voices[vi].age;
                best = vi;
            }
    }
    {
        Voice *v = &voices[best];
        int silent = v->vol < 0.002f || v->timbre != t;
        v->timbre = (s8)t;
        v->note = (u8)note;
        v->vel = (u8)clampi(vel, 1, 127);
        v->gate = 1;
        v->trig = 1;
        v->release_pending = 0;
        v->age = ++age_counter;
        v->pressure = 1 + v->vel * 16;
        voice_pitch(v, best, silent);             /* a voice coming out of silence does not glide in */
    }
}
static void release(Voice *v)
{
    if (v->trig) {
        v->release_pending = 1;
        return;
    }
    v->gate = 0;
    v->pressure = 0;
}
void pk_note_off(int t, int note)
{
    for (int vi = 0; vi < PK_NVOICE; ++vi)
        if (voices[vi].timbre == (t & (PK_NTIMBRE - 1)) && voices[vi].note == note && voices[vi].gate)
            release(&voices[vi]);
}
void pk_timbre_off(int t)
{
    for (int vi = 0; vi < PK_NVOICE; ++vi)
        if (voices[vi].timbre == (t & (PK_NTIMBRE - 1)) && voices[vi].gate)
            release(&voices[vi]);
}
void pk_panic(void)
{
    for (int vi = 0; vi < PK_NVOICE; ++vi) {
        Voice *v = &voices[vi];
        v->gate = v->down = v->trig = v->release_pending = 0;
        v->pressure = 0;
        v->vol = 0.f;
        v->y[0] = v->y[1] = v->y[2] = v->y[3] = 0.f;
    }
}

/* ------------------------------------------------------------- the block --- */
static u32 dry[BLOCK_SAMPLES], vbuf[BLOCK_SAMPLES];

void pk_block(int16_t *lr)
{
    int ti, vi, i;
    for (vi = 0; vi < PK_NVOICE; ++vi)
        voices[vi].down = voices[vi].gate;
    for (ti = 0; ti < PK_NTIMBRE; ++ti) {
        int used = 0;
        for (vi = 0; vi < PK_NVOICE; ++vi)
            used |= voices[vi].timbre == ti;
        if (used)
            update_timbre(ti);
    }
    for (i = 0; i < BLOCK_SAMPLES; ++i)
        dry[i] = 0;
    for (vi = 0; vi < PK_NVOICE; ++vi) {
        Voice *v = &voices[vi];
        if (v->timbre < 0 || (!v->down && !v->trig && v->vol < 0.0001f)) {
            pk_level[vi] = 0.f;
            pk_owner[vi] = -1;
            continue;
        }
        voice_pitch(v, vi, 0);
        for (i = 0; i < BLOCK_SAMPLES; ++i)
            vbuf[i] = 0;
        run_voice(v, vi, (float)v->pressure * (1.f / 2048.f), vbuf);
        v->trig = 0;
        if (v->release_pending) {
            v->release_pending = 0;
            v->gate = 0;
            v->pressure = 0;
        }
        {
            int g = (int)(tim[v->timbre].level * 65536.f);
            for (i = 0; i < BLOCK_SAMPLES; ++i)
                dry[i] = STEREOADDSAT(dry[i], STEREOSCALE(vbuf[i], g));
        }
        pk_level[vi] = v->vol;
        pk_owner[vi] = v->timbre;
        pk_vnote[vi] = v->note;
    }

    /* ---- the shared chain (Plinky's DoAudio): its parameters from pk_fx ---- */
    for (i = 0; i < PK_NPARAMS; ++i)
        fx_premod[i] = pk_fx.params[i][PK_M_BASE] << 16;
    {
        static u16 delaypos;
        static u32 wetlr;
        static float k_fb;
        static int wobpos, dwobpos, wobcount, delaytime = BLOCK_SAMPLES << 12;
        static float ic1l, ic2l, ic1r, ic2r, peaktrack = 1.f, dlpf, ddc;
        float k_target_fb = fx_float(PK_DLFB) * 0.35f, g, a1, a2, f;
        int k_target_delaytime = fx_int(PK_DLTIME), k_delaysend = fx_int(PK_DLSEND) >> 9;
        int synthlvl_, synthwidth, asynthwidth, synthlvl_mid, synthlvl_side, wetdry, wetlvl, drylvl, delayratio;
        const float k = 2.f;
        u32 *src = dry;
        if (k_target_delaytime > 0) {                          /* free time */
            k_target_delaytime = (((k_target_delaytime + 255) >> 8) * k_target_delaytime) >> 8;
            k_target_delaytime = (k_target_delaytime * (DLMASK - 64)) >> 16;
        } else {                                               /* synced to the tempo */
            int max_delay = (int)((float)PK_SR * 4.f * 60.f / maxf(15.f, bpm));
            k_target_delaytime = divisions[clampi((-k_target_delaytime * 13) >> 16, 0, 12)];
            while (max_delay > DLMASK - 64)
                max_delay >>= 1;
            k_target_delaytime = (max_delay * k_target_delaytime) >> 5;
        }
        k_target_delaytime = clampi(k_target_delaytime, BLOCK_SAMPLES, DLMASK - 64) << 12;
        if (wobcount <= 0) {
            int wobamount = fx_int(PK_DLWOB);
            int newwobtarget = ((int)(xrand() & 8191u) * wobamount) >> 8;
            if (newwobtarget > k_target_delaytime / 2)
                newwobtarget = k_target_delaytime / 2;
            wobcount = (((int)(xrand() & 8191u)) + 8192) & ~(BLOCK_SAMPLES - 1);
            dwobpos = (newwobtarget - wobpos + wobcount / 2) / wobcount;
        }
        wobcount -= BLOCK_SAMPLES;

        g = fx_float(PK_MIXHPF);                               /* the high-pass */
        g *= g;
        g *= g;
        g += (10.f / (float)PK_SR);
        a1 = 1.f / (1.f + g * (g + k));
        a2 = g * a1;
        for (i = 0; i < BLOCK_SAMPLES; ++i) {
            u32 input = STEREOSIGMOID(dry[i]);
            STEREOUNPACK(input);
            float l = (float)inputl, r = (float)inputr;
            float v1l = a1 * ic1l + a2 * (l - ic2l), v2l = ic2l + g * v1l;
            float v1r = a1 * ic1r + a2 * (r - ic2r), v2r = ic2r + g * v1r;
            ic1l = v1l + v1l - ic1l;
            ic2l = v2l + v2l - ic2l;
            l -= k * v1l + v2l;
            ic1r = v1r + v1r - ic1r;
            ic2r = v2r + v2r - ic2r;
            r -= k * v1r + v2r;
            dry[i] = STEREOPACK(SATURATE16((int)l), SATURATE16((int)r));
        }
        ic1l = fm_flush(ic1l);
        ic2l = fm_flush(ic2l);
        ic1r = fm_flush(ic1r);
        ic2r = fm_flush(ic2r);

        f = 1.f - clampf(fx_float(PK_RVTIME), 0.f, 1.f);
        f *= f;
        f *= f;
        k_reverb_fade = (int)(250.f * (1.f - f));
        k_reverb_shim = fx_int(PK_RVSHIM) >> 9;
        k_reverb_wob = fx_float(PK_RVWOB);
        k_reverbsend = fx_int(PK_RVSEND);
        synthlvl_ = fx_int(PK_MIXSYNTH);
        synthwidth = fx_int(PK_MIX_WIDTH);
        asynthwidth = synthwidth < 0 ? -synthwidth : synthwidth;
        if (asynthwidth <= 32768) {
            synthlvl_mid = synthlvl_;
            synthlvl_side = (synthwidth * synthlvl_) >> 15;
        } else {
            synthlvl_side = (synthwidth < 0) ? -synthlvl_ : synthlvl_;
            asynthwidth = 65536 - asynthwidth;
            synthlvl_mid = (asynthwidth * synthlvl_) >> 15;
        }
        wetdry = fx_int(PK_MIXWETDRY);
        wetlvl = 65536 - maxi(-wetdry, 0);
        drylvl = 65536 - maxi(wetdry, 0);
        delayratio = fx_int(PK_DLRATIO) >> 8;

        for (i = 0; i < BLOCK_SAMPLES / 2; ++i) {             /* the effects run at half rate */
            int targetdt = k_target_delaytime + 2048 - wobpos, delaysend;
            s16 delayreturnl, delayreturnr;
            u32 drylr0, drylr1, drylr01, dry2wetlr, newwetlr, midwetlr;
            float peaky, recip;
            int lvl_mid, lvl_side;
            wobpos += dwobpos;
            delaytime += (targetdt - delaytime) >> 10;
            delayreturnl = LINEARINTERPDL(delaybuf, delaypos, delaytime);
            delayreturnr = LINEARINTERPDL(delaybuf, delaypos, ((delaytime >> 4) * delayratio) >> 4);
            drylr0 = STEREOSIGMOID(src[0]);
            drylr1 = STEREOSIGMOID(src[1]);
            drylr01 = STEREOADDAVERAGE(drylr0, drylr1);      /* the compressor */
            {
                STEREOUNPACK(drylr01);
                peaky = (1.f / 4096.f / 65536.f) * (float)maxi(maxi(drylr01l, -drylr01l), maxi(drylr01r, -drylr01r)) *
                        (float)synthlvl_;
            }
            if (peaky > peaktrack)
                peaktrack += (peaky - peaktrack) * 0.01f;
            else {
                peaktrack += (peaky - peaktrack) * 0.0002f;
                peaktrack = maxf(peaktrack, 1.f);
            }
            recip = 2.5f / peaktrack;
            lvl_mid = (int)((float)synthlvl_mid * recip);
            lvl_side = (int)((float)synthlvl_side * recip);
            drylr0 = MIDSIDESCALE(drylr0, lvl_mid, lvl_side);
            drylr1 = MIDSIDESCALE(drylr1, lvl_mid, lvl_side);
            dry2wetlr = STEREOADDAVERAGE(drylr0, drylr1);
            delaysend = (int)((float)(delayreturnl + (delayreturnr >> 1)) * k_fb);
            delaysend += (((s16)(dry2wetlr) + (s16)(dry2wetlr >> 16)) * k_delaysend) >> 8;
            dlpf += ((float)delaysend - dlpf) * 0.75f;
            ddc += (dlpf - ddc) * 0.05f;
            delaysend = MONOSIGMOID((int)(dlpf - ddc));
            k_fb += (k_target_fb - k_fb) * 0.001f;
            delaypos &= DLMASK;
            delaybuf[delaypos] = (s16)delaysend;
            delaypos++;
            newwetlr = STEREOPACK(delayreturnl, delayreturnr);
            newwetlr = STEREOADDSAT(newwetlr, reverb2(STEREOADDAVERAGE(newwetlr, dry2wetlr), reverbbuf));
            newwetlr = STEREOSCALE(newwetlr, wetlvl);       /* the output, upsampled */
            midwetlr = STEREOADDAVERAGE(newwetlr, wetlr);
            wetlr = newwetlr;
            src[0] = STEREOADDSAT(STEREOSCALE(drylr0, drylvl), midwetlr);
            src[1] = STEREOADDSAT(STEREOSCALE(drylr1, drylvl), newwetlr);
            src += 2;
        }
        dlpf = fm_flush(dlpf);
        ddc = fm_flush(ddc);
    }
    for (i = 0; i < BLOCK_SAMPLES; ++i) {
        lr[2 * i] = (s16)dry[i];
        lr[2 * i + 1] = (s16)(dry[i] >> 16);
    }
}

/* ---------------------------------------------------------- the sounds --- */
/* Plinky's init preset (params.h init_params, the new layout), the base of every sound below */
static void init_preset(pk_preset_t *p)
{
    int i, m;
    for (i = 0; i < PK_NPARAMS; ++i)
        for (m = 0; m < PK_M_NSRC; ++m)
            p->params[i][m] = 0;
    p->flags = 0;
    p->loopstart_step_no_offset = 0;
    p->looplen_step = 8;
    for (i = 0; i < 3; ++i)
        p->paddy[i] = 0;
    p->version = 2;
    p->category = 0;
    for (i = 0; i < 8; ++i)
        p->name[i] = 0;
#define SET(par, v) p->params[par][0] = (int16_t)(v)
    SET(PK_SENS, HALF); SET(PK_A, EIGHTH); SET(PK_D, QUARTER); SET(PK_S, FULL); SET(PK_R, EIGHTH);
    SET(PK_SCALE, QUANT(0, 27)); SET(PK_MICROTUNE, EIGHTH); SET(PK_STRIDE, QUANT(7, 13));
    SET(PK_SMP_RATE, HALF); SET(PK_SMP_GRAINSIZE, HALF); SET(PK_SMP_TIME, HALF);
    SET(PK_ARPDIV, QUANT(2, DIVISIONS_MAX)); SET(PK_ARPPROB, FULL); SET(PK_ARPLEN, QUANT(8, 17));
    SET(PK_SEQMODE, QUANT(1, 6)); SET(PK_SEQDIV, QUANT(6, DIVISIONS_MAX + 1)); SET(PK_SEQPROB, FULL);
    SET(PK_SEQLEN, QUANT(8, 17)); SET(PK_GATE_LENGTH, FULL);
    SET(PK_DLTIME, QUANT(3, 8)); SET(PK_DLFB, HALF); SET(PK_DLWOB, QUARTER); SET(PK_DLRATIO, FULL);
    SET(PK_RVSEND, QUARTER); SET(PK_RVTIME, HALF); SET(PK_RVSHIM, QUARTER); SET(PK_RVWOB, QUARTER);
    SET(PK_MIXSYNTH, HALF); SET(PK_MIX_WIDTH, (HALF * 7) / 8);
    SET(PK_A2, EIGHTH); SET(PK_D2, QUARTER); SET(PK_S2, FULL); SET(PK_R2, EIGHTH);
    SET(PK_ENV_LEVEL, HALF);
    SET(PK_ASCALE, HALF); SET(PK_BSCALE, HALF); SET(PK_BFREQ, 100);
    SET(PK_XSCALE, HALF); SET(PK_XFREQ, -123); SET(PK_YSCALE, HALF); SET(PK_YFREQ, -315);
    SET(PK_ACCEL_SENS, HALF);
}
/* a wavetable as the Shape parameter: table n, halfway to the next */
#define WT(n) ((n) * 64 + 32)
#define PCT(x) ((x) * FULL / 100)
#define OCTAVE(n) ((((n) * 2 + 1) * FULL) / 8)      /* Plinky's EditParamQuant: the middle of a step */

static const char *const SOUND_NAME[] = {"Glass", "Pluck", "Pad", "Bass", "Plinky", "Bell", "Keys", "Square",
                                         "Reed", "Noise"};
#define NSOUNDS ((int)(sizeof SOUND_NAME / sizeof SOUND_NAME[0]))
int pk_nsounds(void) { return NSOUNDS; }
const char *pk_sound_name(int i) { return SOUND_NAME[(unsigned)i < (unsigned)NSOUNDS ? i : 0]; }

void pk_sound(int i, pk_preset_t *p)
{
    init_preset(p);
    switch ((unsigned)i < (unsigned)NSOUNDS ? i : 0) {
    case 0:                                                   /* Glass: two sines an octave apart */
        SET(PK_PWM, WT(2)); SET(PK_INTERVAL, FULL); SET(PK_A, 0); SET(PK_D, PCT(38)); SET(PK_S, PCT(35));
        SET(PK_R, PCT(32)); SET(PK_MICROTUNE, PCT(6));
        break;
    case 1:                                                   /* Pluck: saws, struck and let go */
        SET(PK_A, 0); SET(PK_D, PCT(24)); SET(PK_S, 0); SET(PK_R, PCT(18)); SET(PK_DRIVE, PCT(15));
        SET(PK_MIXRESO, PCT(30));
        break;
    case 2:                                                   /* Pad: slow saws and a fifth, breathing */
        SET(PK_INTERVAL, 597); SET(PK_A, PCT(48)); SET(PK_D, PCT(50)); SET(PK_S, PCT(80)); SET(PK_R, PCT(50));
        SET(PK_MICROTUNE, QUARTER); SET(PK_ADEPTH, PCT(20)); SET(PK_AFREQ, PCT(-40));
        p->params[PK_NOISE][PK_M_A] = PCT(4);
        break;
    case 3:                                                   /* Bass: an octave down, driven */
        SET(PK_OCT, OCTAVE(-1)); SET(PK_DRIVE, PCT(18)); SET(PK_A, 0); SET(PK_D, PCT(26)); SET(PK_S, PCT(30));
        SET(PK_R, PCT(10)); SET(PK_MIXRESO, PCT(22)); SET(PK_MICROTUNE, PCT(2));
        break;
    case 4:                                                   /* Plinky: its init sound, as it ships */
        break;
    case 5:                                                   /* Bell: the FM table, ringing */
        SET(PK_PWM, WT(4)); SET(PK_A, 0); SET(PK_D, PCT(42)); SET(PK_S, 0); SET(PK_R, PCT(40));
        SET(PK_MICROTUNE, PCT(3));
        break;
    case 6:                                                   /* Keys: the second sine, a soft attack */
        SET(PK_PWM, WT(3)); SET(PK_A, PCT(3)); SET(PK_D, PCT(40)); SET(PK_S, PCT(25)); SET(PK_R, PCT(25));
        break;
    case 7:                                                   /* Square: a pulse, gliding */
        SET(PK_PWM, PCT(-40)); SET(PK_A, 0); SET(PK_D, PCT(30)); SET(PK_S, PCT(60)); SET(PK_R, PCT(15));
        SET(PK_GLIDE, PCT(12));
        break;
    case 8:                                                   /* Reed: a folded sine, breathy */
        SET(PK_PWM, WT(5)); SET(PK_A, PCT(10)); SET(PK_D, PCT(35)); SET(PK_S, PCT(70)); SET(PK_R, PCT(22));
        SET(PK_NOISE, PCT(12));
        break;
    case 9:                                                   /* Noise: no oscillators, a ringing filter */
        SET(PK_DRIVE, -FULL); SET(PK_NOISE, PCT(85)); SET(PK_A, 0); SET(PK_D, PCT(12)); SET(PK_S, 0);
        SET(PK_R, PCT(8)); SET(PK_MIXRESO, PCT(70));
        break;
    }
    {
        const char *n = pk_sound_name(i);
        int k;
        for (k = 0; k < 8 && n[k]; ++k)
            p->name[k] = n[k];
    }
#undef SET
}

int pk_knob_get(const pk_preset_t *p, int param)
{
    int v = p->params[param][PK_M_BASE];
    return (v * 100 + (v < 0 ? -FULL / 2 : FULL / 2)) / FULL;
}
void pk_knob_set(pk_preset_t *p, int param, int knob)
{
    int lo = pk_param_signed(param) ? -100 : 0;
    knob = clampi(knob, lo, 100);
    p->params[param][PK_M_BASE] = (int16_t)(knob * FULL / 100);
}

/* CCM RAM is not cleared at start-up: everything placed there starts here. */
static void zero(void *p, unsigned n)
{
    unsigned char *b = (unsigned char *)p;
    while (n--) *b++ = 0;
}

void pk_init(void)
{
    int i;
    zero(timbres, sizeof timbres);
    zero(tim, sizeof tim);
    zero(voices, sizeof voices);
    zero(&pk_fx, sizeof pk_fx);
    for (i = 0; i < PK_NVOICE; ++i) {
        Voice *v = &voices[i];
        int k;
        v->vol = v->noise = v->env_level = 0.f;
        for (k = 0; k < 4; ++k) {
            v->y[k] = 0.f;
            v->theosc[k].phase = 0;                /* as Plinky: the pairs start in phase */
            v->theosc[k].prevsample = 0;
            v->theosc[k].dphase = v->theosc[k].targetdphase = 1 << 22;
            v->theosc[k].pitch = 43000;
        }
        v->decaying = 0;
        v->env_cur16 = 0;
        v->env_decaying = 0;
        v->timbre = -1;
        v->gate = v->trig = v->down = v->release_pending = 0;
        v->rnd = (u16)(i << 12);
        v->age = 0;
        v->pressure = 0;
        pk_owner[i] = -1;
        pk_level[i] = 0.f;
    }
    for (i = 0; i < PK_NTIMBRE; ++i) {
        int k;
        pk_sound(i, &timbres[i]);
        for (k = 0; k < PK_M_NSRC; ++k)
            tim[i].mod_cur[k] = 0;
        for (k = 0; k < 4; ++k)
            tim[i].lfo_pos[k] = 0;
        tim[i].any_rnd = (u16)(8 << 12);
        tim[i].level = 0.8f;
        tim[i].env16 = tim[i].pressure16 = 0;
        for (k = 0; k < PK_NPARAMS; ++k)
            premod(&timbres[i], &tim[i], k);
    }
    init_preset(&pk_fx);
    for (i = 0; i <= RVMASK; ++i)
        reverbbuf[i] = 0;
    for (i = 0; i <= DLMASK; ++i)
        delaybuf[i] = 0;
}
