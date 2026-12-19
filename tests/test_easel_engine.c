/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for the full Easel engine (M2): wires all §3 modules through
 * the §4 signal chain and renders 4 seconds to a golden WAV.
 *   build/host/test_easel_engine  ->  build/host/easel_full.wav
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

#define SECS 4

#include "../firmware/src/easel/easel_engine.c"

int main(void)
{
    static int32_t L[CTL], R[CTL];
    easel_engine_cfg_t cfg;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    cfg.sample_rate = 44100u;
    cfg.block_size = CTL;
    cfg.nvoices = 1;
    cfg.nparts = 1;

    easel_engine_init(&cfg);

    /* two held notes with a glide between them */
    easel_engine_note_on(60 << 8, 32767);       /* C4 */
    easel_engine_set_param(EASEL_P_FM_DEPTH, 8192);
    easel_engine_set_param(EASEL_P_WAVEFOLDER, 16384);
    easel_engine_set_param(EASEL_P_LPG_DECAY, 20000);

    f = fopen("build/host/easel_full.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        if (block == (uint32_t)(FS / CTL) * 2)
            easel_engine_note_on(72 << 8, 32767);   /* C5: glide */
        if (block == (uint32_t)(FS / CTL) * 3)
            easel_engine_note_off();
        if (block == (uint32_t)(FS / CTL) * 3 + (uint32_t)(FS / CTL) / 2)
            easel_engine_note_on(69 << 8, 20000);   /* A4 again */

        easel_engine_process(L, R, CTL);
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    CHECK(easel_engine_get_ppqn() == 0, "midi ppqn starts 0");
    easel_engine_reset();

    easel_render_done("build/host/easel_full.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
