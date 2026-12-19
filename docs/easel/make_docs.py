#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Builds EASEL_MANUAL_RC2.pdf and EASEL_QUICKREF_RC2.pdf from the control tables of firmware/src/easel/easel_ui.c.
  python3 docs/easel/make_docs.py [OUTDIR]        (needs: pip install fpdf2)
Text is plain ASCII (PDF core fonts)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pdfgen                      # noqa: E402
import manual_part1, manual_part2, manual_part3, manual_part4, manual_part5   # noqa: E402

SHA = "372f887e3c2cac2175de7bf6df88c13d944208f37d219f3a5e23aa0c4a58a344"
SUB = "Easal V1.0 RC2  |  easel-1.0.0-rc2.fwsc  |  sha256 " + SHA[:12] + "..."


def manual(out):
    d = pdfgen.Doc("Datzes Easal V1.0 RC2 - Manual", SUB, base=10)
    for part in (manual_part1, manual_part2, manual_part3, manual_part4, manual_part5):
        part.build(d)
    d.output(out)


def quickref(out):
    d = pdfgen.Doc("Datzes Easal V1.0 RC2 - Quick Reference", SUB, landscape=True, margin=10, base=8)
    d.title_block("Easal V1.0 RC2 - Quick Reference",
                  "Buchla Easel style synth on the M-VAVE FM-1. Release candidate, not yet tested on hardware: low volume first.")
    d.h2("Pages (PRESETS encoder, one per click, no wrap; HOME = page 1)")
    d.table([
        ["Page", "SELECT", "ALGORITHM", "KNOB 1", "KNOB 2", "KNOB 3", "KNOB 4"],
        ["1 208C", "COARSE", "TIMBRE", "FM", "MORPH", "LPG1", "LPG2"],
        ["1 + EDIT", "FINE", "WF OFST", "MODFREQ", "MODDEST", "CUT1", "CUT2"],
        ["2 ENV", "ATTACK", "DECAY", "PULSER", "RNDRATE", "INVERT", "RNDLVL"],
        ["2 + EDIT", "ENVMODE", "OSCWAVE", "CLK DIV", "RNDMODE", "INVOFS", "SYMM"],
        ["3 SEQ/KB", "STEPS", "STEP5", "STEP1", "STEP2", "STEP3", "STEP4"],
        ["3 + EDIT", "SEQMODE", "PORTA", "PRESS", "ARP", "OCTAVES", "GATE"],
        ["4 PATCH", "SOURCE", "DEST", "AMOUNT", "FINE", "CABLE (2 clicks)", "-"],
        ["5 SCOPE", "CHANNEL", "TIME", "TIMBRE", "FM", "LPG1", "LPG2"],
        ["6 SYS", "row", "value", "-", "-", "-", "-"],
        ["7 DELAY", "DELAY", "FB", "MIX", "SYNC", "DIV", "DAMP"],
    ], [1.6, 1.6, 1.6, 1.6, 1.6, 2.2, 1.6], size=7.5)
    d.h2("Buttons")
    d.table([
        ["Button", "Press", "EDIT held", "Hold 0.8 s"],
        ["OCT- / OCT+", "octave down / up (+/-2)", "-", "-"],
        ["FX / SCL", "LPG 1 / 2 mode: LPF, VCA, COMBO", "-", "-"],
        ["ENV", "trigger envelope + strike LPGs", "sustain on/off", "-"],
        ["LFO", "mod osc range audio / low", "mod osc wave", "-"],
        ["GLO", "hold + SELECT = master trim", "-", "-"],
        ["HOME", "page 1", "-", "calibration"],
        ["SAVE", "load browser (tap again = cancel)", "-", "save dialog"],
        ["ARP", "arpeggiator on / off", "latch", "-"],
        ["SEQ", "sequencer run / stop", "arp division 1/2/4/8", "-"],
        ["PLAY", "Pulser stop / continue; OK in dialogs", "-", "-"],
        ["REC", "clock: MIDI / internal", "-", "-"],
    ], [1.6, 4, 1.8, 1.4], size=7.5)
    d.h2("Keys and pot")
    d.p("27 touch keys F3-G5; the keys read pressure while held. EDIT + keys 1-12 = voltage plates. Sequencer ADDR: "
        "EDIT + keys 1-5 = jump to step. PRESS (page 3 EDIT) scales the pressure into the source PRE (default "
        "cable: PRE -> fold drive 50 %); MIDI channel pressure drives the same CV. MASTER pot = level.")
    d.add_page()
    d.h2("Patchbay (page 4): 11 sources x 11 destinations, amount 0 = no cable")
    d.table([
        ["Sources", "MODO mod osc | ENV envelope | PUL pulser | RSH random stepped | RSM random smooth | SEQ seq voltage | "
                    "SEP seq pulse | KBD key pitch | PRE pressure | KPU key pulse | INV inverter"],
        ["Destinations", "PIT pitch | FM | AM | FLD fold drive | MPH fold morph | L1S/L1C LPG1 strike/cutoff | "
                         "L2S/L2C LPG2 strike/cutoff | SPR spring | MAS master"],
        ["Default cables", "SEP>L1S 75% | ENV>L1C 75% | ENV>L2C 75% | RSM>FM 12% | PRE>FLD 50%"],
    ], [1.3, 8], header=False, size=7.5)
    d.p("INVERT / INVOFS (page 2 KNOB 3, INVOFS with EDIT) are the two input gains of the INV source (envelope / "
        "sequencer voltage). Nothing sounds until INV is cabled to a destination here.")
    d.h2("MIDI (channel 1 default; OMNI or 1-16 on page 6)")
    d.table([
        ["Note on/off", "CC 1", "CC 7", "CC 11", "CC 64", "CC 65 / 75", "CC 74", "CC 120 / 123", "Prog 0-31", "Pressure"],
        ["plays voice", "FM", "master", "LPG1 level", "sustain", "porta on / time", "fold drive", "release MIDI notes", "load slot 1-32", "key pressure"],
    ], [1] * 10, size=7)
    d.p("Start / Continue / Stop and Clock (24 ppqn) work when the clock is MIDI (REC lit).")
    d.h2("Presets")
    d.bullets([
        "32 slots (1-32); slot 32 = autosave (5 s idle, page 6 AUTOSAVE). Load: tap SAVE, SELECT +/-1, ALGORITHM +/-4, PLAY.",
        "Save: hold SAVE, pick a slot, tap SAVE or PLAY. Presets overwrite Felucca's sample / bank flash area: back up first.",
    ])
    d.h2("If something is wrong")
    d.table([
        ["No sound", "MASTER pot; FX/SCL modes; PLAY running or press a key / ENV"],
        ["Plays by itself", "Default patch: PLAY and SEQ stop it"],
        ["Stuck note", "CC 123, or play it again. USB pull releases USB notes; a DIN pull does not"],
        ["Frozen", "Power-cycle. OCT- + OCT+ for 5 s = loader (UBOOT). Go back with felucca-1.8.2.fwsc / easel-1.0.0.fwsc"],
    ], [1.5, 8], header=False, size=7.5)
    d.output(out)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    manual(os.path.join(out, "EASEL_MANUAL_RC2.pdf"))
    quickref(os.path.join(out, "EASEL_QUICKREF_RC2.pdf"))
    print("wrote", out)
