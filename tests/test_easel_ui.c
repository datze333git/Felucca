/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test of the V1 UI state machine (easel_ui.c) through its public
 * handlers: page navigation, the encoder / button / key mapping, patch
 * edits, dirty flag and the autosave / LED logic. No BSP, no drawing.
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
    easel_ui_tick(&ui, E, 100);                       /* arms the splash */
    easel_ui_tick(&ui, E, 100 + EASEL_SPLASH_MS);     /* ...and it ends on its own */
}

static void tap(uint8_t b, uint32_t t)
{
    easel_ui_handle_button(&ui, E, b, 1, t);
    easel_ui_handle_button(&ui, E, b, 0, t + 50);
}

static void test_knobs_pages(void)
{
    int32_t v;
    uint32_t i;

    fresh();
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "splash ends on page 1");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, 2, 1000);
    CHECKEQ(E->freq_base_q8, 2 << 8, "SELECT +2 semitones");
    CHECKEQ(ui.dirty, 1, "a knob turn dirties the patch");
    for (i = 0; i < 400; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, -1, 2000 + i * 100);
    CHECKEQ(E->freq_base_q8, -48 << 8, "coarse clamps at -48");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_ALGO, 1, 60000);
    CHECKEQ(E->wf_drive, 12288 + 512, "ALGO adds to the timbre");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB1, 3, 70000);
    CHECK(E->fm_index > 8192, "KNOB1 FM index");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, -1, 80000);
    CHECKEQ(E->lpg.ch[0].level, 32767 - 512, "KNOB3 LPG1 level");
    CHECKEQ(ui.last_param, P_LPG1_LVL, "the last changed parameter is remembered");
    CHECK(ui.foot_until > 80000, "the value footer is armed");
    CHECKEQ(ui.dirty_strips, 7, "every strip is marked for redraw");

    easel_ui_handle_encoder(&ui, E, EASEL_ENC_PRESETS, -1, 90000);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "no wrap below page 1");
    for (i = 0; i < 8; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_PRESETS, 1, 91000 + i);
    CHECKEQ(ui.page, EASEL_UI_PAGE_DELAY, "no wrap above page 7");

    ui.page = EASEL_UI_PAGE_208C;
    easel_ui_handle_button(&ui, E, EASEL_BTN_EDIT, 1, 100000);
    CHECKEQ(ui.edit, 1, "EDIT held");
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, 5, 100100);
    CHECKEQ(E->osc_fine_c, 5, "EDIT + SELECT = fine tune");
    easel_ui_handle_button(&ui, E, EASEL_BTN_EDIT, 0, 100200);
    CHECKEQ(ui.edit, 0, "EDIT released");

    v = E->master;
    easel_ui_handle_button(&ui, E, EASEL_BTN_GLO, 1, 140000);
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, -1, 140100);
    CHECK(E->master < v, "GLO + SELECT trims the master");
    easel_ui_handle_button(&ui, E, EASEL_BTN_GLO, 0, 140200);
}

static void test_buttons_keys(void)
{
    fresh();
    tap(EASEL_BTN_FX, 110000);
    CHECKEQ(E->lpg.ch[0].mode, (EASEL_LPG_COMBO + 1) % 3, "FX cycles LPG1 mode");
    tap(EASEL_BTN_SCL, 111000);
    CHECKEQ(E->lpg.ch[1].mode, (EASEL_LPG_COMBO + 1) % 3, "SCL cycles LPG2 mode");
    tap(EASEL_BTN_ENV, 112000);
    CHECK(E->lpg.ch[0].struck || E->lpg.ch[1].struck, "ENV strikes the LPGs");
    tap(EASEL_BTN_ARP, 113000);
    CHECKEQ(E->kb.arp_mode, EASEL_ARP_UP, "ARP on -> UP");
    tap(EASEL_BTN_ARP, 113500);
    CHECKEQ(E->kb.arp_mode, EASEL_ARP_OFF, "ARP again -> off");
    tap(EASEL_BTN_SEQ, 114000);
    CHECKEQ(E->seq.running, 0, "SEQ stops the sequencer");
    tap(EASEL_BTN_PLAY, 115000);
    CHECKEQ(E->pulser.running, 0, "PLAY stops the pulser");
    tap(EASEL_BTN_PLAY, 115500);
    CHECKEQ(E->pulser.running, 1, "PLAY runs it again");

    easel_ui_handle_key(&ui, E, 0, 1, 0);
    CHECKEQ(E->kb.pitch_q8, 53 << 8, "key 0 = F3");
    easel_ui_handle_key(&ui, E, 0, 0, 0);
    tap(EASEL_BTN_OCTUP, 116000);
    easel_ui_handle_key(&ui, E, 0, 1, 0);
    CHECKEQ(E->kb.pitch_q8, (53 + 12) << 8, "OCT+ plays F3 + 12");
    tap(EASEL_BTN_OCTDN, 116100);               /* the octave changes while the key is held */
    easel_ui_handle_key(&ui, E, 0, 0, 0);
    CHECKEQ(E->kb.nnotes, 0, "the release removes the note the key started");
    CHECKEQ(E->kb.gate, 0, "gate closed");

    easel_ui_handle_key(&ui, E, 1, 1, 512);
    easel_ui_tick(&ui, E, 117000);
    CHECK(E->kb.pressure > 0, "held key pressure reaches the 218e CV");
    easel_ui_handle_key(&ui, E, 1, 0, 0);
}

