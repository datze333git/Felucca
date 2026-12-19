/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * USB-MIDI disconnect regression (RC2). In USB device mode a cable pull sends no note-off. easel_main.c computes
 *     up = usb.up && usb.config && !usb.suspended
 * once per main-loop pass and passes it to easel_midi_usb_link(), which releases the USB-owned notes on a falling
 * edge. Keys and TRS-MIDI notes are owned separately and must survive. This test feeds the real parser through the
 * shared ring (source 1 = USB, 2 = TRS, as usb.c / midi_uart.c tag them) and walks the link through every way the
 * driver can lose it: cable pull (suspended), host sleep, bus reset (config 0) and a reconnect.
 */
#include "easel_common.h"

#define __attribute__(x)   /* the sources' .pool sections: no Mach-O section names */

#define EASEL_MQ 64u
static volatile uint32_t mi_w = 0, mi_r = 0;
static volatile uint8_t  midi_in_overflow = 0;
static uint32_t midi_in_q[EASEL_MQ];
static uint32_t midi_in_ms[EASEL_MQ];
static uint8_t  midi_in_source[EASEL_MQ];

#include "../firmware/src/easel/easel_engine.c"
#include "../firmware/src/easel/easel_ui.c"
#include "../firmware/src/easel/easel_midi.c"

#define SRC_USB 1u
#define SRC_TRS 2u

static easel_ui_state_t ui;
static easel_engine_state_t *E;

static void feed(uint8_t status, uint8_t d1, uint8_t d2, uint32_t src)
{
    uint32_t i = mi_w % EASEL_MQ;
    midi_in_q[i] = (uint32_t)(status >> 4) | ((uint32_t)status << 8) | ((uint32_t)d1 << 16) | ((uint32_t)d2 << 24);
    midi_in_source[i] = (uint8_t)src;
    midi_in_ms[i] = 0;
    mi_w++;
}

static void fresh(void)
{
    easel_engine_cfg_t cfg;
    cfg.sample_rate = 44100u; cfg.block_size = CTL; cfg.nvoices = 1; cfg.nparts = 1;
    easel_engine_init(&cfg);
    easel_ui_init(&ui);
    E = easel_engine_state();
    E->midi_ch = 0;                             /* OMNI */
    mi_w = mi_r = 0;
    m_usb_was_up = 0;
    easel_midi_usb_link(1);                       /* the host is there */
}

/* the main loop's expression, exactly as easel_main.c writes it */
static uint8_t link_up(uint8_t up, uint8_t config, uint8_t suspended)
{
    return (uint8_t)(up && config && !suspended);
}

static uint32_t notes_of(uint8_t own) { return easel_engine_count_owner(own); }

static void test_cable_pull(void)
{
    fresh();
    feed(0x90, 60, 100, SRC_USB);
    feed(0x90, 64, 100, SRC_USB);
    easel_midi_poll(E, &ui, 10);
    CHECKEQ(notes_of(EASEL_OWN_USB), 2, "two USB notes held");
    CHECKEQ(E->kb.gate, 1, "engine gate open");
    CHECKEQ(easel_midi_held(), 2, "easel_midi_held counts them (audio gate source)");

    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 0)), 0, "link stays up: nothing released");
    CHECKEQ(notes_of(EASEL_OWN_USB), 2, "still held while the link is up");

    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 1)), 1, "cable pulled (suspended): falling edge");
    CHECKEQ(notes_of(EASEL_OWN_USB), 0, "USB notes released");
    CHECKEQ(E->kb.gate, 0, "engine gate closed");
    CHECKEQ(E->kb.nnotes, 0, "list empty");
    CHECKEQ(easel_midi_held(), 0, "audio gate source: no MIDI note");

    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 1)), 0, "still down: no second release");
    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 1)), 0, "and again");
}

static void test_ownership_kept(void)
{
    fresh();
    easel_engine_note_on_own(48 << 8, 30000, EASEL_OWN_KEY);        /* a touch key */
    feed(0x90, 60, 100, SRC_USB);                                    /* USB-MIDI */
    feed(0x90, 67, 100, SRC_TRS);                                    /* TRS-MIDI (DIN) */
    easel_midi_poll(E, &ui, 10);
    CHECKEQ(E->kb.nnotes, 3, "key + USB + TRS notes held");
    CHECKEQ(notes_of(EASEL_OWN_KEY), 1, "one key note");
    CHECKEQ(notes_of(EASEL_OWN_USB), 1, "one USB note");
    CHECKEQ(notes_of(EASEL_OWN_TRS), 1, "one TRS note");

    CHECKEQ(easel_midi_usb_link(link_up(1, 0, 0)), 1, "bus reset (config 0): falling edge");
    CHECKEQ(notes_of(EASEL_OWN_USB), 0, "the USB note is gone");
    CHECKEQ(notes_of(EASEL_OWN_KEY), 1, "the key-owned note survives");
    CHECKEQ(notes_of(EASEL_OWN_TRS), 1, "the TRS-owned note survives (a DIN cable is still plugged in)");
    CHECKEQ(E->kb.nnotes, 2, "two entries left");
    CHECKEQ(E->kb.gate, 1, "the engine gate stays open for them");

    feed(0x80, 67, 0, SRC_TRS);                                      /* the TRS note-off still works */
    easel_midi_poll(E, &ui, 11);
    CHECKEQ(notes_of(EASEL_OWN_TRS), 0, "TRS note-off after the USB loss");
    CHECKEQ(notes_of(EASEL_OWN_KEY), 1, "key note still held");
    easel_engine_note_off_own(48 << 8, EASEL_OWN_KEY);
    CHECKEQ(E->kb.gate, 0, "key released: gate closed");
}

