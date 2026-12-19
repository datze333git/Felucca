/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Release audit: preset v1 compatibility, v2 persistence, power cycle,
 * torn writes, MIDI Start / Continue / Stop, CC 120 / 123 and the USB-loss
 * hook, on a simulated NOR (storage.c semantics) and the shared MIDI ring.
 */
#include "easel_common.h"

#define __attribute__(x)

static uint8_t nor[0x100000];
static int fail_after = -1;
static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off) { memset(nor + off, 0xFF, 4096); return 0; }
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    uint32_t i;
    if (fail_after == 0) return -9;
    if (fail_after > 0) fail_after--;
    for (i = 0; i < n; i++) nor[off + i] &= s[i];
    return 0;
}

#define EASEL_MQ 64u
static volatile uint32_t mi_w = 0, mi_r = 0;
static volatile uint8_t  midi_in_overflow = 0;
static uint32_t midi_in_q[EASEL_MQ];
static uint32_t midi_in_ms[EASEL_MQ];
static uint8_t  midi_in_source[EASEL_MQ];

#define FELUCCA_EASEL_STORAGE 1           /* as easel_main.c: the Easel image only */
#include "../firmware/src/storage.c"
#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_ui.c"
#include "../firmware/src/easel/easel_midi.c"
#include "../firmware/src/easel/easel_preset.c"

static easel_ui_state_t ui;
static easel_engine_state_t *E;
static easel_sample_t L[CTL], R[CTL];

static void fresh(void)
{
    easel_engine_cfg_t cfg;
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_reset();
    easel_engine_init(&cfg);
    E = easel_engine_state();
    easel_ui_init(&ui);
}

static void feed(uint8_t status, uint8_t d1, uint8_t d2)
{
    uint32_t i = mi_w % EASEL_MQ;
    midi_in_q[i] = (uint32_t)(status >> 4) | ((uint32_t)status << 8) | ((uint32_t)d1 << 16) | ((uint32_t)d2 << 24);
    midi_in_source[i] = 1;
    mi_w++;
}

static void poll(void) { easel_midi_poll(E, &ui, 1000); }

static void blocks(uint32_t n) { while (n--) easel_engine_process(L, R, CTL); }

/* a v1 record exactly as the pre-V1 firmware wrote it: version 1, the v1 body only */
static void write_v1_record(uint32_t slot)
{
    easel_preset_v1_t b;
    p_clear(&b, sizeof b);
    b.magic = P_MAGIC;
    b.version = P_VERSION_V1;
    b.fm_index = 12345; b.wf_drive = 9000; b.am_depth = 777;
    b.env_att_q15 = 2000; b.env_dec_q15 = 12000; b.env_sus_q15 = 0;
    b.env_sus_on = 1; b.env_cycle = 0;
    b.mod_pitch_q8 = 0;
    b.lpg1_level = 30000; b.lpg2_level = 11000;
    b.lpg1_kdec = easel_ms_to_k24(100); b.lpg2_kdec = easel_ms_to_k24(100);
    b.porta_q15 = 0; b.arp_mode = 2; b.seq_n = 4; b.seq_mode = 1; b.seq_run = 1;
    b.seq_cv[2] = 2500;
    b.pulser_rate_ms = 250; b.pulser_run = 1;
    b.lpg1_mix = 32767; b.lpg2_mix = 12288; b.master = 30000;
    b.spring_decay = 24576; b.spring_mix = 16384; b.midi_ch = 1;
    b.pb[EASEL_PATCH_SRC_ENV][EASEL_PATCH_DST_LPG1_CUT] = 24576;
    b.crc = p_crc16((const uint8_t *)&b + 8u, (uint32_t)(sizeof b - 8u));
    CHECKEQ(st_save((uint32_t)OBJ_EASEL0 + slot, &b, sizeof b), 0, "v1 record written");
}

