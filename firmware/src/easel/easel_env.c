/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Envelope Generator: ASD (attack, sustain level, decay) with sustain
 * on/off, self-trigger (cycling), pulse out.
 *
 * One-pole exponential stages: attack toward 1 (Q24 from ENV_K_ATT),
 * hold at sustain (if on), decay to 0 (Q24 from ENV_K_DEC). The pulse
 * is a Q15 spike on trigger, cleared by easel_engine / the host test.
 */
#include "easel_modules.h"

void easel_env_init(easel_env_state_t *s)
{
    s->env = 0;
    s->acc = 0;
    s->k_att = easel_ms_to_k24(5);  /* ~ 5 ms attack */
    s->k_dec = easel_ms_to_k24(80); /* ~ 80 ms decay */
    s->sus = 0;
    s->sus_on = 0;
    s->cycle = 0;
    s->stage = 0;
    s->pulse = 0;
}

void easel_env_set_asd(easel_env_state_t *s, int32_t att_q15, int32_t dec_q15, int32_t sus_q15)
{
    /* Q15 0..32767 -> 1 ms .. 3 s exponential times */
    int32_t att_ms = 1 + (int32_t)(((uint32_t)(att_q15 & 32767) * 2999u) / 32767u);   /* 32-bit: fits */
    int32_t dec_ms = 1 + (int32_t)(((uint32_t)(dec_q15 & 32767) * 2999u) / 32767u);
    s->k_att = easel_ms_to_k24(att_ms);
    s->k_dec = easel_ms_to_k24(dec_ms);
    s->sus = clampi(sus_q15, 0, 32767);
}

void easel_env_set_sustain(easel_env_state_t *s, uint8_t on)
{
    s->sus_on = on ? 1u : 0u;
}

void easel_env_set_cycle(easel_env_state_t *s, uint8_t cycle)
{
    s->cycle = cycle ? 1u : 0u;
}

void easel_env_trigger(easel_env_state_t *s)
{
    s->stage = 1;                   /* attack */
    s->pulse = 32767;
}

/* The state is a Q30 accumulator (env << 15), so a slow stage's tiny step is
 * no longer rounded to zero (E1). Every step moves by at least 1, so a stage
 * always ends. The attack aims at e/(e-1) x full scale (51840), so the time
 * to the top equals the set time constant; the decay is a plain one-pole
 * that ends below -60 dB (env <= 32) and snaps to 0. */
#define ENV_TOP_Q30  (32767 << 15)
#define ENV_AIM_Q30  (51840 << 15)
#define ENV_END_Q30  (32 << 15)

int32_t easel_env_process(easel_env_state_t *s)
{
    int32_t step;
    switch (s->stage) {
    case 1u:                        /* attack -> sustain or decay */
        step = (int32_t)(((int64_t)(ENV_AIM_Q30 - s->acc) * s->k_att) >> 24);
        s->acc += step < 1 ? 1 : step;
        if (s->acc >= ENV_TOP_Q30) {
            s->acc = ENV_TOP_Q30;
            if (s->sus_on && s->sus > 0)
                s->stage = 2;       /* sustain */
            else
                s->stage = 3;       /* decay */
        }
        break;
    case 2u:                        /* sustain: hold (or decay if 0) */
        if (s->sus <= 0)
            s->stage = 3;
        break;
    case 3u:                        /* decay -> idle (or cycle) */
        step = (int32_t)(((int64_t)s->acc * s->k_dec) >> 24);
        s->acc -= step < 1 ? 1 : step;
        if (s->acc <= ENV_END_Q30) {
            s->acc = 0;
            if (s->cycle)
                easel_env_trigger(s);
            else
                s->stage = 0;
        }
        break;
    default:                        /* idle */
        s->acc = 0;
        break;
    }
    s->env = s->acc >> 15;
    return s->env;
}