static void test_modals_leds(void)
{
    uint32_t i;
    fresh();
    tap(EASEL_BTN_SAVE, 120000);
    CHECKEQ(ui.page, EASEL_UI_MODAL_LOAD, "SAVE tap -> LOAD page");
    for (i = 0; i < 5; i++)
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_SELECT, 1, 120100 + i * 100);
    CHECKEQ(ui.preset_slot, 5, "slot +/- 1 on the browser");
    tap(EASEL_BTN_PLAY, 121000);
    CHECKEQ(ui.load_pending, 1, "PLAY asks for a load");
    tap(EASEL_BTN_HOME, 122000);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "HOME leaves the modal");
    easel_ui_handle_button(&ui, E, EASEL_BTN_SAVE, 1, 123000);
    easel_ui_handle_button(&ui, E, EASEL_BTN_SAVE, 0, 123000 + HOLD_MS + 10);
    CHECKEQ(ui.page, EASEL_UI_MODAL_SAVE, "long SAVE -> SAVE page");
    tap(EASEL_BTN_SAVE, 125000);
    CHECKEQ(ui.save_pending, 1, "SAVE on the save page confirms");
    tap(EASEL_BTN_HOME, 126000);
    easel_ui_handle_button(&ui, E, EASEL_BTN_HOME, 1, 130000);
    easel_ui_leds(&ui, E, 130000);
    CHECKEQ(ui.led[EASEL_BTN_HOME], EASEL_LED_ON, "HOME held: the page LED until the cue");
    easel_ui_leds(&ui, E, 130000 + HOLD_CUE_MS);
    CHECKEQ(ui.led[EASEL_BTN_HOME], EASEL_LED_BREATH, "HOME held: the hold cue breathes");
    easel_ui_handle_button(&ui, E, EASEL_BTN_HOME, 0, 130000 + HOLD_MS + 10);
    CHECKEQ(ui.page, EASEL_UI_MODAL_CAL, "long HOME -> CALIBRATE");
    easel_ui_leds(&ui, E, 131000);
    CHECKEQ(ui.led[EASEL_BTN_HOME], EASEL_LED_OFF, "the CAL modal lights no page LED");
    tap(EASEL_BTN_HOME, 132000);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "HOME leaves CALIBRATE");
    easel_ui_handle_button(&ui, E, EASEL_BTN_HOME, 1, 133000);
    easel_ui_handle_button(&ui, E, EASEL_BTN_HOME, 0, 133000 + HOLD_MS + 10);
    CHECKEQ(ui.page, EASEL_UI_MODAL_CAL, "long HOME -> CALIBRATE again");
    tap(EASEL_BTN_PLAY, 134000);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "PLAY leaves CALIBRATE (the screen's hint)");

    fresh();
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB1, 1, 200000);
    easel_ui_tick(&ui, E, 200000 + IDLE_MS);
    CHECKEQ(ui.autosave_pending, 1, "autosave pending after 5 s idle");
    fresh();
    ui.autosave_on = 0;
    easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB1, 1, 200000);
    easel_ui_tick(&ui, E, 200000 + IDLE_MS);
    CHECKEQ(ui.autosave_pending, 0, "autosave off stays off");

    fresh();
    easel_ui_leds(&ui, E, 1000);
    CHECK(ui.led[EASEL_BTN_HOME] == EASEL_LED_ON, "HOME LED on page 1");
    easel_ui_handle_key(&ui, E, 3, 1, 0);
    easel_ui_leds(&ui, E, 1000);
    CHECK(ui.led[14 + 3] == EASEL_LED_ON, "a held key lights its LED");
    easel_ui_handle_key(&ui, E, 3, 0, 0);
}

int main(void)
{
    test_knobs_pages();
    test_buttons_keys();
    test_modals_leds();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ui test complete\n");
    return 0;
}
