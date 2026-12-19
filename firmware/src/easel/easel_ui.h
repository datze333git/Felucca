/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Datzes Easal V1 UI: state machine for the OLED pages, the FM-1 control
 * mapping and the LED feedback.
 *
 * The UI is split so the firmware and the host tests can both use it:
 *   - easel_ui.c        the state machine + the control table (pure C,
 *                       BSP-free: the handlers take engine + ms + values;
 *                       host tests drive it directly)
 *   - easel_ui_input.c  the BSP glue: reads the encoders through panel_enc(),
 *                       fm1_input_edges / fm1_an.master and pressed-key
 *                       pressure, then calls the handlers (target only)
 *   - easel_ui_draw.c   the OLED pages + splash (in-TU with lcd.c / gfx.c)
 */
#ifndef EASEL_UI_H
#define EASEL_UI_H

#include "easel_engine.h"

/* LED ids: matrix ids 0..13 are the buttons, 14..40 the note keys
 * (fm1_input.h FM1_KEYMAP); the UI computes a 41-entry picture that the
 * main loop echoes into fm1_led / fm1_led_dim / fm1_led_breath. */
#define EASEL_UI_LEDS 41u
#define EASEL_LED_OFF    0u
#define EASEL_LED_ON     1u
#define EASEL_LED_DIM    2u
#define EASEL_LED_BREATH 3u

/* physical matrix ids of the printed panel labels (panel.c, measured) */
enum {
    EASEL_BTN_OCTDN = 0,
    EASEL_BTN_OCTUP = 1,
    EASEL_BTN_FX = 2,
    EASEL_BTN_SCL = 3,
    EASEL_BTN_ENV = 4,
    EASEL_BTN_LFO = 5,
    EASEL_BTN_EDIT = 6,
    EASEL_BTN_GLO = 7,
    EASEL_BTN_HOME = 8,
    EASEL_BTN_SAVE = 9,
    EASEL_BTN_ARP = 10,
    EASEL_BTN_SEQ = 11,
    EASEL_BTN_PLAY = 12,
    EASEL_BTN_REC = 13
};

/* encoder ROLES (not matrix ids). The input glue turns the matrix encoders
 * into roles through panel_enc(EN_*) (panel.c: SELECT 0, ALGORITHM 1,
 * PRESETS 6, KNOB 1..4 = 2..5 in PANEL_DEFAULT, and the calibrated table). */
enum {
    EASEL_ENC_SELECT = 0,
    EASEL_ENC_ALGO = 1,
    EASEL_ENC_KNOB1 = 2,
    EASEL_ENC_KNOB2 = 3,
    EASEL_ENC_KNOB3 = 4,
    EASEL_ENC_KNOB4 = 5,
    EASEL_ENC_PRESETS = 6
};

typedef enum {
    EASEL_UI_PAGE_SPLASH = 0,        /* boot screen: 1.8 s or the first input */
    EASEL_UI_PAGE_208C,              /* 1: oscillators, folder, LPGs          */
    EASEL_UI_PAGE_ENV,               /* 2: envelope, pulser, random, inverter */
    EASEL_UI_PAGE_SEQKB,             /* 3: sequencer, keyboard, arpeggiator   */
    EASEL_UI_PAGE_PATCH,             /* 4: the virtual patch matrix           */
    EASEL_UI_PAGE_SCOPE,             /* 5: oscilloscope                       */
    EASEL_UI_PAGE_SYS,               /* 6: slots, MIDI, clock, calibrate      */
    EASEL_UI_PAGE_DELAY,             /* 7: the delay effect                   */
    EASEL_UI_MODAL_LOAD,             /* SAVE tap: slot browser                */
    EASEL_UI_MODAL_SAVE,             /* SAVE hold: save dialog                */
    EASEL_UI_MODAL_CAL,              /* HOME hold: ADC / touch trim           */
    EASEL_UI_PAGE_COUNT
} easel_ui_page_t;

#define EASEL_UI_PAGE_FIRST EASEL_UI_PAGE_208C
#define EASEL_UI_PAGE_LAST  EASEL_UI_PAGE_DELAY
#define EASEL_UI_SLOTS 32u
#define EASEL_UI_SLOT_AUTOSAVE 31u
#define EASEL_SPLASH_MS 1800u        /* the splash ends on its own after this */
#define EASEL_FOOT_MS 1200u          /* the "NAME VALUE" footer stays this long */

