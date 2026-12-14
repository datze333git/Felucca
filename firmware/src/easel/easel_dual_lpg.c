/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Dual 292-style low-pass gate: vactrol nonlinear response, modes
 * LPF / VCA / Combo. ch1 carries the complex osc, ch2 the mod osc / aux.
 *
 * The vactrol is a one-pole exponential envelope (Q24 per-sample decay from
 * ENV_K_DEC): on strike it snaps to the strike velocity, then decays. The
 * LPF cutoff tracks the envelope (Q8 semitones), the VCA gain is the
 * envelope, Combo does both. The ladder filter is obv_dsp's lad_*.
 */
#include "easel_modules.h"

void easel_dual_lpg_init(easel_dual_lpg_state_t *s)
{
    uint8_t ch;
    for (ch = 0; ch < 2; ch++) {
        easel_lpg_ch_t *c = &s->ch[ch];
        c->env = 0;
        c->acc = 0;
        c->cut_mod = 0;
        c->peak = 0;
        c->struck = 0;
        c->mode = EASEL_LPG_COMBO;
        c->k_dec = easel_ms_to_k24(80); /* ~ 80 ms vactrol decay */
        c->cut_base = 45 << 8;          /* ~ 370 Hz */
        c->cut_range = (85 << 8) - (45 << 8);
        c->level = 32767;
        lad_coef(&c->ladc, c->cut_base, 512);
        c->lads.s[0] = c->lads.s[1] = c->lads.s[2] = c->lads.s[3] = 0;
    }
}

void easel_dual_lpg_strike(easel_dual_lpg_state_t *s, uint8_t ch, int32_t vel_q15)
{
    easel_lpg_ch_t *c = &s->ch[ch & 1u];
    c->peak = clampi(vel_q15, 0, 32767);
    c->env = c->peak;
    c->acc = c->peak << 15;
    c->struck = 1;
}

void easel_dual_lpg_set_mode(easel_dual_lpg_state_t *s, uint8_t ch, easel_lpg_mode_t mode)
{
    s->ch[ch & 1u].mode = mode > EASEL_LPG_COMBO ? EASEL_LPG_COMBO : mode;
}

void easel_dual_lpg_set_decay(easel_dual_lpg_state_t *s, uint8_t ch, int32_t decay_q15)
{
    /* Q15 0..32767 -> 10 ms .. 3 s exponential vactrol decay */
    int32_t ms = 10 + (int32_t)(((uint32_t)(decay_q15 & 32767) * 2990u) / 32767u);   /* 32-bit: fits */
    s->ch[ch & 1u].k_dec = easel_ms_to_k24(ms);
}

void easel_dual_lpg_set_level(easel_dual_lpg_state_t *s, uint8_t ch, int32_t level_q15)
{
    s->ch[ch & 1u].level = clampi(level_q15, 0, 32767);
}

int32_t easel_dual_lpg_process(easel_dual_lpg_state_t *s, uint8_t ch, int32_t in)
{
    easel_lpg_ch_t *c = &s->ch[ch & 1u];
    int32_t cut, filtered, out;

    if (c->struck) {                    /* Q30 accumulator: slow decays no longer stall (E2) */
        int32_t step = (int32_t)(((int64_t)c->acc * c->k_dec) >> 24);
        c->acc -= step < 1 ? 1 : step;
        if (c->acc <= (32 << 15))
            c->acc = 0, c->struck = 0;
        c->env = c->acc >> 15;
    }

    switch (c->mode) {
    case EASEL_LPG_VCA:
        out = (int32_t)(((int64_t)in * c->env) >> 15);
        break;
    case EASEL_LPG_LPF: {
        cut = c->cut_base + c->cut_mod + (int32_t)(((int64_t)c->cut_range * c->env) >> 15);
        lad_coef(&c->ladc, cut, 512);
        out = lad_step(&c->ladc, &c->lads, in);
        break;
    }
    default: {                          /* combo: filter then VCA */
        cut = c->cut_base + c->cut_mod + (int32_t)(((int64_t)c->cut_range * c->env) >> 15);
        lad_coef(&c->ladc, cut, 512);
        filtered = lad_step(&c->ladc, &c->lads, in);
        out = (int32_t)(((int64_t)filtered * c->env) >> 15);
        break;
    }
    }
    out = (int32_t)(((int64_t)out * c->level) >> 15);
    return out;
}

void easel_dual_lpg_process_block(easel_dual_lpg_state_t *s, uint8_t ch,
                                  const int32_t *in, int32_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        out[i] = easel_dual_lpg_process(s, ch, in[i]);
}
