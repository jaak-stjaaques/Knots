/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's voices: Plaits, by Emilie Gillet (Mutable Instruments, 2016-2021, MIT license), ported to fixed point.
 *
 * Every track of KNOTS is one Plaits voice: an ENGINE (Plaits calls it a model), its three knobs HARMONICS,
 * TIMBRE and MORPH, and Plaits' own way of making a note: a trigger pings the low-pass gate (the LPG: a
 * vactrol model that closes like a filter and a VCA at once) and starts the decay envelope that can also sweep
 * TIMBRE and MORPH. The drums have their own envelopes, as in Plaits.
 *
 * Followed closely: the engines' parameter maps, the LPG and the envelope (plaits/dsp/voice.cc, envelope.h,
 * fx/low_pass_gate.h), the oscillators (variable_shape_oscillator.h, variable_saw_oscillator.h,
 * grainlet_oscillator.h), FM, the waveshaper (its curves come from Plaits' tables) and the three analog drums
 * (drums/analog_bass_drum.h, analog_snare_drum.h, hi_hat.h). Made lighter for the FM-1 (an integer-only chip):
 * FM is oversampled 2x instead of 4x, ADDITIVE has 16 partials instead of 24, CHORDS and SWARM use plain
 * band-limited saws. */
#include "mi_dsp.h"

enum { ENG_VA, ENG_SHAPER, ENG_FM, ENG_GRAIN, ENG_ADDITIVE, ENG_CHORDS, ENG_SWARM, ENG_NOISE,
       ENG_KICK, ENG_SNARE, ENG_HAT, ENGINES };
#define ENG_FIRST_DRUM ENG_KICK
static const char *const engine_names[ENGINES] = {
    "ANALOG", "SHAPER", "FM", "GRAIN", "ADDITIVE", "CHORDS", "SWARM", "NOISE", "KICK", "SNARE", "HI-HAT"
};
/* what HARMONICS, TIMBRE and MORPH do in each engine (Plaits' manual) */
static const char *const engine_knobs[ENGINES][3] = {
    {"DETUNE", "SQUARE", "SAW"}, {"WAVEFORM", "FOLD", "ASYMMETRY"}, {"RATIO", "AMOUNT", "FEEDBACK"},
    {"RATIO", "FORMANT", "WIDTH"}, {"BUMPS", "PARTIAL", "SLOPE"}, {"CHORD", "INVERSION", "TONE"},
    {"SPREAD", "DENSITY", "GRAIN"}, {"FILTER", "CLOCK", "RESONANCE"}, {"PUNCH", "TONE", "DECAY"},
    {"SNAPPY", "TONE", "DECAY"}, {"NOISE", "TONE", "DECAY"}
};
/* Plaits' output gains (voice.cc), Q15; the drums are "already enveloped": no LPG */
static const int16_t engine_gain[ENGINES] = {26214, 22938, 19661, 22938, 26214, 26214, 26214, 26214, 26214, 26214, 26214};

/* ------------------------------------------------------------------------------------------- the patch */
typedef struct {
    int32_t note;                               /* 1/256 semitones */
    int32_t harmonics, timbre, morph;           /* Q15 */
    int32_t accent;                             /* Q15 */
    uint8_t trigger;                            /* a rising edge this block */
} eparams_t;

/* ------------------------------------------------------------------------------------------- engine states */
typedef struct { uint32_t master, slave; int32_t next; uint8_t high; } sqsync_t;
typedef struct { uint32_t phase; int32_t next; uint8_t high; } vsaw_t;
typedef struct { uint32_t phase; int32_t next; } saw_t;

typedef struct { sqsync_t sq; vsaw_t saw; ramp_t sq_gain, saw_gain; } va_t;
typedef struct { uint32_t phase; ramp_t shape, fold_gain; } shaper_t;
typedef struct { uint32_t carrier, modulator; int32_t previous; ramp_t amount, feedback; uint32_t c_inc, m_inc; } fm_t;
typedef struct { uint32_t carrier, formant[2]; int32_t next[2]; int32_t dc_x, dc_y; } grain_t;
typedef struct { uint32_t phase; int32_t amp[16]; } additive_t;
typedef struct { saw_t osc[4]; int32_t lp; } chords_t;
typedef struct { saw_t osc[6]; int32_t detune[6], env[6], target[6]; } swarm_t;
typedef struct { uint32_t clock; int32_t sample; svf_t filter; } noise_t;
typedef struct {
    int32_t pulse_left, fm_left;
    int32_t pulse, pulse_height, pulse_lp, fm_lp, retrig, lp_out, tone_lp;
    svf_t res;
} kick_t;
typedef struct { int32_t pulse_left; int32_t pulse, pulse_height, pulse_lp, noise_env; svf_t res[5], noise_f; } snare_t;
typedef struct { uint32_t phase[6], noise_clock; int32_t noise_sample, env; svf_t colour, hpf; } hat_t;

typedef union {
    va_t va; shaper_t shaper; fm_t fm; grain_t grain; additive_t additive; chords_t chords; swarm_t swarm;
    noise_t noise; kick_t kick; snare_t snare; hat_t hat;
} engine_state_t;

/* ------------------------------------------------------------------------------------------- oscillators */
/* VariableShapeOscillator with hard sync, as a pure square (Plaits' VA uses it so): the slave restarts with the
 * master. Band-limited with polyBLEPs, the edges where they fall between samples. */
static int32_t sqsync_next(sqsync_t *o, uint32_t master_inc, uint32_t inc, uint32_t pw)
{
    int32_t this_sample = o->next, next_sample = 0;
    uint8_t reset = 0, during = 0;
    int32_t reset_time = 0;
    uint32_t before = o->master;
    o->master += master_inc;
    if (o->master < before) {                   /* the master wrapped: restart the slave there */
        reset_time = frac15(o->master, master_inc);
        uint32_t at_reset = o->slave + (uint32_t)(((uint64_t)(Q15 - reset_time) * inc) >> 15);
        reset = 1;
        if (at_reset < o->slave) during = 1;
        if (!o->high && at_reset >= pw) during = 1;
        int32_t value = at_reset >= pw ? Q15 : 0;
        this_sample -= mul15(value, blep_this(reset_time));
        next_sample -= mul15(value, blep_next(reset_time));
    }
    uint32_t prev = o->slave;
    o->slave += inc;
    uint8_t wrapped = o->slave < prev;
    while (during || !reset) {
        if (!o->high) {
            if (o->slave < pw && !wrapped) break;
            if (!(prev < pw || wrapped)) break;
            int32_t t = frac15(o->slave - pw, inc);
            this_sample += blep_this(t);
            next_sample += blep_next(t);
            o->high = 1;
        }
        if (o->high) {
            if (!wrapped) break;
            wrapped = 0;
            int32_t t = frac15(o->slave, inc);
            this_sample -= blep_this(t);
            next_sample -= blep_next(t);
            o->high = 0;
        }
    }
    if (reset) { o->slave = (uint32_t)(((uint64_t)reset_time * inc) >> 15); o->high = 0; }
    next_sample += o->slave >= pw ? Q15 : 0;
    o->next = next_sample;
    return 2 * this_sample - Q15;
}

/* VariableSawOscillator: a saw with a notch at PW, morphing into a triangle */
#define NOTCH_DEPTH 6554                        /* kVariableSawNotchDepth 0.2 */
static int32_t vsaw_next(vsaw_t *o, uint32_t inc, uint32_t pw, int32_t su, int32_t sd, int32_t shape)
{
    int32_t this_sample = o->next, next_sample = 0;
    int32_t tri_amount = shape, notch_amount = Q15 - shape;
    uint32_t prev = o->phase;
    o->phase += inc;
    int32_t f16 = (int32_t)(inc >> 16);
    int32_t tri_step = mul15((int32_t)(((int64_t)(su + sd) * f16) >> 17), tri_amount);
    if (!o->high && (o->phase >= pw || o->phase < prev)) {
        int32_t notch = mul15(NOTCH_DEPTH + Q15 - (int32_t)(pw >> 17), notch_amount);
        int32_t t = frac15(o->phase - pw, inc);
        this_sample += mul15(notch, blep_this(t));
        next_sample += mul15(notch, blep_next(t));
        this_sample -= mul15(tri_step, iblep_this(t));
        next_sample -= mul15(tri_step, iblep_next(t));
        o->high = 1;
    } else if (o->phase < prev) {
        int32_t notch = mul15(NOTCH_DEPTH + Q15, notch_amount);
        int32_t t = frac15(o->phase, inc);
        this_sample -= mul15(notch, blep_this(t));
        next_sample -= mul15(notch, blep_next(t));
        this_sample += mul15(tri_step, iblep_this(t));
        next_sample += mul15(tri_step, iblep_next(t));
        o->high = 0;
    }
    int32_t notch_saw, triangle;
    if (o->phase < pw) {
        notch_saw = (int32_t)(o->phase >> 17);
        triangle = (int32_t)(((int64_t)(o->phase >> 16) * su) >> 17);
    } else {
        notch_saw = Q15 + NOTCH_DEPTH;
        triangle = Q15 - (int32_t)(((int64_t)((o->phase - pw) >> 16) * sd) >> 17);
    }
    next_sample += mul15(notch_saw, notch_amount) + mul15(triangle, tri_amount);
    o->next = next_sample;
    return (int32_t)(((int64_t)(2 * this_sample - Q15) * 27307) >> 15);   /* / (1 + 0.2) */
}

/* a band-limited saw, -1..1 */
static inline int32_t saw_next(saw_t *o, uint32_t inc)
{
    int32_t this_sample = o->next, next_sample;
    uint32_t prev = o->phase;
    o->phase += inc;
    next_sample = (int32_t)(o->phase >> 17);
    if (o->phase < prev) {
        int32_t t = frac15(o->phase, inc);
        this_sample -= blep_this(t);
        next_sample -= blep_next(t);
    }
    o->next = next_sample;
    return 2 * this_sample - Q15;
}

/* the PW limits of Plaits' oscillators: never closer than two samples to an edge */
static uint32_t pw_limit(int32_t pw_q15, uint32_t inc)
{
    if (inc >= 0x40000000u) return 0x80000000u;
    uint32_t pw = (uint32_t)clampi(pw_q15, 1, Q15 - 1) << 17, lo = inc * 2u, hi = 0u - inc * 2u;
    return pw < lo ? lo : pw > hi ? hi : pw;
}


/* ------------------------------------------------------------------------------------------- ANALOG (VA) */
static const int16_t va_intervals[5] = {0, 1795, 3075, 4867, 6147};   /* 0, 7.01, 12.01, 19.01, 24.01 semitones */
static int32_t va_detuning(int32_t h)           /* HARMONICS -> the second oscillator's interval, 1/256 semitones */
{
    int32_t d = clampi(mul15(h, 67174) - 33587, -Q15, Q15);   /* 2.05 h - 1.025 */
    int32_t sign = d < 0 ? -1 : 1;
    d = absi(d) * 4 - (absi(d) == Q15 ? 1 : 0);
    int32_t i = d >> 15, fr = d & (Q15 - 1);
    int32_t a = va_intervals[i], b = va_intervals[i + 1];
    return sign * (a + mul15(b - a, squash(squash(fr))));
}

static void eng_va(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    va_t *s = &st->va;
    int32_t t = p->timbre, m = p->morph;
    int32_t detune = va_detuning(p->harmonics);
    uint32_t primary = inc_of(p->note), aux = inc_of(p->note + detune);
    int32_t sq_pw = clampi(mul15(t, 42598) - 4915, 164, 16384);           /* 1.3 t - 0.15 */
    int32_t sync = t < 16384 ? 0 : mul15(mul15(t - 16384, t - 16384), 4 * 48 * 256);
    int32_t sq_gain = clampi(t * 8, 0, Q15);
    int32_t saw_pw = m < 16384 ? m + 16384 : Q15 - (m - 16384) * 2;
    saw_pw = clampi(mul15(saw_pw, 36045), 164, Q15 - 164);                /* x 1.1 */
    int32_t saw_shape = clampi(10 * Q15 - 21 * m, 0, Q15);
    int32_t saw_gain = clampi(8 * (Q15 - m), 655, Q15);
    int32_t norm = (int32_t)(((uint32_t)Q15 << 15) / (uint32_t)(sq_gain > saw_gain ? sq_gain : saw_gain));
    ramp_to(&s->sq_gain, mul15(mul15(sq_gain, 9830), norm));
    ramp_to(&s->saw_gain, mul15(mul15(saw_gain, 16384), norm));
    uint32_t sync_inc = inc_of(p->note + sync);
    uint32_t pw1 = pw_limit(sq_pw, sync_inc), pw2 = pw_limit(saw_pw, aux);
    int32_t pw2_q15 = (int32_t)(pw2 >> 17);
    int32_t su = (int32_t)(0x80000000u / (uint32_t)clampi(pw2_q15, 16, Q15 - 16));
    int32_t sd = (int32_t)(0x80000000u / (uint32_t)clampi(Q15 - pw2_q15, 16, Q15 - 16));
    for (uint32_t i = 0; i < BS; i++) {
        int32_t sq = sqsync_next(&s->sq, primary, sync_inc, pw1);
        int32_t sw = vsaw_next(&s->saw, aux, pw2, su, sd, saw_shape);
        out[i] = mul15(sw, ramp_next(&s->saw_gain)) + mul15(sq, ramp_next(&s->sq_gain));
    }
}

/* ------------------------------------------------------------------------------------------- SHAPER */
/* f0 x harmonics against what a waveshaper of that order can take: 1 .. 0, cubed (Plaits' Tame) */
static int32_t tame(uint32_t inc, int32_t harmonics_q8, int32_t order)
{
    int32_t f0 = clampi((int32_t)(((int64_t)(inc >> 16) * harmonics_q8) >> 8), 0, 32768);   /* f x 65536 x harmonics */
    int32_t max_f = 32768 / order;
    int32_t a = Q15 - ((f0 - max_f) << 15) / (32768 - max_f);
    a = clampi(a, 0, Q15);
    return mul15(mul15(a, a), a);
}

static inline int32_t lut_interp(const int16_t *t, int32_t pos_q15, int32_t size)   /* t[0..size] at pos 0..1 */
{
    int32_t x = (int32_t)(((int64_t)clampi(pos_q15, 0, Q15) * size) >> 7);   /* Q8 */
    int32_t i = x >> 8, f = x & 255;
    if (i >= size) { i = size - 1; f = 255; }
    return t[i] + (((t[i + 1] - t[i]) * f) >> 8);
}

static void eng_shaper(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    shaper_t *s = &st->shaper;
    uint32_t inc = inc_of(p->note);
    int32_t pw = clampi(16384 + mul15(p->morph, 14746), 16384, Q15 - 1);   /* 0.5 + 0.45 morph */
    int32_t slope_q8 = 768 + (absi(p->morph - 16384) * 5 >> 7);            /* 3 + |morph - 0.5| x 5 */
    int32_t shape_amount = absi(p->harmonics - 16384) * 2;
    int32_t shape_att = tame(inc, slope_q8, 16);
    int32_t wf_att = tame(inc, (slope_q8 * (3 * Q15 + 5 * mul15(mul15(shape_amount, shape_amount), shape_att))) >> 15, 12);
    ramp_to(&s->shape, 16384 + mul15(p->harmonics - 16384, shape_att));
    ramp_to(&s->fold_gain, 983 + mul15(mul15(15073, p->timbre), wf_att));  /* 0.03 + 0.46 timbre */
    uint32_t pw_u = pw_limit(pw, inc);
    int32_t pwq = (int32_t)(pw_u >> 17);
    int32_t su = (int32_t)(0x80000000u / (uint32_t)clampi(pwq, 16, Q15 - 16));
    int32_t sd = (int32_t)(0x80000000u / (uint32_t)clampi(Q15 - pwq, 16, Q15 - 16));
    for (uint32_t i = 0; i < BS; i++) {
        s->phase += inc;
        int32_t slope;                          /* the slope wave, -1..1: up to PW, then down */
        if (s->phase < pw_u) slope = (int32_t)(((int64_t)(s->phase >> 16) * su) >> 16) - Q15;
        else slope = Q15 - (int32_t)(((int64_t)((s->phase - pw_u) >> 16) * sd) >> 16);
        int32_t shape = ramp_next(&s->shape) * 4;                         /* 0..4, the waveshaper's curve */
        if (shape >= 4 * Q15) shape = 4 * Q15 - 1;
        int32_t si = shape >> 15, sf = shape & (Q15 - 1);
        int32_t idx = (slope + Q15) * 255;                                /* 0..255, Q16 */
        int32_t wi = idx >> 16, wf = (idx >> 1) & (Q15 - 1);
        if (wi > 255) { wi = 255; wf = Q15 - 1; }
        const int16_t *c1 = lut_ws[si], *c2 = lut_ws[si + 1];
        int32_t x = c1[wi] + mul15(c1[wi + 1] - c1[wi], wf);
        int32_t y = c2[wi] + mul15(c2[wi + 1] - c2[wi], wf);
        int32_t mix = x + mul15(y - x, sf);
        int32_t index = mul15(mix, ramp_next(&s->fold_gain)) + 16384;     /* 0..1 */
        int32_t pos = (int32_t)(((int64_t)clampi(index, 0, Q15) * 512) >> 7) + 256;   /* Q8, +1 */
        int32_t fi = pos >> 8, ff = pos & 255;
        if (fi > 514) { fi = 514; ff = 255; }
        out[i] = lut_fold[fi] + (((lut_fold[fi + 1] - lut_fold[fi]) * ff) >> 8);
    }
}

/* ------------------------------------------------------------------------------------------- FM */
static void eng_fm(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    fm_t *s = &st->fm;
    int32_t note = p->note - 24 * 256;          /* (Plaits' FM thinks two octaves down, and oversamples 4x) */
    int32_t ratio = lut_interp(lut_fm_ratio, p->harmonics, 128);
    int32_t mod_note = note + ratio;
    int32_t taming = clampi(Q15 - (int32_t)(((int64_t)(mod_note - 72 * 256) * 819) >> 8), 0, Q15);   /* 1 - (n-72) 0.025 */
    taming = mul15(taming, taming);
    ramp_to(&s->amount, mul15(2 * mul15(p->timbre, p->timbre), taming));
    ramp_to(&s->feedback, 2 * p->morph - Q15);
    uint32_t c_inc = inc_of(p->note) >> 1, m_inc = inc_of(p->note + ratio);   /* (2x oversampled) */
    if (m_inc > 0x7FFFFFFFu) m_inc = 0x7FFFFFFFu;
    m_inc >>= 1;
    for (uint32_t i = 0; i < BS; i++) {
        int32_t amount = ramp_next(&s->amount), fb = ramp_next(&s->feedback), acc = 0;
        int32_t phase_fb = fb < 0 ? mul15(fb, fb) >> 1 : 0;
        int32_t mod_fb = fb > 0 ? mul15(fb, fb) >> 2 : 0;
        for (uint32_t j = 0; j < 2; j++) {
            s->modulator += m_inc + (uint32_t)(((int64_t)m_inc * mul15(s->previous, phase_fb)) >> 15);
            s->carrier += c_inc;
            int32_t mod = sine(s->modulator + ((uint32_t)mul15(mod_fb, s->previous) << 17));
            int32_t car = sine(s->carrier + ((uint32_t)mul15(amount, mod) << 17));
            ONE_POLE(s->previous, car, 1638);
            acc += car;
        }
        out[i] = acc >> 1;
    }
}

/* ------------------------------------------------------------------------------------------- GRAIN */
static int32_t grain_carrier(uint32_t phase, int32_t shape)   /* the window, 0..1 (Plaits' Carrier) */
{
    int32_t s3 = shape * 3, si = s3 >> 15, t = Q15 - (s3 & (Q15 - 1));
    if (si > 2) { si = 2; t = 0; }
    int32_t ph = (int32_t)(phase >> 17), t3 = mul15(mul15(t, t), t);
    if (si == 0) {
        ph = (int32_t)(((int64_t)ph * (Q15 + t3 * 15)) >> 15);
        if (ph > Q15) ph = Q15;
        ph += 24576;
    } else if (si == 1) {
        int32_t bp = 33 + mul15(16351, t3);
        if (ph < bp) ph = ph * 16384 / bp;
        else ph = 16384 + (ph - bp) * 16384 / (Q15 - bp);
        ph += 24576;
    } else {
        t = Q15 - t;
        int32_t t3b = mul15(mul15(t, t), t);
        ph = 8192 + (int32_t)(((int64_t)ph * (16384 + mul15(t3b, 14 * Q15 + 16384))) >> 15);
        if (ph > 24576) ph = 24576;
    }
    return (sine((uint32_t)ph << 17) + Q15) >> 2;
}

static void eng_grain(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    grain_t *s = &st->grain;
    uint32_t f0 = inc_of(p->note);
    if (f0 > 0x10000000u) f0 = 0x10000000u;
    uint32_t f1 = inc_of(24 * 256 + mul15(p->timbre, 84 * 256));
    uint32_t f2 = (uint32_t)(((uint64_t)f1 * (uint32_t)ratio_q16(-24 * 256 + mul15(p->harmonics, 48 * 256))) >> 16);
    if (f2 > 0x7F000000u) f2 = 0x7F000000u;
    int32_t bleed = p->harmonics < 16384 ? Q15 - 2 * p->harmonics : 0;
    bleed = mul15(bleed, 2 * Q15 - bleed);
    int32_t lim = clampi(Q15 - (int32_t)((f0 >> 16) * 24 >> 1), 0, Q15);
    int32_t shape = 10813 + mul15(p->morph - 10813, lim);
    int32_t norm = (int32_t)(((uint32_t)Q15 << 15) / (uint32_t)(Q15 + bleed));
    int32_t dc_k = (int32_t)((f0 >> 16) * 3 / 10) << 1;   /* the DC blocker at 0.3 f0 */
    if (dc_k < 2) dc_k = 2;
    uint32_t fi[2] = {f1, f2};
    for (uint32_t i = 0; i < BS; i++) {
        uint32_t prev = s->carrier;
        s->carrier += f0;
        int32_t sum = 0;
        for (uint32_t g = 0; g < 2; g++) {
            int32_t this_sample = s->next[g], next_sample = 0;
            if (s->carrier < prev) {            /* a new grain: its formant restarts (a BLEP for the jump) */
                int32_t t = frac15(s->carrier, f0);
                uint32_t before_ph = s->formant[g] + (uint32_t)(((uint64_t)(Q15 - t) * fi[g]) >> 15);
                int32_t before = mul15(mul15(grain_carrier(0xFFFFFFFFu, shape), sine(before_ph) + bleed), norm);
                int32_t after = mul15(mul15(grain_carrier(0, shape), bleed), norm);
                int32_t disc = after - before;
                this_sample += mul15(disc, blep_this(t));
                next_sample += mul15(disc, blep_next(t));
                s->formant[g] = (uint32_t)(((uint64_t)t * fi[g]) >> 15);
            } else {
                s->formant[g] += fi[g];
            }
            int32_t w = grain_carrier(s->carrier, shape);
            next_sample += mul15(mul15(w, sine(s->formant[g]) + bleed), norm);
            s->next[g] = next_sample;
            sum += this_sample;
        }
        /* DC blocker (a one-pole high-pass) */
        ONE_POLE_FINE(s->dc_y, sum, dc_k);
        out[i] = (sum - (s->dc_y >> 8)) * 2;
    }
}

/* ------------------------------------------------------------------------------------------- ADDITIVE */
#define PARTIALS 16
static void eng_additive(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    additive_t *s = &st->additive;
    uint32_t inc = inc_of(p->note);
    /* Plaits' UpdateAmplitudes: a bump of partials around a centroid (TIMBRE), its slope (MORPH), bumps (HARMONICS) */
    int32_t bumps_raw = p->harmonics;
    int32_t raw_slope = mul15(Q15 - mul15(19661, bumps_raw), p->morph);
    int32_t slope = 328 + mul15(65208, mul15(mul15(raw_slope, raw_slope), raw_slope));   /* 0.01 + 1.99 s^3, Q15 */
    int32_t bumps = 16 * mul15(bumps_raw, bumps_raw);                                     /* Q15 x 16 */
    int32_t n = PARTIALS - 1;
    int32_t inv = (int32_t)((1u << 30) / (uint32_t)slope) - Q15;          /* 1 / slope - 1, Q15 */
    int32_t margin = (inv / ((Q15 + bumps) >> 7)) << 8;                   /* / (1 + bumps), Q15 */
    int32_t center = (int32_t)(((int64_t)p->timbre * (n * Q15 + margin)) >> 15) - margin / 2;
    int32_t sum = 33, target[PARTIALS];
    for (int32_t i = 0; i < PARTIALS; i++) {
        int32_t order = mul15(absi(i * Q15 - center), slope);
        int32_t gain = Q15 - order;
        gain = gain > 0 ? 2 * gain : 0;
        gain = mul15(gain, gain);
        int32_t b = 8192 + mul15(order, bumps);
        int32_t bump = Q15 + sine((uint32_t)b << 17);
        gain = mul15(gain, bump) >> 3;          /* (scaled down: only the proportions count) */
        gain = mul15(gain, gain);
        gain = mul15(gain, gain);
        if ((uint64_t)inc * (uint32_t)(i + 1) >= 0x7C000000u) gain = 0;   /* (above Nyquist: silent) */
        target[i] = gain;
    }
    if (p->trigger && !s->phase) for (int32_t i = 0; i < PARTIALS; i++) s->amp[i] = target[i];
    for (int32_t i = 0; i < PARTIALS; i++) { ONE_POLE(s->amp[i], target[i], 200); sum += s->amp[i]; }
    int32_t a[PARTIALS], recip = (int32_t)((1u << 31) / (uint32_t)sum);   /* Q16 */
    for (int32_t i = 0; i < PARTIALS; i++) a[i] = (int32_t)(((int64_t)s->amp[i] * recip) >> 16);
    for (uint32_t k = 0; k < BS; k++) {
        s->phase += inc;
        /* sin(n x) by the Chebyshev recursion, as Plaits' HarmonicOscillator: s(n+1) = 2 cos(x) s(n) - s(n-1) */
        int32_t c2 = sine(s->phase + 0x40000000u) * 2, s1 = sine(s->phase) << 8, s0 = 0, acc = 0;   /* Q23 */
        for (int32_t i = 0; i < PARTIALS; i++) {
            acc += (int32_t)(((int64_t)s1 * a[i]) >> 15);
            int32_t s2 = (int32_t)(((int64_t)c2 * s1) >> 15) - s0;
            s0 = s1; s1 = s2;
        }
        out[k] = acc >> 8;
    }
}

/* ------------------------------------------------------------------------------------------- CHORDS */
/* Plaits' chord bank (chord_bank.cc): HARMONICS picks the chord, TIMBRE the inversion, MORPH the wave */
static const int16_t chord_notes[11][4] = {
    {0, 3, 3069, 3072}, {0, 1792, 1795, 3072}, {0, 1280, 1792, 3072}, {0, 768, 1792, 3072}, {0, 768, 1792, 2560},
    {0, 768, 2560, 3584}, {0, 768, 2560, 4352}, {0, 512, 2304, 4096}, {0, 1024, 2816, 3584}, {0, 1024, 1792, 2816},
    {0, 1024, 1792, 3072}
};
static const char *const chord_names[11] = {"OCT", "5", "SUS4", "MIN", "MIN7", "MIN9", "MIN11", "69", "MAJ9", "MAJ7", "MAJ"};

static void eng_chords(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    chords_t *s = &st->chords;
    int32_t chord = (p->harmonics * 11) >> 15;
    if (chord > 10) chord = 10;
    int32_t inv = (p->timbre * 5) >> 15;        /* 0..4: how many of the low notes go up an octave */
    uint32_t inc[4];
    for (int32_t i = 0; i < 4; i++) inc[i] = inc_of(p->note + chord_notes[chord][i] + (i < inv ? 12 * 256 : 0));
    /* MORPH: the tone, a one-pole low-pass from dark (a few hundred Hz above the root) to open */
    int32_t k = (int32_t)(inc_of(p->note + 12 * 256 + mul15(p->morph, 84 * 256)) >> 15);   /* ~ 2 pi f, Q15 */
    k = clampi(k * 3, 200, Q15);
    for (uint32_t j = 0; j < BS; j++) {
        int32_t acc = 0;
        for (int32_t i = 0; i < 4; i++) acc += saw_next(&s->osc[i], inc[i]);
        ONE_POLE_FINE(s->lp, acc >> 1, k);
        out[j] = s->lp >> 8;
    }
}

/* ------------------------------------------------------------------------------------------- SWARM */
static void eng_swarm(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    swarm_t *s = &st->swarm;
    int32_t spread = mul15(mul15(p->harmonics, p->harmonics), p->harmonics);
    /* TIMBRE: density, how often a saw takes a new random level; MORPH: grain size (how fast it gets there) */
    uint32_t chance = (uint32_t)p->timbre * (uint32_t)p->timbre >> 14;   /* 0..65535 */
    int32_t speed = 64 + mul15(Q15 - p->morph, 6000);
    for (int32_t i = 0; i < 6; i++) {
        if (p->trigger || (mi_random() & 0xFFFFu) < (chance >> 4)) {
            s->detune[i] = (int32_t)(mi_random() >> 16) - 32768;
            s->target[i] = p->timbre > 31000 ? Q15 : (int32_t)(mi_random() >> 17);
        }
        if (p->timbre < 1000) s->target[i] = Q15;
        ONE_POLE(s->env[i], s->target[i], speed);
    }
    uint32_t inc[6];
    for (int32_t i = 0; i < 6; i++) inc[i] = inc_of(p->note + mul15(s->detune[i], mul15(spread, 12 * 256)) + (i == 5 ? -12 * 256 : 0));
    for (uint32_t k = 0; k < BS; k++) {
        int32_t acc = 0;
        for (int32_t i = 0; i < 6; i++) acc += mul15(saw_next(&s->osc[i], inc[i]), s->env[i]);
        out[k] = acc / 3;
    }
}

/* ------------------------------------------------------------------------------------------- NOISE */
static uint32_t isqrt(uint32_t x) { uint32_t r = 0, b = 1u << 30; while (b > x) b >>= 2; while (b) { if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }

static void eng_noise(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    noise_t *s = &st->noise;
    uint32_t f0 = inc_of(p->note);
    int32_t f_q16 = (int32_t)(f0 >> 16);
    uint32_t clock = inc_of(-24 * 256 + mul15(p->timbre, 152 * 256));
    int32_t q_q8 = ratio_q16(mul15(p->morph, 120 * 256)) >> 9;             /* 0.5 x 2^(morph x 10), Q8 */
    if (q_q8 < 64) q_q8 = 64;
    svf_set(&s->filter, f_q16, svf_r(q_q8));
    /* the gain 1 / sqrt((0.5 + q) 40 f0) */
    uint32_t g2 = (uint32_t)(((uint64_t)(128 + (uint32_t)q_q8) * 40u * (uint32_t)f_q16) >> 8);   /* x 65536 */
    uint32_t root = isqrt(g2 << 8);                 /* x 2048 */
    int32_t gain = root ? (int32_t)(((uint32_t)Q15 * 2048u) / root) : Q15;
    if (gain > 8 * Q15) gain = 8 * Q15;
    int32_t mode = p->harmonics;
    for (uint32_t k = 0; k < BS; k++) {
        uint32_t prev = s->clock;
        s->clock += clock;
        if (s->clock < prev || clock >= 0x80000000u) s->sample = mi_noise();
        int32_t in = mul15(s->sample, gain), l, b, h;
        svf_run(&s->filter, in, &l, &b, &h);
        /* LP -> BP -> HP (stmlib's ProcessMultimodeLPtoHP) */
        int32_t y = mode < 16384 ? l + mul15(b - l, mode * 2) : b + mul15(h - b, (mode - 16384) * 2);
        out[k] = clampi(y, -2 * Q15, 2 * Q15);
    }
}

/* ------------------------------------------------------------------------------------------- KICK */
static inline int32_t diode(int32_t x)          /* Plaits' Diode, Q12: x >= 0 as is, else 0.7 (2x) / (1 + |2x|) */
{
    if (x >= 0) return x;
    x = -2 * x;
    if (x > 1 << 18) x = 1 << 18;
    return -(int32_t)((2867u * (uint32_t)x) / (uint32_t)(4096 + x));
}

static void eng_kick(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    kick_t *s = &st->kick;
    uint32_t f0 = inc_of(p->note);
    int32_t f0q = (int32_t)(f0 >> 16);          /* f x 65536 */
    int32_t attack_fm = clampi(p->harmonics * 4, 0, Q15);
    int32_t self_fm = clampi(p->harmonics * 4 - Q15, 0, Q15);
    int32_t tone = p->timbre, decay = p->morph;
    /* q = 1500 x 2^(decay x 80 / 12); the resonance 1 + q f */
    int32_t q16 = ratio_q16(mul15(decay, 80 * 256));                     /* Q16 */
    int32_t tone_f = clampi((int32_t)(((int64_t)f0q * 4 * ratio_q16(mul15(tone, 108 * 256))) >> 16), 0, 65535);
    int32_t tone_k = tone_f >> 1;               /* Q15 one-pole */
    int32_t leak = mul15(2621, tone + 8192);    /* 0.08 (tone + 0.25) */
    /* the pulse is computed in "volts" x 4096 */
    if (p->trigger) {
        s->pulse_left = VFS / 1000; s->fm_left = VFS * 6 / 1000;           /* 1 ms, 6 ms */
        s->pulse_height = (3 * Q15 + 7 * p->accent) >> 3;   /* 3 + 7 accent, x 4096 */
        s->lp_out = 0;
    }
    /* 0.001 / f0 (f0 at 48 kHz, as Plaits has it), Q16 */
    int32_t scale = PER48((int32_t)(((uint32_t)66u << 16) / (uint32_t)(f0q ? f0q : 1)));
    const int32_t q_scale = (int32_t)((uint32_t)VFS * 1500u / 48000u);    /* 1500, for Plaits' f at 48 kHz */
    for (uint32_t k = 0; k < BS; k++) {
        int32_t pulse;
        if (s->pulse_left) { s->pulse_left--; pulse = s->pulse_left ? s->pulse_height : s->pulse_height - 4096; s->pulse = pulse; }
        else { s->pulse = s->pulse * (1024 - 1024 * 5000 / VFS) / 1024; pulse = s->pulse; }   /* 1 - 1 / 0.2 ms */
        ONE_POLE(s->pulse_lp, pulse, (int32_t)(32768 * 10000 / VFS));                   /* 1 / 0.1 ms */
        pulse = diode((pulse - s->pulse_lp) + mul15(pulse, 1442));
        int32_t fm_pulse = 0;
        if (s->fm_left) { s->fm_left--; fm_pulse = 4096; s->retrig = s->fm_left ? 0 : -3277; }
        else s->retrig = s->retrig * (VFS / 20 - 1) / (VFS / 20);           /* 1 - 1 / 50 ms */
        ONE_POLE(s->fm_lp, fm_pulse, (int32_t)(32768 * 10000 / VFS));
        int32_t punch = 2867 + diode(clampi(s->lp_out * 10 - 4096, -(1 << 20), 1 << 20));   /* 0.7 + diode(10 lp - 1) */
        int32_t afm = mul15(s->fm_lp * 17 / 10, attack_fm);                               /* x 4096 */
        int32_t sfm = mul15(mul15(punch, 2621), self_fm);                                 /* punch x 0.08 */
        int32_t f = (int32_t)(((int64_t)f0q * (4096 + afm + sfm)) >> 12);
        f = clampi(f, 1, 26214);
        int32_t q_q8 = 256 + (int32_t)(((int64_t)q_scale * q16 >> 8) * f >> 16);
        svf_set(&s->res, f, svf_r(q_q8 > 0x7FFFFFF ? 0x7FFFFFF : q_q8));
        int32_t in = (int32_t)(((int64_t)(pulse - mul15(s->retrig, 6554)) * scale) >> 16);   /* x 4096 */
        int32_t l, b, h;
        svf_run(&s->res, in << 3, &l, &b, &h);  /* (x 32768 inside) */
        s->lp_out = l >> 3;
        ONE_POLE_FINE(s->tone_lp, mul15(pulse, leak) * 8 + b, tone_k);
        out[k] = s->tone_lp >> 8;
    }
}

/* ------------------------------------------------------------------------------------------- SNARE */
static const int16_t snare_modes[5] = {256, 512, 814, 1065, 1439};   /* 1, 2, 3.18, 4.16, 5.62 (x 256) */
static void eng_snare(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    snare_t *s = &st->snare;
    uint32_t f0 = inc_of(p->note);
    int32_t f0q = (int32_t)(f0 >> 16);
    int32_t decay = p->morph, tone = p->timbre, snappy = p->harmonics;
    int32_t decay_xt = mul15(decay, Q15 + mul15(decay, decay - Q15));
    int32_t q16 = ratio_q16(mul15(decay_xt, 84 * 256));
    /* noise envelope: 1 - 0.0017 x 2^(-decay (50 + 10 snappy) / 12) */
    int32_t nd = Q15 - (int32_t)(((int64_t)PER48(56) * ratio_q16(-mul15(decay, 50 * 256 + mul15(snappy, 10 * 256)))) >> 16);
    int32_t leak = mul15(mul15(snappy, 2 * Q15 - snappy), 3277);
    int32_t sn = clampi(mul15(snappy, 36045) - 1638, 0, Q15);
    if (p->trigger) { s->pulse_left = VFS / 1000; s->pulse_height = (3 * Q15 + 7 * p->accent) >> 3; s->noise_env = 2 << 20; }
    int32_t gain[5] = {0};
    if (tone < 21845) {
        int32_t t = tone * 3 / 2;
        gain[0] = 49152 + mul15(mul15(Q15 - t, Q15 - t), 147456);
        gain[1] = 2 * t + 4915;
    } else {
        int32_t t = (tone - 21845) * 3;
        gain[0] = 49152 - t / 2;
        gain[1] = 70451 - mul15(t, 22938);
        for (int32_t i = 2; i < 5; i++) { gain[i] = t; t = mul15(t, t); }
    }
    for (int32_t i = 0; i < 5; i++) {
        int32_t f = clampi((f0q * snare_modes[i]) >> 8, 1, 32702);
        int32_t q = 256 + (int32_t)((((int64_t)(VFS * 2000 / 48000) * q16 >> 8) * f >> 16) >> (i ? 2 : 0));
        svf_set(&s->res[i], f, svf_r(q));
    }
    int32_t fn = clampi(f0q * 16, 1, 32702);
    svf_set(&s->noise_f, fn, svf_r(256 + (int32_t)(((int64_t)fn * 384) >> 16)));
    for (uint32_t k = 0; k < BS; k++) {
        int32_t pulse;
        if (s->pulse_left) { s->pulse_left--; pulse = s->pulse_left ? s->pulse_height : s->pulse_height - 4096; s->pulse = pulse; }
        else { s->pulse = s->pulse * (1024 - 1024 * 10000 / VFS) / 1024; pulse = s->pulse; }   /* 0.1 ms */
        ONE_POLE(s->pulse_lp, pulse, VFS < 30000 ? 31170 : 24576);         /* 0.75 at 48 kHz */
        int32_t shell = 0;
        for (int32_t i = 0; i < 5; i++) {
            if (!gain[i]) continue;             /* (the upper modes only sound with TONE past 2/3) */
            int32_t ex = i == 0 ? (pulse - s->pulse_lp) + mul15(pulse, 197) : mul15(pulse, 852);   /* x 4096 */
            shell += mul15(gain[i], svf_bp(&s->res[i], PER48(ex) << 3) + (mul15(ex, leak) << 3));   /* (the pulse is half as long at 22 kHz) */
        }
        shell = soft_clip(shell);
        int32_t noise = mi_noise();
        if (noise < 0) noise = 0;
        s->noise_env = mul15(s->noise_env, nd);
        noise = mul15(noise, mul15(s->noise_env >> 5, sn)) * 2;
        noise = svf_bp(&s->noise_f, noise);
        out[k] = noise + mul15(shell, Q15 - sn);
    }
}

/* ------------------------------------------------------------------------------------------- HI-HAT */
static const int16_t hat_ratios[6] = {4096, 5341, 6005, 7320, 7913, 10388};   /* 1, 1.304, 1.466, 1.787, 1.932, 2.536 */
static void eng_hat(engine_state_t *st, const eparams_t *p, int32_t *out)
{
    hat_t *s = &st->hat;
    uint32_t f0 = inc_of(p->note);
    int32_t decay = p->morph, tone = p->timbre, noisy = mul15(p->harmonics, p->harmonics);
    int32_t env_decay = Q15 - (int32_t)(((int64_t)PER48(98) * ratio_q16(-mul15(decay, 84 * 256))) >> 16);   /* 1 - 0.003 x .. */
    if (p->trigger) s->env = mul15((49152 + (Q15 - decay) / 2), 9830 + mul15(22938, p->accent));
    uint32_t inc[6];
    for (int32_t i = 0; i < 6; i++) {
        uint64_t f = ((uint64_t)f0 * 2u * (uint32_t)hat_ratios[i]) >> 12;
        inc[i] = f > 0x7F000000u ? 0x7F000000u : (uint32_t)f;
    }
    int32_t cutoff = (int32_t)(((int64_t)(150 * 65536 / VFS) * ratio_q16(mul15(tone, 72 * 256))) >> 16);   /* 150 Hz x .. */
    cutoff = clampi(cutoff, 1, VFS > 32000 ? 16000 * 65536 / VFS : 31500);                  /* 16 kHz, or under Nyquist */
    svf_set(&s->colour, cutoff, svf_r(768 + mul15(tone, 768)));                             /* q 3 + 3 tone */
    svf_set(&s->hpf, cutoff, svf_r(128));
    uint32_t nf = (uint32_t)((((uint64_t)f0 >> 4) * (uint32_t)(16 * Q15 + 16 * (Q15 - noisy))) >> 11);
    if (nf > 0x7FFFFFFFu) nf = 0x7FFFFFFFu;
    for (uint32_t k = 0; k < BS; k++) {
        uint32_t n = 0;
        for (int32_t i = 0; i < 6; i++) { s->phase[i] += inc[i]; n += s->phase[i] >> 31; }
        int32_t x = (int32_t)n * 10813 - Q15;   /* 0.33 n - 1 */
        x = svf_bp(&s->colour, x);
        uint32_t prev = s->noise_clock;
        s->noise_clock += nf;
        if (s->noise_clock < prev) s->noise_sample = mi_noise() >> 1;
        x += mul15(noisy, s->noise_sample - x);
        s->env = mul15(s->env, env_decay);      /* (this hi-hat: one stage, as Plaits' first one) */
        /* SwingVCA: a bent, lopsided VCA */
        int32_t y = x > 0 ? x * 4 : x / 10;
        y = (y << 13) / ((Q15 + absi(y)) >> 2);
        y = mul15(y + 3277, s->env);
        out[k] = svf_hp(&s->hpf, y);
    }
}

/* ------------------------------------------------------------------------------------------- the voice */
typedef struct {
    /* the patch, written by the main loop */
    volatile uint8_t engine;
    volatile int32_t note, harmonics, timbre, morph, decay, colour, env_timbre, env_morph, level;
    volatile int32_t mod_harmonics, mod_timbre, mod_morph, mod_note, mod_level;   /* the LFO, from the audio side */
    volatile uint32_t triggers;                 /* +1 a note (the main loop); the audio side follows */
    volatile int32_t accent;
    /* state */
    uint32_t heard;
    uint8_t running;                            /* the engine the state is for */
    int32_t decay_env;                          /* Q30 */
    int32_t vactrol, lpg_gain, lpg_hf;          /* Q15 */
    uint8_t ramp_up, asleep;
    uint16_t quiet;                             /* blocks in a row that were silent */
    svf_t lpg;
    ramp_t gain_ramp;
    int32_t prev_note;
    volatile uint16_t peak;                     /* this block's loudest sample, for the screen */
    engine_state_t st;
} voice_t;

static void voice_init(voice_t *v)
{
    memset(&v->st, 0, sizeof v->st);
    v->running = v->engine;
    v->decay_env = 0;
    v->vactrol = 0;
}

/* One block of Plaits' LPG envelope: the vactrol's state (Q30, its coefficients Q20) -> its gain now (Q15).
 * sd: the short decay (Q20); hf: the colour. tl2: (1 - gain)^2, for the high-frequency bleed. */
static int32_t lpg_step(int32_t *vactrol, uint8_t *ramp_up, int32_t sd, int32_t decay, int32_t hf, int32_t note, int32_t *tl2)
{
    int32_t tail = (int32_t)(((int64_t)((20 * BS << 20) / VFS) * ratio_q16(-mul15(decay, 72 * 256) + mul15(hf, 12 * 256))) >> 16) - sd;
    if (tail < 0) tail = 0;
    if (*ramp_up) {
        uint32_t f = inc_of(note);
        if (f > 1u << 27) f = 1u << 27;
        *vactrol += (int32_t)(f * 8u);          /* f x BS x 2 a block */
        if (*vactrol >= 1 << 30) { *vactrol = 1 << 30; *ramp_up = 0; }
    }
    int32_t input = *ramp_up ? *vactrol : 0, err = input - *vactrol;
    int32_t vs = *vactrol >> 15, s2 = mul15(vs, vs), s4 = mul15(s2, s2);
    int32_t tl = Q15 - vs;
    *tl2 = mul15(tl, tl);
    int32_t coef = err > 0 ? 629146 : sd + (int32_t)(((int64_t)(Q15 - s4) * tail) >> 15);   /* 0.6, Q20 */
    *vactrol += (int32_t)(((int64_t)coef * err) >> 20);
    return *vactrol >> 15;
}

/* the short decay of DECAY (Q15): (200 BS / VFS) x 2^(-96 decay / 12), Q20 */
static int32_t plaits_short_decay(int32_t decay)
{
    return (int32_t)(((int64_t)((200 * BS << 20) / VFS) * ratio_q16(-mul15(decay, 96 * 256))) >> 16);
}

/* After 1/8 s of silence the voice sleeps until its next note, its engine reset: a sparse groove costs little. */
static void voice_doze(voice_t *v, uint32_t peak)
{
    if (peak > 3u) { v->quiet = 0; return; }
    if (++v->quiet < VFS / BS / 8) return;
    v->asleep = 1;
    memset(&v->st, 0, sizeof v->st);
    memset(&v->lpg, 0, sizeof v->lpg);
    v->vactrol = 0;
}

/* one block of BS samples, Q15, into out (overwritten) */
static void voice_render(voice_t *v, int32_t *out)
{
    uint8_t engine = v->engine < ENGINES ? v->engine : 0;
    if (engine != v->running) { memset(&v->st, 0, sizeof v->st); v->running = engine; v->vactrol = 0; }
    eparams_t p;
    p.trigger = 0;
    if (v->heard != v->triggers) {
        v->heard = v->triggers;
        p.trigger = 1;
        v->decay_env = 1 << 30;
        v->ramp_up = 1;
        v->asleep = 0;
        v->quiet = 0;
    }
    if (v->asleep) {                            /* silent since its last note faded: nothing to compute */
        memset(out, 0, BS * sizeof out[0]);
        v->peak = 0;
        return;
    }
    int32_t decay = v->decay;
    /* short_decay = (200 BS / FS) x 2^(-96 decay / 12), Q20; the envelope falls by twice that a block */
    int32_t sd = plaits_short_decay(decay);
    v->decay_env -= (int32_t)(((int64_t)v->decay_env * 2 * sd) >> 20);
    int32_t env = v->decay_env >> 15;           /* Q15 */
    int32_t note = v->note + v->mod_note;
    p.note = (note + (v->prev_note ? v->prev_note : note)) >> 1;
    v->prev_note = note;
    p.harmonics = clampi(v->harmonics + v->mod_harmonics, 0, Q15 - 1);
    p.timbre = clampi(v->timbre + v->mod_timbre + mul15(v->env_timbre, env), 0, Q15 - 1);
    p.morph = clampi(v->morph + v->mod_morph + mul15(v->env_morph, env), 0, Q15 - 1);
    p.accent = v->accent;
    switch (engine) {
    case ENG_VA: eng_va(&v->st, &p, out); break;
    case ENG_SHAPER: eng_shaper(&v->st, &p, out); break;
    case ENG_FM: eng_fm(&v->st, &p, out); break;
    case ENG_GRAIN: eng_grain(&v->st, &p, out); break;
    case ENG_ADDITIVE: eng_additive(&v->st, &p, out); break;
    case ENG_CHORDS: eng_chords(&v->st, &p, out); break;
    case ENG_SWARM: eng_swarm(&v->st, &p, out); break;
    case ENG_NOISE: eng_noise(&v->st, &p, out); break;
    case ENG_KICK: eng_kick(&v->st, &p, out); break;
    case ENG_SNARE: eng_snare(&v->st, &p, out); break;
    default: eng_hat(&v->st, &p, out); break;
    }
    int32_t level = clampi(v->level + v->mod_level, 0, Q15);
    int32_t g = mul15(engine_gain[engine], level);
    if (engine >= ENG_FIRST_DRUM) {             /* already enveloped */
        ramp_to(&v->gain_ramp, g);
        uint32_t pk = 0;
        for (uint32_t i = 0; i < BS; i++) {
            int32_t y = mul15(out[i], ramp_next(&v->gain_ramp));
            out[i] = y;
            uint32_t a = (uint32_t)absi(y);
            if (a > pk) pk = a;
        }
        v->peak = (uint16_t)(pk > 65535u ? 65535u : pk);
        voice_doze(v, pk);
        return;
    }
    /* the LPG, pinged (Plaits' LPGEnvelope::ProcessPing) */
    int32_t hf = v->colour, tl2;
    int32_t vs = lpg_step(&v->vactrol, &v->ramp_up, sd, decay, hf, p.note, &tl2);
    int32_t s2 = mul15(vs, vs), s4 = mul15(s2, s2);
    int32_t freq = 98 + mul15(9830, s4) + mul15(hf, 1311);                /* 0.003 + 0.3 s^4 + 0.04 hf, Q15 */
    int32_t bleed = mul15(mul15(tl2 + mul15(Q15 - tl2, hf), hf), hf);
    svf_set(&v->lpg, clampi(PER48(freq) * 2, 1, 32000), svf_r(102));      /* q 0.4 (Plaits' f is at 48 kHz) */
    ramp_to(&v->gain_ramp, mul15(vs, g));
    uint32_t pk = 0;
    for (uint32_t i = 0; i < BS; i++) {
        int32_t s = mul15(out[i], ramp_next(&v->gain_ramp));
        int32_t lp = svf_lp(&v->lpg, s);
        int32_t y = lp + mul15(s - lp, bleed);
        out[i] = y;
        uint32_t a = (uint32_t)absi(y);
        if (a > pk) pk = a;
    }
    v->peak = (uint16_t)(pk > 65535u ? 65535u : pk);
    if (!v->ramp_up && v->vactrol < (1 << 30) / 4096) voice_doze(v, pk);
    else v->quiet = 0;
}
