/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * EaselEngine (M2): wires the §3 modules into the §4 signal chain.
 *
 *   218e keys --portamento--> Complex Osc Pitch (V/Oct)
 *   Mod Osc --FM--> Complex Osc pitch
 *          --AM--> Complex Osc amplitude
 *          --Timbre--> Wavefolder drive
 *   Complex Osc -> Wavefolder -> LPG 1 -> West Coast Mixer
 *   Mod Osc     -----------------------> LPG 2 ---->
 *   Seq / Env / Random / Pulser -> control sources
 *   Mixer -> Delay -> Spring Reverb -> Limiter -> FM1 I2S
 *
 * One static engine state (no allocation in the audio path). Control
 * signals (patchbay, envelopes, seq, random) advance once per block;
 * the audio modules run per sample.
 */

#include "easel_engine.h"

/* no string.h on the target: local byte clear */
static void engine_clear(void *p, int n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = 0;
}

/* The §3 module implementations (single-TU build, as easel_main.c includes
 * this file). obv_dsp.h is shared through easel_modules.h. */
#include "easel_osc.c"
#include "easel_modosc.c"
#include "easel_wavefolder.c"
#include "easel_dual_lpg.c"
#include "easel_seq_5step.c"
#include "easel_env.c"
#include "easel_pulser.c"
#include "easel_random.c"
#include "easel_218e.c"
#include "easel_inverter.c"
#include "easel_patchbay.c"
#include "easel_fx_spring.c"
#include "easel_fx_delay.c"
/* kept from the M1 tree */
#include "easel_midi_clock.c"

static easel_engine_state_t eng;

/* ------------------------------------------------------------------ */
/* performance / note handling                                        */
static void engine_sync_note(void)
{
    eng.note = eng.kb.gate;
    eng.pitch_q8 = eng.kb.pitch_q8;
    eng.vel = eng.kb.vel;
}

/* keys and MIDI share one note list; each entry remembers who holds it */
void easel_engine_note_on_own(int32_t pitch_q8, int32_t vel_q15, uint8_t own)
{
    easel_218e_note_on_own(&eng.kb, pitch_q8, vel_q15, own);
    eng.key_evt = 1;                    /* a real note-on (the EXT clock source) */
    engine_sync_note();
}

void easel_engine_note_off_own(int32_t pitch_q8, uint8_t own)
{
    easel_218e_note_off_own(&eng.kb, pitch_q8, own);
    engine_sync_note();
}

void easel_engine_release_owner(uint8_t own)
{
    easel_218e_release_owner(&eng.kb, own);
    engine_sync_note();
}

uint8_t easel_engine_count_owner(uint8_t own)
{
    uint8_t i, n = 0;
    for (i = 0; i < eng.kb.nnotes; i++)
        if (eng.kb.own[i] & own)
            n++;
    return n;
}

void easel_engine_note_on(int32_t pitch_q8, int32_t vel_q15)
{
    easel_engine_note_on_own(pitch_q8, vel_q15, EASEL_OWN_KEY);
}

void easel_engine_note_off(void)        /* legacy: releases the newest key-held note */
{
    easel_218e_note_off(&eng.kb);
    engine_sync_note();
}

/* MIDI clock divisions: ticks (24 ppqn) per pulser pulse.
 * Order (slow -> fast): 1/1, 1/2, 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/32 */
static const uint8_t engine_clk_ticks[8] = { 96, 48, 24, 8, 12, 4, 6, 3 };

void easel_engine_clk_div_set(uint8_t idx)
{
    eng.clk_div = idx > 7u ? 7u : idx;
    easel_pulser_set_sync(&eng.pulser, eng.pulser.sync, engine_clk_ticks[eng.clk_div]);
}

void easel_engine_clk_src_set(uint8_t src)
{
    eng.clock_src = src > EASEL_CLK_EXT ? EASEL_CLK_INT : src;
    easel_engine_pulser_ctl(eng.pulser.running != 0u, eng.pulser_rate_ms, eng.clock_src == EASEL_CLK_MIDI);
}

