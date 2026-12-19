/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Datzes Easal V1 UI - OLED rendering, 240 x 240 monochrome.
 * Target only (also built by the host splash / render tests): included
 * after lcd.c and gfx.c, so it uses the static canvas / text primitives
 * (cv_begin / cv_rect / cv_frame / cv_line / cv_text / text_w / cv_blit).
 *
 * The gfx canvas is at most 240 x 124, so a page is rendered in three
 * 240 x 80 strips. Every page is drawn in full-screen coordinates: cv_oy
 * shifts the strip, so the pages never think about strips. A per-strip
 * dirty mask (ui->dirty_strips) decides which strips are redrawn.
 *
 * Colours are fixed (white ink on black): the Felucca palette (ux.*) is not
 * initialised in the Easel build.
 */
#include "easel_ui.h"

#define EB_INK 0xFFFFu
#define EB_MID 0xBDF7u
#define EB_DIM 0x8410u
#define EB_BG  0x0000u

/* per-note pressure, written by easel_ui_input.c (the CAL page) */
extern uint16_t easel_press_raw[27];

static void ed_num(char *d, int32_t v)
{
    uint32_t x = v < 0 ? (uint32_t)(-v) : (uint32_t)v;
    char t[11];
    int32_t i = 0, j;
    if (v < 0) *d++ = '-';
    if (!x) t[i++] = '0';
    while (x) { t[i++] = (char)('0' + x % 10u); x /= 10u; }
    for (j = i - 1; j >= 0; j--) *d++ = t[j];
    *d = '\0';
}

static void ed_cat(char *d, const char *s)
{
    while (*d) d++;
    while ((*d++ = *s++)) ;
}

static int32_t ed_cx(const aafont_t *f, const char *s) { return (240 - text_w(f, s)) / 2; }

/* a page title and its right-hand tag, with the rule under it */
static void ed_title(const char *s, const char *right)
{
    cv_text(4, 6, &AF_S, s, EB_MID);
    if (right)
        cv_text(236 - text_w(&AF_S, right), 6, &AF_S, right, EB_DIM);
    cv_line(2, 21, 237, 21, EB_DIM);
}

/* "NAME VALUE" of the last changed parameter, 1.2 s, on every page */
static void ed_footer(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    char b[24];
    const easel_ctl_t *c;
    if (!ui->foot_until || ui->last_param == P_NONE)
        return;
    c = easel_ui_ctl(ui->last_param);
    cv_rect(0, 220, 240, 20, EB_BG);
    cv_line(2, 221, 237, 221, EB_DIM);
    cv_text(4, 224, &AF_S, c->name, EB_MID);
    easel_ui_param_text(b, ui, eng, ui->last_param);
    cv_text(236 - text_w(&AF_M, b), 222, &AF_M, b, EB_INK);
}

/* ------------------------------------------------------------------ */
/* splash: a double frame, corner ticks, a "208" sine-to-fold glyph from
 * lines, "Datzes" (AF_M: mixed case), "EASAL V1" (AF_L has no Z and no
 * lowercase: EASAL and V1 are all it needs) and the footer */
static const int8_t SPL_WAVE[24] = {            /* sine, folding back over the top from the middle */
    0, 6, 11, 15, 18, 19, 18, 15, 11, 6, 0, -6, -11, -15, -18, -19,
    -16, -10, -2, 8, 14, 8, -2, -10
};

