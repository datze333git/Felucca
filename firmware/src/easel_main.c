/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * EASEL standalone main translation unit (M1 skeleton -> M3 UI + MIDI +
 * flash presets). The replacement for the Felucca multi-track firmware when
 * EASAL_BUILD=1. One TU, in this order (the Felucca pattern):
 *
 *   HAL headers -> lcd.c -> gfx.c -> the Easel engine -> usb.c (MIDI device)
 *   -> midi_uart.c (TRS) -> storage_hw.c / storage.c -> the Easel UI / MIDI /
 *   preset layers -> fm1_main().
 *
 * The safe boot sequence is preserved: WDT first, boot-loop guard, crash
 * vectors, hardware guards, LCD, input (TIMER5 ISR), audio (ALNK0 IRQ),
 * USB (usb_start) and the OCT- + OCT+ 5 s UBOOT entry. The USB-MIDI SysEx
 * key (F0 22 24 35 7D F7) and the console UBOOT request share the same path.
 */
#include <stdint.h>

/* ------------------------------------------------------------- HAL ---- */
#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_irq.h"
#include "fm1_guard.h"
#include "fm1_timer.h"
#include "fm1_audio.h"
#include "fm1_lcd_hw.h"
#include "fm1_adc.h"

/* pressed-key pressure: the input HAL calls these macros from its tick;
 * the handlers live in easel/easel_ui_input.c (same TU). */
void easel_ui_input_analog(uint32_t col, uint32_t rowbit, uint32_t v, uint32_t driven);
void easel_ui_input_probe(uint32_t col, uint32_t v, uint32_t pressed);
#define FM1_INPUT_ANALOG(col, rowbit, v, driven) easel_ui_input_analog((col), (rowbit), (v), (driven))
#define FM1_INPUT_PROBE(col, rowbit, v, pressed) easel_ui_input_probe((col), (v), (pressed))
/* a held note key (rows PA7 / PA8) is read with its row driven - the pill's
 * resistance, not the matrix diode - and its column's LEDs dark on the tick
 * that reads it (a lit LED lifts the reading): the Easel twin of keytouch.h
 * (Felucca's aftertouch). Without the drive the rows read open, the raw
 * pressure stays ~0 and velocity / the pressure CV never move. */
#define FM1_INPUT_DRIVE(col, rowbit) \
    (FM1_KEYMAP[rowbit][col] >= 14 && ((fm1_in.notes >> (FM1_KEYMAP[rowbit][col] - 14)) & 1u))
#define FM1_INPUT_LED_OK(col, rowbit) !FM1_INPUT_DRIVE(col, rowbit)

#include "fm1_input.h"            /* boards/fm1: keys, encoders, buttons, LEDs, pot */

/* ----------------------------------------------------------- app TU ---- */
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")   /* usb.c needs it (slot store before the index update) */

/* ------------------------------------------------ audio + ms state ----
 * Defined before storage_hw.c is included: its audio_silence() clears the
 * I2S double buffer (abuf) and the ms counter is shared with usb.c. */
#define HALF_FRAMES 128u
#define HALF_WORDS (HALF_FRAMES * 2u)
#define OUT_SHIFT 7u                /* Q15 -> 24-bit, -6 dBFS ceiling (as audio.c) */
static int32_t abuf[2u * HALF_WORDS] __attribute__((aligned(4)));

/* the audio gate: sound while a note key is held, a MIDI note is held or the pulser is running (the pulser + seq
 * can drone without keys). ei_note only opens it; after the last source the release tail plays out (easel_gate.h,
 * private to the audio ISR). */
#include "easel/easel_gate.h"
static volatile uint32_t ei_note;
static easel_gate_t ei_gate;

static volatile uint32_t fm1_ms;    /* ms since boot (TIMER4 based); a static tentative:
                                    * merged with the copy in usb.c (same TU) */

#include "../bsp/chip/libc.c"     /* memset / memcpy / memcmp (usb.c, storage.c) */
#include "lcd.c"                  /* the panel driver (static lcd_*) */
#include "gfx.c"                  /* canvas + text primitives (static cv_*, ui_fonts.h from build/gen) */

