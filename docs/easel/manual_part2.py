"""Manual, part 2: the seven pages and the patchbay. ASCII only."""


def build(d):
    d.h1("4. The seven pages")
    d.p("PRESETS turns through the pages. Each page has six parameters on SELECT, ALGORITHM and KNOB 1-4 "
        "(left to right in the table). Hold EDIT for the second set. The value you changed is shown for about 1.2 "
        "seconds as NAME VALUE in a footer line.")
    d.table([
        ["Page", "SELECT", "ALGORITHM", "KNOB 1", "KNOB 2", "KNOB 3", "KNOB 4"],
        ["1 208C", "COARSE", "TIMBRE", "FM", "MORPH", "LPG1", "LPG2"],
        ["1 + EDIT", "FINE", "WF OFST", "MODFREQ", "MODDEST", "CUT1", "CUT2"],
        ["2 ENV", "ATTACK", "DECAY", "PULSER", "RNDRATE", "INVERT", "RNDLVL"],
        ["2 + EDIT", "ENVMODE", "OSCWAVE", "CLK DIV", "RNDMODE", "INVOFS", "SYMM"],
        ["3 SEQ/KB", "STEPS", "STEP5", "STEP1", "STEP2", "STEP3", "STEP4"],
        ["3 + EDIT", "SEQMODE", "PORTA", "PRESS", "ARP", "OCTAVES", "GATE"],
        ["4 PATCH", "SOURCE", "DEST", "AMOUNT", "FINE", "CABLE", "-"],
        ["5 SCOPE", "CHANNEL", "TIME", "TIMBRE", "FM", "LPG1", "LPG2"],
        ["5 + EDIT", "-", "VZOOM", "-", "-", "-", "-"],
        ["7 DELAY", "DELAY", "FB", "MIX", "SYNC", "DIV", "DAMP"],
    ], [2.2, 2, 2, 2, 2, 2, 2], size=8)
    d.h2("Page 1 - 208C: oscillators, wavefolder, LPGs")
    d.bullets([
        "COARSE: oscillator pitch offset, -48 to +48 semitones, added to the key pitch. FINE: -100 to +100 cents.",
        "TIMBRE: wavefolder drive. MORPH: wavefolder morph. WF OFST: the wavefolder's fold bias (-100 to +100 %).",
        "FM: how much the modulation oscillator bends the main oscillator's frequency.",
        "MODFREQ: the modulation oscillator's offset from the played note, -24 to +24 semitones (key-tracked). "
        "The LFO button picks audio or low range, EDIT + LFO picks the wave (triangle, saw, square). MODDEST: FM, AM, BOTH or OFF.",
        "LPG1 / LPG2: the level of each low-pass gate in the mix. CUT1 / CUT2: the base cutoff of each gate. "
        "FX and SCL cycle the gate mode: LPF (filter only), VCA (amplifier only) or COMBO (both).",
    ])
    d.h2("Page 2 - ENV, Pulser, Random, Inverter")
    d.bullets([
        "ATTACK / DECAY: envelope times, 1 ms to 3 s. ENVMODE: SINGLE (one shot per trigger), SUSTAIN (holds while "
        "the key is down, releases after) or CYCLE (loops).",
        "PULSER: the internal clock period, 20 ms to 2 s (default 250 ms = 4 Hz). CLK DIV: MIDI clock division "
        "1/1 to 1/32 (triplets included); the clock source (INT, MIDI, EXT) is on the SYS page, REC toggles INT/MIDI.",
        "RNDRATE (1 to 16) and RNDLVL: speed and level of the random source. RNDMODE: STEPPED (sample and hold) or SMOOTH.",
        "SYMM: wavefolder symmetry, skews the fold rails (edit layer, -100 to +100 %).",
        "OSCWAVE: the principal oscillator's wave: TRI, SINE or SQUARE (edit layer). The clock source selection "
        "stays on the SYS page.",
        "INVERT / INVOFS: the two input gains of the inverter, -100 to +100 % (negative inverts): INVERT scales "
        "the envelope, INVOFS the sequencer voltage; their sum is published as the patch source INV (page 4). "
        "With no INV cable, or while the envelope is idle and the sequencer stopped, they change nothing audible.",
    ])
    d.h2("Page 3 - Sequencer, keyboard, arpeggiator")
    d.bullets([
        "STEPS: 3 to 5 steps. STEP1 to STEP5: the control voltage of each step (-100 to +100 %).",
        "SEQMODE: SEQ (in order), RAND (random, never the same step twice) or ADDR (EDIT + keys 1 to 5 jump to a step).",
        "PORTA: portamento (glide) time between keys; 0 = none. PRESS: how much key pressure counts (-100 to "
        "+100 %). The keys read pressure while held (F3 .. G5); the KB PRESSURE source (PRE) carries it into the "
        "patchbay (default cable: PRE -> fold drive 50 %). MIDI channel pressure drives the same source.",
        "ARP: OFF, UP, DOWN, RANDOM, UPDOWN, ORDER. OCTAVES: 1 to 3. GATE: 10 to 100 % of each step. At 100 % the "
        "arpeggiator plays legato.",
    ])
