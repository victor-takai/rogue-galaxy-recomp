"""Rogue Letters Registered: the registered mark of the memory card's messages
("PlayStation(R)2"), in the two sizes the game has (gaiji2.img). The console's
R has a flat top, a wide bowl and a straight leg aslant; Helvetica's, drawn
before, curves its leg and read as a block when bold (the user, 2027-01-02: "o
R original ta bem diferente"). Of our typefaces' R's, Rogue Letters Digits'
(Michroma's) is the closest. Each sign is that R inside the ring of Andika's
own mark, its outline and its hole each scaled to the console's ring; the rest
of the font is Rogue Letters Digits. All three are under the SIL Open Font
License, and so is this one: no outline of TeX Gyre's (the GUST Font License)
goes in it.

    python -I tools/typeface/strokes/registered_font.py [--out FILE]

The message's sign is at U+00AE, the larger one of the dialogue's letters at
U+24C7. Needs fontTools.
"""
import argparse
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

from fontTools.pens.boundsPen import BoundsPen  # noqa: E402
from fontTools.pens.recordingPen import DecomposingRecordingPen, RecordingPen  # noqa: E402
from fontTools.pens.transformPen import TransformPen  # noqa: E402
from fontTools.pens.ttGlyphPen import TTGlyphPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf"
RING = ROOT / "thirdparty/fonts/andika/Andika-Regular.ttf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersRegistered-Regular.ttf"
FAMILY, PS_NAME = "Rogue Letters Registered", "RogueLettersRegistered-Regular"
MODIFIED = 3881736000  # 2027-01-02 12:00:00, seconds since 1904: the same sources build the same file

# The ring, in ems: its box, and its stroke (the table grows it a step). With a
# box 0.007 em smaller (Helvetica's ring's) the top or the foot fell just short
# of a pixel's edge, and the table moved the sign half a pixel up or down.
BOX = (0.0175, -0.0175, 0.7215, 0.6865)
STROKE = 0.043
ADVANCE = 0.737
# Each sign: its name and character, the console's ring (its width and height
# in pixels) and its R: the width, the height, how far its middle is to the
# right of the ring's and its top above the ring's middle.
SIGNS = (("registered", 0x00AE, 12, 14, 6.0, 7.8, 0.0, 4.0),
         ("circledR", 0x24C7, 14, 16, 6.2, 8.5, 0.1, 4.0))


def outline(font, char):
    glyphs = font.getGlyphSet()
    pen = DecomposingRecordingPen(glyphs)
    glyphs[font.getBestCmap()[char]].draw(pen)
    return pen


def bounds(commands):
    pen = BoundsPen(None)
    commands.replay(pen)
    return pen.bounds


def fitted(commands, box, pen):
    """Draws `commands` scaled and moved into `box`."""
    x0, y0, x1, y1 = bounds(commands)
    kx, ky = (box[2] - box[0]) / (x1 - x0), (box[3] - box[1]) / (y1 - y0)
    commands.replay(TransformPen(pen, (kx, 0, 0, ky, box[0] - x0 * kx, box[1] - y0 * ky)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=str(OUT))
    a = ap.parse_args()
    font = TTFont(str(SOURCE), recalcTimestamp=False)
    andika = TTFont(str(RING))
    contours = []
    for op in outline(andika, 0x00AE).value:
        if op[0] == "moveTo":
            contours.append(RecordingPen())
        contours[-1].value.append(op)
    # The ring's outline and its hole, the widest two; the R's are the others.
    contours.sort(key=lambda c: bounds(c)[0] - bounds(c)[2])
    outer, hole = contours[:2]
    letter = outline(font, ord("R"))

    em = font["head"].unitsPerEm
    box = [v * em for v in BOX]
    inner = [box[0] + STROKE * em, box[1] + STROKE * em, box[2] - STROKE * em, box[3] - STROKE * em]
    middle = ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)
    order = font.getGlyphOrder()
    for name, char, ring_w, ring_h, width, height, aside, above in SIGNS:
        px, py = (box[2] - box[0]) / ring_w, (box[3] - box[1]) / ring_h  # a console pixel, in the font's units
        x, top = middle[0] + aside * px, middle[1] + above * py
        pen = TTGlyphPen(None)
        fitted(outer, box, pen)
        fitted(hole, inner, pen)
        fitted(letter, (x - width * px / 2, top - height * py, x + width * px / 2, top), pen)
        order = order + [name]
        font.setGlyphOrder(order)
        font["glyf"][name] = glyph = pen.glyph()
        glyph.recalcBounds(font["glyf"])
        font["hmtx"][name] = (round(ADVANCE * em), glyph.xMin)
        for table in font["cmap"].tables:
            if table.isUnicode():
                table.cmap[char] = name
    font["maxp"].numGlyphs = len(order)

    what = ("The registered mark of Rogue Galaxy Recompiled's memory card messages: the R of Rogue Letters Digits "
            "(made from Michroma) inside the ring of SIL International's Andika, both rescaled")
    ring_copyright = andika["name"].getDebugName(0)
    text = {1: FAMILY, 2: "Regular", 3: PS_NAME, 4: FAMILY, 6: PS_NAME, 16: FAMILY, 17: "Regular"}
    for record in font["name"].names:
        if record.nameID == 0:
            # Both originals' notices, as the licence asks, and the change.
            record.string = (f"{record.toUnicode()} The mark's ring: {ring_copyright}. "
                             "Changed (c) 2027, the Rogue Galaxy Recompiled contributors.")
        elif record.nameID in text:
            record.string = text[record.nameID]
    for platform in sorted({(r.platformID, r.platEncID, r.langID) for r in font["name"].names}):
        font["name"].setName(what, 10, *platform)
    font["head"].modified = MODIFIED
    font.save(a.out)
    print(a.out)


if __name__ == "__main__":
    main()
