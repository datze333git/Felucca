#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Small Markdown writer for the Easel manual and quick reference: the same
build() content the PDFs use (the pdfgen.Doc block API), rendered as GitHub
Markdown. Used by make_md.py. No dependency."""
import os


class Doc:
    def __init__(self, title, subtitle, landscape=False, margin=15, base=10):
        self.doc_title, self.doc_sub = title, subtitle
        self.lines = []

    # --- blocks -----------------------------------------------------------
    def title_block(self, big, small):
        self.lines += ["# " + big, "", small, "", "---", ""]

    def h1(self, t):
        self.lines += ["", "## " + t, ""]

    def h2(self, t):
        self.lines += ["", "### " + t, ""]

    def p(self, t, bold=False):
        self.lines += [("**" + t + "**") if bold else t, ""]

    def bullets(self, items, num=False):
        for i, t in enumerate(items, 1):
            self.lines.append((f"{i}. " if num else "- ") + t)
        self.lines.append("")

    def note(self, t, kind="NOTE"):
        self.lines += [f"> **{kind}:** {t}", ""]

    def code(self, t):
        self.lines += ["```", t, "```", ""]

    def add_page(self):
        pass                                # pagination is the renderer's job

    def table(self, rows, widths, header=True, size=None, align=None):
        def cell(s):
            return str(s).replace("|", "\\|").replace("\n", " ").strip()
        if header:
            head = [cell(c) for c in rows[0]]
            self.lines.append("| " + " | ".join(head) + " |")
            self.lines.append("|" + "|".join([" --- "] * len(head)) + "|")
            for row in rows[1:]:
                self.lines.append("| " + " | ".join(cell(c) for c in row) + " |")
        else:                               # a label table: one bullet per row
            for row in rows:
                self.lines.append(f"- **{cell(row[0])}:** " + " | ".join(cell(c) for c in row[1:]))
        self.lines.append("")

    def output(self, path):
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(self.lines).rstrip() + "\n")
