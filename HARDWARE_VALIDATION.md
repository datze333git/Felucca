# Easel V1.0 RC2 – Hardware Validation Plan

Candidate: `easel-1.0.0-rc2.fwsc`, SHA-256 `372f887e3c2cac2175de7bf6df88c13d944208f37d219f3a5e23aa0c4a58a344` (`~/Felucca-RC-archive/rc2/`).
Source: branch `easal`, commit `2ff69ec`.

**Nothing has been flashed. This is a plan only; no installation happens until you decide to do it.**

## 0. Before the first flash

- [ ] Verify the file: `shasum -a 256 easel-1.0.0-rc2.fwsc` must print the hash above.
- [ ] Keep the way back: RC1 `easel-1.0.0.fwsc` (`281f6829747ee8024746bc434203819b5a8319af6f2914285fa40b6b884ccb14`) and `felucca-1.8.2.fwsc` (`62b68a55657b461f4c29fbd384b89c794876508f52b2b96b4a9eea0e7bf31e0a`), both in `~/Felucca-RC-archive/rc1/`.
- [ ] Know the recovery path: OCT− + OCT+ held 5 s enters UBOOT; two consecutive failed boots also enter UBOOT; SysEx `F0 22 24 35 7D F7` does the same.
- [ ] **Back up the flash data you care about.** The Easel image writes preset slots to `0xA0000..0xDFFFF`, where Felucca keeps user samples and preset banks. Saving a preset overwrites them. Take a full backup with the Felucca editor first.
- [ ] Have: USB cable, a USB-MIDI host (DAW), a TRS-MIDI source (DIN) if possible, headphones at low level, a recorder or scope if possible.

## 1. What RC2 must prove

| # | Risk | Test |
|---|---|---|
| R1 | Release tail is preserved with the Pulser stopped, and the output goes silent afterwards | T3 |
| R2 | A USB note does not stay on after a cable pull; key and TRS notes survive | T9 |
| R3 | Easel slots overlap Felucca's sample / preset area | T11, section 0 |
| R4 | The gate stays open up to 10 s after a long decay: no hiss, hum or stuck sound | T3, T3b |
| R5 | Encoder mapping, UI redraw, splash and audio have never run together on the real CPU | T0, T1, T12 |
| R6 | Timing was verified only in simulation | T6, T8 |

## 2. Procedure

Record pass / fail / note for each. Stop at the first audio fault (stuck note, loud noise, silence you did not cause).

### Boot
- **T0 Splash.** Power on: a double frame, a sine / fold glyph, "Datzes", "EASAL V1", for about 1.8 s, then page 1 (208C). A key or knob during the splash only ends the splash (no note, no parameter change).
- **T0b Restore.** Change a patch, wait 5 s idle (autosave), power-cycle: patch and page return with "RESTORED SLOT 32".

### Controls
- **T1 Encoders.** On page 1 turn SELECT, ALGORITHM, KNOB 1–4, PRESETS. Each changes the parameter named in its cell; clockwise increases. PRESETS steps pages 1→6, one per detent, no wrap. Note any swapped or reversed knob.
- **T1b Redraw.** Every turn updates the number on all three strips and shows the "NAME VALUE" footer for about 1.2 s.
- **T1c Acceleration.** A slow turn moves one step per detent; a fast flick moves many.
- **T1d EDIT layer.** Hold EDIT for the second parameter set. Release EDIT while a key is held: the note keeps sounding.

### Keyboard, release tail (R1, R4): the main RC2 test
- **T2 Keyboard.** Single notes, chords, octave shifts. Hold two keys, release the first: the pitch stays on the second. No stuck note.
- **T3 Release tail, Pulser stopped.** Press PLAY to stop the Pulser. Play a note, hold 2 s, release. Expected: the sound fades out by itself, no abrupt cut at key-up, then complete silence. Record: does it cut? How long until silence (stopwatch)? Repeat with LPG decay short and long.
- **T3b Silence.** After the tail, with headphones at moderate level: no hiss, hum or click when the gate closes (at the end of the tail) or when you press the next key.
- **T3c Pulser running.** Same note with the Pulser running: no change from RC1.
- **T4 Sequencer.** Pulser running: 5 steps advance at the Pulser rate (default 4 Hz), the LPG retriggers once per step. Try 3 and 4 steps, RAND (never the same step twice) and ADDR (EDIT + keys 0–4). Stop the Pulser mid-sequence: the last step fades out, then silence.
- **T5 Arpeggiator.** ARP on and a held chord: UP, DOWN, RANDOM, UPDOWN, ORDER; octaves 1–3; gate 10 %, 30 %, 50 %, 100 %. Release the keys while the gate is low: the tail plays out. EDIT + ARP = latch. Arp off returns to mono.

