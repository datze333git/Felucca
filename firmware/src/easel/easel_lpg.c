/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Low-pass gate (LPG) – 24 dB ladder filter with resonance.
 * Uses OberVave's lad_coef/lad_step (obv_dsp.h).
 */

#include "../obv_dsp.h"

static lad_coef_t lpg_c;
static lad_state_t lpg_s;

void easel_lpg_init(int32_t cut, int32_t k10)
{
    lad_coef(&lpg_c, cut, k10);
}

int32_t easel_lpg_process(int32_t in)
{
    return lad_step(&lpg_c, &lpg_s, in);
}
