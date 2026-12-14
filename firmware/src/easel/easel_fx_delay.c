/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Simple single‑sample delay line (feedback, mix, max 2×CTL samples).
 */

#define DELAY_MAX (CTL * 2)

static easel_sample_t delay_buf[DELAY_MAX];
static uint32_t delay_pos = 0;
static easel_sample_t feedback = 0;
static easel_sample_t mix = 0x7FFF;  /* 1.0 Q15 */

void easel_fx_delay_init(uint32_t max_ms, uint32_t feedback_pct, uint32_t mix_pct)
{
    (void)max_ms; (void)feedback_pct; (void)mix_pct;
    delay_pos = 0;
    feedback = 0;
    mix = 0x7FFF;
}

void easel_fx_delay_set_feedback(int16_t pct)
{
    feedback = (pct * 327) / 100;  /* map %->Q15 approx */
}

void easel_fx_delay_set_mix(int16_t pct)
{
    mix = (pct * 327) / 100;
}

int32_t easel_fx_delay_process(int32_t in)
{
    uint32_t write_pos = (delay_pos + 1) % DELAY_MAX;
    delay_buf[write_pos] = (easel_sample_t)((int64_t)in * mix >> 15 |
                                          (int64_t)delay_buf[delay_pos] * feedback >> 15);
    int32_t out = (easel_sample_t)(((int64_t)delay_buf[delay_pos] * mix >> 15) |
                                  ((int64_t)in * (32767 - mix) >> 15));
    delay_pos = write_pos;
    return out;
}