static void ed_splash(void)
{
    int32_t i, x, y0 = 50;
    int32_t lw;
    const char *t1 = "EASAL V1";
    cv_frame(4, 4, 232, 232, EB_INK);
    cv_frame(8, 8, 224, 224, EB_DIM);
    for (i = 0; i < 4; i++) {                       /* corner ticks */
        int32_t cx = (i & 1) ? 236 : 4, cy = (i & 2) ? 236 : 4;
        int32_t dx = (i & 1) ? -12 : 12, dy = (i & 2) ? -12 : 12;
        cv_line(cx, cy + dy, cx + dx, cy + dy, EB_INK);
        cv_line(cx + dx, cy, cx + dx, cy + dy, EB_INK);
    }
    x = 36;                                         /* the glyph: 23 segments across 168 px */
    for (i = 0; i < 23; i++) {
        cv_line(x + i * 7, y0 + SPL_WAVE[i], x + (i + 1) * 7, y0 + SPL_WAVE[i + 1], EB_INK);
    }
    cv_line(x, y0, x + 23 * 7, y0, EB_DIM);         /* the zero line */
    cv_text(ed_cx(&AF_M, "Datzes"), 84, &AF_M, "Datzes", EB_INK);
    lw = text_w(&AF_L, t1);
    if (lw <= 216) {
        cv_text((240 - lw) / 2, 108, &AF_L, t1, EB_INK);
    } else {                                        /* two lines when one does not fit */
        cv_text(ed_cx(&AF_L, "EASAL"), 104, &AF_L, "EASAL", EB_INK);
        cv_text(ed_cx(&AF_L, "V1"), 142, &AF_L, "V1", EB_INK);
    }
    cv_line(36, 196, 204, 196, EB_DIM);
    cv_text(ed_cx(&AF_S, "208C . 218e   Felucca 1.8.2"), 206, &AF_S, "208C . 218e   Felucca 1.8.2", EB_MID);
}

/* ------------------------------------------------------------------ */
/* knob pages: six cells (2 x 3), label / value / bar; the table decides
 * what each cell is, so a parameter cannot be left unreachable */
static const char *const ED_ROLE[6] = { "SEL", "ALG", "K1", "K2", "K3", "K4" };
#define CELL_W 114
#define CELL_H 60

static void knob_cell(int32_t x, int32_t y, const char *role, uint8_t id,
                      const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    const easel_ctl_t *c = easel_ui_ctl(id);
    char b[24];
    int32_t v = easel_ui_param_get(ui, eng, id), span = c->max - c->min, bw;
    int32_t hot = ui->last_param == id && ui->foot_until;
    cv_frame(x, y, CELL_W, CELL_H, hot ? EB_INK : EB_DIM);
    cv_text(x + 5, y + 4, &AF_S, c->name, EB_MID);
    cv_text(x + CELL_W - 5 - text_w(&AF_S, role), y + 4, &AF_S, role, EB_DIM);
    easel_ui_param_text(b, ui, eng, id);
    cv_text(x + 5, y + 21, &AF_M, b, EB_INK);
    if (c->fmt != EASEL_FMT_NAME && c->fmt != EASEL_FMT_PBSRC && c->fmt != EASEL_FMT_PBDST &&
        span > 0) {                                 /* a bar: 0 at the left, or centred for signed values */
        bw = (int32_t)(((int64_t)(v - c->min) * (CELL_W - 12)) / span);
        cv_rect(x + 5, y + 46, CELL_W - 10, 5, EB_BG);
        cv_frame(x + 5, y + 46, CELL_W - 10, 5, EB_DIM);
        if (c->min < 0)
            cv_rect(x + 5 + (CELL_W - 12) / 2, y + 46, 1, 5, EB_MID);
        cv_rect(x + 6, y + 47, bw < 0 ? 0 : bw, 3, EB_INK);
    }
}

static void ed_knob_page(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    uint32_t k;
    for (k = 0; k < 6u; k++) {
        uint8_t id = easel_ui_page_param(ui->page, ui->edit, (uint8_t)k);
        if (id != P_NONE)
            knob_cell(4 + (int32_t)(k & 1u) * (CELL_W + 4), 26 + (int32_t)(k >> 1) * (CELL_H + 4),
                      ED_ROLE[k], id, ui, eng);
    }
}

/* five vertical step sliders: the active step filled, steps past the count dimmed */
static void slider5(const easel_ui_state_t *ui, const easel_engine_state_t *eng, int32_t y)
{
    uint32_t s;
    for (s = 0; s < 5u; s++) {
        int32_t x = 12 + (int32_t)s * 46, h = 40;
        int32_t v = eng->seq.cv[s] + 32768, fill = (v * h) >> 16;
        uint16_t col = s < eng->seq.nsteps ? EB_INK : EB_DIM;
        cv_frame(x, y, 36, h + 2, col);
        cv_rect(x + 1, y + 1, 34, h, EB_BG);
        cv_rect(x + 1, y + 1 + h - fill, 34, fill, s == eng->seq.pos && eng->seq.running ? EB_INK : EB_DIM);
        if (s < eng->seq.nsteps && s == eng->seq.pos)
            cv_frame(x - 2, y - 2, 40, h + 6, EB_INK);
    }
}

