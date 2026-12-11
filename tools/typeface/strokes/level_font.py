"""Rogue Letters Level: the letters of the battle's end "LEVEL UP !"
(battle_menu_ed_EN.img). The console's is a Helvetica whose exclamation
mark is a straight bar as wide as the letters' stems, its dot a square
hanging a little under the baseline; the typeface's own narrows to half its
width at the foot and looks thin beside the letters (the user, 2026-12-01:
"a exclamação ta bem diferente do original"). The font is TeX Gyre Heros
Regular (a free Helvetica) with that one mark redrawn so, the others as
they are, only the printable ASCII kept, renamed as the GUST Font License
asks.

    python -I tools/typeface/strokes/level_font.py [--out FILE]

Needs fontTools.
"""
import argparse
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

from fontTools import subset  # noqa: E402
from fontTools.pens.t2CharStringPen import T2CharStringPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/tex-gyre/texgyreheros-regular.otf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersLevel-Regular.otf"
FAMILY, PS_NAME = "Rogue Letters Level", "RogueLettersLevel-Regular"
MODIFIED = 3878971200  # 2026-12-01 12:00:00, seconds since 1904: the same source builds the same file

# The mark in the typeface's units (1000 an em, capitals 729 high), measured
# on the console's word (capitals 17 pixels high): the bar the I's stem wide
# (93) about the typeface's own mark's middle, from the capitals' top down
# to 2.4 pixels over the baseline; the dot from 1.1 pixels over the baseline
# to 1 under it. The table draws the word with its strokes grown (0.64
# pixels a side, 30 units: the letters' stems and tops grow alike), so the
# bar's foot and the dot's edges stand that much inside, or the gap closes.
LEFT, RIGHT = 93, 186
BAR = (140, 729)
DOT = (-16, 21)


def box(pen, x0, y0, x1, y1):
    pen.moveTo((x0, y0))
    pen.lineTo((x1, y0))
    pen.lineTo((x1, y1))
    pen.lineTo((x0, y1))
    pen.closePath()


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
    # A charstring holds its width less the font's nominal one.
    pen = T2CharStringPen(glyphs["exclam"].width - top.Private.nominalWidthX, glyphs)
    box(pen, LEFT, BAR[0], RIGHT, BAR[1])
    box(pen, LEFT, DOT[0], RIGHT, DOT[1])
    old = top.CharStrings["exclam"]
    top.CharStrings["exclam"] = pen.getCharString(private=old.private, globalSubrs=old.globalSubrs)
    cff.fontNames = [PS_NAME]
    top.FullName, top.FamilyName = FAMILY, FAMILY
    what = ("The letters of Rogue Galaxy Recompiled's \"LEVEL UP !\": TeX Gyre Heros Regular's, "
            "its exclamation mark redrawn after the PlayStation 2 game's. "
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
