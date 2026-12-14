/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Datzes Easal V1 UI - FM-1 hardware glue for the UI state machine.
 * Target only (included by easel_main.c after fm1_input.h): reads the
 * encoders / buttons / note keys / MASTER pot, maps pressed-key pressure
 * through the fm1_input analog hooks and feeds easel_ui_handle_*().
 *
 * Encoders are read by ROLE, never by raw matrix index: easel_panel_enc()
 * is the Easel twin of panel.c panel_enc(): role -> physical encoder with a
 * direction, laid out like PANEL_DEFAULT (SELECT 0, ALGORITHM 1, PRESETS 6,
 * KNOB 1..4 = 2..5). panel.c itself pulls in Felucca's palette / settings
 * code, so it is not part of this TU.
 *
 * The pressure ADC returns 1023 open, falling as the pill is pressed, so
 * pressure = 1023 - v lands 0 (open) .. 1023 (hard).
 */
#include "easel_ui.h"

/* role (EASEL_ENC_*) -> physical matrix encoder; dir: +1 = clockwise is + */
static const struct { uint8_t phys; int8_t dir; } easel_panel_enc_tab[7] = {
    {0, 1},     /* SELECT */
    {1, 1},     /* ALGORITHM */
    {2, 1},     /* KNOB 1 */
    {3, 1},     /* KNOB 2 */
    {4, 1},     /* KNOB 3 */
    {5, 1},     /* KNOB 4 */
    {6, 1},     /* PRESETS */
};

static int32_t easel_panel_enc(uint32_t role)       /* steps of a role, + = clockwise */
{
    return fm1_enc_take(easel_panel_enc_tab[role].phys) * easel_panel_enc_tab[role].dir;
}

/* per-note-key pressure, 0..1023 (1023 = hard); written by the FM1 hook
 * macros (easel_main.c) and read by easel_ui_draw.c for the CAL page */
uint16_t easel_press_raw[27];
static uint16_t master_last;
uint32_t ui_last_notes;

void easel_ui_input_analog(uint32_t col, uint32_t rowbit, uint32_t v, uint32_t driven)
{
    int32_t k;
    (void)driven;
    if (rowbit != 3u && rowbit != 4u)
        return;
    k = FM1_KEYMAP[rowbit][col];
    if (k >= 14 && k <= 40)
        easel_press_raw[k - 14] = (uint16_t)((v > 1023u ? 1023u : v) < 1023u ? 1023u - v : 0u);
}

void easel_ui_input_probe(uint32_t col, uint32_t v, uint32_t pressed)
{
    int32_t k;
    (void)pressed;
    if (col >= FM1_PROBE_COLS)
        return;
    k = FM1_KEYMAP[2][col];                         /* the PA6 top row */
    if (k >= 14 && k <= 40) {
        uint32_t p = v < 1023u ? 1023u - v : 0u;    /* 0 (open)..1023 (hard) */
        if (p > easel_press_raw[k - 14])
            easel_press_raw[k - 14] = (uint16_t)p;
    }
}

/* the dim / breathing glow of LED id (button 0..13 or key 14..40): the same
 * matrix lookup as fm1_led_key, into fm1_led_dim[] / fm1_led_breath[] */
static void easel_led_glow(uint32_t id, int dim, int breath)
{
    uint32_t p, r;
    for (p = 0; p < FM1_NCOL; p++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][p] == (int8_t)id) {
                if (dim) fm1_led_dim[p] |= (uint8_t)(1u << r);
                else     fm1_led_dim[p] &= (uint8_t)~(1u << r);
                if (breath) fm1_led_breath[p] |= (uint8_t)(1u << r);
                else        fm1_led_breath[p] &= (uint8_t)~(1u << r);
            }
}

void easel_ui_input_init(void)
{
    fm1_an.drive = 1;                               /* velocity/pressure rows driven hard */
    fm1_an.probe = 1;                               /* the PA10 probe phase (top row) */
    fm1_an.con = (uint16_t)FM1_ADC_CON(7, 2);       /* the MASTER pot slot */
}

void easel_ui_input_poll(easel_ui_state_t *ui, easel_engine_state_t *eng, uint32_t ms)
{
    uint32_t i, pe, re, prev, pot;
    int32_t s;

    for (i = 0; i < 7u; i++) {                      /* by role, through the panel table */
        s = easel_panel_enc(i);
        if (s < -127) s = -127; else if (s > 127) s = 127;
        if (s)
            easel_ui_handle_encoder(ui, eng, (uint8_t)i, (int8_t)s, ms);
    }

    pe = fm1_input_edges(&re);
    for (i = 0; i < 14u; i++) {
        if (pe & (1u << i))
            easel_ui_handle_button(ui, eng, (uint8_t)i, 1, ms);
        if (re & (1u << i))
            easel_ui_handle_button(ui, eng, (uint8_t)i, 0, ms);
    }

    /* note keys: press edges go down (with this key's latest pressure),
     * and a key that was held but is open again goes up */
    prev = ui_last_notes;
    pe = fm1_input_note_edges();
    for (i = 0; i < 27u; i++) {
        if (pe & (1u << i))
            easel_ui_handle_key(ui, eng, (uint8_t)i, 1, easel_press_raw[i]);
        if ((prev & (1u << i)) && !(fm1_in.notes & (1u << i)))
            easel_ui_handle_key(ui, eng, (uint8_t)i, 0, 0);
    }
    ui_last_notes = fm1_in.notes;

    /* MASTER pot -> output level (a pot motion overrides the GLO fine-trim) */
    pot = (uint32_t)fm1_an.master & 1023u;
    if (pot > master_last + 4u || pot + 4u < master_last)
        easel_engine_master_set((int32_t)((uint32_t)pot * 32767u / 1023u));
    master_last = pot;

    /* the ui state's last_activity stamp for key events was deferred; settle
     * it now so the 5 s autosave idle clock is measured from real activity */
    if (ui->last_activity_ms == 0u)
        ui->last_activity_ms = ms;
}
