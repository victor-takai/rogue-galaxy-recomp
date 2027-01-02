#!/usr/bin/env python3
"""The pairs of menu letters set a pixel closer with Typeface letters
(src/menu_pairs.inc, read by src/text_language.cpp).

The game sets each letter of the menus' own font (UiLayoutStringGlyphs) its
cell's width less two pixels after the one before, whatever their shapes: with
the smooth letters "Us ar" and "Ge tta" read as two words. Each pair is
measured here as it is drawn: the letters of RogueLettersMenu at the table's
size and places (typeface_table.inc), on the game's widths. A pair goes a
pixel closer when the room between the two, the mean over the small letters'
rows, is MEAN_ROOM or more and their nearest edges are EDGE_ROOM apart.

    python -I tools/typeface/menu_pairs.py [--out src/menu_pairs.inc]

Needs the disc (the widths and the console's ink), Pillow and fontTools.
"""
import argparse
import re
import sys
from pathlib import Path

import numpy as np
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools" / "typeface"), str(ROOT / "tools" / "disc")]
import pages  # noqa: E402
import pieces  # noqa: E402

SCALE = 8  # rows and columns a cell pixel is measured in
SPACING = -2
TOP, END = 7, 17  # the small letters' rows in the cell, the baseline's end
MOST_ROOM = 5.0  # the room a row counts for at most (an open side: r, t, L)
MEAN_ROOM, EDGE_ROOM = 3.42, 1.5
GROWTH = 0.22  # the two edges' growth on the screen (the game's own pieces measured)
CLOSED_BY = ".,"  # the signs that may stand closer to the letter before them


def table_font(name):
    """(em across, em down, baseline, {character: (glyph, shift)}) of a font."""
    text = (ROOT / "src" / "typeface_table.inc").read_text(encoding="utf-8")
    font = re.search(r'TypefaceFont k\w+\{"%s", \d+, \d+, "([^"]+)", ([\d.]+)f, ([\d.]+)f, ([\d.]+)f' % name, text)
    rows = re.search(r"// %s: .*?\{\n(.*?)\n\};" % name, text, re.S)[1]
    glyphs = {}
    for char, glyph, shift, code in re.findall(
            r"\{('(?:\\.|.)'|0), (\d+), (-?[\d.]+)f, -?[\d.]+f(?:, -?[\d.]+f)?(?:, (\d+))?\}", rows):
        c = char[1:-1].replace("\\", "", 1) if char != "0" else int(code)
        glyphs[c] = (int(glyph), float(shift))
    return font[1], float(font[2]), float(font[3]), float(font[4]), glyphs


def letters(name="menu_eur"):
    """{character: (width, its ink in the cell, rows x columns)}."""
    file, em_x, em_y, baseline, glyphs = table_font(name)
    path = next((ROOT / "thirdparty" / "fonts").rglob(file))
    order = TTFont(path).getGlyphOrder()
    cmap = {name: char for char, name in TTFont(path).getBestCmap().items()}
    font = ImageFont.truetype(str(path), round(em_y * SCALE))
    out = {}
    cells = pieces.load_pieces(names=[name])[name].glyphs
    for cell in cells:
        c = cell.char
        if cell.ink is None or not (c.isalpha() or c in CLOSED_BY):
            continue
        row = glyphs.get(c) or glyphs.get(cell.code)
        if row is None or order[row[0]] not in cmap:
            continue
        canvas = Image.new("L", (40 * SCALE, 22 * SCALE))
        ImageDraw.Draw(canvas).text((10 * SCALE, baseline * SCALE), chr(cmap[order[row[0]]]), 255, font, "ls")
        canvas = canvas.resize((round(canvas.width * em_x / em_y), canvas.height), Image.LANCZOS)
        ink = np.asarray(canvas) > 127
        across = np.nonzero(ink.any(0))[0]
        x0, x1 = across[0], across[-1] + 1
        centre = ((cell.ink[0] + cell.ink[2] + 1) / 2 + row[1]) * SCALE
        left = round(centre - (x1 - x0) / 2)
        # Kept inside the console's ink by half a pixel, as the game's drawer does.
        left = max(round((cell.ink[0] - 0.5) * SCALE), min(left, round((cell.ink[2] + 1) * SCALE) - (x1 - x0)))
        placed = np.zeros((22 * SCALE, 24 * SCALE), bool)
        left = max(left, 0)
        placed[:, left:left + x1 - x0] = ink[:, x0:x1]
        out[c] = (cell.width, placed)
    return out


def room(a, b):
    """(the mean room between two letters, their nearest edges), in pixels."""
    step = (a[0] + SPACING) * SCALE
    rows = []
    for y in range(TOP * SCALE, END * SCALE):
        left, right = np.nonzero(a[1][y])[0], np.nonzero(b[1][y])[0]
        gap = step + right[0] - left[-1] - 1 if len(left) and len(right) else MOST_ROOM * SCALE
        rows.append(min(MOST_ROOM * SCALE, gap))
    edges = step + np.nonzero(b[1].any(0))[0][0] - np.nonzero(a[1].any(0))[0][-1] - 1
    return float(np.mean(rows)) / SCALE - GROWTH, edges / SCALE - GROWTH


def pairs(name="menu_eur"):
    """{letter: the letters that stand a pixel closer after it}."""
    drawn = letters(name)
    out = {}
    for a, left in drawn.items():
        if not a.isalpha():
            continue
        close = []
        for b, right in drawn.items():
            # Between capitals the small letters' rows do not tell the room.
            if b.isupper():
                continue
            mean, edges = room(left, right)
            if mean >= MEAN_ROOM and edges >= EDGE_ROOM:
                close.append(b)
        if close:
            out[a] = close
    return out


def byte(c):
    """The byte a character is in a menu string (an accent: 0xA0 and its tag)."""
    return ord(c) if ord(c) < 0x80 else 0xA0 + pages.EUR_ACCENTS.index(c)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--out", type=Path, default=ROOT / "src" / "menu_pairs.inc")
    out = parser.parse_args().out
    lines = ["// Generated by tools/typeface/menu_pairs.py: do not edit.",
             "// A menu letter, and the letters set a pixel closer after it (an accent: 0xA0",
             "// and its index in kAccentTags), in the US menu font and in the European one."]
    for name, table in (("menu", "kMenu"), ("menu_eur", "kMenuEur")):
        rows = []
        found = sorted(pairs(name).items(), key=lambda item: byte(item[0]))
        for a, close in found:
            codes = ", ".join("0x%02X" % c for c in sorted(byte(b) for b in close))
            lines.append("constexpr uint8_t %sAfter%02X[] = {%s};" % (table, byte(a), codes))
            rows.append("    {0x%02X, %sAfter%02X, std::size(%sAfter%02X)}," % (byte(a), table, byte(a), table, byte(a)))
        lines += ["constexpr MenuPairs %sPairs[] = {" % table, *rows, "};"]
        print(f"{name}: {sum(len(close) for _, close in found)} pairs")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
