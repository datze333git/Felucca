/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_env.c: renders the ASD envelope with sustain on/off
 * and cycling self-trigger.
 *   build/host/test_easel_env  ->  build/host/test_easel_env.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_env.c"

int main(void)
{
    static int32_t L[CTL], R[CTL];
    easel_env_state_t s;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_env_init(&s);
    easel_env_set_asd(&s, 4000, 8000, 16384);

    f = fopen("build/host/test_easel_env.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        uint32_t step = (uint32_t)(FS / CTL) / 2;       /* 2 triggers/s */
        switch (seg) {
        case 0u: easel_env_set_sustain(&s, 0); easel_env_set_cycle(&s, 0); break;
        case 1u: easel_env_set_sustain(&s, 1); easel_env_set_cycle(&s, 0); break;
        default: easel_env_set_sustain(&s, 0); easel_env_set_cycle(&s, 1); break;
        }
        if (block % step == 0)
            easel_env_trigger(&s);
        for (i = 0; i < CTL; i++) {
            L[i] = easel_env_process(&s);
            R[i] = s.pulse ? 32767 : 0;
            s.pulse = 0;
        }
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_env.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