static void ed_page_208c(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    static const char *const LM[3] = { "LPF", "VCA", "COMBO" };
    char b[16] = "";
    ed_title(ui->edit ? "208C EDIT" : "208C", "1/7");
    ed_knob_page(ui, eng);
    ed_cat(b, LM[eng->lpg.ch[0].mode % 3u]);
    ed_cat(b, " ");
    ed_cat(b, LM[eng->lpg.ch[1].mode % 3u]);
    cv_text(ed_cx(&AF_S, b), 224, &AF_S, b, EB_DIM);
}

static void ed_page_env(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    ed_title(ui->edit ? "ENV PUL RND EDIT" : "ENV PUL RND", "2/7");
    ed_knob_page(ui, eng);
    cv_text(4, 224, &AF_S, eng->pulser.running ? "PULSER RUN" : "PULSER STOP", EB_DIM);
}

static void ed_page_seq(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    char b[24];
    uint32_t s;
    ed_title(ui->edit ? "SEQ KB ARP EDIT" : "SEQ KB ARP", "3/7");
    if (ui->edit) {
        ed_knob_page(ui, eng);
    } else {                                        /* step sliders; SEL = count, ALG + K1..K4 = steps 5, 1..4 */
        static const char *const SL[5] = { "K1", "K2", "K3", "K4", "ALG" };
        slider5(ui, eng, 40);
        for (s = 0; s < 5u; s++)
            cv_text(12 + (int32_t)s * 46 + 18 - text_w(&AF_S, SL[s]) / 2, 94, &AF_S, SL[s],
                    s < eng->seq.nsteps ? EB_MID : EB_DIM);
        cv_text(4, 116, &AF_S, "STEPS", EB_MID);
        ed_num(b, eng->seq.nsteps);
        cv_text(60, 112, &AF_M, b, EB_INK);
        cv_text(100, 116, &AF_S, easel_ui_ctl(P_SEQ_MODE)->names[eng->seq.mode % 3u], EB_MID);
        cv_text(4, 140, &AF_S, "ARP", EB_MID);
        cv_text(60, 140, &AF_S, easel_ui_ctl(P_ARP_MODE)->names[eng->kb.arp_mode % 6u], EB_INK);
        cv_text(4, 160, &AF_S, "PORTA", EB_MID);
        easel_ui_param_text(b, ui, eng, P_PORTA);
        cv_text(60, 160, &AF_S, b, EB_INK);
        cv_text(4, 180, &AF_S, "EDIT: MODE PORTA PRESS ARP OCT GATE", EB_DIM);
    }
    cv_text(4, 224, &AF_S, eng->seq.running ? "SEQ RUN" : "SEQ STOP", EB_DIM);
    if (eng->kb.arp_latch)
        cv_text(120, 224, &AF_S, "LATCH", EB_MID);
}

/* the 11 x 11 patch grid: a 16 px cell, an active cable a dot sized by amount
 * (hollow = negative), the cursor double-framed, a source row "breathing"
 * (inverted label) while its signal is non-zero. Only the active destination
 * is labelled in the top row: the other ten names would just clutter the
 * header (and they overlap at this cell pitch) */
#define MX0 30
#define MY0 40
#define MC  16
static void matrix11(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    uint32_t s, d;
    d = ui->cursor_dst;                             /* label the active destination only */
    cv_text(MX0 + (int32_t)d * MC + 8 - text_w(&AF_S, easel_dst_n[d]) / 2, 24, &AF_S,
            easel_dst_n[d], EB_INK);
    for (s = 0; s < EASEL_PATCH_SRC_COUNT; s++) {
        int32_t y = MY0 + (int32_t)s * MC;
        int32_t live = eng->src[s] > 1024 || eng->src[s] < -1024;
        if (live) {
            cv_rect(2, y + 1, 26, MC - 2, EB_INK);
            cv_text(4, y + 2, &AF_S, easel_src_n[s], EB_BG);
        } else {
            cv_text(4, y + 2, &AF_S, easel_src_n[s], s == ui->cursor_src ? EB_INK : EB_MID);
        }
        for (d = 0; d < EASEL_PATCH_DST_COUNT; d++) {
            int32_t x = MX0 + (int32_t)d * MC;
            int32_t amt = easel_patchbay_get(&eng->pb, (uint8_t)s, (uint8_t)d);
            int32_t mag = amt < 0 ? -amt : amt, r = 1 + (mag * 5) / 32768;
            cv_rect(x + 7, y + 7, 2, 2, EB_DIM);
            if (amt) {
                if (amt > 0) cv_rect(x + 8 - r, y + 8 - r, 2 * r, 2 * r, EB_INK);
                else         cv_frame(x + 8 - r, y + 8 - r, 2 * r, 2 * r, EB_INK);
            }
            if (s == ui->cursor_src && d == ui->cursor_dst) {
                cv_frame(x, y, MC, MC, EB_INK);
                cv_frame(x + 1, y + 1, MC - 2, MC - 2, EB_MID);
            }
        }
    }
}