/* transport: Start restarts the pattern, Stop halts the pulser, Continue resumes */
void easel_engine_transport(uint8_t cmd)
{
    if (cmd == EASEL_TRANSPORT_START) {
        easel_seq_5step_reset(&eng.seq);
        easel_218e_arp_reset(&eng.kb);
        eng.arp_div_cnt = 0;
        eng.pulser.phase = 0;
        eng.pulser.cnt = 0;
        eng.clk.since_blocks = 0;
        easel_pulser_set_run(&eng.pulser, 1);
    } else if (cmd == EASEL_TRANSPORT_STOP) {
        easel_pulser_set_run(&eng.pulser, 0);
    } else {
        easel_pulser_set_run(&eng.pulser, 1);
    }
}

void easel_engine_env_mode_set(uint8_t mode)
{
    eng.env_mode = mode > 2u ? 0u : mode;
    if (eng.env_mode == 1u && eng.env_sus_q15 <= 0) {   /* sustain needs a level to hold */
        eng.env_sus_q15 = 24576;
        easel_env_set_asd(&eng.env, eng.env_att_q15, eng.env_dec_q15, eng.env_sus_q15);
    }
    easel_env_set_sustain(&eng.env, eng.env_mode == 1u);
    easel_env_set_cycle(&eng.env, eng.env_mode == 2u);
}

void easel_engine_inv_set(int32_t amt_q15)
{
    eng.inv_amt = clampi(amt_q15, -32768, 32767);
    easel_inverter_set(&eng.inv, eng.inv_amt, eng.inv.g2);
}

void easel_engine_arp_div_set(uint8_t edges_per_step)
{
    eng.arp_div = edges_per_step < 1u ? 1u : edges_per_step > 8u ? 8u : edges_per_step;
    eng.arp_div_cnt = 0;
}

void easel_engine_fine_set(int32_t cents)
{
    eng.osc_fine_c = clampi(cents, -100, 100);
    eng.osc_fine_q8 = (eng.osc_fine_c * 256) / 100;     /* constant divisor, 32-bit */
}

void easel_engine_rand_rate_set(uint8_t rate)
{
    uint32_t k;
    eng.rand_rate = rate < 1u ? 1u : rate > 16u ? 16u : rate;
    k = (uint32_t)eng.rand_rate * eng.rand_rate * 128u;   /* 128 .. 32768 */
    easel_random_set_smooth(&eng.rnd, (int32_t)(k > 32767u ? 32767u : k));
}

void easel_engine_lpg_cut_set(uint8_t ch, int32_t q15)
{
    if (ch > 1u)
        return;
    eng.lpg_cut[ch] = clampi(q15, 0, 32767);
    /* 24..72 semitones; 14336 -> 45 st, the default */
    eng.lpg.ch[ch].cut_base = (24 << 8) + (int32_t)(((uint32_t)eng.lpg_cut[ch] * (48u << 8)) >> 15);
}

void easel_engine_arp_cfg(uint8_t mode, uint8_t oct, uint8_t latch, uint8_t gate_pct)
{
    easel_218e_set_arp_oct(&eng.kb, oct);
    easel_218e_set_arp_latch(&eng.kb, latch);
    eng.kb.arp_gate = (uint8_t)(gate_pct < 10u ? 10u : gate_pct > 100u ? 100u : gate_pct);
    easel_218e_set_arp(&eng.kb, (easel_arp_mode_t)mode);
    engine_sync_note();
}


