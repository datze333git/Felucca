# ARCHITECTURE_BUCHLA.md — Pure Buchla Music Easel on the M-VAVE FM-1

**Felucca 1.8.2 → Buchla Music Easel (208C + 218e) emulation.**

Target MCU: JieLi AC79 (`pi32v2` core). Sample rate 44.1 kHz, double-buffered I2S (ALNK0).
No FPU, no dynamic allocation in the audio path, all fixed-point (Q15/Q16/Q32 via `obv_dsp.h` / `obv_tables.h`).

---

## 1. PURPOSE

Replace the multi-track Felucca synthesizer (4 parts, 14 engines, drum grid, step sequencer)
with a single dedicated, faithful Buchla Music Easel: the 208C complex oscillator / modulation
sources / dual LPG, plus the 218e touch keyboard, driven from the FM-1's physical keys, encoders
and buttons, with a Buchla-inspired monochrome OLED UI, a virtual patchbay, and flash patch storage.

This is a *standalone* firmware: build identity `FM-1_EASAL`, produced by `tools/build.py`
when `EASAL_BUILD=1` (single-core: `FELUCCA_CPU2` forced off).

---

## 2. FILES TO KEEP vs. REMOVE / DECOUPLE

### KEEP UNTOUCHED (BSP & recovery layer, `firmware/bsp/` submodule)
- `firmware/bsp/chip/*` — full chip HAL (rom, irq, sys, timer, usb, flash, ota, cpu1, uart, gpio, guard, perf, time, xip)
- `firmware/bsp/boards/fm1/*` — `fm1_input.h`, `fm1_audio.h`, `fm1_lcd_hw.h`, `fm1_adc.h`, `fm1_led_anim.h`
- `firmware/bsp/loader/` — the update loader (UBOOT `uboot.boot` handling, UC25HQ80 flash)
- `firmware/bsp/chip/usb.c` — USB device descriptors (MIDI + audio + CDC) + OTA/UBOOT SysEx plumbing.
- **Never touch**: flash erase/write safety routines (`storage_hw.c`, `ota_hw.c`, `fm1_flash.h`), the boot-loop guard, UBOOT entry (`OCT- + OCT+` held → `fm1_enter_uboot`). No hardware flashing without explicit user confirmation.

### KEEP (shared building blocks / infrastructure)
- `firmware/src/obv_dsp.h`, `firmware/src/obv_tables.h` — OberVave fixed-point DSP primitives + tables (generated).
- `firmware/src/lcd.c`, `firmware/src/gfx.c` — panel/OLED driver + drawing primitives.
- `firmware/src/storage.c`, `firmware/src/storage_hw.c`, `firmware/src/settings_persist.c` — safe A/B-sector flash storage (Easel patch slots are extra A/B pairs at `0xA0000..0xDFFFF`, compiled in only with `FELUCCA_EASEL_STORAGE=1`, which `easel_main.c` sets; a Felucca build never sees them).
- `tests/` (host unit/regression tests) and `web/` (WASM emulator) — must keep building/running.
- `tools/build.py`, `tools/fm1pkg_make.py` — packaging; `EASAL_BUILD=1` already switches identity + main TU.

### REMOVE / DECOUPLE (Felucca legacy application layer — NOT compiled in the Easel build)
- `firmware/src/felucca.c` (main TU), `firmware/src/main.c`'s Felucca init body (replaced by `easel_main.c`)
- `firmware/src/engines.c` and every `eng_*.c` engine implementation
- `firmware/src/voice.c`, `mod.c`, `seq.c`, `fx.c`, `slicer.c`, `audio.c` (Felucca multi-track DSP)
- `firmware/src/ui.c`, `ui_draw.c`, `ui_input.c`, `ui_layer.c`, `ui_graph.c`, `ui_menu.c`, `editor*.c`, `menu_items.c`, `perform.c`, `icons.c`, `panel.c`, all `ui_*` (multi-track UI)
- `firmware/src/{project.c,song_chain.c,favorites.c,category.c,upreset.c,motion.c,chord.c,console.c,...}` (project/preset/sequence machinery)
- `firmware/src/easel_only.c` (interim monolithic main; superseded by `easel_main.c`)
- `firmware/engines/` submodule — kept as a git submodule for reference; its sources are not compiled when `EASAL_BUILD=1`.

