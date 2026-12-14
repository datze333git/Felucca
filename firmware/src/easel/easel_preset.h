/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Buchla Easel patch storage (M3): 32 flash slots + slot 31 is the autosave.
 * The slots live on storage.c's A/B-sector semantics (OBJ_EASEL0..+31, at
 * 0xA0000..0xDFFFF) with a versioned payload and its own EASL magic + CRC,
 * so a stale Felucca object (same commit record type space) is never taken.
 *
 * easel_preset.c calls st_save / st_load (file-static in storage.c): on the
 * target easel_main.c includes storage.c first; the host test provides the
 * st_read / st_erase / st_prog hooks exactly like tests/storage_test.c.
 */
#ifndef EASEL_PRESET_H
#define EASEL_PRESET_H

#include "easel_engine.h"
#include "easel_ui.h"

extern int easel_preset_load(uint8_t slot, easel_engine_state_t *eng);
extern int easel_preset_load_page(uint8_t slot, easel_engine_state_t *eng, uint8_t *page);
extern int easel_preset_save(uint8_t slot, const easel_engine_state_t *eng, uint8_t page);
extern void easel_preset_autosave(const easel_engine_state_t *eng, uint8_t page);
extern int easel_preset_restore(easel_engine_state_t *eng, easel_ui_state_t *ui);

#endif /* EASEL_PRESET_H */
