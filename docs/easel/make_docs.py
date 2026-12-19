#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Builds EASEL_MANUAL_RC10.pdf and EASEL_QUICKREF_RC10.pdf from the control tables of firmware/src/easel/easel_ui.c.
  python3 docs/easel/make_docs.py [OUTDIR]        (needs: pip install fpdf2)
Text is plain ASCII (PDF core fonts). The Markdown twin of these files is make_md.py."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pdfgen                      # noqa: E402
import manual_part1, manual_part2, manual_part3, manual_part4, manual_part5   # noqa: E402
import quickref_content            # noqa: E402

SHA = "be634e6ecb7fc91085fb6361e918eadbbb954902e220e29a83e7c3b27d90313b"
SUB = "Easal V1.0 RC10  |  easel-1.0.0-rc10.fwsc  |  sha256 " + SHA[:12] + "..."


def manual(out):
    d = pdfgen.Doc("Datzes Easal V1.0 RC10 - Manual", SUB, base=10)
    for part in (manual_part1, manual_part2, manual_part3, manual_part4, manual_part5):
        part.build(d)
    d.output(out)


def quickref(out):
    d = pdfgen.Doc("Datzes Easal V1.0 RC10 - Quick Reference", SUB, landscape=True, margin=10, base=8)
    quickref_content.build(d)
    d.output(out)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    manual(os.path.join(out, "EASEL_MANUAL_RC10.pdf"))
    quickref(os.path.join(out, "EASEL_QUICKREF_RC10.pdf"))
    print("wrote", out)
