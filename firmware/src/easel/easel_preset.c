/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Buchla Easel patch storage (M3). The serialized patch is the working
 * engine state (knobs, envelope, LPGs, sequencer, 218e, pulser, mixer,
 * spring, patchbay, midi/clock config).
 */
#include "easel_preset.h"

#define P_MAGIC 0x4541534Cu               /* 'EASL' */
#define P_VERSION 9u                      /* v9: the delay; v8: osc_wave; v7: wf_offset; v6: spring_predly; v5: spring_damp; v4: mod_pitch_q8 */
#define P_VERSION_V2 2u
#define P_VERSION_V4 4u                   /* mod_pitch_q8 (key-tracked mod osc) */
#define P_VERSION_V5 5u                   /* spring_damp */
#define P_VERSION_V6 6u                   /* spring_predly */
#define P_VERSION_V7 7u                   /* wf_offset */
#define P_VERSION_V8 8u                   /* osc_wave */
#define P_VERSION_V9 9u                   /* the delay block */
#define P_VERSION_V1 1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t crc;                          /* crc16 over everything after this field */
    /* knobs */
    int32_t freq_base_q8;
    int32_t fm_index, am_depth, wf_drive;
    int32_t env_att_q15, env_dec_q15, env_sus_q15;
    uint8_t env_sus_on, env_cycle;
    int32_t mod_pitch_q8;
    uint8_t mod_wave, mod_range;
    /* dual LPG */
    uint8_t lpg1_mode, lpg2_mode;
    int32_t lpg1_level, lpg2_level;
    int32_t lpg1_kdec, lpg2_kdec;               /* Q24 vactrol decay coefficient */
    /* touch keyboard */
    int32_t porta_q15;
    uint8_t arp_mode;
    int32_t plate[12];
    /* sequencer */
    uint8_t seq_n, seq_mode, seq_run;
    int32_t seq_cv[5];
    /* pulser */
    int32_t pulser_rate_ms;
    uint8_t pulser_run, pulser_sync;
    /* mixer / fx */
    int32_t lpg1_mix, lpg2_mix;
    int32_t master;
    int32_t spring_decay, spring_mix;
    /* global */
    uint8_t midi_ch, clock_src;
    /* the virtual patchbay */
    int32_t pb[EASEL_PATCH_SRC_COUNT][EASEL_PATCH_DST_COUNT];
} easel_preset_v1_t;

/* v2 = the v1 record unchanged, then the V1-polish controls; v3 widens the
 * MIDI clock-division range (clk_div is now the slow->fast index) and v4 makes
 * the mod osc key-tracked (mod_pitch_q8 replaces mod_hz_q16); v5 adds
 * spring_damp and v6 the spring pre-delay. A v1 record (shorter, version 1)
 * still loads: the new controls take their defaults. v6 reuses the two bytes
 * that were reserved since v2, so its size and every earlier field's offset
 * are unchanged: a v5 record (its reserved bytes are 0) still validates and
 * loads, and only its pre-delay falls back to the default. v7 appends
 * wf_offset and v8 appends osc_wave: a v5/v6 record (P_LEN_V6 bytes) or a
 * v7 record (P_LEN_V7 bytes) still validates and loads, with only the fields
 * appended after it at their defaults. v9 appends the six delay controls as
 * one int32 block: a v8 record (P_LEN_V8 bytes) still validates and loads
 * with the delay at its defaults (off). Every field below is applied against
 * the version that introduced it (P_VERSION_V4..V9), never against
 * P_VERSION, so a later version bump cannot change an older record's load. */
typedef struct {
    easel_preset_v1_t b;
    int32_t osc_fine_c, symmetry, morph, inv_amt, inv_b, pressure_scale, rand_level;
    int32_t lpg_cut[2];
    int32_t spring_damp;
    uint8_t mod_dest, env_mode, rand_mode, rand_rate, clk_div, arp_oct, arp_latch, arp_gate;
    uint8_t arp_div, page;
    uint16_t spring_predly;               /* v6: spring pre-delay in samples (v2..v5: the reserved 2 bytes) */
    int32_t wf_offset;                    /* v7: wavefolder fold bias (v2..v6: absent) */
    int32_t osc_wave;                     /* v8: principal osc wave 0 tri / 1 sine / 2 square (v2..v7: absent) */
    /* v9: the delay (all int32, one block: no padding, so a v8 record's
     * length is exactly sizeof - P_DELAY_BLOCK) */
    int32_t delay_time_ms, delay_feedback, delay_mix, delay_damp, delay_sync_mode, delay_div;
} easel_preset_t;

