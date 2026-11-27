/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's effect: Rings, by Emilie Gillet (Mutable Instruments, 2015, MIT license), ported to fixed point and
 * used the way Rings is used with something patched into its input: the tracks' SENDs excite a resonator,
 * tuned to the last note a synth track played. Then Rings' own reverb (rings/dsp/fx/reverb.h).
 *
 *   MODAL        a bank of tuned band-pass filters, one a partial (resonator.cc): STRUCTURE stretches the
 *                partials from harmonic to bell-like, BRIGHTNESS lets the high ones ring, DAMPING sets how
 *                long, POSITION where the "string" is struck (which partials are heard)
 *   SYMPATHETIC  eight strings tuned around the note (part.cc: ComputeSympatheticStringsNotes): STRUCTURE
 *                picks the intervals
 *   STRING       one string with dispersion (string.cc): STRUCTURE from a curved bridge to a stiff string
 *
 * Rings runs at half the sample rate (22.05 kHz) to leave room for the four Plaits voices: the FM-1 has no
 * floating point. 12 partials instead of Rings' 60; the strings' delay lines are interpolated linearly. */
#include "mi_dsp.h"

#define RFS 22050u
enum { RM_MODAL, RM_SYMPATHETIC, RM_STRING, RING_MODELS };
static const char *const ring_model_names[RING_MODELS] = {"MODAL", "SYMPATHETIC", "STRING"};
#define MODES 12
#define STRINGS 8
#define STRING_LEN 1024u                        /* (21.5 Hz at 22.05 kHz) */

typedef struct {
    int32_t *line;
    uint32_t w;
    int32_t x1, x2;                             /* the FIR damping filter's last two inputs */
    int32_t ap_x, ap_y;                         /* the dispersion all-pass */
    svf_t iir;
    int32_t delay_q8, comb_q8, damp, h0, h1, ap;
} rstring_t;

typedef struct {
    /* the patch, written by the main loop (Q15, note x 256) */
    volatile uint8_t model, light;              /* light: fewer partials and strings (the CPU safety net) */
    volatile int32_t structure, brightness, damping, position, note;
    /* state */
    svf_t exc;
    int32_t dc_x, dc_y;
    svf_t mode[MODES];
    int32_t amp[MODES];
    int32_t modes;
    uint32_t configured;                        /* what the filters were computed for */
    rstring_t str[STRINGS];
    int32_t peak;                               /* the limiter's follower, Q15 */
    uint16_t quiet;                             /* blocks with no input and almost no output: then it rests */
    volatile uint16_t level;                    /* for the screen */
    volatile int32_t shown_f[MODES];            /* the partials' frequencies (f x 65536) and levels, for the screen */
    volatile int32_t shown_a[MODES];
} rings_t;

#ifdef DINGHY_HOST
static int32_t string_mem[STRINGS][STRING_LEN];
#else
static int32_t string_mem[STRINGS][STRING_LEN] __attribute__((section(".pool")));   /* (32 bits: room above full scale) */
#endif

static void rings_init(rings_t *r)
{
    for (uint32_t i = 0; i < STRINGS; i++) { memset(&r->str[i], 0, sizeof r->str[i]); r->str[i].line = string_mem[i]; }
    memset(string_mem, 0, sizeof string_mem);
    r->configured = 0;
}

static inline uint32_t rinc(int32_t note) { return inc_of(note); }   /* the phase step at 22.05 kHz */

static int32_t lut257(const int32_t *t, int32_t x_q15)   /* t[0..256] at 0..1 */
{
    int32_t x = clampi(x_q15, 0, Q15 - 1) * 256, i = x >> 15, f = x & (Q15 - 1);
    return t[i] + (int32_t)(((int64_t)(t[i + 1] - t[i]) * f) >> 15);
}

