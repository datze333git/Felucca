/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * 5-step Sequential Voltage Source: 3..5 stages, per-step CV, stage
 * pulses, seq / random / addressable modes.
 */
#include "easel_modules.h"

void easel_seq_5step_init(easel_seq_5step_state_t *s)
{
    uint8_t i;
    s->nsteps = 5;
    s->mode = EASEL_SEQ_MODE_SEQ;
    s->pos = 0;
    s->addr = 0;
    for (i = 0; i < 5; i++)
        s->cv[i] = 0;
    s->rng = 0xC0FFEEu;
    s->pulse = 0;
    s->running = 0;
}

void easel_seq_5step_set_length(easel_seq_5step_state_t *s, uint8_t n)
{
    s->nsteps = n < 3u ? 3u : (n > 5u ? 5u : n);
    if (s->pos >= s->nsteps)
        s->pos = 0;
    if (s->addr >= s->nsteps)
        s->addr = (uint8_t)(s->nsteps - 1u);
}

void easel_seq_5step_set_cv(easel_seq_5step_state_t *s, uint8_t step, int32_t cv_q15)
{
    if (step < 5u)
        s->cv[step] = cv_q15;
}

void easel_seq_5step_set_mode(easel_seq_5step_state_t *s, easel_seq_5step_mode_t mode)
{
    s->mode = mode > EASEL_SEQ_MODE_ADDR ? EASEL_SEQ_MODE_ADDR : mode;
}

void easel_seq_5step_set_addr(easel_seq_5step_state_t *s, uint8_t step)
{
    s->addr = step % 5u;
}

void easel_seq_5step_set_run(easel_seq_5step_state_t *s, uint8_t run)
{
    s->running = run ? 1u : 0u;
}

void easel_seq_5step_reset(easel_seq_5step_state_t *s)
{
    s->pos = 0;
    s->pulse = 0;
}

int32_t easel_seq_5step_clock(easel_seq_5step_state_t *s)
{
    if (!s->running)
        return 0;
    switch (s->mode) {
    case EASEL_SEQ_MODE_RAND: {         /* never the same step twice in a row */
        uint32_t r = xorshift(&s->rng) % (uint32_t)(s->nsteps - 1u);
        s->pos = (uint8_t)(r >= s->pos ? r + 1u : r);
        break;
    }
    case EASEL_SEQ_MODE_ADDR:
        s->pos = s->addr;
        break;
    default:
        s->pos++;
        if (s->pos >= s->nsteps)
            s->pos = 0;
        break;
    }
    s->pulse = 32767;
    return s->pulse;
}

int32_t easel_seq_5step_cv(const easel_seq_5step_state_t *s)
{
    return s->cv[s->pos];
}
