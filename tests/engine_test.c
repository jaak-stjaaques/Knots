/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's Plaits engines on the computer: each engine plays a few notes; out come WAVs (build/host/eng-*.wav) and
 * numbers (level, peak, clipping). Build: cc -O1 -Ifirmware/src -Ifirmware/gen tests/engine_test.c */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "plaits.h"

static void wav(const char *name, const int16_t *x, uint32_t n)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    uint32_t bytes = n * 2u, v;
    fwrite("RIFF", 1, 4, f); v = 36 + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    v = 16; fwrite(&v, 4, 1, f); uint16_t s = 1; fwrite(&s, 2, 1, f); fwrite(&s, 2, 1, f);
    v = VFS; fwrite(&v, 4, 1, f); v = VFS * 2; fwrite(&v, 4, 1, f); s = 2; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f); fwrite(x, 2, n, f); fclose(f);
}

#define SECS 4
static int16_t buf[VFS * SECS];
static voice_t v;

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/host";
    int fail = 0;
    for (int e = 0; e < ENGINES; e++) {
        memset(&v, 0, sizeof v);
        v.engine = (uint8_t)e;
        v.harmonics = 16384; v.timbre = 16384; v.morph = 16384;
        v.decay = 16384; v.colour = 16384; v.level = Q15; v.accent = 26214;
        int drum = e >= ENG_FIRST_DRUM;
        v.note = (drum ? (e == ENG_KICK ? 36 : e == ENG_SNARE ? 50 : 60) : 48) * 256;
        voice_init(&v);
        int32_t out[BS];
        uint32_t n = 0, clip = 0;
        int64_t sq = 0;
        int32_t peak = 0;
        for (uint32_t b = 0; b < (uint32_t)VFS * SECS / BS; b++) {
            uint32_t ms = b * BS * 1000u / (uint32_t)VFS;
            if (ms % 500u < (BS * 1000u / (uint32_t)VFS + 1u) && (b == 0 || (b * BS * 1000u / (uint32_t)VFS) / 500u != ((b - 1) * BS * 1000u / (uint32_t)VFS) / 500u)) {
                v.triggers++;
                int k = (int)(ms / 500u);
                if (!drum) v.note = (48 + (k % 4) * 5) * 256;
                /* sweep the knobs over the notes */
                v.timbre = (k * 4681) % Q15; v.morph = (k * 7000 + 3000) % Q15; v.harmonics = (k * 3000 + 8000) % Q15;
            }
            voice_render(&v, out);
            for (uint32_t i = 0; i < BS; i++) {
                int32_t y = out[i];
                if (y > 32767 || y < -32768) clip++;
                if (absi(y) > peak) peak = absi(y);
                sq += (int64_t)y * y;
                buf[n++] = (int16_t)clampi(y, -32768, 32767);
            }
        }
        double rms = 0; { double m = (double)sq / n; rms = 0; for (double r = 1; r < 1e6; r *= 2) { } rms = m; }
        char name[256];
        snprintf(name, sizeof name, "%s/eng-%s.wav", dir, engine_names[e]);
        wav(name, buf, n);
        printf("%-9s peak %6d  ms %10.0f  clipped %u\n", engine_names[e], peak, rms, clip);
        if (peak < 500 || clip > n / 100) fail = 1;
    }
    return fail;
}
