/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * V1 polish: shared clock, one-shot pulses and the sequencer through the
 * full engine (S1, S2, S3, T-PB-1). Logic test, no golden WAV.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

#include "../firmware/src/easel/easel_engine.c"

static easel_sample_t L[CTL], R[CTL];

static void fresh(void)
{
    easel_engine_cfg_t cfg;
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
}

/* run n blocks, count sequencer steps and the longest run of a high SEP */
static int run_steps(easel_engine_state_t *eng, uint32_t blocks, uint32_t *max_high, uint32_t *high_blocks)
{
    uint32_t b, cur = 0, steps = 0;
    uint8_t last = eng->seq.pos;
    *max_high = 0; *high_blocks = 0;
    for (b = 0; b < blocks; b++) {
        easel_engine_process(L, R, CTL);
        if (eng->seq.pos != last) { steps++; last = eng->seq.pos; }
        if (eng->src[EASEL_PATCH_SRC_SEQ_PULSE]) {
            cur++; (*high_blocks)++;
            if (cur > *max_high) *max_high = cur;
        } else {
            cur = 0;
        }
    }
    return (int)steps;
}

int main(void)
{
    easel_engine_state_t *eng = easel_engine_state();
    uint32_t mh, hb, b;
    int steps;
    const uint32_t two_sec = (2u * FS) / CTL;

    /* S1: the default 4 Hz Pulser steps the sequencer 8 +- 1 times in 2 s */
    fresh();
    steps = run_steps(eng, two_sec, &mh, &hb);
    CHECK(steps >= 7 && steps <= 9, "4 Hz pulser -> 8 +- 1 seq steps in 2 s");
    /* S2: the stage pulse is a one-shot of at most PULSE_BLOCKS per step */
    CHECK(mh <= PULSE_BLOCKS, "stage pulse never longer than PULSE_BLOCKS");
    CHECK(hb > 0, "stage pulse is seen");
    CHECK(hb <= (uint32_t)(steps + 1) * PULSE_BLOCKS, "stage pulse is one pulse per step");

    /* S3: a stopped Pulser gives no steps and no arp steps */
    fresh();
    easel_pulser_set_run(&eng->pulser, 0);
    easel_engine_note_on(60 << 8, 32767);
    easel_engine_note_on(64 << 8, 32767);
    easel_engine_arp_set(EASEL_ARP_UP);
    steps = run_steps(eng, two_sec, &mh, &hb);
    CHECKEQ(steps, 0, "stopped pulser: 0 seq steps");
    CHECKEQ(eng->kb.pitch_q8, 64 << 8, "stopped pulser: arp does not move");

    /* step count 3/4/5 wraps */
    for (b = 3; b <= 5; b++) {
        uint32_t i, ok = 1;
        fresh();
        easel_engine_seq_ctl(1, (uint8_t)b);
        for (i = 0; i < 3u * FS / CTL; i++) {
            easel_engine_process(L, R, CTL);
            if (eng->seq.pos >= b) ok = 0;
        }
        CHECKEQ(ok, 1, "step position stays below the step count");
    }

    /* RAND never repeats back to back; ADDR jumps */
    fresh();
    easel_seq_5step_set_mode(&eng->seq, EASEL_SEQ_MODE_RAND);
    {
        uint8_t prev = eng->seq.pos; int rep = 0, n = 0;
        for (b = 0; b < 400; b++) {
            easel_seq_5step_clock(&eng->seq);
            if (eng->seq.pos == prev) rep++;
            prev = eng->seq.pos; n++;
        }
        CHECKEQ(rep, 0, "RAND never repeats the same step");
        (void)n;
    }
    easel_seq_5step_set_mode(&eng->seq, EASEL_SEQ_MODE_ADDR);
    easel_seq_5step_set_addr(&eng->seq, 3);
    easel_seq_5step_clock(&eng->seq);
    CHECKEQ(eng->seq.pos, 3, "ADDR jumps to the addressed step");

    /* MIDI Start resets the position to step 0 */
    fresh();
    eng->clock_src = 1;
    easel_engine_pulser_ctl(1, 250, 1);
    eng->seq.pos = 3;
    easel_engine_clock_update(0xFA);
    CHECKEQ(eng->seq.pos, 0, "MIDI Start resets the sequencer");

    /* 24 ticks at division 1/4 -> exactly one step */
    fresh();
    eng->clock_src = 1;
    easel_engine_pulser_ctl(1, 250, 1);
    easel_engine_clk_div_set(2);
    {
        uint8_t p0 = eng->seq.pos; int t, st = 0;
        for (t = 0; t < 24; t++) {
            easel_engine_clock_update(0xF8);
            easel_engine_process(L, R, CTL);
            if (eng->seq.pos != p0) { st++; p0 = eng->seq.pos; }
        }
        CHECKEQ(st, 1, "24 MIDI ticks at 1/4 -> 1 step");
    }

    /* the wider range: a triplet (1/8T = 4 ticks) and a whole note (1/1 = 96 ticks) */
    fresh();
    eng->clock_src = 1;
    easel_engine_pulser_ctl(1, 250, 1);
    easel_engine_clk_div_set(5);
    {
        uint8_t p0 = eng->seq.pos; int t, st = 0;
        for (t = 0; t < 24; t++) {
            easel_engine_clock_update(0xF8);
            easel_engine_process(L, R, CTL);
            if (eng->seq.pos != p0) { st++; p0 = eng->seq.pos; }
        }
        CHECKEQ(st, 6, "24 MIDI ticks at 1/8T -> 6 steps");
    }
    fresh();
    eng->clock_src = 1;
    easel_engine_pulser_ctl(1, 250, 1);
    easel_engine_clk_div_set(0);
    {
        uint8_t p0 = eng->seq.pos; int t, st = 0;
        for (t = 0; t < 96; t++) {
            easel_engine_clock_update(0xF8);
            easel_engine_process(L, R, CTL);
            if (eng->seq.pos != p0) { st++; p0 = eng->seq.pos; }
        }
        CHECKEQ(st, 1, "96 MIDI ticks at 1/1 -> 1 step");
    }

    /* T-PB-1: SEP -> L1S strikes LPG1 from the patchbay alone */
    fresh();
    easel_pulser_set_run(&eng->pulser, 0);              /* no clock-driven strike */
    easel_patchbay_clear(&eng->pb);
    easel_patchbay_set(&eng->pb, EASEL_PATCH_SRC_SEQ_PULSE, EASEL_PATCH_DST_LPG1_STRIKE, 32767);
    easel_engine_process(L, R, CTL);
    CHECKEQ(eng->lpg.ch[0].struck, 0, "no strike before a step");
    eng->seq.pulse = 32767;                             /* one stage pulse */
    easel_engine_process(L, R, CTL);
    CHECK(eng->lpg.ch[0].peak > 0, "SEP -> L1S strikes LPG1 (patch destination is read)");

    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: clock / sequencer\n");
    return 0;
}