static void test_shared_pitch(void)
{
    fresh();
    easel_engine_note_on_own(60 << 8, 30000, EASEL_OWN_KEY);        /* key and USB play the same pitch */
    feed(0x90, 60, 100, SRC_USB);
    easel_midi_poll(E, &ui, 10);
    CHECKEQ(E->kb.nnotes, 1, "one entry, two owners");
    easel_midi_usb_link(link_up(1, 1, 1));
    CHECKEQ(E->kb.nnotes, 1, "the key still owns the shared note");
    CHECKEQ(notes_of(EASEL_OWN_KEY), 1, "key owner kept");
    CHECKEQ(notes_of(EASEL_OWN_USB), 0, "USB owner dropped");
    CHECKEQ(E->kb.gate, 1, "gate stays open");
}

static void test_reconnect(void)
{
    fresh();
    feed(0x90, 60, 100, SRC_USB);
    easel_midi_poll(E, &ui, 10);
    easel_midi_usb_link(link_up(1, 1, 1));                           /* cable out */
    CHECKEQ(E->kb.nnotes, 0, "released at the pull");

    feed(0x80, 60, 0, SRC_USB);                                      /* a late note-off from the old session */
    easel_midi_poll(E, &ui, 11);
    CHECKEQ(E->kb.nnotes, 0, "a stray note-off after the pull changes nothing");

    easel_midi_usb_link(link_up(1, 0, 0));                           /* host re-enumerates */
    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 0)), 0, "link up again: a rising edge releases nothing");
    feed(0x90, 62, 100, SRC_USB);
    easel_midi_poll(E, &ui, 12);
    CHECKEQ(notes_of(EASEL_OWN_USB), 1, "after the reconnect the next note plays");
    CHECKEQ(E->kb.gate, 1, "gate open");
    feed(0x80, 62, 0, SRC_USB);
    easel_midi_poll(E, &ui, 13);
    CHECKEQ(E->kb.gate, 0, "and releases normally");

    feed(0x90, 65, 100, SRC_USB);                                    /* second pull on the new session */
    easel_midi_poll(E, &ui, 14);
    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 1)), 1, "second pull: released again");
    CHECKEQ(E->kb.nnotes, 0, "no stuck note after two cycles");
}

static void test_flapping(void)
{
    uint32_t i, falls = 0;
    fresh();
    for (i = 0; i < 50; i++) {                                       /* a cable that makes and breaks contact */
        feed(0x90, (uint8_t)(40 + i % 40), 100, SRC_USB);
        easel_midi_poll(E, &ui, 100 + i);
        falls += easel_midi_usb_link(link_up(1, 1, (uint8_t)(i & 1u)));
    }
    CHECKEQ(falls, 25, "one release per falling edge");
    easel_midi_usb_link(link_up(1, 1, 1));
    CHECKEQ(E->kb.nnotes, 0, "no stuck note after flapping");
    CHECKEQ(E->kb.gate, 0, "gate closed");
}

static void test_sleep_and_startup(void)
{
    fresh();
    feed(0x90, 60, 100, SRC_USB);
    easel_midi_poll(E, &ui, 10);
    CHECKEQ(easel_midi_usb_link(link_up(1, 1, 1)), 1, "host asleep (suspended): released");
    CHECKEQ(E->kb.gate, 0, "gate closed");

    m_usb_was_up = 0;                                                /* never connected: no edge, nothing to do */
    feed(0x90, 60, 100, SRC_TRS);
    easel_midi_poll(E, &ui, 20);
    CHECKEQ(easel_midi_usb_link(link_up(0, 0, 0)), 0, "link never up: no falling edge");
    CHECKEQ(notes_of(EASEL_OWN_TRS), 1, "a TRS note is not touched by a link that never existed");
}

static void test_other_paths(void)
{
    uint32_t i;
    fresh();
    feed(0x90, 60, 100, SRC_USB);
    feed(0x90, 64, 100, SRC_TRS);
    easel_midi_poll(E, &ui, 10);
    feed(0xB0, 123, 0, SRC_TRS);                                     /* CC 123 from either input: all MIDI notes */
    easel_midi_poll(E, &ui, 11);
    CHECKEQ(E->kb.nnotes, 0, "CC 123 releases USB and TRS notes");

    fresh();
    easel_engine_note_on_own(48 << 8, 30000, EASEL_OWN_KEY);
    feed(0x90, 60, 100, SRC_USB);
    easel_midi_poll(E, &ui, 10);
    easel_midi_usb_lost();                                           /* the host-mode path (midi_usb_lost) */
    CHECKEQ(notes_of(EASEL_OWN_KEY), 1, "midi_usb_lost keeps the key note");
    CHECKEQ(notes_of(EASEL_OWN_USB), 0, "midi_usb_lost drops the USB note");

    fresh();                                                         /* a flooded ring still ends clean */
    feed(0x90, 60, 100, SRC_USB);
    easel_midi_poll(E, &ui, 10);
    for (i = 0; i < EASEL_MQ; i++)
        feed(0x90, (uint8_t)(i & 0x7Fu), 1, SRC_USB);
    midi_in_overflow = 1;
    easel_midi_poll(E, &ui, 11);
    CHECKEQ(E->kb.nnotes, 0, "ring overflow releases the MIDI notes");
}

int main(void)
{
    test_cable_pull();
    test_ownership_kept();
    test_shared_pitch();
    test_reconnect();
    test_flapping();
    test_sleep_and_startup();
    test_other_paths();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: USB MIDI disconnect\n");
    return 0;
}

