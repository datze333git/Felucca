/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_random.c: renders the S&H (stepped) and smooth
 * random outputs.
 *   build/host/test_easel_random  ->  build/host/test_easel_random.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_random.c"

int main(void)
{
    static int32_t L[CTL], R[CTL];
    easel_random_state_t s;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_random_init(&s);
    easel_random_set_smooth(&s, 2048);
    easel_random_set_srate(&s, 64);         /* S&H every 64 samples */

    f = fopen("build/host/test_easel_random.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        for (i = 0; i < CTL; i++) {
            L[i] = easel_random_sh(&s);          /* stepped (held) */
            R[i] = easel_random_process(&s);     /* smooth fluctuation */
        }
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_random.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
