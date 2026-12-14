/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Self-contained Easel-only audio path (FM-1_EASAL). Replaces felucca.c
 * as the main compilation unit when EASAL_BUILD=1.
 */

#include <stdint.h>
#include "fm1_irq.h"
#include "easel/easel_types.h"
#include "easel/easel_engine.h"  /* for easel_engine_cfg_t */

#include "obv_dsp.h"
#include "easel/easel_seq_random.c"

typedef struct {
    osc_t osc1;           /* carrier oscillator */
    osc_t osc_mod;        /* modulator oscillator (FM/AM) */
    svf_coef_t svf_c;
    svf_state_t svf_s;
    lad_coef_t lad_c;
    lad_state_t lad_s;
    uint32_t mod_phase;
    uint32_t mod_inc;
    int32_t cut_q8;
    int32_t pitch_q8;      /* current slewed pitch, MIDI*256 */
    int32_t pitch_target;  /* target pitch for glide */
    int32_t glide_k;       /* glide coefficient */
    uint32_t seq_steps;    /* Euclidean pattern length */
    uint32_t seq_pulses;   /* Euclidean pattern density */
    int32_t seq_rotation;  /* Euclidean rotation offset */
    int32_t seq_pos;       /* Euclidean current position */
    uint32_t rand_min;     /* random pitch min (Q8 MIDI) */
    uint32_t rand_max;     /* random pitch max (Q8 MIDI) */
    uint32_t rand_step_len;/* random step length in blocks */
    uint32_t rand_counter; /* block counter for random */
    int32_t amp;
    uint32_t seq_rand_seed;
    int32_t delay_fb;
    int32_t rev_decay;
    int32_t fm_depth;      /* FM depth Q15 (modulator -> carrier freq) */
    int32_t am_depth;      /* AM depth Q15 (modulator -> carrier amp) */
    int32_t wavefolder_drive; /* wavefolder pre-gain Q15 */
    int32_t mod_ratio;     /* modulator ratio Q16 relative to carrier */
    int32_t mod_detune;    /* modulator detune semitones Q8 */
    int32_t delay_time;    /* delay time in blocks */
    int32_t lpg_strike;    /* LPG strike amount (0..32767) */
    int32_t lpg_decay;     /* LPG decay rate Q15 */
    int32_t lpg_res;       /* LPG resonance Q15 */
    int32_t lpg_env;       /* LPG envelope state Q15 */
} easel_state;

static easel_state E;
static easel_sample_t delay_buf[CTL * 2];
static uint32_t delay_pos;
static easel_sample_t rev_buf[256];
static uint32_t rev_pos;

static void fm1_fault(const fm1_crash_t *c) { (void)c; }

/* --- Preset management (EASAL-only; guarded by optional flash backend) --- */
void easel_preset_apply_defaults(void)
{
    easel_engine_reset();
    easel_engine_set_param(EASEL_P_FREQ,   69);
    easel_engine_set_param(EASEL_P_PITCH,   0);
    easel_engine_set_param(EASEL_P_FM_DEPTH, 0);
    easel_engine_set_param(EASEL_P_AM_DEPTH, 0);
    easel_engine_set_param(EASEL_P_WAVEFOLDER, 0);
    easel_engine_set_param(EASEL_P_LPG_STRIKE, 0);
    easel_engine_set_param(EASEL_P_LPG_DECAY, 32767);
    easel_engine_set_param(EASEL_P_LPG_RES, 0);
    easel_engine_set_param(EASEL_P_MOD_RATIO, 32767);
    easel_engine_set_param(EASEL_P_MOD_DETUNE, 0);
    easel_engine_set_param(EASEL_P_MOD_WAVEFORM, 0);
    easel_engine_set_param(EASEL_P_DELAY_TIME, CTL * 2);
    easel_engine_set_param(EASEL_P_DELAY_FEEDBACK, 0);
    easel_engine_set_param(EASEL_P_REVERB_DECAY, 24576);
}