/* the length older records were written with: everything before the tails v7,
 * v8 and v9 appended (each field is last of its version, so its offset is
 * exactly the length records of the previous version were written with) */
#define P_DELAY_BLOCK (6u * sizeof(int32_t))              /* the v9 tail: no padding */
#define P_LEN_V8 ((uint32_t)(sizeof(easel_preset_t) - P_DELAY_BLOCK))
#define P_LEN_V7 ((uint32_t)(P_LEN_V8 - sizeof(((easel_preset_t *)0)->osc_wave)))
#define P_LEN_V6 ((uint32_t)(P_LEN_V7 - sizeof(((easel_preset_t *)0)->wf_offset)))

#if __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(easel_preset_t) < 3840u, "preset must fit one storage payload");
_Static_assert(sizeof(easel_preset_t) <= 1024u, "preset stays small");
#endif

static void p_clear(void *p, uint32_t n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = 0;
}

static uint16_t p_crc16(const uint8_t *b, uint32_t n)
{
    uint16_t c = 0xFFFFu;
    while (n--) {
        uint32_t i;
        c ^= (uint16_t)*b++ << 8;
        for (i = 0; i < 8u; i++)
            c = (c & 0x8000u) ? (uint16_t)((c << 1) ^ 0x1021u) : (uint16_t)(c << 1);
    }
    return c;
}

static void p_pack(easel_preset_t *q, const easel_engine_state_t *eng, uint8_t page)
{
    easel_preset_v1_t *p = &q->b;
    uint32_t s, d;
    p_clear(q, sizeof *q);
    q->osc_fine_c = eng->osc_fine_c;
    q->symmetry = eng->symmetry;
    q->wf_offset = eng->wf.offset;
    q->osc_wave = eng->osc.wave;
    q->delay_time_ms = eng->delay_time_ms;
    q->delay_feedback = eng->delay_feedback_q15;
    q->delay_mix = eng->delay_mix_q15;
    q->delay_damp = eng->delay_lp_q15;
    q->delay_sync_mode = eng->delay_sync_mode;
    q->delay_div = eng->delay_div;
    q->morph = eng->morph;
    q->inv_amt = eng->inv_amt;
    q->inv_b = eng->inv.g2;
    q->pressure_scale = eng->pressure_scale;
    q->rand_level = eng->rand_level;
    q->lpg_cut[0] = eng->lpg_cut[0];
    q->lpg_cut[1] = eng->lpg_cut[1];
    q->spring_damp = eng->spring.damp;
    q->spring_predly = (uint16_t)eng->spring.prdly;
    q->mod_dest = eng->mod_dest;
    q->env_mode = eng->env_mode;
    q->rand_mode = eng->rand_mode;
    q->rand_rate = eng->rand_rate;
    q->clk_div = eng->clk_div;
    q->arp_oct = eng->kb.arp_oct;
    q->arp_latch = eng->kb.arp_latch;
    q->arp_gate = eng->kb.arp_gate;
    q->arp_div = eng->arp_div;
    q->page = page;
    p->magic = P_MAGIC;
    p->version = P_VERSION;
    p->freq_base_q8 = eng->freq_base_q8;
    p->fm_index = eng->fm_index;
    p->am_depth = eng->am_depth;
    p->wf_drive = eng->wf_drive;
    p->env_att_q15 = eng->env_att_q15;
    p->env_dec_q15 = eng->env_dec_q15;
    p->env_sus_q15 = eng->env_sus_q15;
    p->env_sus_on = eng->env.sus_on ? 1 : 0;
    p->env_cycle = eng->env.cycle ? 1 : 0;
    p->mod_pitch_q8 = eng->mod_pitch_q8;
    p->mod_wave = eng->modosc.wave;
    p->mod_range = eng->modosc.range;
    p->lpg1_mode = (uint8_t)eng->lpg.ch[0].mode;
    p->lpg2_mode = (uint8_t)eng->lpg.ch[1].mode;
    p->lpg1_level = eng->lpg.ch[0].level;
    p->lpg2_level = eng->lpg.ch[1].level;
    p->lpg1_kdec = eng->lpg.ch[0].k_dec;
    p->lpg2_kdec = eng->lpg.ch[1].k_dec;
    p->porta_q15 = eng->porta_q15;
    p->arp_mode = eng->kb.arp_mode;
    for (d = 0; d < 12u; d++)
        p->plate[d] = eng->kb.plate[d];
    p->seq_n = eng->seq.nsteps;
    p->seq_mode = eng->seq.mode;
    p->seq_run = eng->seq.running ? 1 : 0;
    for (d = 0; d < 5u; d++)
        p->seq_cv[d] = eng->seq.cv[d];
    p->pulser_rate_ms = eng->pulser_rate_ms;
    p->pulser_run = eng->pulser.running ? 1 : 0;
    p->pulser_sync = eng->pulser_sync;
    p->lpg1_mix = eng->lpg1_mix;
    p->lpg2_mix = eng->lpg2_mix;
    p->master = eng->master;
    p->spring_decay = eng->spring.decay;
    p->spring_mix = eng->spring.mix;
    p->midi_ch = eng->midi_ch;
    p->clock_src = eng->clock_src;
    for (s = 0; s < EASEL_PATCH_SRC_COUNT; s++)
        for (d = 0; d < EASEL_PATCH_DST_COUNT; d++)
            p->pb[s][d] = easel_patchbay_get(&eng->pb, (uint8_t)s, (uint8_t)d);
    p->crc = p_crc16((const uint8_t *)q + 8u, (uint32_t)(sizeof *q - 8u));
}

