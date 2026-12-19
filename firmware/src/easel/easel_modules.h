/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Shared module API for the Buchla 208C / 218e Easel DSP (M2).
 *
 * Every module owns a plain state struct (no dynamic allocation, no FPU);
 * the engine embeds all of them in easel_engine_state_t and the host tests
 * include the implementation .c directly, so everything is fixed-point and
 * deterministic. Audio is Q15 (int32_t), phases are Q32, one-pole envelope
 * coefficients are Q24 (ENV_K_ATT / ENV_K_DEC in obv_tables.h).
 */
#ifndef EASEL_MODULES_H
#define EASEL_MODULES_H

#include "easel_types.h"
#include "../obv_dsp.h"

/* per-sample Q24 one-pole coefficient for an exponential with time
 * constant `ms` at 44.1 kHz: k = 1 - exp(-1/T) ~ 1/(T+1) (no FPU).
 * Used by the LPG vactrol and the envelope generator. */
static inline int32_t easel_ms_to_k24(int32_t ms)
{
    uint32_t t;
    if (ms <= 0) ms = 1;
    if (ms > 60000) ms = 60000;
    t = ((uint32_t)ms * 44100u) / 1000u;            /* samples; 32-bit, constant divisor */
    if (t == 0) t = 1;
    return (int32_t)((1u << 24) / (t + 1u));
}

/* ------------------------------------------------------------------ */
/* 1. Complex (principal) oscillator: triangle/sine/square, V/Oct + linear
 *    FM, FM-index attenuverter, hard/soft sync, Q32 phase accumulator. */
typedef struct {
    uint32_t phase;        /* Q32 phase accumulator                     */
    uint32_t inc;          /* Q32 phase increment per sample            */
    int32_t  fm_index;     /* Q15 FM index 0..32767                     */
    int32_t  fm_att;       /* Q15 FM attenuverter -32768..32767         */
    int32_t  am_depth;     /* Q15 AM depth 0..32767                     */
    uint8_t  wave;         /* 0 = triangle, 1 = sine, 2 = square        */
    uint8_t  sync_mode;    /* 0 = none, 1 = hard, 2 = soft              */
    int32_t  sync_amt;     /* Q15 soft-sync pull (0..32767)             */
    uint8_t  prev_sync;    /* previous sync input (edge detect)         */
} easel_osc_state_t;

void    easel_osc_init(easel_osc_state_t *s);
void    easel_osc_set_pitch(easel_osc_state_t *s, int32_t pitch_q8);   /* V/Oct, MIDI note << 8 */
void    easel_osc_set_freq(easel_osc_state_t *s, int32_t hz_q16);      /* Hz << 16 */
void    easel_osc_set_fm(easel_osc_state_t *s, int32_t index_q15, int32_t att_q15);
void    easel_osc_set_am(easel_osc_state_t *s, int32_t depth_q15);
void    easel_osc_set_wave(easel_osc_state_t *s, uint8_t wave);
void    easel_osc_set_sync(easel_osc_state_t *s, uint8_t mode);
int32_t easel_osc_process(easel_osc_state_t *s, int32_t fm_cv, int32_t am_cv, int32_t sync_trig);
void    easel_osc_process_block(easel_osc_state_t *s, const int32_t *fm, const int32_t *am,
                                const int32_t *sync, int32_t *out, uint32_t n);

/* ------------------------------------------------------------------ */
/* 2. Modulation oscillator: audio / LFO ranges, tri/saw/sq.           */
typedef struct {
    uint32_t phase;        /* Q32 phase accumulator                     */
    uint32_t inc;          /* Q32 phase increment per sample            */
    uint8_t  wave;         /* 0 = tri, 1 = saw, 2 = sq                  */
    uint8_t  range;        /* 0 = audio, 1 = LFO (inc pre-scaled)       */
} easel_modosc_state_t;

