/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Random sequencer – xorshift PRNG for stochastic CV.
 */

static uint32_t rand_state = 0xC0FFEEu;

uint32_t easel_seq_random_next(void)
{
    uint32_t s = rand_state;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    rand_state = s;
    return s;
}

void easel_seq_random_set_range(int32_t min, int32_t max, uint32_t step_len)
{
    (void)min; (void)max; (void)step_len;
}
