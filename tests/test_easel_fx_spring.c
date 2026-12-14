/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_fx_spring.c: renders a decaying burst through the
 * spring reverb (comb tank) with rising wet mix.
 *   build/host/test_easel_fx_spring  ->  build/host/test_easel_fx_spring.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"
#include "../firmware/src/easel/easel_fx_spring.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], in[CTL];
    easel_fx_spring_state_t spring;
    easel_osc_state_t osc;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_fx_spring_init(&spring);
    easel_fx_spring_set(&spring, 24576, 8192);
    easel_osc_init(&osc);
    easel_osc_set_pitch(&osc, 69 << 8);

    f = fopen("build/host/test_easel_fx_spring.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        easel_osc_process_block(&osc, 0, 0, 0, in, CTL);
        /* gate the oscillator into short bursts */
        if (block % ((uint32_t)(FS * 2 / CTL)) < (uint32_t)(FS / 4 / CTL)) {
            for (i = 0; i < CTL; i++)
                in[i] = (int32_t)(((int64_t)in[i] * 3) >> 1);
        } else {
            for (i = 0; i < CTL; i++)
                in[i] = 0;
        }
        if (seg == 1u)
            easel_fx_spring_set(&spring, 28672, 16384);
        else if (seg == 2u)
            easel_fx_spring_set(&spring, 28672, 24576);
        easel_fx_spring_process_block(&spring, in, L, CTL);
        for (i = 0; i < CTL; i++)
            R[i] = in[i];                       /* dry on the right */
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_fx_spring.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