void    easel_modosc_init(easel_modosc_state_t *s);
void    easel_modosc_set_freq(easel_modosc_state_t *s, int32_t hz_q16);
void    easel_modosc_set_pitch(easel_modosc_state_t *s, int32_t pitch_q8);
void    easel_modosc_set_wave(easel_modosc_state_t *s, uint8_t wave);
void    easel_modosc_set_range(easel_modosc_state_t *s, uint8_t range);
int32_t easel_modosc_process(easel_modosc_state_t *s);
void    easel_modosc_process_block(easel_modosc_state_t *s, int32_t *out, uint32_t n);

/* ------------------------------------------------------------------ */
/* 3. Wavefolder: multi-stage asymmetric diode-style fold. TIMBRE is the
 *    gain into fixed fold rails (level-matched), symmetry skews them,
 *    offset biases the folded path, morph sine -> folded -> saw/sq.   */
typedef struct {
    int32_t drive;         /* Q15 timbre: gain into the rails 0..32767 */
    int32_t symmetry;      /* Q15 -32768..32767                         */
    int32_t offset;        /* Q15 pre-fold offset (the folded path only)*/
    int32_t morph;         /* Q15 0 = dry .. 32767 = saw/sq             */
    uint8_t wave;          /* morph target: 0 = saw, 1 = square         */
    int32_t dcx, dcy;      /* folded-path DC blocker: the fold bias must
                            * not ride a DC offset into the chain       */
} easel_wavefolder_state_t;

void    easel_wavefolder_init(easel_wavefolder_state_t *s);
void    easel_wavefolder_set_timbre(easel_wavefolder_state_t *s, int32_t drive_q15);
void    easel_wavefolder_set_symmetry(easel_wavefolder_state_t *s, int32_t sym_q15);
void    easel_wavefolder_set_offset(easel_wavefolder_state_t *s, int32_t off_q15);
void    easel_wavefolder_set_morph(easel_wavefolder_state_t *s, int32_t morph_q15, uint8_t wave);
int32_t easel_wavefolder_process(easel_wavefolder_state_t *s, int32_t in);
void    easel_wavefolder_process_block(easel_wavefolder_state_t *s, const int32_t *in, int32_t *out, uint32_t n);

/* ------------------------------------------------------------------ */
/* 4. Dual 292-style low-pass gate: vactrol response, LPF/VCA/Combo.   */
typedef enum {
    EASEL_LPG_LPF = 0,      /* filter only, cutoff tracks the vactrol  */
    EASEL_LPG_VCA = 1,      /* VCA only                                 */
    EASEL_LPG_COMBO = 2     /* filter + VCA                             */
} easel_lpg_mode_t;

typedef struct {
    int32_t   env;         /* Q15 vactrol envelope (acc >> 15)          */
    int32_t   acc;         /* Q30 accumulator: small steps no longer round to 0 */
    int32_t   cut_mod;     /* Q8 semitones added to the cutoff (patchbay / UI) */
    int32_t   peak;        /* Q15 strike peak (velocity)                */
    uint8_t   struck;      /* envelope running                          */
    uint8_t   mode;        /* easel_lpg_mode_t                          */
    int32_t   k_dec;       /* Q24 per-sample decay (ENV_K_DEC)          */
    int32_t   cut_base;    /* Q8 semitone cutoff at env 0               */
    int32_t   cut_range;   /* Q8 semitone sweep to env full             */
    int32_t   level;       /* Q15 output level                          */
    lad_coef_t ladc;       /* ladder filter (LPF / combo)               */
    lad_state_t lads;
} easel_lpg_ch_t;

typedef struct {
    easel_lpg_ch_t ch[2];
} easel_dual_lpg_state_t;

void    easel_dual_lpg_init(easel_dual_lpg_state_t *s);
void    easel_dual_lpg_strike(easel_dual_lpg_state_t *s, uint8_t ch, int32_t vel_q15);
void    easel_dual_lpg_set_mode(easel_dual_lpg_state_t *s, uint8_t ch, easel_lpg_mode_t mode);
void    easel_dual_lpg_set_decay(easel_dual_lpg_state_t *s, uint8_t ch, int32_t decay_q15);
void    easel_dual_lpg_set_level(easel_dual_lpg_state_t *s, uint8_t ch, int32_t level_q15);
int32_t easel_dual_lpg_process(easel_dual_lpg_state_t *s, uint8_t ch, int32_t in);
void    easel_dual_lpg_process_block(easel_dual_lpg_state_t *s, uint8_t ch,
                                     const int32_t *in, int32_t *out, uint32_t n);

