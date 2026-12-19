"""Manual, part 4: MIDI and presets. ASCII only."""


def build(d):
    d.h1("7. MIDI")
    d.p("USB-MIDI (the FM-1's USB port) and TRS-MIDI (DIN adapter) both work at the same time. Default channel 1; "
        "set OMNI or 1 to 16 on page 6 (MIDI CH).")
    d.table([
        ["Message", "Effect"],
        ["Note on / off", "plays the voice (mono, last note wins). Velocity sets the strength"],
        ["CC 1 (mod wheel)", "FM amount"],
        ["CC 7 (volume)", "master level"],
        ["CC 11 (expression)", "LPG 1 level"],
        ["CC 64 (sustain pedal)", "envelope sustain on (64 or more) / off"],
        ["CC 65", "portamento on / off"],
        ["CC 74", "wavefolder drive"],
        ["CC 75", "portamento time"],
        ["CC 120 / CC 123", "release all notes that came from MIDI (notes held on the touch keys keep sounding)"],
        ["Program change 0-31", "loads preset slot 1-32 (31 = slot 32, the autosave)"],
        ["Channel pressure", "keyboard pressure (source PRE)"],
        ["Start / Continue / Stop", "only when the clock source is MIDI (REC lit): Start restarts at step 1, Stop halts, Continue resumes"],
        ["Clock (24 per quarter)", "drives the Pulser when the clock source is MIDI; CLK DIV picks the step 1/1 to 1/32 (triplets included)"],
    ], [3, 8], size=8)
    d.h2("Notes that cannot get stuck")
    d.bullets([
        "Every note remembers who played it: a touch key, USB-MIDI or TRS-MIDI. Releasing one source never "
        "releases the others.",
        "If the USB cable is pulled, the computer sleeps or the USB bus resets while a note is held, the "
        "notes that came over USB are released automatically. Touch-key notes and TRS-MIDI notes keep sounding.",
        "A DIN (TRS) cable has no connection state, so a note held over TRS when you pull that cable can stay "
        "on. Send CC 123, or play and release the note again.",
        "A flood of MIDI data that overflows the input also releases all MIDI notes.",
    ])

    d.h1("8. Presets")
    d.bullets([
        "32 slots, shown as 1 to 32. Slot 32 is the autosave slot.",
        "Load: tap SAVE for the slot browser. SELECT steps the slot by 1, ALGORITHM by 4. PLAY loads it. Tap SAVE "
        "again to cancel. Page 6 offers the same through its SLOT, LOAD and SAVE rows.",
        "Save: hold SAVE for 0.8 s for the save dialog, choose the slot, then tap SAVE (or press PLAY) to write it.",
        "Autosave: with AUTOSAVE ON (page 6), after 5 seconds without any input the working patch is saved to "
        "slot 32. At the next power-on the splash ends, and the patch and the page you left are restored "
        "('RESTORED SLOT 32').",
        "A preset holds the whole patch: oscillator, wavefolder, envelope, both LPGs, mod oscillator, sequencer, "
        "arpeggiator, Pulser, patchbay, spring, MIDI channel, clock source and the page.",
        "Presets saved by older Easel firmware (versions 1 to 8) load and keep their sound; controls that "
        "firmware did not have (like the delay) take their defaults. Presets saved by this firmware (version 9) "
        "cannot be read by older Easel firmware.",
    ])
    d.note("Presets are stored in flash at 0xA0000-0xDFFFF. That area is where Felucca keeps user samples and "
           "preset banks. Saving a preset (and the autosave) on the Easal firmware OVERWRITES that area on the same "
           "unit. Back up the FM-1 with the Felucca editor before the first save.", "WARNING")