/* ------------------------------------------------------------------ */
int easel_engine_init(const easel_engine_cfg_t *cfg)
{
    uint8_t ch;
    (void)cfg;

    engine_clear(&eng, (int)sizeof(eng));

    easel_osc_init(&eng.osc);
    easel_modosc_init(&eng.modosc);
    easel_wavefolder_init(&eng.wf);
    easel_dual_lpg_init(&eng.lpg);
    easel_seq_5step_init(&eng.seq);
    easel_env_init(&eng.env);
    easel_pulser_init(&eng.pulser);
    easel_random_init(&eng.rnd);
    easel_218e_init(&eng.kb);
    easel_inverter_init(&eng.inv);
    easel_patchbay_init(&eng.pb);
    easel_fx_spring_init(&eng.spring);
    easel_fx_delay_init(&eng.delay);

    /* default patch: the pulser clocks the env and strikes LPG1; the env opens
     * both LPGs, and the keys strike LPG2 (the mod-osc voice: it opens on
     * playing, not on the pulser). Mod osc -> FM + wavefolder drive, spring wet */
    easel_dual_lpg_set_decay(&eng.lpg, 0, 20000);
    easel_dual_lpg_set_decay(&eng.lpg, 1, 16000);
    easel_dual_lpg_set_mode(&eng.lpg, 0, EASEL_LPG_COMBO);
    easel_dual_lpg_set_mode(&eng.lpg, 1, EASEL_LPG_COMBO);

    easel_pulser_set_rate(&eng.pulser, 250);    /* 4 Hz */
    easel_pulser_set_run(&eng.pulser, 1);

    easel_env_set_asd(&eng.env, 2000, 12000, 0);
    easel_env_set_cycle(&eng.env, 0);

    easel_modosc_set_pitch(&eng.modosc, 69 << 8);        /* V/Oct: tracks the keyboard */
    easel_modosc_set_wave(&eng.modosc, 0);      /* tri */
    easel_osc_set_wave(&eng.osc, 0);            /* triangle principal */

    easel_218e_set_portamento(&eng.kb, 0);
    easel_218e_set_plate(&eng.kb, 0, 16384);

    eng.fm_index = 8192;                        /* Q15 0.25 */
    eng.fm_att = 32767;                         /* +1 */
    eng.am_depth = 4096;                        /* Q15 0.125 */
    eng.wf_drive = 12288;                       /* Q15 0.375 */
    eng.morph = 16384;                  /* fully folded: TIMBRE is audible from the first detent */
    eng.master = 32767;                         /* Q15 1.0 */
    eng.lpg1_mix = 32767;
    eng.lpg2_mix = 32767;               /* LPG2 (the mod-osc voice) is a full parallel voice, matched to LPG1 */
    eng.prev_pulse = 0;
    eng.note = 0;
    eng.pitch_q8 = 69 << 8;
    eng.freq_base_q8 = 0;               /* M3: coarse FREQ offset, added on top of the key pitch */
    eng.vel = 32767;
    eng.mon_out = 0;
    eng.env_att_q15 = 2000;             /* raw ASD (matches easel_env_set_asd below) */
    eng.env_dec_q15 = 12000;
    eng.env_sus_q15 = 0;
    eng.mod_pitch_q8 = 0;               /* mod osc: unison with the key (MOD OSC offsets it) */
    eng.pulser_rate_ms = 250;
    eng.pulser_sync = 0;
    eng.porta_q15 = 0;
    eng.midi_ch = 1;                    /* default: channel 1 */
    eng.clock_src = EASEL_CLK_INT;      /* internal clock */
    eng.clk_div = 2;                    /* MIDI: default 1/4 note (index 2 = 24 ticks, as before the wider range) */
    eng.clk.period_blocks = 86;         /* 250 ms until measured */
    eng.arp_div = 1;
    easel_engine_lpg_cut_set(0, 14336);          /* 45 semitones */
    easel_engine_lpg_cut_set(1, 14336);          /* 45 semitones, as LPG1: the mod-osc voice is open, not muffled */
    eng.mod_dest = 2;                   /* mod osc -> FM + AM, as before V1 */
    eng.pressure_scale = 32767;
    eng.inv_amt = 0;
    eng.rand_level = 32767;
    eng.rand_rate = 5;                  /* k = 3200 (was 4096 before V1: close enough) */
    easel_engine_rand_rate_set(5);

    /* default patchbay: seq pulse clocks the env (and strikes LPG1) */
    easel_patchbay_set(&eng.pb, EASEL_PATCH_SRC_SEQ_PULSE, EASEL_PATCH_DST_LPG1_STRIKE, 24576);
    easel_patchbay_set(&eng.pb, EASEL_PATCH_SRC_ENV, EASEL_PATCH_DST_LPG1_CUT, 24576);
    /* LPG2 (the mod-osc voice) opens on the keys, not on the pulser */
    easel_patchbay_set(&eng.pb, EASEL_PATCH_SRC_ENV, EASEL_PATCH_DST_LPG2_CUT, 24576);
    easel_patchbay_set(&eng.pb, EASEL_PATCH_SRC_RAND_SMOOTH, EASEL_PATCH_DST_OSC_FM, 4096);
    easel_patchbay_set(&eng.pb, EASEL_PATCH_SRC_KB_PRESSURE, EASEL_PATCH_DST_WF_DRIVE, 16384);
    easel_patchbay_set(&eng.pb, EASEL_PATCH_SRC_MODOSC, EASEL_PATCH_DST_WF_MORPH, 0);

    easel_seq_5step_set_run(&eng.seq, 1);
    easel_seq_5step_set_length(&eng.seq, 5);
    easel_seq_5step_set_cv(&eng.seq, 0, 0);
    easel_seq_5step_set_cv(&eng.seq, 1, 8192);
    easel_seq_5step_set_cv(&eng.seq, 2, 16384);
    easel_seq_5step_set_cv(&eng.seq, 3, 8192);
    easel_seq_5step_set_cv(&eng.seq, 4, 0);

    /* delay: off by default (mix 0 = bypassed); the working controls mirror it */
    eng.delay_time_ms = 250;
    eng.delay_feedback_q15 = 0;
    eng.delay_mix_q15 = 0;
    eng.delay_lp_q15 = 32767;                   /* bright repeats */
    eng.delay_sync_mode = 0;
    eng.delay_div = 2;                          /* clock sync: 1/1 */
    easel_fx_delay_set_time_ms(&eng.delay, eng.delay_time_ms);
    easel_fx_delay_set_feedback(&eng.delay, eng.delay_feedback_q15);
    easel_fx_delay_set_mix(&eng.delay, eng.delay_mix_q15);
    easel_fx_delay_set_damp(&eng.delay, eng.delay_lp_q15);
    easel_fx_delay_set_sync(&eng.delay, eng.delay_sync_mode, eng.delay_div);

    for (ch = 0; ch < EASEL_PATCH_DST_COUNT; ch++)
        eng.dst[ch] = 0;

    return EASEL_OK;
}