/* ------------------------------------------------------------------ */
/* 5. 5-step sequential voltage source: 3..5 stages, per-step CV,
 *    stage pulses, seq / random / addressable modes.                  */
typedef enum {
    EASEL_SEQ_MODE_SEQ = 0,   /* run the steps in order                 */
    EASEL_SEQ_MODE_RAND = 1,  /* random step on every clock             */
    EASEL_SEQ_MODE_ADDR = 2   /* jump to the addressed step             */
} easel_seq_5step_mode_t;

typedef struct {
    uint8_t   nsteps;      /* 3..5                                       */
    uint8_t   mode;        /* easel_seq_5step_mode_t                     */
    uint8_t   pos;         /* current step                               */
    uint8_t   addr;        /* addressable mode target step               */
    int32_t   cv[5];       /* Q15 per-step CV                            */
    uint32_t  rng;         /* xorshift PRNG state                        */
    int32_t   pulse;       /* Q15 stage pulse (one block high)           */
    uint8_t   running;     /* run / stop                                 */
} easel_seq_5step_state_t;

void    easel_seq_5step_init(easel_seq_5step_state_t *s);
void    easel_seq_5step_set_length(easel_seq_5step_state_t *s, uint8_t n);
void    easel_seq_5step_set_cv(easel_seq_5step_state_t *s, uint8_t step, int32_t cv_q15);
void    easel_seq_5step_set_mode(easel_seq_5step_state_t *s, easel_seq_5step_mode_t mode);
void    easel_seq_5step_set_addr(easel_seq_5step_state_t *s, uint8_t step);
void    easel_seq_5step_set_run(easel_seq_5step_state_t *s, uint8_t run);
int32_t easel_seq_5step_clock(easel_seq_5step_state_t *s);   /* advance, returns stage pulse Q15 */
int32_t easel_seq_5step_cv(const easel_seq_5step_state_t *s);
void    easel_seq_5step_reset(easel_seq_5step_state_t *s);          /* back to step 0 */


/* ------------------------------------------------------------------ */
/* 6. Envelope generator: ASD + sustain on/off, self-trigger, pulse.   */
typedef struct {
    int32_t   env;         /* Q15 envelope output (acc >> 15)           */
    int32_t   acc;         /* Q30 accumulator: small steps no longer round to 0 */
    int32_t   k_att;       /* Q24 per-sample attack                     */
    int32_t   k_dec;       /* Q24 per-sample decay                      */
    int32_t   sus;         /* Q15 sustain level                         */
    uint8_t   sus_on;      /* sustain enabled                           */
    uint8_t   cycle;       /* self-trigger                              */
    uint8_t   stage;       /* 0 idle, 1 attack, 2 sustain, 3 decay      */
    int32_t   pulse;       /* Q15 trigger pulse                         */
} easel_env_state_t;

void    easel_env_init(easel_env_state_t *s);
void    easel_env_set_asd(easel_env_state_t *s, int32_t att_q15, int32_t dec_q15, int32_t sus_q15);
void    easel_env_set_sustain(easel_env_state_t *s, uint8_t on);
void    easel_env_set_cycle(easel_env_state_t *s, uint8_t cycle);
void    easel_env_trigger(easel_env_state_t *s);
int32_t easel_env_process(easel_env_state_t *s);

/* ------------------------------------------------------------------ */
/* 7. Pulser: internal-rate clock or MIDI-clock-synced trigger source. */
typedef struct {
    uint32_t  inc;         /* Q32 per-sample phase increment            */
    uint32_t  phase;       /* Q32 phase accumulator                     */
    uint8_t   running;
    uint8_t   sync;        /* 1 = MIDI clock sync                       */
    uint16_t  div;         /* MIDI clock divider (24 ppqn)              */
    uint16_t  cnt;         /* MIDI clock counter                        */
    int32_t   pulse;       /* Q15 trigger output                        */
} easel_pulser_state_t;

