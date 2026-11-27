/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's scales (the same as BUOY's and LOOPHEADS's): typical and exotic. A synth track's notes are moved onto
 * the kit's SCALE, from its ROOT, the last thing before Plaits: change the scale and every synth track follows.
 * A note between two of the scale's goes to the nearer (the lower one on a tie). Some scales are not on the
 * piano's grid: their notes carry cents (Plaits tunes anywhere; MIDI out sends the nearest note). */
static const struct { const char *name; uint16_t steps; int8_t cents[12]; } scales[] = {
    {"CHROMATIC", 0xfffu, {0}},
    {"MAJOR", 0xab5u, {0}},
    {"MINOR", 0x5adu, {0}},
    {"MAJOR PENT", 0x295u, {0}},
    {"MINOR PENT", 0x4a9u, {0}},
    {"BLUES", 0x4e9u, {0}},
    {"HARMONIC MINOR", 0x9adu, {0}},
    {"MELODIC MINOR", 0xaadu, {0}},
    {"DORIAN", 0x6adu, {0}},
    {"PHRYGIAN", 0x5abu, {0}},
    {"LYDIAN", 0xad5u, {0}},
    {"MIXOLYDIAN", 0x6b5u, {0}},
    {"LOCRIAN", 0x56bu, {0}},
    {"LYDIAN DOMINANT", 0x6d5u, {0}},
    {"ALTERED", 0x55bu, {0}},
    {"WHOLE TONE", 0x555u, {0}},
    {"DIM HALF-WHOLE", 0x6dbu, {0}},
    {"DIM WHOLE-HALF", 0xb6du, {0}},
    {"AUGMENTED", 0x999u, {0}},
    {"HIRAJOSHI", 0x18du, {0}},
    {"IN SEN", 0x4a3u, {0}},
    {"IWATO", 0x463u, {0}},
    {"KUMOI", 0x28du, {0}},
    {"YO", 0x2a5u, {0}},
    {"PELOG", 0x18bu, {0}},
    {"SLENDRO", 0x4a5u, {0, 0, 40, 0, 0, -20, 0, 20, 0, 0, -40, 0}},
    {"EGYPTIAN", 0x4a5u, {0}},
    {"CHINESE GONG", 0x295u, {0}},
    {"HIJAZ", 0x5b3u, {0}},
    {"DOUBLE HARMONIC", 0x9b3u, {0}},
    {"RAGA BHAIRAV", 0x9b3u, {0}},
    {"RAGA BHAIRAVI", 0x5abu, {0}},
    {"RAGA TODI", 0x9cbu, {0}},
    {"RAGA MARWA", 0xad3u, {0}},
    {"HUNGARIAN MINOR", 0x9cdu, {0}},
    {"HUNGARIAN MAJOR", 0x6d9u, {0}},
    {"UKRAINIAN DORIAN", 0x6cdu, {0}},
    {"PERSIAN", 0x973u, {0}},
    {"ORIENTAL", 0x673u, {0}},
    {"NEAPOLITAN MINOR", 0x9abu, {0}},
    {"NEAPOLITAN MAJOR", 0xaabu, {0}},
    {"ENIGMATIC", 0xd53u, {0}},
    {"PROMETHEUS", 0x655u, {0}},
    {"SPANISH 8-TONE", 0x57bu, {0}},
    {"JUST MAJOR", 0xab5u, {0, 0, 4, 0, -14, -2, 0, 2, 0, -16, 0, -12}},
    {"HARMONIC SERIES", 0xdd5u, {0, 0, 4, 0, -14, 0, -49, 2, 41, 0, -31, -12}},
    {"FIFTHS", 0x081u, {0}},
    {"OCTAVES", 0x001u, {0}},
};
#define SCALE_COUNT (sizeof scales / sizeof scales[0])
enum { SC_CHROMATIC, SC_MAJOR, SC_MINOR, SC_MAJOR_PENT, SC_MINOR_PENT, SC_BLUES, SC_HARMONIC_MINOR, SC_MELODIC_MINOR, SC_DORIAN, SC_PHRYGIAN, SC_LYDIAN, SC_MIXOLYDIAN, SC_LOCRIAN, SC_LYDIAN_DOMINANT, SC_ALTERED, SC_WHOLE_TONE, SC_DIM_HALF_WHOLE, SC_DIM_WHOLE_HALF, SC_AUGMENTED, SC_HIRAJOSHI, SC_IN_SEN, SC_IWATO, SC_KUMOI, SC_YO, SC_PELOG, SC_SLENDRO, SC_EGYPTIAN, SC_CHINESE_GONG, SC_HIJAZ, SC_DOUBLE_HARMONIC, SC_RAGA_BHAIRAV, SC_RAGA_BHAIRAVI, SC_RAGA_TODI, SC_RAGA_MARWA, SC_HUNGARIAN_MINOR, SC_HUNGARIAN_MAJOR, SC_UKRAINIAN_DORIAN, SC_PERSIAN, SC_ORIENTAL, SC_NEAPOLITAN_MINOR, SC_NEAPOLITAN_MAJOR, SC_ENIGMATIC, SC_PROMETHEUS, SC_SPANISH_8_TONE, SC_JUST_MAJOR, SC_HARMONIC_SERIES, SC_FIFTHS, SC_OCTAVES };
static const char *const root_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* a MIDI note -> its pitch on the scale, 1/256 semitones */
static int32_t scale_pitch(int32_t note, uint8_t scale, uint8_t root)
{
    if (scale >= SCALE_COUNT) scale = 0;
    uint16_t mask = scales[scale].steps;
    int32_t rel = note - (int32_t)(root % 12u);
    int32_t octave = rel >= 0 ? rel / 12 : -((-rel + 11) / 12);
    int32_t pc = rel - octave * 12, best = 0;
    for (int32_t d = 0; d <= 6; d++) {
        int32_t lo = pc - d, hi = pc + d;
        if (mask >> ((lo + 12) % 12) & 1u) { best = lo; break; }
        if (mask >> (hi % 12) & 1u) { best = hi; break; }
    }
    int32_t n = (int32_t)(root % 12u) + octave * 12 + best;
    return n * 256 + scales[scale].cents[(best + 12) % 12] * 256 / 100;
}