static void test_presets(void)
{
    uint8_t page = 0;
    int rc;
    memset(nor, 0xFF, sizeof nor);

    /* v1 compatibility: loads, keeps its values, takes defaults for the V1 controls */
    fresh();
    write_v1_record(7);
    easel_engine_fine_set(40); E->symmetry = 999; E->mod_dest = 3;
    rc = easel_preset_load_page(7, E, &page);
    CHECKEQ(rc, 0, "a v1 record loads");
    CHECKEQ(E->fm_index, 12345, "v1 FM index kept");
    CHECKEQ(E->kb.arp_mode, EASEL_ARP_DOWN, "v1 arp mode (DOWN = 2) kept");
    CHECKEQ(E->seq.nsteps, 4, "v1 step count kept");
    CHECKEQ(E->seq.cv[2], 2500, "v1 step CV kept");
    CHECKEQ(E->osc_fine_c, 0, "new control: fine tune default 0");
    CHECKEQ(E->symmetry, 0, "new control: symmetry default 0");
    CHECKEQ(E->mod_dest, 2, "new control: mod dest default FM+AM");
    CHECKEQ(E->kb.arp_oct, 1, "new control: arp octaves default 1");
    CHECKEQ(E->kb.arp_gate, 50, "new control: arp gate default 50");
    CHECKEQ(E->env_mode, 1, "v1 sustain flag becomes env mode SUSTAIN");
    CHECKEQ(page, EASEL_UI_PAGE_208C, "v1: page 1");

    /* a v1 record with a bad CRC is rejected */
    write_v1_record(8);
    nor[st_sector(OBJ_EASEL0 + 8, 0) + ST_PAYLOAD_OFF + 20] ^= 0xFFu;
    nor[st_sector(OBJ_EASEL0 + 8, 1) + ST_PAYLOAD_OFF + 20] ^= 0xFFu;
    CHECK(easel_preset_load(8, E) != 0, "a damaged v1 record is rejected");

    /* v2 persistence of every V1 control, including the page */
    fresh();
    easel_engine_fine_set(-37); E->symmetry = -4000; E->morph = 5000;
    easel_engine_inv_set(-9000); easel_inverter_set(&E->inv, E->inv.g1, 1234);
    E->pressure_scale = 20000; E->rand_level = 15000; easel_engine_rand_rate_set(9);
    easel_engine_lpg_cut_set(0, 9000); easel_engine_lpg_cut_set(1, 21000);
    E->mod_dest = 1; E->rand_mode = 1; easel_engine_env_mode_set(2);
    easel_engine_clk_div_set(2); easel_engine_arp_cfg(EASEL_ARP_UPDOWN, 3, 1, 80);
    easel_engine_arp_div_set(4);
    CHECKEQ(easel_preset_save(5, E, EASEL_UI_PAGE_SEQKB), 0, "v2 save");
    fresh();
    rc = easel_preset_load_page(5, E, &page);
    CHECKEQ(rc, 0, "v2 load");
    CHECKEQ(E->osc_fine_c, -37, "fine"); CHECKEQ(E->symmetry, -4000, "symmetry");
    CHECKEQ(E->morph, 5000, "morph"); CHECKEQ(E->inv_amt, -9000, "inverter");
    CHECKEQ(E->inv.g2, 1234, "inverter offset");
    CHECKEQ(E->pressure_scale, 20000, "pressure scale"); CHECKEQ(E->rand_level, 15000, "random level");
    CHECKEQ(E->rand_rate, 9, "random rate");
    CHECKEQ(E->lpg_cut[0], 9000, "cut 1"); CHECKEQ(E->lpg_cut[1], 21000, "cut 2");
    CHECKEQ(E->mod_dest, 1, "mod dest"); CHECKEQ(E->rand_mode, 1, "rand mode");
    CHECKEQ(E->env_mode, 2, "env mode"); CHECKEQ(E->clk_div, 2, "clock div");
    CHECKEQ(E->kb.arp_mode, EASEL_ARP_UPDOWN, "arp mode (a 6-mode value survives)");
    CHECKEQ(E->kb.arp_oct, 3, "arp octaves"); CHECKEQ(E->kb.arp_latch, 1, "arp latch");
    CHECKEQ(E->kb.arp_gate, 80, "arp gate"); CHECKEQ(E->arp_div, 4, "arp division");
    CHECKEQ(page, EASEL_UI_PAGE_SEQKB, "the page is stored");

    /* v7: the wavefolder fold bias round-trips, and a v6 record (written
     * without the v7 tail) still loads with the bias at its default */
    fresh();
    E->fm_index = 3333;
    E->wf.offset = 11111;
    CHECKEQ(easel_preset_save(9, E, 1), 0, "v8 save");
    fresh();
    rc = easel_preset_load(9, E);
    CHECKEQ(rc, 0, "v8 record loads");
    CHECKEQ(E->wf.offset, 11111, "fold bias restored");
    {
        easel_preset_t q;
        p_pack(&q, E, 1);
        q.b.version = P_VERSION_V6;                 /* as a v6 firmware wrote it */
        q.spring_predly = 700;                      /* a v6 record carries its pre-delay */
        q.wf_offset = 0;
        q.b.crc = p_crc16((const uint8_t *)&q + 8u, P_LEN_V6 - 8u);
        CHECKEQ(st_save((uint32_t)OBJ_EASEL0 + 10, &q, P_LEN_V6), 0, "a v6 record (P_LEN_V6 bytes) written");
    }
    fresh();
    E->wf.offset = 999;
    rc = easel_preset_load(10, E);
    CHECKEQ(rc, 0, "a v6 record still loads");
    CHECKEQ(E->spring.prdly, 700, "...with its v6 pre-delay applied");
    CHECKEQ(E->wf.offset, 0, "...and the fold bias at its default");
    CHECKEQ(E->fm_index, 3333, "...and its other fields kept");
    E->wf.offset = 0;

    /* v8: the principal osc wave round-trips, and a v7 record (written
     * without the v8 tail) still loads with the wave at its default while
     * keeping the fold bias a v7 firmware stored */
    fresh();
    easel_osc_set_wave(&E->osc, 2);
    E->fm_index = 5555;
    E->wf.offset = 7777;
    CHECKEQ(easel_preset_save(11, E, 1), 0, "v8 save with a square osc");
    fresh();
    rc = easel_preset_load(11, E);
    CHECKEQ(rc, 0, "v8 record loads");
    CHECKEQ(E->osc.wave, 2, "the v8 square wave is restored");
    {
        easel_preset_t q;
        p_pack(&q, E, 1);
        q.b.version = P_VERSION_V7;                 /* as a v7 firmware wrote it */
        q.osc_wave = 0;
        q.b.crc = p_crc16((const uint8_t *)&q + 8u, P_LEN_V7 - 8u);
        CHECKEQ(st_save((uint32_t)OBJ_EASEL0 + 11, &q, P_LEN_V7), 0, "a v7 record (P_LEN_V7 bytes) written");
    }
    fresh();
    easel_osc_set_wave(&E->osc, 1);
    rc = easel_preset_load(11, E);
    CHECKEQ(rc, 0, "a v7 record still loads");
    CHECKEQ(E->osc.wave, 0, "...with the osc wave at its default (triangle)");
    CHECKEQ(E->wf.offset, 7777, "...and the v7 fold bias applied, not defaulted");
    CHECKEQ(E->fm_index, 5555, "...and its other fields kept");

    /* v9: the delay round-trips (and the DELAY page with it), and a v8
     * record (written without the v9 tail) still loads with the delay at
     * its defaults (off) */
    fresh();
    E->fm_index = 6666;
    easel_engine_delay_set_time_ms(400);
    easel_engine_delay_set_feedback(12000);
    easel_engine_delay_set_mix(20000);
    easel_engine_delay_set_damp(9000);
    easel_engine_delay_set_sync(1, 4);
    CHECKEQ(easel_preset_save(12, E, EASEL_UI_PAGE_DELAY), 0, "v9 save with a delay");
    fresh();
    rc = easel_preset_load_page(12, E, &page);
    CHECKEQ(rc, 0, "v9 record loads");
    CHECKEQ(E->delay_time_ms, 400, "the delay time is restored");
    CHECKEQ(E->delay_feedback_q15, 12000, "the feedback is restored");
    CHECKEQ(E->delay_mix_q15, 20000, "the mix is restored");
    CHECKEQ(E->delay_lp_q15, 9000, "the damp is restored");
    CHECKEQ(E->delay_sync_mode, 1, "the sync mode is restored");
    CHECKEQ(E->delay_div, 4, "the division is restored");
    CHECKEQ(page, EASEL_UI_PAGE_DELAY, "the DELAY page is stored");
    {
        easel_preset_t q;
        p_pack(&q, E, 1);
        q.b.version = P_VERSION_V8;                 /* as a v8 firmware wrote it */
        q.b.crc = p_crc16((const uint8_t *)&q + 8u, P_LEN_V8 - 8u);
        CHECKEQ(st_save((uint32_t)OBJ_EASEL0 + 13, &q, P_LEN_V8), 0, "a v8 record (P_LEN_V8 bytes) written");
    }
    fresh();
    E->fm_index = 999;
    rc = easel_preset_load(13, E);
    CHECKEQ(rc, 0, "a v8 record still loads");
    CHECKEQ(E->delay_mix_q15, 0, "...with the delay off (its defaults)");
    CHECKEQ(E->delay_time_ms, 250, "...at the default time");
    CHECKEQ(E->delay_sync_mode, 0, "...free-running");
    CHECKEQ(E->fm_index, 6666, "...and its other fields kept");

    /* power cycle: the autosave brings back patch and page; a torn autosave keeps the old one */
    fresh();
    E->fm_index = 4242;
    easel_preset_autosave(E, EASEL_UI_PAGE_ENV);
    fresh();
    easel_ui_init(&ui);
    CHECKEQ(easel_preset_restore(E, &ui), 0, "boot restore");
    CHECKEQ(E->fm_index, 4242, "autosave patch restored");
    CHECKEQ(ui.resume_page, EASEL_UI_PAGE_ENV, "autosave page restored");
    fresh();
    E->fm_index = 1111;
    fail_after = 1;
    CHECK(easel_preset_save(EASEL_UI_SLOT_AUTOSAVE, E, 1) != 0, "a torn autosave reports failure");
    fail_after = -1;
    fresh();
    CHECKEQ(easel_preset_restore(E, &ui), 0, "the previous autosave survives the torn write");
    CHECKEQ(E->fm_index, 4242, "...with its old value");
    /* a mid-play record never carries notes: nothing is stuck after a load */
    fresh();
    easel_engine_note_on(60 << 8, 30000);
    easel_preset_load(5, E);
    printf("MEASURE held note across a preset load: nnotes=%u gate=%u (a load does not release notes)\n",
           E->kb.nnotes, E->kb.gate);
}

