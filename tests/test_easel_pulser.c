/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_pulser.c: renders internal-rate and MIDI-clock
 * synced trigger pulses.
 *   build/host/test_easel_pulser  ->  build/host/test_easel_pulser.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_pulser.c"

int main(void)
{
    static int32_t L[CTL], R[CTL];
    easel_pulser_state_t s;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_pulser_init(&s);
    easel_pulser_set_rate(&s, 125);                 /* 8 Hz */
    easel_pulser_set_run(&s, 1);

    f = fopen("build/host/test_easel_pulser.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        if (seg == 1u) {
            /* MIDI sync: 24 clocks / quarter at 120 BPM = 2 Hz quarter,
             * div 12 -> 4 Hz pulses */
            easel_pulser_set_sync(&s, 1, 12);
            for (i = 0; i < CTL; i++) {
                if (i % ((uint32_t)(FS * 60 / (120 * 24)) / 4) == 0)
                    easel_pulser_midi_clock(&s);
                L[i] = easel_pulser_process(&s);
                R[i] = L[i];
            }
        } else {
            easel_pulser_set_sync(&s, 0, 12);
            for (i = 0; i < CTL; i++) {
                L[i] = easel_pulser_process(&s);
                R[i] = L[i];
            }
        }
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_pulser.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
