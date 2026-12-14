# PLAN_V1_POLISH: Datzes Easal V1 audit and implementation plan

Target: Buchla Music Easel firmware on Felucca 1.8.2 (M-VAVE FM-1, pi32v2).
Status: plan only. Nothing in the source tree has been changed. Execute in ONE Act-mode run.

## Decisions (confirmed by the owner)

1. **Page change = PRESETS encoder** (matrix encoder 6). One page per detent, no wrap, HOME = one-tap return to page 1. Load/Save stay modals on SAVE. The Quick Reference gets a note: "PRESETS knob changes pages, it does not load presets."
2. **Patchbay toggle on KNOB3 (page 4):** turn right connects the cable at the last non-zero amount, or at full amount if there is none; turn left sets it to 0. **Any amount != 0 means connected. No separate connected flag.** A detent threshold (two detents in the same direction within 400 ms) is required so one stray click does not connect a cable; this threshold is one test case in `test_easel_ui_pages.c`. KNOB1/KNOB2 (amount, fine amount) remain the precise edit; the toggle is only a shortcut. "Last amount" is UI-side memory for the cursor cell and the previous cell only (2 entries, not 11x11).
3. **Splash:** "Datzes" in `AF_M` (mixed case works), above a large "EASAL V1" in `AF_L`. `AF_L` has only ` #+-./0-9A-Y` (no `Z`, no lowercase), which is fine for "EASAL" and "V1". Do NOT extend the font (generated assets, flash cost). The strip-pixel test must prove "V1" fits inside its strip.

## Act-mode ground rules

- Order matters: **E1/E2/G1 precision fixes first**, then clock, then sequencer/arp. Timing tests depend on settled envelopes and a working clock.
- **P1 is unconfirmed.** Write test T-PB-1 BEFORE any engine change. Wire patch destinations only if T-PB-1 shows they are not read.
- **Golden WAVs change on purpose** (S1, E1, E2, G1): regenerate only `env, dual_lpg, 218e, pulser, seq_5step, full`. Every other golden must still match byte for byte; any other shift is a regression.
- **Check image size right after the UI step** (limit `APP_SLOT = 0x8DFBC`), not only at the end.
- The `.fwsc` export is a file copy, not a flash. Back up the existing export first. Never run flashing commands.

## 0. Hard rules

| Rule | Enforcement |
|---|---|
| Do not touch flash erase/write, bootloader, packaging | `firmware/bsp/`, `firmware/src/storage.c`, `storage_hw.c`, `fm1_flash.h`, `uboot.boot`, `tools/fm1pkg_make.py` stay byte-identical. Run `git diff --stat` on them at start and end (the existing uncommitted `storage.c` Easel-slot diff is the baseline; it must not change further). |
| UC25HQ80 flash support intact | No edits to flash-ID tables. |
| Never flash hardware | Only `tests/run_tests.sh`, `build.sh`, and `cp` of the `.fwsc`. |
| No heap in audio path | `grep -rn 'malloc\|calloc\|free(' firmware/src/easel firmware/src/easel_main.c` must be empty. |
| pi32v2 limits | No 64-bit division on target (constant divisors / tables only). Control-rate work once per block (CTL=128). New RAM <= 512 B. |

Note: the test script is `/Users/thomasdatzmann/Felucca-1.8.2/tests/run_tests.sh` (not in the repo root). Run it as `tests/run_tests.sh` from the root.

## 1. Audit findings

### A. Confirmed by running probe programs (compiled in /tmp against the real sources)