/* a v2..v9 record: the whole struct, or an older record without the tail a
 * later version appended (the CRC covers the length it was written with) */
static int p_ok(const easel_preset_t *q, uint32_t len)
{
    const easel_preset_v1_t *p = &q->b;
    if (p->magic != P_MAGIC)
        return 0;
    if (p->version >= P_VERSION_V2 && p->version <= P_VERSION &&
        (len == sizeof *q || len == P_LEN_V8 || len == P_LEN_V7 || len == P_LEN_V6))
        return p->crc == p_crc16((const uint8_t *)q + 8u, len - 8u);
    if (p->version == P_VERSION_V1 && len >= sizeof *p)
        return p->crc == p_crc16((const uint8_t *)p + 8u, (uint32_t)(sizeof *p - 8u));
    return 0;
}

/* the V1 controls of a record that predates them: the engine's defaults */
static void p_defaults(easel_preset_t *q)
{
    q->mod_dest = 2;                    /* FM + AM, as before V1 */
    q->pressure_scale = 32767;
    q->rand_level = 32767;
    q->rand_rate = 5;
    q->lpg_cut[0] = 14336;              /* 45 semitones */
    q->lpg_cut[1] = 14336;              /* 45 semitones, as the engine default */
    q->spring_damp = 12288;
    q->spring_predly = EASEL_SPRING_PREDLY_DEF;
    q->wf_offset = 0;                   /* v7: no fold bias */
    q->osc_wave = 0;                    /* v8: triangle */
    q->delay_time_ms = 250;             /* v9: the delay, off by default */
    q->delay_feedback = 0;
    q->delay_mix = 0;
    q->delay_damp = 32767;
    q->delay_sync_mode = 0;
    q->delay_div = 2;                   /* clock sync: 1/1 */
    q->arp_oct = 1;
    q->arp_gate = 50;
    q->arp_div = 1;
    q->page = EASEL_UI_PAGE_208C;
}

/* apply a stored patch to a running engine (no full reset: the modules that
 * the patch owns are overwritten; rng / phase continuity keep running). */