void    easel_pulser_init(easel_pulser_state_t *s);
void    easel_pulser_set_rate(easel_pulser_state_t *s, int32_t ms);
void    easel_pulser_set_run(easel_pulser_state_t *s, uint8_t run);
void    easel_pulser_set_sync(easel_pulser_state_t *s, uint8_t on, uint16_t div);
void    easel_pulser_midi_clock(easel_pulser_state_t *s);   /* one 24ppqn tick */
int32_t easel_pulser_process(easel_pulser_state_t *s);                   /* advance by ONE sample */
int32_t easel_pulser_process_block(easel_pulser_state_t *s, uint32_t n); /* advance by n samples, one pulse at most */

/* ------------------------------------------------------------------ */
/* 8. Source of uncertainty: stepped (S&H) + smooth random CV.         */
typedef struct {
    uint32_t  rng;         /* xorshift PRNG state                       */
    int32_t   sh;          /* Q15 sample & hold output                  */
    int32_t   smooth;      /* Q15 smoothed output                       */
    int32_t   k;           /* Q15 smooth coefficient 0..32767           */
    uint8_t   srate;       /* S&H sample-rate divider (1 = every sample)*/
    uint8_t   cnt;
} easel_random_state_t;

void    easel_random_init(easel_random_state_t *s);
void    easel_random_set_smooth(easel_random_state_t *s, int32_t k_q15);
void    easel_random_set_srate(easel_random_state_t *s, uint8_t div);
void    easel_random_clock(easel_random_state_t *s);      /* sample & hold */
int32_t easel_random_process(easel_random_state_t *s);    /* smooth out + S&H every srate calls */
int32_t easel_random_smooth(easel_random_state_t *s);     /* smooth out only (engine: S&H on clock edges) */
int32_t easel_random_sh(const easel_random_state_t *s);   /* S&H out     */


/* ------------------------------------------------------------------ */
/* 9. 218e touch keyboard: mono pitch CV, pressure/velocity CV, pulse,
 *    portamento, preset voltage plates, arpeggiator, owner-aware note list. */
typedef enum {
    EASEL_ARP_OFF = 0, EASEL_ARP_UP = 1, EASEL_ARP_DOWN = 2, EASEL_ARP_RAND = 3,
    EASEL_ARP_UPDOWN = 4, EASEL_ARP_ORDER = 5, EASEL_ARP_MODES = 6
} easel_arp_mode_t;

#define EASEL_OWN_KEY   1u      /* note owner: the touch keys   */
#define EASEL_OWN_USB   2u      /* note owner: USB-MIDI note-on */
#define EASEL_OWN_TRS   4u      /* note owner: TRS-MIDI note-on */
#define EASEL_OWN_MIDI  (EASEL_OWN_USB | EASEL_OWN_TRS)   /* either MIDI input */
#define EASEL_OWN_ALL   0xFFu
#define EASEL_NOTES_MAX 16u

typedef struct {
    int32_t   pitch_q8;    /* current pitch (Q8, MIDI note << 8)        */
    int32_t   glided_q8;   /* portamento-following pitch (acc >> 15)   */
    int32_t   glide_acc;   /* Q8 << 15 accumulator: no rounding stall   */
    int32_t   glide_k;     /* Q24 per-sample portamento, 0 = off        */
    int32_t   pressure;    /* Q15 pressure CV                           */
    int32_t   vel;         /* Q15 note-on velocity                      */
    uint8_t   gate;        /* note held                                 */
    int32_t   plate[12];   /* Q15 preset voltage plates                 */
    uint8_t   arp_mode;    /* easel_arp_mode_t                          */
    uint8_t   arp_oct;     /* 1..3 octaves                              */
    uint8_t   arp_latch;   /* released notes keep playing               */
    uint8_t   arp_gate;    /* gate length 10..100 % of the clock period */
    uint8_t   nnotes;
    uint8_t   notes[EASEL_NOTES_MAX];   /* held notes 0..127, oldest first */
    uint8_t   frac[EASEL_NOTES_MAX];    /* Q8 fraction of each note (plates) */
    uint8_t   own[EASEL_NOTES_MAX];     /* owner bits; 0 = latched, no owner */
    uint16_t  arp_step;
    uint32_t  rng;
    int32_t   pulse;       /* Q15 note-on pulse                         */
} easel_218e_state_t;

