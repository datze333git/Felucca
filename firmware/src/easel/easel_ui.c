/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Datzes Easal V1 UI: state machine, page navigation and the control table.
 * Pure C (no BSP): the handlers receive the engine state, the encoder /
 * button / key events and the ms clock, so the firmware main loop and the
 * host tests drive this exact code.
 *
 * Every editable parameter is one row of ctl_tab[]; the pages map their
 * knobs to rows (page_map[]), and editing, drawing, the value footer and the
 * tests all read the same table. Flash storage is decoupled: the UI only sets
 * save_pending / load_pending / autosave_pending.
 */
#include "easel_ui.h"

#define HOLD_MS   800u           /* long-press threshold (SAVE, HOME) */
#define HOLD_CUE_MS 250u         /* HOME held this long: the LED breathes (the hold is registering) */
#define IDLE_MS   5000u          /* autosave idle guard */
#define PB_THRESH 2              /* PATCH toggle: detents before a cable connects / cuts */
#define ALL_STRIPS 7u

static void ui_act(easel_ui_state_t *ui, uint32_t ms) { ui->last_activity_ms = ms; }

const char *const easel_src_n[EASEL_PATCH_SRC_COUNT] = {
    "MODO", "ENV", "PUL", "RSH", "RSM", "SEQ", "SEP", "KBD", "PRE", "KPU", "INV"
};
const char *const easel_dst_n[EASEL_PATCH_DST_COUNT] = {
    "PIT", "FM", "AM", "FLD", "MPH", "L1S", "L1C", "L2S", "L2C", "SPR", "MAS"
};