### Clock and MIDI
- **T6 Clock.** Measure the step rate at several Pulser settings (20 ms to 2 s) and note the error.
- **T7 MIDI notes.** USB and TRS: note on/off, velocity, channel filter (OMNI and 1–16), overlapping notes, a key and a MIDI note on the same pitch.
- **T8 MIDI transport.** DAW as clock source (REC): Start restarts at step 1, Stop halts, Continue resumes. Check divisions 1/4 to 1/32 against the DAW tempo over 2 minutes: no drift.
- **T8b CC.** CC 7, 11, 74, 75, 64, 65, 1; CC 123 and CC 120 with notes held (key notes survive); program change 0–31 loads a slot.

### USB disconnect (R2): the second main RC2 test
- **T9a Cable pull.** From the DAW hold a USB note (long, e.g. 30 s) and pull the USB cable. Expected: the note ends within about a second (the tail fades). Record the time until it stops.
- **T9b Key and USB together.** Hold a touch key AND a USB note, pull the cable: the key note keeps sounding and ends normally on release.
- **T9c TRS and USB together.** Hold a USB note and a TRS (DIN) note, pull USB: the TRS note keeps sounding until its note-off. A DIN cable pull is not detected by RC2 (a DIN cable has no link state): a TRS note held at that moment can stay on until you send CC 123 or play and release it. Record what happens.
- **T9d Reconnect.** Re-plug USB; the DAW must see the device; the next note plays. Repeat the pull / reconnect 5 times: no stuck note, no reset.
- **T9e Host sleep.** With a note held, put the computer to sleep: the note ends. Wake it: the device returns.
- **T9f Dirty cable.** Wiggle a loose cable while a note is held (if available): no stuck note, no crash.

### Presets and storage
- **T10 Save / load.** Save a patch to slot 5 (long SAVE, then SAVE). Change everything, load slot 5: all values and the page return. Try slots 1, 31 and 32 (32 = autosave).
- **T10b v1 presets.** A preset saved by the old Easel firmware loads after the update and keeps its sound; new controls show defaults.
- **T11 Storage safety (R3).** After saving presets, enter UBOOT and boot again; nothing else may be damaged. If the unit later runs Felucca, restore the section 0 backup and report whether samples and banks are intact.

### Endurance
- **T12 Soak.** The default drone patch for 30 min with knob turning and page changes: no dropouts, UI freeze or reset. Then 10 min with the arpeggiator and a held chord, and 10 min with MIDI clock and the sequencer.
- **T13 Cold boot x10.** Every boot reaches page 1 with the splash. A boot loop triggers UBOOT after two failures.

## 3. Pass criteria

* T3, T9a, T9b and T9d pass: no abrupt cut at key-up, silence after the tail, no stuck USB note after a pull.
* T0, T1 and T10 pass completely; T3b has no audible artefact.
* T6 error under 1 %; T8 follows the DAW with no drift over 2 minutes.
* T12 and T13 pass without a reset.
* T9c: a TRS note that stays after a DIN cable pull is a known limit, not a fail.

## 4. If something goes wrong

1. Lower the volume, release all keys, send CC 123, press PLAY to stop the Pulser.
2. A frozen unit: OCT− + OCT+ for 5 s (UBOOT), or power-cycle; two failed boots enter UBOOT.
3. Restore RC1 or Felucca 1.8.2 with the normal installer. Do not erase flash by hand.

## 5. Report back

For each test: pass / fail, the firmware SHA-256, and what you heard or saw. For failures: the key and knob sequence, the page, and whether a power cycle fixed it. For T3 and T9a also the time measured.