/* --------------------------------------------- the Easel engine ---- */
#include "easel/easel_types.h"
#include "easel/easel_engine.h"
#include "easel/easel_engine.c"

/* -------------------------------------- shared drivers (MIDI, store) ---- */
#include "../bsp/chip/usb.c"      /* USB-MIDI device; static midi_in_q / usb_start / usb_poll ... */
#include "midi_uart.c"            /* TRS MIDI IN -> midi_in_q (source 2) */
#include "fm1_flash.h"
#include "storage_hw.c"           /* st_read/st_erase/st_prog on the FM-1 NOR (uses abuf) */
#define FELUCCA_EASEL_STORAGE 1   /* the Easel patch slots OBJ_EASEL0..+31 exist only in this image */
#include "storage.c"              /* the A/B commit-record store */

/* --------------------------------------------- the Easel app layers ---- */
#include "easel/easel_ui.h"
#include "easel/easel_ui.c"
#include "easel/easel_ui_draw.c"   /* target only: static cv_* / lcd_* in scope */
#include "easel/easel_ui_input.c"  /* fm1_in / fm1_enc_take / fm1_input_edges / press hooks */
#include "easel/easel_midi.h"
#include "easel/easel_midi.c"
#include "easel/easel_preset.h"
#include "easel/easel_preset.c"

#define DBG_MAGIC 0x44424732u               /* "DBG2" (Easel) */
struct easel_dbg {
    uint32_t magic, boots, ui_frames, max_us;
    uint32_t stage, prev_stage, rsv[2];
} edbg __attribute__((section(".noinit")));

/* boot-loop guard (as main.c): two boots in a row that die in the first 30 s -> UBOOT */
#define BOOTGUARD_MAGIC 0x42475244u
struct { uint32_t magic, failed, pending; } bootguard __attribute__((section(".noinit")));

/* linker region symbols the boot sequence copies (app.ld): declared here as the
 * bootloader makes them available (fv1_main declares the same set). */
extern uint32_t _data_start[], _data_end[], _data_load[];
extern uint32_t _bss_start[], _bss_end[];
extern uint32_t _pool_start[], _pool_end[];
extern uint32_t _rt_start[], _rt_end[], _rt_load[];

/* --------------------------------------------------------- fatal ---- */
static void fm1_fault(const fm1_crash_t *c)
{
    uint32_t t0;
    (void)c;
    fm1_audio_stop();
    lcd_fill(0, 0, 240, 240, 0xF800);       /* crash screen: red fill (M3+: text) */
    t0 = fm1_ticks();
    while ((uint32_t)(fm1_ticks() - t0) < 4000u * 1000u * FM1_TICKS_PER_US)
        ;
    fm1_reboot();
}

/* --------------------------------------------------------- audio ISR ---- */
static void audio_block(int32_t *out, uint32_t n)
{
    static int32_t L[CTL], R[CTL];
    uint32_t i;
    easel_engine_process(L, R, n);
    if (!easel_gate_block(&ei_gate, ei_note, L, R, n)) {    /* muted: nothing plays and the tail is gone */
        for (i = 0; i < n; i++) { out[2u * i] = 0; out[2u * i + 1u] = 0; }
        return;
    }
    for (i = 0; i < n; i++) {       /* eng.master was already applied by the engine */
        out[2u * i]     = (int32_t)((int64_t)L[i] << OUT_SHIFT);
        out[2u * i + 1u] = (int32_t)((int64_t)R[i] << OUT_SHIFT);
    }
}

void fm1_alnk0_irq(void)                    /* via isr_alnk0 (bsp/chip/fm1_isr.S) */
{
    uint8_t p;
    p = fm1_audio_pending();
    fm1_audio_ack_aux(p);
    if (p & FM1_AUDIO_HALF) {
        uint32_t half = fm1_audio_free_half(), b;
        int32_t *o = &abuf[half * HALF_WORDS];
        for (b = 0; b < HALF_FRAMES; b += CTL)
            audio_block(o + 2u * b, CTL);
        fm1_audio_ack_half();
    }
}
extern void isr_alnk0(void);

