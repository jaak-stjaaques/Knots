/* SPDX-License-Identifier: GPL-3.0-only */
/* KNOTS's Rings on the computer: drum hits and a noise burst through each model, then the reverb;
 * build/host/rings-*.wav (stereo, 22.05 kHz) and the levels. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rings.h"

static rings_t r;
static reverb_t rv;
#define N (22050 * 4)
static int16_t wav_buf[N * 2];

static void wav(const char *name, const int16_t *x, uint32_t frames)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    uint32_t bytes = frames * 4u, v;
    fwrite("RIFF", 1, 4, f); v = 36 + bytes; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    v = 16; fwrite(&v, 4, 1, f); uint16_t s = 1; fwrite(&s, 2, 1, f); s = 2; fwrite(&s, 2, 1, f);
    v = 22050; fwrite(&v, 4, 1, f); v = 88200; fwrite(&v, 4, 1, f); s = 4; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f); fwrite(x, 2, frames * 2u, f); fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/host";
    int fail = 0;
    for (int m = 0; m < RING_MODELS; m++) {
        memset(&r, 0, sizeof r);
        rings_init(&r);
        reverb_init(&rv);
        rv.amount = 9830; rv.time = 22938;
        r.model = (uint8_t)m; r.structure = 13000; r.brightness = 20000; r.damping = 22000; r.position = 10000;
        r.note = 48 * 256;
        int32_t in[8], o[8], a[8];
        uint32_t clip = 0; int32_t peak = 0;
        for (uint32_t k = 0; k < N; k += 8) {
            for (uint32_t i = 0; i < 8; i++) {
                uint32_t t = (k + i) % 11025u;   /* a hit every half second: a short noise burst */
                in[i] = t < 200u ? mi_noise() * (int32_t)(200u - t) / 200 : 0;
            }
            if (k % 22050u == 0) r.note = (48 + (int32_t)(k / 22050u) * 5) * 256;
            rings_process(&r, in, o, a, 8);
            reverb_process(&rv, o, a, 8);
            for (uint32_t i = 0; i < 8; i++) {
                if (absi(o[i]) > peak) peak = absi(o[i]);
                if (absi(o[i]) > 32767) clip++;
                wav_buf[(k + i) * 2] = (int16_t)clampi(o[i], -32768, 32767);
                wav_buf[(k + i) * 2 + 1] = (int16_t)clampi(a[i], -32768, 32767);
            }
        }
        char name[256];
        snprintf(name, sizeof name, "%s/rings-%s.wav", dir, ring_model_names[m]);
        wav(name, wav_buf, N);
        printf("%-12s peak %6d clipped %u modes %d\n", ring_model_names[m], peak, clip, r.modes);
        if (peak < 1000) fail = 1;
    }
    return fail;
}