**Architecture rule:** the Easel build compiles only `hal/` (`bsp/chip` + `boards/fm1`), the shared
`lcd/gfx/obv_*`, `storage*`, and the new `firmware/src/easel/` tree + `easel_main.c`. No Felucca engine symbol may reach the linker.
---

## 3. MODULE MAP — `firmware/src/easel/`

| File | Role |
| --- | --- |
| `easel_types.h` | Q15 types, parameter descriptors, mod-source enum, patchbay types, 218e types (exists — expand). |
| `easel_engine.h` / `easel_engine.c` | Engine config/state/top-level API; the audio-rate process loop that wires all modules (exists — expand). |
| `easel_osc.c` | Complex (Principal) oscillator: triangle/sine, V/Oct + linear FM, FM-index attenuverter, hard/soft sync. |
| `easel_modosc.c` | Modulation oscillator: audio/LFO ranges, tri/saw/sq, routed to FM / Timbre / AM. |
| `easel_wavefolder.c` | Multi-stage asymmetric diode-style wavefolder + symmetry/offset + morph (sine→folded→saw/sq). |
| `easel_dual_lpg.c` | Dual 292-style LPGs: vactrol nonlinear response, modes LPF / VCA / Combo, ch1=osc, ch2=modosc/aux. |
| `easel_seq_5step.c` | 5-step Sequential Voltage Source: 3–5 stages, per-step CV, stage pulses, seq/random/addressable modes. |
| `easel_env.c` | Envelope Generator: ASD + sustain on/off, self-trigger (cycling), pulse out. |
| `easel_pulser.c` | Internal-rate clock / MIDI-clock-synced trigger generator, trigger→pulse routing. |
| `easel_random.c` | Source of Uncertainty: stepped (S&H) + smooth/fluctuating random CV. |
| `easel_218e.c` | Touch keyboard: mono pitch CV, pressure/velocity CV, pulse out, portamento, preset voltage plates, arpeggiator. |
| `easel_inverter.c` | CV inverter / attenuverter / 2-input mixer. |
| `easel_patchbay.c` | Virtual patch matrix: N sources → M destinations, per-route amount + polarity. |
| `easel_midi.c` | MIDI handling: notes→218e, CC map, clock→Pulser, MPE/pressure, program change→patch load. (M3) |
| `easel_preset.c` | Patch save/load to flash (knobs + patchbay + sequencer + config), autosave. (M3) |
| `easel_fx_delay.c` | Stereo / ping-pong delay (exists — keep/extend). |
| `easel_fx_reverb.c` | Hall reverb (exists — keep/extend). |
| `easel_fx_spring.c` | Lightweight spring-reverb emulation in a `pi32v2` budget. |
| `easel_ui.c` / `easel_ui_draw.c` / `easel_ui_input.c` | Buchla OLED UI, rendering, FM-1 control mapping. (M3) |
| `easel_main.c` | Replacement main TU: boot, ISR wiring, main loop. (Supersedes `easel_only.c`.) |

---

## 4. SIGNAL CHAIN (208C)

```
218e keys ──portamento──► Complex Osc Pitch (V/Oct)
MIDI notes ──┘                    ▲
                                 │ linear FM (Index ∘ Mod Osc)
Mod Osc ──FM──► Complex Osc pitch ◄──┘
        ──AM──► Complex Osc amplitude
        ──Timbre──► Wavefolder drive
                                │
Complex Osc ──► Wavefolder ──► LPG 1 (292: LPF/VCA/Combo) ──┐
Mod Osc ──────►                                            │
5-Step Seq / Env / Random / Pulser ──► control sources     │
Inverter / attenuverter ──► virtual patch destinations      │
                                                           ▼
                                     West Coast Mixer ──► Spring Reverb ──► Limiter ──► FM1 I2S
```