void    easel_218e_init(easel_218e_state_t *s);
void    easel_218e_note_on(easel_218e_state_t *s, int32_t pitch_q8, int32_t vel_q15);   /* key owner */
void    easel_218e_note_off(easel_218e_state_t *s);   /* legacy: releases the sounding key note */
void    easel_218e_note_on_own(easel_218e_state_t *s, int32_t pitch_q8, int32_t vel_q15, uint8_t own);
void    easel_218e_note_off_own(easel_218e_state_t *s, int32_t pitch_q8, uint8_t own);
void    easel_218e_release_owner(easel_218e_state_t *s, uint8_t own);
void    easel_218e_all_off(easel_218e_state_t *s);
void    easel_218e_set_pressure(easel_218e_state_t *s, int32_t p_q15);
void    easel_218e_set_portamento(easel_218e_state_t *s, int32_t glide_q15);  /* 0 = off, 1..32767 */
void    easel_218e_set_plate(easel_218e_state_t *s, uint8_t plate, int32_t v_q15);
void    easel_218e_set_arp(easel_218e_state_t *s, easel_arp_mode_t mode);
void    easel_218e_set_arp_oct(easel_218e_state_t *s, uint8_t oct);
void    easel_218e_set_arp_latch(easel_218e_state_t *s, uint8_t on);
void    easel_218e_arp_reset(easel_218e_state_t *s);
void    easel_218e_arp_clock(easel_218e_state_t *s);   /* one arp step (the engine calls it on clock edges only) */
int32_t easel_218e_pitch_cv(easel_218e_state_t *s);      /* Q8, portamento applied */
int32_t easel_218e_pressure_cv(const easel_218e_state_t *s);
int32_t easel_218e_velocity_cv(const easel_218e_state_t *s);
int32_t easel_218e_pulse(easel_218e_state_t *s);          /* clears on read */
uint8_t easel_218e_gate(const easel_218e_state_t *s);

/* ------------------------------------------------------------------ */
/* 10. Inverter / attenuverter / 2-input mixer.                        */
typedef struct {
    int32_t g1, g2;        /* Q15 bipolar gains                         */
} easel_inverter_state_t;

void    easel_inverter_init(easel_inverter_state_t *s);
void    easel_inverter_set(easel_inverter_state_t *s, int32_t g1_q15, int32_t g2_q15);
int32_t easel_inverter_process(easel_inverter_state_t *s, int32_t in1, int32_t in2);



/* ------------------------------------------------------------------ */
/* 11. Virtual patchbay: N sources -> M destinations, per-route amount
 *     + polarity.                                                     */
enum {
    EASEL_PATCH_SRC_MODOSC = 0,
    EASEL_PATCH_SRC_ENV,
    EASEL_PATCH_SRC_PULSER,
    EASEL_PATCH_SRC_RAND_SH,
    EASEL_PATCH_SRC_RAND_SMOOTH,
    EASEL_PATCH_SRC_SEQ_CV,
    EASEL_PATCH_SRC_SEQ_PULSE,
    EASEL_PATCH_SRC_KB_PITCH,
    EASEL_PATCH_SRC_KB_PRESSURE,
    EASEL_PATCH_SRC_KB_PULSE,
    EASEL_PATCH_SRC_INV,
    EASEL_PATCH_SRC_COUNT
};