/* --- the control table: one row per parameter; it drives editing, drawing,
 * the value footer and the tests from one source --- */
enum {
    P_NONE = 0,
    P_OSC_COARSE, P_TIMBRE, P_FM, P_MORPH, P_LPG1_LVL, P_LPG2_LVL,
    P_OSC_FINE, P_OSC_WAVE, P_SYMM, P_WF_OFFSET, P_MOD_FREQ, P_MOD_DEST, P_LPG1_CUT, P_LPG2_CUT,
    P_ENV_ATT, P_ENV_DEC, P_PUL_RATE, P_RND_RATE, P_INV_AMT, P_RND_LEVEL,
    P_ENV_MODE, P_CLK_SRC, P_RND_MODE, P_INV_B,
    P_SEQ_N, P_STEP1, P_STEP2, P_STEP3, P_STEP4, P_STEP5,
    P_SEQ_MODE, P_PORTA, P_PRESS, P_ARP_MODE, P_ARP_OCT, P_ARP_GATE,
    P_SC_CH, P_SC_TB, P_SC_VZ,
    P_PB_SRC, P_PB_DST, P_PB_AMT, P_PB_FINE, P_PB_TOG,
    P_SLOT, P_AUTOSAVE, P_MIDI_CH, P_CLK_DIV, P_SPR_MIX, P_SPR_DEC, P_SPR_DAMP, P_SPR_PREDLY,
    P_DELAY_TIME, P_DELAY_FEEDBACK, P_DELAY_MIX, P_DELAY_SYNC, P_DELAY_DIV, P_DELAY_DAMP,
    P_COUNT
};
enum { EASEL_FMT_PCT, EASEL_FMT_INT, EASEL_FMT_NAME, EASEL_FMT_MS, EASEL_FMT_ST,
       EASEL_FMT_HZ, EASEL_FMT_CENT, EASEL_FMT_MIDICH, EASEL_FMT_SLOT, EASEL_FMT_PBSRC,
       EASEL_FMT_PBDST, EASEL_FMT_SIGNED, EASEL_FMT_RAWPC };
extern const char *const easel_src_n[EASEL_PATCH_SRC_COUNT];
extern const char *const easel_dst_n[EASEL_PATCH_DST_COUNT];
#define EASEL_CTL_ACCEL 1u           /* a wide value knob: fast turns multiply */

typedef struct {
    uint8_t id, fmt, flags;
    const char *name;                /* <= 8 characters (AF_S cell label) */
    int32_t min, max, step;
    const char *const *names;        /* EASEL_FMT_NAME: one string per value */
} easel_ctl_t;

/* SYS page rows: a table parameter, or an action */
enum { EASEL_ACT_LOAD = 100, EASEL_ACT_SAVE = 101, EASEL_ACT_CAL = 102 };
#define EASEL_SYS_ROWS 12u

