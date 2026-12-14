/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Multi-stage asymmetric diode-style wavefolder: 4 folding stages with
 * shrinking thresholds, a symmetry control (asymmetric reflection), a
 * pre-fold offset, and a morph from dry -> folded -> saw/square.
 */
#include "easel_modules.h"

void easel_wavefolder_init(easel_wavefolder_state_t *s)
{
    s->drive = 0;
    s->symmetry = 0;
    s->offset = 0;
    s->morph = 0;
    s->wave = 0;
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
    s->offset = off_q15;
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
    int32_t x = in + s->offset;
    /* base threshold: 8192 at no drive -> ~2048 at full drive */
    int32_t thr = 8192 - ((int32_t)(((int64_t)s->drive * 6144) >> 15));
    int32_t thp, thn, i, folded, dry, target, out;
    int32_t m = s->morph;

    /* asymmetric thresholds from the symmetry knob */
    thp = thr + ((int32_t)(((int64_t)thr * s->symmetry) >> 16));   /* +sym folds pos harder */
    thn = thr - ((int32_t)(((int64_t)thr * s->symmetry) >> 16));

    folded = x;
    for (i = 0; i < 4; i++) {
        folded = wf_fold(folded, thp > 64 ? thp : 64);
        folded = wf_fold(folded, thn > 64 ? thn : 64);
        folded = (int32_t)(((int64_t)folded * 3) >> 1);   /* regain between stages */
        thp >>= 1;
        thn >>= 1;
    }

    dry = x;
    if (m < 16384) {                        /* dry -> folded */
        out = dry + (int32_t)(((int64_t)(folded - dry) * (m << 1)) >> 15);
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