enum {
    EASEL_PATCH_DST_OSC_PITCH = 0,
    EASEL_PATCH_DST_OSC_FM,
    EASEL_PATCH_DST_OSC_AM,
    EASEL_PATCH_DST_WF_DRIVE,
    EASEL_PATCH_DST_WF_MORPH,
    EASEL_PATCH_DST_LPG1_STRIKE,
    EASEL_PATCH_DST_LPG1_CUT,
    EASEL_PATCH_DST_LPG2_STRIKE,
    EASEL_PATCH_DST_LPG2_CUT,
    EASEL_PATCH_DST_SPRING_MIX,
    EASEL_PATCH_DST_MASTER,
    EASEL_PATCH_DST_COUNT
};

typedef struct {
    int32_t amt[EASEL_PATCH_SRC_COUNT][EASEL_PATCH_DST_COUNT];  /* Q15 */
} easel_patchbay_state_t;

void    easel_patchbay_init(easel_patchbay_state_t *s);
void    easel_patchbay_clear(easel_patchbay_state_t *s);
void    easel_patchbay_set(easel_patchbay_state_t *s, uint8_t src, uint8_t dst, int32_t amt_q15);
int32_t easel_patchbay_get(const easel_patchbay_state_t *s, uint8_t src, uint8_t dst);
void    easel_patchbay_process(const easel_patchbay_state_t *s, const int32_t *src, int32_t *dst);

/* ------------------------------------------------------------------ */
/* 12. Fluffy plate / hall reverb (damped combs + allpass diffusers)                */
#define EASEL_SPRING_COMBS   8u
#define EASEL_SPRING_MAX_DLY 1664u      /* Freeverb comb tunings at 44.1k (max 1617) */
#define EASEL_SPRING_APS     4u
#define EASEL_SPRING_AP_DLY  600u       /* Freeverb allpass tunings (max 556) */
#define EASEL_SPRING_PREDLY_MAX 1024u   /* pre-delay buffer (up to ~23 ms) */
#define EASEL_SPRING_PREDLY_DEF 512u    /* default tap (~11.6 ms) */

typedef struct {
    int32_t  decay;        /* Q15 comb feedback (room size) */
    int32_t  damp;         /* Q15 damping 0..32767 (tail tone) */
    int32_t  mix;          /* Q15 wet amount (added on top of the dry) */
    int32_t  mix_mod;      /* Q15 patchbay offset added to the mix */
    int16_t  buf[EASEL_SPRING_COMBS][EASEL_SPRING_MAX_DLY];
    uint32_t pos[EASEL_SPRING_COMBS];
    uint16_t dly[EASEL_SPRING_COMBS];
    int32_t  filt[EASEL_SPRING_COMBS];
    int16_t  ap[EASEL_SPRING_APS][EASEL_SPRING_AP_DLY];
    uint32_t appos[EASEL_SPRING_APS];
    uint16_t apdly[EASEL_SPRING_APS];
    int16_t  prd[EASEL_SPRING_PREDLY_MAX];
    uint32_t prpos;
    uint32_t prdly;        /* pre-delay in samples (0 = none, up to PREDLY_MAX) */
    int32_t  hp;
    int32_t  last_in;
    int32_t  dcx, dcy;
    int32_t  cbx[EASEL_SPRING_COMBS], cby[EASEL_SPRING_COMBS];
    int32_t  abx[EASEL_SPRING_APS], aby[EASEL_SPRING_APS];   /* allpass DC blockers */
} easel_fx_spring_state_t;

void    easel_fx_spring_init(easel_fx_spring_state_t *s);
void    easel_fx_spring_set(easel_fx_spring_state_t *s, int32_t decay_q15, int32_t mix_q15);
void    easel_fx_spring_set_damp(easel_fx_spring_state_t *s, int32_t damp_q15);
void    easel_fx_spring_set_predly(easel_fx_spring_state_t *s, int32_t samples);
int32_t easel_fx_spring_process(easel_fx_spring_state_t *s, int32_t in);
void    easel_fx_spring_process_block(easel_fx_spring_state_t *s, const int32_t *in, int32_t *out, uint32_t n);

#endif /* EASEL_MODULES_H */
