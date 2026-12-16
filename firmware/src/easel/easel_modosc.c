/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Modulation oscillator: audio / LFO ranges, tri/saw/sq. Its output feeds
 * the complex oscillator's FM and AM inputs and the wavefolder drive.
 */
#include "easel_modules.h"

void easel_modosc_init(easel_modosc_state_t *s)
{
    s->phase = 0;
    s->inc = pitch_inc(69 << 8);        /* A4 */
    s->wave = 0;
    s->range = 0;
}

void easel_modosc_set_freq(easel_modosc_state_t *s, int32_t hz_q16)
{
    uint32_t hz = (uint32_t)hz_q16;
    s->inc = (uint32_t)(((uint64_t)hz << 16) / 44100u);
}

void easel_modosc_set_pitch(easel_modosc_state_t *s, int32_t pitch_q8)
{
    s->inc = pitch_inc(pitch_q8);       /* V/Oct: the mod osc tracks the keyboard */
}

void easel_modosc_set_wave(easel_modosc_state_t *s, uint8_t wave)
{
    s->wave = wave > 2u ? 2u : wave;
}

void easel_modosc_set_range(easel_modosc_state_t *s, uint8_t range)
{
    s->range = range ? 1u : 0u;
}

int32_t easel_modosc_process(easel_modosc_state_t *s)
{
    int32_t v;
    s->phase += s->inc;
    switch (s->wave) {
    case 0u: {                          /* triangle */
        uint32_t p = s->phase >> 16;
        if (p < 32768u)
            v = (int32_t)((p << 2) - 65536u);
        else
            v = (int32_t)(196608u - (p << 2));
        v >>= 1;
        break;
    }
    case 1u:                            /* saw */
        v = (int32_t)(s->phase >> 16) - 32768;
        break;
    default:                            /* square */
        v = (s->phase & 0x80000000u) ? -32768 : 32767;
        break;
    }
    return v;
}

void easel_modosc_process_block(easel_modosc_state_t *s, int32_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        out[i] = easel_modosc_process(s);
}