static void ed_page_patch(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    char b[24] = "";
    ed_title("PATCH", "4/7");
    matrix11(ui, eng);
    ed_cat(b, easel_src_n[ui->cursor_src]);
    ed_cat(b, " > ");
    ed_cat(b, easel_dst_n[ui->cursor_dst]);
    cv_text(4, 224, &AF_S, b, EB_MID);
    easel_ui_param_text(b, ui, eng, P_PB_AMT);
    cv_text(236 - text_w(&AF_S, b), 224, &AF_S, b, EB_INK);
}

static void ed_page_scope(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    static const uint8_t VZQ[4] = { 2, 3, 4, 5 };   /* x1.0, x1.5, x2.0, x2.5 (quarters of the old x2 scale) */
    uint32_t i;
    int32_t x0 = 12, y0 = 112, step, vz;
    if (ui->edit) {                                 /* second layer: the scope zoom (the other edit slots are free) */
        ed_title("SCOPE EDIT", "5/7");
        ed_knob_page(ui, eng);
        return;
    }
    step = 1 + (int32_t)ui->scope_tb;
    vz = VZQ[ui->scope_vz & 3u];
    ed_title("SCOPE", "5/7");
    cv_frame(x0, 28, 216, 170, EB_DIM);
    cv_line(x0, y0, x0 + 215, y0, EB_DIM);
    for (i = 1; i < 128u; i++) {
        int32_t a = ui->scope[(ui->scope_n + i - 1) & 127], b = ui->scope[(ui->scope_n + i) & 127];
        int32_t ax = x0 + 1 + (int32_t)(i - 1) * 214 / 128, px = x0 + 1 + (int32_t)i * 214 / 128;
        int32_t ya = clampi(y0 - (a >> 8) * step * vz / 4, 29, 197);
        int32_t yb = clampi(y0 - (b >> 8) * step * vz / 4, 29, 197);
        cv_line(ax, ya, px, yb, EB_INK);
    }
}

static void ed_page_sys(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    static const char *const ACT[3] = { "LOAD", "SAVE", "CALIBRATE" };
    uint32_t r;
    char b[24];
    ed_title("SYS", "6/7");
    for (r = 0; r < EASEL_SYS_ROWS; r++) {
        int32_t y = 26 + (int32_t)r * 16, sel = r == ui->sys_row;
        uint8_t id = easel_ui_sys_row_id((uint8_t)r);
        if (sel)
            cv_frame(2, y - 3, 236, 19, EB_INK);
        if (id >= EASEL_ACT_LOAD) {
            cv_text(8, y, &AF_S, ACT[id - EASEL_ACT_LOAD], sel ? EB_INK : EB_MID);
            if (sel)
                cv_text(236 - text_w(&AF_S, "PLAY"), y, &AF_S, "PLAY", EB_DIM);
        } else {
            cv_text(8, y, &AF_S, easel_ui_ctl(id)->name, sel ? EB_INK : EB_MID);
            easel_ui_param_text(b, ui, eng, id);
            cv_text(236 - text_w(&AF_S, b), y, &AF_S, b, EB_INK);
        }
    }
}

static void ed_page_delay(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    ed_title("DELAY", "7/7");
    ed_knob_page(ui, eng);
}

