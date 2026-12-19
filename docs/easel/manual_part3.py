"""Manual, part 3: patchbay, SCOPE, SYS, DELAY, keyboard, sequencer. ASCII only."""


def build(d):
    d.h2("Page 4 - PATCH (the virtual patchbay)")
    d.p("A matrix of 11 sources (rows) by 11 destinations (columns). Each crossing has an amount from -100 to +100 %; "
        "a crossing with amount 0 is not connected, any other amount is a cable.")
    d.table([
        ["Source", "Meaning", "Destination", "Meaning"],
        ["MODO", "modulation oscillator", "PIT", "oscillator pitch"],
        ["ENV", "envelope", "FM", "FM amount"],
        ["PUL", "pulser (clock pulse)", "AM", "AM amount"],
        ["RSH", "random, stepped", "FLD", "wavefolder drive"],
        ["RSM", "random, smooth", "MPH", "wavefolder morph"],
        ["SEQ", "sequencer voltage", "L1S / L1C", "LPG 1 strike / cutoff"],
        ["SEP", "sequencer pulse", "L2S / L2C", "LPG 2 strike / cutoff"],
        ["KBD", "keyboard pitch", "SPR", "spring mix"],
        ["PRE", "keyboard pressure", "MAS", "master level"],
        ["KPU", "keyboard gate pulse", "", ""],
        ["INV", "inverter", "", ""],
    ], [1.2, 3, 1.5, 3], size=8)
    d.bullets([
        "SELECT picks the source, ALGORITHM the destination. KNOB 1 sets the amount (coarse), KNOB 2 the fine amount.",
        "KNOB 3 (CABLE) connects or cuts the cable under the cursor. It needs two clicks in the same direction so a "
        "stray click does nothing: turn right to connect (at the last amount, or full if there was none), turn left to cut.",
        "Page 4 reads the same with or without EDIT.",
    ])
    d.note("Default patch cables: SEP -> L1S 75 %, ENV -> L1C 75 %, ENV -> L2C 75 %, RSM -> FM 12 %, PRE -> FLD "
           "50 %. They are why the unit plays by itself at power-on.")
    d.h2("Page 5 - SCOPE")
    d.p("A rolling oscilloscope of the output. SELECT chooses LEFT, RIGHT or FOLD; ALGORITHM the time base "
        "(1X to 8X). KNOB 1-4 still edit TIMBRE, FM, LPG1 and LPG2 so you can see the effect. The edit "
        "layer (EDIT held) holds only the scope zoom (VZOOM, 1.0X to 2.5X, default 2.5X); FINE, MODFREQ, "
        "MODDEST, CUT1 and CUT2 stay on the page 1 edit layer.")
    d.h2("Page 6 - SYS")
    d.p("SELECT moves the row, ALGORITHM changes its value, PLAY runs an action row.")
    d.table([
        ["Row", "Meaning"],
        ["SLOT", "selected preset slot (1 to 32)"],
        ["LOAD / SAVE", "PLAY loads / saves the slot"],
        ["AUTOSAVE", "ON: the working patch is saved to slot 32 after 5 s of idle (default ON)"],
        ["MIDI CH", "OMNI or channel 1 to 16 (default 1)"],
        ["CLOCK / CLK DIV", "clock source (INT, MIDI, EXT) and the MIDI clock division 1/1 to 1/32"],
        ["SPRING / SPR DEC / SPR DMP", "spring reverb: mix, room size (decay) and damping"],
        ["SPR PDY", "spring pre-delay, 0 to 1024 samples (about 23 ms)"],
        ["CALIBRATE", "PLAY opens the calibration screen"],
    ], [3, 8], size=8)
    d.h2("Page 7 - DELAY: the echo, before the spring")
    d.bullets([
        "DELAY: the echo time, 1 to 500 ms. SYNC: OFF keeps that time in ms; CLK makes the time follow the "
        "measured clock (the pulser, or MIDI when the clock source is MIDI) and DIV picks the multiple of one "
        "clock period: 1/4, 1/2, 1/1, 2/1, 4/1 or 8/1.",
        "FB: the feedback amount, the number of repeats. DAMP: the tone of the repeats (0 % = dark, the repeats "
        "die out quickly; 100 % = bright, they stay open). At high FB with a bright DAMP the echo can run away: "
        "turn FB back first.",
        "MIX: the echo level. At 0 % the delay is bypassed bit-exactly, so the dry stays untouched.",
        "The delay sits before the spring reverb, so the reverb carries the whole echo tail.",
    ])

    d.h1("5. Touch keyboard (218e)")
    d.bullets([
        "Mono, last-note priority. Hold two keys and release the newer one: the pitch returns to the older one.",
        "Pitch from the key plus the OCT- / OCT+ shift plus COARSE and FINE. PORTA glides between notes.",
        "Pressure on a key becomes the PRE source. Use it in the patchbay (default PRE -> FLD).",
        "The 12 preset-voltage plates: EDIT + one of the first 12 keys plays a fixed voltage as pitch.",
        "The arpeggiator steps through the held keys at the clock rate. EDIT + ARP latches it, so it keeps playing "
        "after you let go. EDIT + SEQ sets how many clock edges one arpeggiator step takes (1, 2, 4, 8).",
    ])

    d.h1("6. Sequencer, Pulser and clock")
    d.bullets([
        "The Pulser is the master clock. PLAY stops and starts it. While it is stopped nothing steps: the sequencer, "
        "arpeggiator and random source only move on a clock edge.",
        "The sequencer advances once per Pulser pulse, 3 to 5 steps. SEQ starts and stops the sequencer; its step "
        "voltage goes to the SEQ source and its pulse to SEP.",
        "REC (or CLOCK = MIDI) makes an external MIDI clock drive everything instead. MIDI Start restarts at step 1, "
        "Stop halts, Continue resumes.",
        "With the Pulser stopped the instrument is a quiet keyboard synth: it plays only when you press a key.",
    ])
