/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Host test of the M3 MIDI layer (easel_midi.c): it consumes the shared
 * USB-MIDI ring, so this test provides the ring declarations (exactly like
 * usb.c defines them in the firmware TU) and feeds 4-byte event packets.
 * Covers note on/off, the CC map, program change -> preset load, realtime
 * clock gating, channel filter, channel pressure and the overflow flood.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

/* the ring, as usb.c declares it (target: same TU via the easel_main build) */
#define EASEL_MQ 64u
static volatile uint32_t mi_w = 0, mi_r = 0;
static volatile uint8_t  midi_in_overflow = 0;
static uint32_t midi_in_q[EASEL_MQ];
static uint32_t midi_in_ms[EASEL_MQ];
static uint8_t  midi_in_source[EASEL_MQ];

#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_ui.c"
#include "../firmware/src/easel/easel_midi.c"

static void feed(uint8_t status, uint8_t d1, uint8_t d2, uint32_t src)
{
    uint32_t i = mi_w % EASEL_MQ;
    midi_in_q[i] = (uint32_t)(status >> 4) | ((uint32_t)status << 8) |
                   ((uint32_t)d1 << 16) | ((uint32_t)d2 << 24);
    midi_in_source[i] = (uint8_t)src;
    midi_in_ms[i] = 1234u;
    mi_w++;
}

int main(void)
{
    easel_ui_state_t ui;
    easel_engine_state_t *eng = easel_engine_state();
    easel_engine_cfg_t cfg;

    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    easel_ui_init(&ui);
    eng->midi_ch = 1;                   /* default: channel 1 */

    /* channel filter: channel 2 is ignored, channel 1 is taken */
    feed(0x92, 60, 100, 1);
    easel_midi_poll(eng, &ui, 1000);
    CHECKEQ(eng->note, 0, "note on channel 2 ignored");
    CHECKEQ(easel_midi_held(), 0, "nothing held after channel-2 note");

    feed(0x90, 60, 100, 1);             /* note on ch1 */
    easel_midi_poll(eng, &ui, 1001);
    CHECKEQ(eng->note, 1, "note on gates the engine");
    CHECKEQ(eng->kb.pitch_q8, 60 << 8, "note pitch reaches the keyboard");
    CHECKEQ(easel_midi_held(), 1, "one MIDI note held");

    feed(0x93, 67, 80, 1);              /* a note on another channel is filtered */
    feed(0x93, 64, 90, 1);              /* second channel-4 note filtered too */
    easel_midi_poll(eng, &ui, 1002);
    CHECKEQ(easel_midi_held(), 1, "filtered channels never held");
    feed(0x90, 64, 90, 1);              /* second note on ch1 (mono retrigger) */
    easel_midi_poll(eng, &ui, 1003);
    CHECKEQ(eng->note, 1, "second note still gated");
    CHECKEQ(easel_midi_held(), 2, "two notes held");

    feed(0x80, 64, 0, 1);
    easel_midi_poll(eng, &ui, 1003);
    CHECKEQ(easel_midi_held(), 1, "one release leaves one note");
    CHECKEQ(eng->note, 1, "engine stays gated");
    feed(0x90, 60, 0, 1);               /* vel 0 = note off */
    easel_midi_poll(eng, &ui, 1004);
    CHECKEQ(easel_midi_held(), 0, "all releases close the gate");
    CHECKEQ(eng->note, 0, "gate closed");

    /* CC map (channel 1 = status nibble 0) */
    feed(0xB0, 1, 64, 1);
    easel_midi_poll(eng, &ui, 2000);
    CHECKEQ(eng->fm_index, 64 * 258, "CC1 -> FM index");
    CHECKEQ(ui.dirty, 1, "CC marks the patch dirty");
    feed(0xB1, 1, 64, 1);                                      /* channel 2: filtered */
    easel_midi_poll(eng, &ui, 2001);
    CHECKEQ(eng->fm_index, 64 * 258, "CC on another channel is ignored");
    feed(0xB0, 7, 100, 1);
    easel_midi_poll(eng, &ui, 2002);
    CHECKEQ(eng->master, 100 * 258, "CC7 -> master");
    feed(0xB0, 11, 80, 1);
    easel_midi_poll(eng, &ui, 2003);
    CHECKEQ(eng->lpg.ch[0].level, 80 * 258, "CC11 -> LPG1 level");
    feed(0xB0, 74, 90, 1);
    easel_midi_poll(eng, &ui, 2004);
    CHECKEQ(eng->wf_drive, 90 * 258, "CC74 -> wavefolder drive");
    feed(0xB0, 75, 50, 1);
    easel_midi_poll(eng, &ui, 2005);
    CHECKEQ(eng->porta_q15, 50 * 258, "CC75 -> portamento");
    feed(0xB0, 64, 127, 1);
    easel_midi_poll(eng, &ui, 2006);
    CHECKEQ(eng->env.sus_on, 1, "CC64 -> sustain on");

    /* realtime: ignored while the clock source is internal */
    eng->clock_src = 0;
    feed(0xF8, 0, 0, 2);
    easel_midi_poll(eng, &ui, 3000);
    CHECKEQ(eng->pulser.cnt, 0, "no MIDI clock while the clock source is internal");

    /* with MIDI clock enabled the same stream drives the 24-ppqn divider */
    easel_engine_pulser_ctl(1, 250, 1);
    eng->clock_src = 1;
    for (int i = 0; i < 24; i++) {
        feed(0xF8, 0, 0, 2);
        easel_midi_poll(eng, &ui, (uint32_t)(3001 + i));
    }
    CHECKEQ(eng->pulser.cnt, 0, "24 F8 ticks wrap the 24-ppqn divider");
    CHECKEQ(eng->pulser.pulse, 32767, "a wrapped divider emits a pulse");
    eng->pulser.pulse = 0;

    feed(0xFC, 0, 0, 1);                /* stop */
    easel_midi_poll(eng, &ui, 3026);
    CHECKEQ(eng->pulser.running, 0, "MIDI Stop halts the pulser");
    feed(0xFA, 0, 0, 1);                /* start */
    easel_midi_poll(eng, &ui, 3027);
    CHECKEQ(eng->pulser.running, 1, "MIDI Start runs the pulser");

    /* program change -> preset load request */
    feed(0xC0, 7, 0, 1);
    easel_midi_poll(eng, &ui, 4000);
    CHECKEQ(ui.preset_slot, 7, "PC selects slot 7");
    CHECKEQ(ui.load_pending, 1, "PC asks for a load");

    /* channel pressure -> 218e pressure CV */
    feed(0xD0, 100, 0, 1);
    easel_midi_poll(eng, &ui, 5000);
    CHECKEQ(eng->kb.pressure, 100 * 258, "channel pressure -> pressure CV");

    /* an overflow flood releases every held note and drains the ring */
    feed(0x90, 48, 100, 1);
    easel_midi_poll(eng, &ui, 6000);
    CHECKEQ(easel_midi_held(), 1, "held before the flood");
    midi_in_overflow = 1;
    easel_midi_poll(eng, &ui, 6001);
    CHECKEQ(easel_midi_held(), 0, "flood releases all notes");
    CHECKEQ(mi_r, mi_w, "flood drains the ring");
    CHECKEQ(midi_in_overflow, 0, "overflow flag consumed");

    printf("midi test complete\n");
    return easel_test_failures ? 1 : 0;
}
