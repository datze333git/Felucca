#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Builds EASEL_MANUAL_RC11.pdf and EASEL_QUICKREF_RC11.pdf from the control tables of firmware/src/easel/easel_ui.c.
  python3 docs/easel/make_docs.py [OUTDIR]        (needs: pip install fpdf2)
Text is plain ASCII (PDF core fonts). The Markdown twin of these files is make_md.py."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pdfgen                      # noqa: E402
import manual_part1, manual_part2, manual_part3, manual_part4, manual_part5   # noqa: E402
import quickref_content            # noqa: E402

SHA = "d7e0438d07512d8b1dcf5b5e63c0df1db5f6b03763a6e5b92083ee6812cbc450"
SUB = "Easal V1.0 RC11  |  easel-1.0.0-rc11.fwsc  |  sha256 " + SHA[:12] + "..."


def manual(out):
    d = pdfgen.Doc("Datzes Easal V1.0 RC11 - Manual", SUB, base=10)
    for part in (manual_part1, manual_part2, manual_part3, manual_part4, manual_part5):
        part.build(d)
    d.output(out)


def quickref(out):
    d = pdfgen.Doc("Datzes Easal V1.0 RC11 - Quick Reference", SUB, landscape=True, margin=10, base=8)
    quickref_content.build(d)
    d.output(out)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    manual(os.path.join(out, "EASEL_MANUAL_RC11.pdf"))
    quickref(os.path.join(out, "EASEL_QUICKREF_RC11.pdf"))
    print("wrote", out)
