/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Virtual patchbay: N sources -> M destinations, per-route amount +
 * polarity. dst[j] = sum_i(src[i] * amt[i][j]) with Q15 saturating adds.
 */
#include "easel_modules.h"

void easel_patchbay_init(easel_patchbay_state_t *s)
{
    easel_patchbay_clear(s);
}

/* no string.h on the target: local byte clear */
static void memset_obv(void *p, int v, int n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = (uint8_t)v;
}

void easel_patchbay_clear(easel_patchbay_state_t *s)
{
    uint8_t i;
    for (i = 0; i < EASEL_PATCH_SRC_COUNT; i++)
        memset_obv(s->amt[i], 0, (int32_t)sizeof(s->amt[i]));
}

void easel_patchbay_set(easel_patchbay_state_t *s, uint8_t src, uint8_t dst, int32_t amt_q15)
{
    if (src < EASEL_PATCH_SRC_COUNT && dst < EASEL_PATCH_DST_COUNT)
        s->amt[src][dst] = clampi(amt_q15, -32768, 32767);
}

int32_t easel_patchbay_get(const easel_patchbay_state_t *s, uint8_t src, uint8_t dst)
{
    if (src >= EASEL_PATCH_SRC_COUNT || dst >= EASEL_PATCH_DST_COUNT)
        return 0;
    return s->amt[src][dst];
}

void easel_patchbay_process(const easel_patchbay_state_t *s, const int32_t *src, int32_t *dst)
{
    uint8_t i, j;
    for (j = 0; j < EASEL_PATCH_DST_COUNT; j++) {
        int32_t acc = 0;
        for (i = 0; i < EASEL_PATCH_SRC_COUNT; i++) {
            int32_t a = s->amt[i][j];
            if (a)
                acc += (int32_t)(((int64_t)src[i] * a) >> 15);
        }
        dst[j] = clampi(acc, -32768, 32767);
    }
}
