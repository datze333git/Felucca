# Easel V1.0 RC2 – Test Report

Branch `easal`, based on `a5a4692` (RC1) and tag `v1.8.2` (`6162de8`). RC2 commits on top: `baae5ba` (storage), `87e3ce5` (gate, USB), `2ff69ec` (tests), plus the Priority 5 commit (docs, this report).
Host: macOS arm64, clang. **Nothing was flashed. No existing package was overwritten. No existing commit was changed. Nothing was pushed or merged.**
The RC1 report and notes are kept in `~/Felucca-RC-archive/rc1/`.

## 1. Result

| Area | RC1 | RC2 |
|---|---|---|
| Felucca `storage_test` | 3 checks failed | **0 failed**, test file unchanged |
| Felucca build vs v1.8.2 | not compared | **byte-identical** (app and package, section 2) |
| Easel storage slots | always compiled in | only with `FELUCCA_EASEL_STORAGE=1` |
| Release tail, Pulser stopped | 0 % passed | **99.9 % passed** |
| USB disconnect (device mode) | note could stay on | **released**, keys and TRS notes kept |
| Target budget | 57 false failures after an Easel build | 61 of 61 ok, wrong input detected |
| Full suite (`run_tests.sh`, clean Felucca build) | exit 1 | **ALL HOST TESTS PASSED**: 121 sections, 6,919 ok lines, 0 FAIL lines |
| Easel suite on its own (`run_easel_tests.sh`) | not separate | **28 steps, 0 failed**, no `./build.sh` needed |

## 2. Priority 1: storage