| # | Area | Result | Root cause |
|---|---|---|---|
| S1 | Pulser/sequencer | 0 sequencer steps in 2 s at default 4 Hz (7 if the phase step is multiplied by CTL) | `easel_pulser_process` is written for per-sample calls but `engine_control_block` calls it once per block: the clock runs CTL times too slow. |
| S2 | Sequencer | SEP (stage pulse) high in 603 of 689 blocks | `seq.pulse` is set on a step and never cleared: a held level, not a trigger. |
| S3 | Clock feedback | Pulser STOPPED + arp on + 2 keys: 344 arp steps and 344 seq steps per second | `kb_pulse` is OR-ed into `trig`, and `easel_218e_arp_clock` itself sets `kb.pulse`, so the arp re-triggers itself every block and also clocks sequencer and random. Self-oscillation. |
| A1 | 218e note list | Hold 53,57,60, release 53: list 53,60 (wrong entry removed). Mono: hold 53+55, release 53: pitch stays 53 | `note_off()` removes the entry matching the current `pitch_q8`, not the released key. |
| A2 | MIDI notes | MIDI 60+64, off 64: pitch stays 64. Off 60: `nnotes=1`, gate stuck | MIDI off only calls the global `note_off()` plus a separate `m_held` counter; it never names the note. |
| A3 | Keys+MIDI | Key 60 + MIDI 60, release key: list empty while MIDI still holds | No note ownership. |
| A4 | Note storage | MIDI note 130 stored as -126 | `int8_t notes[]`, no clamp. |
| E1 | Envelope | Default attack/decay: still 24652 after 3 s. Attack 3 s: stays 0 | Q24 one-pole increments round to 0 (`(x*k)>>24`). |
| E2 | Dual LPG | Env still 32767 after 10 s, `struck` never clears | Same rounding stall. |
| G1 | Portamento | Porta 0: notes above 41 settle 1.73 semitones FLAT. Glide 48 to 60 stalls short of target | Glide filter is on even at porta 0 (`glide_k` = 37957) and stalls from rounding. This is the out-of-tune bug. |

### B. Found in code review (Act mode writes a failing test first for each)

- U1 Encoder mapping: Felucca roles map SELECT=0, ALGO=1, PRESETS=6, KNOB1..4=2..5. Easel uses raw indexes with its own enum, so printed labels and the Quick Reference disagree. Route through the panel table (`panel_enc` / `panel.enc[]` / `panel.dir[]`).
- U2 No acceleration. Port Felucca `accel()` (`ui_input.c`, ACC_GAP 40, ACC_RATE 50, cap x4/x8) for value knobs only.
- U3 The manual's "knobs turn but OLED does not update": add a per-strip dirty mask and a forced value footer.
- U4 Unreachable from the UI today: osc fine, symmetry, morph, mod osc wave/destination, LPG cutoff, envelope sustain/cycle (only via EDIT+ENV), Pulser rate, clock source, random stepped/smooth, inverter, pressure scale, arp octave/gate/division/latch, MIDI settings.
- U5 Only PATCHBAY/SCOPE/CONFIG/LOAD/SAVE/CAL exist. No 208C, envelope or sequencer/keyboard page, and SCOPE and CONFIG have no navigation path at all.
- U6 EDIT+keys 0..11 plates vs. EDIT+encoders patchbay layer: releasing EDIT with a plate key held can stick the note.
- U7 No LEDs for sequencer step, clock, page, arp.
- U8 `AF_L` lacks `Z` and lowercase (handled by decision 3).
- M1 MIDI Start/Continue/Stop do not reset sequencer/arp. USB loss and CC 120/123 do not release MIDI notes.
- P1 (UNCONFIRMED) Some destinations may not be applied by the engine (`PIT`, `L1S`, `L1C`, `L2S`, `L2C`, `SPR`, `MAS`). Only `OSC_FM`, `OSC_AM`, `WF_DRIVE`, `WF_MORPH` are visibly consumed in `engine_control_block`. Confirm with T-PB-1 first.
- B0 No splash: `easel_main.c` fills green for 400 ms then black.

## 2. File-by-file blueprint

### 2.1 `easel_env.c`, `easel_dual_lpg.c`, `easel_218e.c` (glide): precision first (E1, E2, G1)
- Keep state at higher precision (Q15 << 15 accumulator, output `acc >> 15`) so small steps never round to 0.
- Stages end when the remaining error is under a small threshold: snap to target, advance stage; LPG clears `struck`.
- Portamento 0 = no filter: `glided = pitch` directly (fixes the 1.73 semitone flat error).
- Multiplies are 64-bit, no 64-bit division. Coefficients from `easel_ms_to_k24` (constant divisor) or a small table.

