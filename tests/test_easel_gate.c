/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Audio-gate regression (RC2). Drives the real engine and the real output gate of the firmware
 * (easel_gate.h, the function audio_block() in easel_main.c calls), with the same source expression:
 *     active = keys_held || midi_held || pulser.running || kb.gate
 *
 * RC1 closed the gate in the block after the last source went away and cut the decay of the LPG / spring (measured:
 * 46,139,040 units removed, 0 passed, Pulser stopped). The gate now keeps the output open until it has been silent.
 * Every CHECK here is a requirement; MEASURE lines go into TEST_REPORT.md.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_gate.h"

static easel_sample_t L[CTL], R[CTL];
static uint32_t keys_held;                       /* stands in for fm1_in.notes != 0 */
static easel_gate_t gate;

static uint32_t active_expr(const easel_engine_state_t *e)
{
    return keys_held || easel_engine_count_owner(EASEL_OWN_MIDI) || e->pulser.running || e->kb.gate;
}

typedef struct { uint64_t raw, pass; uint32_t closed_at, blocks; } meas_t;

/* run n blocks through the engine and the gate. raw = energy the engine made, pass = energy that reached the output.
 * closed_at = the block (1-based, counted from this call) in which the gate went from open to closed, 0 if never */
static void run(uint32_t n, meas_t *m)
{
    easel_engine_state_t *e = easel_engine_state();
    uint32_t b, i;
    meas_t z = {0, 0, 0, 0};
    for (b = 0; b < n; b++) {
        uint32_t act = active_expr(e);           /* the main loop sets it before the next ISR block */
        uint8_t was = gate.open;
        easel_engine_process(L, R, CTL);
        for (i = 0; i < CTL; i++) z.raw += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        easel_gate_block(&gate, act, L, R, CTL);
        for (i = 0; i < CTL; i++) z.pass += (uint64_t)(L[i] < 0 ? -L[i] : L[i]);
        if (was && !gate.open && !z.closed_at) z.closed_at = b + 1u;
        z.blocks++;
    }
    if (m) *m = z;
}

static easel_engine_state_t *fresh(void)
{
    easel_engine_cfg_t cfg;
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    easel_gate_reset(&gate);
    keys_held = 0;
    return easel_engine_state();
}

/* pulser + sequencer stopped: only a key (or MIDI) makes sound */
static easel_engine_state_t *fresh_stopped(void)
{
    easel_engine_state_t *e = fresh();
    easel_pulser_set_run(&e->pulser, 0);
    easel_seq_5step_set_run(&e->seq, 0);
    return e;
}

static unsigned long long ms_of(uint32_t blocks) { return (unsigned long long)blocks * CTL * 1000u / 44100u; }

/* ---------------------------------------------------------------- keyboard */
static void test_keyboard_release(void)
{
    easel_engine_state_t *e;
    meas_t on, off;
    uint32_t i, silent;

    e = fresh();                                  /* the key gate follows the key */
    easel_engine_note_on(60 << 8, 30000); keys_held = 1;
    CHECKEQ(e->kb.gate, 1, "key on opens the engine gate");
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY); keys_held = 0;
    CHECKEQ(e->kb.gate, 0, "key off closes the engine gate");

    e = fresh();                                  /* default patch: the Pulser drones, the gate stays open */
    run(20, 0);
    CHECK(gate.open, "default patch: output open through the running Pulser");

    e = fresh_stopped();                          /* nothing plays: silence, closed from the start */
    run(100, &on);
    CHECK(!gate.open && on.pass == 0, "Pulser stopped, no key: closed and silent");
    CHECKEQ(e->seq.pos, 0, "no clock: the sequencer does not step");

    e = fresh_stopped();                          /* THE REGRESSION: release with the Pulser stopped */
    easel_engine_note_on(60 << 8, 32767); keys_held = 1;
    run(40, &on);
    CHECK(on.pass > 0, "key held: sound passes");
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY); keys_held = 0;
    run(4200, &off);                            /* the tail lasts about 10 s (decay tau 1.1 s) */
    printf("MEASURE keyboard release (Pulser stopped): tail made %llu, tail passed %llu (%.1f %%), gate closed after %llu ms\n",
           (unsigned long long)off.raw, (unsigned long long)off.pass,
           off.raw ? 100.0 * (double)off.pass / (double)off.raw : 100.0, ms_of(off.closed_at));
    CHECK(off.raw > 0, "there is a release tail to preserve");
    CHECK(off.closed_at > 1u, "the gate does not close in the key-up block (RC1 did)");
    CHECK(off.pass * 100u >= off.raw * 99u, "at least 99 % of the release tail reaches the output");
    CHECK(!gate.open, "the gate closes once the tail has died away");

    e = fresh_stopped();                          /* after the close: really silent, no residue */
    easel_engine_note_on(60 << 8, 32767); keys_held = 1;
    run(40, 0);
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY); keys_held = 0;
    run(4200, 0);
    silent = 1;
    for (i = 0; i < 20; i++) {
        meas_t q;
        run(1, &q);
        if (q.pass) silent = 0;
    }
    CHECK(silent, "after the tail the output is exactly zero (no noise floor, no hang)");
    CHECK(!gate.open, "and stays closed");

    e = fresh_stopped();                          /* a new note re-opens the gate immediately */
    easel_engine_note_on(60 << 8, 30000); keys_held = 1;
    run(2, &on);
    CHECK(gate.open && on.pass > 0, "a key press re-opens a closed gate in the same block");
}

