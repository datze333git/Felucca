/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Easel delay: one int16 ring (the pool; 500 ms at 44.1 kHz), a damped
 * feedback path (a one-pole low-pass: 0 = dark, the repeats die; 32767 =
 * bright, they stay open), a wet/dry mix and a time that is either free
 * (ms) or clock-synced (1/4 .. 8/1 of the measured clock period). mix == 0
 * bypasses bit-exactly, so an off delay never colors the dry signal.
 */
#include "easel_fx_delay.h"

#include "easel_modules.h"      /* clampi (obv_dsp.h) */

/* the ring: 44 KB, in the pool (zeroed at boot; not in .bss) */
static int16_t delay_buf[EASEL_DELAY_MAX_SAMP] __attribute__((section(".pool")));

/* clock divisions: index -> num/den of one measured clock period */
static const uint8_t delay_div_num[6] = { 1, 1, 1, 2, 4, 8 };
static const uint8_t delay_div_den[6] = { 4, 2, 1, 1, 1, 1 };

/* Q15 multiply that ROUNDS to nearest (as the spring): a plain >> 15 floors
 * toward -inf on negative values and would bias the feedback loop */
static int32_t dly_mul15(int32_t a, int32_t b)
{
    return (int32_t)((((int64_t)a * b) + 16384) >> 15);
}

/* clamp the tap into the ring: at least one sample, never a full lap */
static uint32_t dly_clamp(const easel_fx_delay_state_t *s, uint32_t samp)
{
    if (samp < 1u)
        samp = 1u;
    if (samp >= s->buf_max)
        samp = s->buf_max - 1u;
    return samp;
}

void easel_fx_delay_init(easel_fx_delay_state_t *s)
{
    s->time_ms = 250;
    s->feedback_q15 = 0;
    s->mix_q15 = 0;                     /* the delay starts bypassed */
    s->damp_q15 = 32767;                /* bright repeats */
    s->sync_mode = 0;
    s->div_mode = 2;                    /* clock sync: 1/1 */
    s->write_pos = 0;
    s->buf = delay_buf;
    s->buf_max = EASEL_DELAY_MAX_SAMP;
    s->lp_y = 0;
    easel_fx_delay_set_time_ms(s, s->time_ms);
}

void easel_fx_delay_set_time_ms(easel_fx_delay_state_t *s, int32_t ms)
{
    s->time_ms = clampi(ms, 1, (int32_t)EASEL_DELAY_MAX_MS);
    s->delay_samp = dly_clamp(s, (uint32_t)(((int64_t)s->time_ms * 44100) / 1000));
}

void easel_fx_delay_set_sync(easel_fx_delay_state_t *s, uint8_t mode, uint8_t div)
{
    s->sync_mode = mode > 1u ? 1u : mode;
    s->div_mode = div > 5u ? 5u : div;
    if (s->sync_mode == 0u)
        easel_fx_delay_set_time_ms(s, s->time_ms);      /* free: back to the ms time */
}

void easel_fx_delay_set_clock(easel_fx_delay_state_t *s, uint32_t period_blocks)
{
    uint32_t d;
    if (s->sync_mode == 0u || period_blocks == 0u)
        return;                         /* free-running, or no clock measured yet */
    d = (uint32_t)(((int64_t)period_blocks * CTL * delay_div_num[s->div_mode]) / delay_div_den[s->div_mode]);
    s->delay_samp = dly_clamp(s, d);
}

void easel_fx_delay_set_feedback(easel_fx_delay_state_t *s, int32_t q15)
{
    s->feedback_q15 = clampi(q15, 0, 32767);
}

void easel_fx_delay_set_mix(easel_fx_delay_state_t *s, int32_t q15)
{
    s->mix_q15 = clampi(q15, 0, 32767);
}

void easel_fx_delay_set_damp(easel_fx_delay_state_t *s, int32_t q15)
{
    s->damp_q15 = clampi(q15, 0, 32767);
}

int32_t easel_fx_delay_process(easel_fx_delay_state_t *s, int32_t in)
{
    uint32_t rp;
    int32_t tap, w;

    if (s->mix_q15 <= 0)
        return in;                      /* bypass: the dry stays bit-exact */

    rp = (s->write_pos + s->buf_max - s->delay_samp) % s->buf_max;
    tap = s->buf[rp];                   /* the delayed sample (int16 -> Q15) */

    /* feedback: the tap scaled and damped by a one-pole low-pass; the write
     * is the input plus that feedback, so the repeats decay (and darken) */
    s->lp_y += dly_mul15(dly_mul15(tap, s->feedback_q15) - s->lp_y, s->damp_q15);
    w = clampi(in + s->lp_y, -32767, 32767);
    s->buf[s->write_pos] = (int16_t)w;
    s->write_pos = (s->write_pos + 1u) % s->buf_max;

    /* wet/dry: out = in + (tap - in) * mix (mix 32767 -> the wet alone) */
    return in + dly_mul15(tap - in, s->mix_q15);
}