static void p_unpack(easel_engine_state_t *eng, const easel_preset_t *q, uint8_t keep_run)
{
    const easel_preset_v1_t *p = &q->b;
    uint32_t s, d;
    eng->freq_base_q8 = p->freq_base_q8;
    eng->fm_index = p->fm_index;
    eng->am_depth = p->am_depth;
    eng->wf_drive = p->wf_drive;
    easel_engine_env_set(p->env_att_q15, p->env_dec_q15, p->env_sus_q15,
                         p->env_sus_on != 0u, p->env_cycle != 0u);
    eng->mod_pitch_q8 = q->b.version >= P_VERSION_V4 ? p->mod_pitch_q8 : 0;   /* v1..v3 stored a fixed Hz: unison */
    easel_modosc_set_wave(&eng->modosc, p->mod_wave);
    easel_modosc_set_range(&eng->modosc, p->mod_range);
    easel_dual_lpg_set_mode(&eng->lpg, 0, (easel_lpg_mode_t)(p->lpg1_mode & 3u));
    easel_dual_lpg_set_mode(&eng->lpg, 1, (easel_lpg_mode_t)(p->lpg2_mode & 3u));
    easel_dual_lpg_set_level(&eng->lpg, 0, p->lpg1_level);
    easel_dual_lpg_set_level(&eng->lpg, 1, p->lpg2_level);
    eng->lpg.ch[0].k_dec = p->lpg1_kdec;
    eng->lpg.ch[1].k_dec = p->lpg2_kdec;
    eng->porta_q15 = p->porta_q15;
    easel_218e_set_portamento(&eng->kb, p->porta_q15);
    eng->pressure_scale = q->pressure_scale;
    easel_engine_arp_cfg(p->arp_mode < EASEL_ARP_MODES ? p->arp_mode : 0u, q->arp_oct, q->arp_latch, q->arp_gate);
    easel_engine_arp_div_set(q->arp_div);
    for (d = 0; d < 12u; d++)
        easel_218e_set_plate(&eng->kb, (uint8_t)d, p->plate[d]);
    easel_seq_5step_set_length(&eng->seq, (uint8_t)(p->seq_n < 3u ? 3u : p->seq_n > 5u ? 5u : p->seq_n));
    easel_seq_5step_set_mode(&eng->seq, (easel_seq_5step_mode_t)(p->seq_mode & 3u));
    for (d = 0; d < 5u; d++)
        easel_seq_5step_set_cv(&eng->seq, (uint8_t)d, p->seq_cv[d]);
    easel_engine_pulser_ctl(keep_run ? (eng->pulser.running != 0u) : (p->pulser_run != 0u),
                            p->pulser_rate_ms, p->pulser_sync != 0u);
    easel_seq_5step_set_run(&eng->seq, keep_run ? (p->seq_run != 0u) : (p->seq_run != 0u));
    eng->lpg1_mix = p->lpg1_mix;
    eng->lpg2_mix = p->lpg2_mix;
    eng->master = p->master;
    easel_fx_spring_set(&eng->spring, p->spring_decay, p->spring_mix);
    easel_fx_spring_set_damp(&eng->spring, q->b.version >= P_VERSION_V5 ? q->spring_damp : 12288);
    easel_fx_spring_set_predly(&eng->spring, q->b.version >= P_VERSION_V6 ? (int32_t)q->spring_predly : (int32_t)EASEL_SPRING_PREDLY_DEF);
    eng->midi_ch = p->midi_ch;
    easel_engine_clk_src_set(p->clock_src);
    if (q->b.version <= P_VERSION_V2) {          /* v1/v2 store the old 1/4..1/32 index */
        static const uint8_t clk_div_map[4] = { 2, 4, 6, 7 };
        easel_engine_clk_div_set(q->clk_div < 4u ? clk_div_map[q->clk_div] : q->clk_div);
    } else {
        easel_engine_clk_div_set(q->clk_div);
    }
    for (s = 0; s < EASEL_PATCH_SRC_COUNT; s++)
        for (d = 0; d < EASEL_PATCH_DST_COUNT; d++)
            easel_patchbay_set(&eng->pb, (uint8_t)s, (uint8_t)d, p->pb[s][d]);
    /* the V1 controls */
    easel_engine_fine_set(q->osc_fine_c);
    eng->symmetry = q->symmetry;
    easel_wavefolder_set_offset(&eng->wf, q->b.version >= P_VERSION_V7 ? q->wf_offset : 0);
    easel_osc_set_wave(&eng->osc, q->b.version >= P_VERSION_V8 ? (uint8_t)q->osc_wave : 0u);
    if (q->b.version >= P_VERSION_V9) { /* the delay; older records get defaults (off) */
        easel_engine_delay_set_time_ms(q->delay_time_ms);
        easel_engine_delay_set_feedback(q->delay_feedback);
        easel_engine_delay_set_mix(q->delay_mix);
        easel_engine_delay_set_damp(q->delay_damp);
        easel_engine_delay_set_sync(q->delay_sync_mode ? 1u : 0u, (uint8_t)q->delay_div);
    } else {
        easel_engine_delay_set_time_ms(250);
        easel_engine_delay_set_feedback(0);
        easel_engine_delay_set_mix(0);
        easel_engine_delay_set_damp(32767);
        easel_engine_delay_set_sync(0, 2);
    }
    eng->morph = q->morph;
    easel_engine_inv_set(q->inv_amt);
    easel_inverter_set(&eng->inv, eng->inv.g1, q->inv_b);
    eng->rand_level = q->rand_level;
    easel_engine_rand_rate_set(q->rand_rate);
    easel_engine_lpg_cut_set(0, q->lpg_cut[0]);
    easel_engine_lpg_cut_set(1, q->lpg_cut[1]);
    eng->mod_dest = q->mod_dest > 3u ? 2u : q->mod_dest;
    eng->rand_mode = q->rand_mode ? 1u : 0u;
    easel_engine_env_mode_set(q->env_mode);
    if (q->env_mode == 0u) {            /* a v1 record: its sustain / cycle flags decide */
        easel_env_set_sustain(&eng->env, p->env_sus_on != 0u);
        easel_env_set_cycle(&eng->env, p->env_cycle != 0u);
        eng->env_mode = p->env_cycle ? 2u : p->env_sus_on ? 1u : 0u;
    }
}