### 2.2 `easel_engine.c` / `.h`: clock, pulses, sequencer, destinations
- One shared clock computed once per block: `edge` is true for exactly one block. Sources: INT (Pulser, phase step scaled by CTL, fixes S1), MIDI (24 ppqn ticks divided by `div`), EXT (rising edge of patched PUL/KPU). Sequencer, arp and random S&H advance only on `edge` (fixes S3: remove `kb_pulse` and arp pulses from the clock `trig`).
- `seq.pulse`, Pulser pulse and `kb.pulse` become one-shot pulses of ~5 ms (down-counter), then cleared (fixes S2).
- Sequencer: steps 3..5, position wraps when shortened; RAND never repeats the same step twice in a row; ADDR jumps to the addressed step (EDIT + keys 0..4 on page 3). Live step edit writes a target; the CV slews to it in ~2 ms (no clicks). `easel_engine_transport(start|stop|cont)` resets sequencer and arp position on Start.
- P1: only after T-PB-1: apply `dst[]` for LPG1/2 strike and cutoff, pitch, spring mix and master each block, clamped.
- New plain setters: osc fine, symmetry, morph, mod osc wave and destination, LPG cutoffs, env mode (single/sustain/cycle), clock source/division, random stepped/smooth, inverter amount, pressure scale, arp octaves/gate/division/latch.

### 2.3 `easel_218e.c` + `easel_modules.h`: note list and arpeggiator (A1-A4)
- `uint8_t note[16]` plus owner bitmask (`OWN_KEY=1`, `OWN_MIDI=2`). Note-on adds the owner bit and moves the note to newest; note-off clears that owner's bit and removes the entry only when no owner remains (order-preserving). Notes clamped 0..127. Mono = last-note priority; gate falls only when the list is empty.
- `key_note[27]` remembers the note each physical key started, so a release removes exactly that note even if the octave changed meanwhile; same for EDIT plate keys (fixes U6).
- Arp: UP, DOWN, UP/DOWN (no repeated end notes), RANDOM, ORDER; octaves 1..3; gate 10..100 % of the measured clock period; division 1/1..1/16 (MIDI: 24/12/6/3 ticks); latch (first key after all released replaces the held set). Arp off releases its gate and returns to mono. Functions: `arp_reset()`, `release_owner(OWN_MIDI)`, `all_off()`.

### 2.4 `easel_midi.c` / `.h`, `easel_midi_clock.c`
- Note on/off call `note_on/off(..., OWN_MIDI)`; velocity 0 = off. CC 120/123, `midi_usb_lost`, and input overflow call `release_owner(OWN_MIDI)`.
- Start/Continue/Stop call `easel_engine_transport`. Clock ticks counted by a division counter; REC sync sets clock source MIDI. Keep CC 1/7/11/64/65/74/75, PC 0..31, channel pressure, OMNI/1..16.

### 2.5 `easel_ui.h` / `easel_ui.c`: pages, splash, control table
- Pages: `SPLASH, 208C, ENV (env/pulser/random), SEQKB (sequencer + 218e + arp), PATCH (11x11), SCOPE, SYS (presets/MIDI/calibration)`, plus modals LOAD, SAVE, CAL.
- Splash: `splash_until_ms = now + 1800`. The first key/button/encoder event ends it AND is swallowed (no parameter change, no note). Then go to page 1.
- `dirty_strips` 3-bit mask; `last_param`/`last_ms` drive a 1.2 s "NAME VALUE" footer on every page and the scope overlay.
- One `const` control table (page, layer, role, name, get, set, min, max, accel) drives editing, drawing, tests and footer, so no parameter can be unreachable.
- Patchbay toggle (decision 2): KNOB3 on page 4; two detents in the same direction within 400 ms required; right = connect at last non-zero amount (or full), left = 0; connected is defined only as `amount != 0`.

### 2.6 `easel_ui_input.c`
- All encoders via the panel table (`panel_enc(EN_*)`, honouring `panel.dir`). `accel()` only on rows flagged `accel`.
- PRESETS encoder = page change, one per detent, no wrap. HOME tap = page 1, HOME hold 800 ms = calibration.
- EDIT is a held state; releasing it clears the shift layer but not notes held by keys.