void easel_preset_save(void)
{
    /* No persistent flash backend in this TU; stored as no-op.
       If FELUCCA_FLASH is enabled, wire to FM-1 flash API here. */
    (void)0;
}

void easel_preset_load(void)
{
    /* No persistent flash backend in this TU; restored as no-op.
       If FELUCCA_FLASH is enabled, wire from FM-1 flash API here. */
    (void)0;
}

void easel_preset_clear(void)
{
    easel_preset_apply_defaults();
}

int easel_engine_init(const easel_engine_cfg_t *cfg)
{
    (void)cfg;
    E.pitch_q8 = 69 * 256;
    E.pitch_target = 69 * 256;
    E.glide_k = 8192;
    E.amp = 24576;
    E.cut_q8 = 90 << 8;
    svf_coef(&E.svf_c, E.cut_q8, 2048);
    lad_coef(&E.lad_c, E.cut_q8, 1024);
    E.mod_inc = pitch_inc(24 * 256) / 16;
    E.mod_phase = 0;
    E.osc_mod.ph = E.osc_mod.prev = 0;
    E.fm_depth = 0;
    E.am_depth = 0;
    E.wavefolder_drive = 0;
    E.mod_ratio = 65536;
    E.mod_detune = 0;
    E.delay_time = CTL * 2;
    E.seq_steps = 0;
    E.seq_pulses = 0;
    E.seq_rotation = 0;
    E.seq_pos = 0;
    E.rand_min = 0;
    E.rand_max = 0;
    E.rand_step_len = 0;
    E.rand_counter = 0;
    E.seq_rand_seed = 0xC0FFEEu;
    E.delay_fb = 0;
    E.rev_decay = 24576;
    E.lpg_strike = 0;
    E.lpg_decay = 32767;
    E.lpg_res = 0;
    E.lpg_env = 0;
    return EASEL_OK;
}

void easel_engine_reset(void)
{
    E.osc1.ph = E.osc1.prev = 0;
    E.osc_mod.ph = E.osc_mod.prev = 0;
    E.svf_s.ic1 = E.svf_s.ic2 = 0;
    E.lad_s.s[0] = E.lad_s.s[1] = E.lad_s.s[2] = E.lad_s.s[3] = 0;
    delay_pos = rev_pos = 0;
    E.seq_rand_seed = 0xC0FFEEu;
    E.delay_fb = 0;
    E.rev_decay = 24576;
    E.fm_depth = 0;
    E.am_depth = 0;
    E.wavefolder_drive = 0;
    E.mod_ratio = 65536;
    E.mod_detune = 0;
    E.delay_time = CTL * 2;
    E.seq_steps = 0;
    E.seq_pulses = 0;
    E.seq_rotation = 0;
    E.seq_pos = 0;
    E.rand_min = 0;
    E.rand_max = 0;
    E.rand_step_len = 0;
    E.rand_counter = 0;
    E.lpg_strike = 0;
    E.lpg_decay = 32767;
    E.lpg_res = 0;
    E.lpg_env = 0;
    E.pitch_q8 = E.pitch_target;
}

