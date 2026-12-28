"""Rogue Letters Column: the letters of the plate
"Complete", drawn for the Battle Recorder's list words
("Hunter", "Name", "Points", "Monster", "Target", "List", "Total", "Rank",
"Hunted": menu_br_a_EN.img), which are Rogue Letters Labels' since
2026-12-12 (family_font.py). No typeface we could measure is the console's
there: letter by letter a different one came nearest each time, and its g
has two bowls. So the 21 letters those words use are TeX Gyre Heros Bold's
outlines moved to the console's pixels (column_letters.json: the points in
the typeface's units, 1000 an em); the g (two ovals and an ear), the R, the r,
the M (a thinner left stem, a vertex short of the baseline) and the m
(three stems, two arches alike) are simple shapes drawn for it. The other
letters are the typeface's own. Only the printable ASCII is kept, and the
font is renamed as the GUST Font License asks.

The outlines were fitted with every word modelled whole and a letter one
shape in all the words it is in: the points that share an x move across
together and the ones that share a y up and down together, never past one
another, so stems stay straight and bars level. The room each side of a
letter is what puts the words' letters where the console has them (least
squares over the pairs).

    python -I tools/typeface/strokes/column_font.py [--letters FILE] [--out FILE]

Needs fontTools, numpy and skia-pathops.
"""
import argparse
import json
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

import numpy as np  # noqa: E402
import pathops  # noqa: E402
from fontTools import subset  # noqa: E402
from fontTools.pens.t2CharStringPen import T2CharStringPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/tex-gyre/texgyreheros-bold.otf"
LETTERS = Path(__file__).with_name("column_letters.json")
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersColumn-Regular.otf"
FAMILY, PS_NAME = "Rogue Letters Column", "RogueLettersColumn-Regular"
WHAT = ("The letters of the list words of Rogue Galaxy Recompiled's Battle Recorder: TeX Gyre Heros Bold's, "
        "21 of them redrawn after the PlayStation 2 game's. "
        "The original: TeX Gyre Heros, www.gust.org.pl")
MODIFIED = 3879144000  # 2026-12-03 12:00:00, seconds since 1904: the same source builds the same file


def path_of(letter, dx=0.0):
    """The letter's outline: its contours joined, less the ones marked as
    holes (a letter of the typeface's own keeps its contours' directions)."""
    holes = letter.get("hole") or [False] * len(letter["contours"])
    cut = any(holes)
    paths = [pathops.Path(), pathops.Path()]
    for contour, hole in zip(letter["contours"], holes):
        pen = paths[1 if cut and hole else 0].getPen()
        for op, pts in contour:
            pts = [(x + dx, y) for x, y in pts]
            if op == "M":
                pen.moveTo(pts[0])
            elif op == "L":
                pen.lineTo(pts[0])
            else:
                pen.curveTo(*pts)
        pen.closePath()
    for path in paths:
        path.simplify(fix_winding=True, keep_starting_points=False)
    if not cut:
        return paths[0]
    return pathops.op(paths[0], paths[1], pathops.PathOp.DIFFERENCE, fix_winding=True, keep_starting_points=False)


def bearings(data, bounds):
    """{letter: (left, right)}: the room each side, in units, that puts the
    words' letters where the fit has them."""
    names = sorted(data["letters"])
    index = {c: i for i, c in enumerate(names)}
    n = len(names)
    rows, want = [], []
    for key, word in data["words"].items():
        text = word.get("text", key)
        ex = word.get("ex", data["ex"])  # the word's own size, pixels an em across
        places = iter(word["x"])
        at = [(c, next(places)) if c != " " else None for c in text]
        for one, two in zip(at, at[1:]):
            if one is None or two is None:  # a space between them
                continue
            (a, xa), (b, xb) = one, two
            gap = ((xb - xa) * 1000 / ex) + bounds[b][0] - bounds[a][2]
            row = np.zeros(2 * n)
            row[n + index[a]] = 1  # a's right
            row[index[b]] = 1      # b's left
            rows.append(row)
            want.append(gap)
    for c in names:  # the same room both sides, where the pairs do not say
        row = np.zeros(2 * n)
        row[index[c]], row[n + index[c]] = 0.2, -0.2
        rows.append(row)
        want.append(0.0)
    sol = np.linalg.lstsq(np.array(rows), np.array(want), rcond=None)[0]
    return {c: (max(float(sol[index[c]]), 0.0), max(float(sol[n + index[c]]), 0.0)) for c in names}