### 2.7 `easel_ui_draw.c`
- Each page is `draw_page(strip)` over the three 240x80 strips (existing `cv_oy`/clip approach), ink on background only; layout lint must pass.
- Helpers: `knob_cell()`, `slider5()` (five vertical step sliders, active step filled, cursor framed, steps beyond the count dimmed), `matrix11()` (active cable = filled dot, negative = hollow, cursor double frame, source label inverted while its source is non-zero = live activity).
- **Splash:** double frame, corner ticks, small sine-to-fold glyph from lines; "Datzes" in `AF_M` on top; "EASAL V1" in `AF_L` below (` #+-./0-9A-Y` covers every character); footer in `AF_S`: `208C 218e  Felucca 1.8.2`. Each line must fit its strip, centred with `text_w`.
- Pages: (1) 208C osc coarse/fine, timbre, symmetry, morph, FM index, mod osc freq/range/wave/destination, LPG1/2 level + cutoff + mode. (2) env attack/decay/sustain on-off/self-trigger, Pulser rate, clock source INT/MIDI/EXT, trigger routing, random stepped/smooth, inverter. (3) 5 sliders, active-step marker, step count 3..5, mode SEQ/RAND/ADDR, portamento, pressure scale, arp mode/octaves/gate/division/latch. (4) 11x11 matrix, cursor, active cables, activity. (5) scope of `mon_out` + overlay of the last changed parameter. (6) 32 slots with preview and autosave marker, load/save, MIDI channel/CC/clock, pressure calibration.

### 2.8 Encoder map (roles; matrix encoders SELECT=0, ALGO=1, PRESETS=6, KNOB1..4=2..5)

| Page | SELECT | ALGO | K1 | K2 | K3 | K4 |
|---|---|---|---|---|---|---|
| 1 208C | Osc coarse | Timbre | FM index | Morph | LPG1 level | LPG2 level |
| 1 + EDIT | Osc fine | Symmetry | Mod osc freq | Mod destination | LPG1 cutoff | LPG2 cutoff |
| 2 | Attack | Decay | Pulser rate | Random rate | Inverter amount | Random level |
| 2 + EDIT | Env mode | Clock source | Trigger routing | Random stepped/smooth | Inverter offset | none |
| 3 | Step count | Step 5 | Step 1 | Step 2 | Step 3 | Step 4 |
| 3 + EDIT | Seq mode | Portamento | Pressure scale | Arp mode | Arp octaves | Arp gate % |
| 4 | Source row | Destination column | Amount (accel) | Amount fine | Connect/disconnect | none |
| 5 | Channel | Timebase | Timbre | FM | LPG1 | LPG2 |
| 6 | Row | Value | none | none | none | none |

PRESETS knob = page change everywhere. Buttons: FX/SCL = LPG1/2 mode, LFO = mod range (EDIT+LFO wave), ENV = trigger (EDIT+ENV sustain), SEQ = run (EDIT+SEQ mode), ARP = on/off (EDIT+ARP latch), PLAY = Pulser run, REC = MIDI sync, GLO+SELECT = master trim, OCT+/- octave, HOME page 1 / hold calibration, SAVE tap load / hold save.

### 2.9 LEDs
HOME/ENV/SEQ/SAVE show the active page; key LEDs 0..4 show the sequencer step on page 3 (active lit, others dim up to the step count); PLAY pulses on each clock edge; EDIT on while held; ARP on, breathing when latched; REC on with MIDI sync. Only existing `fm1_led[]`, `fm1_led_dim[]`, `fm1_led_breath[]`.

### 2.10 `firmware/src/easel_main.c`
- Draw the splash right after `lcd_init`/GFX are up, before the autosave restore. Replace the green fill and the blocking 400 ms delay with the non-blocking splash state; the main loop (watchdog, MIDI, LEDs, UI frame) runs during the splash.
- Bootguard, UBOOT entry (OCT- + OCT+ 5 s) and fault handler untouched. `easel_only.c` is not compiled; leave it alone.

### 2.11 `easel_preset.c` / `.h`
- Add the new parameters, bump version, migrate v1 records with defaults; `_Static_assert` the record fits one payload (< 3840 B). Saves only through the unchanged storage API. Autosave remembers the current page.

### 2.12 Docs
- `ARCHITECTURE_BUCHLA.md`: "V1 Polish" section (clock, ownership, pages, golden regeneration log).
- `EASEL_QUICKREF.md` (Desktop/Cline_Ordner): add "PRESETS knob changes pages; it does not load presets" and the corrected encoder table. Optional, last.

## 3. Tests (new files in `tests/`, use `easel_common.h`, registered in the Easel block of `tests/run_tests.sh`)

Also register the existing `test_easel_ui`, `test_easel_midi`, `test_easel_preset` if not yet run by the script (they are: loop `for t in ui midi preset`).

