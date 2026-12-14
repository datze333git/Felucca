/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Lightweight spring-reverb emulation: 4 short comb delays with in-loop
 * damping (the spring's few metallic partials) summed with the dry path.
 * Fits the pi32v2 budget: no multiplies larger than 64-bit, small int16
 * delay lines, no division.
 */
#include "easel_modules.h"

/* no string.h on the target: local byte clear */
static void spring_clear(void *p, int n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = 0;
}

void easel_fx_spring_init(easel_fx_spring_state_t *s)
{
    static const uint16_t dly[EASEL_SPRING_COMBS] = { 443u, 587u, 751u, 907u };
    uint8_t i;
    for (i = 0; i < EASEL_SPRING_COMBS; i++) {
        s->dly[i] = dly[i];
        s->pos[i] = 0;
        spring_clear(s->buf[i], (int)sizeof(s->buf[i]));
    }
    s->decay = 24576;               /* Q15 ~ 0.75 feedback */
    s->damp = 8192;                 /* Q15 ~ 0.25 damping */
    s->mix = 16384;                 /* Q15 ~ 0.5 wet */
    s->mix_mod = 0;
    s->lp = 0;
    s->hp = 0;
    s->last_in = 0;
}

void easel_fx_spring_set(easel_fx_spring_state_t *s, int32_t decay_q15, int32_t mix_q15)
{
    s->decay = clampi(decay_q15, 0, 32767);
    s->mix = clampi(mix_q15, 0, 32767);
}

int32_t easel_fx_spring_process(easel_fx_spring_state_t *s, int32_t in)
{
    int32_t wet = 0, dry, out;
    uint8_t i;

    /* input high-pass: springs do not pass DC / deep bass */
    s->hp = in - s->last_in + (int32_t)(((int64_t)s->hp * 32768 >> 15) - ((int64_t)s->hp * 20480 >> 15));
    s->last_in = in;

    for (i = 0; i < EASEL_SPRING_COMBS; i++) {
        uint32_t p = s->pos[i];
        int32_t r = s->buf[i][p];
        int32_t fb = r + (int32_t)(((int64_t)(s->hp - r) * s->damp) >> 15);   /* damped */
        s->buf[i][p] = (int16_t)clampi(s->hp + (int32_t)(((int64_t)fb * s->decay) >> 15), -32767, 32767);
        s->pos[i] = (p + 1u) % s->dly[i];
        wet += r;
    }
    wet >>= 2;                      /* average of the combs */

    {
        int32_t mix = clampi(s->mix + s->mix_mod, 0, 32767);    /* patchbay SPR destination */
        dry = (int32_t)(((int64_t)in * (32767 - mix)) >> 15);
        wet = (int32_t)(((int64_t)wet * mix) >> 15);
    }
    out = dry + wet;
    return out;
}

void easel_fx_spring_process_block(easel_fx_spring_state_t *s, const int32_t *in, int32_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        out[i] = easel_fx_spring_process(s, in[i]);
}