void easel_engine_reset(void)
{
    easel_engine_cfg_t cfg;
    engine_clear(&eng, (int)sizeof(eng));
    cfg.sample_rate = 44100u;
    cfg.block_size = CTL;
    cfg.nvoices = 1;
    cfg.nparts = 1;
    easel_engine_init(&cfg);
}


/* hold a one-shot for PULSE_BLOCKS blocks: arm on `fire`, then count down */
static int32_t engine_oneshot(uint8_t *cnt, int fire)
{
    int32_t level;
    if (fire)
        *cnt = PULSE_BLOCKS;
    level = *cnt ? 32767 : 0;
    if (*cnt)
        (*cnt)--;
    return level;
}

/* shared clock (S1/S3): sets eng.clk.edge for exactly one block per tick.
 * INT = the Pulser (its phase advances by CTL samples per block), MIDI = the
 * 24-ppqn divider inside the Pulser, EXT = a real key / MIDI note-on. */
static void engine_clock(int32_t *pulser_out)
{
    int32_t p = 0;
    uint8_t edge = 0;
    if (eng.clock_src == EASEL_CLK_EXT) {
        edge = eng.key_evt;
    } else {
        p = easel_pulser_process_block(&eng.pulser, CTL);
        edge = p != 0;
    }
    eng.key_evt = 0;
    if (eng.clk.since_blocks < 4096u)
        eng.clk.since_blocks++;
    if (edge) {
        if (eng.clk.since_blocks > 0u && eng.clk.since_blocks < 4096u)
            eng.clk.period_blocks = eng.clk.since_blocks;
        eng.clk.since_blocks = 0;
    }
    eng.clk.edge = edge;
    if (edge)
        eng.clk.count++;
    *pulser_out = p;
}