/* ------------------------------------------------------------------------------------------- MODAL */
static void modal_configure(rings_t *r, int32_t f_q16)
{
    /* Resonator::ComputeFilters */
    int32_t stiffness = lut257(lut_stiffness_q16, r->structure);           /* Q16 */
    int32_t q = (int32_t)(500u * RFS / 48000u) * (lut257(lut_4_decades_q8, r->damping) >> 2);   /* Q6 (500 at 48 kHz) */
    int32_t att = Q15 - r->structure;
    att = mul15(att, att); att = mul15(att, att); att = mul15(att, att);
    int32_t bright = mul15(mul15(r->brightness, r->brightness), Q15 - mul15(6554, att));
    int32_t q_loss = mul15(mul15(bright, 2 * Q15 - bright), 27853) + 4915;   /* x (2 - x) 0.85 + 0.15 */
    int32_t q_loss_rate = mul15(mul15(r->structure, 2 * Q15 - r->structure), 3277);
    int32_t stretch = 65536, harmonic = f_q16, n = 0;
    /* position: which partials the strike excites (Rings' CosineOscillator over the partials) */
    uint32_t pos_inc = (uint32_t)r->position << 17, pos_ph = 0;
    for (int32_t i = 0; i < MODES; i++) {
        int32_t pf = (int32_t)(((int64_t)harmonic * stretch) >> 16);
        if (pf >= 32112 || pf <= 0) pf = 32112; else n = i + 1;
        int32_t res_q8 = 256 + (int32_t)(((int64_t)pf * q) >> 14);        /* 1 + f q (q Q6, f Q16 -> Q8) */
        svf_set(&r->mode[i], pf, svf_r(res_q8));
        r->amp[i] = (Q15 + sine(pos_ph + 0x40000000u)) >> 1;
        r->shown_f[i] = i < n ? pf : 0;
        r->shown_a[i] = r->amp[i];
        pos_ph += pos_inc;
        stretch += stiffness;
        stiffness = stiffness < 0 ? stiffness * 61 / 64 : stiffness * 63 / 64;   /* x 0.93, x 0.98 */
        q_loss += mul15(q_loss_rate, Q15 - q_loss);
        harmonic += f_q16;
        q = mul15(q, q_loss);
    }
    r->modes = n;
}

/* ------------------------------------------------------------------------------------------- strings */
static void string_configure(rstring_t *s, int32_t note, int32_t brightness, int32_t damping, int32_t position,
                             int32_t dispersion)
{
    uint32_t inc = rinc(note);
    if (inc < (1u << 18)) inc = 1u << 18;
    int32_t delay_q8 = (int32_t)(0xFFFFFFFFu / (inc >> 8));                 /* samples x 256 */
    delay_q8 = clampi(delay_q8, 4 * 256, (int32_t)(STRING_LEN - 4u) * 256);
    int32_t f_q16 = (int32_t)(inc >> 16);
    int32_t lf_damping = mul15(damping, 2 * Q15 - damping);
    /* rt60 = 0.07 x 2^(lf_damping x 8) seconds, in samples; the loss a round trip: 2^(-10 delay / rt60) */
    int32_t rt60 = (int32_t)(((int64_t)1544 * ratio_q16(mul15(lf_damping, 96 * 256))) >> 16);
    int32_t semis = -(30720 * (delay_q8 >> 8)) / (rt60 > 0 ? rt60 : 1);
    if (semis < -127 * 256) semis = -127 * 256;
    int32_t damp = ratio_q16(semis) >> 1;                                     /* Q15 */
    int32_t b = mul15(brightness, brightness);
    int32_t cutoff = 24 * 256 + mul15(mul15(damping, damping), 48 * 256) + mul15(mul15(brightness, brightness), 24 * 256);
    if (cutoff > 84 * 256) cutoff = 84 * 256;
    int32_t df = (int32_t)(((int64_t)f_q16 * ratio_q16(cutoff)) >> 16);
    if (damping >= 31130) {                     /* past 0.95: towards a string that never stops */
        int32_t inf = (damping - 31130) * 20;
        damp += mul15(inf, Q15 - damp);
        b += mul15(inf, Q15 - b);
        df += mul15(inf, 32700 - df);
        cutoff += mul15(inf, 128 * 256 - cutoff);
    }
    if (df > 32112) df = 32112;
    svf_set(&s->iir, df, svf_r(128));                                         /* q 0.5 */
    int32_t shift = lut257(lut_svf_shift_q16, cutoff / 2) >> 1;               /* (the table goes to 256 semitones) */
    int32_t d = (int32_t)(((int64_t)delay_q8 * (Q15 - shift)) >> 15) - 256;   /* the filters' own delay out */
    s->delay_q8 = clampi(d, 4 * 256, (int32_t)(STRING_LEN - 4u) * 256);
    int32_t cp = 16384 - mul15(32113, absi(position - 16384));               /* 0.5 - 0.98 |position - 0.5| */
    s->comb_q8 = clampi((int32_t)(((int64_t)delay_q8 * cp) >> 15), 256, (int32_t)(STRING_LEN - 4u) * 256);
    s->damp = damp;
    s->h0 = (Q15 + b) >> 1;
    s->h1 = (Q15 - b) >> 2;
    s->ap = dispersion;
}

