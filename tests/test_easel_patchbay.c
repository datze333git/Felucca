/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_patchbay.c: renders a few patchbay routes (env ->
 * LPG1 strike, seq CV -> LPG2 cut, inverted random -> master) to audio.
 *   build/host/test_easel_patchbay  ->  build/host/test_easel_patchbay.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"
#include "../firmware/src/easel/easel_dual_lpg.c"
#include "../firmware/src/easel/easel_env.c"
#include "../firmware/src/easel/easel_seq_5step.c"
#include "../firmware/src/easel/easel_inverter.c"
#include "../firmware/src/easel/easel_patchbay.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], src[EASEL_PATCH_SRC_COUNT], dst[EASEL_PATCH_DST_COUNT];
    easel_patchbay_state_t pb;
    easel_env_state_t env;
    easel_seq_5step_state_t seq;
    easel_inverter_state_t inv;
    easel_osc_state_t osc;
    easel_dual_lpg_state_t lpg;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_patchbay_init(&pb);
    easel_env_init(&env);
    easel_env_set_asd(&env, 4000, 6000, 0);
    easel_seq_5step_init(&seq);
    easel_seq_5step_set_run(&seq, 1);
    easel_seq_5step_set_cv(&seq, 0, 0);
    easel_seq_5step_set_cv(&seq, 1, 32767);
    easel_seq_5step_set_cv(&seq, 2, 16384);
    easel_seq_5step_set_cv(&seq, 3, 32767);
    easel_seq_5step_set_cv(&seq, 4, 0);
    easel_inverter_init(&inv);
    easel_osc_init(&osc);
    easel_osc_set_pitch(&osc, 69 << 8);
    easel_dual_lpg_init(&lpg);

    easel_patchbay_set(&pb, EASEL_PATCH_SRC_ENV, EASEL_PATCH_DST_LPG1_STRIKE, 32767);
    easel_patchbay_set(&pb, EASEL_PATCH_SRC_SEQ_CV, EASEL_PATCH_DST_LPG2_CUT, 32767);
    easel_patchbay_set(&pb, EASEL_PATCH_SRC_INV, EASEL_PATCH_DST_WF_DRIVE, 16384);

    f = fopen("build/host/test_easel_patchbay.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        int32_t env_v, seq_v, inv_v, oscb[CTL];
        if (block % ((uint32_t)(FS / CTL)) == 0) {
            easel_env_trigger(&env);
            easel_seq_5step_clock(&seq);
        }
        for (i = 0; i < CTL; i++)
            env_v = easel_env_process(&env);    /* per-sample one-pole */
        seq_v = easel_seq_5step_cv(&seq);
        inv_v = easel_inverter_process(&inv, env_v, seq_v);

        for (i = 0; i < EASEL_PATCH_SRC_COUNT; i++)
            src[i] = 0;
        src[EASEL_PATCH_SRC_ENV] = env_v;
        src[EASEL_PATCH_SRC_SEQ_CV] = seq_v;
        src[EASEL_PATCH_SRC_INV] = inv_v;
        easel_patchbay_process(&pb, src, dst);

        if (dst[EASEL_PATCH_DST_LPG1_STRIKE] > 0)
            easel_dual_lpg_strike(&lpg, 0, dst[EASEL_PATCH_DST_LPG1_STRIKE]);
        if (dst[EASEL_PATCH_DST_LPG2_CUT] > 0)
            easel_dual_lpg_strike(&lpg, 1, dst[EASEL_PATCH_DST_LPG2_CUT]);

        easel_osc_process_block(&osc, 0, 0, 0, oscb, CTL);
        easel_dual_lpg_process_block(&lpg, 0, oscb, L, CTL);
        easel_dual_lpg_process_block(&lpg, 1, oscb, R, CTL);
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_patchbay.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
