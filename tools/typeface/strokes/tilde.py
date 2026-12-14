"""The menu font's tilde: the console's menu font (menu_font_EN.img) has a
"~" and its message font, which Rogue Letters was drawn after, has none, so
the stroke tools have no cell to fit one to. This one is a wave of four
nodes and one pen, the measures that come nearest to the menu font's cell
(a squared error of 0.004 of full ink), drawn as a glyph "asciitilde".

build_font.py adds it to the menu font; alone, this adds it to a font
already built:

    python -I tools/typeface/strokes/tilde.py FONT.ttf

Needs fontTools.
"""
import math
import sys

from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

NAME = "asciitilde"
# The wave's nodes in the console cell's pixels (across, rows down): up from
# the left end to the crest, down to the trough, up to the right end.
NODES = [(3.2, 10.8), (4.2, 8.6), (6.9, 11.45), (8.5, 9.0)]
# The pen in cell pixels: under the 1.4 the cell shows, since the table adds
# to the menu font's strokes (two steps, half a pixel: its hyphen is 1.4
# pixels in the font and 2 in the console).
PEN = 1.1
# The menu font in its cell, as the table draws it: pixels an em across and
# down and the baseline's row (kMenuFont in src/typeface_table.inc).
EM_X, EM_Y, BASELINE = 13.1838, 19.1843, 17.0
STEPS = 8  # points a span of the wave


def wave():
    """The wave's centre line, in pixels: a Catmull-Rom curve through the nodes."""
    p = [NODES[0]] + NODES + [NODES[-1]]
    out = []
    for i in range(1, len(p) - 2):
        for k in range(STEPS):
            t = k / STEPS
            out.append(tuple(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3)
                             for a, b, c, d in zip(p[i - 1], p[i], p[i + 1], p[i + 2])))
    return out + [NODES[-1]]


def outline(upem, side):
    """The wave's outline in font units, its left edge `side` from the
    origin: the centre line with half the pen each side of it, the ends
    cut square."""
    line = wave()
    left, right = [], []
    for i, (x, y) in enumerate(line):
        (xa, ya), (xb, yb) = line[max(i - 1, 0)], line[min(i + 1, len(line) - 1)]
        d = math.hypot(xb - xa, yb - ya)
        nx, ny = (ya - yb) / d * PEN / 2, (xb - xa) / d * PEN / 2
        left.append((x + nx, y + ny))
        right.append((x - nx, y - ny))
    ring = left + right[::-1]
    x0 = min(x for x, _ in ring)
    return [(int(round((x - x0) * upem / EM_X)) + side, int(round((BASELINE - y) * upem / EM_Y))) for x, y in ring]


def add_tilde(tt):
    """Adds the tilde to a font (once)."""
    if ord("~") in tt.getBestCmap():
        return
    cmap = tt.getBestCmap()
    # The room each side of it the hyphen has.
    side = tt["hmtx"][cmap[ord("-")]][1]
    ring = outline(tt["head"].unitsPerEm, side)
    # Clockwise, as the font's outer contours (y up).
    area = sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(ring, ring[1:] + ring[:1]))
    if area > 0:
        ring.reverse()
    pen = TTGlyphPen(None)
    pen.moveTo(ring[0])
    for point in ring[1:]:
        pen.lineTo(point)
    pen.closePath()
    tt.setGlyphOrder(tt.getGlyphOrder() + [NAME])
    tt["glyf"][NAME] = pen.glyph()
    tt["glyf"][NAME].recalcBounds(tt["glyf"])
    tt["hmtx"][NAME] = (max(x for x, _ in ring) + side, side)
    if "post" in tt and getattr(tt["post"], "extraNames", None) is not None and tt["post"].formatType == 2.0:
        tt["post"].extraNames.append(NAME)
    for table in tt["cmap"].tables:
        if table.isUnicode():
            table.cmap[ord("~")] = NAME


if __name__ == "__main__":
    font = TTFont(sys.argv[1], recalcTimestamp=False)
    add_tilde(font)
    font.save(sys.argv[1])
    print(sys.argv[1], len(font.getGlyphOrder()), "glyphs")