static inline int32_t string_read(const rstring_t *s, int32_t d_q8)
{
    uint32_t pos = (s->w << 8) - (uint32_t)d_q8;
    uint32_t i = (pos >> 8) & (STRING_LEN - 1u), f = pos & 255u;
    int32_t a = s->line[i], b = s->line[(i + 1u) & (STRING_LEN - 1u)];   /* (b is the newer one) */
    return a + (int32_t)(((int64_t)(b - a) * (int32_t)f) >> 8);
}

static inline void string_run(rstring_t *s, int32_t in, int32_t *out, int32_t *aux, int comb)
{
    int32_t x = string_read(s, s->delay_q8);
    if (s->ap) {                                /* dispersion: a first-order all-pass in the loop */
        int32_t y = mul15r(s->ap, x - s->ap_y) + s->ap_x;
        s->ap_x = x; s->ap_y = y; x = y;
    }
    x += in;
    /* (rounded products: in a loop that runs for seconds, a bias of half a bit becomes a DC offset) */
    int32_t y = mul15r(s->damp, mul15r(s->h0, s->x1) + mul15r(s->h1, x + s->x2));
    s->x2 = s->x1; s->x1 = x;
    y = svf_lp(&s->iir, y);
    y = clampi(y, -(1 << 26), 1 << 26);
    s->line[s->w & (STRING_LEN - 1u)] = y;
    s->w++;
    *out += y;
    *aux += comb ? string_read(s, s->comb_q8) : y;   /* (the comb's pickup on the first two strings only) */
}

/* ------------------------------------------------------------------------------------------- notes */
/* Part::ComputeSympatheticStringsNotes, for one voice and eight strings (5 strings, 3 of them doubled, detuned) */
static void sympathetic_notes(int32_t note, int32_t structure, int32_t dest[STRINGS])
{
    const int32_t notes[9] = {note, note - 3072, note - 1797, note, note + 1797, note + 3072, note + 4869, note + 6144, note + 6144};
    static const int16_t detune[4] = {3, 3, 2, 4};   /* 0.013, 0.011, 0.007, 0.017 semitones */
    int32_t param = structure;
    for (int32_t i = 0; i < 5; i++) {
        int32_t n7 = i ? param * 7 : 3 * Q15;
        if (i) param += mul15(Q15 - param, 6554);
        int32_t ni = n7 >> 15, nf = squash(n7 & (Q15 - 1));
        if (ni > 7) { ni = 7; nf = Q15; }
        dest[i] = notes[ni] + mul15(notes[ni + 1] - notes[ni], nf);
        if (i < 3) dest[i + 5] = dest[i] + detune[i & 3];
    }
}

