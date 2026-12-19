/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test for easel_218e.c: renders pitch CV with portamento, pressure,
 * velocity, pulses and the arpeggiator.
 *   build/host/test_easel_218e  ->  build/host/test_easel_218e.wav
 */
#include "easel_common.h"

#define SECS 3

#include "../firmware/src/easel/easel_osc.c"
#include "../firmware/src/easel/easel_218e.c"

int main(void)
{
    static int32_t L[CTL], R[CTL], oscbuf[CTL];
    easel_218e_state_t kb;
    easel_osc_state_t osc;
    FILE *f;
    uint32_t block, total = 0;
    uint64_t sig = 0;
    uint32_t i;

    easel_218e_init(&kb);

    /* PORTA curve regression (quadratic: subtle ~5 ms at 1 %, ~5 s at 100 %).
     * glide_k is the Q24 per-sample slew; larger = faster = shorter glide. */
    {
        uint32_t v, mono = 1;
        int32_t prev;
        easel_218e_set_portamento(&kb, 0);
        CHECKEQ(kb.glide_k, 0, "porta 0: glide off");
        easel_218e_set_portamento(&kb, 1);
        CHECK(kb.glide_k > 10000, "porta 1: fast, subtle glide");
        prev = kb.glide_k;
        for (v = 2; v <= 32767u; v++) {
            easel_218e_set_portamento(&kb, (int32_t)v);
            if (kb.glide_k > prev)
                mono = 0;
            prev = kb.glide_k;
        }
        CHECK(mono, "glide_k never rises with the PORTA knob");
        CHECK(kb.glide_k < 200, "porta 32767: slow, extreme glide");
    }

    easel_218e_set_portamento(&kb, 16384);      /* ~ 1.25 s glide (quadratic) */
    easel_218e_set_pressure(&kb, 8192);

    easel_osc_init(&osc);

    f = fopen("build/host/test_easel_218e.wav", "wb");
    if (!f) { printf("cannot open output\n"); return 1; }
    wav_hdr(f, FRAMES);

    for (block = 0; block < (uint32_t)(FRAMES / CTL); block++) {
        uint32_t seg = block / ((uint32_t)(FS * SECS / CTL) / 3u);
        if (seg == 0u) {
            if (block == 0)
                easel_218e_note_on(&kb, 60 << 8, 32767);      /* C4 */
            if (block == (uint32_t)(FS / CTL) * 2)
                easel_218e_note_on(&kb, 72 << 8, 20000);      /* C5 */
        } else if (seg == 1u) {
            if (block == (uint32_t)(FS / CTL) * 3)
                easel_218e_note_off(&kb);
            easel_218e_set_portamento(&kb, 0);
            if (block == (uint32_t)(FS / CTL) * 4)
                easel_218e_note_on(&kb, 60 << 8, 32767);
        } else {
            /* arpeggiator: hold C E G */
            if (block == (uint32_t)(FS / CTL) * 6) {
                easel_218e_note_on(&kb, 60 << 8, 32767);
                easel_218e_note_on(&kb, 64 << 8, 32767);
                easel_218e_note_on(&kb, 67 << 8, 32767);
                easel_218e_set_arp(&kb, EASEL_ARP_UP);
            }
            if (block % 4 == 0)
                easel_218e_arp_clock(&kb);
        }
        for (i = 0; i < CTL; i++) {
            int32_t pitch = easel_218e_pitch_cv(&kb);
            int32_t pul = easel_218e_pulse(&kb);
            easel_osc_set_pitch(&osc, pitch);
            oscbuf[i] = easel_osc_process(&osc, 0, 0, 0);
            L[i] = oscbuf[i];
            R[i] = pul ? 32767 : (int32_t)(((int64_t)easel_218e_pressure_cv(&kb) * 3) >> 1);
        }
        for (i = 0; i < CTL; i++) {
            wav_put(f, L[i], R[i]);
            sig += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        }
        total += CTL;
    }
    fclose(f);

    easel_render_done("build/host/test_easel_218e.wav", total, sig);
    return easel_test_failures ? 1 : 0;
}