* **Cause.** RC1 widened the object-id check in `st_head`, `st_load` and `st_save_to` from `OBJ_COUNT` to `OBJ_COUNT + 32` for every build. Ids 10..41 then reached the flash in Felucca, over the sample and preset-bank area `0xA0000..0xDFFFF`.
* **Fix.** `FELUCCA_EASEL_STORAGE`, default 0. With 0 the object ids end at `OBJ_COUNT` and `st_sector` has no Easel branch. Only `firmware/src/easel_main.c` and the Easel host tests define it as 1. `tools/build.py` and the Felucca build never do.
* **Felucca behaviour restored (measured).** A clean Felucca build of this tree gives `felucca.bin` SHA-256 `a3ac75a646ff1dbb36e6755e9577953b308700d3ea6db2aaea3fec3b9c57fbc7` and `felucca.fwsc` `265d8f23b9fe0284288f17e89a23a72da7e74f46520b679410f66e1e1e1d8d8c`. A clean build of tag `v1.8.2` gives the same two hashes.
* **Correction to an earlier message.** I first reported that the Felucca app image differed from v1.8.2. That comparison used a file the Easel build had overwritten in the same work folder. It was wrong.
* **Tests.** `tests/storage_test.c` (unchanged): all checks ok. `tests/storage_easel_test.c`, built twice (`T_EASEL=0` and `1`), with a counter on every flash read, erase and program:
  * 8 invalid ids (`0xFFFFFFFF`, `0x80000000`, the first id past the end, +1, `OBJ_COUNT+32`, +1000, `OBJ_FM6VB+32`, a wrapping id) each fail load and save with **0 flash accesses** and an unchanged flash image, in both modes;
  * Felucca mode: `OBJ_COUNT` (RC1's first Easel slot) is rejected, and the sample area stays erased;
  * Easel mode: 32 slots save and read back, slot 0 copy A at `0xA0000`, slot 31 copy B at `0xDF000`, end `0xE0000`;
  * the Felucca objects keep the same sectors in both modes.
* **Id 32 / `OBJ_FM6VB`.** Easel slot 22 has the id 32, which is also the FM6 voice-bank record type. Checked: no Easel source references the voice bank, and its sector (`0xE7000`) is outside the Easel range. The FM6 voice bank is therefore not written by the Easel image.

## 3. Priority 2: release tail

* **Cause.** `audio_block()` muted the output whenever `ei_note = keys || midi_held || pulser.running || kb.gate` was 0. With the Pulser stopped, key-up closed the gate in the same block, and the decay of the LPG and spring was cut.
* **Reproduced (RC1 test).** After key-up: 46,139,040 units removed, 0 passed.
* **Fix.** `firmware/src/easel/easel_gate.h`. `ei_note` only opens the gate. After the last source it closes when the peak has been below 8 (Q15, -72 dBFS) for 16 blocks (46 ms), or after 3445 blocks (10 s, hard limit). The closing block fades linearly to 0. The engine and envelope are unchanged. All 13 golden WAVs are byte-identical.
* **Measured with the real engine and the real gate function** (`tests/test_easel_gate.c`; unit = sum of |sample|):

| Case | Tail made | Tail passed | Gate closed after |
|---|---|---|---|
| Keyboard, Pulser stopped | 350,939,623 | 350,715,484 (99.9 %) | 9,999 ms |
| Sequencer, Pulser stopped while playing | 298,428,790 | 298,275,550 (99.95 %) | 7,999 ms |
| Arpeggiator, gate 100 %, keys released | 325,213,071 | 325,001,674 (99.9 %) | 9,999 ms |
| Arpeggiator, gate 50 % | 306,406,479 | 306,204,279 (99.9 %) | 9,999 ms |
| Arpeggiator, gate 30 % | 320,132,012 | 319,923,040 (99.9 %) | 9,999 ms |

  The tail lasts about 10 s because the spring and LPG decay does: peak 12,525 at key-up, 2,026 at 1.7 s, 31 at 5.8 s, 0 from 11 s.
* **Checks (each is a requirement).** Keyboard, sequencer and arpeggiator are tested separately. The gate does not close in the key-up block; at least 99 % of the tail passes; the gate closes afterwards; the output is then exactly zero (no noise floor, no hang); a new key re-opens the gate in the same block; the default patch (Pulser running) stays open and the gate removes nothing; an arpeggiator release in the low half of its gate keeps the tail; a constant signal is cut at the hard limit; the closing block fades to 0.
* **Envelope.** SUSTAIN holds while the key is down and returns to 0 after key-up.
* **Limit.** The tail stays audible for up to about 10 s after the last key, mostly at very low level. The values (-72 dBFS, 46 ms, 10 s) are constants in `easel_gate.h`. Not verified on hardware.

## 4. Priority 3: USB MIDI disconnect

* **Cause.** `usb.c` sets `midi_usb_lost` only in USB host mode. A device-mode cable pull sets `usb.suspended` (or clears `usb.config` on a bus reset), which the Easel main loop ignored. USB and TRS notes also shared one owner, so a release could not tell them apart.
* **Fix.** Owners are `KEY` 1, `USB` 2, `TRS` 4 (`EASEL_OWN_MIDI` = both). `easel_midi_poll` takes the owner from `midi_in_source`. `easel_main.c` calls `easel_midi_usb_link(usb.up && usb.config && !usb.suspended)` once per loop. A falling edge releases the USB-owned notes. `bsp/chip/usb.c` is only read.
* **Tests** (`tests/test_easel_usb_disconnect.c`, about 50 checks): cable pull; key + USB + TRS notes held, then a bus reset: only the USB note goes, the key and TRS notes stay and the gate stays open; a note shared by a key and USB keeps the key; reconnect, a stray note-off after the pull, a second pull; flapping contact (25 edges, 25 releases, no stuck note); host sleep; a link that never existed releases nothing; CC 123 from either input; the host-mode path; ring overflow.
* **Mutation check.** With the release removed from `easel_midi_usb_link`, the test fails (13 failures).
* **Limit.** The test feeds the link state. Whether the BSP sets `usb.suspended` / clears `usb.config` within about 100 ms of a cable pull on the FM-1 is **not verified**. The driver code has a frame check every 10 ms and the suspend interrupt. Hardware test T9.


## 5. Priority 4: test infrastructure

* `tests/run_easel_tests.sh`: standalone (no `./build.sh`, no toolchain). It deletes each golden WAV before running, so a stale render can never pass. Result: **28 steps, 0 failed**.
* `tests/run_tests.sh` calls it, so the Easel list exists once. It stops with one message if `build/felucca.dis` is not a Felucca image.
* `tests/run_rc.sh`: copies the tree to `/tmp/rc_work`, builds Felucca there, runs `target_budget.py` on that disassembly (**61 of 61 ok**), then builds the Easel package there. `build/` in the repository is never read or written. The `.fwsc` files in `build/` had the same SHA-256 before and after.
* Complete suite: `run_tests.sh` in a clean copy after a clean Felucca build: **121 sections, 6,919 ok lines, 0 FAIL lines, `ALL HOST TESTS PASSED`** (about 13 minutes).

## 6. Priority 5: release candidate

* **Package.** `easel-1.0.0-rc2.fwsc`, identity `FM-1_EASAL`, 610,286 bytes, app image 84,308 bytes. Build checks ok: `.ram_text` 932 instructions and no calls; one core; RAM 15,956 B of 73,728; pool 64,908 B of 368,640; hal-only register access.
* **SHA-256: `372f887e3c2cac2175de7bf6df88c13d944208f37d219f3a5e23aa0c4a58a344`.**
* **Reproducible.** Two builds from `git archive` of commit `2ff69ec` in separate folders gave the same hash. The commit after it contains documents only, no source.
* **Stored in** `~/Felucca-RC-archive/rc2/` (read-only package, `SHA256SUMS`, licences) and copied to `build/easel-1.0.0-rc2.fwsc`, a new name. No existing file was overwritten.
* **RC1 preserved.** `build/easel-1.0.0.fwsc` (`281f6829747ee8024746bc434203819b5a8319af6f2914285fa40b6b884ccb14`) is unchanged. Copies of all older packages and of the RC1 reports are in `~/Felucca-RC-archive/rc1/` (`SHA256SUMS` re-checked, all ok).
* **Protected paths.** `git diff v1.8.2` on `firmware/bsp`, `firmware/hal`, `firmware/loader` and `tools/fm1pkg_make.py` is empty.

## 7. Unused files

| File | State | Action |
|---|---|---|
| `firmware/src/easel_only.c` | not included by any build or test | kept and documented; candidate for removal |
| `firmware/easel/tests/test_engine.c` | only tests `easel_only.c`, no runner | kept, same |
| `PLAN_V1_POLISH.md` | V1 planning document, referenced by nothing | kept |
| `.pytest_cache`, `__pycache__` | git-ignored | none |

## 8. Open issues and limits

1. **Not tested on hardware**: the release tail, the USB disconnect and the 10 s hard limit.
2. The gate keeps the output open for up to 10 s after a note on a patch with a long spring decay. That is the audible price of preserving the tail.
3. Not implemented from the V1 plan: MIDI CC map table, 8-character preset names, host layout-lint target.
4. Saving a preset on the Easel image overwrites Felucca's sample and preset-bank area on the same unit. Back up first.
5. A v2 preset cannot be read by firmware older than V1 (expected).
6. `a5a4692` is still one large commit; it was not split.