/* ------------------------------------------------------------------------------------------- the part */
/* in: n samples at 22.05 kHz (Q15); out/aux: Rings' two outputs (odd and even partials; string and its comb) */
static void rings_process(rings_t *r, const int32_t *in, int32_t *out, int32_t *aux, uint32_t n)
{
    uint8_t model = r->model < RING_MODELS ? r->model : 0;
    int32_t note = clampi(r->note, 24 * 256, 96 * 256);
    uint32_t want = (uint32_t)model * 0x9E3779B1u ^ (uint32_t)note * 31u ^ (uint32_t)r->structure * 131u ^
                    (uint32_t)r->brightness * 1031u ^ (uint32_t)r->damping * 8191u ^ (uint32_t)r->position * 65537u;
    int32_t f_q16 = (int32_t)(rinc(note) >> 16);
    if (want != r->configured) {
        r->configured = want;
        /* the excitation filter: brighter lets more of the input in (0.4 x 2^((c - 1) x 9 octaves) at 48 kHz) */
        int32_t c = mul15(r->brightness, 2 * Q15 - r->brightness);
        int32_t ef = (int32_t)(((int64_t)57066 * ratio_q16(mul15(c - Q15, 108 * 256))) >> 16);
        svf_set(&r->exc, clampi(ef, 30, 32000), svf_r(205));                     /* q 0.8 */
        if (model == RM_MODAL) {
            modal_configure(r, f_q16);
        } else {
            int32_t notes[STRINGS], count = model == RM_SYMPATHETIC ? STRINGS : 1;
            int32_t st = r->structure;
            int32_t disp = st < 7864 ? (st - 7864) * 4 : st > 8520 ? mul15(st - 8520, 44281) : 0;   /* 4.166, 1.35 */
            int32_t ap = model == RM_STRING ? -(20250 * (disp / 4)) / ((4915 + absi(disp)) / 4) : 0;   /* -0.618 d / (0.15 + |d|) */
            if (model == RM_SYMPATHETIC) sympathetic_notes(note, st, notes); else notes[0] = note;
            for (int32_t i = 0; i < count; i++) {
                int32_t damping = r->damping + i * (31130 - r->damping) / count;
                string_configure(&r->str[i], notes[i], r->brightness, damping, r->position, ap);
                r->shown_f[i] = (int32_t)(rinc(notes[i]) >> 16);
                r->shown_a[i] = Q15;
            }
            for (int32_t i = count; i < MODES; i++) r->shown_f[i] = 0;
        }
    }
    uint32_t any = 0;
    for (uint32_t k = 0; k < n; k++) any |= (uint32_t)(in[k] + 2 > 4 ? 1 : 0);
    if (any || r->peak > 6) r->quiet = 0;
    else if (r->quiet < 2000u) r->quiet++;
    if (r->quiet >= 2000u) {                    /* nothing in, nothing ringing for a while: rest */
        for (uint32_t k = 0; k < n; k++) out[k] = aux[k] = 0;
        r->level = 0;
        return;
    }
    int32_t gain_in = model == RM_SYMPATHETIC ? 8192 : Q15;                      /* 1 / sqrt(8 x 2) */
    uint32_t pk = 0;
    for (uint32_t k = 0; k < n; k++) {
        int32_t x = svf_lp(&r->exc, mul15(in[k], gain_in)), o = 0, a = 0;
        if (model == RM_MODAL) {
            x >>= 3;                                                             /* x 0.125 */
            int32_t modes = r->light && r->modes > 6 ? 6 : r->modes;
            for (int32_t i = 0; i < modes; i += 2) {
                o += mul15(r->amp[i], svf_bp(&r->mode[i], x));
                if (i + 1 < modes) a += mul15(r->amp[i + 1], svf_bp(&r->mode[i + 1], x));
            }
        } else {
            /* DC blocker, pole 1 - 1/512 (its state 8 bits finer, so that it settles all the way) */
            r->dc_y += ((x - r->dc_x) << 8) - r->dc_y / 512;
            r->dc_x = x;
            int32_t y = (r->dc_y + 128) >> 8;
            int32_t count = model == RM_SYMPATHETIC ? (r->light ? 4 : STRINGS) : 1;
            for (int32_t i = 0; i < count; i++) string_run(&r->str[i], y, &o, &a, i < 2);
            if (model == RM_SYMPATHETIC) { o >>= 1; a >>= 1; }
        }
        out[k] = o; aux[k] = a;
        uint32_t m = (uint32_t)(absi(o) > absi(a) ? absi(o) : absi(a));
        if (m > pk) pk = m;
    }
    /* Rings' limiter: follow the peak (fast up, slow down), keep it under full scale, soften the rest */
    int32_t pre = model == RM_SYMPATHETIC ? Q15 : 45875;                        /* model gains 1.0, 1.4 */
    int32_t peak = mul15((int32_t)(pk > 0x3FFFFFFFu ? 0x3FFFFFFF : pk), pre);
    if (peak > r->peak) r->peak += (peak - r->peak) * 3 / 4; else r->peak -= (r->peak - peak) >> 7;
    int32_t g = r->peak <= Q15 ? 26214 : (int32_t)(((uint32_t)26214 << 15) / (uint32_t)r->peak);   /* 0.8 / peak */
    g = mul15(g, pre);
    for (uint32_t k = 0; k < n; k++) {
        out[k] = soft_clip(mul15(out[k], g));
        aux[k] = soft_clip(mul15(aux[k], g));
    }
    r->level = (uint16_t)clampi(r->peak, 0, 65535);
}

/* ------------------------------------------------------------------------------------------- the reverb */
/* Rings' reverb (fx/reverb.h, after Griesinger and Dattorro): four all-passes diffuse the input, then a loop
 * of two delays and four more all-passes, damped by a low-pass, its two delays slowly modulated. 16-bit memory
 * as in Rings' FxEngine; the delays here are 0.55 of Rings' lengths, for the half sample rate. */
#define RV_AP1 82
#define RV_AP2 118
#define RV_AP3 175
#define RV_AP4 290
#define RV_DAP1A 1200
#define RV_DAP1B 1480
#define RV_DEL1 2476
#define RV_DAP2A 1389
#define RV_DAP2B 1208
#define RV_DEL2 3472
#define RV_TOTAL (RV_AP1 + RV_AP2 + RV_AP3 + RV_AP4 + RV_DAP1A + RV_DAP1B + RV_DEL1 + RV_DAP2A + RV_DAP2B + RV_DEL2)

