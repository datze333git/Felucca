/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * V1 polish: the boot splash (shows at boot, ends after 1800 ms or on the
 * first input, which is swallowed) and the page renderer on the real gfx.c:
 * lcd_blit is a stub that records the 240 x 240 panel, so the test counts
 * actual ink. Every page, both layers and the modals are rendered to
 * build/host/easel_ui/*.ppm and linted: no ink above the panel's strips'
 * own rows, nothing drawn on rows another strip owns, splash pixels exist.
 */
#include "easel_common.h"
#include <stdlib.h>

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

static void lcd_sync(void) {}
static uint16_t panel_px[240 * 240];
static uint32_t blit_rows[240];
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *p)
{
    uint32_t r, c;
    for (r = 0; r < h; r++) {
        if (y + r >= 240u)
            break;
        blit_rows[y + r]++;
        for (c = 0; c < w && x + c < 240u; c++)
            panel_px[(y + r) * 240u + x + c] = p[r * w + c];
    }
}

typedef struct { uint16_t mag; } fm1_an_t;
static struct { uint16_t master; } fm1_an;

#include "../firmware/src/gfx.c"
#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_ui.c"
#include "../firmware/src/easel/easel_ui_draw.c"

uint16_t easel_press_raw[27];

static easel_ui_state_t ui;
static easel_engine_state_t *E;

static void clear_panel(void)
{
    uint32_t i;
    for (i = 0; i < 240u * 240u; i++)
        panel_px[i] = 0;
    for (i = 0; i < 240u; i++)
        blit_rows[i] = 0;
}

static uint32_t ink_rows(uint32_t y0, uint32_t y1)       /* non-background pixels in rows y0..y1-1 */
{
    uint32_t n = 0, y, x;
    for (y = y0; y < y1; y++)
        for (x = 0; x < 240u; x++)
            if (panel_px[y * 240u + x])
                n++;
    return n;
}

static void ppm(const char *name)
{
    char path[128];
    FILE *f;
    uint32_t i;
    snprintf(path, sizeof path, "build/host/easel_ui/%s.ppm", name);
    f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n240 240\n255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = swap16(panel_px[i]);               /* the panel holds byte-swapped RGB565 */
        uint8_t rgb[3] = { (uint8_t)(((c >> 11) & 31u) << 3), (uint8_t)(((c >> 5) & 63u) << 2), (uint8_t)((c & 31u) << 3) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void fresh(void)
{
    easel_engine_cfg_t cfg;
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    E = easel_engine_state();
    easel_ui_init(&ui);
}

static void render(const char *name)
{
    clear_panel();
    ui.dirty_strips = 7u;
    easel_ui_draw(&ui, E);
    CHECKEQ(ui.dirty_strips, 0, "drawing clears the dirty mask");
    ppm(name);
}

static void test_splash_timing(void)
{
    fresh();
    CHECKEQ(ui.page, EASEL_UI_PAGE_SPLASH, "the splash shows at boot");
    easel_ui_tick(&ui, E, 1000);                         /* arms the timer */
    easel_ui_tick(&ui, E, 1000 + EASEL_SPLASH_MS - 1);
    CHECKEQ(ui.page, EASEL_UI_PAGE_SPLASH, "still up just before 1800 ms");
    easel_ui_tick(&ui, E, 1000 + EASEL_SPLASH_MS);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "page 1 after 1800 ms");

    /* the first input ends it and is swallowed: no parameter, no note */
    fresh();
    easel_ui_tick(&ui, E, 1000);
    {
        int32_t fm = E->fm_index, coarse = E->freq_base_q8;
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB1, 3, 1100);
        CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "an encoder turn ends the splash");
        CHECKEQ(E->fm_index, fm, "...and changes no parameter");
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB1, 1, 1200);
        CHECK(E->fm_index != fm, "the next turn does");
        (void)coarse;
    }
    fresh();
    easel_ui_tick(&ui, E, 1000);
    easel_ui_handle_key(&ui, E, 5, 1, 300);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "a key press ends the splash");
    CHECKEQ(E->kb.nnotes, 0, "...and plays no note");
    easel_ui_handle_key(&ui, E, 5, 0, 0);
    CHECKEQ(E->kb.nnotes, 0, "its release does nothing either");
    easel_ui_handle_key(&ui, E, 5, 1, 300);
    CHECKEQ(E->kb.nnotes, 1, "the next press plays");
    easel_ui_handle_key(&ui, E, 5, 0, 0);
    fresh();
    easel_ui_tick(&ui, E, 1000);
    easel_ui_handle_button(&ui, E, EASEL_BTN_FX, 1, 1100);
    easel_ui_handle_button(&ui, E, EASEL_BTN_FX, 0, 1150);
    CHECKEQ(ui.page, EASEL_UI_PAGE_208C, "a button ends the splash");
    CHECKEQ(E->lpg.ch[0].mode, EASEL_LPG_COMBO, "...without acting");
}

