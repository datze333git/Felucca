/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Buchla Easel MIDI (M3): MPEG-style parser over the shared USB-MIDI ring
 * (usb.c midi_in_q, source-tagged USB/TRS), Buchla-friendly CC map,
 * program change -> preset load and MIDI clock -> Pulser.
 *
 * On the target the ring symbols come from the same TU (usb.c is included
 * before this file); the host tests provide the ring declarations and feed
 * packets. easel_midi.c never touches the hardware.
 */
#ifndef EASEL_MIDI_H
#define EASEL_MIDI_H

#include "easel_engine.h"
#include "easel_ui.h"

extern void easel_midi_poll(easel_engine_state_t *eng, easel_ui_state_t *ui, uint32_t ms);
extern uint8_t easel_midi_held(void);   /* MIDI-owned notes held (audio gate) */
extern void easel_midi_usb_lost(void);  /* USB host gone: release the USB-owned notes (keys, TRS stay) */
extern uint8_t easel_midi_usb_link(uint8_t up);   /* device-mode link, once per loop: releases on a falling edge */

#endif /* EASEL_MIDI_H */