static void audio_init(void)                /* codec + ALNK0 (fm1_audio.h) */
{
    uint32_t i;
    for (i = 0; i < 2u * HALF_WORDS; i++)
        abuf[i] = 0;
    fm1_audio_init(abuf, HALF_WORDS, isr_alnk0, 3);
}

/* --------------------------------------------------------- TIMER5 ----
 * 10 kHz system tick: one input column, the ms counter, and the USB + TRS
 * MIDI receivers at 2 kHz (the Felucca cadence). */
void fm1_timer5_irq(void)
{
    static uint32_t sub;
    uint32_t t0 = fm1_ticks();
    fm1_timer5_ack();
    fm1_input_tick();
    {   /* milliseconds from the 24 MHz TIMER4 */
        static uint32_t last, acc;
        acc += t0 - last;
        last = t0;
        while (acc >= 1000u * FM1_TICKS_PER_US) {
            acc -= 1000u * FM1_TICKS_PER_US;
            fm1_ms++;
        }
    }
    if (sub % 5u == 2u) {                   /* 2 kHz */
        usb_poll();
        uart_midi_poll();
    }
    if (++sub == 10u)
        sub = 0;
}
extern void isr_timer5(void);

static void timer5_start(void)              /* OSC /4 = 6 MHz, PRD 600 -> 10 kHz */
{
    fm1_timer5_start(isr_timer5, 4);
}

/* ------------------------------------------- the UBOOT recovery path */
static void enter_uboot(void)
{
    fm1_audio_stop();
    lcd_fill(0, 0, 240, 240, 0x0000);
    fm1_delay_ms(20);
    usb_detach();
    fm1_delay_ms(30);
    bootguard.pending = 0;
    fm1_enter_uboot();
    for (;;)
        ;
}

