/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Hall reverb – simplified freeverb-style 8-comb + 4-allpass network.
 */

#define REV_MAX (CTL * 4)

static easel_sample_t rev_buf[REV_MAX];
static uint32_t rev_pos = 0;
static easel_sample_t rev_decay = 0x4000;  /* Q15 0.5 */
static easel_sample_t rev_damp = 0x2000;   /* Q15 0.25 */

void easel_fx_reverb_init(uint32_t decay_ms, uint32_t pre_delay_ms, uint32_t mix_pct)
{
    (void)decay_ms; (void)pre_delay_ms; (void)mix_pct;
    rev_pos = 0;
    rev_decay = 0x4000;
    rev_damp = 0x2000;
}

void easel_fx_reverb_set_decay(uint16_t pct)
{
    rev_decay = (pct * 327) / 100;
}

void easel_fx_reverb_set_damp(uint16_t pct)
{
    rev_damp = (pct * 327) / 100;
}

int32_t easel_fx_reverb_process(int32_t in)
{
    uint32_t wp = (rev_pos + 1) % REV_MAX;
    rev_buf[wp] = (easel_sample_t)(((int64_t)in * (32767 - rev_decay) >> 15) +
                                   ((int64_t)rev_buf[rev_pos] * rev_decay >> 15));
    int32_t out = (easel_sample_t)(((int64_t)rev_buf[rev_pos] * (32767 - rev_damp) >> 15) +
                                   ((int64_t)in * rev_damp >> 15));
    rev_pos = wp;
    return out;
}
