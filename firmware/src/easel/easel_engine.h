/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * EaselEngine: single-track Buchla Easel-inspired synthesis engine (M2).
 *
 * Signal flow (ARCHITECTURE_BUCHLA.md §4):
 *   218e keys --portamento--> Complex Osc Pitch (V/Oct)
 *   MIDI notes --'
 *   Mod Osc --FM--> Complex Osc pitch
 *          --AM--> Complex Osc amplitude
 *          --Timbre--> Wavefolder drive
 *   Complex Osc -> Wavefolder -> LPG 1 -> West Coast Mixer
 *   Mod Osc     -----------------------> LPG 2 ---->
 *   5-step Seq / Env / Random / Pulser -> control sources
 *   Inverter / attenuverter -> virtual patch destinations
 *   Mixer -> Delay -> Spring Reverb -> Limiter -> FM1 I2S
 *
 * All modules are fixed-point Q15/Q24/Q32, block-rate (CTL) processing.
 * No dynamic allocation, no blocking I/O in audio callbacks.
 */
#ifndef EASEL_ENGINE_H
#define EASEL_ENGINE_H

#include <stdint.h>
#include "easel_types.h"
#include "easel_modules.h"
#include "easel_fx_delay.h"

/* --- Engine configuration --- */
typedef struct {
    uint32_t sample_rate;   /* FS, e.g., 44100 */
    uint32_t block_size;    /* CTL: typically 128 */
    uint32_t nvoices;       /* voices (we use 1) */
    uint32_t nparts;        /* parts (we use 1) */
} easel_engine_cfg_t;

/* One-shot pulses (stage pulse, pulser, key pulse) stay high for this many
 * control blocks (~2.9 ms each at CTL 128 / 44.1 kHz): ~5 ms, never a level. */
#define PULSE_BLOCKS 2u

/* Shared clock, computed once per control block (S1/S3). `edge` is true for
 * exactly one block per clock tick; the sequencer, the arpeggiator and the
 * random sample-and-hold advance only on it, never on a pulse level. */
typedef struct {
    uint8_t  edge;             /* 1 for exactly one block per tick          */
    uint32_t period_blocks;    /* measured tick-to-tick time (blocks)       */
    uint32_t since_blocks;     /* blocks since the last tick                */
    uint32_t count;            /* total ticks (the UI blinks PLAY on a change) */
} easel_clk_t;

enum { EASEL_CLK_INT = 0, EASEL_CLK_MIDI = 1, EASEL_CLK_EXT = 2 };
enum { EASEL_TRANSPORT_START = 0, EASEL_TRANSPORT_STOP = 1, EASEL_TRANSPORT_CONT = 2 };

/* --- Engine global state: every module's state lives here --- */
typedef struct {
    /* §3 module instances */
    easel_osc_state_t osc;
    easel_modosc_state_t modosc;
    easel_wavefolder_state_t wf;
    easel_dual_lpg_state_t lpg;
    easel_seq_5step_state_t seq;
    easel_env_state_t env;
    easel_pulser_state_t pulser;
    easel_random_state_t rnd;
    easel_218e_state_t kb;
    easel_inverter_state_t inv;
    easel_patchbay_state_t pb;
    easel_fx_spring_state_t spring;
    easel_fx_delay_state_t delay;

    /* patch sources / destinations (control-rate, computed per block) */
    int32_t src[EASEL_PATCH_SRC_COUNT];
    int32_t dst[EASEL_PATCH_DST_COUNT];

    /* mixer / master */
    int32_t lpg1_mix;               /* Q15 */
    int32_t lpg2_mix;               /* Q15 */
    int32_t master;                 /* Q15 output level */

    /* performance state */
    uint32_t note;                  /* a note is held */
    int32_t  pitch_q8;              /* current held pitch (Q8) */
    int32_t  freq_base_q8;          /* M3: 208-style coarse FREQ offset added to the key pitch (Q8) */
    int32_t  vel;                   /* Q15 note velocity */
    int32_t  mon_out;               /* M3: last rendered sample (scope tap, read by the UI) */

    /* M3 raw control values (the working patch; UI / MIDI write them, the
     * presets serialize them, easel_engine_*_set applies them) */
    int32_t  env_att_q15, env_dec_q15, env_sus_q15;   /* envelope ASD */
    int32_t  mod_pitch_q8;                            /* mod osc pitch offset (Q8 semitones, key-tracked) */
    int32_t  pulser_rate_ms;                          /* internal rate (ms) */
    int32_t  porta_q15;                               /* touch-keyboard portamento */
    uint8_t  pulser_sync;                             /* 1 = MIDI clock sync */
    uint8_t  midi_ch;                                 /* 1..16, 0 = OMNI */
    uint8_t  clock_src;                               /* EASEL_CLK_INT / MIDI / EXT */
    uint8_t  clk_div;                                 /* MIDI division: 0 1/4, 1 1/8, 2 1/16, 3 1/32 */
    easel_clk_t clk;
    uint8_t  seq_pl, pulser_pl, kb_pl;                /* one-shot hold counters (blocks) */
    uint8_t  strike_prev[2];                          /* patch strike edge detect */
    uint8_t  arp_gate_cnt;                            /* blocks until the arp gate drops */
    uint8_t  key_evt;                                 /* a key / MIDI note-on arrived (EXT clock) */
    uint8_t  arp_div, arp_div_cnt;                    /* arp steps every arp_div clock edges (1/2/4/8) */
    int32_t  rand_slew;                               /* smoothed S&H (rand_mode 1) */
    int32_t  pitch_mod_q8;                            /* patch PIT destination (Q8 semitones) */
    int32_t  master_mod;                              /* patch MAS destination (Q15) */
    /* V1 polish controls (plain stores, picked up by the next block) */
    int32_t  lpg_cut[2];                              /* LPG cutoff base Q15 -> 24..72 st (default 45 st) */
    int32_t  osc_fine_q8;                             /* fine tune (Q8 semitones, +-1 st) */
    int32_t  symmetry;                                /* wavefolder symmetry Q15 (+-) */
    int32_t  morph;                                   /* wavefolder morph Q15 */
    uint8_t  mod_dest;                                /* 0 FM, 1 AM, 2 BOTH, 3 OFF */
    uint8_t  env_mode;                                /* 0 single, 1 sustain, 2 cycle */
    uint8_t  rand_mode;                               /* 0 stepped, 1 smooth */
    int32_t  inv_amt;                                 /* inverter gain Q15 (env input) */
    int32_t  rand_level;                              /* random sources' level Q15 */
    int32_t  osc_fine_c;                              /* fine tune in cents (-100..100) */
    uint8_t  rand_rate;                               /* smooth-random rate 1..16 */
    int32_t  pressure_scale;                          /* pressure CV scale Q15 */
    int32_t  prev_pulse;            /* (unused since V1: edges come from the clock) */
    int32_t  fm_index;              /* Q15 base FM index */
    int32_t  fm_att;                /* Q15 FM attenuverter */
    int32_t  am_depth;              /* Q15 AM depth */
    int32_t  wf_drive;              /* Q15 wavefolder drive */
    /* delay: the working controls (the UI / presets write them, the
     * easel_engine_delay_set_* functions apply them) */
    int32_t  delay_time_ms;         /* free-running time 1..500 ms */
    int32_t  delay_feedback_q15;    /* feedback 0..32767 */
    int32_t  delay_mix_q15;         /* wet 0..32767 (0 = the effect bypasses) */
    int32_t  delay_lp_q15;          /* feedback damp: 0 dark .. 32767 bright */
    uint8_t  delay_sync_mode;       /* 0 = ms, 1 = clock-synced */
    uint8_t  delay_div;             /* clock division 0..5: 1/4 .. 8/1 */
} easel_engine_state_t;

