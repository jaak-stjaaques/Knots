/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS: a four-track groovebox for the M-Vave FM-1, tied from three Mutable Instruments modules by
 * Emilie Gillet. Nearly all of its sound is her code, ported to the FM-1's integer-only chip:
 *
 *   GRIDS (grids.h)    the rhythm: 25 grooves on a map; every track reads one part of it at its own FILL
 *   PLAITS (plaits.h)  the voices: each track is a Plaits voice, synth or drum, with its LPG and envelope
 *   RINGS (rings.h)    the effect: the tracks' SENDs ring a resonator tuned to the notes; then its reverb
 *
 *   KEYS -> NOTES ---------------------------.
 *   GRIDS map -> 4 tracks, each its own X, Y, CHAOS, LANE, FILL -> trigger -> PLAITS 1..4 -> MIX -> OUT
 *                                                                        `-> SEND -> RINGS -> REVERB --^
 *
 * The files: mi_dsp.h (the fixed-point kit: stmlib's filters and oscillators), plaits.h, grids.h, rings.h, this
 * file (the tracks, the clock, the kits, the pages and the panel). platform.c is Dinghy's plumbing. */
#define APP_NAME "KNOTS"
static void app_idle(void);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: the clock and MIDI keep going */
#define CV_MAX (240u * 150u)
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "plaits.h"
#include "grids.h"
#include "rings.h"

#define TRACKS 4u

/* ------------------------------------------------------------------------------------------- the kit
 * Everything a groove is, and what SAVE keeps: four tracks and the map, Rings and the tempo. Percentages are
 * 0..100 (the screen shows them so); the sound side turns them into Q15. */
enum { LFO_HARMONICS, LFO_TIMBRE, LFO_MORPH, LFO_PITCH, LFO_LEVEL, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"HARMONICS", "TIMBRE", "MORPH", "PITCH", "LEVEL"};
/* where a track reads Grids: its MAP X, MAP Y, CHAOS and FILL */
enum { GM_MAP_X, GM_MAP_Y, GM_CHAOS, GM_FILL, GM_KINDS };
/* LFO ARP, one for the whole kit: MAP X, MAP Y and CHAOS of every track, or one track's FILL */
enum { ALFO_MAP_X, ALFO_MAP_Y, ALFO_CHAOS, ALFO_FILL1, ALFO_TARGETS = ALFO_FILL1 + 4 };
static const char *const alfo_target_names[ALFO_TARGETS] = {"MAP X", "MAP Y", "CHAOS", "FILL 1", "FILL 2", "FILL 3", "FILL 4"};
enum { SH_SINE, SH_TRIANGLE, SH_RAMP_UP, SH_RAMP_DOWN, SH_SQUARE, SH_RANDOM, SH_DRIFT, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "RAMP UP", "RAMP DOWN", "SQUARE", "RANDOM", "DRIFT"};
static const uint16_t lfo_ticks[] = {6144, 3072, 1536, 768, 384, 192, 96, 48, 24};   /* 96 ticks a beat */
static const char *const lfo_rate_names[] = {"16 BARS", "8 BARS", "4 BARS", "2 BARS", "1 BAR", "1/2", "1/4", "1/8", "1/16"};
#define LFO_RATES (sizeof lfo_ticks / sizeof lfo_ticks[0])
enum { RATE_HALF, RATE_NORMAL, RATE_DOUBLE, RATES };
static const char *const rate_names[RATES] = {"HALF", "NORMAL", "DOUBLE"};
static const uint8_t rate_ticks[RATES] = {24, 12, 6};   /* a step (a Grids 32nd) at each rate */
#define STEPS 32u
#define REST 0u                                 /* a step with no note */
/* the part of Grids' groove each track follows: 1 kick, 2 snare, 3 hats, 4 kick */
static const uint8_t track_lane[4] = {LANE_BD, LANE_SD, LANE_HH, LANE_BD};
#include "scales.h"

/* A track: its voice, its LFO, how it reads Grids, and (a synth) its 32 steps: a note or a REST on each. Grids
 * says when; the step it falls on says what: a note plays, a rest stays silent. */
typedef struct {
    uint8_t engine, harmonics, timbre, morph;
    int8_t pitch;                               /* semitones: synths transpose their notes; drums tune */
    uint8_t decay, colour;
    int8_t env_timbre, env_morph;               /* -100 .. 100 */
    uint8_t lfo_rate, lfo_shape, lfo_depth, lfo_target;
    uint8_t fill, steps, rate;
    uint8_t level, send, muted;
    uint8_t map_x, map_y, chaos;                /* where on Grids' map this track reads its groove */
    uint8_t seq[STEPS];                         /* MIDI notes (REST: none), before the scale */
} track_t;

typedef struct {
    track_t t[TRACKS];
    uint8_t scale, root;                        /* for every synth track: the notes are moved onto this scale */
    uint8_t ring_model, structure, brightness, damping, position;
    uint8_t bpm, swing, reverb, rings_wet;
    uint8_t alfo_rate, alfo_shape, alfo_depth, alfo_target;   /* LFO ARP (global) */
} kit_t;


static kit_t kit;
static const uint8_t drum_base[3] = {36, 52, 70};   /* KICK C2, SNARE E3, HI-HAT A#4: Plaits' sweet spots */

/* ------------------------------------------------------------------------------------------- the sound */
static voice_t voices[TRACKS];
static rings_t rings;
static reverb_t reverb;
static volatile int32_t send_gain[TRACKS], rings_return, reverb_return;   /* Q15 */
static volatile uint8_t scope_track, light;
#define SCOPE_N 512u
static volatile int16_t scope[SCOPE_N];
static volatile uint32_t scope_w;
static int32_t dc_l, dc_r, dc_xl, dc_xr;

static int32_t output_level(int32_t s)          /* a soft ceiling (as LOOPHEADS and BUOY) */
{
    int32_t m = s < 0 ? -s : s;
    if (m > 20000) { int32_t e = m - 20000; m = 20000 + 12000 * e / (12000 + e); }
    return s < 0 ? -m : m;
}

/* Everything runs at 22.05 kHz, a block of BS samples at a time; then a 2x interpolator (a 4-point half-band:
 * -1 9 9 -1) brings it to the FM-1's 44.1 kHz. */
static int32_t hist[2][3];
static inline void upsample(int32_t *o, int32_t ch, int32_t x)   /* one sample in, two out (two samples late) */
{
    int32_t *h = hist[ch];
    o[0] += h[1];
    o[2] += (9 * (h[1] + h[2]) - (h[0] + x)) >> 4;
    h[0] = h[1]; h[1] = h[2]; h[2] = x;
}

__attribute__((noinline)) static void app_audio(int32_t *out, uint32_t frames)
{
#ifndef DINGHY_HOST
    uint32_t t0 = fm1_ticks();
#endif
    rings.light = light;
    for (uint32_t b = 0; b + 2u * BS <= frames; b += 2u * BS) {
        int32_t dry[BS], send[BS], v[BS], rl[BS], rr[BS], vl[BS], vr[BS];
        memset(dry, 0, sizeof dry);
        memset(send, 0, sizeof send);
        for (uint32_t t = 0; t < TRACKS; t++) {
            voice_render(&voices[t], v);
            int32_t g = send_gain[t];
            for (uint32_t i = 0; i < BS; i++) { dry[i] += v[i]; send[i] += mul15(v[i], g); }
            if (t == scope_track && voices[t].peak > 600u)   /* (the scope keeps the last time it was heard) */
                for (uint32_t i = 0; i < BS; i++) scope[scope_w++ % SCOPE_N] = (int16_t)clampi(v[i], -32767, 32767);
        }
        rings_process(&rings, send, rl, rr, BS);
        int32_t wet = rings_return, rev = reverb_return;
        for (uint32_t i = 0; i < BS; i++) {
            rl[i] = mul15(rl[i], wet); rr[i] = mul15(rr[i], wet);
            vl[i] = rl[i] + (send[i] >> 2); vr[i] = rr[i] + (send[i] >> 2);
        }
        reverb_process(&reverb, vl, vr, BS);
        int32_t *o = out + 2u * b;
        for (uint32_t i = 0; i < BS; i++, o += 4) {
            int32_t d = dry[i] >> 1;
            upsample(o, 0, d + rl[i] + mul15(vl[i], rev));
            upsample(o + 1, 1, d + rr[i] + mul15(vr[i], rev));
        }
    }
    for (uint32_t i = 0; i < 2u * frames; i += 2) {
        /* a DC blocker on the way out (the strings can keep a little) */
        int32_t xl = out[i], xr = out[i + 1];
        dc_l += ((xl - dc_xl) << 8) - dc_l / 2048; dc_xl = xl;
        dc_r += ((xr - dc_xr) << 8) - dc_r / 2048; dc_xr = xr;
        out[i] = output_level((dc_l + 128) >> 8);
        out[i + 1] = output_level((dc_r + 128) >> 8);
    }
#ifndef DINGHY_HOST
    /* A safety net: the sound has 5.8 ms a block. Past 4 ms, Rings gets lighter (6 partials, 4 strings) until it
     * has been calm for 2 s: a little less shimmer instead of crackles. */
    static uint16_t calm;
    uint32_t us = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
    if (us > 4000u) { light = 1; calm = 0; }
    else if (light && us < 2800u && ++calm > 350u) light = 0;
#endif
}

/* ------------------------------------------------------------------------------------------- small helpers */
static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}
static char *put_str(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static const char *const note_names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static char *put_note(char *p, int32_t n)       /* MIDI note -> "C3" */
{
    n = clampi(n, 0, 127);
    p = put_str(p, note_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi) { v += d; return v < lo ? lo : v > hi ? hi : v; }
static uint8_t pct(uint8_t v, int32_t d) { return (uint8_t)step_clamp(v, d * 2, 0, 100); }
static int32_t q15_of(int32_t percent) { return percent * 32767 / 100; }
static int is_drum(uint32_t t) { return kit.t[t].engine >= ENG_FIRST_DRUM; }

/* ------------------------------------------------------------------------------------------- the clock
 * 96 ticks a beat, from TEMPO or a MIDI clock (4 ticks a MIDI clock). A Grids step is a 32nd note: 12 ticks. */
static struct { uint32_t tick, acc, last_ms, ext_ticks, last_midi_clock; } clk;
static uint8_t playing, selected, octave_shift;
static int8_t octave = 0;
static uint32_t idle_ok, clk_n, clk_t0, external_bpm_value;
static int external_clock(void) { return fm1_ms - clk.last_midi_clock < 500u; }

static struct {
    uint32_t start, count;                      /* when the track started, steps played since */
    uint8_t step, perturb, last_note, midi_note;
    uint32_t flash;                             /* fm1_ms of the last hit, for the screen */
    uint8_t accent;
} trk[TRACKS];
static uint32_t rnd_state = 0x2545F491u;
static uint32_t rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 17; rnd_state ^= rnd_state << 5; return rnd_state; }
static uint8_t map255(uint8_t percent) { return (uint8_t)(percent * 255u / 100u); }

/* where a track reads Grids now: its knobs, moved by its LFO ARP (percent) */
static int8_t grid_mod[TRACKS][GM_KINDS];
static uint8_t grid_at(uint32_t t, uint32_t what)
{
    const track_t *k = &kit.t[t];
    int32_t v = what == GM_MAP_X ? k->map_x : what == GM_MAP_Y ? k->map_y : what == GM_CHAOS ? k->chaos : k->fill;
    return (uint8_t)clampi(v + grid_mod[t][what], 0, 100);
}

static uint8_t step_hit(uint32_t t, uint8_t step)   /* 0, 1 or 2 (accent), as this pass of Grids has it */
{
    return grids_hit(step, track_lane[t], map255(grid_at(t, GM_MAP_X)), map255(grid_at(t, GM_MAP_Y)),
                     map255(grid_at(t, GM_FILL)), trk[t].perturb);
}

static void midi_note_off(uint32_t t)
{
    if (trk[t].midi_note) { midi_send(0x80u | t, trk[t].midi_note, 0); trk[t].midi_note = 0; }
}

/* a hit: the pitch (1/256 semitones), the accent, and a trigger for Plaits (the pitch goes in first) */
static void trigger(uint32_t t, int32_t pitch, uint8_t accent)
{
    pitch = clampi(pitch, 12 * 256, 120 * 256);
    int32_t note = (pitch + 128) >> 8;
    voices[t].note = pitch;
    voices[t].accent = accent ? 32767 : 19661;
    voices[t].triggers++;
    if (!is_drum(t)) rings.note = pitch;        /* Rings follows the tune */
    trk[t].flash = fm1_ms;
    trk[t].accent = accent;
    trk[t].last_note = (uint8_t)note;
    midi_note_off(t);
    midi_send(0x90u | t, (uint32_t)note, accent ? 120u : 90u);   /* MIDI out: tracks 1..4 on channels 1..4 */
    trk[t].midi_note = (uint8_t)note;
}

static int32_t drum_pitch(uint32_t t) { const track_t *k = &kit.t[t]; return (drum_base[k->engine - ENG_FIRST_DRUM] + k->pitch) * 256; }
static int32_t synth_pitch(uint32_t t, uint8_t note) { return scale_pitch(note + kit.t[t].pitch, kit.scale, kit.root); }

static void step_fire(uint32_t t)
{
    track_t *k = &kit.t[t];
    uint8_t s = (uint8_t)(trk[t].count % (k->steps ? k->steps : 32u));
    if (s == 0) trk[t].perturb = grids_perturb(map255(grid_at(t, GM_CHAOS)), rnd());   /* CHAOS: new every pass */
    trk[t].step = s;
    uint8_t hit = step_hit(t, s);
    uint8_t note = k->seq[s];
    if (hit && !k->muted && (is_drum(t) || note != REST))   /* a rest under a hit: silence */
        trigger(t, is_drum(t) ? drum_pitch(t) : synth_pitch(t, note), hit == 2);
    else if (trk[t].midi_note && fm1_ms - trk[t].flash > 60u) midi_note_off(t);
}

static uint32_t step_time(uint32_t t, uint32_t count)   /* the tick of step `count`, with the swing */
{
    const track_t *k = &kit.t[t];
    uint32_t len = rate_ticks[k->rate < RATES ? k->rate : RATE_NORMAL];
    uint32_t at = trk[t].start + count * len;
    uint32_t s = count % (k->steps ? k->steps : 32u);
    if (s & 2u) at += (uint32_t)kit.swing * len * 2u / 300u;   /* the off-beat 16ths, up to 2/3 of a 32nd late */
    return at;
}

/* a track's rate changed (the knob, or a kit): carry on from now at the new rate, in time with the others */
static void track_rebase(uint32_t t)
{
    uint32_t len = rate_ticks[kit.t[t].rate < RATES ? kit.t[t].rate : RATE_NORMAL];
    uint32_t c = (clk.tick - trk[t].start) / len + 1u;
    trk[t].count = c;
    trk[t].start = clk.tick + 1u - c * len;
}

static void tracks_restart(uint32_t at)
{
    for (uint32_t t = 0; t < TRACKS; t++) { trk[t].start = at; trk[t].count = 0; }
}

static void clock_tick(void)
{
    clk.tick++;
    if (!playing) return;
    for (uint32_t t = 0; t < TRACKS; t++) {
        while ((int32_t)(clk.tick - step_time(t, trk[t].count)) >= 0) {
            step_fire(t);
            trk[t].count++;
        }
    }
}

static void transport(uint8_t on)
{
    if (on == playing) return;
    playing = on;
    if (on) { tracks_restart(clk.tick + 1u); }
    else for (uint32_t t = 0; t < TRACKS; t++) midi_note_off(t);
}

static void clock_service(void)
{
    uint32_t now = fm1_ms, elapsed = now - clk.last_ms;
    clk.last_ms = now;
    if (external_clock()) {
        while (clk.ext_ticks) { clk.ext_ticks--; clock_tick(); }
        return;
    }
    clk.ext_ticks = 0;
    if (elapsed > 100u) elapsed = 100u;         /* after a long pause (a save), do not rush */
    clk.acc += elapsed * kit.bpm * 96u;         /* in 1/60000 ticks */
    while (clk.acc >= 60000u) { clk.acc -= 60000u; clock_tick(); }
}

/* ------------------------------------------------------------------------------------------- the LFOs
 * One a track, synced to the clock (Tides' shapes, and two random ones after Marbles). Worked out in the main
 * loop, a thousand times a second, and handed to the voice as offsets. */
#define LFOS (2u * TRACKS)                      /* LFO l: track l % 4; l < 4 LFO EDIT (the voice), else LFO ARP (Grids) */
static int32_t lfo_rand[LFOS][2];
static uint32_t lfo_cycle[LFOS];
static int32_t lfo_value[LFOS];                 /* Q15, -1..1, for the screen */
static uint16_t lfo_phase_shown[LFOS];
static uint8_t lfo_arp;                         /* the LFO page shows LFO ARP (else LFO EDIT); LFO again switches */

static int32_t lfo_shape(uint32_t t, uint8_t shape, uint32_t ph16)   /* phase 0..65535 -> -32767..32767 */
{
    int32_t p = (int32_t)ph16;
    switch (shape) {
    case SH_SINE: return sine(ph16 << 16) ;
    case SH_TRIANGLE: return p < 32768 ? p * 2 - 32767 : 32767 - (p - 32768) * 2;
    case SH_RAMP_UP: return p - 32767;
    case SH_RAMP_DOWN: return 32767 - p;
    case SH_SQUARE: return p < 32768 ? 32767 : -32767;
    case SH_RANDOM: return lfo_rand[t][1];
    default: {                                  /* DRIFT: from the last random value to the next, smoothly */
        int32_t a = lfo_rand[t][0], b = lfo_rand[t][1], s = squash(p >> 1);
        return a + mul15(b - a, s);
    }
    }
}

/* one LFO's value now (-32767..32767), from the clock */
static int32_t lfo_run(uint32_t l, uint8_t rate, uint8_t shape)
{
    uint32_t period = lfo_ticks[rate < LFO_RATES ? rate : 4];
    uint32_t cycle = clk.tick / period, pos = clk.tick % period;
    if (cycle != lfo_cycle[l]) {
        lfo_cycle[l] = cycle;
        lfo_rand[l][0] = lfo_rand[l][1];
        lfo_rand[l][1] = (int32_t)(rnd() >> 16) - 32768;
    }
    uint32_t ph = (pos * 65536u + (clk.acc * 1118u >> 10)) / period;   /* (+ the part of a tick gone by) */
    if (ph > 65535u) ph = 65535u;
    int32_t v = lfo_shape(l, shape, ph);
    lfo_value[l] = v;
    lfo_phase_shown[l] = (uint16_t)ph;
    return v;
}

static void lfo_service(void)
{
    /* LFO ARP: up to +-50 % on every track's MAP X, MAP Y or CHAOS, or on one track's FILL */
    int32_t a = lfo_run(TRACKS, kit.alfo_rate, kit.alfo_shape) * kit.alfo_depth / 100 * 50 / 32767;
    memset(grid_mod, 0, sizeof grid_mod);
    for (uint32_t t = 0; t < TRACKS; t++)
        if (kit.alfo_target < ALFO_FILL1) grid_mod[t][kit.alfo_target] = (int8_t)a;
        else if (kit.alfo_target == ALFO_FILL1 + t) grid_mod[t][GM_FILL] = (int8_t)a;
    for (uint32_t t = 0; t < TRACKS; t++) {
        const track_t *k = &kit.t[t];
        int32_t v = lfo_run(t, k->lfo_rate, k->lfo_shape), amount = v * k->lfo_depth / 100;
        voice_t *x = &voices[t];
        x->mod_harmonics = k->lfo_target == LFO_HARMONICS ? amount : 0;
        x->mod_timbre = k->lfo_target == LFO_TIMBRE ? amount : 0;
        x->mod_morph = k->lfo_target == LFO_MORPH ? amount : 0;
        x->mod_note = k->lfo_target == LFO_PITCH ? amount * 12 * 256 / 32768 : 0;
        x->mod_level = k->lfo_target == LFO_LEVEL ? -mul15(q15_of(k->level), (k->lfo_depth * (32767 - v) / 200)) : 0;
    }
}

/* the kit's knobs -> the voices, Rings and the reverb */
static void apply_kit(void)
{
    for (uint32_t t = 0; t < TRACKS; t++) {
        const track_t *k = &kit.t[t];
        voice_t *v = &voices[t];
        v->engine = k->engine < ENGINES ? k->engine : 0;
        v->harmonics = q15_of(k->harmonics);
        v->timbre = q15_of(k->timbre);
        v->morph = q15_of(k->morph);
        v->decay = q15_of(k->decay);
        v->colour = q15_of(k->colour);
        v->env_timbre = q15_of(k->env_timbre);
        v->env_morph = q15_of(k->env_morph);
        v->level = k->muted ? 0 : q15_of(k->level);
        send_gain[t] = k->muted ? 0 : q15_of(k->send);
    }
    rings.model = kit.ring_model < RING_MODELS ? kit.ring_model : 0;
    rings.structure = q15_of(kit.structure);
    rings.brightness = q15_of(kit.brightness);
    rings.damping = q15_of(kit.damping);
    rings.position = q15_of(kit.position);
    rings_return = q15_of(kit.rings_wet);
    reverb_return = q15_of(kit.reverb);
    reverb.amount = 32767;                      /* (the reverb gives back only its tail; the mix is ours) */
    reverb.time = 16384 + q15_of(kit.reverb) * 2 / 5;   /* bigger room with more reverb: 0.5 .. 0.9 */
    reverb.input_gain = 6554;
}

/* ------------------------------------------------------------------------------------------- the kits
 * Eight to start from, named after knots, and eight USER slots that SAVE fills (kept in flash). */
#define FACTORY 8u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "FIGURE EIGHT", "REEF KNOT", "BOWLINE", "CLOVE HITCH", "MONKEY FIST", "SHEEPSHANK", "HALF HITCH", "GRANNY KNOT"
};
/* The factory kits. A synth track's 32 steps (0: a rest) were written from its melody onto the steps Grids plays at
 * the kit's place on the map, with a few more notes on steps it does not play there: move the map and they come
 * in. The drums follow their own part of Grids: track 1 the kick, 2 the snare, 3 the hats; track 4 the kick. */
typedef struct {
    uint8_t engine, harmonics, timbre, morph;
    int8_t pitch;
    uint8_t decay, colour;
    int8_t env_timbre, env_morph;
    uint8_t lfo_rate, lfo_shape, lfo_depth, lfo_target;
    uint8_t fill, steps, rate, level, send;
    uint8_t seq[STEPS];
} ftrack_t;
typedef struct {
    ftrack_t t[TRACKS];
    uint8_t scale, root, map_x, map_y, chaos;
    uint8_t ring_model, structure, brightness, damping, position;
    uint8_t bpm, swing, reverb, rings_wet;
} fkit_t;
/*  engine       H   T   M  pitch dec col  eT  eM  lfo: rate shape depth target  fill steps rate  lvl send  steps */
static const fkit_t factory[FACTORY] = {
    /* FIGURE EIGHT */
    {{
      {ENG_KICK, 45, 35, 45, 0, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 55, 32, RATE_NORMAL, 90, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_SNARE, 50, 55, 40, 0, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 45, 32, RATE_NORMAL, 70, 20,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_HAT, 40, 60, 25, 0, 50, 50, 0, 0, 3, SH_TRIANGLE, 30, LFO_MORPH, 60, 32, RATE_NORMAL, 55, 10,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_VA, 30, 40, 30, 0, 35, 60, 30, 0, 2, SH_SINE, 25, LFO_TIMBRE, 70, 32, RATE_NORMAL, 70, 40,
       {36, 0, 0, 0, 39, 0, 0, 0, 36, 0, 48, 0, 39, 0, 31, 0, 43, 0, 0, 0, 34, 0, 0, 0, 36, 0, 0, 0, 34, 0, 0, 0}}
     }, SC_MINOR, 0, 40, 50, 20, RM_MODAL, 40, 55, 60, 30, 112, 20, 25, 35},
    /* REEF KNOT */
    {{
      {ENG_KICK, 30, 25, 55, -2, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 50, 32, RATE_NORMAL, 90, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_CHORDS, 30, 20, 50, 0, 45, 40, 30, 0, 1, SH_TRIANGLE, 40, LFO_MORPH, 50, 32, RATE_NORMAL, 60, 50,
       {57, 0, 0, 0, 53, 0, 0, 0, 57, 0, 0, 0, 57, 0, 0, 0, 52, 0, 0, 0, 60, 0, 0, 0, 60, 0, 0, 0, 57, 0, 0, 0}},
      {ENG_HAT, 30, 50, 30, 0, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 55, 32, RATE_NORMAL, 50, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_FM, 55, 40, 60, 0, 20, 70, 60, 0, 6, SH_RANDOM, 40, LFO_HARMONICS, 70, 32, RATE_NORMAL, 50, 60,
       {65, 0, 0, 0, 76, 0, 0, 0, 67, 0, 69, 0, 72, 0, 0, 0, 72, 0, 0, 0, 69, 0, 0, 0, 76, 0, 0, 0, 72, 0, 0, 0}}
     }, SC_MAJOR, 5, 70, 30, 30, RM_SYMPATHETIC, 30, 60, 70, 40, 98, 10, 40, 40},
    /* BOWLINE */
    {{
      {ENG_KICK, 60, 40, 35, 0, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 60, 32, RATE_NORMAL, 90, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_SWARM, 40, 30, 50, 0, 80, 60, 0, 0, 0, SH_DRIFT, 50, LFO_HARMONICS, 30, 32, RATE_HALF, 45, 60,
       {62, 0, 0, 0, 64, 0, 0, 0, 57, 0, 0, 0, 60, 0, 60, 0, 57, 0, 0, 0, 62, 0, 0, 0, 64, 0, 0, 0, 64, 0, 0, 0}},
      {ENG_HAT, 50, 70, 20, 0, 50, 50, 0, 0, 5, SH_DRIFT, 40, LFO_TIMBRE, 70, 32, RATE_NORMAL, 50, 15,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_SHAPER, 20, 50, 30, 0, 30, 30, 40, 0, 3, SH_SINE, 30, LFO_TIMBRE, 75, 32, RATE_NORMAL, 75, 20,
       {33, 0, 0, 0, 33, 0, 45, 0, 40, 0, 0, 0, 40, 0, 0, 0, 36, 0, 0, 0, 31, 0, 33, 0, 33, 0, 0, 0, 36, 0, 40, 0}}
     }, SC_MINOR, 9, 20, 80, 35, RM_STRING, 50, 50, 60, 35, 122, 15, 30, 30},
    /* CLOVE HITCH */
    {{
      {ENG_FM, 20, 50, 40, 0, 30, 40, 50, 0, 4, SH_SINE, 20, LFO_TIMBRE, 65, 32, RATE_NORMAL, 80, 20,
       {36, 0, 0, 0, 34, 0, 0, 0, 36, 0, 31, 0, 34, 0, 0, 0, 36, 0, 0, 0, 41, 0, 0, 0, 36, 0, 0, 0, 36, 0, 0, 0}},
      {ENG_GRAIN, 55, 50, 40, 0, 35, 70, 40, 0, 2, SH_TRIANGLE, 40, LFO_TIMBRE, 55, 32, RATE_NORMAL, 55, 50,
       {62, 0, 0, 0, 63, 0, 0, 0, 67, 0, 0, 0, 63, 0, 0, 0, 60, 0, 0, 0, 65, 0, 0, 0, 62, 0, 60, 0, 67, 0, 0, 0}},
      {ENG_ADDITIVE, 30, 50, 60, 0, 25, 80, 40, 0, 6, SH_RANDOM, 30, LFO_TIMBRE, 55, 32, RATE_NORMAL, 45, 60,
       {79, 0, 0, 0, 72, 0, 74, 0, 75, 0, 0, 0, 79, 0, 0, 0, 72, 0, 0, 0, 70, 0, 69, 0, 72, 0, 0, 0, 79, 0, 0, 0}},
      {ENG_CHORDS, 40, 30, 40, 0, 70, 50, 20, 0, 0, SH_DRIFT, 40, LFO_MORPH, 30, 32, RATE_HALF, 50, 50,
       {48, 0, 0, 0, 43, 0, 0, 0, 41, 0, 0, 0, 46, 0, 0, 0, 41, 0, 0, 0, 46, 0, 0, 0, 48, 0, 0, 0, 43, 0, 0, 0}}
     }, SC_DORIAN, 0, 50, 50, 25, RM_MODAL, 25, 65, 70, 60, 100, 0, 45, 45},
    /* MONKEY FIST */
    {{
      {ENG_KICK, 50, 50, 40, 2, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 55, 32, RATE_NORMAL, 90, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_NOISE, 60, 70, 40, 0, 20, 60, 50, 0, 7, SH_RANDOM, 30, LFO_TIMBRE, 55, 32, RATE_NORMAL, 55, 40,
       {77, 0, 0, 0, 69, 0, 0, 0, 74, 0, 0, 0, 69, 0, 0, 0, 69, 0, 0, 0, 74, 0, 0, 0, 74, 0, 0, 0, 77, 0, 0, 0}},
      {ENG_HAT, 60, 40, 40, 0, 50, 50, 0, 0, 3, SH_SINE, 20, LFO_MORPH, 65, 32, RATE_DOUBLE, 45, 10,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_GRAIN, 70, 40, 60, 0, 40, 50, 50, 20, 2, SH_SINE, 35, LFO_HARMONICS, 55, 32, RATE_NORMAL, 65, 50,
       {38, 0, 0, 0, 38, 0, 0, 0, 41, 0, 0, 0, 33, 0, 0, 0, 33, 0, 0, 0, 43, 0, 0, 0, 36, 0, 0, 0, 38, 0, 0, 0}}
     }, SC_MINOR, 2, 85, 60, 40, RM_SYMPATHETIC, 55, 50, 65, 50, 105, 30, 25, 35},
    /* SHEEPSHANK */
    {{
      {ENG_KICK, 70, 30, 30, 0, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 45, 32, RATE_NORMAL, 95, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_FM, 75, 60, 30, 0, 10, 80, 70, 0, 7, SH_RANDOM, 50, LFO_HARMONICS, 45, 32, RATE_NORMAL, 50, 70,
       {72, 0, 0, 0, 72, 0, 0, 0, 72, 0, 0, 0, 72, 0, 0, 0, 72, 0, 0, 0, 72, 0, 0, 0, 73, 0, 0, 0, 67, 0, 0, 0}},
      {ENG_HAT, 20, 70, 35, 0, 50, 50, 0, 0, 5, SH_TRIANGLE, 30, LFO_TIMBRE, 55, 32, RATE_NORMAL, 50, 10,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_VA, 60, 70, 60, 0, 25, 40, 50, 0, 4, SH_SINE, 30, LFO_TIMBRE, 65, 16, RATE_NORMAL, 70, 20,
       {36, 0, 0, 0, 36, 0, 0, 0, 37, 0, 0, 0, 48, 0, 0, 0, 36, 0, 0, 0, 36, 0, 0, 0, 37, 0, 0, 0, 48, 0, 0, 0}}
     }, SC_PHRYGIAN, 0, 10, 20, 15, RM_MODAL, 80, 70, 50, 20, 128, 0, 20, 40},
    /* HALF HITCH */
    {{
      {ENG_CHORDS, 50, 20, 30, 0, 90, 40, 10, 0, 0, SH_DRIFT, 30, LFO_MORPH, 35, 32, RATE_HALF, 55, 70,
       {48, 0, 0, 0, 40, 0, 0, 0, 45, 0, 0, 0, 43, 0, 0, 0, 45, 0, 0, 0, 43, 0, 0, 0, 48, 0, 0, 0, 40, 0, 0, 0}},
      {ENG_SWARM, 30, 25, 40, 0, 95, 50, 0, 0, 0, SH_DRIFT, 50, LFO_HARMONICS, 35, 32, RATE_HALF, 40, 70,
       {60, 0, 0, 0, 67, 0, 0, 0, 64, 0, 0, 0, 62, 0, 0, 0, 64, 0, 0, 0, 60, 0, 0, 0, 62, 0, 0, 0, 67, 0, 0, 0}},
      {ENG_ADDITIVE, 50, 40, 70, 0, 60, 70, 30, 0, 1, SH_SINE, 50, LFO_TIMBRE, 40, 32, RATE_NORMAL, 45, 70,
       {79, 0, 0, 0, 76, 0, 0, 0, 74, 0, 0, 0, 72, 0, 0, 0, 72, 0, 0, 0, 69, 0, 0, 0, 67, 0, 0, 0, 79, 0, 0, 0}},
      {ENG_NOISE, 30, 10, 60, 0, 80, 50, 0, 0, 1, SH_DRIFT, 40, LFO_TIMBRE, 30, 32, RATE_HALF, 35, 60,
       {84, 0, 0, 0, 79, 0, 0, 0, 84, 0, 0, 0, 79, 0, 0, 0, 79, 0, 0, 0, 84, 0, 0, 0, 79, 0, 0, 0, 84, 0, 0, 0}}
     }, SC_MAJOR_PENT, 0, 30, 30, 50, RM_STRING, 70, 45, 75, 50, 80, 0, 65, 55},
    /* GRANNY KNOT */
    {{
      {ENG_KICK, 40, 45, 50, -1, 50, 50, 0, 0, 4, SH_SINE, 0, LFO_TIMBRE, 60, 32, RATE_NORMAL, 90, 0,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_SNARE, 70, 40, 30, 3, 50, 50, 0, 0, 6, SH_RANDOM, 40, LFO_TIMBRE, 55, 32, RATE_NORMAL, 65, 25,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_HAT, 50, 55, 30, 0, 50, 50, 0, 0, 5, SH_DRIFT, 50, LFO_MORPH, 70, 32, RATE_NORMAL, 50, 15,
       {48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48}},
      {ENG_SHAPER, 60, 30, 70, 0, 25, 60, 60, 0, 3, SH_SINE, 40, LFO_TIMBRE, 60, 24, RATE_NORMAL, 60, 40,
       {50, 0, 0, 0, 60, 0, 0, 0, 52, 0, 0, 0, 57, 0, 0, 0, 53, 0, 57, 0, 53, 0, 60, 0, 50, 0, 0, 0, 60, 0, 0, 0}}
     }, SC_DORIAN, 2, 60, 75, 70, RM_MODAL, 60, 40, 55, 70, 94, 45, 30, 35},
};
static struct { uint32_t magic; kit_t user[USERS]; } store;
#define KIT_MAGIC 0x4B4E5435u                   /* "KNT5": one LFO ARP */
#define KIT_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_num(put_str(b, "USER "), p - FACTORY + 1, 0);
}

/* a kit read from flash is checked value by value: a damaged slot can never point past the end of a table */
static int kit_ok(const kit_t *k)
{
    for (uint32_t t = 0; t < TRACKS; t++) {
        const track_t *x = &k->t[t];
        if (x->engine >= ENGINES || x->harmonics > 100 || x->timbre > 100 || x->morph > 100 || x->pitch < -36 ||
            x->pitch > 36 || x->decay > 100 || x->colour > 100 || x->env_timbre < -100 || x->env_timbre > 100 ||
            x->env_morph < -100 || x->env_morph > 100 || x->lfo_rate >= LFO_RATES || x->lfo_shape >= LFO_SHAPES ||
            x->lfo_depth > 100 || x->lfo_target >= LFO_TARGETS || x->fill > 100 || x->steps < 1 ||
            x->steps > STEPS || x->rate >= RATES || x->level > 100 || x->send > 100 ||
            x->muted > 1 || x->map_x > 100 || x->map_y > 100 || x->chaos > 100) return 0;
        for (uint32_t i = 0; i < STEPS; i++) if (x->seq[i] > 127) return 0;
    }
    return k->scale < SCALE_COUNT && k->root < 12 && k->ring_model < RING_MODELS &&
           k->structure <= 100 && k->brightness <= 100 && k->damping <= 100 && k->position <= 100 &&
           k->bpm >= 40 && k->bpm <= 240 && k->swing <= 100 && k->reverb <= 100 && k->rings_wet <= 100 &&
           k->alfo_rate < LFO_RATES && k->alfo_shape < LFO_SHAPES && k->alfo_depth <= 100 && k->alfo_target < ALFO_TARGETS;
}

/* a factory kit, unfolded: every track at the kit's place on the map */
static void factory_kit(uint8_t p, kit_t *k)
{
    const fkit_t *f = &factory[p];
    memset(k, 0, sizeof *k);
    for (uint32_t t = 0; t < TRACKS; t++) {
        const ftrack_t *a = &f->t[t];
        track_t *b = &k->t[t];
        b->engine = a->engine; b->harmonics = a->harmonics; b->timbre = a->timbre; b->morph = a->morph;
        b->pitch = a->pitch; b->decay = a->decay; b->colour = a->colour;
        b->env_timbre = a->env_timbre; b->env_morph = a->env_morph;
        b->lfo_rate = a->lfo_rate; b->lfo_shape = a->lfo_shape; b->lfo_depth = a->lfo_depth; b->lfo_target = a->lfo_target;
        b->fill = a->fill; b->steps = a->steps; b->rate = a->rate;
        b->level = a->level; b->send = a->send;
        b->map_x = f->map_x; b->map_y = f->map_y; b->chaos = f->chaos;
        memcpy(b->seq, a->seq, STEPS);          /* (a drum: C3s, should it become a synth) */
    }
    k->scale = f->scale; k->root = f->root;
    k->ring_model = f->ring_model; k->structure = f->structure; k->brightness = f->brightness;
    k->damping = f->damping; k->position = f->position;
    k->bpm = f->bpm; k->swing = f->swing; k->reverb = f->reverb; k->rings_wet = f->rings_wet;
    k->alfo_rate = 3; k->alfo_shape = SH_TRIANGLE; k->alfo_depth = 0; k->alfo_target = ALFO_MAP_X;   /* (LFO ARP: off) */
}

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    if (p < FACTORY) factory_kit(p, &kit);
    else kit = store.user[p - FACTORY];
    if (!kit_ok(&kit)) factory_kit(p < FACTORY ? p : p - FACTORY, &kit);
    if (p >= FACTORY) last_user = p;
    for (uint32_t t = 0; t < TRACKS; t++) if (playing) track_rebase(t);
    apply_kit();
}

static void presets_init(void)
{
    if (blob_load(KIT_BLOB, &store, sizeof store) < 0 || store.magic != KIT_MAGIC) {
        store.magic = KIT_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_kit((uint8_t)i, &store.user[i]);
    }
    for (uint32_t i = 0; i < USERS; i++) if (!kit_ok(&store.user[i])) factory_kit((uint8_t)i, &store.user[i]);
}

/* ------------------------------------------------------------------------------------------- keys and MIDI in
 * The keys play the selected track (a synth: on its scale; a drum: tuned around C4). With REC on, on a synth
 * track, each key writes the next step, and SEQ writes a rest; it ends after the last step. */
static uint8_t rec, rec_pos;

static void rec_write(uint8_t value)
{
    track_t *k = &kit.t[selected];
    if (rec_pos < k->steps) k->seq[rec_pos++] = value;
    if (rec_pos >= k->steps) rec = 2;           /* (the main loop ends it, with a message) */
}

static void note_press(uint8_t note)
{
    uint32_t t = selected;
    if (is_drum(t)) { trigger(t, drum_pitch(t) + ((int32_t)note - 60) * 256, 1); return; }
    if (rec == 1) rec_write(note);
    trigger(t, synth_pitch(t, note), 1);
}

static void note_lift(void) { }

static void midi_in(void)
{
    uint8_t st, d1, d2;
    while (midi_get(&st, &d1, &d2) != 0) {
        uint32_t ty = st & 0xF0u;
        if (st == 0xF8u) {                      /* clock: 24 a beat */
            clk.last_midi_clock = fm1_ms;
            clk.ext_ticks += 4u;
            if (clk_n % 24u == 0u) {
                if (clk_n) { uint32_t ms = fm1_ms - clk_t0; external_bpm_value = ms ? (60000u + ms / 2u) / ms : 0; }
                clk_t0 = fm1_ms;
            }
            clk_n++;
            continue;
        }
        if (st == 0xFAu) { clk_n = 0; transport(0); transport(1); continue; }
        if (st == 0xFCu) { transport(0); continue; }
        if (st == 0xFBu) { transport(1); continue; }
        if (ty == 0x90u && d2) note_press(d1 & 127u);
        else if (ty == 0x80u || ty == 0x90u) note_lift();
    }
}

static void app_idle(void)
{
    if (!idle_ok) return;
    midi_in();
    clock_service();
}

/* ------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, Endless Memory and BUOY: IBM Plex Mono, the title and the battery on top, then the CHAIN
 * (GRIDS -> PLAITS -> RINGS, the part this page changes lit), a picture, the four knobs numbered underneath,
 * a hint at the bottom. Three colours carry the idea, one for each of Emilie Gillet's modules: amber is
 * GRIDS (the rhythm), coral is PLAITS (the voices), teal is RINGS (the resonance). */
#include "ui_font.h"
#include "knots_boot_logo.h"

#define C_BG RGB(10, 16, 22)
#define C_GRIDS RGB(239, 159, 39)
#define C_GRIDS_DIM RGB(112, 78, 30)
#define C_PLAITS RGB(240, 110, 90)
#define C_PLAITS_DIM RGB(110, 54, 48)
#define C_RINGS RGB(93, 202, 165)
#define C_RINGS_DIM RGB(42, 96, 80)
#define C_KEY RGB(236, 232, 222)
#define C_OFF RGB(140, 152, 160)
#define C_RULE RGB(44, 58, 68)
#define C_GRAPH RGB(22, 33, 42)
#define C_REC RGB(255, 96, 96)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define CHAIN_Y 46u
#define PIC_Y 68u
#define PIC_H 60u
#define ROW_Y 134u
#define ROW_H 19u
#define BOOT_LOGO_MS 2600u                      /* (long enough to read whose code this is) */

enum { P_HOME, P_ARP, P_SEQ, P_EDIT, P_ENV, P_LFO, P_FX, P_GLO };
enum { FOCUS_NONE, FOCUS_GRIDS, FOCUS_PLAITS, FOCUS_RINGS };

static uint8_t page_focus(uint8_t page)
{
    switch (page) {
    case P_ARP: case P_SEQ: return FOCUS_GRIDS;
    case P_LFO: return lfo_arp ? FOCUS_GRIDS : FOCUS_PLAITS;
    case P_EDIT: case P_ENV: return FOCUS_PLAITS;
    case P_FX: return FOCUS_RINGS;
    default: return FOCUS_NONE;
    }
}
static uint16_t focus_colour(uint8_t f) { return f == FOCUS_GRIDS ? C_GRIDS : f == FOCUS_PLAITS ? C_PLAITS : f == FOCUS_RINGS ? C_RINGS : C_KEY; }

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        cv_text(x, 0, &UI_BODY, label, C_KEY, C_BG);
        cv_text((int32_t)UI_WIDTH - text_w(&UI_BODY, value), 0, &UI_BODY, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_RINGS);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

/* the boot screen: the knot, and whose code this is (assets/knots-boot.png) */
static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) { remaining = boot_logo_runs[run++]; color = swap16(boot_logo_runs[run++]); }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 210, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt_pct(char *b, int32_t v) { put_str(put_num(b, v, 0), "%"); }
static void fmt_spct(char *b, int32_t v) { put_str(put_num(b, v, 1), "%"); }

/* --- the CHAIN: GRIDS -> PLAITS -> RINGS, on every page; the part this page changes is lit and underlined */
static void draw_chain(uint8_t focus)
{
    static const char *const words[3] = {"GRIDS", "PLAITS", "RINGS"};
    static const uint8_t f[3] = {FOCUS_GRIDS, FOCUS_PLAITS, FOCUS_RINGS};
    const uint16_t lit[3] = {C_GRIDS, C_PLAITS, C_RINGS}, dim[3] = {C_GRIDS_DIM, C_PLAITS_DIM, C_RINGS_DIM};
    int32_t w = 0, arrow = 26;
    for (uint32_t i = 0; i < 3; i++) w += text_w(&UI_SMALL, words[i]);
    w += 2 * arrow;
    cv_begin(UI_WIDTH, 18, C_BG);
    int32_t x = ((int32_t)UI_WIDTH - w) / 2;
    for (uint32_t i = 0; i < 3; i++) {
        uint16_t c = focus == FOCUS_NONE ? lit[i] : focus == f[i] ? lit[i] : dim[i];
        int32_t x1 = cv_text(x, 0, &UI_SMALL, words[i], c, C_BG);
        if (focus == f[i]) cv_rect(x, 15, x1 - x, 2, lit[i]);
        x = x1;
        if (i < 2) {
            cv_line(x + 5, 7, x + arrow - 6, 7, C_OFF);
            cv_line(x + arrow - 9, 4, x + arrow - 6, 7, C_OFF);
            cv_line(x + arrow - 9, 10, x + arrow - 6, 7, C_OFF);
            x += arrow;
        }
    }
    cv_blit(UI_LEFT, CHAIN_Y);
}

/* --- HOME: the groove. Four tracks, their 32 steps as Grids plays them this pass; the playhead */
static void draw_groove(uint32_t now)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    for (uint32_t t = 0; t < TRACKS; t++) {
        const track_t *k = &kit.t[t];
        int32_t y = (int32_t)t * 15;
        char d[2] = {(char)('1' + t), 0};
        uint16_t lc = k->muted ? C_RULE : t == selected ? C_GRIDS : C_OFF;
        cv_text(0, y, &UI_SMALL, d, lc, C_BG);
        if (now - trk[t].flash < 90u && !k->muted) cv_rect(10, y + 4, 3, 6, is_drum(t) ? C_KEY : C_PLAITS);
        for (uint32_t s = 0; s < 32u; s++) {
            int32_t x = 17 + (int32_t)s * 6;
            if (s >= k->steps) { cv_rect(x + 1, y + 12, 3, 1, C_GRAPH); continue; }
            uint8_t hit = step_hit(t, (uint8_t)s), here = playing && trk[t].step == s;
            uint16_t c = k->muted ? C_RULE : hit == 2 ? C_GRIDS : hit ? (t == selected ? C_KEY : C_OFF) : C_GRAPH;
            if (here) cv_rect(x - 1, y, 7, 14, C_RULE);
            if (hit) cv_rect(x, hit == 2 ? y + 1 : y + 5, 5, hit == 2 ? 12 : 8, here && !k->muted ? C_KEY : c);
            else cv_rect(x + 1, y + 11, 3, 2, here ? C_OFF : c);
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_home_rows(void)
{
    char v[12], l[16];
    for (uint32_t t = 0; t < TRACKS; t++) {
        const track_t *k = &kit.t[t];
        put_str(l, engine_names[k->engine]);
        if (k->muted) put_str(v, "MUTED"); else fmt_pct(v, k->level);
        ui_row(t, l, v, k->muted ? C_OFF : t == selected ? C_GRIDS : C_KEY);
    }
}

/* --- EDIT: the selected voice, as it sounds (a scope that waits for a rising zero crossing) */
static void draw_scope(void)
{
    static int16_t s[SCOPE_N];
    uint32_t w = scope_w;
    for (uint32_t i = 0; i < SCOPE_N; i++) s[i] = scope[(w + i) % SCOPE_N];
    uint32_t start = 0;
    for (uint32_t i = 1; i + UI_WIDTH < SCOPE_N; i++) if (s[i - 1] < 0 && s[i] >= 0) { start = i; break; }
    int32_t peak = 4000;
    for (uint32_t i = 0; i < SCOPE_N; i++) peak = absi(s[i]) > peak ? absi(s[i]) : peak;
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    cv_rect(0, PIC_H / 2, UI_WIDTH, 1, C_GRAPH);
    int32_t py = 0;
    for (uint32_t x = 0; x < UI_WIDTH && start + x < SCOPE_N; x++) {
        int32_t y = (int32_t)PIC_H / 2 - s[start + x] * 27 / peak;
        if (x) cv_line((int32_t)x - 1, py, (int32_t)x, y, C_PLAITS);
        py = y;
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_edit_rows(void)
{
    const track_t *k = &kit.t[selected];
    char v[16];
    for (uint32_t i = 0; i < 3; i++) {
        uint8_t x = i == 0 ? k->harmonics : i == 1 ? k->timbre : k->morph;
        if (k->engine == ENG_CHORDS && i == 0) put_str(v, chord_names[x * 11 / 101]);
        else fmt_pct(v, x);
        ui_row(i, engine_knobs[k->engine][i], v, C_PLAITS);
    }
    if (is_drum(selected)) put_note(v, drum_base[k->engine - ENG_FIRST_DRUM] + k->pitch);
    else put_str(put_num(v, k->pitch, 1), " ST");
    ui_row(3, is_drum(selected) ? "TUNE" : "TRANSPOSE", v, C_PLAITS);
}

/* --- ENV: the note's level over 0.9 s, as Plaits' LPG opens and closes (filled: how open it lets the tone) */
static void draw_env_pic(void)
{
    const track_t *k = &kit.t[selected];
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t decay = q15_of(k->decay), colour = q15_of(k->colour), sd = plaits_short_decay(decay), vac = 0, tl2, py = PIC_H - 4;
    uint8_t ramp = 1;
    if (is_drum(selected)) sd = plaits_short_decay(q15_of(k->morph));   /* (a drum: its own DECAY, roughly) */
    for (int32_t x = 0; x < (int32_t)UI_WIDTH; x++) {
        int32_t g = 0;
        for (uint32_t b = 0; b < 6u; b++) g = lpg_step(&vac, &ramp, sd, decay, colour, 48 * 256, &tl2);
        int32_t y = (int32_t)PIC_H - 4 - g * (PIC_H - 8) / 32767;
        if (y < (int32_t)PIC_H - 4) cv_rect(x, y, 1, PIC_H - 4 - y, mul15(g, colour) > 3000 ? C_PLAITS_DIM : C_GRAPH);
        if (x) cv_line(x - 1, py, x, y, C_PLAITS);
        py = y;
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_env_rows(void)
{
    const track_t *k = &kit.t[selected];
    char v[12];
    fmt_pct(v, k->decay); ui_row(0, "DECAY", v, C_PLAITS);
    fmt_pct(v, k->colour); ui_row(1, k->colour < 50 ? "LPG: VCA" : "LPG: FILTER", v, C_PLAITS);
    fmt_spct(v, k->env_timbre); ui_row(2, "ENV > TIMBRE", v, C_PLAITS);
    fmt_spct(v, k->env_morph); ui_row(3, "ENV > MORPH", v, C_PLAITS);
}

/* --- LFO: two cycles of the wave, and where it is now. LFO EDIT (coral) or LFO ARP (amber). */
static void draw_lfo_pic(void)
{
    const track_t *k = &kit.t[selected];
    uint32_t l = lfo_arp ? TRACKS : selected;
    uint8_t shape = lfo_arp ? kit.alfo_shape : k->lfo_shape, dp = lfo_arp ? kit.alfo_depth : k->lfo_depth;
    uint16_t c = lfo_arp ? C_GRIDS : C_PLAITS;
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    cv_rect(0, PIC_H / 2, UI_WIDTH, 1, C_GRAPH);
    int32_t depth = 6 + dp * 22 / 100, py = 0;
    int32_t saved0 = lfo_rand[l][0], saved1 = lfo_rand[l][1];
    for (int32_t x = 0; x < (int32_t)UI_WIDTH; x++) {
        uint32_t ph = (uint32_t)(x * 2 * 65536 / (int32_t)UI_WIDTH) & 0xFFFFu;
        if (shape >= SH_RANDOM) {               /* (random shapes: a made-up but steady picture) */
            uint32_t cy = (uint32_t)(x * 2 / (int32_t)UI_WIDTH);
            lfo_rand[l][0] = cy ? 9000 : -14000; lfo_rand[l][1] = cy ? -20000 : 9000;
        }
        int32_t y = (int32_t)PIC_H / 2 - lfo_shape(l, shape, ph) * depth / 32767;
        if (x) cv_line(x - 1, py, x, y, c);
        py = y;
    }
    lfo_rand[l][0] = saved0; lfo_rand[l][1] = saved1;
    int32_t dx = lfo_phase_shown[l] * ((int32_t)UI_WIDTH / 2) / 65536;
    int32_t dy = (int32_t)PIC_H / 2 - lfo_value[l] * depth / 32767;
    cv_rect(dx - 2, dy - 2, 5, 5, C_KEY);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_lfo_rows(void)
{
    const track_t *k = &kit.t[selected];
    char v[12];
    if (lfo_arp) {
        ui_row(0, "RATE", lfo_rate_names[kit.alfo_rate], C_GRIDS);
        ui_row(1, "SHAPE", lfo_shape_names[kit.alfo_shape], C_GRIDS);
        fmt_pct(v, kit.alfo_depth); ui_row(2, "DEPTH", v, C_GRIDS);
        ui_row(3, "TO", alfo_target_names[kit.alfo_target], C_GRIDS);
        return;
    }
    ui_row(0, "RATE", lfo_rate_names[k->lfo_rate], C_PLAITS);
    ui_row(1, "SHAPE", lfo_shape_names[k->lfo_shape], C_PLAITS);
    fmt_pct(v, k->lfo_depth); ui_row(2, "DEPTH", v, C_PLAITS);
    ui_row(3, "TO", k->lfo_target < 3 ? engine_knobs[k->engine][k->lfo_target] : lfo_target_names[k->lfo_target], C_PLAITS);
}

/* --- ARP (GRIDS): the map and where X and Y are on it; the selected track's part of the groove, step by step: how much each
 * step belongs to the groove (bar height), the FILL line it must reach, the steps that play */
static void draw_map_pic(void)
{
    const track_t *k = &kit.t[selected];
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    for (int32_t i = 0; i < 5; i++)
        for (int32_t j = 0; j < 5; j++) cv_rect(4 + i * 13, 4 + j * 13, 2, 2, C_OFF);
    for (uint32_t t = 0; t < TRACKS; t++) {     /* the other tracks: where they are, dim */
        if (t == selected || kit.t[t].muted) continue;
        cv_rect(4 + kit.t[t].map_x * 52 / 100, 4 + kit.t[t].map_y * 52 / 100, 3, 3, C_GRIDS_DIM);
    }
    int32_t mx = 5 + grid_at(selected, GM_MAP_X) * 52 / 100, my = 5 + grid_at(selected, GM_MAP_Y) * 52 / 100;   /* (with LFO ARP) */
    cv_rect(mx, 0, 1, PIC_H, C_GRIDS_DIM);
    cv_rect(0, my, 62, 1, C_GRIDS_DIM);
    cv_rect(mx - 2, my - 2, 5, 5, C_GRIDS);
    uint8_t x = map255(grid_at(selected, GM_MAP_X)), y = map255(grid_at(selected, GM_MAP_Y)), th = (uint8_t)~map255(grid_at(selected, GM_FILL));
    int32_t base = 72, h = PIC_H - 4;
    for (uint32_t s = 0; s < 32u; s++) {
        int32_t bx = base + (int32_t)s * 4 + (int32_t)(s / 8u);
        if (s >= k->steps) { cv_rect(bx, PIC_H - 2, 3, 1, C_GRAPH); continue; }
        uint8_t lv = grids_level((uint8_t)s, track_lane[selected], x, y);
        uint8_t hit = step_hit(selected, (uint8_t)s);
        int32_t bh = 1 + lv * (h - 1) / 255;
        uint16_t c = hit == 2 ? C_GRIDS : hit ? C_KEY : C_RULE;
        if (playing && trk[selected].step == s) c = C_REC;
        cv_rect(bx, PIC_H - 2 - bh, 3, bh, c);
    }
    int32_t ty = PIC_H - 2 - 1 - th * (h - 1) / 255;
    for (int32_t i = base - 2; i < (int32_t)UI_WIDTH; i += 3) cv_pset(i, ty, C_GRIDS);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_arp_rows(void)
{
    const track_t *k = &kit.t[selected];
    char v[12], l[16];
    (void)l;
    fmt_pct(v, k->map_x); ui_row(0, "MAP X", v, C_GRIDS);
    fmt_pct(v, k->map_y); ui_row(1, "MAP Y", v, C_GRIDS);
    fmt_pct(v, k->chaos); ui_row(2, "CHAOS", v, C_GRIDS);
    fmt_pct(v, k->fill); ui_row(3, "FILL", v, C_GRIDS);
}

/* --- SEQ: the selected track's 32 steps. A note: a bar at its pitch; a rest: a dot. Lit: Grids plays this step
 * now (bright: it is heard; dim: it waits for a hit). The line under them: Grids' hits. Red: where REC writes. */
static void draw_seq_pic(void)
{
    const track_t *k = &kit.t[selected];
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t lo = 127, hi = 0, drum = is_drum(selected);
    for (uint32_t s = 0; s < k->steps; s++) {
        uint8_t n = k->seq[s];
        if (n == REST) continue;
        lo = n < lo ? n : lo; hi = n > hi ? n : hi;
    }
    if (hi - lo < 12) { int32_t c = (lo + hi) / 2; lo = c - 6; hi = c + 6; }
    for (uint32_t s = 0; s < STEPS; s++) {
        int32_t x = 9 + (int32_t)s * 6;
        if (s >= k->steps) { cv_rect(x, 52, 4, 1, C_GRAPH); continue; }
        uint8_t hit = step_hit(selected, (uint8_t)s), here = playing && trk[selected].step == s;
        if (rec && s == rec_pos) { cv_rect(x, 0, 4, 3, C_REC); cv_rect(x + 1, 4, 2, 40, C_GRAPH); }
        uint8_t n = drum ? 60 : k->seq[s];
        if (n == REST) cv_rect(x + 1, 40, 2, 2, here ? C_KEY : C_RULE);
        else {
            int32_t y = drum ? 20 : 38 - (n - lo) * 34 / (hi - lo);
            cv_rect(x, y, 4, 4, here && hit ? C_KEY : hit ? C_PLAITS : C_PLAITS_DIM);
        }
        cv_rect(x, 50, 4, hit == 2 ? 6 : hit ? 4 : 1, hit ? C_GRIDS : C_GRAPH);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_seq_rows(void)
{
    const track_t *k = &kit.t[selected];
    char v[16];
    put_num(v, k->steps, 0); ui_row(0, "STEPS", v, C_GRIDS);
    ui_row(1, "RATE", rate_names[k->rate], C_GRIDS);
    ui_row(2, "SCALE", scales[kit.scale].name, C_GRIDS);
    ui_row(3, "ROOT", root_names[kit.root], C_GRIDS);
}

/* --- FX (RINGS): the partials or strings ringing, on a keyboard-like frequency line (log, 30 Hz .. 11 kHz) */
static int32_t freq_x(int32_t f_q16)            /* f x 65536 at 22.05 kHz -> 0..209 */
{
    int32_t x = 0;
    while (f_q16 > 89 && x < 9 * 23) { f_q16 = f_q16 * 7 / 8; x += 4; }   /* (log2 in 1/5.2 octave steps) */
    return x > 209 ? 209 : x;
}

static void draw_rings_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    for (int32_t o = 0; o < 9; o++) cv_rect(o * 23, PIC_H - 1, 1, 1, C_RULE);
    int32_t lvl = rings.level > 2000 ? 1 : 0;
    for (uint32_t i = 0; i < MODES; i++) {
        int32_t f = rings.shown_f[i];
        if (f <= 0) continue;
        int32_t x = freq_x(f), h = 6 + rings.shown_a[i] * (PIC_H - 14) / 32767;
        cv_rect(x, PIC_H - 1 - h, 2, h, lvl ? C_RINGS : C_RINGS_DIM);
    }
    char b[24];
    put_note(put_str(put_str(b, ring_model_names[kit.ring_model]), " "), (rings.note + 128) >> 8);
    cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, b), 0, &UI_SMALL, b, C_RINGS, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_fx_rows(void)
{
    char v[12], l[16];
    fmt_pct(v, kit.structure); ui_row(0, "STRUCTURE", v, C_RINGS);
    fmt_pct(v, kit.brightness); ui_row(1, "BRIGHTNESS", v, C_RINGS);
    fmt_pct(v, kit.damping); ui_row(2, "DAMPING", v, C_RINGS);
    put_num(put_str(l, "SEND "), selected + 1, 0);
    fmt_pct(v, kit.t[selected].send); ui_row(3, l, v, C_RINGS);
}

/* --- GLO: one bar of 16ths, the off-beats moved by the swing; the beat lit */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t sixteenth = (clk.tick / 24u) % 16u;
    for (uint32_t i = 0; i < 16u; i++) {
        int32_t x = (int32_t)i * 13 + 2 + ((i & 1u) ? kit.swing * 8 / 100 : 0);
        int32_t h = i % 4u == 0 ? 34 : 20;
        uint16_t c = playing && i == sixteenth ? C_KEY : i % 4u == 0 ? C_OFF : C_RULE;
        cv_rect(x, PIC_H - 8 - h, 7, h, c);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_glo_rows(void)
{
    char v[16];
    if (external_clock() && external_bpm_value) put_str(put_num(v, (int32_t)external_bpm_value, 0), " MIDI");
    else put_str(put_num(v, kit.bpm, 0), " BPM");
    ui_row(0, "TEMPO", v, C_KEY);
    fmt_pct(v, kit.swing); ui_row(1, "SWING", v, C_KEY);
    fmt_pct(v, kit.reverb); ui_row(2, "REVERB", v, C_RINGS);
    fmt_pct(v, kit.rings_wet); ui_row(3, "RINGS", v, C_RINGS);
}

/* ------------------------------------------------------------------------------------------- knobs */
static void edit_page(uint8_t page, const int32_t s[4])
{
    track_t *k = &kit.t[selected];
    switch (page) {
    case P_HOME:
        for (uint32_t t = 0; t < TRACKS; t++) kit.t[t].level = pct(kit.t[t].level, s[t]);
        break;
    case P_EDIT:
        k->harmonics = pct(k->harmonics, s[0]); k->timbre = pct(k->timbre, s[1]); k->morph = pct(k->morph, s[2]);
        k->pitch = (int8_t)step_clamp(k->pitch, s[3], -36, 36);
        break;
    case P_ENV:
        k->decay = pct(k->decay, s[0]); k->colour = pct(k->colour, s[1]);
        k->env_timbre = (int8_t)step_clamp(k->env_timbre, s[2] * 4, -100, 100);
        k->env_morph = (int8_t)step_clamp(k->env_morph, s[3] * 4, -100, 100);
        break;
    case P_LFO:
        if (lfo_arp) {
            kit.alfo_rate = (uint8_t)step_clamp(kit.alfo_rate, s[0], 0, LFO_RATES - 1);
            kit.alfo_shape = (uint8_t)step_clamp(kit.alfo_shape, s[1], 0, LFO_SHAPES - 1);
            kit.alfo_depth = pct(kit.alfo_depth, s[2]);
            kit.alfo_target = (uint8_t)step_clamp(kit.alfo_target, s[3], 0, ALFO_TARGETS - 1);
            break;
        }
        k->lfo_rate = (uint8_t)step_clamp(k->lfo_rate, s[0], 0, LFO_RATES - 1);
        k->lfo_shape = (uint8_t)step_clamp(k->lfo_shape, s[1], 0, LFO_SHAPES - 1);
        k->lfo_depth = pct(k->lfo_depth, s[2]);
        k->lfo_target = (uint8_t)step_clamp(k->lfo_target, s[3], 0, LFO_TARGETS - 1);
        break;
    case P_ARP:
        k->map_x = pct(k->map_x, s[0]); k->map_y = pct(k->map_y, s[1]);
        k->chaos = pct(k->chaos, s[2]); k->fill = pct(k->fill, s[3]);
        break;
    case P_SEQ:
        k->steps = (uint8_t)step_clamp(k->steps, s[0], 1, STEPS);
        if (s[1]) {
            k->rate = (uint8_t)step_clamp(k->rate, s[1], 0, RATES - 1);
            track_rebase(selected);
        }
        kit.scale = (uint8_t)step_clamp(kit.scale, s[2], 0, SCALE_COUNT - 1);
        kit.root = (uint8_t)((kit.root + 12 + s[3] % 12) % 12);
        break;
    case P_FX:
        kit.structure = pct(kit.structure, s[0]); kit.brightness = pct(kit.brightness, s[1]);
        kit.damping = pct(kit.damping, s[2]); k->send = pct(k->send, s[3]);
        break;
    case P_GLO:
        kit.bpm = (uint8_t)step_clamp(kit.bpm, s[0], 40, 240);
        kit.swing = pct(kit.swing, s[1]);
        kit.reverb = pct(kit.reverb, s[2]); kit.rings_wet = pct(kit.rings_wet, s[3]);
        break;
    }
    apply_kit();
}

static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_FX: return P_FX;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}

static const char *page_title(uint8_t page, char *b)
{
    char *p;
    switch (page) {
    case P_HOME: put_str(put_num(put_str(b, "HOME  "), selected + 1, 0), playing ? " PLAY" : ""); return b;
    case P_ARP: put_num(put_str(b, "ARP  GRIDS "), selected + 1, 0); return b;
    case P_SEQ: p = put_num(put_str(b, rec ? "SEQ  REC " : "SEQ  "), selected + 1, 0); (void)p; return b;
    case P_EDIT: put_str(put_num(put_str(b, "EDIT  "), selected + 1, 0), ""); return b;
    case P_ENV: put_num(put_str(b, "ENV  "), selected + 1, 0); return b;
    case P_LFO: if (lfo_arp) { put_str(b, "LFO ARP"); return b; }
        put_num(put_str(b, "LFO EDIT "), selected + 1, 0); return b;
    case P_FX: put_num(put_str(b, "FX  RINGS "), selected + 1, 0); return b;
    default: put_num(put_str(b, "GLO  "), selected + 1, 0); return b;
    }
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

static void draw_footer(uint8_t page)
{
    static char b[40];
    if (message) { ui_footer(message, C_GRIDS); return; }
    const track_t *k = &kit.t[selected];
    switch (page) {
    case P_HOME: put_num(put_str(b, k->muted ? "SEL: UNMUTE " : "SEL: MUTE "), selected + 1, 0); ui_footer(b, C_OFF); break;
    case P_EDIT: put_str(put_str(b, "ALGO: "), engine_names[k->engine]); ui_footer(b, C_OFF); break;
    case P_ENV: ui_footer(is_drum(selected) ? "THE DRUM HAS ITS OWN DECAY" : "PLAITS: LPG AND DECAY", C_OFF); break;
    case P_LFO: ui_footer(lfo_arp ? "LFO AGAIN: LFO EDIT" : "LFO AGAIN: LFO ARP", C_OFF); break;
    case P_ARP: ui_footer("SELECT: ANOTHER TRACK'S GROOVE", C_OFF); break;
    case P_SEQ:
        if (rec) { put_str(put_num(put_str(b, "STEP "), rec_pos + 1, 0), "  KEY: NOTE  SEQ: REST"); ui_footer(b, C_REC); }
        else ui_footer(is_drum(selected) ? "A DRUM: GRIDS IS ITS SEQUENCE" : "REC: WRITE THE STEPS", C_OFF);
        break;
    case P_FX: put_str(put_str(b, "ALGO: "), ring_model_names[kit.ring_model]); ui_footer(b, C_OFF); break;
    default: ui_footer("MASTER KNOB: VOLUME", C_OFF); break;
    }
}

/* Hold EDIT on the EDIT page: the selected track's sound at random (its engine stays, and so do its notes, its
 * TRANSPOSE or TUNE, its level and its send): HARMONICS, TIMBRE, MORPH; ENV; the LFO. Kept in useful ranges. */
static int32_t rnd_in(int32_t lo, int32_t hi) { return lo + (int32_t)((rnd() >> 8) % (uint32_t)(hi - lo + 1)); }
static void randomise_sound(uint32_t t)
{
    track_t *k = &kit.t[t];
    k->harmonics = (uint8_t)rnd_in(0, 100);
    k->timbre = (uint8_t)rnd_in(0, 100);
    k->morph = (uint8_t)rnd_in(is_drum(t) ? 10 : 0, is_drum(t) ? 80 : 100);   /* (a drum's MORPH is its decay) */
    k->decay = (uint8_t)rnd_in(10, 90);
    k->colour = (uint8_t)rnd_in(0, 100);
    k->env_timbre = (int8_t)rnd_in(-60, 60);
    k->env_morph = (int8_t)rnd_in(-60, 60);
    k->lfo_rate = (uint8_t)rnd_in(0, LFO_RATES - 1);
    k->lfo_shape = (uint8_t)rnd_in(0, LFO_SHAPES - 1);
    k->lfo_depth = (uint8_t)rnd_in(0, 60);
    k->lfo_target = (uint8_t)rnd_in(0, is_drum(t) ? LFO_MORPH : LFO_TARGETS - 1);   /* (a drum: not its pitch or level) */
    apply_kit();
}

/* everything a page shows that can change, folded into one number: redraw when it changes */
#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page, uint32_t now)
{
    uint32_t h = 2166136261u;
    MIX(selected); MIX(playing);
    switch (page) {
    case P_HOME:
        for (uint32_t t = 0; t < TRACKS; t++) { MIX(trk[t].step); MIX(trk[t].perturb); MIX(now - trk[t].flash < 90u); MIX(kit.t[t].fill); MIX(kit.t[t].steps); MIX(kit.t[t].muted); MIX(kit.t[t].map_x); MIX(kit.t[t].map_y); for (uint32_t w = 0; w < GM_KINDS; w++) MIX(grid_mod[t][w]); }
        break;
    case P_EDIT: MIX(now / 50u); break;
    case P_ENV: MIX(kit.t[selected].decay); MIX(kit.t[selected].colour); break;
    case P_LFO: MIX(now / 40u); MIX(lfo_arp); MIX(kit.t[selected].lfo_shape); MIX(kit.t[selected].lfo_depth); MIX(kit.alfo_shape); MIX(kit.alfo_depth); break;
    case P_ARP: for (uint32_t w = 0; w < GM_KINDS; w++) MIX(grid_mod[selected][w]);
        for (uint32_t t = 0; t < TRACKS; t++) { MIX(kit.t[t].map_x); MIX(kit.t[t].map_y); MIX(kit.t[t].muted); } MIX(kit.t[selected].fill); MIX(kit.t[selected].steps); MIX(trk[selected].perturb); MIX(trk[selected].step); break;
    case P_SEQ:
        MIX(trk[selected].step); MIX(trk[selected].perturb); MIX(rec); MIX(rec_pos); MIX(kit.t[selected].fill); MIX(kit.t[selected].map_x); MIX(kit.t[selected].map_y); MIX(kit.t[selected].steps); MIX(kit.t[selected].engine); MIX(kit.t[selected].pitch);
        for (uint32_t i = 0; i < STEPS; i++) MIX(kit.t[selected].seq[i]);
        break;
    case P_FX: MIX(rings.configured); MIX(rings.level > 2000); MIX(kit.ring_model); MIX(rings.note >> 8); break;
    default: MIX(clk.tick / 24u); MIX(kit.swing); break;
    }
    return h;
}

static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    const track_t *k = &kit.t[selected];
    MIX(selected);
    switch (page) {
    case P_HOME: for (uint32_t t = 0; t < TRACKS; t++) { MIX(kit.t[t].level); MIX(kit.t[t].engine); MIX(kit.t[t].muted); } break;
    case P_EDIT: MIX(k->engine); MIX(k->harmonics); MIX(k->timbre); MIX(k->morph); MIX(k->pitch); break;
    case P_ENV: MIX(k->decay); MIX(k->colour); MIX(k->env_timbre); MIX(k->env_morph); break;
    case P_LFO: MIX(lfo_arp); MIX(k->lfo_rate); MIX(k->lfo_shape); MIX(k->lfo_depth); MIX(k->lfo_target); MIX(k->engine);
        MIX(kit.alfo_rate); MIX(kit.alfo_shape); MIX(kit.alfo_depth); MIX(kit.alfo_target); break;
    case P_ARP: MIX(k->map_x); MIX(k->map_y); MIX(k->chaos); MIX(k->fill); break;
    case P_SEQ: MIX(k->steps); MIX(k->rate); MIX(kit.scale); MIX(kit.root); break;
    case P_FX: MIX(kit.structure); MIX(kit.brightness); MIX(kit.damping); MIX(k->send); break;
    default: MIX(kit.bpm); MIX(kit.swing); MIX(kit.reverb); MIX(kit.rings_wet); MIX(external_clock() ? external_bpm_value : 0); break;
    }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole, uint32_t now)
{
    switch (page) {
    case P_HOME: draw_groove(now); if (whole) draw_home_rows(); break;
    case P_EDIT: draw_scope(); if (whole) draw_edit_rows(); break;
    case P_ENV: draw_env_pic(); if (whole) draw_env_rows(); break;
    case P_LFO: draw_lfo_pic(); if (whole) draw_lfo_rows(); break;
    case P_ARP: draw_map_pic(); if (whole) draw_arp_rows(); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); break;
    case P_FX: draw_rings_pic(); if (whole) draw_fx_rows(); break;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); break;
    }
}

/* a new seed every power-on (the online emulator repeats its random numbers: a counter in flash helps there) */
static uint32_t boot_seed(void)
{
    uint32_t seed = fm1_random_word();
    if (seed != 0 && seed != 0x0bf34dadu) return seed;
    uint32_t saved = 0;
    blob_load(NBLOB - 1u, &saved, sizeof saved);
    saved += 0x9e3779b9u;
    blob_save(NBLOB - 1u, &saved, sizeof saved);
    return saved ^ seed;
}

/* ------------------------------------------------------------------------------------------- the loop */
static void app_main(void)
{
    uint32_t prev_keys = 0;
    uint32_t held_since[14] = {0};
    uint16_t long_done = 0;
    uint8_t edit_held_on_edit = 0;              /* EDIT went down while the EDIT page was already showing */
    uint8_t page = P_HOME, drawn_page = 0xFF;
    uint32_t drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_chain = ~0u;
    static char msg[32];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif
    (void)octave_shift;

    uint32_t seed = boot_seed();
    rnd_state = seed | 1u;
    mi_rng = seed ^ 0x5bd1e995u;
    for (uint32_t t = 0; t < TRACKS; t++) voice_init(&voices[t]);
    rings_init(&rings);
    reverb_init(&reverb);
    presets_init();
    preset_load(0);
    rings.note = 48 * 256;

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    clk.last_ms = fm1_ms;
    for (;;) {
        platform_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held = fm1_in.buttons;

        /* ---- buttons: pages on press; hold actions; taps on release */
        for (uint32_t i = 0; i < 14; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                long_done &= (uint16_t)~bit;
                uint8_t to = button_page(i);
                if (i == BTN_EDIT) edit_held_on_edit = page == P_EDIT;
                if (i == BTN_LFO) lfo_arp = page == P_LFO ? !lfo_arp : 0;   /* LFO EDIT, LFO ARP, LFO EDIT ... */
                if (i == BTN_SEQ && rec == 1) rec_write(REST);   /* recording: SEQ writes a rest */
                else if (to != 0xFF) page = to;
            }
            if (i == BTN_EDIT && (held & bit) && !(long_done & bit) && edit_held_on_edit && page == P_EDIT &&
                now - held_since[i] >= 300u && !(b & bit)) {   /* hold EDIT on EDIT: a new sound */
                long_done |= (uint16_t)bit;
                randomise_sound(selected);
                put_str(put_num(put_str(msg, "TRACK "), selected + 1, 0), ": A NEW SOUND");
                say(msg);
            }
            if ((held & bit) && !(long_done & bit) && now - held_since[i] >= 700u && !(b & bit)) {
                long_done |= (uint16_t)bit;
                if (i == BTN_SEL) {             /* hold SEL: every track on */
                    for (uint32_t t = 0; t < TRACKS; t++) kit.t[t].muted = 0;
                    apply_kit();
                    say("ALL TRACKS ON");
                }
                if (i == BTN_REC && !is_drum(selected)) {   /* hold REC: every step a rest */
                    memset(kit.t[selected].seq, REST, STEPS);
                    rec = 0;
                    say("ALL STEPS: REST");
                }
            }
            if ((rel & bit) && !(long_done & bit)) {
                if (i == BTN_PLAY) transport(!playing);
                if (i == BTN_SEL) {
                    track_t *k = &kit.t[selected];
                    k->muted = !k->muted;
                    apply_kit();
                    put_str(put_num(put_str(msg, "TRACK "), selected + 1, 0), k->muted ? " MUTED" : " ON");
                    say(msg);
                }
                if (i == BTN_REC) {
                    if (rec) { rec = 0; say("STEPS WRITTEN"); }
                    else if (is_drum(selected)) say("DRUMS HAVE NO NOTES");
                    else { rec = 1; rec_pos = 0; page = P_SEQ; }
                }
            }
        }
        /* SAVE: the kit into a USER slot */
        if (b & (1u << BTN_SAVE)) {
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = kit;
            store.magic = KIT_MAGIC;
            int ok = blob_save(KIT_BLOB, &store, sizeof store) >= 0;
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }
        if (b & (1u << BTN_OCT_DOWN)) octave = (int8_t)step_clamp(octave, -1, -3, 3);
        if (b & (1u << BTN_OCT_UP)) octave = (int8_t)step_clamp(octave, 1, -3, 3);

        /* ---- encoders: SELECT the track; ALGORITHM the engine (FX: Rings' model); PRESETS the kit */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) { selected = (uint8_t)step_clamp(selected, e, 0, TRACKS - 1); rec = 0; scope_track = selected; }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) {
            if (page == P_FX) {
                kit.ring_model = (uint8_t)step_clamp(kit.ring_model, e, 0, RING_MODELS - 1);
                put_str(put_str(msg, "RINGS: "), ring_model_names[kit.ring_model]);
            } else {
                track_t *k = &kit.t[selected];
                k->engine = (uint8_t)step_clamp(k->engine, e, 0, ENGINES - 1);
                put_str(put_str(put_num(put_str(msg, "TRACK "), selected + 1, 0), ": "), engine_names[k->engine]);
            }
            apply_kit();
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, put_str(msg, "KIT "));
            say(msg);
            rec = 0;
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: the selected track's notes (a drum: played) */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        for (uint32_t k = 0; k < 27u; k++) {
            uint32_t bit = 1u << k;
            if (down & bit) note_press((uint8_t)clampi(53 + (int32_t)k + 12 * octave, 0, 127));
            if (up & bit) note_lift();
        }

        midi_in();
        clock_service();
        lfo_service();
        if (rec == 2) { rec = 0; say("STEPS WRITTEN"); }
        if (message && now - message_at > 1500u) message = 0;

        /* ---- LEDs: the keys show the selected track's notes (a drum: its key) */
        uint32_t lit = keys;
        const track_t *ks = &kit.t[selected];
        if (is_drum(selected)) lit |= 1u << 7;
        else if (playing && trk[selected].last_note) {   /* a synth: the note it plays now */
            int32_t k = trk[selected].last_note - 53 - 12 * octave;
            if (k >= 0 && k < 27 && fm1_ms - trk[selected].flash < 150u) lit |= 1u << k;
        }
        for (uint32_t k = 0; k < 27u; k++) fm1_led_key(KEY_LED(k), lit >> k & 1u);
        fm1_led_key(BTN_OCT_DOWN, octave < 0);
        fm1_led_key(BTN_OCT_UP, octave > 0);
        fm1_led_key(BTN_PLAY, playing && (clk.tick / 48u) % 2u == 0);
        fm1_led_key(BTN_REC, rec && (now / 200u) % 2u == 0);
        fm1_led_key(BTN_SEL, ks->muted);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key(BTN_HOME, page == P_HOME);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_chain = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        uint32_t ts = (uint32_t)page | (uint32_t)playing << 4 | (uint32_t)selected << 5 | (uint32_t)rec << 8 | (uint32_t)lfo_arp << 10;
        if (ts != title_state) {
            char tb[24];
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, page_title(page, tb),
                    page == P_SEQ && rec ? C_REC : focus_colour(page_focus(page)), 0);
            title_state = ts;
        }
        uint32_t cs = page_focus(page);
        if (cs != drawn_chain) { draw_chain(page_focus(page)); drawn_chain = cs; }
        uint32_t ps = page_state(page, now), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows, now);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)selected << 4 ^ (uint32_t)rec << 7 ^
                      (uint32_t)kit.t[selected].muted << 8 ^ (uint32_t)kit.t[selected].engine << 9 ^
                      (uint32_t)rec_pos << 14 ^ (uint32_t)kit.ring_model << 20 ^ (uint32_t)lfo_arp << 27 ^ (uint32_t)page << 28;
        if (fs != drawn_footer) { draw_footer(page); drawn_footer = fs; }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}