static void fm1_main(void)
{
    uint32_t i;
    static easel_ui_state_t ui;

    if (edbg.magic != DBG_MAGIC) {
        edbg.magic = DBG_MAGIC;
        edbg.boots = 0;
    }
    edbg.boots++;
    lcd_init();
    lcd_fill(0, 0, 240, 240, 0x0000);
    easel_ui_init(&ui);                     /* page = SPLASH; drawn right away, before the restore */
    easel_ui_draw(&ui, &eng);
    fm1_input_init();
    fm1_adc_init();

    easel_engine_reset();
    {
        easel_engine_cfg_t cfg;
        cfg.sample_rate = 44100u;
        cfg.block_size  = CTL;
        cfg.nvoices     = 1;
        cfg.nparts      = 1;
        easel_engine_init(&cfg);
    }
    easel_ui_input_init();                  /* fm1_an.con + drive + probe */
    usb_start();                            /* the USB-MIDI device (before TIMER5) */
    uart_midi_init();                       /* the TRS MIDI IN ring (before TIMER5) */
    audio_init();
    timer5_start();
    fm1_guard_lock_top();                   /* after the last fm1_irq_attach */
    fm1_irq_enable_all();
    fm1_delay_ms(30);

    /* power-cycle recovery: restore the autosave slot (31) if it is valid;
     * the splash stays up (the UI swallows input until it ends), and the
     * page saved with the autosave is where it goes next. No blocking wait. */
    if (easel_preset_restore(&eng, &ui) == 0) {
        ui.restore_ms = fm1_ms + 1500u;
        ui.banner_slot = EASEL_UI_SLOT_AUTOSAVE;
    }
    ui.dirty = 0;
    ui.dirty_strips = 7u;

    for (;;) {
        uint32_t m = fm1_ms;
        fm1_wdt_feed();
        usb_retry(m);

        easel_ui_tick(&ui, &eng, m);
        easel_midi_poll(&eng, &ui, m);
        easel_ui_input_poll(&ui, &eng, m);

        {   /* OCT- + OCT+ held 5 s: enter UBOOT (recovery / update) */
            static uint32_t t0;
            uint32_t both = (1u << EASEL_BTN_OCTDN) | (1u << EASEL_BTN_OCTUP);
            if ((fm1_in.buttons & both) != both) {
                t0 = fm1_ms;
            } else if (fm1_ms - t0 > 5000u) {
                enter_uboot();
            }
        }
        if (usb.uboot_req)                  /* SysEx F0 22 24 35 7D F7: same path */
            enter_uboot();

        /* preset requests from the UI / MIDI */
        if (ui.load_pending) {
            ui.load_pending = 0;
            if (easel_preset_load(ui.preset_slot, &eng) == 0) {
                ui.banner_slot = ui.preset_slot;
                ui.restore_ms = m + 1200u;
                ui.page = (easel_ui_page_t)ui.resume_page;
                ui.dirty_strips = 7u;
            }
        }
        if (ui.save_pending) {
            ui.save_pending = 0;
            ui.banner_slot = ui.preset_slot;
            if (easel_preset_save(ui.preset_slot, &eng, ui.resume_page) == 0) {
                ui.saved_ms = m + 1200u;
                ui.page = (easel_ui_page_t)ui.resume_page;
                ui.dirty_strips = 7u;
            }
        }
        if (ui.autosave_pending) {
            ui.autosave_pending = 0;
            easel_preset_autosave(&eng, ui.resume_page);
            ui.last_autosave_ms = m;
            ui.dirty = 0;
        }
        /* USB device mode: a cable pull, a sleeping host or a bus reset sends no note-off (usb.config 0 / suspended) */
        easel_midi_usb_link((uint8_t)(usb.up && *(volatile uint8_t *)&usb.config && !*(volatile uint8_t *)&usb.suspended));
        if (midi_usb_lost) {                /* the host went away: no note-off will come */
            midi_usb_lost = 0;
            easel_midi_usb_lost();
        }

        /* LEDs: echo the UI picture into the matrix (buttons 0..13, keys 14..40);
         * dim and breathing LEDs use the BSP's glow arrays */
        easel_ui_leds(&ui, &eng, m);
        for (i = 0; i < EASEL_UI_LEDS; i++) {
            fm1_led_key(i, ui.led[i] == EASEL_LED_ON);
            easel_led_glow(i, ui.led[i] == EASEL_LED_DIM, ui.led[i] == EASEL_LED_BREATH);
        }

        /* the audio gate: keys, MIDI notes, a running pulser or an arp / sequencer gate */
        ei_note = (fm1_in.notes != 0u) || easel_midi_held() || eng.pulser.running || eng.kb.gate;

        easel_ui_draw(&ui, &eng);
        edbg.ui_frames++;
        edbg.stage = 2;
        while (fm1_ms - m < 16u)             /* ~60 UI frames/s (scan lives in TIMER5) */
            ;
        edbg.stage = 9;
    }
}   /* fm1_main */

void fm1_cstart(void)
{
    uint32_t *s, *d, p3, src, wdt;
    fm1_cpu1_stop();                        /* a second core from before is held */
    fm1_time_init();
    fm1_reset_reason();
    p3 = fm1_boot.p3_rst;
    src = fm1_boot.rst_src;
    wdt = fm1_boot.wdt_con;
    fm1_wdt_arm(0x0D);
    if (bootguard.magic != BOOTGUARD_MAGIC) {
        bootguard.magic = BOOTGUARD_MAGIC;
        bootguard.failed = 0;
        bootguard.pending = 0;
    }
    if (bootguard.pending)
        bootguard.failed++;
    bootguard.pending = 1;
    if (bootguard.failed >= 2u) {
        bootguard.failed = 0;
        bootguard.pending = 0;
        fm1_enter_uboot();
    }
    fm1_irq_init();
    for (d = _bss_start; d < _bss_end; d++)
        *d = 0;
    for (d = _pool_start; d < _pool_end; d++)
        *d = 0;
    for (s = _data_load, d = _data_start; d < _data_end; s++, d++)
        *d = *s;
    for (s = _rt_load, d = _rt_start; d < _rt_end; s++, d++)
        *d = *s;                            /* flash driver code that must run from RAM */
    fm1_mailbox_clear();
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    fm1_boot.p3_rst = (uint8_t)p3;
    fm1_boot.rst_src = src;
    fm1_boot.wdt_con = (uint8_t)wdt;
    fm1_main();
    for (;;)
        ;
}