/* the payload may be a v1 (shorter) or a v2 record */
int easel_preset_load_page(uint8_t slot, easel_engine_state_t *eng, uint8_t *page)
{
    easel_preset_t q;
    int n;
    if (slot >= EASEL_UI_SLOTS)
        return -1;
    p_clear(&q, sizeof q);
    n = st_load((uint32_t)OBJ_EASEL0 + slot, &q, sizeof q);
    if (n < (int)sizeof q.b || !p_ok(&q, (uint32_t)n))
        return -1;
    if (q.b.version == P_VERSION_V1) {          /* migrate: defaults for everything new */
        p_clear((uint8_t *)&q + sizeof q.b, (uint32_t)(sizeof q - sizeof q.b));
        p_defaults(&q);
    }
    p_unpack(eng, &q, 0);
    if (page)
        *page = q.page >= EASEL_UI_PAGE_FIRST && q.page <= EASEL_UI_PAGE_LAST ? q.page : (uint8_t)EASEL_UI_PAGE_208C;
    return 0;
}

int easel_preset_load(uint8_t slot, easel_engine_state_t *eng)
{
    return easel_preset_load_page(slot, eng, 0);
}

int easel_preset_save(uint8_t slot, const easel_engine_state_t *eng, uint8_t page)
{
    easel_preset_t p;
    if (slot >= EASEL_UI_SLOTS)
        return -1;
    p_pack(&p, eng, page);
    return st_save((uint32_t)OBJ_EASEL0 + slot, &p, sizeof p);
}

void easel_preset_autosave(const easel_engine_state_t *eng, uint8_t page)
{
    (void)easel_preset_save(EASEL_UI_SLOT_AUTOSAVE, eng, page);
}

/* boot: the autosave brings the patch back, and the page it was left on */
int easel_preset_restore(easel_engine_state_t *eng, easel_ui_state_t *ui)
{
    uint8_t page = EASEL_UI_PAGE_208C;
    if (easel_preset_load_page(EASEL_UI_SLOT_AUTOSAVE, eng, &page) == 0) {
        ui->banner_slot = EASEL_UI_SLOT_AUTOSAVE;   /* the deadline is set by the main loop */
        ui->resume_page = page;
        return 0;
    }
    return -1;
}

