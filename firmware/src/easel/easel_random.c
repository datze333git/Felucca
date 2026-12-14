/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Source of Uncertainty: stepped (S&H) + smooth / fluctuating random CV.
 *
 * xorshift PRNG feeds a sample-&-hold output (update on easel_random_clock
 * or at `srate` samples) and a one-pole smoothed output (the "smooth"
 * fluctuation). Both are Q15 bipolar.
 */
#include "easel_modules.h"

void easel_random_init(easel_random_state_t *s)
{
    s->rng = 0xE4E5F4u;
    s->sh = 0;
    s->smooth = 0;
    s->k = 4096;                    /* Q15 ~ 0.125 smoothing */
    s->srate = 1;
    s->cnt = 0;
}

void easel_random_set_smooth(easel_random_state_t *s, int32_t k_q15)
{
    s->k = clampi(k_q15, 0, 32767);
}

void easel_random_set_srate(easel_random_state_t *s, uint8_t div)
{
    s->srate = div ? div : 1u;
}

void easel_random_clock(easel_random_state_t *s)
{
    s->sh = (int32_t)(xorshift(&s->rng) >> 16) - 32768;
}

int32_t easel_random_process(easel_random_state_t *s)
{
    int32_t raw;
    if (--s->cnt == 0) {
        s->cnt = s->srate;
        easel_random_clock(s);
    }
    /* fresh fluctuation every sample, smoothed toward it */
    raw = (int32_t)(xorshift(&s->rng) >> 16) - 32768;
    s->smooth += (int32_t)(((int64_t)(raw - s->smooth) * s->k) >> 15);
    return s->smooth;
}

/* control-rate smooth output only: the S&H is clocked by the engine on clock
 * edges (easel_random_clock), never here */
int32_t easel_random_smooth(easel_random_state_t *s)
{
    int32_t raw = (int32_t)(xorshift(&s->rng) >> 16) - 32768;
    s->smooth += (int32_t)(((int64_t)(raw - s->smooth) * s->k) >> 15);
    return s->smooth;
}

int32_t easel_random_sh(const easel_random_state_t *s)
{
    return s->sh;
}
