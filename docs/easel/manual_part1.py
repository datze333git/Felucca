"""Manual, part 1: introduction, first sound, panel. ASCII only (PDF core fonts)."""


def build(d):
    d.title_block("Datzes Easal V1.0 RC10 - User Manual",
                  "Buchla Music Easel style synthesizer (208C voice + 218e touch keyboard) for the M-VAVE FM-1\n"
                  "Firmware package easel-1.0.0-rc10.fwsc, identity FM-1_EASAL, built on Felucca 1.8.2.\n"
                  "SHA-256 be634e6ecb7fc91085fb6361e918eadbbb954902e220e29a83e7c3b27d90313b")
    d.note("This is a release CANDIDATE. It has been tested on the computer (28 Easel test steps, 0 failures) but has "
           "NOT yet been run on a real FM-1. Read section 12 (safety) before installing, and do the checks in "
           "HARDWARE_VALIDATION.md.", "STATUS")

    d.h1("1. What this firmware is")
    d.p("The Easal firmware replaces the Felucca sampler/synth on the FM-1 with a single Buchla-style voice: a complex "
        "oscillator with a wavefolder, a modulation oscillator, two low-pass gates (LPG), an envelope, a pulser "
        "(clock), a random source, a five-step sequencer, a touch keyboard with arpeggiator, a spring reverb and a "
        "virtual patchbay of 11 sources by 11 destinations. It is monophonic. The OLED shows seven pages; the seven "
        "encoders, 14 buttons and 27 touch keys of the FM-1 are used as described below.")
    d.p("It is a different firmware, not an app: installing it replaces Felucca on the unit until you install "
        "Felucca again (the packages are kept, see section 11).")

    d.h1("2. First sound")
    d.bullets([
        "Power on. A splash screen (Datzes / EASAL V1) shows for about 1.8 seconds. Any key or knob also ends it; "
        "that first input is swallowed and does nothing else.",
        "Page 1 (208C) appears. The default patch has the Pulser running at 4 Hz and the sequencer running, so the "
        "synth already plays a looping pattern by itself - you do not need a key. (PLAY stops it.)",
        "Turn the MASTER pot for level. Start quietly: the output can be loud.",
        "Press PLAY to stop the pattern. Now play the touch keys: F3 to G5. Each key plays the voice.",
        "Turn ALGORITHM (timbre = wavefolder drive), KNOB 1 (FM amount) and KNOB 2 (wavefolder morph) and listen.",
        "Turn PRESETS to move through the pages. HOME returns to page 1.",
    ], num=True)

    d.h1("3. The panel")
    d.h2("3.1 Encoders")
    d.p("Seven encoders. SELECT, ALGORITHM and KNOB 1-4 edit the six parameters printed on the current page. EDIT "
        "(held) switches to the second set of six. PRESETS does NOT load presets: it changes the page, one page per "
        "click, without wrapping around.")
    d.table([
        ["Encoder", "Normal use", "Special"],
        ["SELECT", "parameter 1 of the page", "GLO held + SELECT: master level trim. In the slot browser: slot +/-1. On page 6: row"],
        ["ALGORITHM", "parameter 2 of the page", "Slot browser: slot +/-4. On page 6: value of the row"],
        ["KNOB 1-4", "parameters 3 to 6", "Value knobs accelerate: a fast turn moves in larger steps"],
        ["PRESETS", "page select 1..7", "No wrap. One page per click"],
    ], [2, 4, 7])
    d.h2("3.2 Buttons")
    d.table([
        ["Button", "Press", "With EDIT held", "Hold 0.8 s"],
        ["OCT- / OCT+", "key octave down / up (limit +/-2)", "-", "-"],
        ["FX", "LPG 1 mode: LPF, VCA, COMBO", "-", "-"],
        ["SCL", "LPG 2 mode: LPF, VCA, COMBO", "-", "-"],
        ["ENV", "trigger the envelope and strike both LPGs", "envelope SUSTAIN on / off", "-"],
        ["LFO", "mod oscillator range: audio / low", "mod oscillator wave: tri, saw, square", "-"],
        ["EDIT", "hold = second parameter set", "-", "-"],
        ["GLO", "hold, then SELECT = master trim", "-", "-"],
        ["HOME", "page 1 (leaves a dialog)", "-", "hardware check screen"],
        ["SAVE", "slot browser (load); in it: cancel", "-", "save dialog"],
        ["ARP", "arpeggiator on / off", "arpeggiator latch", "-"],
        ["SEQ", "sequencer run / stop", "arpeggiator step division 1, 2, 4, 8", "-"],
        ["PLAY", "Pulser stop / continue; confirms in dialogs", "-", "-"],
        ["REC", "clock source MIDI / internal", "-", "-"],
    ], [2, 5, 4, 2])
    d.p("HOME tap returns to page 1 (or leaves a dialog). HOLD it for 0.8 s: the HOME LED breathes while the "
        "hold registers, and releasing then opens the CALIBRATE screen - a read-only hardware check, not a "
        "calibration (live MASTER pot ADC 0-1023, the strongest touch pressure seen /1023, PORTA state). "
        "Nothing is stored. PLAY (or a HOME tap) leaves it.")
    d.h2("3.3 Touch keys and the MASTER pot")
    d.bullets([
        "27 touch keys, F3 to G5 (MIDI notes 53 to 79). OCT- / OCT+ shift them by octaves (-2 to +2).",
        "Pressure on a key is read and becomes the keyboard pressure source (patchbay source PRE).",
        "EDIT + keys 1 to 12 play the 12 preset-voltage plates (fixed pitches you can re-tune), not normal notes.",
        "On page 3 with the sequencer mode ADDR: EDIT + keys 1 to 5 jump straight to step 1 to 5.",
        "The MASTER pot sets the output level (after the spring). GLO + SELECT trims it.",
    ])
    d.h2("3.4 LEDs")
    d.p("The HOME / ENV / SEQ / SAVE LEDs show the page (HOME is also lit on page 4; PATCH adds a dim EDIT LED; SCOPE "
        "dims HOME; DELAY lights no page LED). ARP is lit when the arpeggiator is on and breathes when latched. REC "
        "is lit with MIDI clock. PLAY blinks with every clock pulse. On page 3 the key LEDs 1 to 5 show the "
        "sequencer steps. Held keys light up.")