typedef struct { uint32_t base, len; } rv_line_t;
typedef struct {
    rv_line_t ap1, ap2, ap3, ap4, dap1a, dap1b, del1, dap2a, dap2b, del2;
    uint32_t w;                                 /* the write position, counting down (as FxEngine) */
    int32_t lp1, lp2;
    uint32_t lfo1, lfo2;
    volatile int32_t amount, time, lp, diffusion, input_gain;   /* Q15 */
} reverb_t;

#ifdef DINGHY_HOST
static int16_t reverb_mem[16384];
#else
static int16_t reverb_mem[16384] __attribute__((section(".pool")));
#endif
#if RV_TOTAL > 16384
#error the reverb delays do not fit
#endif

static void reverb_init(reverb_t *v)
{
    uint32_t b = 0;
    rv_line_t *l[10] = {&v->ap1, &v->ap2, &v->ap3, &v->ap4, &v->dap1a, &v->dap1b, &v->del1, &v->dap2a, &v->dap2b, &v->del2};
    const uint32_t len[10] = {RV_AP1, RV_AP2, RV_AP3, RV_AP4, RV_DAP1A, RV_DAP1B, RV_DEL1, RV_DAP2A, RV_DAP2B, RV_DEL2};
    for (uint32_t i = 0; i < 10; i++) { l[i]->base = b; l[i]->len = len[i]; b += len[i] + 1u; }
    memset(reverb_mem, 0, sizeof reverb_mem);
    v->w = 0;
    v->lp1 = v->lp2 = 0;
    v->diffusion = 20480;                       /* 0.625 */
    v->lp = 22938;                              /* 0.7 */
    v->input_gain = 6554;                       /* 0.2 */
}

/* the sample written `delay` samples ago into line l (FxEngine: buffer[(w + base + delay) & mask]) */
static inline int32_t rv_read(const reverb_t *v, const rv_line_t *l, uint32_t delay)
{
    return reverb_mem[(v->w + l->base + delay) & 16383u];
}
static inline void rv_write(const reverb_t *v, const rv_line_t *l, int32_t x)
{
    reverb_mem[(v->w + l->base) & 16383u] = (int16_t)clampi(x, -32768, 32767);
}
static inline int32_t rv_read_frac(const reverb_t *v, const rv_line_t *l, int32_t delay_q8)
{
    uint32_t d = (uint32_t)delay_q8 >> 8, f = (uint32_t)delay_q8 & 255u;
    int32_t a = rv_read(v, l, d), b = rv_read(v, l, d + 1u);
    return a + (((b - a) * (int32_t)f) >> 8);
}

/* one all-pass stage of FxEngine: acc += tail x k; write acc; acc = acc x -k + tail */
#define RV_ALLPASS(line, k) do { int32_t t_ = rv_read(v, &v->line, v->line.len - 1u); acc += mul15(t_, (k)); \
        rv_write(v, &v->line, acc); acc = mul15(acc, -(k)) + t_; } while (0)

static void reverb_process(reverb_t *v, int32_t *left, int32_t *right, uint32_t n)
{
    const int32_t kap = v->diffusion, klp = v->lp, krt = v->time, amount = v->amount, gain = v->input_gain;
    v->lfo1 += 97391u * n;                      /* 0.5 Hz at 22.05 kHz (the modulation moves once a block) */
    v->lfo2 += 58434u * n;                      /* 0.3 Hz */
    const int32_t m1 = (2453 << 8) + (sine(v->lfo1) * 22 >> 7), m2 = (3444 << 8) + (sine(v->lfo2) * 27 >> 7);
    for (uint32_t i = 0; i < n; i++) {
        v->w--;
        int32_t acc = mul15(left[i] + right[i], gain);
        RV_ALLPASS(ap1, kap);
        RV_ALLPASS(ap2, kap);
        RV_ALLPASS(ap3, kap);
        RV_ALLPASS(ap4, kap);
        int32_t apout = acc;
        /* left: del2's end, modulated, damped, two all-passes, into del1 */
        acc = apout + mul15(rv_read_frac(v, &v->del2, m2), krt);
        v->lp1 += mul15(acc - v->lp1, klp); acc = v->lp1;
        RV_ALLPASS(dap1a, -kap);
        RV_ALLPASS(dap1b, kap);
        rv_write(v, &v->del1, acc);
        int32_t wet = acc * 2;
        left[i] += mul15(wet - left[i], amount);
        acc = apout + mul15(rv_read_frac(v, &v->del1, m1), krt);
        v->lp2 += mul15(acc - v->lp2, klp); acc = v->lp2;
        RV_ALLPASS(dap2a, kap);
        RV_ALLPASS(dap2b, -kap);
        rv_write(v, &v->del2, acc);
        wet = acc * 2;
        right[i] += mul15(wet - right[i], amount);
    }
}