typedef struct {
    easel_ui_page_t page;
    uint8_t  edit;                   /* EDIT held (shift layer)             */
    uint8_t  cursor_src;             /* patchbay selected source (0..10)    */
    uint8_t  cursor_dst;             /* patchbay selected destination (0..10) */
    uint8_t  preset_slot;            /* selected slot (0..31)               */
    uint8_t  preset_scroll;          /* slot browser: first visible row     */
    uint8_t  dirty;                  /* working patch differs from the slot */
    uint8_t  autosave_pending;       /* main loop: write the autosave       */
    uint8_t  save_pending;           /* main loop: write the selected slot  */
    uint8_t  load_pending;           /* main loop: load the selected slot   */
    uint8_t  autosave_on;            /* SYS: idle autosave enabled (default 1) */
    uint8_t  sys_row;                /* SYS page row                        */
    uint8_t  master_focus;           /* GLO held: SELECT turns the master   */
    uint8_t  scope_ch;               /* 0 = L, 1 = R, 2 = folded            */
    uint8_t  scope_tb;               /* scope timebase 0..3 (1x .. 8x)      */
    uint8_t  scope_vz;               /* scope vertical zoom 0..3 (1.0x..2.5x) */
    int8_t   oct;                    /* key octave shift (-2..+2)           */
    int8_t   plate_sel;              /* shifted key plate selection, -1 none */
    uint8_t  press[27];              /* most recent pressure per note key   */
    uint32_t held_keys;              /* bit per downed note key (0..26)     */
    uint8_t  key_note[27];           /* the note each held key started (0..127) */
    uint32_t plate_keys;             /* held keys that started as an EDIT plate */
    uint16_t frames;                 /* UI frame counter                    */
    uint32_t last_activity_ms;       /* autosave idle clock                 */
    uint32_t last_autosave_ms;
    uint32_t restore_ms;             /* 'restored slot N' shown until       */
    uint32_t saved_ms;               /* 'saved slot N' shown until          */
    uint8_t  banner_slot;            /* slot number of the banner message   */
    uint32_t btn_t0[14];             /* press time of each button           */
    uint32_t btn_held[14];
    /* V1 */
    uint32_t splash_until;           /* 0 = not armed yet (the first tick arms it) */
    uint8_t  resume_page;            /* page after the splash (the autosave's page) */
    uint16_t btn_swallow;            /* buttons whose press ended the splash: the release is ignored */
    uint32_t key_swallow;            /* the same for note keys */
    uint8_t  last_param;             /* the last changed parameter (P_*) */
    uint32_t foot_until;             /* its footer is shown until this ms */
    uint8_t  dirty_strips;           /* bit per 240x80 strip that must be redrawn */
    uint8_t  enc_hist[8];            /* ms since each role's last detent (acceleration) */
    uint32_t enc_t[8];               /* ms of each role's last detent */
    int8_t   patch_acc;              /* PATCH toggle: net detents toward connect / disconnect */
    int16_t  patch_last[EASEL_PATCH_SRC_COUNT][EASEL_PATCH_DST_COUNT];   /* a cable's amount before it was cut (Q15 >> 1) */
    uint32_t clk_seen;               /* engine clk.count last frame (PLAY blink) */
    uint32_t clk_blink_until;
    int32_t  scope[128];             /* rolling waveform window             */
    uint16_t scope_n;
    uint8_t  led[EASEL_UI_LEDS];     /* EASEL_LED_* echoed to fm1_led* by the main loop */
} easel_ui_state_t;

/* --- API --- */
extern void easel_ui_init(easel_ui_state_t *ui);
extern void easel_ui_tick(easel_ui_state_t *ui, easel_engine_state_t *eng, uint32_t ms);
extern void easel_ui_handle_encoder(easel_ui_state_t *ui, easel_engine_state_t *eng,
                                    uint8_t enc, int8_t delta, uint32_t ms);
extern void easel_ui_handle_button(easel_ui_state_t *ui, easel_engine_state_t *eng,
                                   uint8_t btn, uint8_t down, uint32_t ms);
extern void easel_ui_handle_key(easel_ui_state_t *ui, easel_engine_state_t *eng,
                                uint8_t key, uint8_t down, uint16_t pressure);
extern void easel_ui_leds(easel_ui_state_t *ui, const easel_engine_state_t *eng, uint32_t ms);

/* control table access (UI, draw, tests) */
extern const easel_ctl_t *easel_ui_ctl(uint8_t id);
extern uint8_t easel_ui_page_param(uint8_t page, uint8_t edit, uint8_t slot);   /* slot 0..5, P_NONE if none */
extern uint8_t easel_ui_sys_row_id(uint8_t row);
extern int32_t easel_ui_param_get(const easel_ui_state_t *ui, const easel_engine_state_t *eng, uint8_t id);
extern void easel_ui_param_adj(easel_ui_state_t *ui, easel_engine_state_t *eng, uint8_t id,
                               int32_t delta, uint32_t ms);
extern void easel_ui_param_text(char *d, const easel_ui_state_t *ui, const easel_engine_state_t *eng, uint8_t id);
extern int32_t easel_ui_accel(easel_ui_state_t *ui, uint8_t role, int32_t s, int32_t range, uint32_t ms);

#endif /* EASEL_UI_H */
