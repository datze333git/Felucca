/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * V1 polish: the 218e arpeggiator (modes, octaves, latch, ownership) and
 * its dependence on clock edges. Logic test, no golden WAV.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

#include "../firmware/src/easel/easel_engine.c"

#define K  EASEL_OWN_KEY
#define MI EASEL_OWN_MIDI

static void arp_run(easel_218e_state_t *s, int n, int *out)
{
    int i;
    for (i = 0; i < n; i++) { easel_218e_arp_clock(s); out[i] = s->pitch_q8 >> 8; }
}

static void seq_is(const int *got, const int *want, int n, const char *msg)
{
    int i, ok = 1;
    for (i = 0; i < n; i++) if (got[i] != want[i]) ok = 0;
    if (!ok) {
        printf("FAIL %s: got", msg);
        for (i = 0; i < n; i++) printf(" %d", got[i]);
        printf(" (line %d)\n", __LINE__);
        easel_test_failures++;
    }
}

static void hold_ceg(easel_218e_state_t *s, uint8_t own)
{
    easel_218e_init(s);
    easel_218e_note_on_own(s, 67 << 8, 30000, own);     /* play order G C E */
    easel_218e_note_on_own(s, 60 << 8, 30000, own);
    easel_218e_note_on_own(s, 64 << 8, 30000, own);
}

static void test_modes(void)
{
    easel_218e_state_t s;
    int got[32];

    hold_ceg(&s, K);
    easel_218e_set_arp(&s, EASEL_ARP_UP);
    { const int w[] = {60, 64, 67, 60, 64, 67}; arp_run(&s, 6, got); seq_is(got, w, 6, "arp UP"); }
    easel_218e_set_arp(&s, EASEL_ARP_DOWN);
    { const int w[] = {67, 64, 60, 67, 64, 60}; arp_run(&s, 6, got); seq_is(got, w, 6, "arp DOWN"); }
    easel_218e_set_arp(&s, EASEL_ARP_ORDER);
    { const int w[] = {67, 60, 64, 67, 60, 64}; arp_run(&s, 6, got); seq_is(got, w, 6, "arp ORDER"); }
    easel_218e_set_arp(&s, EASEL_ARP_UPDOWN);
    { const int w[] = {60, 64, 67, 64, 60, 64, 67, 64}; arp_run(&s, 8, got); seq_is(got, w, 8, "arp UP/DOWN has no repeated end notes"); }

    easel_218e_set_arp(&s, EASEL_ARP_UP);
    easel_218e_set_arp_oct(&s, 2);
    { const int w[] = {60, 64, 67, 72, 76, 79, 60, 64}; arp_run(&s, 8, got); seq_is(got, w, 8, "arp UP, 2 octaves"); }
    easel_218e_set_arp_oct(&s, 3);
    { const int w[] = {60, 64, 67, 72, 76, 79, 84, 88, 91, 60}; arp_run(&s, 10, got); seq_is(got, w, 10, "arp UP, 3 octaves"); }

    easel_218e_set_arp(&s, EASEL_ARP_RAND);
    easel_218e_set_arp_oct(&s, 1);
    {
        int seen[3] = {0, 0, 0}, i, stray = 0;
        for (i = 0; i < 200; i++) {
            easel_218e_arp_clock(&s);
            switch (s.pitch_q8 >> 8) { case 60: seen[0] = 1; break; case 64: seen[1] = 1; break; case 67: seen[2] = 1; break; default: stray = 1; }
        }
        CHECK(seen[0] && seen[1] && seen[2], "arp RANDOM covers every held note");
        CHECKEQ(stray, 0, "arp RANDOM only plays held notes");
    }

    /* releasing one held note shrinks the arp set */
    easel_218e_set_arp(&s, EASEL_ARP_UP);
    easel_218e_note_off_own(&s, 64 << 8, K);
    { const int w[] = {60, 67, 60, 67}; arp_run(&s, 4, got); seq_is(got, w, 4, "arp after one release"); }

    /* arp off: back to mono on the newest held note, gate stays */
    easel_218e_set_arp(&s, EASEL_ARP_OFF);
    CHECKEQ(s.pitch_q8 >> 8, 60, "arp off returns to mono (newest note)");
    CHECKEQ(s.gate, 1, "arp off keeps the gate");
    easel_218e_arp_clock(&s);
    CHECKEQ(s.pitch_q8 >> 8, 60, "arp off: clock does nothing");
}

