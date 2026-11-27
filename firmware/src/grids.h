/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's rhythm: Grids, by Emilie Gillet (Mutable Instruments, 2011-2012, GPL-3.0), ported from its pattern
 * generator (grids/pattern_generator.cc) nearly line for line: it was integer code already.
 *
 * Grids keeps 25 drum patterns, measured from real grooves, on a 5 x 5 map. MAP X and MAP Y move between them
 * (the four nearest are blended). Each pattern has three parts (BD, SD, HH) of 32 steps (32nd notes), and every
 * step a level: how much it belongs to the groove. A part's FILL (its density) sets the level a step needs to
 * play; CHAOS adds a random amount to every level, new at the start of each pattern. Steps far above the
 * threshold are accents.
 *
 * In KNOTS every track reads one part (its LANE) with its own FILL, so a bass line can follow the kick and fill
 * the gaps around it. */
#define GRIDS_STEPS 32u
enum { LANE_BD, LANE_SD, LANE_HH, LANES };
static const char *const lane_names[LANES] = {"KICK", "SNARE", "HATS"};

static inline uint8_t u8mix(uint8_t a, uint8_t b, uint8_t balance)   /* avrlib's U8Mix */
{
    return (uint8_t)((a * (255u - balance) + b * balance) >> 8);
}

/* the level of a step (0..255), blended from the four map nodes around (x, y) */
static uint8_t grids_level(uint8_t step, uint8_t part, uint8_t x, uint8_t y)
{
    uint8_t i = x >> 6, j = y >> 6;
    const uint8_t *a = grids_nodes[grids_map[i][j]], *b = grids_nodes[grids_map[i + 1][j]];
    const uint8_t *c = grids_nodes[grids_map[i][j + 1]], *d = grids_nodes[grids_map[i + 1][j + 1]];
    uint32_t o = part * GRIDS_STEPS + (step & 31u);
    uint8_t xb = (uint8_t)(x << 2), yb = (uint8_t)(y << 2);
    return u8mix(u8mix(a[o], b[o], xb), u8mix(c[o], d[o], xb), yb);
}

/* Does the step play? 0 = no, 1 = yes, 2 = an accent. perturbation: this pattern pass's CHAOS (0..63). */
static uint8_t grids_hit(uint8_t step, uint8_t part, uint8_t x, uint8_t y, uint8_t density, uint8_t perturbation)
{
    uint8_t level = grids_level(step, part, x, y);
    level = level < 255 - perturbation ? (uint8_t)(level + perturbation) : 255;
    uint8_t threshold = (uint8_t)~density;
    if (level <= threshold) return 0;
    return level > 192 ? 2 : 1;
}

/* a new pass: CHAOS (0..255) -> this pass's perturbation (Grids: random x chaos / 4) */
static uint8_t grids_perturb(uint8_t chaos, uint32_t random_word)
{
    return (uint8_t)(((random_word >> 24) * (uint32_t)(chaos >> 2)) >> 8);
}
