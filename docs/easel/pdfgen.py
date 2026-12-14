#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Small PDF layout helper for the Easel manual and quick reference (fpdf2, core fonts: ASCII text only).
Used by make_docs.py. No other dependency."""
from fpdf import FPDF

INK = (20, 20, 20)
GREY = (90, 90, 90)
LIGHT = (232, 232, 232)
ACCENT = (150, 30, 30)


class Doc(FPDF):
    def __init__(self, title, subtitle, landscape=False, margin=15, base=10):
        super().__init__(orientation="L" if landscape else "P", unit="mm", format="A4")
        self.doc_title, self.doc_sub, self.base = title, subtitle, base
        self.set_margins(margin, margin, margin)
        self.set_auto_page_break(True, margin + 4)
        self.set_title(title)
        self.set_author("Datzes Easal / Felucca")
        self.alias_nb_pages()
        self.add_page()

    def footer(self):
        self.set_y(-11)
        self.set_font("Helvetica", "", 8)
        self.set_text_color(*GREY)
        self.cell(0, 5, f"{self.doc_title}  |  {self.doc_sub}", align="L")
        self.set_x(self.l_margin)
        self.cell(0, 5, f"{self.page_no()} / {{nb}}", align="R")

    # --- text -------------------------------------------------------------
    def title_block(self, big, small):
        self.set_text_color(*INK)
        self.set_font("Helvetica", "B", 22)
        self.multi_cell(0, 10, big, new_x="LMARGIN", new_y="NEXT")
        self.set_font("Helvetica", "", self.base + 1)
        self.set_text_color(*GREY)
        self.multi_cell(0, 5.5, small, new_x="LMARGIN", new_y="NEXT")
        self.ln(3)
        self.set_draw_color(*ACCENT)
        self.set_line_width(0.6)
        self.line(self.l_margin, self.get_y(), self.w - self.r_margin, self.get_y())
        self.ln(4)
        self.set_text_color(*INK)

    def h1(self, t):
        if self.get_y() > self.h - 60:
            self.add_page()
        self.ln(3)
        self.set_font("Helvetica", "B", 15)
        self.set_text_color(*ACCENT)
        self.multi_cell(0, 7, t, new_x="LMARGIN", new_y="NEXT")
        self.set_text_color(*INK)
        self.ln(1)

    def h2(self, t):
        if self.get_y() > self.h - 45:
            self.add_page()
        self.ln(1.5)
        self.set_font("Helvetica", "B", self.base + 2)
        self.multi_cell(0, 5.5, t, new_x="LMARGIN", new_y="NEXT")
        self.ln(0.5)

    def p(self, t, bold=False):
        self.set_font("Helvetica", "B" if bold else "", self.base)
        self.multi_cell(0, 4.8, t, new_x="LMARGIN", new_y="NEXT")
        self.ln(1.2)

    def bullets(self, items, num=False):
        self.set_font("Helvetica", "", self.base)
        for i, t in enumerate(items, 1):
            mark = f"{i}." if num else "-"
            y = self.get_y()
            self.set_x(self.l_margin + 2)
            self.cell(6, 4.8, mark)
            self.set_xy(self.l_margin + 8, y)
            self.multi_cell(self.w - self.r_margin - self.l_margin - 8, 4.8, t, new_x="LMARGIN", new_y="NEXT")
        self.ln(1.2)

    def note(self, t, kind="NOTE"):
        self.set_font("Helvetica", "", self.base)
        self.set_fill_color(*LIGHT)
        x, w = self.l_margin, self.w - self.l_margin - self.r_margin
        self.set_x(x)
        self.multi_cell(w, 4.8, f"{kind}: {t}", fill=True, new_x="LMARGIN", new_y="NEXT")
        self.ln(2)

    def code(self, t):
        self.set_font("Courier", "", self.base - 1)
        self.set_fill_color(*LIGHT)
        self.multi_cell(0, 4.2, t, fill=True, new_x="LMARGIN", new_y="NEXT")
        self.ln(2)

    def table(self, rows, widths, header=True, size=None, align=None):
        """rows: list of lists of str; widths: relative numbers."""
        size = size or self.base - 1
        total = self.w - self.l_margin - self.r_margin
        s = float(sum(widths))
        ws = [total * w / s for w in widths]
        lh = size * 0.46 + 1.4
        for ri, row in enumerate(rows):
            head = header and ri == 0
            self.set_font("Helvetica", "B" if head else "", size)
            # the row height: the tallest cell
            lines = 1
            for c, w in zip(row, ws):
                lines = max(lines, len(self.multi_cell(w, lh, c, dry_run=True, output="LINES")))
            h = lines * lh
            if self.get_y() + h > self.h - self.b_margin:
                self.add_page()
                if header and not head:       # repeat the header on a new page
                    self.set_font("Helvetica", "B", size)
                    self.set_fill_color(*INK)
                    self.set_text_color(255, 255, 255)
                    x0 = self.l_margin
                    yh = self.get_y()
                    for c, w in zip(rows[0], ws):
                        self.rect(x0, yh, w, lh, style="F")
                        self.set_xy(x0, yh)
                        self.multi_cell(w, lh, c, new_x="RIGHT", new_y="TOP")
                        x0 += w
                    self.set_xy(self.l_margin, yh + lh)
                    self.set_text_color(*INK)
                    self.set_font("Helvetica", "", size)
            x0, y0 = self.l_margin, self.get_y()
            for ci, (c, w) in enumerate(zip(row, ws)):
                if head:
                    self.set_fill_color(*INK)
                    self.set_text_color(255, 255, 255)
                elif ri % 2 == 0:
                    self.set_fill_color(246, 246, 246)
                else:
                    self.set_fill_color(255, 255, 255)
                self.set_draw_color(150, 150, 150)
                self.set_line_width(0.2)
                self.rect(x0, y0, w, h, style="DF")          # one box of the full row height
                self.set_xy(x0, y0)
                self.multi_cell(w, lh, c, new_x="RIGHT", new_y="TOP")
                x0 += w
                self.set_text_color(*INK)
            self.set_xy(self.l_margin, y0 + h)
        self.ln(2.5)