static void test_owners_latch(void)
{
    easel_218e_state_t s;
    int got[32];

    /* keys + MIDI mixed in one arp set */
    easel_218e_init(&s);
    easel_218e_set_arp(&s, EASEL_ARP_UP);
    easel_218e_note_on_own(&s, 60 << 8, 30000, K);
    easel_218e_note_on_own(&s, 67 << 8, 30000, MI);
    { const int w[] = {60, 67, 60}; arp_run(&s, 3, got); seq_is(got, w, 3, "arp mixes key + MIDI notes"); }
    easel_218e_release_owner(&s, MI);
    { const int w[] = {60, 60}; arp_run(&s, 2, got); seq_is(got, w, 2, "arp after MIDI release"); }

    /* latch: keys released keep playing; the next key replaces the set */
    easel_218e_init(&s);
    easel_218e_set_arp(&s, EASEL_ARP_UP);
    easel_218e_set_arp_latch(&s, 1);
    easel_218e_note_on_own(&s, 60 << 8, 30000, K);
    easel_218e_note_on_own(&s, 64 << 8, 30000, K);
    easel_218e_note_off_own(&s, 60 << 8, K);
    easel_218e_note_off_own(&s, 64 << 8, K);
    CHECKEQ(s.nnotes, 2, "latch keeps released notes");
    CHECKEQ(s.gate, 1, "latch keeps the gate");
    easel_218e_note_on_own(&s, 72 << 8, 30000, K);
    CHECKEQ(s.nnotes, 1, "first key after release replaces the latched set");
    CHECKEQ(s.notes[0], 72, "replacement note is the new key");
    easel_218e_note_on_own(&s, 76 << 8, 30000, K);
    CHECKEQ(s.nnotes, 2, "further keys add to the set");
    easel_218e_set_arp_latch(&s, 0);
    easel_218e_note_off_own(&s, 72 << 8, K);
    easel_218e_note_off_own(&s, 76 << 8, K);
    CHECKEQ(s.nnotes, 0, "latch off: release empties the list");
}

static void test_engine_clocked(void)
{
    easel_engine_state_t *eng;
    easel_engine_cfg_t cfg;
    static easel_sample_t L[CTL], R[CTL];
    uint32_t b;
    int moves = 0, last;

    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    eng = easel_engine_state();
    easel_pulser_set_run(&eng->pulser, 0);
    easel_engine_note_on(60 << 8, 30000);
    easel_engine_note_on(64 << 8, 30000);
    easel_engine_arp_set(EASEL_ARP_UP);
    last = eng->kb.pitch_q8;
    for (b = 0; b < 400; b++) {
        easel_engine_process(L, R, CTL);
        if (eng->kb.pitch_q8 != last) { moves++; last = eng->kb.pitch_q8; }
    }
    CHECKEQ(moves, 0, "stopped pulser: arp never steps");
    easel_pulser_set_run(&eng->pulser, 1);
    for (b = 0; b < 344; b++) {
        easel_engine_process(L, R, CTL);
        if (eng->kb.pitch_q8 != last) { moves++; last = eng->kb.pitch_q8; }
    }
    CHECK(moves >= 3 && moves <= 5, "4 Hz pulser: ~4 arp steps in 1 s");
}

int main(void)
{
    test_modes();
    test_owners_latch();
    test_engine_clocked();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: arpeggiator\n");
    return 0;
}
