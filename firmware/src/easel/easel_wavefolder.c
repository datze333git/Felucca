/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Multi-stage asymmetric diode-style wavefolder. The TIMBRE knob is the gain
 * into the fold rails (x1 at no drive, x8 at full): the folds themselves run
 * at fixed rails that step a hair lower per stage (the diode stack of the
 * originals), so the folded output stays at the dry's level and the morph is
 * a pure timbre blend. A symmetry control skews the rails, a pre-fold offset
 * biases the folded path only (never the dry), and a morph walks
 * dry -> folded -> saw/square.
 */
#include "easel_modules.h"

void easel_wavefolder_init(easel_wavefolder_state_t *s)
{
    s->drive = 0;
    s->symmetry = 0;
    s->offset = 0;
    s->morph = 0;
    s->wave = 0;
    s->dcx = 0;
    s->dcy = 0;
}

void easel_wavefolder_set_timbre(easel_wavefolder_state_t *s, int32_t drive_q15)
{
    s->drive = clampi(drive_q15, 0, 32767);
}

void easel_wavefolder_set_symmetry(easel_wavefolder_state_t *s, int32_t sym_q15)
{
    s->symmetry = clampi(sym_q15, -32768, 32767);
}

void easel_wavefolder_set_offset(easel_wavefolder_state_t *s, int32_t off_q15)
{
    s->offset = clampi(off_q15, -32768, 32767);
}

void easel_wavefolder_set_morph(easel_wavefolder_state_t *s, int32_t morph_q15, uint8_t wave)
{
    s->morph = clampi(morph_q15, 0, 32767);
    s->wave = wave ? 1u : 0u;
}

/* one diode fold: reflect |x| > th about th (th > 0) */
static int32_t wf_fold(int32_t x, int32_t th)
{
    if (x > th)  return th + th - x;
    if (x < -th) return -th - th - x;
    return x;
}

int32_t easel_wavefolder_process(easel_wavefolder_state_t *s, int32_t in)
{
    /* drive: gain into the fold rails, Q8.8 (x1 at no drive .. x8 at full).
     * A hotter input crosses the rails more often per cycle: the fold depth,
     * and with it the harmonics, rises with TIMBRE while the level stays. */
    int32_t g = 256 + (int32_t)(((int64_t)s->drive * 1792) >> 15);
    int32_t x = (int32_t)(((int64_t)(in + s->offset) * g) >> 8);
    int32_t lim = 32768, thp, thn, folded, dry, target, out, i;
    int32_t m = s->morph;

    /* the fold pair converges well below 4 rails; clamp the driven input so
     * a full-scale wave at max drive cannot outrun the four stages */
    x = clampi(x, -196608, 196608);

    /* four fold stages at fixed rails (7/8 lower each stage: the stack) */
    folded = x;
    for (i = 0; i < 4; i++) {
        thp = lim + (int32_t)(((int64_t)lim * s->symmetry) >> 16);   /* +sym folds pos harder */
        thn = lim - (int32_t)(((int64_t)lim * s->symmetry) >> 16);
        folded = wf_fold(folded, thp > 64 ? thp : 64);
        folded = wf_fold(folded, thn > 64 ? thn : 64);
        lim = (lim * 7) >> 3;
    }
    folded = (folded * 3) >> 1;                     /* regain: level with the dry */
    {   /* the fold bias folds asymmetrically: take the DC it leaves out of the
         * folded path (rounding Q15, so the blocker cannot stall on a bias) */
        int32_t t = folded;
        folded = t - s->dcx + (int32_t)((((int64_t)s->dcy * 32675) + 16384) >> 15);
        s->dcx = t;
        s->dcy = folded;
    }
    folded = clampi(sat_knee(folded), -32768, 32767);

    /* the dry path is the clean signal: the offset is a fold bias only, so it
     * never rides a DC offset into the chain */
    dry = clampi(in, -32768, 32767);
    if (m < 16384) {                        /* dry -> folded, fast at the start */
        int32_t me = 16384 - (int32_t)((((16384 - m) * (16384 - m))) >> 14);
        out = dry + (int32_t)(((int64_t)(folded - dry) * me) >> 14);
    } else {                                /* folded -> saw / square */
        if (s->wave == 0u)                  /* saw: softclipped drive */
            target = softclip((int32_t)(((int64_t)in * 3) >> 1));
        else                                /* square: sign */
            target = in >= 0 ? 32767 : -32768;
        m -= 16384;
        out = folded + (int32_t)(((int64_t)(target - folded) * (m << 1)) >> 15);
    }
    return out;
}

void easel_wavefolder_process_block(easel_wavefolder_state_t *s, const int32_t *in, int32_t *out, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        out[i] = easel_wavefolder_process(s, in[i]);
}