/* ------------------------------------------------------------- sequencer */
static void test_sequencer(void)
{
    easel_engine_state_t *e;
    meas_t m;

    e = fresh();                                  /* the Pulser clocks the sequencer: the gate removes nothing */
    run(300, &m);
    CHECK(m.pass > 0 && gate.open, "sequencer on the internal clock: sound, output open");
    CHECK(m.pass == m.raw, "sequencer on the clock: the gate removes nothing");

    e = fresh();                                  /* stop the Pulser while it plays: the tail plays out, then silence */
    run(100, 0);
    easel_pulser_set_run(&e->pulser, 0);
    run(4200, &m);
    printf("MEASURE sequencer stop: tail made %llu, passed %llu, gate closed after %llu ms\n",
           (unsigned long long)m.raw, (unsigned long long)m.pass, ms_of(m.closed_at));
    CHECK(m.pass * 100u >= m.raw * 99u, "Pulser stop: at least 99 % of the tail passes");
    CHECK(!gate.open, "Pulser stop: the gate closes after the tail");

    e = fresh_stopped();                          /* no clock: no steps, no sound */
    run(200, &m);
    CHECKEQ(e->seq.pos, 0, "stopped sequencer does not step");
    CHECKEQ(m.pass, 0, "stopped sequencer is silent");
}

/* ----------------------------------------------------------- arpeggiator */
/* two keys held on the internal clock, then both released while the engine gate is LOW (the low half of the arp
 * gate, case G4): nothing else keeps the output open, so only the tail logic can */
static void arp_case(uint8_t gate_pct, const char *name)
{
    easel_engine_state_t *e;
    meas_t m, rel;
    uint32_t b, drops, was;

    e = fresh_stopped();
    e->clock_src = EASEL_CLK_INT;
    easel_pulser_set_run(&e->pulser, 1);          /* the internal clock steps the arp */
    easel_engine_note_on(60 << 8, 30000); keys_held = 1;
    easel_engine_note_on(64 << 8, 30000);
    easel_engine_arp_cfg(EASEL_ARP_UP, 1, 0, gate_pct);
    drops = 0; was = e->kb.gate;
    for (b = 0; b < 600; b++) {
        run(1, 0);
        if (was && !e->kb.gate) drops++;
        was = e->kb.gate;
    }
    if (gate_pct < 100u)
        CHECK(drops >= 5, "arp gate < 100 %: the engine gate drops once per step");
    else
        CHECKEQ(drops, 0, "arp gate 100 %: legato, the gate never drops");
    CHECK(e->kb.nnotes == 2, "held notes survive the gate drops");
    run(20, &m);
    CHECK(m.pass > 0 && gate.open, "held keys: sound passes and the output stays open through the drops");

    for (b = 0; b < 4000 && (gate_pct < 100u ? e->kb.gate : 0); b++)   /* wait for the low half of the gate */
        run(1, 0);
    easel_pulser_set_run(&e->pulser, 0);          /* stop the clock: nothing else holds the output open */
    easel_engine_release_owner(EASEL_OWN_KEY); keys_held = 0;
    run(4200, &rel);
    printf("MEASURE arp gate %s %%, keys released with the engine gate low: tail made %llu, passed %llu, closed after %llu ms\n",
           name, (unsigned long long)rel.raw, (unsigned long long)rel.pass, ms_of(rel.closed_at));
    CHECK(rel.pass * 100u >= rel.raw * 99u, "arp: at least 99 % of the release tail reaches the output");
    CHECK(!gate.open, "arp: the gate closes after the tail");
}

static void test_arpeggiator(void)
{
    arp_case(100, "100");
    arp_case(50, "50");
    arp_case(30, "30");
}