static void ed_slots(const easel_ui_state_t *ui, uint32_t save)
{
    uint32_t k, r, c;
    char n[4];
    ed_title(save ? "SAVE SLOT" : "LOAD SLOT", save ? "PLAY=SAVE" : "PLAY=LOAD");
    for (r = 0; r < 8u; r++)
        for (c = 0; c < 4u; c++) {
            int32_t x = 8 + (int32_t)c * 58, y = 28 + (int32_t)r * 24;
            uint16_t fg;
            k = r * 4u + c;
            fg = (k == ui->preset_slot) ? EB_INK : EB_DIM;
            cv_frame(x, y, 54, 20, fg);
            ed_num(n, (int32_t)k + 1);
            cv_text(x + 6, y + 4, &AF_S, n, fg);
            if (k == EASEL_UI_SLOT_AUTOSAVE)
                cv_text(x + 28, y + 4, &AF_S, "AU", EB_DIM);
        }
}

static void ed_cal(const easel_engine_state_t *eng)
{
    char n[12];
    uint32_t i;
    int32_t pmax = 0;
    ed_title("CALIBRATE", 0);
    cv_text(4, 30, &AF_S, "MASTER ADC", EB_MID);
    ed_num(n, (int32_t)fm1_an.master);
    cv_text(120, 30, &AF_S, n, EB_INK);
    cv_text(4, 54, &AF_S, "TZ PRESS MAX", EB_MID);
    for (i = 0; i < 27u; i++)
        if ((int32_t)easel_press_raw[i] > pmax)
            pmax = (int32_t)easel_press_raw[i];
    ed_num(n, pmax);
    cv_text(120, 54, &AF_S, n, EB_INK);
    cv_text(150, 54, &AF_S, "/1023", EB_DIM);
    cv_text(4, 78, &AF_S, eng->porta_q15 ? "PORTA ON" : "PORTA OFF", EB_DIM);
    cv_text(ed_cx(&AF_S, "PLAY = EXIT"), 224, &AF_S, "PLAY = EXIT", EB_DIM);
}

/* one page in full-screen coordinates; the strip is chosen by cv_oy */
static void ed_page(const easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    char msg[24];
    switch (ui->page) {
    case EASEL_UI_PAGE_SPLASH:   ed_splash(); return;
    case EASEL_UI_PAGE_208C:     ed_page_208c(ui, eng); break;
    case EASEL_UI_PAGE_ENV:      ed_page_env(ui, eng); break;
    case EASEL_UI_PAGE_SEQKB:    ed_page_seq(ui, eng); break;
    case EASEL_UI_PAGE_PATCH:    ed_page_patch(ui, eng); break;
    case EASEL_UI_PAGE_SCOPE:    ed_page_scope(ui, eng); break;
    case EASEL_UI_PAGE_SYS:      ed_page_sys(ui, eng); break;
    case EASEL_UI_PAGE_DELAY:    ed_page_delay(ui, eng); break;
    case EASEL_UI_MODAL_LOAD:    ed_slots(ui, 0); break;
    case EASEL_UI_MODAL_SAVE:    ed_slots(ui, 1); break;
    case EASEL_UI_MODAL_CAL:     ed_cal(eng); break;
    default: break;
    }
    ed_footer(ui, eng);                            /* "NAME VALUE" for 1.2 s, on every page (the scope's overlay) */
    if (ui->saved_ms || ui->restore_ms) {          /* the last save / restore result */
        const char *w = ui->saved_ms ? "SAVED SLOT " : "RESTORED SLOT ";
        msg[0] = '\0';
        ed_cat(msg, w);
        ed_num(msg + (ui->saved_ms ? 11 : 14), (int32_t)ui->banner_slot + 1);
        cv_rect(50, 100, 140, 32, EB_BG);
        cv_frame(50, 100, 140, 32, EB_INK);
        cv_text(ed_cx(&AF_S, msg), 110, &AF_S, msg, EB_INK);
    }
}

/* redraw the strips whose bit is set (a value change marks all three) */
void easel_ui_draw(easel_ui_state_t *ui, const easel_engine_state_t *eng)
{
    uint32_t strip;
    for (strip = 0; strip < 3u; strip++) {
        if (!(ui->dirty_strips & (1u << strip)))
            continue;
        cv_begin(240, 80, EB_BG);
        cv_oy = -(int32_t)(strip * 80u);
        ed_page(ui, eng);
        cv_oy = 0;
        cv_blit(0, strip * 80u);
    }
    ui->dirty_strips = 0;
}
