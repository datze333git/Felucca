/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * CV inverter / attenuverter / 2-input mixer: out = in1*g1 + in2*g2,
 * gains are Q15 bipolar (-1 .. +1).
 */
#include "easel_modules.h"

void easel_inverter_init(easel_inverter_state_t *s)
{
    s->g1 = 0;
    s->g2 = 0;
}

void easel_inverter_set(easel_inverter_state_t *s, int32_t g1_q15, int32_t g2_q15)
{
    s->g1 = clampi(g1_q15, -32768, 32767);
    s->g2 = clampi(g2_q15, -32768, 32767);
}

int32_t easel_inverter_process(easel_inverter_state_t *s, int32_t in1, int32_t in2)
{
    int32_t a = (int32_t)(((int64_t)in1 * s->g1) >> 15);
    int32_t b = (int32_t)(((int64_t)in2 * s->g2) >> 15);
    return clampi(a + b, -32768, 32767);
}
