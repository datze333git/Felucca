/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * V1 polish: walks every row of the control table on every page and layer
 * (the value changes, a footer and a redraw follow), the PRESETS page
 * select, knob acceleration, the PATCH cable toggle and its detent
 * threshold, the ENV EDIT osc wave knob, ADDR jumps, plate keys and a
 * clean EDIT release.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_ui.c"

static easel_ui_state_t ui;
static easel_engine_state_t *E;

static void fresh(void)
{
    easel_engine_cfg_t cfg;
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    E = easel_engine_state();
    easel_ui_init(&ui);
    easel_ui_tick(&ui, E, 100);
    easel_ui_tick(&ui, E, 100 + EASEL_SPLASH_MS);
}

static const uint8_t ROLE[6] = { EASEL_ENC_SELECT, EASEL_ENC_ALGO, EASEL_ENC_KNOB1,
                                 EASEL_ENC_KNOB2, EASEL_ENC_KNOB3, EASEL_ENC_KNOB4 };

/* every mapped slot of every knob page and layer moves its value, in at least one direction */
static void test_table_walk(void)
{
    uint32_t page, layer, slot, seen[P_COUNT] = { 0 };
    for (page = EASEL_UI_PAGE_208C; page <= EASEL_UI_PAGE_DELAY; page++)
        for (layer = 0; layer < 2u; layer++)
            for (slot = 0; slot < 6u; slot++) {
                uint8_t id = easel_ui_page_param((uint8_t)page, (uint8_t)layer, (uint8_t)slot);
                int32_t before, after;
                uint32_t t = 10000u + (uint32_t)(page * 1000 + layer * 100 + slot * 10) * 100u;
                if (id == P_NONE || id == P_PB_TOG)
                    continue;
                fresh();
                ui.page = (easel_ui_page_t)page;
                ui.edit = (uint8_t)layer;
                if (id == P_PB_AMT || id == P_PB_FINE)
                    easel_patchbay_set(&E->pb, ui.cursor_src, ui.cursor_dst, 1000);
                before = easel_ui_param_get(&ui, E, id);
                easel_ui_handle_encoder(&ui, E, ROLE[slot], 1, t);
                after = easel_ui_param_get(&ui, E, id);
                if (after == before) {                          /* at its top: try the other way */
                    easel_ui_handle_encoder(&ui, E, ROLE[slot], -1, t + 500);
                    after = easel_ui_param_get(&ui, E, id);
                }
                if (after == before)
                    printf("FAIL page %u layer %u slot %u param %u (%s) did not move\n",
                           (unsigned)page, (unsigned)layer, (unsigned)slot, id, easel_ui_ctl(id)->name),
                    easel_test_failures++;
                CHECKEQ(ui.last_param, id, "the footer follows the changed parameter");
                CHECK(ui.foot_until > t, "footer armed");
                CHECKEQ(ui.dirty_strips, 7, "all strips redrawn");
                seen[id] = 1;
            }
    /* every parameter the table lists is reachable from a page, the SYS rows or the scope */
    {
        uint32_t r;
        for (r = 0; r < EASEL_SYS_ROWS; r++)
            if (easel_ui_sys_row_id((uint8_t)r) < P_COUNT)
                seen[easel_ui_sys_row_id((uint8_t)r)] = 1;
        seen[P_PB_TOG] = 1;                                     /* tested below */
        for (r = 1; r < P_COUNT; r++)
            if (!seen[r])
                printf("FAIL parameter %u (%s) is not reachable from any page\n", (unsigned)r, easel_ui_ctl((uint8_t)r)->name),
                easel_test_failures++;
    }
}

/* the ENV page's edit layer ALGO slot is the principal osc wave now
 * (TRI / SINE / SQUARE); the P_CLK_SRC it replaced stays on the SYS page */
static void test_osc_wave_knob(void)
{
    fresh();
    ui.page = EASEL_UI_PAGE_ENV;
    ui.edit = 1;
    CHECKEQ(easel_ui_page_param(EASEL_UI_PAGE_ENV, 1, 1), P_OSC_WAVE, "ENV EDIT ALGO is the osc wave");
    CHECKEQ(E->osc.wave, 0, "the engine starts on triangle");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, 1, 20000);
    CHECKEQ(E->osc.wave, 1, "ALGO +1: triangle -> sine");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, 1, 20100);
    CHECKEQ(E->osc.wave, 2, "sine -> square");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, 1, 20200);
    CHECKEQ(E->osc.wave, 2, "square clamps (TRI / SINE / SQUARE only)");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, -1, 20300);
    CHECKEQ(E->osc.wave, 1, "and back down");
    CHECKEQ(easel_ui_sys_row_id(5), P_CLK_SRC, "the clock source stays reachable on the SYS page");
}

