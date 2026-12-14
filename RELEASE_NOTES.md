# Datzes Easal V1.0 RC2 – Release Notes (candidate, not yet validated on hardware)

Package: `easel-1.0.0-rc2.fwsc` (identity `FM-1_EASAL`, 610,286 bytes)
SHA-256: `372f887e3c2cac2175de7bf6df88c13d944208f37d219f3a5e23aa0c4a58a344`
Source: branch `easal`, commit `2ff69ec` (source) on top of RC1 `a5a4692` and Felucca `v1.8.2`.
Location: `~/Felucca-RC-archive/rc2/` and `build/easel-1.0.0-rc2.fwsc`. RC1 (`easel-1.0.0.fwsc`, `281f6829…ccb14`) is kept unchanged.

**Status: built and tested on the host only. Nothing has been installed or flashed.** See `TEST_REPORT.md` and `HARDWARE_VALIDATION.md`.

## Changes since RC1

| Problem in RC1 | RC2 |
|---|---|
| `storage.c` accepted object ids 10..41 in every build and failed Felucca's `storage_test` (3 checks) | Easel slots only with `FELUCCA_EASEL_STORAGE=1`, set only by the Easel image. A Felucca build of this tree is byte-identical to `v1.8.2`. Invalid ids reach no flash (tested in both modes) |
| With the Pulser stopped, key release cut the LPG / spring tail | The output gate only opens on a source and then stays open until the output is silent (-72 dBFS for 46 ms, 10 s at most). 99.9 % of the tail now reaches the output; keyboard, sequencer and arpeggiator tested separately |
| A MIDI note could stay on after a USB cable pull (device mode) | The USB link is watched; a lost link releases USB-owned notes. Key and TRS notes are kept. Owners are now KEY, USB, TRS |
| 57 false target-budget failures after an Easel build | The suite detects a wrong disassembly; `tests/run_rc.sh` builds Felucca in a copy and checks the budget (61 of 61 ok) |

New tests: `storage_easel_test`, `test_easel_gate` (rewritten), `test_easel_usb_disconnect`, standalone `run_easel_tests.sh` (28 steps). Full suite: 121 sections, 0 failures.

## Compatibility

* **Presets:** unchanged from RC1: old v1 presets load; a v2 preset cannot be read by firmware older than V1.
* **Sound:** the 13 golden renders are byte-identical to RC1. Only the output gate (what reaches the DAC after the last note) changed.
* **Flash:** presets use `0xA0000..0xDFFFF`. Saving a preset **overwrites Felucca's user-sample / preset-bank area** on the same unit. Back up first.

## Known issues

1. **Not verified on hardware.** Whether the FM-1 reports a cable pull as `usb.suspended` / `usb.config = 0` in time is untested (hardware test T9).
2. The release tail can last about 10 s on a patch with a long spring decay, at very low level.
3. Not implemented from the V1 plan: MIDI CC map table, 8-character preset names, host layout-lint target.
4. `firmware/src/easel_only.c` and `firmware/easel/tests/` are not used by any build or test. They are kept; candidates for removal.
5. `tests/run_tests.sh` needs a Felucca build (`./build.sh` without `EASAL_BUILD`); it now says so instead of failing 57 times.

## Not changed

Bootloader, BSP (`firmware/bsp`), `firmware/hal`, `firmware/loader`, `tools/fm1pkg_make.py`, flash erase / program code and the flash-ID tables are identical to `v1.8.2`. `tools/build.py` is unchanged since RC1.