---

## 5. FM-1 ENCODER / BUTTON / KEY MAPPING

Primary performance layer; shift = hold **EDIT**. (Full detail in `easel_ui_input.c`.)

| Control | Primary | Shift (EDIT held) |
| --- | --- | --- |
| EN0 SELECT | Complex Osc Frequency (coarse) | Patch source |
| EN1 ALGO | Complex Osc Timbre (fold drive) | Patch destination |
| EN2 PRESETS | Mod Osc Frequency | Patch amount/polarity |
| EN3 KNOB1 | Mod Osc FM Index (attenuverter) | LPG 1 cutoff/level |
| EN4 KNOB2 | Mod Osc AM Depth | LPG 2 cutoff/level |
| EN5 KNOB3 | Env Attack | Sequencer step CV (1–5) |
| EN6 KNOB4 | Env Decay | Sequencer length/mode |
| OCT− / OCT+ | 218e octave shift | — |
| FX | LPG 1 mode (LPF/VCA/Combo) | — |
| SCL | LPG 2 mode (LPF/VCA/Combo) | — |
| ENV | Manual envelope trigger | Env self-trigger on/off |
| LFO | Mod Osc audio/LFO range | Mod Osc wave (tri/saw/sq) |
| EDIT | (hold) shift layer | — |
| GLO | Master level | — |
| HOME | Patchbay view | — |
| SAVE | Save patch (hold: slot) | — |
| ARP | 218e arpeggiator on/off | Arp mode |
| SEQ | 5-step sequencer run/stop | Seq mode (seq/random/addr) |
---

## 6. MILESTONES (M1–M4)

### M1 — Minimal standalone Easel firmware skeleton (compile + sound + host/WASM)
1. Create `easel_main.c` (boot + `fm1_cstart`/`fm1_main`/`fm1_alnk0_irq`/`fm1_timer5_irq`) that calls the Easel engine; decouple from all Felucca engines.
2. Wire audio ISR → `easel_engine_process`; MIDI UART/USB → `easel_engine_clock_update`; input → UI stub; OLED → splash.
3. Point `tools/build.py` at `easel_main.c` when `EASAL_BUILD=1`.
4. Verify `./build.sh` → `build/easel.fwsc`, `tests/run_tests.sh` builds+renders, `web/` emulator loads.
**Done when** a `.fwsc` builds cleanly and host tests + WASM pass, with zero Felucca engine symbols linked.

### M2 — Complete 208C + 218e DSP engine + virtual patchbay
Implement all modules in §3 (complex osc, mod osc, wavefolder, dual LPG, 5-step seq, env, pulser, S-of-U, 218e, inverter, patchbay, spring reverb), module-by-module, each with a host unit test capturing a golden WAV.

### M3 — Buchla OLED UI + FM-1 mapping + MIDI + flash patch storage
Implement `easel_ui*.c` (panel / patchbay / scope / config pages), control mapping of §5, MIDI handling, and `easel_preset.c` (32 flash slots + autosave) via `storage.c`.

### M4 — Verification, packaging, final export (**DONE — see §12**)
Run full host tests + WASM, run `./build.sh --release`, validate the `.fwsc`, and copy the verified binary to
`/Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.fwsc`.

**M4 checklist:** Easel host tests (12 golden WAVs + full-engine render + UI/MIDI/preset logic) ✅ ·
release `.fwsc` built + validated (SHA256 matches `SHA256SUMS`) ✅ · verified binary exported to
`/Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.fwsc` ✅ · WASM emulator ⏳ (deferred,
`emcc` absent).

---

## 7. BUILD

```sh
export AC79_SDK=/Users/thomasdatzmann/fw-AC79_AIoT_SDK
export JIELI_TOOLCHAIN=/Users/thomasdatzmann/.jieli/jieli-linux-toolchains-20260730.1
export EASAL_BUILD=1
./build.sh --release 1.0.0     # build/release-1.0.0/easel-1.0.0.fwsc
cp build/release-1.0.0/easel-1.0.0.fwsc /Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.fwsc
```

