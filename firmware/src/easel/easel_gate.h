/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Easel output gate with a release tail (RC2).
 *
 * The output is muted while nothing plays, so a stopped Pulser gives silence and no noise floor. RC1 closed the
 * gate in the block after the last key / MIDI note / Pulser / arp gate went away, which cut the decay of the LPG,
 * the spring and the delay. Now the source condition ("active") only OPENS the gate. After the last source is gone
 * the gate stays open until the output has stayed below EASEL_GATE_FLOOR for EASEL_GATE_QUIET_BLOCKS blocks (about
 * 46 ms), or EASEL_GATE_MAX_BLOCKS blocks (about 10 s) have passed (safety: a DC offset or a self-oscillating patch
 * cannot hold the output open for ever). The closing block is faded out linearly, so no click.
 *
 * One writer: audio_block() in the audio ISR (the state is private to it). "active" is a plain word set by the main
 * loop (keys, MIDI, Pulser, arp gate). No division, no heap, no call: static inline in the ISR.
 * Host tests include this file and drive the same function the firmware runs.
 */
#ifndef EASEL_GATE_H
#define EASEL_GATE_H

#include <stdint.h>

#define EASEL_GATE_FLOOR        8      /* engine output is Q15 (+-32767): a peak below 8 is -72 dBFS = silent */
#define EASEL_GATE_QUIET_BLOCKS 16u    /* 16 x 128 samples at 44.1 kHz = 46 ms of silence closes the gate */
#define EASEL_GATE_MAX_BLOCKS   3445u  /* 3445 blocks of 128 samples = 10 s after the last source */

typedef struct {
    uint32_t quiet;                    /* consecutive silent blocks since the last source / sound */
    uint32_t held;                     /* blocks since the last source (tail length) */
    uint8_t  open;                     /* 1 = the output passes */
} easel_gate_t;

static inline void easel_gate_reset(easel_gate_t *g)
{
    g->quiet = 0u;
    g->held = 0u;
    g->open = 0u;
}

/* One block of n samples (n >= 1). l / r are the engine output (any int32 scale; the floor is in the same units).
 * They are replaced by the gated output: unchanged (open), faded (the closing block) or zero (closed).
 * Returns 1 when the output passes (open or closing), 0 when it was muted. */
static inline int easel_gate_block(easel_gate_t *g, uint32_t active, int32_t *l, int32_t *r, uint32_t n)
{
    uint32_t i;
    int closing = 0;

    if (active) {
        g->open = 1u;
        g->quiet = 0u;
        g->held = 0u;
    } else if (g->open) {
        int32_t pk = 0;
        for (i = 0; i < n; i++) {
            int32_t a = l[i] < 0 ? -l[i] : l[i];
            int32_t b = r[i] < 0 ? -r[i] : r[i];
            if (a > pk) pk = a;
            if (b > pk) pk = b;
        }
        g->held++;
        g->quiet = pk >= EASEL_GATE_FLOOR ? 0u : g->quiet + 1u;
        if (g->quiet >= EASEL_GATE_QUIET_BLOCKS || g->held >= EASEL_GATE_MAX_BLOCKS) {
            g->open = 0u;
            closing = 1;
        }
    }
    if (!g->open && !closing) {
        for (i = 0; i < n; i++) { l[i] = 0; r[i] = 0; }
        return 0;
    }
    if (closing) {                                   /* last block: a linear fade to 0 (Q15 gain; n a power of two) */
        uint32_t sh = 0u;
        while ((1u << sh) < n)
            sh++;
        for (i = 0; i < n; i++) {
            int32_t gain = 32768 - (int32_t)(((i + 1u) << 15) >> sh);
            l[i] = (l[i] * gain) >> 15;              /* Q15 sample x Q15 gain < 2^30: a 32-bit multiply */
            r[i] = (r[i] * gain) >> 15;
        }
    }
    return 1;
}

#endif /* EASEL_GATE_H */