static const char *const N_MODDEST[4] = { "FM", "AM", "BOTH", "OFF" };
static const char *const N_ENVMODE[3] = { "SINGLE", "SUSTAIN", "CYCLE" };
static const char *const N_CLKSRC[3] = { "INT", "MIDI", "EXT" };
static const char *const N_RNDMODE[2] = { "STEPPED", "SMOOTH" };
static const char *const N_SEQMODE[3] = { "SEQ", "RAND", "ADDR" };
static const char *const N_ARP[6] = { "OFF", "UP", "DOWN", "RANDOM", "UPDOWN", "ORDER" };
static const char *const N_SCCH[3] = { "LEFT", "RIGHT", "FOLD" };
static const char *const N_TB[4] = { "1X", "2X", "4X", "8X" };
static const char *const N_VZOOM[4] = { "1.0X", "1.5X", "2.0X", "2.5X" };
static const char *const N_ONOFF[2] = { "OFF", "ON" };
static const char *const N_CLKDIV[8] = { "1/1", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/32" };
static const char *const N_OSCWAVE[3] = { "TRI", "SINE", "SQUARE" };
static const char *const N_SYNC[2] = { "OFF", "CLK" };
static const char *const N_DIV[6] = { "1/4", "1/2", "1/1", "2/1", "4/1", "8/1" };

#define CT(id, fmt, fl, nm, mn, mx, st, nms) { id, fmt, fl, nm, mn, mx, st, nms }
#define AC EASEL_CTL_ACCEL
static const easel_ctl_t ctl_tab[P_COUNT] = {
    CT(P_NONE,       EASEL_FMT_INT,    0,  "",        0, 0, 0, 0),
    CT(P_OSC_COARSE, EASEL_FMT_ST,     0,  "COARSE", -48, 48, 1, 0),
    CT(P_TIMBRE,     EASEL_FMT_PCT,    AC, "TIMBRE", 0, 32767, 512, 0),
    CT(P_FM,         EASEL_FMT_PCT,    AC, "FM", 0, 32767, 512, 0),
    CT(P_MORPH,      EASEL_FMT_PCT,    AC, "MORPH", 0, 32767, 512, 0),
    CT(P_LPG1_LVL,   EASEL_FMT_PCT,    AC, "LPG1", 0, 32767, 512, 0),
    CT(P_LPG2_LVL,   EASEL_FMT_PCT,    AC, "LPG2", 0, 32767, 512, 0),
    CT(P_OSC_FINE,   EASEL_FMT_CENT,   AC, "FINE", -100, 100, 1, 0),
    CT(P_OSC_WAVE,   EASEL_FMT_NAME,   0,  "OSCWAVE", 0, 2, 1, N_OSCWAVE),
    CT(P_SYMM,       EASEL_FMT_SIGNED, AC, "SYMM", -32768, 32767, 512, 0),
    CT(P_WF_OFFSET,  EASEL_FMT_SIGNED, AC, "WF OFST", -32768, 32767, 512, 0),
    CT(P_MOD_FREQ,   EASEL_FMT_ST,     0,  "MOD OSC", -24, 24, 1, 0),
    CT(P_MOD_DEST,   EASEL_FMT_NAME,   0,  "MODDEST", 0, 3, 1, N_MODDEST),
    CT(P_LPG1_CUT,   EASEL_FMT_PCT,    AC, "CUT1", 0, 32767, 512, 0),
    CT(P_LPG2_CUT,   EASEL_FMT_PCT,    AC, "CUT2", 0, 32767, 512, 0),
    CT(P_ENV_ATT,    EASEL_FMT_MS,     AC, "ATTACK", 0, 32767, 512, 0),
    CT(P_ENV_DEC,    EASEL_FMT_MS,     AC, "DECAY", 0, 32767, 512, 0),
    CT(P_PUL_RATE,   EASEL_FMT_MS,     0,  "PULSER", 20, 2000, 10, 0),
    CT(P_RND_RATE,   EASEL_FMT_INT,    0,  "RNDRATE", 1, 16, 1, 0),
    CT(P_INV_AMT,    EASEL_FMT_SIGNED, AC, "INVERT", -32768, 32767, 512, 0),
    CT(P_RND_LEVEL,  EASEL_FMT_PCT,    AC, "RNDLVL", 0, 32767, 512, 0),
    CT(P_ENV_MODE,   EASEL_FMT_NAME,   0,  "ENVMODE", 0, 2, 1, N_ENVMODE),
    CT(P_CLK_SRC,    EASEL_FMT_NAME,   0,  "CLOCK", 0, 2, 1, N_CLKSRC),
    CT(P_RND_MODE,   EASEL_FMT_NAME,   0,  "RNDMODE", 0, 1, 1, N_RNDMODE),
    CT(P_INV_B,      EASEL_FMT_SIGNED, AC, "INVOFS", -32768, 32767, 512, 0),
    CT(P_SEQ_N,      EASEL_FMT_INT,    0,  "STEPS", 3, 5, 1, 0),
    CT(P_STEP1,      EASEL_FMT_SIGNED, AC, "STEP1", -32768, 32767, 1024, 0),
    CT(P_STEP2,      EASEL_FMT_SIGNED, AC, "STEP2", -32768, 32767, 1024, 0),
    CT(P_STEP3,      EASEL_FMT_SIGNED, AC, "STEP3", -32768, 32767, 1024, 0),
    CT(P_STEP4,      EASEL_FMT_SIGNED, AC, "STEP4", -32768, 32767, 1024, 0),
    CT(P_STEP5,      EASEL_FMT_SIGNED, AC, "STEP5", -32768, 32767, 1024, 0),
    CT(P_SEQ_MODE,   EASEL_FMT_NAME,   0,  "SEQMODE", 0, 2, 1, N_SEQMODE),
    CT(P_PORTA,      EASEL_FMT_PCT,    AC, "PORTA", 0, 32767, 512, 0),
    CT(P_PRESS,      EASEL_FMT_PCT,    AC, "PRESS", 0, 32767, 512, 0),
    CT(P_ARP_MODE,   EASEL_FMT_NAME,   0,  "ARP", 0, 5, 1, N_ARP),
    CT(P_ARP_OCT,    EASEL_FMT_INT,    0,  "OCTAVES", 1, 3, 1, 0),
    CT(P_ARP_GATE,   EASEL_FMT_RAWPC,  0,  "GATE", 10, 100, 5, 0),
    CT(P_SC_CH,      EASEL_FMT_NAME,   0,  "CHANNEL", 0, 2, 1, N_SCCH),
    CT(P_SC_TB,      EASEL_FMT_NAME,   0,  "TIME", 0, 3, 1, N_TB),
    CT(P_SC_VZ,      EASEL_FMT_NAME,   0,  "VZOOM", 0, 3, 1, N_VZOOM),
    CT(P_PB_SRC,     EASEL_FMT_PBSRC,  0,  "SOURCE", 0, EASEL_PATCH_SRC_COUNT - 1, 1, 0),
    CT(P_PB_DST,     EASEL_FMT_PBDST,  0,  "DEST", 0, EASEL_PATCH_DST_COUNT - 1, 1, 0),
    CT(P_PB_AMT,     EASEL_FMT_SIGNED, AC, "AMOUNT", -32768, 32767, 1024, 0),
    CT(P_PB_FINE,    EASEL_FMT_SIGNED, 0,  "FINE", -32768, 32767, 64, 0),
    CT(P_PB_TOG,     EASEL_FMT_NAME,   0,  "CABLE", 0, 1, 1, N_ONOFF),
    CT(P_SLOT,       EASEL_FMT_SLOT,   0,  "SLOT", 0, 31, 1, 0),
    CT(P_AUTOSAVE,   EASEL_FMT_NAME,   0,  "AUTOSAV", 0, 1, 1, N_ONOFF),
    CT(P_MIDI_CH,    EASEL_FMT_MIDICH, 0,  "MIDI CH", 0, 16, 1, 0),
    CT(P_CLK_DIV,    EASEL_FMT_NAME,   0,  "CLK DIV", 0, 7, 1, N_CLKDIV),
    CT(P_SPR_MIX,    EASEL_FMT_PCT,    AC, "SPRING", 0, 32767, 512, 0),
    CT(P_SPR_DEC,    EASEL_FMT_PCT,    AC, "SPR DEC", 0, 32767, 512, 0),
    CT(P_SPR_DAMP,   EASEL_FMT_PCT,    AC, "SPR DMP", 0, 32767, 512, 0),
    CT(P_SPR_PREDLY, EASEL_FMT_MS,     AC, "SPR PDY", 0, 1024, 16, 0),
    CT(P_DELAY_TIME,     EASEL_FMT_MS,   AC, "DELAY", 1, 500, 5, 0),
    CT(P_DELAY_FEEDBACK, EASEL_FMT_PCT,  AC, "FB", 0, 32767, 512, 0),
    CT(P_DELAY_MIX,      EASEL_FMT_PCT,  AC, "MIX", 0, 32767, 512, 0),
    CT(P_DELAY_SYNC,     EASEL_FMT_NAME, 0,  "SYNC", 0, 1, 1, N_SYNC),
    CT(P_DELAY_DIV,      EASEL_FMT_NAME, 0,  "DIV", 0, 5, 1, N_DIV),
    CT(P_DELAY_DAMP,     EASEL_FMT_PCT,  AC, "DAMP", 0, 32767, 512, 0),
};

const easel_ctl_t *easel_ui_ctl(uint8_t id)
{
    return &ctl_tab[id < P_COUNT ? id : 0];
}

/* page x layer x knob slot -> parameter. Slots: 0 SELECT, 1 ALGO, 2..5 KNOB1..4.
 * (PRESETS changes the page; GLO + SELECT trims the master.) The ENV edit
 * layer's ALGO slot is P_OSC_WAVE; P_CLK_SRC it replaced stays on the SYS
 * page, so every parameter remains reachable. */
static const uint8_t page_map[5][2][6] = {
    /* 208C  */ { { P_OSC_COARSE, P_TIMBRE, P_FM, P_MORPH, P_LPG1_LVL, P_LPG2_LVL },
                  { P_OSC_FINE, P_WF_OFFSET, P_MOD_FREQ, P_MOD_DEST, P_LPG1_CUT, P_LPG2_CUT } },
    /* ENV   */ { { P_ENV_ATT, P_ENV_DEC, P_PUL_RATE, P_RND_RATE, P_INV_AMT, P_RND_LEVEL },
                  { P_ENV_MODE, P_OSC_WAVE, P_CLK_DIV, P_RND_MODE, P_INV_B, P_SYMM } },
    /* SEQKB */ { { P_SEQ_N, P_STEP5, P_STEP1, P_STEP2, P_STEP3, P_STEP4 },
                  { P_SEQ_MODE, P_PORTA, P_PRESS, P_ARP_MODE, P_ARP_OCT, P_ARP_GATE } },
    /* PATCH */ { { P_PB_SRC, P_PB_DST, P_PB_AMT, P_PB_FINE, P_PB_TOG, P_NONE },
                  { P_PB_SRC, P_PB_DST, P_PB_AMT, P_PB_FINE, P_PB_TOG, P_NONE } },
    /* DELAY */ { { P_DELAY_TIME, P_DELAY_FEEDBACK, P_DELAY_MIX, P_DELAY_SYNC, P_DELAY_DIV, P_DELAY_DAMP },
                  { P_NONE, P_NONE, P_NONE, P_NONE, P_NONE, P_NONE } },
};

static const uint8_t sys_rows[EASEL_SYS_ROWS] = {
    P_SLOT, EASEL_ACT_LOAD, EASEL_ACT_SAVE, P_AUTOSAVE, P_MIDI_CH, P_CLK_SRC,
    P_CLK_DIV, P_SPR_MIX, P_SPR_DEC, P_SPR_DAMP, P_SPR_PREDLY, EASEL_ACT_CAL
};

uint8_t easel_ui_sys_row_id(uint8_t row)
{
    return sys_rows[row < EASEL_SYS_ROWS ? row : 0];
}

uint8_t easel_ui_page_param(uint8_t page, uint8_t edit, uint8_t slot)
{
    if (slot > 5u)
        return P_NONE;
    if (page == EASEL_UI_PAGE_SCOPE) {
        /* the edit layer no longer duplicates the 208C edit knobs: the five
         * shared parameters are gone, the scope zoom stays and the free
         * slots are room for later scope parameters (P_NONE = unmapped) */
        static const uint8_t sc[2][6] = {
            { P_SC_CH, P_SC_TB, P_TIMBRE, P_FM, P_LPG1_LVL, P_LPG2_LVL },
            { P_NONE, P_SC_VZ, P_NONE, P_NONE, P_NONE, P_NONE },
        };
        return sc[edit ? 1 : 0][slot];
    }
    if (page == EASEL_UI_PAGE_DELAY)                 /* the DELAY page: the fifth knob page */
        return page_map[4][edit ? 1 : 0][slot];
    if (page < EASEL_UI_PAGE_208C || page > EASEL_UI_PAGE_PATCH)
        return P_NONE;
    return page_map[page - EASEL_UI_PAGE_208C][edit ? 1 : 0][slot];
}

/* ---- text ------------------------------------------------------------ */
static char *eu_num(char *d, int32_t v)
{
    uint32_t x = v < 0 ? (uint32_t)(-v) : (uint32_t)v;
    char t[11];
    int32_t i = 0, j;
    if (v < 0) *d++ = '-';
    if (!x) t[i++] = '0';
    while (x) { t[i++] = (char)('0' + x % 10u); x /= 10u; }
    for (j = i - 1; j >= 0; j--) *d++ = t[j];
    *d = '\0';
    return d;
}

static char *eu_str(char *d, const char *s)
{
    while (*s) *d++ = *s++;
    *d = '\0';
    return d;
}

/* 1 ms .. 3 s from a Q15 knob (the same mapping easel_env_set_asd uses) */
static int32_t eu_q15_ms(int32_t q15) { return 1 + (int32_t)(((uint32_t)(q15 & 32767) * 2999u) / 32767u); }

void easel_ui_param_text(char *d, const easel_ui_state_t *ui, const easel_engine_state_t *eng, uint8_t id)
{
    const easel_ctl_t *c = easel_ui_ctl(id);
    int32_t v = easel_ui_param_get(ui, eng, id), a;
    switch (c->fmt) {
    case EASEL_FMT_PCT:
        eu_str(eu_num(d, (int32_t)(((uint32_t)v * 100u) >> 15)), "%");
        break;
    case EASEL_FMT_SIGNED:
        d = eu_num(d, (v * 100) / 32768);
        eu_str(d, "%");
        break;
    case EASEL_FMT_RAWPC:
        eu_str(eu_num(d, v), "%");
        break;
    case EASEL_FMT_ST:
        if (v > 0) *d++ = '+';
        eu_str(eu_num(d, v), "ST");
        break;
    case EASEL_FMT_CENT:
        if (v > 0) *d++ = '+';
        eu_str(eu_num(d, v), "C");
        break;
    case EASEL_FMT_MS:
        a = id == P_PUL_RATE ? v : id == P_SPR_PREDLY ? (v * 1000) / 44100 :
            id == P_DELAY_TIME ? v : eu_q15_ms(v);
        if (a >= 1000) {
            d = eu_num(d, a / 1000);
            *d++ = '.';
            d = eu_num(d, (a % 1000) / 100);
            eu_str(d, "S");
        } else {
            eu_str(eu_num(d, a), "MS");
        }
        break;
    case EASEL_FMT_NAME:
        eu_str(d, c->names[v < 0 ? 0 : v > c->max ? c->max : v]);
        break;
    case EASEL_FMT_MIDICH:
        if (v == 0) eu_str(d, "OMNI"); else eu_num(d, v);
        break;
    case EASEL_FMT_SLOT:
        eu_num(d, v + 1);
        break;
    case EASEL_FMT_PBSRC:
        eu_str(d, easel_src_n[v < 0 ? 0 : v >= EASEL_PATCH_SRC_COUNT ? EASEL_PATCH_SRC_COUNT - 1 : v]);
        break;
    case EASEL_FMT_PBDST:
        eu_str(d, easel_dst_n[v < 0 ? 0 : v >= EASEL_PATCH_DST_COUNT ? EASEL_PATCH_DST_COUNT - 1 : v]);
        break;
    default:
        eu_num(d, v);
        break;
    }
}

static int32_t pb_amt(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    return easel_patchbay_get(&eng->pb, ui->cursor_src, ui->cursor_dst);
}

int32_t easel_ui_param_get(const easel_ui_state_t *ui, const easel_engine_state_t *eng, uint8_t id)
{
    switch (id) {
    case P_OSC_COARSE: return eng->freq_base_q8 >> 8;
    case P_TIMBRE:     return eng->wf_drive;
    case P_FM:         return eng->fm_index;
    case P_MORPH:      return eng->morph;
    case P_LPG1_LVL:   return eng->lpg.ch[0].level;
    case P_LPG2_LVL:   return eng->lpg.ch[1].level;
    case P_OSC_FINE:   return eng->osc_fine_c;
    case P_OSC_WAVE:   return eng->osc.wave;
    case P_SYMM:       return eng->symmetry;
    case P_WF_OFFSET:  return eng->wf.offset;
    case P_MOD_FREQ:   return eng->mod_pitch_q8 >> 8;
    case P_MOD_DEST:   return eng->mod_dest;
    case P_LPG1_CUT:   return eng->lpg_cut[0];
    case P_LPG2_CUT:   return eng->lpg_cut[1];
    case P_ENV_ATT:    return eng->env_att_q15;
    case P_ENV_DEC:    return eng->env_dec_q15;
    case P_PUL_RATE:   return eng->pulser_rate_ms;
    case P_RND_RATE:   return eng->rand_rate;
    case P_INV_AMT:    return eng->inv_amt;
    case P_RND_LEVEL:  return eng->rand_level;
    case P_ENV_MODE:   return eng->env_mode;
    case P_CLK_SRC:    return eng->clock_src;
    case P_RND_MODE:   return eng->rand_mode;
    case P_INV_B:      return eng->inv.g2;
    case P_SEQ_N:      return eng->seq.nsteps;
    case P_STEP1: case P_STEP2: case P_STEP3: case P_STEP4: case P_STEP5:
        return eng->seq.cv[id - P_STEP1];
    case P_SEQ_MODE:   return eng->seq.mode;
    case P_PORTA:      return eng->porta_q15;
    case P_PRESS:      return eng->pressure_scale;
    case P_ARP_MODE:   return eng->kb.arp_mode;
    case P_ARP_OCT:    return eng->kb.arp_oct;
    case P_ARP_GATE:   return eng->kb.arp_gate;
    case P_SC_CH:      return ui->scope_ch;
    case P_SC_TB:      return ui->scope_tb;
    case P_SC_VZ:      return ui->scope_vz;
    case P_PB_SRC:     return ui->cursor_src;
    case P_PB_DST:     return ui->cursor_dst;
    case P_PB_AMT:
    case P_PB_FINE:    return pb_amt(ui, eng);
    case P_PB_TOG:     return pb_amt(ui, eng) != 0;
    case P_SLOT:       return ui->preset_slot;
    case P_AUTOSAVE:   return ui->autosave_on;
    case P_MIDI_CH:    return eng->midi_ch;
    case P_CLK_DIV:    return eng->clk_div;
    case P_SPR_MIX:    return eng->spring.mix;
    case P_SPR_DEC:    return eng->spring.decay;
    case P_SPR_DAMP:   return eng->spring.damp;
    case P_SPR_PREDLY: return (int32_t)eng->spring.prdly;
    case P_DELAY_TIME:     return eng->delay_time_ms;
    case P_DELAY_FEEDBACK: return eng->delay_feedback_q15;
    case P_DELAY_MIX:      return eng->delay_mix_q15;
    case P_DELAY_SYNC:     return eng->delay_sync_mode;
    case P_DELAY_DIV:      return eng->delay_div;
    case P_DELAY_DAMP:     return eng->delay_lp_q15;
    default:           return 0;
    }
}

static void arp_apply(easel_engine_state_t *eng, int32_t mode, int32_t oct, int32_t gate)
{
    easel_engine_arp_cfg((uint8_t)mode, (uint8_t)oct, eng->kb.arp_latch, (uint8_t)gate);
}

/* the single place every table parameter is written (a plain store plus
 * the engine setter; the next block picks it up) */
static void param_set(easel_ui_state_t *ui, easel_engine_state_t *eng, uint8_t id, int32_t v)
{
    const easel_ctl_t *c = easel_ui_ctl(id);
    int32_t last;
    v = clampi(v, c->min, c->max);
    switch (id) {
    case P_OSC_COARSE: easel_engine_freqbase_set(v << 8); break;
    case P_TIMBRE:     eng->wf_drive = v; break;
    case P_FM:         eng->fm_index = v; break;
    case P_MORPH:      eng->morph = v; break;
    case P_LPG1_LVL:   easel_dual_lpg_set_level(&eng->lpg, 0, v); break;
    case P_LPG2_LVL:   easel_dual_lpg_set_level(&eng->lpg, 1, v); break;
    case P_OSC_FINE:   easel_engine_fine_set(v); break;
    case P_OSC_WAVE:   easel_osc_set_wave(&eng->osc, (uint8_t)v); break;
    case P_SYMM:       eng->symmetry = v; break;
    case P_WF_OFFSET:  easel_wavefolder_set_offset(&eng->wf, v); break;
    case P_MOD_FREQ:   eng->mod_pitch_q8 = v << 8; break;
    case P_MOD_DEST:   eng->mod_dest = (uint8_t)v; break;
    case P_LPG1_CUT:   easel_engine_lpg_cut_set(0, v); break;
    case P_LPG2_CUT:   easel_engine_lpg_cut_set(1, v); break;
    case P_ENV_ATT:
        easel_engine_env_set(v, eng->env_dec_q15, eng->env_sus_q15, eng->env.sus_on != 0u, eng->env.cycle != 0u);
        break;
    case P_ENV_DEC:
        easel_engine_env_set(eng->env_att_q15, v, eng->env_sus_q15, eng->env.sus_on != 0u, eng->env.cycle != 0u);
        break;
    case P_PUL_RATE:   easel_engine_pulser_ctl(eng->pulser.running != 0u, v, eng->pulser_sync); break;
    case P_RND_RATE:   easel_engine_rand_rate_set((uint8_t)v); break;
    case P_INV_AMT:    easel_engine_inv_set(v); break;
    case P_RND_LEVEL:  eng->rand_level = v; break;
    case P_ENV_MODE:   easel_engine_env_mode_set((uint8_t)v); break;
    case P_CLK_SRC:    easel_engine_clk_src_set((uint8_t)v); break;
    case P_RND_MODE:   eng->rand_mode = (uint8_t)v; break;
    case P_INV_B:      easel_inverter_set(&eng->inv, eng->inv.g1, v); break;
    case P_SEQ_N:      easel_engine_seq_ctl(eng->seq.running != 0u, (uint8_t)v); break;
    case P_STEP1: case P_STEP2: case P_STEP3: case P_STEP4: case P_STEP5:
        easel_engine_seq_cv_set((uint8_t)(id - P_STEP1), v);
        break;
    case P_SEQ_MODE:   easel_seq_5step_set_mode(&eng->seq, (easel_seq_5step_mode_t)v); break;
    case P_PORTA:      easel_engine_porta_set(v); break;
    case P_PRESS:      eng->pressure_scale = v; break;
    case P_ARP_MODE:   arp_apply(eng, v, eng->kb.arp_oct, eng->kb.arp_gate); break;
    case P_ARP_OCT:    arp_apply(eng, eng->kb.arp_mode, v, eng->kb.arp_gate); break;
    case P_ARP_GATE:   arp_apply(eng, eng->kb.arp_mode, eng->kb.arp_oct, v); break;
    case P_SC_CH:      ui->scope_ch = (uint8_t)v; break;
    case P_SC_TB:      ui->scope_tb = (uint8_t)v; break;
    case P_SC_VZ:      ui->scope_vz = (uint8_t)v; break;
    case P_PB_SRC:     ui->cursor_src = (uint8_t)v; break;
    case P_PB_DST:     ui->cursor_dst = (uint8_t)v; break;
    case P_PB_AMT:
    case P_PB_FINE:    easel_patchbay_set(&eng->pb, ui->cursor_src, ui->cursor_dst, v); break;
    case P_PB_TOG:
        if (v) {                              /* connect: the amount it had, else full */
            last = (int32_t)ui->patch_last[ui->cursor_src][ui->cursor_dst] * 2;
            easel_patchbay_set(&eng->pb, ui->cursor_src, ui->cursor_dst, last ? last : 32767);
        } else {                              /* cut: remember the amount */
            ui->patch_last[ui->cursor_src][ui->cursor_dst] = (int16_t)(pb_amt(ui, eng) / 2);
            easel_patchbay_set(&eng->pb, ui->cursor_src, ui->cursor_dst, 0);
        }
        break;
    case P_SLOT:       ui->preset_slot = (uint8_t)v; ui->preset_scroll = (uint8_t)((v / 4) * 4); break;
    case P_AUTOSAVE:   ui->autosave_on = (uint8_t)v; break;
    case P_MIDI_CH:    eng->midi_ch = (uint8_t)v; break;
    case P_CLK_DIV:    easel_engine_clk_div_set((uint8_t)v); break;
    case P_SPR_MIX:    easel_fx_spring_set(&eng->spring, eng->spring.decay, v); break;
    case P_SPR_DEC:    easel_fx_spring_set(&eng->spring, v, eng->spring.mix); break;
    case P_SPR_DAMP:   easel_fx_spring_set_damp(&eng->spring, v); break;
    case P_SPR_PREDLY: easel_fx_spring_set_predly(&eng->spring, v); break;
    case P_DELAY_TIME:     easel_engine_delay_set_time_ms(v); break;
    case P_DELAY_FEEDBACK: easel_engine_delay_set_feedback(v); break;
    case P_DELAY_MIX:      easel_engine_delay_set_mix(v); break;
    case P_DELAY_SYNC:     easel_engine_delay_set_sync((uint8_t)v, eng->delay_div); break;
    case P_DELAY_DIV:      easel_engine_delay_set_sync(eng->delay_sync_mode, (uint8_t)v); break;
    case P_DELAY_DAMP:     easel_engine_delay_set_damp(v); break;
    default:           break;
    }
}

void easel_ui_param_adj(easel_ui_state_t *ui, easel_engine_state_t *eng, uint8_t id,
                        int32_t delta, uint32_t ms)
{
    const easel_ctl_t *c = easel_ui_ctl(id);
    if (id == P_NONE || id >= P_COUNT || !delta)
        return;
    param_set(ui, eng, id, easel_ui_param_get(ui, eng, id) + delta * c->step);
    ui->last_param = id;                    /* the footer and the redraw follow every change */
    ui->foot_until = ms + EASEL_FOOT_MS;
    ui->dirty_strips = ALL_STRIPS;
    ui_act(ui, ms);
    if (id != P_SC_CH && id != P_SC_TB && id != P_PB_SRC && id != P_PB_DST &&
        id != P_SLOT && id != P_AUTOSAVE)
        ui->dirty = 1;
}

/* Felucca's accel() (ui_input.c, ACC_GAP 40 / ACC_RATE 50): the ms per
 * detent decides the multiplier; a slow turn, the first detents of a turn, a
 * bounce and a reversal stay x1. enc_t = ms of the last detent; enc_hist =
 * direction (bit 7) | ms per detent of the last read */
#define ACC_GAP 40u
#define ACC_RATE 50u
int32_t easel_ui_accel(easel_ui_state_t *ui, uint8_t role, int32_t s, int32_t range, uint32_t ms)
{
    uint32_t st, up, pi, a, i, m = 1;
    if (role > 7u || range <= 32 || !s)
        return s;
    st = ui->enc_t[role];
    up = s > 0;
    pi = ui->enc_hist[role] & 127u;
    a = (uint32_t)(s < 0 ? -s : s);
    i = (ms - st) / a;
    if (!st || (uint32_t)(ui->enc_hist[role] >> 7) != up || i >= ACC_GAP) {
        i = 127u;
    } else if (pi < ACC_GAP) {
        m = ACC_RATE / (i > pi ? i : pi ? pi : 1u);
        a = range > 64 ? 8u : 4u;
        m = m < 1u ? 1u : m > a ? a : m;
    }
    ui->enc_t[role] = ms ? ms : 1u;
    ui->enc_hist[role] = (uint8_t)((up << 7) | (i ? (i > 127u ? 127u : i) : 1u));
    return s * (int32_t)m;
}

/* ---- init, splash ------------------------------------------------------ */
void easel_ui_init(easel_ui_state_t *ui)
{
    uint32_t i;
    for (i = 0; i < sizeof(*ui); i++)
        ((uint8_t *)ui)[i] = 0;
    ui->page = EASEL_UI_PAGE_SPLASH;         /* the first tick arms the 1.8 s timer */
    ui->resume_page = EASEL_UI_PAGE_208C;
    ui->plate_sel = -1;
    ui->autosave_on = 1;
    ui->scope_vz = 3;                        /* scope: 2.5x vertical zoom */
    ui->dirty_strips = ALL_STRIPS;
}

/* any first input ends the splash and is consumed (never reaches a parameter or a note) */
static int splash_eat(easel_ui_state_t *ui)
{
    if (ui->page != EASEL_UI_PAGE_SPLASH)
        return 0;
    ui->page = (easel_ui_page_t)ui->resume_page;
    ui->dirty_strips = ALL_STRIPS;
    return 1;
}

static int is_modal(const easel_ui_state_t *ui)
{
    return ui->page >= EASEL_UI_MODAL_LOAD;
}

static void enter_modal(easel_ui_state_t *ui, easel_ui_page_t m)
{
    if (!is_modal(ui) && ui->page != EASEL_UI_PAGE_SPLASH)
        ui->resume_page = (uint8_t)ui->page;
    ui->page = m;
    ui->dirty_strips = ALL_STRIPS;
}

static void leave_modal(easel_ui_state_t *ui)
{
    ui->page = (easel_ui_page_t)ui->resume_page;
    ui->dirty_strips = ALL_STRIPS;
}

/* ---- keys -------------------------------------------------------------- */
void easel_ui_handle_key(easel_ui_state_t *ui, easel_engine_state_t *eng,
                         uint8_t key, uint8_t down, uint16_t pressure)
{
    uint32_t bit;
    if (key > 26u)
        return;
    bit = 1u << key;
    if (down) {
        int32_t pitch, vel;
        if (splash_eat(ui)) {
            ui->key_swallow |= bit;
            return;
        }
        if (ui->held_keys & bit)
            return;
        if (ui->edit && key < 5u && ui->page == EASEL_UI_PAGE_SEQKB &&
            eng->seq.mode == EASEL_SEQ_MODE_ADDR) {
            /* ADDR mode: EDIT + keys 0..4 jump straight to a step (no note) */
            easel_seq_5step_set_addr(&eng->seq, key);
            eng->seq.pos = key < eng->seq.nsteps ? key : (uint8_t)(eng->seq.nsteps - 1u);
            ui->key_swallow |= bit;
            ui->dirty_strips = ALL_STRIPS;
            return;
        }
        if (ui->edit && key < 12u) {
            /* EDIT + key 0..11: the 218e preset-voltage plates play */
            int32_t v = clampi(eng->kb.plate[key], -32768, 32767);
            ui->plate_sel = (int8_t)key;
            ui->plate_keys |= bit;
            pitch = (48 << 8) + (v >> 9);
            vel = 32767;
        } else {
            int32_t p = (int32_t)(53 + (int32_t)key) + 12 * (int32_t)ui->oct;
            p = clampi(p, 24, 120);
            pitch = p << 8;
            vel = 20480 + (int32_t)(((int32_t)pressure * 12287) / 1023);
        }
        ui->key_note[key] = (uint8_t)clampi(pitch >> 8, 0, 127);   /* what THIS key started */
        ui->held_keys |= bit;
        ui->press[key] = (uint8_t)(pressure > 255 ? 255 : pressure);
        easel_engine_note_on_own(pitch, vel, EASEL_OWN_KEY);
    } else {
        uint32_t k;
        uint8_t note;
        if (ui->key_swallow & bit) {
            ui->key_swallow &= ~bit;
            return;
        }
        if (!(ui->held_keys & bit))
            return;
        note = ui->key_note[key];
        ui->held_keys &= ~bit;
        ui->plate_keys &= ~bit;
        if (ui->plate_sel == (int8_t)key)
            ui->plate_sel = -1;
        for (k = 0; k < 27u; k++)            /* another held key on the same note keeps it */
            if ((ui->held_keys & (1u << k)) && ui->key_note[k] == note)
                return;
        easel_engine_note_off_own((int32_t)note << 8, EASEL_OWN_KEY);
    }
    ui->last_activity_ms = 0;    /* stamped by the caller's ms on the next tick */
}

/* ---- encoders ---------------------------------------------------------- */
static int32_t sgn(int32_t v) { return v < 0 ? -1 : 1; }

static void sys_adjust(easel_ui_state_t *ui, easel_engine_state_t *eng, int32_t delta, uint32_t ms)
{
    uint8_t id = easel_ui_sys_row_id(ui->sys_row);
    if (id < P_COUNT)
        easel_ui_param_adj(ui, eng, id, sgn(delta), ms);
}

void easel_ui_handle_encoder(easel_ui_state_t *ui, easel_engine_state_t *eng,
                             uint8_t enc, int8_t delta, uint32_t ms)
{
    int32_t d = delta, v;
    uint8_t id, slot;
    const easel_ctl_t *c;

    if (!delta)
        return;
    if (splash_eat(ui))                      /* the first input only ends the splash */
        return;

    if (ui->page == EASEL_UI_MODAL_LOAD || ui->page == EASEL_UI_MODAL_SAVE) {
        if (enc == EASEL_ENC_SELECT)         /* slot +/- 1 */
            easel_ui_param_adj(ui, eng, P_SLOT, sgn(d) < 0 ? -1 : 1, ms);
        else if (enc == EASEL_ENC_ALGO)      /* slot +/- 4 */
            easel_ui_param_adj(ui, eng, P_SLOT, sgn(d) < 0 ? -4 : 4, ms);
        ui->dirty = ui->dirty;               /* browsing does not dirty the patch */
        return;
    }
    if (ui->page == EASEL_UI_MODAL_CAL)
        return;

    if (enc == EASEL_ENC_PRESETS) {          /* the page select: 1 per detent, no wrap */
        v = (int32_t)ui->page + sgn(d);
        v = clampi(v, EASEL_UI_PAGE_FIRST, EASEL_UI_PAGE_LAST);
        if (v != (int32_t)ui->page) {
            ui->page = (easel_ui_page_t)v;
            ui->resume_page = (uint8_t)v;
            ui->dirty_strips = ALL_STRIPS;
        }
        ui_act(ui, ms);
        return;
    }
    if (ui->master_focus && enc == EASEL_ENC_SELECT) {      /* GLO + SELECT: master trim */
        v = eng->master + d * 512;
        easel_engine_master_set(v);
        ui->dirty = 1;
        ui->dirty_strips = ALL_STRIPS;
        ui_act(ui, ms);
        return;
    }
    if (ui->page == EASEL_UI_PAGE_SYS) {
        if (enc == EASEL_ENC_SELECT) {       /* row */
            v = (int32_t)ui->sys_row + sgn(d);
            ui->sys_row = (uint8_t)clampi(v, 0, (int32_t)EASEL_SYS_ROWS - 1);
            ui->dirty_strips = ALL_STRIPS;
            ui_act(ui, ms);
        } else if (enc == EASEL_ENC_ALGO) {  /* value */
            sys_adjust(ui, eng, d, ms);
        }
        return;
    }

    slot = enc == EASEL_ENC_SELECT ? 0u : enc == EASEL_ENC_ALGO ? 1u : (uint8_t)(enc - EASEL_ENC_KNOB1 + 2u);
    id = easel_ui_page_param(ui->page, ui->edit, slot);
    if (id == P_NONE)
        return;
    c = easel_ui_ctl(id);
    if (id == P_PB_TOG) {                    /* a detent threshold: one stray click connects nothing */
        ui->patch_acc = (int8_t)clampi(ui->patch_acc + sgn(d), -PB_THRESH, PB_THRESH);
        if (ui->patch_acc >= PB_THRESH || ui->patch_acc <= -PB_THRESH) {
            int32_t on = ui->patch_acc > 0;
            if (on != (easel_ui_param_get(ui, eng, P_PB_TOG) != 0))
                easel_ui_param_adj(ui, eng, P_PB_TOG, on ? 1 : -1, ms);
            ui->patch_acc = 0;
        }
        ui_act(ui, ms);
        return;
    }
    if (c->flags & EASEL_CTL_ACCEL)
        d = easel_ui_accel(ui, enc, d, (c->max - c->min) / (c->step ? c->step : 1), ms);
    else
        ui->enc_t[enc] = 0;                  /* cursors and pages: one step per detent */
    easel_ui_param_adj(ui, eng, id, d, ms);
}

/* ---- buttons ----------------------------------------------------------- */
static void btn_press(easel_ui_state_t *ui, easel_engine_state_t *eng, uint8_t btn, uint32_t ms)
{
    int32_t m;
    uint8_t row = easel_ui_sys_row_id(ui->sys_row);
    switch (btn) {
    case EASEL_BTN_OCTDN:
        if (ui->oct > -2) ui->oct--;
        break;
    case EASEL_BTN_OCTUP:
        if (ui->oct < 2) ui->oct++;
        break;
    case EASEL_BTN_EDIT:                     /* a held shift layer, never a toggle */
        ui->edit = 1;
        break;
    case EASEL_BTN_GLO:
        ui->master_focus = 1;
        break;
    case EASEL_BTN_FX:                       /* LPG 1 mode */
        m = ((int32_t)eng->lpg.ch[0].mode + 1) % 3;
        easel_dual_lpg_set_mode(&eng->lpg, 0, (easel_lpg_mode_t)m);
        ui->dirty = 1;
        break;
    case EASEL_BTN_SCL:                      /* LPG 2 mode */
        m = ((int32_t)eng->lpg.ch[1].mode + 1) % 3;
        easel_dual_lpg_set_mode(&eng->lpg, 1, (easel_lpg_mode_t)m);
        ui->dirty = 1;
        break;
    case EASEL_BTN_ENV:
        if (ui->edit) {                      /* EDIT + ENV: sustain on / off */
            easel_engine_env_mode_set(eng->env_mode == 1u ? 0u : 1u);
            ui->dirty = 1;
        } else {                             /* manual trigger */
            easel_env_trigger(&eng->env);
            easel_dual_lpg_strike(&eng->lpg, 0, eng->vel);
            easel_dual_lpg_strike(&eng->lpg, 1, 16384);
        }
        break;
    case EASEL_BTN_LFO:                      /* mod osc range / EDIT: wave */
        if (ui->edit) {
            m = ((int32_t)eng->modosc.wave + 1) % 3;
            easel_modosc_set_wave(&eng->modosc, (uint8_t)m);
        } else {
            easel_modosc_set_range(&eng->modosc, eng->modosc.range ? 0 : 1);
        }
        ui->dirty = 1;
        break;
    case EASEL_BTN_ARP:
        if (ui->edit)                        /* EDIT + ARP: latch */
            easel_engine_arp_cfg(eng->kb.arp_mode, eng->kb.arp_oct, eng->kb.arp_latch ? 0u : 1u, eng->kb.arp_gate);
        else
            easel_engine_arp_cfg(eng->kb.arp_mode ? 0u : 1u, eng->kb.arp_oct, eng->kb.arp_latch, eng->kb.arp_gate);
        ui->dirty = 1;
        break;
    case EASEL_BTN_SEQ:
        if (ui->edit)                        /* EDIT + SEQ: arp division 1, 2, 4, 8 clocks per step */
            easel_engine_arp_div_set((uint8_t)(eng->arp_div >= 8u ? 1u : eng->arp_div * 2u));
        else
            easel_seq_5step_set_run(&eng->seq, eng->seq.running ? 0 : 1);
        ui->dirty = 1;
        break;
    case EASEL_BTN_PLAY:
        if (ui->page == EASEL_UI_MODAL_LOAD) ui->load_pending = 1;
        else if (ui->page == EASEL_UI_MODAL_SAVE) ui->save_pending = 1;
        else if (ui->page == EASEL_UI_MODAL_CAL) leave_modal(ui);
        else if (ui->page == EASEL_UI_PAGE_SYS && row == EASEL_ACT_LOAD) ui->load_pending = 1;
        else if (ui->page == EASEL_UI_PAGE_SYS && row == EASEL_ACT_SAVE) ui->save_pending = 1;
        else if (ui->page == EASEL_UI_PAGE_SYS && row == EASEL_ACT_CAL) enter_modal(ui, EASEL_UI_MODAL_CAL);
        else easel_engine_transport(eng->pulser.running ? EASEL_TRANSPORT_STOP : EASEL_TRANSPORT_CONT);
        break;
    case EASEL_BTN_REC:                      /* MIDI clock sync */
        easel_engine_clk_src_set(eng->clock_src == EASEL_CLK_MIDI ? EASEL_CLK_INT : EASEL_CLK_MIDI);
        ui->dirty = 1;
        break;
    default:                                 /* HOME / SAVE act on release (tap vs hold) */
        break;
    }
    ui->dirty_strips = ALL_STRIPS;
    ui_act(ui, ms);
}

static void btn_release(easel_ui_state_t *ui, uint8_t btn, uint32_t ms)
{
    uint32_t held = ms - ui->btn_t0[btn];
    switch (btn) {
    case EASEL_BTN_EDIT:                     /* clears the layer only; notes held by keys go on */
        ui->edit = 0;
        break;
    case EASEL_BTN_GLO:
        ui->master_focus = 0;
        break;
    case EASEL_BTN_HOME:
        if (held > HOLD_MS && !is_modal(ui)) {
            enter_modal(ui, EASEL_UI_MODAL_CAL);        /* hold: calibration */
        } else if (is_modal(ui)) {
            leave_modal(ui);
        } else {
            ui->page = EASEL_UI_PAGE_208C;              /* tap: page 1 */
            ui->resume_page = EASEL_UI_PAGE_208C;
        }
        break;
    case EASEL_BTN_SAVE:
        if (held > HOLD_MS) {
            if (!is_modal(ui)) enter_modal(ui, EASEL_UI_MODAL_SAVE);
            else ui->page = EASEL_UI_MODAL_SAVE;
        } else if (ui->page == EASEL_UI_MODAL_SAVE) {
            ui->save_pending = 1;                       /* tap on the save dialog confirms */
        } else if (ui->page == EASEL_UI_MODAL_LOAD) {
            leave_modal(ui);                            /* tap again cancels the browser */
        } else if (!is_modal(ui)) {
            enter_modal(ui, EASEL_UI_MODAL_LOAD);
        }
        break;
    default:
        break;
    }
    ui->dirty_strips = ALL_STRIPS;
    ui_act(ui, ms);
}

void easel_ui_handle_button(easel_ui_state_t *ui, easel_engine_state_t *eng,
                            uint8_t btn, uint8_t down, uint32_t ms)
{
    uint16_t bit;
    if (btn > 13u)
        return;
    bit = (uint16_t)(1u << btn);
    if (down) {
        if (splash_eat(ui)) {                /* consumed: the press that ends the splash does nothing */
            ui->btn_swallow |= bit;
            ui->btn_held[btn] = 1;
            return;
        }
        if (ui->btn_held[btn])
            return;
        ui->btn_t0[btn] = ms;
        ui->btn_held[btn] = 1;
        btn_press(ui, eng, btn, ms);
    } else {
        ui->btn_held[btn] = 0;
        if (ui->btn_swallow & bit) {
            ui->btn_swallow &= (uint16_t)~bit;
            return;
        }
        btn_release(ui, btn, ms);
    }
}

/* ---- tick -------------------------------------------------------------- */
void easel_ui_tick(easel_ui_state_t *ui, easel_engine_state_t *eng, uint32_t ms)
{
    uint32_t bit, i;
    int32_t pmax = 0;

    if (!ui->last_activity_ms)
        ui->last_activity_ms = ms;       /* a key was played since the last tick */
    ui->frames++;

    if (ui->page == EASEL_UI_PAGE_SPLASH) {          /* leaves on its own after 1.8 s */
        if (!ui->splash_until)
            ui->splash_until = ms + EASEL_SPLASH_MS;
        else if ((int32_t)(ms - ui->splash_until) >= 0)
            splash_eat(ui);
    }

    /* keyboard pressure -> 218e pressure CV (max over the held keys) */
    if (ui->held_keys) {
        bit = ui->held_keys;
        for (i = 0; bit; i++) {
            if (bit & 1u) { if (ui->press[i] > pmax) pmax = ui->press[i]; }
            bit >>= 1;
        }
    }
    easel_218e_set_pressure(&eng->kb, (int32_t)pmax * 128);   /* 0..255 -> Q15 0..32640 */

    /* scope: one sample per UI frame, in a rolling window */
    if (ui->page == EASEL_UI_PAGE_SCOPE) {
        ui->scope[ui->scope_n & 127] = eng->mon_out;
        ui->scope_n++;
        ui->dirty_strips = ALL_STRIPS;
    }

    /* the value footer ends: redraw once */
    if (ui->foot_until && (int32_t)(ms - ui->foot_until) >= 0) {
        ui->foot_until = 0;
        ui->dirty_strips = ALL_STRIPS;
    }
    /* transient 'saved slot N' / 'restored slot N' messages */
    if (ui->saved_ms && (int32_t)(ms - ui->saved_ms) >= 0) {
        ui->saved_ms = 0;
        ui->dirty_strips = ALL_STRIPS;
    }
    if (ui->restore_ms && (int32_t)(ms - ui->restore_ms) >= 0) {
        ui->restore_ms = 0;
        ui->dirty_strips = ALL_STRIPS;
    }
    /* live activity: the clock blink and the sequencer step redraw their page */
    if (eng->clk.count != ui->clk_seen) {
        ui->clk_seen = eng->clk.count;
        ui->clk_blink_until = ms + 60u;
        if (ui->page == EASEL_UI_PAGE_SEQKB || ui->page == EASEL_UI_PAGE_ENV)
            ui->dirty_strips = ALL_STRIPS;
    }
    if (ui->page == EASEL_UI_PAGE_PATCH && (ui->frames & 7u) == 0u)
        ui->dirty_strips = ALL_STRIPS;       /* the source rows breathe with the live signals */

    /* autosave: idle 5 s with a dirty working patch (SYS can turn it off) */
    if (ui->autosave_on && ui->dirty && (ms - ui->last_activity_ms) >= IDLE_MS &&
        (ms - ui->last_autosave_ms) >= IDLE_MS)
        ui->autosave_pending = 1;
}

/* ---- LEDs: page, step, clock, shift ------------------------------------ */
void easel_ui_leds(easel_ui_state_t *ui, const easel_engine_state_t *eng, uint32_t ms)
{
    uint32_t i;
    for (i = 0; i < EASEL_UI_LEDS; i++)
        ui->led[i] = EASEL_LED_OFF;

    /* the active page: HOME 208C, ENV ENV, SEQ SEQ/KB, SAVE SYS; PATCH = HOME + EDIT dim */
    switch (ui->page) {
    case EASEL_UI_PAGE_208C: ui->led[EASEL_BTN_HOME] = EASEL_LED_ON; break;
    case EASEL_UI_PAGE_ENV:  ui->led[EASEL_BTN_ENV] = EASEL_LED_ON; break;
    case EASEL_UI_PAGE_SEQKB: ui->led[EASEL_BTN_SEQ] = EASEL_LED_ON; break;
    case EASEL_UI_PAGE_PATCH:
        ui->led[EASEL_BTN_HOME] = EASEL_LED_ON;
        ui->led[EASEL_BTN_EDIT] = EASEL_LED_DIM;
        break;
    case EASEL_UI_PAGE_SCOPE: ui->led[EASEL_BTN_HOME] = EASEL_LED_DIM; break;
    case EASEL_UI_PAGE_SYS:
    case EASEL_UI_MODAL_LOAD:
    case EASEL_UI_MODAL_SAVE: ui->led[EASEL_BTN_SAVE] = EASEL_LED_ON; break;
    default: break;
    }
    /* HOME held: from HOLD_CUE_MS on the LED breathes, so the hold visibly
     * registers (released after HOLD_MS it opens the CALIBRATE screen) */
    if (!is_modal(ui) && ui->btn_held[EASEL_BTN_HOME] &&
        ui->btn_t0[EASEL_BTN_HOME] && ms - ui->btn_t0[EASEL_BTN_HOME] >= HOLD_CUE_MS)
        ui->led[EASEL_BTN_HOME] = EASEL_LED_BREATH;
    if (ui->edit) ui->led[EASEL_BTN_EDIT] = EASEL_LED_ON;
    if (ui->master_focus) ui->led[EASEL_BTN_GLO] = EASEL_LED_ON;
    if (ui->oct) { ui->led[EASEL_BTN_OCTDN] = EASEL_LED_DIM; ui->led[EASEL_BTN_OCTUP] = EASEL_LED_DIM; }
    if (eng->kb.arp_mode)
        ui->led[EASEL_BTN_ARP] = eng->kb.arp_latch ? EASEL_LED_BREATH : EASEL_LED_ON;
    if (eng->clock_src == EASEL_CLK_MIDI) ui->led[EASEL_BTN_REC] = EASEL_LED_ON;
    if (eng->seq.running) ui->led[EASEL_BTN_SEQ] = ui->led[EASEL_BTN_SEQ] ? EASEL_LED_ON : EASEL_LED_DIM;
    /* PLAY flashes for one pulse on every clock edge */
    if ((int32_t)(ui->clk_blink_until - ms) > 0) ui->led[EASEL_BTN_PLAY] = EASEL_LED_ON;
    else if (eng->pulser.running) ui->led[EASEL_BTN_PLAY] = EASEL_LED_DIM;

    /* SEQ/KB page: key LEDs 0..4 are the steps (active lit, the others dim up to the step count) */
    if (ui->page == EASEL_UI_PAGE_SEQKB) {
        for (i = 0; i < eng->seq.nsteps && i < 5u; i++)
            ui->led[14u + i] = i == eng->seq.pos ? EASEL_LED_ON : EASEL_LED_DIM;
    }
    /* note keys: lit while held */
    for (i = 0; i < 27u; i++)
        if (ui->held_keys & (1u << i))
            ui->led[14u + i] = EASEL_LED_ON;
}