def letters(data):
    """{glyph name: (pathops.Path, advance width)}."""
    raw = {c: path_of(d) for c, d in data["letters"].items()}
    room = bearings(data, {c: p.bounds for c, p in raw.items()})
    out = {}
    for c, d in data["letters"].items():
        left, right = (int(round(v)) for v in room[c])
        x0, _, x1, _ = raw[c].bounds
        out[c] = (path_of(d, left - x0), left + int(round(x1 - x0)) + right)
    return out


def reserve_slots(font, chars):
    """Empty glyphs at the end of the order, one for each of chars, that no
    character maps to: a letter drawn there later moves no glyph's number
    (the table's words hold glyph numbers). Their names, in order."""
    top = font["CFF "].cff.topDictIndex[0]
    strings = top.CharStrings
    names = [f"uni{ord(c):04X}" for c in chars]
    private = strings[".notdef"].private
    for name in names:
        if name in strings.charStrings:
            raise SystemExit(f"{name} is a glyph of the font already")
        pen = T2CharStringPen(-top.Private.nominalWidthX, None)
        strings.charStrings[name] = len(strings.charStringsIndex)
        strings.charStringsIndex.append(pen.getCharString(private=private, globalSubrs=strings[".notdef"].globalSubrs))
        top.charset.append(name)
        font["hmtx"][name] = (0, 0)
    font.setGlyphOrder(list(top.charset))
    return names


def build(made, source, out, family, ps_name, what, reserve=""):
    """The font of the letters `made` ({letter: (pathops.Path, advance
    width)}), its other glyphs and metrics `source`'s, written to `out`; with
    slots kept for the characters of `reserve` (reserve_slots), a made one
    drawn in its slot and mapped to its character."""
    font = TTFont(str(source), recalcTimestamp=False)
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 10, 13, 14, 16, 17]
    options.notdef_outline = True
    sub = subset.Subsetter(options)
    sub.populate(unicodes=range(0x20, 0x7F))
    sub.subset(font)
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    if reserve:
        slots = dict(zip(reserve, reserve_slots(font, reserve)))
        for table in font["cmap"].tables:
            table.cmap.update({ord(c): name for c, name in slots.items() if c in made})
    glyphs = font.getGlyphSet()
    names = font.getBestCmap()  # a character's glyph name: the letter itself for letters, "one" for 1
    for char, (path, width) in sorted(made.items()):
        name = names[ord(char)]
        # A charstring holds its width less the font's nominal one.
        pen = T2CharStringPen(width - top.Private.nominalWidthX, glyphs)
        path.draw(pen)
        old = top.CharStrings[name]
        top.CharStrings[name] = pen.getCharString(private=old.private, globalSubrs=old.globalSubrs)
        font["hmtx"][name] = (width, int(round(path.bounds[0])))
    cff.fontNames = [ps_name]
    top.FullName, top.FamilyName = family, family
    text = {1: family, 2: "Regular", 3: ps_name, 4: family, 6: ps_name, 16: family, 17: "Regular"}
    for record in font["name"].names:
        if record.nameID == 0:
            # What the licence asks of a changed font: said in the font too.
            record.string = record.toUnicode() + " Changed (c) 2026, the Rogue Galaxy Recompiled contributors."
        elif record.nameID in text:
            record.string = text[record.nameID]
    for platform in sorted({(r.platformID, r.platEncID, r.langID) for r in font["name"].names}):
        font["name"].setName(what, 10, *platform)
    font["head"].modified = MODIFIED
    Path(out).parent.mkdir(parents=True, exist_ok=True)
    font.save(str(out))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--letters", default=str(LETTERS))
    ap.add_argument("--out", default=str(OUT))
    ap.add_argument("--source", default=str(SOURCE), help="the typeface the other glyphs and the metrics come from")
    ap.add_argument("--family", default=FAMILY)
    ap.add_argument("--ps-name", default=PS_NAME)
    ap.add_argument("--what", default=WHAT, help="the font's description")
    a = ap.parse_args()
    data = json.loads(Path(a.letters).read_text(encoding="utf-8"))
    made = letters(data)
    build(made, a.source, a.out, a.family, a.ps_name, a.what)
    print(a.out, Path(a.out).stat().st_size, "bytes")
    for name, (path, width) in sorted(made.items()):
        print(name, width, [round(v) for v in path.bounds], end="; ")
    print()


if __name__ == "__main__":
    main()
