/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's little DSP kit: what Plaits and Rings take from stmlib (Emilie Gillet's library for the Mutable
 * Instruments modules), rewritten for a chip with no floating point.
 *
 * Conventions:
 *   audio      int32, 1.0 = 32768 (Q15); there is headroom above that
 *   parameter  int32, 0..32767 is 0.0..1.0 (Q15), the way Plaits' knobs go from 0 to 1
 *   pitch      int32, MIDI note x 256 (1/256 semitones)
 *   frequency  uint32 phase step, 2^32 = one cycle a sample; "f_q16" = f x 65536 (f = Hz / sample rate)
 *   filters    stmlib's state variable filter (Zavalishin's), coefficients Q24
 *
 * The voices and Rings run at VFS, half the FM-1's 44.1 kHz (VOICE_SHIFT 1): 22.05 kHz, the room the chip needs
 * for four Plaits voices, Rings and its reverb at once. The output is brought back to 44.1 kHz at the end. */
#pragma once
#include "knots_tables.h"

#ifndef VOICE_SHIFT
#define VOICE_SHIFT 1
#endif
#define VFS (44100 >> VOICE_SHIFT)              /* the voices' sample rate */
#define PER48(x) (((x) * (int32_t)(48000 * 256 / VFS)) >> 8)   /* a per-sample rate of Plaits/Rings (48 kHz) at VFS */
#define Q15 32768
#define BS 16u                                  /* the control block: parameters change every 16 samples */

static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t absi(int32_t v) { return v < 0 ? -v : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static inline int32_t mul15r(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b + 16384) >> 15); }   /* rounded */
static inline int32_t mul16(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 16); }
static inline int32_t mul24(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 24); }
static inline int32_t mix15(int32_t a, int32_t b, int32_t t) { return a + mul15(b - a, t); }   /* a..b, t Q15 */

static inline int32_t squash(int32_t x) { return mul15(mul15(x, x), 3 * Q15 - 2 * x); }   /* x^2 (3 - 2x) */

/* ------------------------------------------------------------------------------------------- random */
static uint32_t mi_rng = 0x21u;
static inline uint32_t mi_random(void) { mi_rng = mi_rng * 1664525u + 1013904223u; return mi_rng; }
static inline int32_t mi_noise(void) { return (int32_t)(mi_random() >> 16) - 32768; }   /* -1..1, Q15 */

/* ------------------------------------------------------------------------------------------- sine */
static inline int32_t sine(uint32_t phase)      /* Q15 */
{
    uint32_t i = phase >> 22;
    int32_t f = (int32_t)((phase >> 6) & 0xFFFFu), a = sine_q15[i], b = sine_q15[i + 1u];
    return a + (((b - a) * f) >> 16);
}

/* ------------------------------------------------------------------------------------------- pitch */
static uint32_t inc_of(int32_t p)               /* 1/256 semitones -> phase step at VFS (under Nyquist) */
{
    if (p < 0) p = 0;
    if (p > (131 - 12 * VOICE_SHIFT) * 256 - 1) p = (131 - 12 * VOICE_SHIFT) * 256 - 1;
    uint32_t n = (uint32_t)p >> 8, f = (uint32_t)p & 255u;
    uint32_t a = inc_c9[n % 12u] >> (10u - n / 12u);
    uint32_t m = n + 1u, b = inc_c9[m % 12u] >> (10u - m / 12u);
    return (a + (uint32_t)(((uint64_t)(b - a) * f) >> 8)) << VOICE_SHIFT;
}

static int32_t ratio_q16(int32_t semis)         /* 2^(semis/12), semis x 256 -> Q16 (-120 .. +120 semitones) */
{
    semis = clampi(semis, -120 * 256, 120 * 256);
    int32_t whole = semis >> 8, frac = semis & 255;
    int32_t octave = whole >= 0 ? whole / 12 : -((-whole + 11) / 12);
    int32_t k = whole - octave * 12;
    uint32_t r = semitone_q16[k];
    r += (uint32_t)(((uint64_t)r * cent_q16[frac]) >> 16);
    return (int32_t)(octave >= 0 ? r << octave : r >> -octave);
}

/* f x 65536 (0 .. 32767 = 0 .. 0.5) -> tan(pi f), Q24 */
static int32_t tan_q24(int32_t f_q16)
{
    f_q16 = clampi(f_q16, 1, 32112);            /* (0.49: as stmlib, never at Nyquist) */
    uint32_t i = (uint32_t)f_q16 >> 7, fr = (uint32_t)f_q16 & 127u;
    int32_t a = tan_q16[i], b = tan_q16[i + 1u];
    return (a + (int32_t)(((int64_t)(b - a) * fr) >> 7)) << 8;
}

