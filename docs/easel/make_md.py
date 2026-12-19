#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Builds EASEL_MANUAL.md and EASEL_QUICKREF.md from the same parts as the PDFs
(make_docs.py): a Markdown twin for people who read the manual on screen.
  python3 docs/easel/make_md.py [OUTDIR]        (no dependency)
Text is plain ASCII."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mdgen                       # noqa: E402
import manual_part1, manual_part2, manual_part3, manual_part4, manual_part5   # noqa: E402
import quickref_content            # noqa: E402

SHA = "75894eb8d3e4b801f68b28c51918317a4ee48e439b3e45ff76ad2d06c9d0ee9e"
SUB = "Easal V1.0 RC9  |  easel-1.0.0-rc9.fwsc  |  sha256 " + SHA[:12] + "..."


def manual(out):
    d = mdgen.Doc("Datzes Easal V1.0 RC9 - Manual", SUB)
    for part in (manual_part1, manual_part2, manual_part3, manual_part4, manual_part5):
        part.build(d)
    d.output(out)


def quickref(out):
    d = mdgen.Doc("Datzes Easal V1.0 RC9 - Quick Reference", SUB)
    quickref_content.build(d)
    d.output(out)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    manual(os.path.join(out, "EASEL_MANUAL.md"))
    quickref(os.path.join(out, "EASEL_QUICKREF.md"))
    print("wrote", out)