/* patch strike: a rising edge through the threshold strikes the LPG once */
static void engine_patch_strike(uint8_t ch, int32_t level, int direct)
{
    uint8_t high = level > 4096;
    if (high && !eng.strike_prev[ch] && !direct)
        easel_dual_lpg_strike(&eng.lpg, ch, level);
    eng.strike_prev[ch] = high;
}

/* control-rate pass: clock, env / seq / random / arp, patchbay */
static void engine_control_block(void)
{
    int32_t pulse, kb_pulse, env = 0, seq_cv, rand_smooth, trig, d;
    uint32_t i;

    engine_clock(&pulse);

    for (i = 0; i < CTL; i++)
        env = easel_env_process(&eng.env);      /* per-sample, Q30 state */

    /* everything that steps does so on the clock edge only */
    if (eng.clk.edge) {
        easel_seq_5step_clock(&eng.seq);
        easel_random_clock(&eng.rnd);
        if (eng.kb.arp_mode != EASEL_ARP_OFF && ++eng.arp_div_cnt >= eng.arp_div) {
            eng.arp_div_cnt = 0;
            easel_218e_arp_clock(&eng.kb);
            d = (int32_t)((eng.clk.period_blocks * eng.kb.arp_gate) / 100u);
            eng.arp_gate_cnt = (uint8_t)(d < 1 ? 1 : d > 255 ? 255 : d);
        }
    }
    /* arp gate length: the gate drops after gate% of the clock period */
    if (eng.kb.arp_mode != EASEL_ARP_OFF && eng.arp_gate_cnt) {
        if (--eng.arp_gate_cnt == 0 && eng.kb.arp_gate < 100u)
            eng.kb.gate = 0;
    }
    /* a sustaining envelope lets go when the gate is low */
    if (eng.env.stage == 2u && !eng.kb.gate)
        eng.env.stage = 3u;

    kb_pulse = easel_218e_pulse(&eng.kb);       /* note-on or arp step */
    trig = eng.clk.edge || kb_pulse;
    if (trig) {
        easel_env_trigger(&eng.env);
        easel_dual_lpg_strike(&eng.lpg, 0, eng.vel);    /* LPG1: the clock and the keys strike it */
    }
    if (kb_pulse)
        easel_dual_lpg_strike(&eng.lpg, 1, eng.vel);    /* LPG2 (mod-osc voice): the keys strike it, the pulser does not */

    /* the stage pulse is a one-shot (S2), whoever raised it */
    if (eng.seq.pulse) {
        eng.seq_pl = PULSE_BLOCKS;
        eng.seq.pulse = 0;
    }
    seq_cv = easel_seq_5step_cv(&eng.seq);
    rand_smooth = easel_random_smooth(&eng.rnd);
    if (eng.rand_mode) {                        /* smooth: the S&H glides to its new value */
        eng.rand_slew += (easel_random_sh(&eng.rnd) - eng.rand_slew) >> 2;
    } else {
        eng.rand_slew = easel_random_sh(&eng.rnd);
    }

    /* patchbay sources */
    eng.src[EASEL_PATCH_SRC_MODOSC] = 0;        /* filled audio-rate below */
    eng.src[EASEL_PATCH_SRC_ENV] = env;
    eng.src[EASEL_PATCH_SRC_PULSER] = engine_oneshot(&eng.pulser_pl, pulse != 0);
    eng.src[EASEL_PATCH_SRC_RAND_SH] = (int32_t)(((int64_t)eng.rand_slew * eng.rand_level) >> 15);
    eng.src[EASEL_PATCH_SRC_RAND_SMOOTH] = (int32_t)(((int64_t)rand_smooth * eng.rand_level) >> 15);
    eng.src[EASEL_PATCH_SRC_SEQ_CV] = seq_cv;
    eng.src[EASEL_PATCH_SRC_SEQ_PULSE] = eng.seq_pl ? 32767 : 0;
    if (eng.seq_pl)
        eng.seq_pl--;
    eng.src[EASEL_PATCH_SRC_KB_PITCH] = eng.kb.pitch_q8 >> 8;   /* Q8 -> Q15-ish */
    eng.src[EASEL_PATCH_SRC_KB_PRESSURE] =
        (int32_t)(((int64_t)easel_218e_pressure_cv(&eng.kb) * eng.pressure_scale) >> 15);
    eng.src[EASEL_PATCH_SRC_KB_PULSE] = engine_oneshot(&eng.kb_pl, kb_pulse != 0);
    eng.src[EASEL_PATCH_SRC_INV] = easel_inverter_process(&eng.inv, env, seq_cv);
    easel_patchbay_process(&eng.pb, eng.src, eng.dst);

    /* apply control destinations to the audio modules (P1: every one is read) */
    easel_osc_set_fm(&eng.osc,
        eng.fm_index + (int32_t)(((int64_t)eng.dst[EASEL_PATCH_DST_OSC_FM] * 8192) >> 15),
        eng.fm_att);
    easel_osc_set_am(&eng.osc,
        eng.am_depth + (int32_t)(((int64_t)eng.dst[EASEL_PATCH_DST_OSC_AM] * 16384) >> 15));
    easel_wavefolder_set_timbre(&eng.wf,
        eng.wf_drive + (int32_t)(((int64_t)eng.dst[EASEL_PATCH_DST_WF_DRIVE] * 16384) >> 15));
    easel_wavefolder_set_symmetry(&eng.wf, eng.symmetry);
    easel_wavefolder_set_morph(&eng.wf,
        clampi(eng.morph + eng.dst[EASEL_PATCH_DST_WF_MORPH], 0, 32767), 0);
    eng.pitch_mod_q8 = (int32_t)(((int64_t)eng.dst[EASEL_PATCH_DST_OSC_PITCH] * (12 << 8)) >> 15);
    eng.lpg.ch[0].cut_mod = (int32_t)(((int64_t)eng.dst[EASEL_PATCH_DST_LPG1_CUT] * (24 << 8)) >> 15);
    eng.lpg.ch[1].cut_mod = (int32_t)(((int64_t)eng.dst[EASEL_PATCH_DST_LPG2_CUT] * (24 << 8)) >> 15);
    eng.spring.mix_mod = eng.dst[EASEL_PATCH_DST_SPRING_MIX];
    eng.master_mod = eng.dst[EASEL_PATCH_DST_MASTER];
    /* the delay: a clock-synced time follows the measured clock every block */
    if (eng.delay_sync_mode)
        easel_fx_delay_set_clock(&eng.delay, eng.clk.period_blocks);
    engine_patch_strike(0, eng.dst[EASEL_PATCH_DST_LPG1_STRIKE], trig);
    engine_patch_strike(1, eng.dst[EASEL_PATCH_DST_LPG2_STRIKE], kb_pulse);

    engine_sync_note();
}

