"""Manual, part 5: practice, troubleshooting, install, safety. ASCII only."""


def build(d):
    d.h1("9. Things to try")
    d.p("These are starting points built from the controls above. They have not been tuned by ear on a real FM-1.")
    d.bullets([
        "Play it as a keyboard synth: press PLAY (Pulser stops), then play keys. Release a key and listen to the "
        "low-pass gate ring out; the sound fades by itself and then goes fully silent.",
        "Brighter or rougher: raise TIMBRE (wavefolder drive) and MORPH. Raise FM for metallic tones; set MODFREQ "
        "to a low value and press LFO for slow modulation.",
        "Percussive: set ENVMODE SINGLE, ATTACK short, DECAY 100 to 300 ms, LPG1 up, and press ENV to trigger.",
        "Self-playing: PLAY and SEQ both running, set STEP1 to STEP5 to different values, then connect SEQ -> PIT "
        "in the patchbay (page 4).",
        "Pressure: connect PRE -> FLD (already there at 50 %) and press harder on a key.",
        "Arpeggio: hold a chord, press ARP, choose a mode on page 3 + EDIT, set GATE to 50 %.",
        "Echo: page 7, raise MIX to about 40 % and FB to about 30 %, DAMP to taste. SYNC CLK with DIV 1/2 locks "
        "the repeats to the Pulser (or to MIDI clock when the clock source is MIDI).",
    ])

    d.h1("10. Troubleshooting")
    d.table([
        ["Problem", "What to do"],
        ["No sound", "Turn the MASTER pot up. Check the LPG modes (FX / SCL). Check that the envelope is "
                     "triggered (PLAY running, or press ENV, or play a key)."],
        ["It plays by itself", "That is the default patch: the Pulser and sequencer run. Press PLAY and SEQ to stop."],
        ["The sequencer does not move", "The Pulser is stopped (PLAY), or the clock source is MIDI with no clock arriving (REC)."],
        ["A knob does nothing", "Check the page and whether EDIT is held: each page has two sets of six parameters."],
        ["Pages do not wrap", "By design: PRESETS stops at page 1 and page 7. HOME goes to page 1."],
        ["A USB note stays on", "It should be released when the cable is pulled. Send CC 123 or play the note "
                                "again, and report it with the steps you took."],
        ["Frozen or odd", "Power-cycle. Two failed boots in a row enter the loader (UBOOT)."],
    ], [3, 8], size=8)

    d.h1("11. Installing and going back")
    d.bullets([
        "Check the file: shasum -a 256 easel-1.0.0-rc10.fwsc must print "
        "be634e6ecb7fc91085fb6361e918eadbbb954902e220e29a83e7c3b27d90313b.",
        "Install with the normal Felucca / M-VAVE web installer or the command-line installer. This document "
        "does not install anything.",
        "To go back, install felucca-1.8.2.fwsc (Felucca) or an earlier Easel candidate (easel-1.0.0.fwsc or any "
        "easel-1.0.0-rcX.fwsc) the same way.",
        "UBOOT (the update loader): hold OCT- and OCT+ for 5 seconds at power-on, or send SysEx F0 22 24 35 7D F7.",
    ])

    d.h1("12. Safety and honest limits")
    d.bullets([
        "RC10 is untested on hardware. Test with low volume and headphones, and follow HARDWARE_VALIDATION.md.",
        "Back up first (section 8). Do not erase flash by hand.",
        "After the last key the output can stay open for up to about 10 seconds while a long decay rings out, at "
        "very low level, and then closes by itself.",
        "Not included yet: a MIDI CC map for clock and arpeggiator settings, 8-character preset names.",
    ])
