/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_seq_5step.c: renders the 5-step CV and stage pulses
 * in seq / random / addressable modes.
 *   build/host/test_easel_seq_5step  ->  build/host/test_easel_seq_5step.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_seq_5step.c"

int main(void)
{
    static int32_t L[CTL], R[CTL];
    easel_seq_5step_state_t s;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_seq_5step_init(&s);
    easel_seq_5step_set_run(&s, 1);
    easel_seq_5step_set_length(&s, 5);
    easel_seq_5step_set_cv(&s, 0, 0);
    easel_seq_5step_set_cv(&s, 1, 8192);
    easel_seq_5step_set_cv(&s, 2, 16384);
    easel_seq_5step_set_cv(&s, 3, 24576);
    easel_seq_5step_set_cv(&s, 4, 32767);

    f = fopen("build/host/test_easel_seq_5step.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        switch (seg) {
        case 0u: easel_seq_5step_set_mode(&s, EASEL_SEQ_MODE_SEQ); break;
        case 1u: easel_seq_5step_set_mode(&s, EASEL_SEQ_MODE_RAND); break;
        default:
            easel_seq_5step_set_mode(&s, EASEL_SEQ_MODE_ADDR);
            easel_seq_5step_set_addr(&s, (uint8_t)((block / (uint32_t)(FS * SECS / CTL)) & 3u));
            break;
        }
        /* clock every block: 4 steps/second */
        easel_seq_5step_clock(&s);
        for (i = 0; i < CTL; i++) {
            int32_t cv = easel_seq_5step_cv(&s);
            int32_t pl = s.pulse ? 32767 : 0;
            L[i] = cv;
            R[i] = pl;
            s.pulse = 0;
        }
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_seq_5step.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