int easel_engine_process(easel_sample_t *out_l, easel_sample_t *out_r, uint32_t n)
{
    uint32_t i;
    if (!out_l || !out_r || n == 0)
        return EASEL_OK;

    /* control rate: once per block */
    engine_control_block();

    for (i = 0; i < n; i++) {
        int32_t pitch, mod, osc_out, folded, l1, l2, mix, delayed, spring, out;
        uint8_t sync_trig;

        pitch = easel_218e_pitch_cv(&eng.kb) + eng.freq_base_q8 +   /* 208 FREQ offset */
                eng.osc_fine_q8 + eng.pitch_mod_q8;                  /* fine tune + patch PIT */
        easel_osc_set_pitch(&eng.osc, pitch);
        /* the mod osc (LPG2 source) tracks the same pitch: LPG2 is a full
         * voice. MOD OSC offsets it in semitones. */
        easel_modosc_set_pitch(&eng.modosc, clampi(pitch + eng.mod_pitch_q8, 0, 131 << 8));

        mod = easel_modosc_process(&eng.modosc);
        eng.src[EASEL_PATCH_SRC_MODOSC] = mod;

        /* sync from the mod osc (square rising edge) */
        sync_trig = (mod > 0) ? 1 : 0;

        /* mod osc destination: 0 FM, 1 AM, 2 both, 3 off */
        osc_out = easel_osc_process(&eng.osc,
                                    (eng.mod_dest == 0u || eng.mod_dest == 2u) ? mod : 0,
                                    (eng.mod_dest == 1u || eng.mod_dest == 2u) ? mod : 0,
                                    sync_trig);
        folded = easel_wavefolder_process(&eng.wf, osc_out);

        l1 = easel_dual_lpg_process(&eng.lpg, 0, folded);
        l2 = easel_dual_lpg_process(&eng.lpg, 1, mod);

        mix = (int32_t)(((int64_t)l1 * eng.lpg1_mix) >> 15) +
              (int32_t)(((int64_t)l2 * eng.lpg2_mix) >> 15);
        delayed = easel_fx_delay_process(&eng.delay, mix);
        spring = easel_fx_spring_process(&eng.spring, delayed);
        out = sat_knee(spring);
        out = (int32_t)(((int64_t)out * clampi(eng.master + eng.master_mod, 0, 32767)) >> 15);

        out_l[i] = out;
        out_r[i] = out;
        eng.mon_out = out;              /* M3: scope tap (last rendered sample) */
    }
    return EASEL_OK;
}