/* ------------------------------------------------- owners and the envelope */
static void test_ownership_midi_env(void)
{
    easel_engine_state_t *e;

    e = fresh();                                  /* overlapping owners */
    easel_engine_note_on_own(60 << 8, 30000, EASEL_OWN_KEY); keys_held = 1;
    easel_engine_note_on_own(60 << 8, 30000, EASEL_OWN_USB);
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY); keys_held = 0;
    CHECKEQ(e->kb.gate, 1, "USB still owns the note");
    easel_engine_release_owner(EASEL_OWN_USB);
    CHECKEQ(e->kb.gate, 0, "last owner gone: engine gate closed");
    CHECKEQ(e->kb.nnotes, 0, "no entry left");

    e = fresh();                                  /* note-off transitions */
    easel_engine_note_on_own(60 << 8, 30000, EASEL_OWN_KEY);
    easel_engine_note_on_own(64 << 8, 30000, EASEL_OWN_USB);
    easel_engine_note_on_own(67 << 8, 30000, EASEL_OWN_KEY);
    easel_engine_note_off_own(67 << 8, EASEL_OWN_KEY);
    CHECKEQ(e->kb.pitch_q8 >> 8, 64, "back to the previous note");
    easel_engine_note_off_own(64 << 8, EASEL_OWN_USB);
    CHECKEQ(e->kb.pitch_q8 >> 8, 60, "and again");
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY);
    CHECKEQ(e->kb.gate, 0, "all off: gate 0");
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY);
    CHECKEQ(e->kb.nnotes, 0, "a stray note-off changes nothing");

    e = fresh_stopped();                          /* envelope release (SUSTAIN) */
    easel_engine_env_mode_set(1);
    easel_engine_note_on(60 << 8, 30000); keys_held = 1;
    run(100, 0);
    CHECK(e->env.stage == 2u || e->env.env > 0, "envelope holds at sustain while the key is down");
    easel_engine_note_off_own(60 << 8, EASEL_OWN_KEY); keys_held = 0;
    run(4000, 0);                                 /* decay tau ~1.1 s: 11.6 s is > 10 tau */
    CHECKEQ(e->env.env, 0, "envelope released to 0 after key-up");
    CHECKEQ(e->env.stage, 0, "envelope idle");
}

/* ------------------------------------------------- the gate in isolation */
static void fill(int32_t *l, int32_t *r, int32_t v)
{
    uint32_t i;
    for (i = 0; i < CTL; i++) { l[i] = v; r[i] = v; }
}

static void test_gate_unit(void)
{
    easel_gate_t g;
    int32_t l[CTL], r[CTL], prev;
    uint32_t i, b;

    easel_gate_reset(&g);
    fill(l, r, 1000);
    CHECKEQ(easel_gate_block(&g, 0, l, r, CTL), 0, "closed and inactive: muted");
    CHECKEQ(l[5], 0, "muted output is zero");

    fill(l, r, 1000);
    CHECKEQ(easel_gate_block(&g, 1, l, r, CTL), 1, "active: passes");
    CHECKEQ(l[5], 1000, "active output is unchanged");

    for (b = 0; b < EASEL_GATE_QUIET_BLOCKS - 1u; b++) {      /* silence, but not for long enough yet */
        fill(l, r, 0);
        easel_gate_block(&g, 0, l, r, CTL);
    }
    CHECK(g.open, "silence shorter than the quiet time keeps the gate open");
    fill(l, r, 0);
    easel_gate_block(&g, 0, l, r, CTL);
    CHECK(!g.open, "the quiet time elapsed: closed");

    easel_gate_reset(&g);                         /* a signal that never decays cannot hold the gate for ever */
    fill(l, r, 0);
    easel_gate_block(&g, 1, l, r, CTL);
    for (b = 0; b < EASEL_GATE_MAX_BLOCKS + 2u; b++) {
        fill(l, r, 5000);
        easel_gate_block(&g, 0, l, r, CTL);
    }
    CHECK(!g.open, "a constant signal is cut at the hard limit");

    easel_gate_reset(&g);                         /* the closing block fades to 0 (no click) */
    fill(l, r, 0);
    easel_gate_block(&g, 1, l, r, CTL);
    for (b = 0; b < EASEL_GATE_QUIET_BLOCKS - 1u; b++) {
        fill(l, r, 0);
        easel_gate_block(&g, 0, l, r, CTL);
    }
    fill(l, r, 7);                                /* below the floor: the last block */
    easel_gate_block(&g, 0, l, r, CTL);
    prev = 7;
    for (i = 0; i < CTL; i++) {
        CHECK(l[i] <= prev, "the fade never rises");
        prev = l[i];
    }
    CHECKEQ(l[CTL - 1], 0, "the closing block ends at 0");

    easel_gate_reset(&g);                         /* a loud closing block (hard limit) also ends at 0 */
    fill(l, r, 0);
    easel_gate_block(&g, 1, l, r, CTL);
    g.held = EASEL_GATE_MAX_BLOCKS - 1u;
    fill(l, r, 20000);
    easel_gate_block(&g, 0, l, r, CTL);
    CHECKEQ(l[CTL - 1], 0, "a loud block cut at the hard limit fades to 0");
    CHECK(l[0] > 19000, "and starts near full level");
}

int main(void)
{
    test_keyboard_release();
    test_sequencer();
    test_arpeggiator();
    test_ownership_midi_env();
    test_gate_unit();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: audio gate\n");
    return 0;
}

