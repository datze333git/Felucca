/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test of the M3 preset store (easel_preset.c) on a simulated NOR with
 * the storage.c A/B commit semantics: save/load round-trip, magic rejection,
 * torn writes keep the previous copy, the autosave slot survives a reset,
 * and the Easel object range lands in the intended flash window.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

static uint8_t nor[0x100000];
static int fail_after = -1;

static int st_read(uint32_t off, void *dst, uint32_t n) { memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off) { memset(nor + off, 0xFF, 4096); return 0; }
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    uint32_t i;
    if (fail_after == 0)
        return -9;
    if (fail_after > 0)
        fail_after--;
    for (i = 0; i < n; i++)
        nor[off + i] &= s[i];
    return 0;
}

#define FELUCCA_EASEL_STORAGE 1           /* as easel_main.c: the Easel image only */
#include "../firmware/src/storage.c"
#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_ui.c"
#include "../firmware/src/easel/easel_preset.c"

int main(void)
{
    easel_ui_state_t ui;
    easel_engine_state_t *eng = easel_engine_state();
    easel_engine_cfg_t cfg;
    int rc;

    memset(nor, 0xFF, sizeof nor);
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    easel_ui_init(&ui);

    /* the object range: OBJ_EASEL0 at 0xA0000 .. OBJ_EASEL0+31 copy B at 0xDF000 */
    CHECKEQ(st_sector(OBJ_EASEL0, 0), 0xA0000u, "Easel slot 0 copy A at 0xA0000");
    CHECKEQ(st_sector(OBJ_EASEL0 + 31, 1), 0xDF000u, "Easel slot 31 copy B at 0xDF000");
    CHECK(st_sector(OBJ_EASEL0 + 31, 1) + 0x1000u <= 0xE0000u, "range ends before FL_DATA_HI");
    CHECKEQ(OBJ_EASEL0, OBJ_COUNT, "Easel objects start after the Felucca objects");

    /* build a distinctive patch and store it */
    easel_engine_set_param(EASEL_P_FM_DEPTH, 21000);
    eng->wf_drive = 7777;
    easel_engine_freqbase_set(3 << 8);
    easel_patchbay_set(&eng->pb, EASEL_PATCH_SRC_ENV, EASEL_PATCH_DST_WF_DRIVE, -12345);
    easel_seq_5step_set_cv(&eng->seq, 2, 2500);
    memset(&ui, 0, sizeof ui);          /* (fresh ui: banner only) */

    CHECKEQ(easel_preset_save(3, eng, 3), 0, "slot 3 saves");
    fail_after = 1;                                     /* torn second save */
    easel_engine_set_param(EASEL_P_FM_DEPTH, 444);
    CHECKEQ(easel_preset_save(3, eng, 3), -9, "torn save fails (power cut mid-write)");
    fail_after = -1;

    /* reload from defaults: the values must come back (and the torn write
     * above must have left the previous save in charge) */
    easel_engine_init(&cfg);
    CHECKEQ(eng->fm_index, 8192, "reset engine is default FM");
    CHECKEQ(easel_preset_load(3, eng), 0, "slot 3 still loads after the torn write");
    CHECKEQ(eng->fm_index, 21000, "torn write kept the previous FM");
    easel_engine_init(&cfg);
    rc = easel_preset_load(3, eng);
    CHECKEQ(rc, 0, "slot 3 loads");
    if (rc == 0) {
        CHECKEQ(eng->fm_index, 21000, "FM restored");
        CHECKEQ(eng->wf_drive, 7777, "wavefolder drive restored");
        CHECKEQ(eng->freq_base_q8, 3 << 8, "FREQ offset restored");
        CHECKEQ(easel_patchbay_get(&eng->pb, EASEL_PATCH_SRC_ENV, EASEL_PATCH_DST_WF_DRIVE),
                -12345, "route amount + polarity restored");
        CHECKEQ(eng->seq.cv[2], 2500, "sequencer step CV restored");
    }

    /* an empty / stale slot must not load (magic rejection) */
    CHECKEQ(easel_preset_load(0, eng), -1, "empty slot 0 rejected (magic)");
    {
        uint32_t junk = 0xDEADBEEFu;    /* not 'EASL' */
        CHECKEQ(st_save(OBJ_EASEL0 + 4, &junk, sizeof junk), 0, "junk bytes written to slot 4");
        CHECKEQ(easel_preset_load(4, eng), -1, "stale bytes rejected by the EASL magic");
    }
    easel_engine_init(&cfg);

    /* autosave slot 31 + boot restore */
    easel_engine_set_param(EASEL_P_AM_DEPTH, 31000);
    easel_preset_autosave(eng, 4);
    easel_engine_init(&cfg);
    CHECKEQ(eng->am_depth, 4096, "defaults after reset (am_depth back to 4096)");
    rc = easel_preset_restore(eng, &ui);
    CHECKEQ(rc, 0, "boot restore finds the autosave");
    if (rc == 0) {
        CHECKEQ(eng->am_depth, 31000, "autosave restored AM depth");
        CHECKEQ(ui.banner_slot, EASEL_UI_SLOT_AUTOSAVE, "restore banners slot 31");
    }

    /* an all-0xFF flash has no autosave: restore fails cleanly */
    memset(nor, 0xFF, sizeof nor);
    easel_engine_init(&cfg);
    CHECKEQ(easel_preset_restore(eng, &ui), -1, "no autosave on a fresh flash");

    printf("preset test complete\n");
    return easel_test_failures ? 1 : 0;
}