| File | Checks |
|---|---|
| `test_easel_patchbay_dst.c` (T-PB-1, FIRST) | For each destination (`PIT L1S L1C L2S L2C SPR MAS`) patch a constant source and assert the engine output/state changes. Decides whether P1 wiring is needed. |
| `test_easel_env_timing.c` | E1, E2, G1: attack/decay finish within +-10 % of table times; LPG env falls under -60 dB and `struck` clears; glide reaches target within 1 cent; porta 0 exact for notes 41..79. |
| `test_easel_clock_seq.c` | 4 Hz Pulser gives 8 +-1 steps in 2 s; stage pulse high <= 5 ms per step; stopped Pulser = 0 steps; length 3/4/5 wraps; RAND never repeats; ADDR jumps; MIDI Start resets to step 0; 24 ticks at 1/4 = 1 step; live step edit settles within 2 ms without a jump larger than the slew; SEP patched to L1S strikes once per step. |
| `test_easel_218e_notes.c` | Re-run every A1..A4 probe; last-note priority; owner bits; USB loss releases only MIDI notes; octave change while a key is held; EDIT plate key released after EDIT. |
| `test_easel_arp.c` | UP, DOWN, UP/DOWN (no repeats), RANDOM (covers all notes), ORDER; octaves 1..3; gate %; latch; one held note released; keys + MIDI mixed; arp off = mono; no steps without clock edges. |
| `test_easel_ui_pages.c` | Walk every control-table row on each page/layer: value changes and is drawn; PRESETS encoder visits 6 pages, no wrap, one per detent; role-to-encoder mapping via the panel table; accel (1 detent/100 ms = x1, 12 detents/120 ms >= x4); releasing EDIT is clean; **patchbay toggle threshold: one detent right does NOT connect, two within 400 ms do; left sets 0; connected == (amount != 0)**. |
| `test_easel_splash.c` | Splash on boot, page 1 after 1800 ms; first input ends it and is swallowed; strip render has non-background pixels for "Datzes", "EASAL" and "V1" inside their strips (V1 fits in `AF_L` on its strip). |

- Layout lint: render splash + all pages with the `ui_render.c` hooks (or a small `tests/easel_render.c`); no text outside its strip.
- Golden WAVs: regenerate only `env, dual_lpg, 218e, pulser, seq_5step, full` (record each in `ARCHITECTURE_BUCHLA.md`). All others must match byte for byte.

## 4. Act-mode run order

0. Save this plan (done).
1. `git status`; `git diff --stat` on the protected paths as baseline.
2. Write `test_easel_patchbay_dst.c` and the failing tests for S1..S3, A1..A4, E1, E2, G1 first. Confirm they fail on current code.
3. Engine: E1/E2/G1 precision, then clock (S1/S3), pulses (S2), sequencer, note list (A1..A4), arpeggiator, MIDI. Wire P1 destinations only if T-PB-1 demands it.
4. UI: control table, pages and splash state, input, drawing, LEDs, preset v2, `easel_main.c`.
5. **Build size check right now** (`EASAL_BUILD=1 ./build.sh --release 1.0.0`, image <= `0x8DFBC`); trim before continuing if over.
6. Remaining tests; run `tests/run_tests.sh`; regenerate the six goldens and rerun until all pass.
7. Final build `EASAL_BUILD=1 ./build.sh --release 1.0.0` with
   `AC79_SDK=/Users/thomasdatzmann/fw-AC79_AIoT_SDK` and
   `JIELI_TOOLCHAIN=/Users/thomasdatzmann/.jieli/jieli-linux-toolchains-20260730.1`.
8. Checks: image size; `.ram_text` has no calls; `grep -c 'divdi3\|udivdi3\|moddi3' build/felucca.dis` = 0; no malloc in easel sources; protected-path diff unchanged from baseline.
9. Export (file copy only, no flashing):
   `cp /Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.fwsc /Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.prev.fwsc`
   then `cp build/release-1.0.0/easel-1.0.0.fwsc /Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.fwsc`; compare `shasum -a 256` with `SHA256SUMS`.
10. Update `ARCHITECTURE_BUCHLA.md` (and the Quick Reference note); write the summary.

## 5. Risks
- Preset v2 too big for a slot: drop the slot name, keep the preview.
- `.text` over `APP_SLOT`: move draw tables to `const`, shorten strings, share helpers.
- Splash pixel test depends on font metrics in `build/gen/ui_fonts.h`.
- Golden regeneration hides real regressions if done broadly: only the six listed files.