/* ------------------------------------------------------------------ */
/* legacy control API (kept from M1)                                  */
void easel_engine_seq_set(uint32_t steps, uint32_t pulses, int32_t rotation)
{
    (void)pulses; (void)rotation;
    easel_seq_5step_set_length(&eng.seq, (uint8_t)steps);
}

void easel_engine_rand_set(int32_t min, int32_t max, uint32_t step_len_blocks)
{
    (void)min; (void)max; (void)step_len_blocks;
}

void easel_engine_lpg_set(int32_t strike, int32_t attack, int32_t decay, int32_t resonance, int32_t level)
{
    (void)strike; (void)attack; (void)resonance;
    easel_dual_lpg_set_decay(&eng.lpg, 0, decay);
    easel_dual_lpg_set_decay(&eng.lpg, 1, decay);
    easel_dual_lpg_set_level(&eng.lpg, 0, level);
    easel_dual_lpg_set_level(&eng.lpg, 1, level);
}

void easel_engine_set_param(uint32_t param_id, int16_t value)
{
    switch (param_id) {
    case EASEL_P_FREQ:
        easel_engine_note_on(((int32_t)value) << 8, 32767);
        break;
    case EASEL_P_PITCH:
        easel_engine_note_on((((int32_t)value + 69) & 131) << 8, 32767);
        break;
    case EASEL_P_FM_DEPTH:
        eng.fm_index = clampi(value, 0, 32767);
        break;
    case EASEL_P_AM_DEPTH:
        eng.am_depth = clampi(value, 0, 32767);
        break;
    case EASEL_P_WAVEFOLDER:
        eng.wf_drive = clampi(value, 0, 32767);
        break;
    case EASEL_P_LPG_DECAY:
        easel_dual_lpg_set_decay(&eng.lpg, 0, clampi(value, 0, 32767));
        break;
    case EASEL_P_MOD_RATIO:
        /* value is the mod osc offset in semitones (key-tracked) */
        eng.mod_pitch_q8 = clampi((int32_t)value << 8, -(24 << 8), 24 << 8);
        break;
    default:
        break;
    }
}

void easel_engine_clock_update(uint8_t midi_byte)
{
    if (midi_byte == 0xF8u)
        easel_pulser_midi_clock(&eng.pulser);
    else if (midi_byte == 0xFAu)
        easel_engine_transport(EASEL_TRANSPORT_START);
    else if (midi_byte == 0xFBu)
        easel_engine_transport(EASEL_TRANSPORT_CONT);
    else if (midi_byte == 0xFCu)
        easel_engine_transport(EASEL_TRANSPORT_STOP);
}

