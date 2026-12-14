/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Buchla Easel MIDI (M3).
 *
 * Both USB-MIDI (usb.c EP1 OUT) and TRS MIDI (midi_uart.c) land in the same
 * 64-slot ring as 4-byte USB-MIDI packets, tagged by source and timestamp:
 *   midi_in_q[]  midi_in_source[]  midi_in_ms[]   mi_w / mi_r
 * (the symbols below; on the target they are file-scope in usb.c and it is
 * included before this file, exactly like seq.c consumes them).
 *
 * CC map (Buchla-idiomatic, from ARCHITECTURE_BUCHLA.md §M3):
 *   CC 1  Mod Wheel       -> FM index
 *   CC 7  Volume          -> master level
 *   CC 11 Expression      -> LPG 1 level
 *   CC 64 Sustain pedal   -> envelope sustain on/off
 *   CC 65 Portamento on/off
 *   CC 74 Brightness      -> wavefolder drive
 *   CC 75 Portamento time -> touch keyboard glide
 * Program Change (0..31) -> load preset slot; the pitch channel 0xF8/FA/FC
 * -> Pulser. Channel pressure -> 218e pressure CV (MPE-style).
 */
#include "easel_midi.h"

/* the shared MIDI ring (usb.c or the host test) */
#ifndef EASEL_MIDI_MQ
#define EASEL_MIDI_MQ 64u
#endif
extern volatile uint32_t mi_w, mi_r;
extern volatile uint8_t  midi_in_overflow;
extern uint32_t midi_in_q[EASEL_MIDI_MQ];
extern uint32_t midi_in_ms[EASEL_MIDI_MQ];
extern uint8_t  midi_in_source[EASEL_MIDI_MQ];

static void m_cc_set(int32_t *dst, uint32_t d1, uint32_t ms, easel_ui_state_t *ui)
{
    *dst = (int32_t)d1 * 258;          /* 0..127 -> 0..32766 */
    ui->dirty = 1;
    ui->last_activity_ms = ms;
}

/* the note owner of an input: 1 = USB, 2 = TRS (usb.c midi_in_source); anything else counts as both */
static uint8_t m_owner(uint32_t src)
{
    return src == 1u ? EASEL_OWN_USB : src == 2u ? EASEL_OWN_TRS : EASEL_OWN_MIDI;
}

static void midi_msg(easel_engine_state_t *eng, easel_ui_state_t *ui,
                     uint32_t pkt, uint32_t ms, uint32_t src)
{
    const uint8_t own = m_owner(src);
    uint32_t st = (pkt >> 8) & 0xFFu, ch = st & 0x0Fu;
    uint32_t d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
    int32_t v;

    if (st >= 0xF8u) {                  /* realtime */
        if (eng->clock_src == EASEL_CLK_MIDI)
            easel_engine_clock_update((uint8_t)st);
        return;
    }
    if (eng->midi_ch && (ch + 1u) != eng->midi_ch)   /* 0 = OMNI */
        return;

    switch (st & 0xF0u) {
    case 0x90u:                         /* note on (vel 0 = off) */
        if (d2) {
            v = (int32_t)(1024 + ((int32_t)d2 * 31743u) / 127);
            if (v > 32767) v = 32767;
            easel_engine_note_on_own((int32_t)d1 << 8, v, own);
        } else {
            easel_engine_note_off_own((int32_t)d1 << 8, own);
        }
        ui->last_activity_ms = ms;
        break;
    case 0x80u:                         /* note off */
        easel_engine_note_off_own((int32_t)d1 << 8, own);
        ui->last_activity_ms = ms;
        break;
    case 0xB0u:                         /* CC map */
        switch (d1) {
        case 1:                         /* mod wheel -> FM index */
            m_cc_set(&eng->fm_index, d2, ms, ui);
            break;
        case 7:                         /* volume -> master */
            easel_engine_master_set((int32_t)d2 * 258);
            ui->dirty = 1; ui->last_activity_ms = ms;
            break;
        case 11:
            easel_dual_lpg_set_level(&eng->lpg, 0, (int32_t)d2 * 258);
            ui->dirty = 1; ui->last_activity_ms = ms;
            break;
        case 64:
            easel_env_set_sustain(&eng->env, d2 >= 64u);
            ui->dirty = 1; ui->last_activity_ms = ms;
            break;
        case 65:
            if (d2 >= 64u) {
                if (!eng->porta_q15) easel_engine_porta_set(16384);
            } else {
                easel_engine_porta_set(0);
            }
            ui->dirty = 1; ui->last_activity_ms = ms;
            break;
        case 120:                       /* all sound off */
        case 123:                       /* all notes off */
            easel_engine_release_owner(EASEL_OWN_MIDI);
            ui->last_activity_ms = ms;
            break;
        case 74:
            eng->wf_drive = (int32_t)d2 * 258;
            ui->dirty = 1; ui->last_activity_ms = ms;
            break;
        case 75:
            easel_engine_porta_set((int32_t)d2 * 258);
            ui->dirty = 1; ui->last_activity_ms = ms;
            break;
        default:
            break;
        }
        break;
    case 0xC0u:                         /* program change -> preset load */
        ui->preset_slot = (uint8_t)(d1 & 31u);
        ui->load_pending = 1;
        ui->last_activity_ms = ms;
        break;
    case 0xD0u:                         /* channel pressure -> pressure CV */
        easel_218e_set_pressure(&eng->kb, (int32_t)d1 * 258);
        ui->last_activity_ms = ms;
        break;
    default:
        break;
    }
}

void easel_midi_poll(easel_engine_state_t *eng, easel_ui_state_t *ui, uint32_t ms)
{
    if (midi_in_overflow) {             /* a lost stream: never leave a held MIDI note */
        mi_r = mi_w;
        easel_engine_release_owner(EASEL_OWN_MIDI);
        midi_in_overflow = 0;
    }
    while (mi_r != mi_w) {
        uint32_t at = mi_r % EASEL_MIDI_MQ;
        uint32_t pkt = midi_in_q[at];
        uint32_t src = midi_in_source[at];
        (void)midi_in_ms[at];
        mi_r++;
        midi_msg(eng, ui, pkt, ms, src);
    }
}

uint8_t easel_midi_held(void)
{
    return easel_engine_count_owner(EASEL_OWN_MIDI);
}

/* the USB host went away: a note-off will never come. Only USB-owned notes go: keys and TRS-MIDI notes stay */
void easel_midi_usb_lost(void)
{
    easel_engine_release_owner(EASEL_OWN_USB);
}

/* USB device-mode link, called once per main-loop pass: up = configured by a host and not suspended. A cable pull,
 * a host that sleeps or a bus reset ends the link, and the host will never send the note-offs of the notes it held,
 * so the USB-owned notes are released on the falling edge. A reconnect needs nothing: the next note-on starts a new
 * note. Returns 1 on the falling edge. */
static uint8_t m_usb_was_up;
uint8_t easel_midi_usb_link(uint8_t up)
{
    uint8_t fell = (uint8_t)(m_usb_was_up && !up);
    m_usb_was_up = up ? 1u : 0u;
    if (fell)
        easel_midi_usb_lost();
    return fell;
}