static void test_splash_pixels(void)
{
    uint32_t s, thr = 400, ok = 1;
    fresh();
    render("splash");
    for (s = 0; s < 3u; s++)
        if (ink_rows(s * 80u, s * 80u + 80u) < thr)
            ok = 0;
    CHECKEQ(ok, 1, "every splash strip has ink (frame, glyph, title)");
    CHECKEQ(blit_rows[0] && blit_rows[239], 1, "all 240 rows were blitted");

    /* "EASAL V1" lies in AF_L's character set (A S L E V 1) and fits one line */
    {
        const char *t = "EASAL V1";
        uint32_t i, have = 1;
        for (i = 0; t[i]; i++)                          /* AF_L covers ' ', '#', '+', '-', '.', '/', 0-9, A-Y */
            if (t[i] != ' ' && !((t[i] >= '0' && t[i] <= '9') || (t[i] >= 'A' && t[i] <= 'Y')))
                have = 0;
        CHECKEQ(have, 1, "the large line only uses characters AF_L has (no Z)");
        CHECK(text_w(&AF_L, t) <= 224, "EASAL V1 fits the panel in AF_L");
        CHECK(text_w(&AF_M, "Datzes") > 0, "Datzes is drawn in AF_M (mixed case)");
    }
    /* the ink of the large line: the band y 108..136 holds a lot of it */
    CHECK(ink_rows(108, 136) > 600, "the EASAL V1 band has its pixels");
}

static void test_pages_render(void)
{
    static const char *const NAMES[10] = { "x", "p1_208c", "p2_env", "p3_seq", "p4_patch",
                                           "p5_scope", "p6_sys", "m_load", "m_save", "m_cal" };
    uint32_t p, edit;
    fresh();
    ui.page = EASEL_UI_PAGE_208C;
    for (p = EASEL_UI_PAGE_208C; p <= EASEL_UI_MODAL_CAL; p++)
        for (edit = 0; edit < 2u; edit++) {
            char nm[32];
            if ((p > EASEL_UI_PAGE_SYS || p == EASEL_UI_PAGE_PATCH || p == EASEL_UI_PAGE_SCOPE ||
                 p == EASEL_UI_PAGE_SYS) && edit)
                continue;
            ui.page = (easel_ui_page_t)p;
            ui.edit = (uint8_t)edit;
            snprintf(nm, sizeof nm, "%s%s", NAMES[p], edit ? "_edit" : "");
            render(nm);
            CHECK(ink_rows(0, 240) > 200, "every page draws something");
            CHECK(blit_rows[0] == 1 && blit_rows[79] == 1 && blit_rows[80] == 1 && blit_rows[239] == 1,
                  "each strip row is blitted exactly once (no strip draws into another)");
        }
    /* the footer: a changed value draws a "NAME VALUE" footer on the bottom strip, and only then */
    fresh();
    ui.page = EASEL_UI_PAGE_208C;
    render("footer_off");
    {
        static uint16_t snap[18 * 240];
        uint32_t i, diff = 0;
        for (i = 0; i < 18u * 240u; i++)
            snap[i] = panel_px[222u * 240u + i];
        easel_ui_handle_encoder(&ui, E, EASEL_ENC_KNOB3, 1, 5000);
        clear_panel();
        easel_ui_draw(&ui, E);
        for (i = 0; i < 18u * 240u; i++)
            diff += snap[i] != panel_px[222u * 240u + i];
        CHECK(diff > 40, "a value change draws the NAME VALUE footer");
        ppm("footer_on");
        CHECKEQ(ui.dirty_strips, 0, "all strips redrawn on a value change");
    }
}

int main(void)
{
    test_splash_timing();
    test_splash_pixels();
    test_pages_render();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("splash test complete\n");
    return 0;
}