/* ------------------------------------------------------------------------------------------- filters */
/* stmlib's Svf. r = 1 / resonance. Low-, band- and high-pass at once. */
typedef struct { int32_t g, rg, h, s1, s2; } svf_t;

static void svf_set(svf_t *s, int32_t f_q16, int32_t r_q24)
{
    int32_t g = tan_q24(f_q16);
    int64_t den = ((int64_t)1 << 24) + (((int64_t)r_q24 * g) >> 24) + (((int64_t)g * g) >> 24);
    uint32_t d12 = (uint32_t)(den >> 12);
    s->g = g;
    s->rg = r_q24 + g;
    s->h = (int32_t)((0xFFFFFFFFu / (d12 ? d12 : 1u)) << 4);
}

/* resonance as Q8 (q x 256) -> r Q24 */
static int32_t svf_r(int32_t q_q8) { return (int32_t)(0xFFFFFFFFu / (uint32_t)clampi(q_q8, 16, 0x7FFFFFFF)); }

/* The state is kept 8 bits finer than the audio (Q23), so that a quiet, slow, very resonant filter still
 * moves instead of freezing on its last bits (and leaving a DC offset). Outputs up to +-256 (48 dB over full
 * scale) fit. */
static inline void svf_run(svf_t *s, int32_t in, int32_t *lp, int32_t *bp, int32_t *hp)
{
    int32_t h = mul24((in << 8) - mul24(s->rg, s->s1) - s->s2, s->h);
    int32_t v = mul24(s->g, h), b = v + s->s1;
    s->s1 = b + v;
    int32_t v2 = mul24(s->g, b), l = v2 + s->s2;
    s->s2 = l + v2;
    *lp = l >> 8; *bp = b >> 8; *hp = h >> 8;
}
static inline int32_t svf_lp(svf_t *s, int32_t in) { int32_t l, b, h; svf_run(s, in, &l, &b, &h); return l; }
static inline int32_t svf_bp(svf_t *s, int32_t in) { int32_t l, b, h; svf_run(s, in, &l, &b, &h); return b; }
static inline int32_t svf_hp(svf_t *s, int32_t in) { int32_t l, b, h; svf_run(s, in, &l, &b, &h); return h; }

/* ONE_POLE(out, in, coefficient): out += (in - out) * k, k Q15 */
#define ONE_POLE(out, in, k) ((out) += mul15((in) - (out), (k)))
/* the same with its state 8 bits finer (state = value x 256): slow filters on quiet signals still settle */
#define ONE_POLE_FINE(state, in, k) ((state) += mul15(((in) << 8) - (state), (k)))

/* a parameter that glides from its last value to a new one over a block (stmlib's ParameterInterpolator) */
typedef struct { int32_t v, step; } ramp_t;
static inline void ramp_to(ramp_t *r, int32_t target) { r->step = (target - r->v) / (int32_t)BS; }
static inline int32_t ramp_next(ramp_t *r) { r->v += r->step; return r->v; }

/* ------------------------------------------------------------------------------------------- polyBLEP */
/* where in the sample the edge fell: a / b, Q15 (0 <= a < b) */
static inline int32_t frac15(uint32_t a, uint32_t b)
{
    while (b >= 65536u) { a >>= 1; b >>= 1; }
    return b ? (int32_t)((a << 15) / b) : 0;
}
static inline int32_t blep_this(int32_t t) { return (t * t) >> 16; }                              /* t^2 / 2 */
static inline int32_t blep_next(int32_t t) { t = Q15 - t; return -((t * t) >> 16); }               /* -(1-t)^2 / 2 */
static inline int32_t iblep_next(int32_t t)     /* stmlib's NextIntegratedBlepSample */
{
    int32_t t1 = t >> 1, t2 = (t1 * t1) >> 15, t4 = (t2 * t2) >> 15;
    return 6144 - t1 + t2 + (t2 >> 1) - t4;
}
static inline int32_t iblep_this(int32_t t) { return iblep_next(Q15 - t); }

/* stmlib's SoftClip: x (27 + x^2) / (27 + 9 x^2) inside +-3 */
static inline int32_t soft_clip(int32_t x)
{
    if (x >= 3 * Q15) return Q15;
    if (x <= -3 * Q15) return -Q15;
    int32_t x2 = mul15(x, x) >> 4;              /* (Q11, so the sums fit) */
    int32_t num = 27 * 2048 + x2, den = 27 * 2048 + 9 * x2;
    int32_t r = (num << 14) / den;              /* Q14 (no 64-bit division on the chip) */
    return (int32_t)(((int64_t)x * r) >> 14);
}
