/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Easel delay: a single-tap delay line with feedback, wet/dry mix, a damped
 * (low-passed) feedback path and a time that is free (ms) or clock-synced
 * (1/4 .. 8/1 of the engine's measured clock period). The ring lives in the
 * pool as int16 (like the Felucca delay line), the math is Q15 fixed-point.
 */
#ifndef EASEL_FX_DELAY_H
#define EASEL_FX_DELAY_H

#include "easel_types.h"

#define EASEL_DELAY_MAX_MS   500u       /* free-running time cap             */
#define EASEL_DELAY_MAX_SAMP 22050u     /* 500 ms at 44.1 kHz: the ring size */

typedef struct {
    int32_t  time_ms;        /* free-running time, 1..EASEL_DELAY_MAX_MS       */
    int32_t  feedback_q15;   /* feedback amount 0..32767                       */
    int32_t  mix_q15;        /* wet amount 0..32767 (0 = the dry, bypassed)    */
    int32_t  damp_q15;       /* feedback low-pass: 0 dark .. 32767 bright      */
    uint8_t  sync_mode;      /* 0 = free (ms), 1 = clock-synced                */
    uint8_t  div_mode;       /* sync division: 0 1/4, 1 1/2, 2 1/1, 3 2/1, 4 4/1, 5 8/1 */
    uint32_t delay_samp;     /* the current delay in samples                   */
    uint32_t write_pos;      /* the ring write head                            */
    int16_t *buf;            /* the int16 ring (the pool buffer)               */
    uint32_t buf_max;        /* the ring size in samples                       */
    int32_t  lp_y;           /* one-pole state of the damped feedback path     */
} easel_fx_delay_state_t;

void    easel_fx_delay_init(easel_fx_delay_state_t *s);
void    easel_fx_delay_set_time_ms(easel_fx_delay_state_t *s, int32_t ms);
void    easel_fx_delay_set_sync(easel_fx_delay_state_t *s, uint8_t mode, uint8_t div);
void    easel_fx_delay_set_clock(easel_fx_delay_state_t *s, uint32_t period_blocks);
void    easel_fx_delay_set_feedback(easel_fx_delay_state_t *s, int32_t q15);
void    easel_fx_delay_set_mix(easel_fx_delay_state_t *s, int32_t q15);
void    easel_fx_delay_set_damp(easel_fx_delay_state_t *s, int32_t q15);
int32_t easel_fx_delay_process(easel_fx_delay_state_t *s, int32_t in);

#endif /* EASEL_FX_DELAY_H */