static void test_midi(void)
{
    uint32_t i, steps, was;

    /* transport with MIDI clock: Start resets and runs, Stop halts, Continue resumes without a reset */
    fresh();
    easel_engine_clk_src_set(EASEL_CLK_MIDI);
    easel_pulser_set_run(&E->pulser, 0);
    E->seq.pos = 3; E->kb.arp_step = 5;
    feed(0xFA, 0, 0); poll();
    CHECKEQ(E->pulser.running, 1, "Start runs the pulser");
    CHECKEQ(E->seq.pos, 0, "Start resets the sequencer");
    CHECKEQ(E->kb.arp_step, 0, "Start resets the arpeggiator");
    E->seq.pos = 2;
    feed(0xFC, 0, 0); poll();
    CHECKEQ(E->pulser.running, 0, "Stop halts the pulser");
    feed(0xFB, 0, 0); poll();
    CHECKEQ(E->pulser.running, 1, "Continue resumes");
    CHECKEQ(E->seq.pos, 2, "Continue keeps the position");

    /* 24 ticks at division 1/4 = one step; Stop then ticks: no steps */
    fresh();
    easel_engine_clk_src_set(EASEL_CLK_MIDI);
    feed(0xFA, 0, 0); poll();
    steps = 0; was = E->seq.pos;
    for (i = 0; i < 24; i++) { feed(0xF8, 0, 0); poll(); blocks(1); if (E->seq.pos != was) { steps++; was = E->seq.pos; } }
    CHECKEQ(steps, 1, "24 ticks, 1/4 division: one step");
    feed(0xFC, 0, 0); poll();
    for (i = 0; i < 48; i++) { feed(0xF8, 0, 0); poll(); blocks(1); }
    CHECKEQ(E->seq.pos, was, "ticks after Stop do not step");
    printf("MEASURE realtime bytes are ignored while the clock source is INT: %s\n",
           (easel_engine_clk_src_set(EASEL_CLK_INT), feed(0xFA, 0, 0), E->seq.pos = 3, poll(), E->seq.pos == 3) ? "yes" : "NO");

    /* CC 123 / CC 120 release only MIDI notes */
    fresh();
    easel_engine_note_on_own(50 << 8, 30000, EASEL_OWN_KEY);
    feed(0x90, 60, 100); feed(0x90, 64, 100); poll();
    CHECKEQ(E->kb.nnotes, 3, "key + 2 MIDI notes");
    feed(0xB0, 123, 0); poll();
    CHECKEQ(E->kb.nnotes, 1, "CC 123 releases the MIDI notes");
    CHECKEQ(E->kb.notes[0], 50, "the key note stays");
    feed(0x90, 61, 100); poll();
    feed(0xB0, 120, 0); poll();
    CHECKEQ(E->kb.nnotes, 1, "CC 120 releases the MIDI notes");
    feed(0xB1, 123, 0); feed(0x91, 70, 100); poll();           /* another channel: ignored */
    CHECKEQ(E->kb.nnotes, 1, "CC 123 on another channel is ignored");

    /* USB disconnect / reconnect and overflow */
    fresh();
    feed(0x90, 60, 100); poll();
    easel_engine_note_on_own(50 << 8, 30000, EASEL_OWN_KEY);
    easel_midi_usb_lost();
    CHECKEQ(easel_midi_held(), 0, "USB loss: no MIDI note held");
    CHECKEQ(E->kb.nnotes, 1, "USB loss keeps the key note");
    feed(0x90, 62, 100); poll();                                /* reconnect: new notes work */
    CHECKEQ(easel_midi_held(), 1, "after reconnect MIDI plays again");
    feed(0x80, 62, 0); poll();
    CHECKEQ(easel_midi_held(), 0, "and releases");
    feed(0x90, 66, 100); poll();
    midi_in_overflow = 1; poll();
    CHECKEQ(easel_midi_held(), 0, "overflow releases the MIDI notes");
    CHECKEQ(E->kb.nnotes, 1, "...and only those");
    /* a note-off for a note that is already gone, and a vel-0 note-on */
    feed(0x80, 66, 0); feed(0x90, 66, 0); poll();
    CHECKEQ(E->kb.nnotes, 1, "stray note-offs change nothing");
    /* the missing pieces of the plan, recorded as findings */
    printf("FINDING no CC map table and no MIDI CC for clock / arp settings (plan 2.3 'optional CC map')\n");
    printf("FINDING USB loss is not detected inside this firmware: midi_usb_lost is only set by usb_host.c "
           "(USB host mode); a plain cable pull in device mode sets usb.suspended (usb.c), which the main loop ignores\n");
}

int main(void)
{
    test_presets();
    test_midi();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: preset and MIDI audit\n");
    return 0;
}