`tools/build.py` notes: `PRODUCT = "FM-1_EASAL"`, `CPU2 = False`, `main_src = easel_main.c` when `EASAL_BUILD=1`.

---

## 9. M1 STATUS (verified)

- `firmware/src/easel_main.c` created (boot + `fm1_cstart`/`fm1_main`/`fm1_alnk0_irq`/`fm1_timer5_irq`); boot-loop guard, UBOOT entry (`OCT-+OCT+` held 5 s), WDT, IRQ init, hardware guards preserved.
- `tools/build.py` main source → `easel_main.c` on `EASAL_BUILD=1`.
- `firmware/src/obv_dsp.h` given an include guard (was double-included by the multiple Easel module .c files in one TU — caused redefinition errors).
- **Verified build** (`EASAL_BUILD=1 ./build.sh --release 1.0.0`):
  - `build/felucca.bin` = **7992 B** app (complete decoupling: RAM `.data+.bss` 4000 B, pool 0 B).
  - `build/easel-1.0.0.fwsc`, identity **FM-1_EASAL**, 610286 B; release copied to `build/release-1.0.0/`.
  - Checks: image under slot, entry stub correct, "one core: no second-core code", "register access: hal/ only".
  - **0** Felucca engine symbols in the image; 57 Easel/boot symbols linked.
- Host DSP primitive test (`firmware/easel/tests/test_engine.c`) compiles with host gcc and passes.
- Remaining for M1 to be fully "closed": a dedicated Easel audio-render host test (`tests/` + `web/` WASM emulator port) — the Felucca multi-track `web/editor.html` does not exercise the Easel engine. This is best bundled with M2/M3 verification.

**M1 checklist:** firmware skeleton compiles for `pi32v2` ✅ · zero Felucca engine linking ✅ · `.fwsc` packaged ✅ · host DSP test ✅ · `web/` WASM Easel emulator ⏳ (bundled into M2/M3).

---

## 10. M2 STATUS (verified)

All §3 DSP modules implemented, wired into the §4 signal chain in `easel_engine.c`,
each with a host unit test that renders a **golden WAV** into `tests/easel_golden/`.
The golden renders are byte-for-byte compared by `tests/run_tests.sh`.

### Modules (`firmware/src/easel/`)

| Module | File | Host test | Key features |
| --- | --- | --- | --- |
| Complex Oscillator | `easel_osc.c` | `tests/test_easel_osc.c` | triangle/sine, V/Oct (`pitch_inc`), linear FM with index attenuverter, hard/soft sync, Q32 phase |
| Modulation Oscillator | `easel_modosc.c` | `tests/test_easel_modosc.c` | audio/LFO ranges, tri/saw/sq |
| Wavefolder | `easel_wavefolder.c` | `tests/test_easel_wavefolder.c` | 4-stage asymmetric diode fold, symmetry, offset, morph sine→folded→saw/sq |
| Dual LPG | `easel_dual_lpg.c` | `tests/test_easel_dual_lpg.c` | 292-style vactrol (Q24 one-pole), LPF/VCA/Combo via the ladder filter |
| 5-Step Sequencer | `easel_seq_5step.c` | `tests/test_easel_seq_5step.c` | 3–5 stages, per-step CV, stage pulses, seq/random/addressable |
| Envelope Generator | `easel_env.c` | `tests/test_easel_env.c` | ASD, sustain on/off, self-trigger (cycle), pulse out |
| Pulser | `easel_pulser.c` | `tests/test_easel_pulser.c` | internal rate (Q32) or MIDI-clock (24 ppqn divider) |
| Source of Uncertainty | `easel_random.c` | `tests/test_easel_random.c` | xorshift S&H + one-pole smooth/fluctuating |
| 218e Touch Keyboard | `easel_218e.c` | `tests/test_easel_218e.c` | mono pitch CV, pressure/velocity CV, pulse, portamento, 12 plates, arpeggiator |
| Inverter/Attenuverter | `easel_inverter.c` | `tests/test_easel_inverter.c` | 2-input bipolar mixer |
| Virtual Patchbay | `easel_patchbay.c` | `tests/test_easel_patchbay.c` | 11 sources × 11 destinations, Q15 amounts/polarity |
| Spring Reverb | `easel_fx_spring.c` | `tests/test_easel_fx_spring.c` | 4 comb + damp tank, int16 delay lines, wet/dry |
| Engine (integration) | `easel_engine.c` | `tests/test_easel_engine.c` | §4 chain: kb→osc→wf→LPG1, modosc→LPG2, mixer→spring→limiter |

