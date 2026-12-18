/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Complex (principal) oscillator: triangle/sine/square, V/Oct + linear FM,
 * FM-index attenuverter, hard/soft sync, Q32 phase accumulator.
 *
 * All Q15 audio, Q32 phase. pitch_inc() (obv_dsp.h) maps a Q8 MIDI note to
 * the Q32 phase step per sample at 44.1 kHz.
 */
#include "easel_modules.h"

void easel_osc_init(easel_osc_state_t *s)
{
    s->phase = 0;
    s->inc = pitch_inc(69 << 8);        /* A4 */
    s->fm_index = 0;
    s->fm_att = 0;
    s->am_depth = 0;
    s->wave = 0;
    s->sync_mode = 0;
    s->sync_amt = 0;
    s->prev_sync = 0;
}

void easel_osc_set_pitch(easel_osc_state_t *s, int32_t pitch_q8)
{
    s->inc = pitch_inc(pitch_q8);
}

void easel_osc_set_freq(easel_osc_state_t *s, int32_t hz_q16)
{
    /* hz_q16 / FS * 2^32: 64-bit intermediate, FS from obv_tables */
    uint32_t hz = (uint32_t)hz_q16;
    s->inc = (uint32_t)(((uint64_t)hz << 16) / 44100u);
}

void easel_osc_set_fm(easel_osc_state_t *s, int32_t index_q15, int32_t att_q15)
{
    s->fm_index = clampi(index_q15, 0, 32767);
    s->fm_att = clampi(att_q15, -32768, 32767);
}

void easel_osc_set_am(easel_osc_state_t *s, int32_t depth_q15)
{
    s->am_depth = clampi(depth_q15, 0, 32767);
}

void easel_osc_set_wave(easel_osc_state_t *s, uint8_t wave)
{
    s->wave = wave > 2u ? 2u : wave;    /* 0 tri, 1 sine, 2 square */
}

void easel_osc_set_sync(easel_osc_state_t *s, uint8_t mode)
{
    s->sync_mode = mode > 2u ? 2u : mode;
}

/* triangle from phase, Q15 (-32768..32767) */
static int32_t osc_tri(uint32_t ph)
{
    uint32_t p = ph >> 16;              /* 0..65535, Q16 fraction */
    int32_t v;
    if (p < 32768u)
        v = (int32_t)((p << 2) - 65536u);   /* 4t-1 in Q16 */
    else
        v = (int32_t)(196608u - (p << 2));  /* 3-4t in Q16 */
    return v >> 1;                      /* to Q15 */
}

/* sine from phase via a fixed 4th-order shaping of the triangle:
 * sin(pi/2 * t) ~= t * (1.5706268 - 0.6428571*t^2 + 0.0727286*t^4) */
static int32_t osc_sine(int32_t tri)
{
    int32_t t2 = (int32_t)(((int64_t)tri * tri) >> 15);    /* Q15 t^2 */
    int32_t t4 = (int32_t)(((int64_t)t2 * t2) >> 15);      /* Q15 t^4 */
    int32_t k = 51472
              + (int32_t)(((int64_t)-21067 * t2) >> 15)
              + (int32_t)(((int64_t)2383 * t4) >> 15);
    return (int32_t)(((int64_t)tri * k) >> 15);
}

int32_t easel_osc_process(easel_osc_state_t *s, int32_t fm_cv, int32_t am_cv, int32_t sync_trig)
{
    uint32_t inc;
    int32_t tri, out, amp;
    /* linear FM: index (0..1) * attenuverter (-1..1) * mod CV */
    int32_t fm = (int32_t)(((int64_t)fm_cv * s->fm_index) >> 15);
    fm = (int32_t)(((int64_t)fm * s->fm_att) >> 15);
    /* dev up to +-2 octaves (4x) at full index+att */
    inc = (uint32_t)((int64_t)s->inc + (((int64_t)s->inc * fm) >> 14));
    if (sync_trig && !s->prev_sync) {
        if (s->sync_mode == 1u)
            s->phase = 0;                        /* hard sync */
        else if (s->sync_mode == 2u)
            s->phase = (uint32_t)(((int64_t)s->phase * (32768 - s->sync_amt)) >> 15); /* soft */
    }
    s->prev_sync = sync_trig ? 1u : 0u;
    s->phase += inc;
    tri = osc_tri(s->phase);
    switch (s->wave) {
    case 1u: out = osc_sine(tri); break;
    case 2u: out = (s->phase & 0x80000000u) ? -32768 : 32767; break;   /* square */
    default: out = tri; break;
    }
    /* AM: gain = 1 + am_cv*depth (0..2 at full) */
    if (s->am_depth) {
        amp = 32768 + (int32_t)(((int64_t)am_cv * s->am_depth) >> 15);
        out = (int32_t)(((int64_t)out * amp) >> 15);
    }
    return out;
}

void easel_osc_process_block(easel_osc_state_t *s, const int32_t *fm, const int32_t *am,
                             const int32_t *sync, int32_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        out[i] = easel_osc_process(s, fm ? fm[i] : 0, am ? am[i] : 0, sync ? sync[i] : 0);
}


