"""Rogue Letters Recorder: the letters of the Battle Recorder's "Quarries",
"Hunting Record" and "Ranking" (menu_br_a_EN.img). The console's is a narrow
Helvetica Bold
whose Q is a narrow oval with a short tail that hangs under it, out of its
counter, and whose R is narrow, its leg a straight diagonal from the bowl's
foot, and whose r has a short arm; the
typeface's own Q has its tail across the oval and its R a leg that stands
nearly upright (the user, 2026-12-03: "o Q e o R maiusculo tao
bem diferentes"). The font is TeX Gyre Heros Condensed Bold (a free
Helvetica) with those three letters redrawn so, the others as they are, only
the printable ASCII kept, renamed as the GUST Font License asks.

    python -I tools/typeface/strokes/recorder_font.py [--out FILE]

Needs fontTools and skia-pathops.
"""
import argparse
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

import pathops  # noqa: E402
from fontTools import subset  # noqa: E402
from fontTools.pens.t2CharStringPen import T2CharStringPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersRecorder-Regular.otf"
FAMILY, PS_NAME = "Rogue Letters Recorder", "RogueLettersRecorder-Regular"
MODIFIED = 3879144000  # 2026-12-03 12:00:00, seconds since 1904: the same source builds the same file

# The three letters in the typeface's units (1000 an em, capitals 718 high,
# stems 120 wide), each a few closed outlines, merged. Their measures are
# the ones that, drawn at the console's size (the words' cells, 15.7 pixels
# an em down and 18.8 across), come nearest to its pixels.
#
# The R: the typeface's stem and bars (their heights are the console's), the
# bowl 7 pixels across where the typeface's is 9, as round (between the
# narrower one of "Ranking" and the wider one of "Record"), and the leg a
# straight band that leaves the bowl's foot close to the stem and ends right
# of the bowl.
R_WIDTH = 490
R = [
    # The stem.
    [("M", (62, 0)), ("L", (182, 0)), ("L", (182, 718)), ("L", (62, 718))],
    # The bowl's outside.
    [("M", (62, 280)), ("L", (285, 280)), ("C", (383, 280), (445, 372), (445, 500)),
     ("C", (445, 632), (383, 718), (285, 718)), ("L", (62, 718))],
    # The leg.
    [("M", (340, 0)), ("L", (460, 0)), ("L", (345, 300)), ("L", (215, 300))],
]
R_COUNTER = [("M", (182, 402)), ("L", (260, 402)), ("C", (303, 402), (325, 438), (325, 498)),
             ("C", (325, 560), (303, 595), (260, 595)), ("L", (182, 595))]
# The Q: the typeface's O (and its own Q's oval) 8.6 pixels across where it
# is 10.6, its strokes as wide, and the tail a short band from the oval's
# foot down to the right, under the oval's right half.
Q_WIDTH = 546
Q_LEFT, Q_RIGHT, Q_STROKE = 36, 510, 123
Q_TAIL = [("M", (360, -110)), ("L", (500, -110)), ("L", (380, 80)), ("L", (250, 60))]
# The r: the typeface's with its arm a pixel shorter, the stem's top where
# the typeface has it (the user, 2026-12-03: the two tops look level in the
# console).
LOWER_R_WIDTH = 319
LOWER_R = [("M", (270, 402)), ("L", (270, 544)), ("C", (260, 546), (257, 546), (253, 546)),
           ("C", (211, 546), (188, 530), (162, 505)), ("L", (162, 532)), ("L", (52, 532)), ("L", (52, 0)),
           ("L", (166, 0)), ("L", (166, 277)), ("C", (166, 363), (193, 404), (248, 404)),
           ("C", (257, 404), (264, 403), (270, 402))]


def path_of(*contours):
    path = pathops.Path()
    pen = path.getPen()
    for contour in contours:
        for op, *pts in contour:
            if op == "M":
                pen.moveTo(pts[0])
            elif op == "L":
                pen.lineTo(pts[0])
            else:
                pen.curveTo(*pts)
        pen.closePath()
    path.simplify(fix_winding=True, keep_starting_points=False)
    return path


def oval(x0, x1, y0, y1):
    """An oval as the typeface draws its O: four curves, the handles 0.6 of
    the way to the corners (its sides straighter than a circle's)."""
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    hx, hy = 0.6 * (x1 - x0) / 2, 0.6 * (y1 - y0) / 2
    return [("M", (x1, cy)), ("C", (x1, cy + hy), (cx + hx, y1), (cx, y1)), ("C", (cx - hx, y1), (x0, cy + hy), (x0, cy)),
            ("C", (x0, cy - hy), (cx - hx, y0), (cx, y0)), ("C", (cx + hx, y0), (x1, cy - hy), (x1, cy))]


def letters():
    """{glyph name: (pathops.Path, advance width)}."""
    r = pathops.op(path_of(*R), path_of(R_COUNTER), pathops.PathOp.DIFFERENCE)
    ring = pathops.op(path_of(oval(Q_LEFT, Q_RIGHT, -19, 737)),
                      path_of(oval(Q_LEFT + Q_STROKE, Q_RIGHT - Q_STROKE, 108, 610)), pathops.PathOp.DIFFERENCE)
    q = pathops.op(ring, path_of(Q_TAIL), pathops.PathOp.UNION)
    for path in (r, q):
        path.simplify(fix_winding=True, keep_starting_points=False)
    lower_r = path_of(LOWER_R)
    return {"R": (r, R_WIDTH), "Q": (q, Q_WIDTH), "r": (lower_r, LOWER_R_WIDTH)}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=str(OUT))
    a = ap.parse_args()
    font = TTFont(str(SOURCE), recalcTimestamp=False)
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 10, 13, 14, 16, 17]
    options.notdef_outline = True
    sub = subset.Subsetter(options)
    sub.populate(unicodes=range(0x20, 0x7F))
    sub.subset(font)
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    glyphs = font.getGlyphSet()
    for name, (path, width) in letters().items():
        # A charstring holds its width less the font's nominal one.
        pen = T2CharStringPen(width - top.Private.nominalWidthX, glyphs)
        path.draw(pen)
        old = top.CharStrings[name]
        top.CharStrings[name] = pen.getCharString(private=old.private, globalSubrs=old.globalSubrs)
        font["hmtx"][name] = (width, int(round(path.bounds[0])))
    cff.fontNames = [PS_NAME]
    top.FullName, top.FamilyName = FAMILY, FAMILY
    what = ("The letters of Rogue Galaxy Recompiled's Battle Recorder: TeX Gyre Heros Condensed Bold's, "
            "its Q, R and r redrawn after the PlayStation 2 game's. "
            "The original: TeX Gyre Heros, www.gust.org.pl")
    text = {1: FAMILY, 2: "Regular", 3: PS_NAME, 4: FAMILY, 6: PS_NAME, 16: FAMILY, 17: "Regular"}
    for record in font["name"].names:
        if record.nameID == 0:
            # What the licence asks of a changed font: said in the font too.
            record.string = record.toUnicode() + " Changed (c) 2026, the Rogue Galaxy Recompiled contributors."
        elif record.nameID in text:
            record.string = text[record.nameID]
    for platform in sorted({(r.platformID, r.platEncID, r.langID) for r in font["name"].names}):
        font["name"].setName(what, 10, *platform)
    font["head"].modified = MODIFIED
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    font.save(a.out)
    print(a.out, Path(a.out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