### Wiring (`easel_engine.c`)

The engine owns one `easel_engine_state_t` (no allocation in the ISR). Per block it
advances the control sources (pulser edge → env trigger, LPG1/LPG2 strike, seq + random
clock, arp clock), runs the patchbay, then per sample renders
`kb → osc (FM/AM from mod osc) → wavefolder → LPG1`, `modosc → LPG2`, sums through the
West Coast mixer, the spring reverb and the output limiter.

### Fixed-point & target notes

- All audio Q15 (`int32_t`), phases Q32, one-pole coefficients Q24; no FPU, no
  `malloc`, no 64-bit **division** on the target (constant divisors only — the pulser
  folds its rate to a constant 32-bit divide, matching the pi32v2's `__udivdi3`-less lib).
- `easel_modules.h` declares every module's state struct + API, shared by the modules,
  the engine and the host tests (each test includes the module `.c` directly, as the M2
  plan's test template).
- `firmware/src/obv_tables.h` `#define CTL` is now guarded so the Easel build's CTL=128
  (`easel_types.h`) stays consistent with the host tests.

### Verification

- `tests/run_tests.sh` builds and runs 13 Easel tests, each rendering
  `build/host/test_easel_<m>.wav` / `build/host/easel_full.wav` and diffing against
  `tests/easel_golden/` (byte-for-byte). **All pass.**
- Golden files are regenerated on a deliberate DSP change by re-running the tests and
  copying the WAVs; a stray DSP change fails the diff.
- **Firmware** (`EASAL_BUILD=1 ./build.sh --release 1.0.0`):
  - `build/felucca.bin` = **13548 B** app; RAM `.data+.bss` 13664 B of 73728; pool 0 B.
  - `build/easel-1.0.0.fwsc`, identity **FM-1_EASAL**, 610286 B.
  - Checks pass (image under slot, entry stub, one core, register access hal/ only).
  - **0** Felucca engine symbols in the image (`eng_*`, `voice_*`, `mod_*`, `fx_*`,
    `seq_*`); 94 Easel/boot symbols linked.

**M2 checklist:** 12 modules implemented + engine wired ✅ · 13 golden-WAV host tests
pass ✅ · firmware builds clean ✅ · zero Felucca symbols ✅ · signal chain matches §4 ✅ ·
WASM emulator ⏳ (M3).

---

## 11. M3 STATUS (verified)

Buchla OLED UI, the §5 FM-1 control mapping, USB + TRS MIDI and the 32-slot
flash preset store (slot 31 = autosave). All host logic tests pass, the
firmware builds clean, the M2 golden renders are untouched.

### UI (`easel_ui.c`, `easel_ui_draw.c`, `easel_ui_input.c`)
- Pages: `PATCHBAY` (the 11×11 virtual patch matrix), `SCOPE` (rolling
  window), `CONFIG` (MIDI ch / clock / arp / portamento / spring), `PRESET
  LOAD` (SAVE tap), `PRESET SAVE` (SAVE hold), `CALIBRATE` (long HOME).
- §5 mapping on the measured panel table: SELECT/ALGO/PRESETS/KNOB1-4,
  OCT-/OCT+ octave, FX/SCL = LPG modes, ENV trigger, LFO range/wave,
  EDIT shift layer (patch source/dest/amount, LPG levels, seq step CV/length),
  GLO=master fine-trim, ARP/SEQ/PLAY toggles, REC = clock sync.
- Keys F3..G5 → 218e pitch + velocity; pressure (FM1_INPUT_ANALOG / _PROBE)
  → the 218e pressure CV; EDIT + keys 0..11 play the preset-voltage plates.
- Rendering: monochrome 240×240 in three 240×80 strips (the `gfx.c` canvas is
  240×124); the UI is strip-aware and never draws outside its canvas. LEDs are
  computed by `easel_ui_leds` and echoed into the matrix by `easel_main.c`.
- The state machine is BSP-free and host-testable (`tests/test_easel_ui.c`).

### MIDI (`easel_midi.c`)
- Consumes the shared 4-byte USB-MIDI ring (`usb.c` `midi_in_q`, source-tagged
  1 USB / 2 TRS) exactly as `seq.c` does; no extra endpoint callback.
- Note on/off → 218e (mono, retriggering gate), CC 1/7/11/64/65/74/75 map,
  Program Change 0..31 → preset load, MIDI Clock/Start/Stop → Pulser (gated by
  the clock-source setting), channel pressure → 218e pressure CV; the channel
  filter is `eng.midi_ch` (0 = OMNI). An overflow flood releases all notes.
- `tests/test_easel_midi.c` feeds the ring on host.

### Flash presets (`easel_preset.c` + the `storage.c` extension)
- (RC2) The extension is compile-time: `storage.c` only has `OBJ_EASEL0` when `FELUCCA_EASEL_STORAGE=1`
  (default 0 = Felucca v1.8.2 code; ids >= `OBJ_COUNT` then reach no flash). `easel_main.c` and the Easel
  host tests set it; `tools/build.py` never does. `tests/storage_easel_test.c` counts flash accesses in both modes.
- `storage.c` gained `OBJ_EASEL0 = OBJ_COUNT` .. +31: 32 A/B sector pairs
  mapped to `0xA0000..0xDFFFF` (256 KB of `FL_DATA` unused by the Easel build:
  sample slots + upreset bank are Felucca app areas, decoupled), reusing the
  exact commit-record semantics (magic/type/slot/seq/CRC, torn writes keep the
  last copy). The payload carries its own `EASL` magic + version + CRC16, so a
  stale object is never taken.
- Payload = the whole working patch: freq/FM/AM/FOLD, envelope ASD, mod osc,
  both LPGs (mode/level/Q24 decay), 218e (portamento, arp, 12 plates),
  5-step seq (len/mode/step CVs), pulser (rate/run/sync), mixer + master,
  spring, MIDI channel + clock source, and every of the 11×11 patchbay amounts.
- SAVE = slot, PLAY on the browser = load, hold SAVE = save page; MIDI Program
  Change loads too. Autosave: dirty + 5 s idle → slot 31; boot restores it
  (`easel_preset_restore`, banner "RESTORED SLOT 32").
- `tests/test_easel_preset.c` runs the store on a simulated NOR with torn-write
  injection (as `storage_test.c`).

### Verification
- `tests/run_tests.sh`: the 13 M2 golden renders still pass byte-for-byte and
  three M3 logic tests (`test_easel_ui/midi/preset`) pass.
- **Firmware** (`EASAL_BUILD=1 ./build.sh --release 1.0.0`):
  - `build/felucca.bin` = **46412 B** app; RAM `.data+.bss` 15332 B of 73728
    (79 % free); pool 63360 B of 368640.
  - `build/easel-1.0.0.fwsc`, identity **FM-1_EASAL**, 610286 B; release copied
    to `build/release-1.0.0/`.
  - Checks pass: entry stub, image under slot, one core, `.ram_text` no calls,
    register access hal/ only. The image contains only Easel/HAL symbols (127
    distinct `easel_*`); zero Felucca engine/UI symbols.
- On-device verification (OLED, encoders, USB/TRS MIDI, power-cycle restore)
  is pending hardware flashing, which always requires explicit user consent.
- **WASM emulator** (`web/`): deferred — `emcc` (Emscripten) is not installed
  in this environment. Everything else in M3 is complete and host+target green.

**M3 checklist:** UI pages + §5 mapping ✅ · host UI/MIDI/preset logic tests
pass ✅ · firmware builds clean · zero Felucca symbols ✅ · presets A/B + torn
write + autosave/restore ✅ · WASM emulator ⏳ (needs `emcc`, or move to M4).

## 8. SAFETY & RT CONSTRAINTS

- No `malloc`/`free` in the audio ISR; all Easel state is static or in the engine state struct.
- Deterministic per-block processing (`CTL`), no variable-length loops in the hot path.
- Audio-rate DSP in `easel_engine_process`; control-rate (patchbay, sequencer, UI) advances per block.
- Reuse `storage.c` A/B-sector + CRC/sequence semantics — never invent new flash safety.
- Preserve `uboot.boot` / UBOOT entry and the boot-loop guard.
| PLAY | Pulser start/stop | Pulser rate (tap) |
| REC | MIDI clock sync on/off | — |
| Keys 0–26 | 218e keyboard F3–G5 + pressure | Shift: preset voltage plates 1–12 |
| MASTER pot | Output level (post-reverb) | — |

**LEDs:** keys → touchplate status (lit = held, dim = pressure); encoders → value position (breathing at centre).

## 12. M4 STATUS (verified)

Verification, packaging and final export — the M4 milestone of §6 is complete.

### Verification

- **Easel host tests** (re-run directly; the full Felucca regression suite re-checks them too):
  the 12 module golden-WAV renders (`osc modosc wavefolder dual_lpg seq_5step env pulser
  random 218e inverter patchbay fx_spring`), the full-engine golden render
  (`tests/easel_golden/full.wav`) and the three M3 logic tests (`ui`, `midi`, `preset`)
  — **16/16 pass**, byte-for-byte against `tests/easel_golden/`.
- **Release build** (`EASAL_BUILD=1 ./build.sh --release 1.0.0`) already produced the
  verified image: `build/release-1.0.0/easel-1.0.0.fwsc`, **610286 B**, identity
  **FM-1_EASAL**; `build/felucca.bin` = 46412 B app, RAM 15332 B (.data+.bss).
- **`.fwsc` validation**: SHA256 `f9cd1b7bd717b2aeffc2a8c3d3e559a9806dd1f0a2cce3e71b6f9aa060d46437`
  matches `build/release-1.0.0/SHA256SUMS`; the release image is byte-identical to
  `build/easel-1.0.0.fwsc`.
- **Export**: the verified binary was copied to
  `/Users/thomasdatzmann/Desktop/Cline_Ordner/Easal_only_v1.fwsc`
  (SHA256 identical). No CLI flashing was performed — the device is flashed manually by the user.
- **WASM emulator** (`web/`): remains deferred — `emcc` (Emscripten) is not installed in this
  environment; it is the only outstanding item beyond the M4 scope.

**M4 checklist:** host tests ✅ · release build ✅ · `.fwsc` validated ✅ · export ✅ ·

## V1 Polish (Datzes Easal V1)

Plan: `PLAN_V1_POLISH.md`. Tests: `test_easel_clock_seq`, `_arp`, `_218e_notes`, `_env_timing`, `_ui_pages`, `_splash`.

**Clock.** The engine computes one shared clock per control block (`easel_clk_t`). INT = the Pulser, whose phase now advances by `CTL` samples per block (`easel_pulser_process_block`; it used to advance one sample per block, so the clock ran 128x slow). MIDI = the 24-ppqn divider, EXT = a real note-on. `clk.edge` is true for exactly one block per tick. The sequencer, the arpeggiator and the random S&H advance only on that edge, never on a pulse level. The stage pulse, the Pulser output and the key pulse are one-shots of `PULSE_BLOCKS` blocks.

**Precision.** The envelope, the LPG vactrol and the portamento keep a Q30 accumulator (`acc`, output `acc >> 15`), and every step moves by at least one count, so slow stages end. Portamento 0 means no glide. Time conversions use 32-bit constant divisors only.

**Note ownership.** One note list of 16 (`notes`, `own`), each entry with owner bits (key / MIDI). A note-off clears only its owner's bit; an entry goes when no owner is left. Mono priority = the newest note. Keys remember the note they started (`ui.key_note`), so an octave change or an early EDIT release never strands a note. CC 120/123, an input overflow and `easel_midi_usb_lost()` release only MIDI-owned notes.

**Page map.** 1 208C, 2 ENV/PUL/RND, 3 SEQ/KB/ARP, 4 PATCH, 5 SCOPE, 6 SYS; modals LOAD / SAVE / CAL; a splash at boot (1800 ms or the first input, which is swallowed). PRESETS = page select, no wrap. Every knob is a row of `ctl_tab[]` (easel_ui.c): editing, drawing, the value footer and the tests share it. Encoders are read by role through the `easel_panel_enc` table (same layout as panel.c `PANEL_DEFAULT`); `accel()` is ported from Felucca (ACC_GAP 40, ACC_RATE 50) for value rows only. PATCH KNOB3 is a cable toggle with a 2-detent threshold; "connected" is simply amount != 0.

**Patch destinations (P1).** Confirmed unread before V1; now applied each block: PIT, MPH (morph), L1C/L2C (cutoff), L1S/L2S (strike on a rising edge), SPR (spring mix), MAS (master).

**Presets.** Record v2 = the v1 record followed by the V1 controls and the page; v1 records still load with defaults. The storage API is unchanged. The 8-character slot name from the plan was not implemented.

**Golden log (intentional changes).** Regenerated: `dual_lpg`, `seq_5step`, `env`, `218e`, `patchbay`, `full` (precision, one-shot pulses, glide, clock). Unchanged byte for byte: `osc`, `modosc`, `wavefolder`, `pulser`, `random`, `inverter`, `fx_spring`.

**Build.** `EASAL_BUILD=1 ./build.sh --release 1.0.0`: image 83960 B (limit 581564), `.ram_text` has no calls, 0 64-bit division references, no heap in `firmware/src/easel`.

WASM ⏳ · on-device flash ⏳ (manual, by the user).

## 12. RC2 changes (reliability)

- **Storage switch** `FELUCCA_EASEL_STORAGE` (see section 11): Felucca behaviour restored, Easel slots Easel-only.
- **Output gate with release tail** (`firmware/src/easel/easel_gate.h`, used by `audio_block()`): `ei_note` (keys, MIDI, Pulser, arp gate) only OPENS the gate. After the last source the output stays open until it has been below -72 dBFS (peak 8 of Q15) for 16 blocks (46 ms), or for 3445 blocks (10 s, hard limit); the closing block fades linearly to 0. Single writer (audio ISR), no division, no heap. The engine and the envelope are unchanged; all 13 goldens are byte-identical.
- **Note owners** `EASEL_OWN_KEY` 1, `EASEL_OWN_USB` 2, `EASEL_OWN_TRS` 4 (`EASEL_OWN_MIDI` = 2|4). `easel_midi_poll` takes the owner from `midi_in_source` (1 USB, 2 TRS).
- **USB device-mode disconnect**: `usb.c` sets `midi_usb_lost` only in host mode. `easel_main.c` now passes `usb.up && usb.config && !usb.suspended` to `easel_midi_usb_link()` once per main-loop pass; a falling edge (cable pull, host sleep, bus reset) releases the USB-owned notes. Keys and TRS notes are kept. The BSP is read, not changed.
- **Tests**: `tests/run_easel_tests.sh` (standalone, 28 steps), `tests/run_rc.sh` (Felucca target budget + Easel build in a /tmp copy), `tests/storage_easel_test.c`, `tests/test_easel_gate.c`, `tests/test_easel_usb_disconnect.c`.
- **Not done / known**: unverified on hardware (see HARDWARE_VALIDATION.md); the MIDI CC map table, 8-character preset names and the host layout-lint target from the V1 plan are not implemented; `firmware/src/easel_only.c` and `firmware/easel/tests/` are unused by any build or test (kept, see RELEASE_NOTES.md).