/* ------------------------------------------------------------------ */
/* M3 control API: the UI / MIDI / preset layers drive the engine     */
/* through these (same TU on the target, included directly in tests). */
easel_engine_state_t *easel_engine_state(void)
{
    return &eng;
}

void easel_engine_env_set(int32_t att_q15, int32_t dec_q15, int32_t sus_q15, uint8_t sus_on, uint8_t cycle)
{
    eng.env_att_q15 = clampi(att_q15, 0, 32767);
    eng.env_dec_q15 = clampi(dec_q15, 0, 32767);
    eng.env_sus_q15 = clampi(sus_q15, 0, 32767);
    easel_env_set_asd(&eng.env, eng.env_att_q15, eng.env_dec_q15, eng.env_sus_q15);
    easel_env_set_sustain(&eng.env, sus_on);
    easel_env_set_cycle(&eng.env, cycle);
}

void easel_engine_lpg_cfg(uint8_t ch, easel_lpg_mode_t mode, int32_t level_q15)
{
    if (ch > 1u)
        return;
    easel_dual_lpg_set_mode(&eng.lpg, ch, mode);
    easel_dual_lpg_set_level(&eng.lpg, ch, clampi(level_q15, 0, 32767));
}

void easel_engine_seq_ctl(uint8_t run, uint8_t nsteps)
{
    easel_seq_5step_set_run(&eng.seq, run);
    if (nsteps)
        easel_seq_5step_set_length(&eng.seq, nsteps);
}

void easel_engine_seq_cv_set(uint8_t step, int32_t cv_q15)
{
    if (step < 5u)
        easel_seq_5step_set_cv(&eng.seq, step, clampi(cv_q15, -32768, 32767));
}

void easel_engine_arp_set(easel_arp_mode_t mode)
{
    easel_218e_set_arp(&eng.kb, mode);
}

void easel_engine_porta_set(int32_t glide_q15)
{
    eng.porta_q15 = clampi(glide_q15, 0, 32767);
    easel_218e_set_portamento(&eng.kb, eng.porta_q15);
}

void easel_engine_pulser_ctl(uint8_t run, int32_t rate_ms, uint8_t sync)
{
    easel_pulser_set_run(&eng.pulser, run);
    if (rate_ms > 0) {
        eng.pulser_rate_ms = rate_ms;
        easel_pulser_set_rate(&eng.pulser, rate_ms);
    }
    eng.pulser_sync = sync != 0u;
    easel_pulser_set_sync(&eng.pulser, eng.pulser_sync, engine_clk_ticks[eng.clk_div]);
}

void easel_engine_master_set(int32_t level_q15)
{
    eng.master = clampi(level_q15, 0, 32767);
}

void easel_engine_freqbase_set(int32_t q8)
{
    eng.freq_base_q8 = q8;
}

/* --- delay (the DELAY page; the delay sits before the spring) --- */
void easel_engine_delay_set_time_ms(int32_t ms)
{
    eng.delay_time_ms = clampi(ms, 1, (int32_t)EASEL_DELAY_MAX_MS);
    easel_fx_delay_set_time_ms(&eng.delay, eng.delay_time_ms);
}

void easel_engine_delay_set_feedback(int32_t q15)
{
    eng.delay_feedback_q15 = clampi(q15, 0, 32767);
    easel_fx_delay_set_feedback(&eng.delay, eng.delay_feedback_q15);
}

void easel_engine_delay_set_mix(int32_t q15)
{
    eng.delay_mix_q15 = clampi(q15, 0, 32767);
    easel_fx_delay_set_mix(&eng.delay, eng.delay_mix_q15);
}

void easel_engine_delay_set_damp(int32_t q15)
{
    eng.delay_lp_q15 = clampi(q15, 0, 32767);
    easel_fx_delay_set_damp(&eng.delay, eng.delay_lp_q15);
}

void easel_engine_delay_set_sync(uint8_t mode, uint8_t div)
{
    eng.delay_sync_mode = mode > 1u ? 1u : mode;
    eng.delay_div = div > 5u ? 5u : div;
    easel_fx_delay_set_sync(&eng.delay, eng.delay_sync_mode, eng.delay_div);
}
