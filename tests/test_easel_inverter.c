/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_inverter.c: renders a sine through the inverter /
 * attenuverter / 2-input mixer with inverting and mixing gains.
 *   build/host/test_easel_inverter  ->  build/host/test_easel_inverter.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"
#include "../firmware/src/easel/easel_inverter.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], a[CTL], b[CTL];
    easel_inverter_state_t inv;
    easel_osc_state_t o1, o2;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_inverter_init(&inv);
    easel_inverter_set(&inv, -32768, 0);        /* invert ch1 */

    easel_osc_init(&o1);
    easel_osc_set_pitch(&o1, 69 << 8);
    easel_osc_init(&o2);
    easel_osc_set_pitch(&o2, 65 << 8);          /* a fourth above */

    f = fopen("build/host/test_easel_inverter.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        easel_osc_process_block(&o1, 0, 0, 0, a, CTL);
        easel_osc_process_block(&o2, 0, 0, 0, b, CTL);
        if (seg == 0u)
            easel_inverter_set(&inv, -32768, 0);        /* pure invert */
        else if (seg == 1u)
            easel_inverter_set(&inv, 16384, 16384);     /* half-and-half mix */
        else
            easel_inverter_set(&inv, 24576, -8192);     /* 0.75 / -0.25 */
        for (i = 0; i < CTL; i++) {
            L[i] = easel_inverter_process(&inv, a[i], b[i]);
            R[i] = L[i];
        }
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_inverter.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