/* --- Function prototypes --- */
extern int easel_engine_init(const easel_engine_cfg_t *cfg);
extern int easel_engine_process(easel_sample_t *out_l, easel_sample_t *out_r, uint32_t n);
extern void easel_engine_reset(void);
extern void easel_engine_seq_set(uint32_t steps, uint32_t pulses, int32_t rotation);
extern void easel_engine_rand_set(int32_t min, int32_t max, uint32_t step_len_blocks);
extern void easel_engine_lpg_set(int32_t strike, int32_t attack, int32_t decay, int32_t resonance, int32_t level);
extern void easel_engine_set_param(uint32_t param_id, int16_t value);
extern void easel_engine_clock_update(uint8_t midi_byte);
extern uint32_t easel_engine_get_ppqn(void);
extern uint32_t easel_engine_get_interval_ms(void);

/* 218e / performance hooks used by easel_main.c and the host tests */
extern void easel_engine_note_on(int32_t pitch_q8, int32_t vel_q15);
extern void easel_engine_note_off(void);
/* owner-aware note API (keys / MIDI share one list) */
extern void easel_engine_note_on_own(int32_t pitch_q8, int32_t vel_q15, uint8_t own);
extern void easel_engine_note_off_own(int32_t pitch_q8, uint8_t own);
extern void easel_engine_release_owner(uint8_t own);
extern uint8_t easel_engine_count_owner(uint8_t own);
extern void easel_engine_transport(uint8_t cmd);
extern void easel_engine_clk_div_set(uint8_t idx);
extern void easel_engine_clk_src_set(uint8_t src);
extern void easel_engine_env_mode_set(uint8_t mode);
extern void easel_engine_inv_set(int32_t amt_q15);
extern void easel_engine_arp_div_set(uint8_t edges_per_step);
extern void easel_engine_fine_set(int32_t cents);
extern void easel_engine_rand_rate_set(uint8_t rate);
extern void easel_engine_lpg_cut_set(uint8_t ch, int32_t q15);
extern void easel_engine_arp_cfg(uint8_t mode, uint8_t oct, uint8_t latch, uint8_t gate_pct);

/* --- M3 control API: UI / MIDI / presets (single-TU aware; also host-testable) */
extern easel_engine_state_t *easel_engine_state(void);
extern void easel_engine_env_set(int32_t att_q15, int32_t dec_q15, int32_t sus_q15, uint8_t sus_on, uint8_t cycle);
extern void easel_engine_lpg_cfg(uint8_t ch, easel_lpg_mode_t mode, int32_t level_q15);
extern void easel_engine_seq_ctl(uint8_t run, uint8_t nsteps);
extern void easel_engine_seq_cv_set(uint8_t step, int32_t cv_q15);
extern void easel_engine_arp_set(easel_arp_mode_t mode);
extern void easel_engine_porta_set(int32_t glide_q15);
extern void easel_engine_pulser_ctl(uint8_t run, int32_t rate_ms, uint8_t sync);
extern void easel_engine_master_set(int32_t level_q15);
extern void easel_engine_freqbase_set(int32_t q8);

/* --- delay (the DELAY page; the delay sits before the spring) --- */
extern void easel_engine_delay_set_time_ms(int32_t ms);
extern void easel_engine_delay_set_feedback(int32_t q15);
extern void easel_engine_delay_set_mix(int32_t q15);
extern void easel_engine_delay_set_damp(int32_t q15);
extern void easel_engine_delay_set_sync(uint8_t mode, uint8_t div);

#endif /* EASEL_ENGINE_H */