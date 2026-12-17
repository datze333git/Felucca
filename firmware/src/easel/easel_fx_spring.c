/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Fluffy plate / hall reverb: a Freeverb-style tank. Eight parallel damped
 * comb filters build the tail, four series allpass diffusers smear it into
 * a dense fluff, an input high-pass keeps the deep bass out and a settable
 * pre-delay (0..2048 samples) separates the wet from the dry. The wet is
 * ADDED on top of the full dry path (a send), so raising SPRING never ducks
 * the level. Fits the pi32v2: int16 delay lines, no division, no >64-bit
 * multiply.
 */
#include "easel_modules.h"

/* no string.h on the target: local byte clear */
static void spring_clear(void *p, int n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = 0;
}

/* Q15 multiply that ROUNDS to nearest: a plain >> 15 floors toward -inf on
 * negative values, and that bias accumulates in the comb feedback as a DC
 * offset. Rounding keeps the feedback bias-free. */
static int32_t spr_mul15(int32_t a, int32_t b)
{
    return (int32_t)((((int64_t)a * b) + 16384) >> 15);
}

void easel_fx_spring_init(easel_fx_spring_state_t *s)
{
    static const uint16_t cd[EASEL_SPRING_COMBS] = { 1116u, 1188u, 1277u, 1356u, 1422u, 1491u, 1557u, 1617u };
    static const uint16_t ad[EASEL_SPRING_APS] = { 225u, 341u, 441u, 556u };
    uint8_t i;
    for (i = 0; i < EASEL_SPRING_COMBS; i++) {
        s->dly[i] = cd[i];
        s->pos[i] = 0;
        s->filt[i] = 0;
        s->cbx[i] = 0;
        s->cby[i] = 0;
        spring_clear(s->buf[i], (int)sizeof(s->buf[i]));
    }
    for (i = 0; i < EASEL_SPRING_APS; i++) {
        s->apdly[i] = ad[i];
        s->appos[i] = 0;
        s->abx[i] = 0;
        s->aby[i] = 0;
        spring_clear(s->ap[i], (int)sizeof(s->ap[i]));
    }
    spring_clear(s->prd, (int)sizeof(s->prd));
    s->prpos = 0;
    s->prdly = EASEL_SPRING_PREDLY_DEF;
    s->decay = 28672;
    s->damp = 12288;
    s->mix = 16384;
    s->mix_mod = 0;
    s->hp = 0;
    s->last_in = 0;
    s->dcx = 0;
    s->dcy = 0;
}

void easel_fx_spring_set(easel_fx_spring_state_t *s, int32_t decay_q15, int32_t mix_q15)
{
    s->decay = clampi(decay_q15, 0, 32112);
    s->mix = clampi(mix_q15, 0, 32767);
}

void easel_fx_spring_set_damp(easel_fx_spring_state_t *s, int32_t damp_q15)
{
    s->damp = clampi(damp_q15, 0, 29491);
}

void easel_fx_spring_set_predly(easel_fx_spring_state_t *s, int32_t samples)
{
    s->prdly = (uint32_t)clampi(samples, 0, (int32_t)EASEL_SPRING_PREDLY_MAX);
}

int32_t easel_fx_spring_process(easel_fx_spring_state_t *s, int32_t in)
{
    int32_t wet = 0, pd, x;
    uint8_t i;

    /* input high-pass: a spring / plate does not pass DC or deep bass */
    s->hp = in - s->last_in + spr_mul15(s->hp, 31744);
    s->last_in = in;

    /* pre-delay: a tap so the wet starts a chosen number of samples after the
     * dry (0 = none, up to PREDLY_MAX). The ring buffer keeps the last
     * PREDLY_MAX samples; the read is (write - delay), so a delay of
     * PREDLY_MAX reads the oldest slot (a full buffer ago). */
    if (s->prdly == 0u) {
        pd = s->hp;
    } else {
        pd = s->prd[(s->prpos + EASEL_SPRING_PREDLY_MAX - s->prdly) % EASEL_SPRING_PREDLY_MAX];
    }
    s->prd[s->prpos] = (int16_t)clampi(s->hp, -32767, 32767);
    s->prpos = (s->prpos + 1u) % EASEL_SPRING_PREDLY_MAX;

    /* parallel damped comb filters (one-pole LPF in the feedback loop) */
    for (i = 0; i < EASEL_SPRING_COMBS; i++) {
        uint32_t p = s->pos[i];
        int32_t out = s->buf[i][p];
        int32_t fs = s->filt[i];
        fs = out + spr_mul15(fs - out, s->damp);
        s->filt[i] = fs;
        {   /* DC-block the feedback: the quantized room would otherwise settle
             * on a DC offset that grows with the room gain */
            int32_t fb = fs - s->cbx[i] + spr_mul15(s->cby[i], 32604);
            s->cbx[i] = fs;
            s->cby[i] = fb;
            s->buf[i][p] = (int16_t)clampi(pd + spr_mul15(fb, s->decay), -32767, 32767);
        }
        s->pos[i] = (p + 1u) % s->dly[i];
        wet += out;
    }
    wet >>= 3;

    /* series allpass diffusers (the fluff): +0.5 feedback. The DC blocker in
     * the feedback path keeps the tank's residual offset out of the output:
     * the allpass's DC gain of 1 would otherwise pass it straight through,
     * leaving the output blocker to stall on a small, constant bias. */
    for (i = 0; i < EASEL_SPRING_APS; i++) {
        uint32_t p = s->appos[i];
        int32_t bufout = s->ap[i][p];
        int32_t y = bufout - wet;
        int32_t fb = bufout - s->abx[i] + spr_mul15(s->aby[i], 32440);
        s->abx[i] = bufout;
        s->aby[i] = fb;
        s->ap[i][p] = (int16_t)clampi(wet + ((fb + (fb < 0 ? 1 : 0)) >> 1), -32767, 32767);
        s->appos[i] = (p + 1u) % s->apdly[i];
        wet = y;
    }

    /* remove DC: the quantized tank settles on a small bias; a gentle
     * single-pole high-pass (~70 Hz) takes it out of the wet */
    {
        int32_t t = wet;
        wet = t - s->dcx + spr_mul15(s->dcy, 32440);
        s->dcx = t;
        s->dcy = wet;
    }

    /* send: the full dry plus the wet on top, so SPRING never ducks the level */
    x = clampi(s->mix + s->mix_mod, 0, 32767);
    wet = spr_mul15(wet, x);
    return in + wet;
}

void easel_fx_spring_process_block(easel_fx_spring_state_t *s, const int32_t *in, int32_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        out[i] = easel_fx_spring_process(s, in[i]);
}
