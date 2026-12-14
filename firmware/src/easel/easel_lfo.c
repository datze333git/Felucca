/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Low‑frequency oscillator (triangle wave) for FM/AM modulation.
 */

static uint32_t lfo_phase = 0;
static uint32_t lfo_inc = 0x00010000u;   /* ~0.2 Hz at 44100 Hz FS, Q32 */

void easel_lfo_set_rate(uint32_t hz_q16)
{
    lfo_inc = hz_q16;
}

/* Returns next LFO sample in Q15 range -32768..32767. */
int32_t easel_lfo_tick(void)
{
    lfo_phase += lfo_inc;
    return (int32_t)((lfo_phase >> 16) - 32768);
}
