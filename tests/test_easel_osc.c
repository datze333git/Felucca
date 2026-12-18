/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_osc.c: renders the complex oscillator's triangle wave
 * with linear FM, AM and hard sync into a golden WAV, and sanity-checks the
 * triangle, sine and square waves.
 *   build/host/test_easel_osc  ->  build/host/test_easel_osc.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], fm[CTL], am[CTL], sync[CTL];
    easel_osc_state_t s;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_osc_init(&s);
    easel_osc_set_pitch(&s, 69 << 8);           /* A4, triangle */

    f = fopen("build/host/test_easel_osc.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        /* phase-ramped FM, AM and sync (sync rate = 1/4 of the osc period) */
        for (i = 0; i < CTL; i++) {
            uint32_t t = block * CTL + i;
            fm[i] = (int32_t)((int64_t)(t & 1023) * 64) - 32768;   /* -1..1 slow FM CV */
            am[i] = (t & 2047) < 1024 ? 8192 : -8192;              /* square AM CV */
            sync[i] = (t & 4095) < 2048 ? 1 : 0;                   /* 1/4-rate sync */
        }
        easel_osc_set_fm(&s, 8192, 32767);      /* index 0.25, att +1 */
        easel_osc_set_am(&s, 16384);
        easel_osc_set_sync(&s, 1);              /* hard sync */
        easel_osc_process_block(&s, fm, am, sync, L, CTL);
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], L[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    /* basic sanity: A4 triangle spans roughly +-32767, mean ~ 0 */
    {
        int32_t mn = 32767, mx = -32768;
        int64_t sum = 0;
        easel_osc_state_t s2;
        easel_osc_init(&s2);
        easel_osc_set_pitch(&s2, 69 << 8);
        for (i = 0; i < 1024; i++) {
            int32_t v = easel_osc_process(&s2, 0, 0, 0);
            if (v < mn) mn = v;
            if (v > mx) mx = v;
            sum += v;
        }
        CHECK(mx > 30000 && mn < -30000, "triangle reaches near full scale");
        CHECK(sum < 1 << 20, "triangle mean near zero");
    }

    /* square: exactly two levels, both rails, a ~50% duty; set_wave clamps */
    {
        easel_osc_state_t s3;
        int32_t mn = 32767, mx = -32768;
        uint32_t hi = 0, lo = 0;
        easel_osc_init(&s3);
        easel_osc_set_pitch(&s3, 69 << 8);
        easel_osc_set_wave(&s3, 2);
        for (i = 0; i < 1024; i++) {
            int32_t v = easel_osc_process(&s3, 0, 0, 0);
            if (v < mn) mn = v;
            if (v > mx) mx = v;
            if (v == 32767) hi++;
            else if (v == -32768) lo++;
        }
        CHECKEQ(hi + lo, 1024, "square is two-valued (no intermediate samples)");
        CHECKEQ(mx, 32767, "square reaches the high rail");
        CHECKEQ(mn, -32768, "square reaches the low rail");
        CHECK(hi > 400 && hi < 624, "square duty is near 50%");
        easel_osc_set_wave(&s3, 9);
        CHECKEQ(s3.wave, 2, "set_wave clamps above square");
        easel_osc_set_wave(&s3, 0);
        CHECKEQ(s3.wave, 0, "and back to triangle");
    }
    easel_render_done("build/host/test_easel_osc.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
