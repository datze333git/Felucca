/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * State-variable filter (SVF) – 24 dB low-pass with resonance.
 * Uses OberVave's svf_coef / svf_lp (obv_dsp.h).
 */

#include "../obv_dsp.h"

static svf_coef_t svf_c;
static svf_state_t svf_s;

void easel_filter_init(int32_t cut_q8, int32_t k_q12)
{
    svf_coef(&svf_c, cut_q8, k_q12);
}

int32_t easel_filter_process(int32_t in)
{
    return svf_lp(&svf_c, &svf_s, in);
}

void easel_filter_process_block(easel_sample_t *in_out, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        in_out[i] = easel_filter_process(in_out[i]);
    }
}
