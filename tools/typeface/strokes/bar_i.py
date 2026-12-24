"""The menu font's plain I: an alternate of its capital I without the two
serifs, for the words the console's artists drew so (the shop's "(In
Development)": the game's own fonts have the serifs, its pictures' words not
always). The glyph I.Bar, the I's stem alone from its foot to its top, and a
cv01 feature that names it, so the table's words can ask for it
(pieces.py's "I=I.Bar").

build_font.py adds it to the menu font; alone, this adds it to a font
already built:

    python -I tools/typeface/strokes/bar_i.py FONT.ttf

Needs fontTools.
"""
import sys

from fontTools.feaLib.builder import addOpenTypeFeaturesFromString
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

NAME = "I.Bar"


def stem(tt, glyph):
    """(left, right, bottom, top) of a glyph's stem: where its outline
    crosses the level half way up it, and its own bottom and top."""
    pen = DecomposingRecordingPen(tt.getGlyphSet())
    tt.getGlyphSet()[glyph].draw(pen)
    points, rings = [], []
    for op, args in pen.value:
        if op == "moveTo":
            points = [args[0]]
        elif op in ("lineTo", "qCurveTo", "curveTo"):
            # The control points too: the stem's sides are straight, and a
            # curve's own lie on its side of the stem.
            points += [a for a in args if a is not None]
        elif op in ("closePath", "endPath"):
            rings.append(points)
    ys = [y for ring in rings for _, y in ring]
    bottom, top = min(ys), max(ys)
    level = (bottom + top) / 2
    crossings = []
    for ring in rings:
        for (x0, y0), (x1, y1) in zip(ring, ring[1:] + ring[:1]):
            if (y0 - level) * (y1 - level) < 0:
                crossings.append(x0 + (x1 - x0) * (level - y0) / (y1 - y0))
    if len(crossings) < 2:
        raise SystemExit(f"{glyph}: no stem at its middle")
    return min(crossings), max(crossings), bottom, top


def add_bar_i(tt):
    """Adds I.Bar and its feature to a font (once)."""
    if NAME in tt.getGlyphOrder():
        return
    base = tt.getBestCmap()[ord("I")]
    left, right, bottom, top = (int(round(v)) for v in stem(tt, base))
    # The room each side of it the small l's stem has on its left (the
    # capital's own is its serifs').
    side = tt["hmtx"][tt.getBestCmap()[ord("l")]][1]
    right, left = side + right - left, side
    pen = TTGlyphPen(None)
    # Clockwise, as the font's outer contours.
    pen.moveTo((left, bottom))
    pen.lineTo((left, top))
    pen.lineTo((right, top))
    pen.lineTo((right, bottom))
    pen.closePath()
    tt.setGlyphOrder(tt.getGlyphOrder() + [NAME])
    tt["glyf"][NAME] = pen.glyph()
    tt["glyf"][NAME].recalcBounds(tt["glyf"])
    tt["hmtx"][NAME] = (right + side, left)
    if "post" in tt and getattr(tt["post"], "extraNames", None) is not None and tt["post"].formatType == 2.0:
        tt["post"].extraNames.append(NAME)
    addOpenTypeFeaturesFromString(tt, f"feature cv01 {{ sub {base} by {NAME}; }} cv01;")


if __name__ == "__main__":
    font = TTFont(sys.argv[1], recalcTimestamp=False)
    add_bar_i(font)
    font.save(sys.argv[1])
    print(sys.argv[1], len(font.getGlyphOrder()), "glyphs")
