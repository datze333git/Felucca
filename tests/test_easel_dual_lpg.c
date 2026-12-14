/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_dual_lpg.c: strikes both LPG channels (VCA, LPF and
 * Combo modes) with a decaying sine burst.
 *   build/host/test_easel_dual_lpg  ->  build/host/test_easel_dual_lpg.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"
#include "../firmware/src/easel/easel_dual_lpg.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], in[CTL];
    easel_dual_lpg_state_t lpg;
    easel_osc_state_t osc;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_dual_lpg_init(&lpg);
    easel_dual_lpg_set_decay(&lpg, 0, 12000);
    easel_dual_lpg_set_decay(&lpg, 1, 8000);
    easel_dual_lpg_set_level(&lpg, 0, 32767);
    easel_dual_lpg_set_level(&lpg, 1, 32767);

    easel_osc_init(&osc);
    easel_osc_set_pitch(&osc, 69 << 8);

    f = fopen("build/host/test_easel_dual_lpg.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        easel_osc_process_block(&osc, 0, 0, 0, in, CTL);
        /* strike both channels at the start of each second */
        if (block % ((uint32_t)(FS * SECS / CTL) / 3u) == 0) {
            easel_dual_lpg_strike(&lpg, 0, 32767);
            easel_dual_lpg_strike(&lpg, 1, 32767);
        }
        switch (seg) {
        case 0u: easel_dual_lpg_set_mode(&lpg, 0, EASEL_LPG_VCA);
                 easel_dual_lpg_set_mode(&lpg, 1, EASEL_LPG_VCA); break;
        case 1u: easel_dual_lpg_set_mode(&lpg, 0, EASEL_LPG_LPF);
                 easel_dual_lpg_set_mode(&lpg, 1, EASEL_LPG_LPF); break;
        default: easel_dual_lpg_set_mode(&lpg, 0, EASEL_LPG_COMBO);
                 easel_dual_lpg_set_mode(&lpg, 1, EASEL_LPG_COMBO); break;
        }
        easel_dual_lpg_process_block(&lpg, 0, in, L, CTL);
        easel_dual_lpg_process_block(&lpg, 1, in, R, CTL);
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_dual_lpg.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