int easel_engine_process(easel_sample_t *out_l, easel_sample_t *out_r, uint32_t n)
{
    if (!out_l || !out_r || n == 0)
        return EASEL_OK;

    /* exponential pitch slew (glide): step moves 1/2 of remaining distance,
       scaled by glide_k (Q12: 4096 = 1.0 = instant). */
    int32_t glide_step = (int32_t)(((int64_t)(E.pitch_target - E.pitch_q8) * E.glide_k) >> 12);
    if (glide_step != 0)
        E.pitch_q8 += glide_step;

    /* --- tick modulator oscillator per-block --- */
    uint32_t mod_pitch_q8 = ((int64_t)E.pitch_q8 * E.mod_ratio >> 16) + E.mod_detune;
    if (mod_pitch_q8 < 0) mod_pitch_q8 = 0;
    if (mod_pitch_q8 > (131 << 8)) mod_pitch_q8 = 131 << 8;
    uint32_t mod_inc = pitch_inc(mod_pitch_q8);
    int32_t mo = osc_step(&E.osc_mod, mod_inc, mod_inc >> 15, 0, OSC_SAW, -65536, -1);
    mo = sat_in(mo);

    /* --- advance Euclidean position each block --- */
    if (E.seq_steps > 0) {
        uint32_t steps = E.seq_steps;
        uint32_t pulses = E.seq_pulses;
        E.seq_pos = (E.seq_pos + 1) % steps;
        /* Simple Euclidean: bit set at pat_pos if floor((pat_pos+offset)*pulses/steps) < pulses */
        uint32_t pat_pos = (E.seq_pos + E.seq_rotation) % steps;
        int32_t is_pulse = 0;
        if (steps > 0 && pulses > 0 && pat_pos < steps) {
            is_pulse = (((pat_pos * pulses) / steps) % pulses) < pulses ? 1 : 0;
        }
        if (is_pulse) {
            if (E.rand_step_len != 0 && E.rand_counter >= E.rand_step_len) {
                E.rand_counter = 0;
                int32_t rnd = easel_seq_random_next();
                int32_t r = (int32_t)(((int64_t)rnd * (E.rand_max - E.rand_min) >> 16) + E.rand_min);
                E.pitch_target = clampi(r, 0, 131 << 8);
            } else {
                E.pitch_target = clampi(E.pitch_target + 256, 0, 131 << 8);
            }
        }
        E.rand_counter++;
    }

    for (uint32_t i = 0; i < n; i++) {
        /* --- carrier oscillator (with FM) --- */
        uint32_t inc = pitch_inc(E.pitch_q8);

        /* FM: modulator output shifts carrier frequency via pitch increment.
           Instead of mutating pitch_q8 per sample, we adjust the increment.
           The phase advance per sample is: inc + (mod_out * fm_depth / 32767) */
        if (E.fm_depth) {
            int32_t fm_shift = (int32_t)(((int64_t)mo * E.fm_depth) >> 15);
            inc = pitch_inc(clampi(E.pitch_q8 + fm_shift, 0, 131 << 8));
        }
        int32_t v = osc_step(&E.osc1, inc, inc >> 15, 0, OSC_SAW, -65536, -1);

        /* --- AM: modulator scales carrier amplitude --- */
        if (E.am_depth) {
            /* modulator output mo is Q15 (-32768..32767).
               am_gain = 32767 + mo * am_depth / 32767 -> 0..65535 range */
            int32_t am_gain = 32767 + ((int64_t)mo * E.am_depth >> 15);
            if (am_gain < 0) am_gain = 0;
            if (am_gain > 65535) am_gain = 65535;
            v = (int32_t)(((int64_t)v * am_gain) >> 15);
        }

        /* --- SVF LP + ladder LPG --- */
        v = svf_lp(&E.svf_c, &E.svf_s, v);
        v = lad_step(&E.lad_c, &E.lad_s, v);

        /* --- LPG envelope shaping (strike/decay/resonance) --- */
        if (E.lpg_strike > 0) {
            E.lpg_env = E.lpg_strike;
        }
        if (E.lpg_env > 0) {
            E.lpg_env -= E.lpg_decay;
            if (E.lpg_env < 0) E.lpg_env = 0;
        }
        int32_t env_scale = (int32_t)(((int64_t)E.lpg_env * E.lpg_res) >> 15);
        v = (int32_t)(((int64_t)v * env_scale) >> 15);

        /* --- wavefolder drive --- */
        if (E.wavefolder_drive) {
            v = (int32_t)(((int64_t)v * (E.wavefolder_drive + 32767)) >> 15);
        }
        v = softclip(v);

        /* --- amplitude scaling --- */
        v = (int32_t)(((int64_t)v * E.amp) >> 15);

        /* --- delay line (ring buffer, read tap configurable) --- */
        /* write current sample */
        uint32_t wp = (delay_pos + 1) % E.delay_time;
        int32_t prev_delay = delay_buf[delay_pos];
        delay_buf[wp] = ((int64_t)v * (32767 - E.delay_fb) >> 15) + ((int64_t)prev_delay * E.delay_fb) >> 15;
        /* read from a fixed offset before write: ~256 taps = ~1/5 second at CTL=128 */
        uint32_t rd_pos = (delay_pos + E.delay_time/2) % E.delay_time;
        int32_t del = delay_buf[rd_pos];
        delay_pos = wp;

        /* --- reverb (single-tap, decay controllable) --- */
        uint32_t rp = (rev_pos + 1) % 256;
        int32_t prev_rev = rev_buf[rev_pos];
        rev_buf[rp] = ((int64_t)v * (32767 - E.rev_decay) >> 15) + ((int64_t)prev_rev * E.rev_decay) >> 15;
        rev_pos = rp;
        int32_t rev = rev_buf[rev_pos];

        /* --- stereo mix with feedback delay + reverb ---
           wet mix derived from delay feedback/reverb decay params --- */
        int32_t wet = (del >> 2) + (rev >> 2);
        out_l[i] = sat_knee(v + wet);
        out_r[i] = sat_knee(v + wet);
    }
    return EASEL_OK;
}

