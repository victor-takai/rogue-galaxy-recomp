"""Rogue Letters Digits: the font of the menus' and the battle's digits of
HP, AP and Exp, made from Michroma Regular (SIL Open Font License,
thirdparty/fonts/michroma), a square, wide design as the console's digits
are. Three changes, all to what the console draws:
- the 1 has no foot (Michroma's stands on a bar) and a short level flag
  (Michroma's slopes down);
- the P is a small capital (SMALL_P): the only letter the game draws from
  these digits' rows at their weight is the P after the Battle Recorder's
  points, 9 pixels tall beside digits of 11 and 6 wide beside their 8;
- the upright strokes are wider (--wide, font units a side): the console's
  digits are narrow, so the table draws these squeezed across, which thins
  the uprights alone; the console's are thicker than its level strokes.
Only the printable ASCII glyphs are kept, and the font is renamed.

    python -I tools/typeface/strokes/digits_font.py [--wide 100] [--out FILE.ttf]
"""
import argparse
import math
import site
import sys
from pathlib import Path

sys.path.append(site.getusersitepackages())
from fontTools import subset  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402
from fontTools.ttLib.tables._g_l_y_f import GlyphCoordinates  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/michroma/Michroma-Regular.ttf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf"
FAMILY = "Rogue Letters Digits"
MODIFIED = 3878884800  # 2026-11-30 12:00:00, seconds since 1904: the same source builds the same file
# The 1 as the console's: the stem down to the baseline (Michroma's stands
# on a bar) under a short level flag to the left (Michroma's slopes down;
# the user, 2026-12-01, of the levels' 11).
ONE = [(1002, 0), (1002, 1276), (662, 1276), (662, 1536), (1194, 1536), (1194, 0)]
# The P as a small capital: Michroma's scaled across and down, then its
# strokes grown part of the way back (its uprights to three quarters of the
# digits' widened ones: the console's P has a stem of a pixel and a half
# beside the digits' two, and an open bowl; its level strokes to Michroma's
# own), so that it comes out 9/11 of the capitals' height and 3/4 of a
# digit's width, as the console's.
SMALL_P = {"across": 0.739, "down": 0.796, "wide": 74, "tall": 17}


def area(points):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(points, points[1:] + points[:1])) / 2


def side(a, b, turn):
    """Which way across the edge a-b faces out of the ink: 1 right, -1 left,
    0 a level edge."""
    rise = turn * (b[1] - a[1])
    return (rise > 0) - (rise < 0)


def meet(a, b, c, d):
    """Where the line a-b meets the line c-d, or None for two alike."""
    d1, d2 = (b[0] - a[0], b[1] - a[1]), (d[0] - c[0], d[1] - c[1])
    det = d2[0] * d1[1] - d1[0] * d2[1]
    if abs(det) < 0.02 * math.hypot(*d1) * math.hypot(*d2) or det == 0:
        return None
    t = (d2[0] * (c[1] - a[1]) - d2[1] * (c[0] - a[0])) / det
    return (a[0] + t * d1[0], a[1] + t * d1[1])


