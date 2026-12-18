/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_wavefolder.c: drives a sine through the fold at
 * increasing drive (fully folded = the default patch, then dry for
 * reference) and through the morph (dry -> folded -> square).
 *   build/host/test_easel_wavefolder  ->  build/host/test_easel_wavefolder.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"
#include "../firmware/src/easel/easel_wavefolder.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], in[CTL];
    easel_wavefolder_state_t wf;
    easel_osc_state_t osc;
    FILE *f;
    uint32_t block, total = 0, sb;
    uint64_t sig = 0;
    uint32_t i;

    easel_wavefolder_init(&wf);
    easel_wavefolder_set_morph(&wf, 0, 0);
    easel_osc_init(&osc);
    easel_osc_set_pitch(&osc, 69 << 8);

    f = fopen("build/host/test_easel_wavefolder.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    sb = (uint32_t)(FS * SECS / CTL) / 3u;                 /* blocks per section */
    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        /* 1st: rising drive, fully folded (the default patch); 2nd: the same
         * sweep dry, for reference; 3rd: morph dry -> folded -> square */
        uint32_t sec = block / sb, sblk = block - sec * sb;
        easel_osc_process_block(&osc, 0, 0, 0, in, CTL);
        if (sec < 2u) {
            easel_wavefolder_set_timbre(&wf, (int32_t)(((int64_t)sblk * 32767) / (int32_t)sb));
            easel_wavefolder_set_morph(&wf, sec == 0u ? 16384 : 0, 0);
        } else {
            easel_wavefolder_set_timbre(&wf, 20000);
            easel_wavefolder_set_morph(&wf, (int32_t)(((int64_t)sblk * 32767) / (int32_t)sb), 1);
        }
        easel_wavefolder_process_block(&wf, in, L, CTL);
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], L[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_wavefolder.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
