/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Shared helpers for the Easel module host tests (M2). Each test includes
 * the module implementation .c directly, renders a deterministic WAV at
 * 44.1 kHz into build/host/, and prints a short numeric signature so the
 * golden diff is easy to diagnose.
 */
#ifndef EASEL_COMMON_H
#define EASEL_COMMON_H

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#ifndef FS
#define FS 44100
#endif
#ifndef CTL
#define CTL 128
#endif
/* frames actually rendered: the render loop runs FS*SECS/CTL blocks, so the
 * header must claim the same count (integer division, not FS*SECS). */
#ifndef SECS
#define SECS 3
#endif
#define FRAMES ((uint32_t)((FS * SECS) / CTL) * CTL)

static int easel_test_failures;

#define CHECK(cond, msg) do { \
        if (!(cond)) { printf("FAIL %s (line %d)\n", msg, __LINE__); easel_test_failures++; } \
    } while (0)

#define CHECKEQ(a, b, msg) do { \
        long long _a = (long long)(a), _b = (long long)(b); \
        if (_a != _b) { printf("FAIL %s: got %lld want %lld (line %d)\n", msg, _a, _b, __LINE__); \
                        easel_test_failures++; } \
    } while (0)

static void wav_hdr(FILE *f, uint32_t frames)
{
    uint32_t v;
    fwrite("RIFF", 1, 4, f); v = 36 + frames * 4; fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f);
    uint16_t a = 1, ch = 2, ba = 4, bits = 16; uint32_t sr = FS, br = FS * 4;
    fwrite(&a, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f);
    fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); v = frames * 4; fwrite(&v, 4, 1, f);
}

static void wav_put(FILE *f, int32_t l, int32_t r)
{
    int16_t s[2] = {(int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l),
                    (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r)};
    fwrite(s, 2, 2, f);
}

/* signature: sum of |sample| over the whole file, printed for the golden log */
static uint64_t easel_signature(const int32_t *l, uint32_t n)
{
    uint64_t acc = 0;
    uint32_t i;
    for (i = 0; i < n; i++)
        acc += (uint64_t)(l[i] < 0 ? -l[i] : l[i]);
    return acc;
}

static void easel_render_done(const char *wav, uint32_t frames, uint64_t sig)
{
    printf("wrote %s (%u frames, sig %llu)\n", wav, frames, (unsigned long long)sig);
    if (easel_test_failures) {
        printf("%d check(s) failed\n", easel_test_failures);
        return;
    }
}

#endif /* EASEL_COMMON_H */