def widened(points, on, turn, wide):
    """A contour with the ink grown by `wide` across only: every edge moves
    that far the way it faces (a level one stays), and a point goes to where
    its two edges then meet, so a corner keeps both its edges' directions.
    Where a gap narrower than twice the growth closes (the bowl of the 5
    leaving its stem), the edges that came out backwards go, and their
    neighbours meet in a corner."""
    count = len(points)
    ways = [(points[(i + 1) % count][0] - p[0], points[(i + 1) % count][1] - p[1]) for i, p in enumerate(points)]
    moved = []
    for i, p in enumerate(points):
        before, after = points[i - 1], points[(i + 1) % count]
        s1, s2 = side(before, p, turn), side(p, after, turn)
        at = None if s1 == s2 else meet((before[0] + s1 * wide, before[1]), (p[0] + s1 * wide, p[1]),
                                        (p[0] + s2 * wide, p[1]), (after[0] + s2 * wide, after[1]))
        moved.append(at or (p[0] + wide * (s1 + s2) / 2, p[1]))
    on = list(on)
    while len(moved) > 3:
        count = len(moved)
        back = next((i for i in range(count)
                     if (moved[(i + 1) % count][0] - moved[i][0]) * ways[i][0]
                     + (moved[(i + 1) % count][1] - moved[i][1]) * ways[i][1] < 0), None)
        if back is None:
            break
        after = (back + 1) % count
        at = meet(moved[back - 1], moved[back], moved[after], moved[(after + 1) % count])
        if at is None:
            at = ((moved[back][0] + moved[after][0]) / 2, (moved[back][1] + moved[after][1]) / 2)
        moved[back], on[back] = at, 1
        del moved[after], on[after], ways[back]
        if after == 0:
            # The closing edge went: the first point with it, so each edge
            # left is one place earlier.
            ways = ways[1:] + ways[:1]
    return [(round(x), round(y)) for x, y in moved], on


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--wide", type=float, default=100, help="font units added to each side of an upright stroke")
    ap.add_argument("--out", default=str(OUT))
    a = ap.parse_args()
    font = TTFont(SOURCE, recalcTimestamp=False)
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]
    options.notdef_outline = True
    sub = subset.Subsetter(options)
    sub.populate(unicodes=range(0x20, 0x7F))
    sub.subset(font)
    glyf = font["glyf"]
    for name in font.getGlyphOrder():
        glyph = glyf[name]
        if glyph.isComposite() or glyph.numberOfContours <= 0:
            continue
        coords, ends, flags = glyph.getCoordinates(glyf)
        contours, start = [], 0
        for end in ends:
            contours.append(([tuple(xy) for xy in coords[start:end + 1]], [f & 1 for f in flags[start:end + 1]]))
            start = end + 1
        if name == "one":
            contours = [(ONE, [1] * len(ONE))]
        # Which way round the ink is: the outer contours' turn (the largest's).
        turn = 1 if max((area(c) for c, _ in contours), key=abs) > 0 else -1
        if name == "P":
            q = SMALL_P
            # Scaled, on the baseline again after its level strokes grow, and
            # its left edge kept where the uprights' growth leaves room.
            contours = [([(x * q["across"] + q["wide"], y * q["down"] + q["tall"]) for x, y in c], on)
                        for c, on in contours]
            contours = [widened(c, on, turn, q["wide"]) for c, on in contours]
            # The level strokes grown: the same, with across and down swapped
            # (which turns the contour the other way round).
            tall = [widened([(y, x) for x, y in c], on, -turn, q["tall"]) for c, on in contours]
            contours = [([(x, y) for y, x in c], on) for c, on in tall]
            font["hmtx"][name] = (round(font["hmtx"][name][0] * q["across"]) + 2 * q["wide"],
                                  round(min(x for c, _ in contours for x, _ in c)))
        else:
            contours = [widened(c, on, turn, a.wide) for c, on in contours]
        glyph.coordinates = GlyphCoordinates([xy for c, _ in contours for xy in c])
        glyph.flags = bytearray(f for _, on in contours for f in on)
        glyph.endPtsOfContours, last = [], -1
        for c, _ in contours:
            last += len(c)
            glyph.endPtsOfContours.append(last)
        glyph.program.fromBytecode(b"") if hasattr(glyph, "program") else None
        glyph.recalcBounds(glyf)
        # The side bearing is the outline's left edge again (moved by the
        # widening): a renderer that places a glyph by it draws the outline
        # where one that reads the points does.
        font["hmtx"][name] = (font["hmtx"][name][0], glyph.xMin)
    for table in ("fpgm", "prep", "cvt ", "hdmx", "VDMX", "LTSH", "DSIG", "gasp"):
        if table in font:
            del font[table]
    names = {1: FAMILY, 2: "Regular", 3: f"{FAMILY} Regular", 4: f"{FAMILY} Regular",
             6: "RogueLettersDigits-Regular"}
    what = ("The digits of Rogue Galaxy Recompiled's menus and battles: Michroma Regular's printable ASCII, "
            "the 1 without its foot, the P a small capital, the upright strokes wider, after the PlayStation 2 "
            "game's")
    for record in font["name"].names:
        if record.nameID == 0:
            record.string = record.toUnicode() + " Changed (c) 2026, the Rogue Galaxy Recompiled contributors."
        elif record.nameID in names:
            record.string = names[record.nameID]
    for platform in sorted({(r.platformID, r.platEncID, r.langID) for r in font["name"].names}):
        font["name"].setName(what, 10, *platform)
    font["head"].modified = MODIFIED
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    font.save(a.out)
    print(a.out, "wide", a.wide)


if __name__ == "__main__":
    main()