static void test_pages_accel(void)
{
    uint32_t i, t;
    int32_t a, b;

    /* PRESETS visits all seven pages, one per detent, and stays on the ends */
    fresh();
    for (i = 0; i < 6u; i++) {
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_PRESETS, 1, 1000 + i * 300);
        CHECKEQ(ui.page, EASEL_UI_PAGE_208C + 1 + i, "PRESETS +1 = next page");
    }
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_PRESETS, 5, 5000);
    CHECKEQ(ui.page, EASEL_UI_PAGE_DELAY, "no wrap at page 7");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_PRESETS, -100, 6000);
    CHECKEQ(ui.page, EASEL_UI_PAGE_SYS, "a big turn is still one page per call");
    for (i = 0; i < 8u; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_PRESETS, -1, 6100 + i * 200);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "no wrap at page 1");

    /* acceleration: 1 detent per 100 ms = x1; 12 detents in 120 ms (10 ms each) >= x4 */
    fresh();
    a = E->wf_drive;
    for (i = 0; i < 6u; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, 1, 2000 + i * 100);
    CHECKEQ(E->wf_drive - a, 6 * 512, "slow turn: one step per detent (x1)");
    b = E->wf_drive;
    for (i = 0; i < 12u; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, 1, 5000 + i * 10);
    CHECK(E->wf_drive - b >= 12 * 512 * 2, "a fast flick is multiplied");
    CHECK(E->wf_drive - b >= 4 * 512 * 6, "12 detents in 120 ms reach >= x4 on the later ones");
    /* a cursor / list parameter is never accelerated */
    fresh();
    ui.page = EASEL_UI_PAGE_PATCH;
    for (i = 0; i < 5u; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, 1, 7000 + i * 5);
    CHECKEQ(ui.cursor_src, 5, "the patch cursor moves one per detent, even when fast");
    fresh();
    ui.page = EASEL_UI_PAGE_ENV;
    ui.edit = 1;
    for (t = 0; t < 4u; t++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, 1, 8000 + t * 5);
    CHECKEQ(E->env_mode, 2, "a name list steps once per detent and clamps");
}

static void test_patch_toggle(void)
{
    uint8_t s = EASEL_PATCH_SRC_SEQ_CV, d = EASEL_PATCH_DST_OSC_FM;
    fresh();
    ui.page = EASEL_UI_PAGE_PATCH;
    ui.cursor_src = s;
    ui.cursor_dst = d;
    easel_patchbay_clear(&E->pb);

    /* one stray click connects nothing: the threshold is two detents */
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, 1, 1000);
    CHECKEQ(easel_patchbay_get(&E->pb, s, d), 0, "a single click does not connect");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, 1, 1100);
    CHECKEQ(easel_patchbay_get(&E->pb, s, d), 32767, "the second detent connects at full amount");

    /* turn left past the threshold: cut (amount 0) and remember the amount */
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB1, -3, 2000);        /* a chosen amount first */
    {
        int32_t amt = easel_patchbay_get(&E->pb, s, d);
        CHECK(amt != 0 && amt != 32767, "KNOB1 sets an amount");
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, -1, 3000);
        CHECKEQ(easel_patchbay_get(&E->pb, s, d), amt, "one left click changes nothing");
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, -1, 3100);
        CHECKEQ(easel_patchbay_get(&E->pb, s, d), 0, "two left clicks cut the cable (amount 0 = not connected)");
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, 1, 4000);
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, 1, 4100);
        CHECK(easel_patchbay_get(&E->pb, s, d) == (amt / 2) * 2, "connecting again restores the last amount");
    }
    /* a click and a reversal cancel out */
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, -1, 5000);
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, 1, 5100);
    CHECK(easel_patchbay_get(&E->pb, s, d) != 0, "left then right leaves the cable alone");

    /* the cursor wraps nowhere past its ends */
    ui.cursor_src = EASEL_PATCH_SRC_COUNT - 1;
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, 3, 6000);
    CHECKEQ(ui.cursor_src, EASEL_PATCH_SRC_COUNT - 1, "the source cursor clamps");
}

static void test_keys_edit(void)
{
    /* EDIT + keys 0..4 in ADDR mode jump to a step; no note */
    fresh();
    ui.page = EASEL_UI_PAGE_SEQKB;
    easel_seq_5step_set_mode(&E->seq, EASEL_SEQ_MODE_ADDR);
    easel_ui_handle_button(&ui, E, EASEL_BTN_EDIT, 1, 1000);
    easel_ui_handle_key(&ui, E, 3, 1, 0);
    CHECKEQ(E->seq.pos, 3, "EDIT + key 3 jumps to step 3 (ADDR)");
    CHECKEQ(E->kb.nnotes, 0, "...and plays no note");
    easel_ui_handle_key(&ui, E, 3, 0, 0);
    easel_ui_handle_button(&ui, E, EASEL_BTN_EDIT, 0, 1100);

    /* a plate key released after EDIT was let go: no stuck note */
    fresh();
    easel_ui_handle_button(&ui, E, EASEL_BTN_EDIT, 1, 2000);
    easel_ui_handle_key(&ui, E, 2, 1, 0);
    CHECKEQ(E->kb.nnotes, 1, "an EDIT plate key plays");
    easel_ui_handle_button(&ui, E, EASEL_BTN_EDIT, 0, 2100);
    CHECKEQ(ui.edit, 0, "EDIT released");
    CHECKEQ(E->kb.nnotes, 1, "releasing EDIT does not drop the key's note");
    easel_ui_handle_key(&ui, E, 2, 0, 0);
    CHECKEQ(E->kb.nnotes, 0, "the plate key's release removes its own note");
    CHECKEQ(E->kb.gate, 0, "no stuck gate");
    CHECKEQ(ui.plate_sel, -1, "no stuck plate selection");

    /* two keys, release the older: the newer keeps sounding */
    fresh();
    easel_ui_handle_key(&ui, E, 0, 1, 0);
    easel_ui_handle_key(&ui, E, 4, 1, 0);
    easel_ui_handle_key(&ui, E, 0, 0, 0);
    CHECKEQ(E->kb.pitch_q8, (53 + 4) << 8, "the held key's pitch stays");
    CHECKEQ(E->kb.gate, 1, "the gate stays");
}

int main(void)
{
    test_table_walk();
    test_osc_wave_knob();
    test_pages_accel();
    test_patch_toggle();
    test_keys_edit();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ui pages test complete\n");
    return 0;
}