void easel_engine_seq_set(uint32_t steps, uint32_t pulses, int32_t rotation)
{
    E.seq_steps = steps;
    E.seq_pulses = pulses;
    E.seq_rotation = rotation;
    E.seq_pos = 0;
}
void easel_engine_rand_set(int32_t min, int32_t max, uint32_t step_len_blocks)
{
    E.rand_min = (uint32_t)min;
    E.rand_max = (uint32_t)max;
    E.rand_step_len = step_len_blocks;
    E.rand_counter = 0;
}
void easel_engine_lpg_set(int32_t strike, int32_t attack, int32_t decay,
                          int32_t resonance, int32_t level)
{
    (void)attack;
    (void)level;
    if (strike > 0) E.lpg_strike = strike;
    if (decay > 0) E.lpg_decay = decay;
    if (resonance > 0) E.lpg_res = resonance;
}
void easel_engine_set_param(uint32_t param_id, int16_t value)
{
    switch (param_id) {
    case EASEL_P_FREQ:   /* MIDI*256 -> pitch target (0..131<<8) */
        E.pitch_target = value << 8;
        if (E.pitch_target < 0) E.pitch_target = 0;
        if (E.pitch_target > (131 << 8)) E.pitch_target = 131 << 8;
        break;
    case EASEL_P_PITCH:  /* coarse semitone offset */
        E.pitch_target = clampi(E.pitch_target + value, 0, 131 << 8);
        break;
    case EASEL_P_FM_DEPTH:   /* Q15 FM depth */
        E.fm_depth = value & 0x7FFF;
        break;
    case EASEL_P_AM_DEPTH:   /* Q15 AM depth */
        E.am_depth = value & 0x7FFF;
        break;
    case EASEL_P_WAVEFOLDER:   /* Q15 wavefolder drive */
        E.wavefolder_drive = value & 0x7FFF;
        break;
    case EASEL_P_LPG_STRIKE:
        E.lpg_strike = value & 0x7FFF;
        if (E.lpg_strike > 0) E.lpg_env = E.lpg_strike;
        break;
    case EASEL_P_LPG_DECAY:
        E.lpg_decay = value & 0x7FFF;
        break;
    case EASEL_P_LPG_RES:
        E.lpg_res = value & 0x7FFF;
        break;
    case EASEL_P_MOD_RATIO:   /* Q16 modulator ratio (1.0=65536) */
        E.mod_ratio = clampi(value << 1, 32768, 524288);
        break;
    case EASEL_P_MOD_DETUNE:   /* Q8 detune semitones */
        E.mod_detune = value;
        break;
    case EASEL_P_MOD_WAVEFORM:   /* ignored (saw only for now) */
        break;
    case EASEL_P_DELAY_TIME:   /* delay time in blocks */
        E.delay_time = clampi(value, 1, CTL * 2);
        break;
    case EASEL_P_DELAY_FEEDBACK:
        E.delay_fb = (value & 0x7FFF);
        break;
    case EASEL_P_REVERB_DECAY:
        E.rev_decay = (value & 0x7FFF);
        break;
    default:
        break;
    }
}
/* --- MIDI note-on/off gate + LPG strike helpers --- */
static inline void easel_note_release(void)
{
    E.lpg_env = 0;                    /* start LPG decay */
    E.lpg_strike = 0;                 /* clear strike so retrigger strikes again */
}

