/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_modosc.c: renders the mod oscillator's tri / saw /
 * square at audio and LFO rates.
 *   build/host/test_easel_modosc  ->  build/host/test_easel_modosc.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_modosc.c"

int main(void)
{
    static int32_t L[CTL], R[CTL];
    easel_modosc_state_t s;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_modosc_init(&s);
    easel_modosc_set_freq(&s, 220 << 16);       /* 220 Hz */
    easel_modosc_set_wave(&s, 0);               /* tri */

    f = fopen("build/host/test_easel_modosc.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        switch (seg) {                          /* 1 s of tri, saw, square */
        case 0u: easel_modosc_set_wave(&s, 0); break;
        case 1u: easel_modosc_set_wave(&s, 1); break;
        default: easel_modosc_set_wave(&s, 2); break;
        }
        easel_modosc_process_block(&s, L, CTL);
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], L[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_modosc.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