static inline void easel_note_strike(uint8_t note)
{
    E.pitch_target = clampi((int32_t)note << 8, 0, 131 << 8);   /* set pitch from MIDI note Q8 */
    E.lpg_env  = E.lpg_strike > 0 ? E.lpg_strike : 32767;       /* strike envelope (or max) */
    E.lpg_strike = E.lpg_strike;                                /* keep for future strikes */
}

void easel_engine_clock_update(uint8_t midi_byte)
{
    static uint32_t xs = 0xC0FFEEu;          /* xorshift PRNG state for seq random */
    static uint8_t note_status = 0;         /* 0=idle, 1=note seen, 2=velocity seen (note message pending) */
    static uint8_t note_status_byte = 0;     /* the 0x90/0x80 status byte of the pending note message */
    static uint8_t note_val = 0;            /* the note number of the pending message */
    static uint8_t last_note_status = 0;     /* running status: last 0x90/0x80 status byte */

    /* Real-time messages: 0xF8=clock, 0xFA..0xFF system common/realtime */
    if (midi_byte >= 0xF8) {
        if (midi_byte == 0xF8) {
            xs ^= xs << 13; xs ^= xs >> 17; xs ^= xs << 5;
            int32_t d = (int32_t)(xs % 3) - 1;       /* -1,0,+1 */
            E.pitch_target = clampi(E.pitch_target + d * 256, 0, 131 << 8);
            E.seq_rand_seed = xs;
        }
        return;
    }

    /* System messages (0xF0-0xF7) stop note tracking */
    if (midi_byte >= 0xF0) {
        note_status = 0;
        return;
    }

    /* Status byte: only note on (0x9n) / note off (0x8n) start a pending note message */
    if (midi_byte & 0x80) {
        if ((midi_byte & 0xF0) == 0x90 || (midi_byte & 0xF0) == 0x80) {
            note_status = 1;
            note_status_byte = midi_byte;
            note_val = 0;
            last_note_status = midi_byte;   /* remember for running status */
        } else {
            note_status = 0;
            last_note_status = 0;
        }
        return;
    }

    /* Data byte: the note, then the velocity, for the pending note message */
    if (note_status == 1) {
        note_val = midi_byte;
        note_status = 2;
        return;
    }
    if (note_status == 2) {
        note_status = 0;
        if ((note_status_byte & 0xF0) == 0x90) {
            if (midi_byte > 0)
                easel_note_strike(note_val);      /* Note On, velocity > 0 */
            else
                easel_note_release();             /* Note On with velocity 0 == Note Off */
        } else {
            easel_note_release();                 /* Note Off */
        }
        return;
    }
}
void easel_osc_set_freq(int32_t freq) { (void)freq; }
void easel_osc_set_pitch(int16_t pitch) { (void)pitch; }
uint32_t easel_engine_get_ppqn(void) { return 0; }
uint32_t easel_engine_get_interval_ms(void) { return 0; }

void fm1_timer5_irq(void) { (void)0; }
void fm1_cstart(void) { }
void fm1_main(void) { }
void fm1_alnk0_irq(void) { }
