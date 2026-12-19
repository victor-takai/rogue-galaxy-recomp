"""Rogue Letters' characters traced from Gemini's drawings: the glyphs that
take the place of the pen strokes' in the message font.

`letters_rogue.json` holds each traced character's glyph as the font holds
it (TrueType contours in font units, each point with its on-curve bit), its
advance, and the name of a glyph of its own when it gets one. The tracing
itself reads the drawings, which hold the console's letters, so it is not in
the repository (tools/typeface/README.md, "Rogue Letters from Gemini's
drawings"); it writes a trial font, and this file takes the traced glyphs
out of it:

    python -I tools/typeface/strokes/build_font.py --strokes-only --dest build/typeface/strokes/only
    python -I tools/typeface/strokes/traced_glyphs.py --from TRIAL.ttf --chars "abc..." \
        --base build/typeface/strokes/only/RogueLetters-Regular.ttf

build_font.py puts them into the message font (apply), after the strokes'.
"""
import argparse
import array
import json
from pathlib import Path

from fontTools.ttLib import TTFont
from fontTools.ttLib.tables import ttProgram
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates

HERE = Path(__file__).resolve().parent
TABLE = HERE / "letters_rogue.json"
SOURCE = ("traced from drawings Gemini (Google's image model) made of the console's message font, a sheet of words "
          "at a time, in the console glyphs' cells")


def glyph_points(g, glyf):
    """A TrueType glyph's contours: per contour its points as [x, y, on]."""
    coords, ends, flags = g.getCoordinates(glyf)
    out, start = [], 0
    for end in ends:
        out.append([[int(coords[i][0]), int(coords[i][1]), flags[i] & 1] for i in range(start, end + 1)])
        start = end + 1
    return out


def make_glyph(contours, glyf):
    g = Glyph()
    g.numberOfContours = len(contours)
    g.coordinates = GlyphCoordinates([(x, y) for c in contours for x, y, _ in c])
    g.flags = array.array("B", [on for c in contours for _, _, on in c])
    g.endPtsOfContours, n = [], 0
    for c in contours:
        n += len(c)
        g.endPtsOfContours.append(n - 1)
    g.program = ttProgram.Program()
    g.program.fromBytecode(b"")
    g.recalcBounds(glyf)
    return g


def apply(tt, table=TABLE):
    """The traced characters into a built message font: each one's glyph
    replaced, or a glyph of its own added at the end of the glyph order (so
    no other glyph's index moves) for a character that shares its glyph with
    another the console draws differently (' and the European ’)."""
    data = json.loads(Path(table).read_text(encoding="utf-8"))
    if data.get("units") != tt["head"].unitsPerEm:
        raise SystemExit(f"{table}: in {data.get('units')} units an em, the font in {tt['head'].unitsPerEm}")
    glyf, hmtx = tt["glyf"], tt["hmtx"]
    cmap = tt.getBestCmap()
    for ch in sorted(data["letters"], key=ord):
        letter = data["letters"][ch]
        name = letter.get("glyph") or cmap[ord(ch)]
        if name not in glyf.glyphs:
            glyf[name] = Glyph()  # at the end of the order
            for sub in tt["cmap"].tables:
                if sub.isUnicode():
                    sub.cmap[ord(ch)] = name
        elif cmap[ord(ch)] != name:
            raise SystemExit(f"{table}: {ch} is drawn by {cmap[ord(ch)]}, not {name}")
        g = make_glyph(letter["contours"], glyf)
        glyf[name] = g
        hmtx[name] = (letter["width"], g.xMin)
    return len(data["letters"])


def dump(font, chars, base, table=TABLE):
    """The table from a trial font: the characters' glyphs as it holds them;
    a character whose glyph is not the base font's for it gets that glyph's
    name (a glyph of its own)."""
    tt, bt = TTFont(str(font)), TTFont(str(base))
    glyf, cmap, bcmap = tt["glyf"], tt.getBestCmap(), bt.getBestCmap()
    letters = {}
    for ch in chars:
        name = cmap[ord(ch)]
        row = {"width": tt["hmtx"][name][0], "contours": glyph_points(glyf[name], glyf)}
        if bcmap.get(ord(ch)) != name:
            row = {"glyph": name, **row}
        letters[ch] = row
    rows = ",\n".join(f"  {json.dumps(c, ensure_ascii=False)}: {json.dumps(r, separators=(',', ':'))}"
                      for c, r in sorted(letters.items(), key=lambda kv: ord(kv[0])))
    head = json.dumps({"source": SOURCE, "units": tt["head"].unitsPerEm}, ensure_ascii=False)[:-1]
    Path(table).write_text(f'{head},\n "letters": {{\n{rows}\n }}\n}}\n', encoding="utf-8", newline="\n")
    return len(letters)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--from", dest="font", type=Path, required=True, help="the tracing's trial font")
    ap.add_argument("--chars", required=True, help="its traced characters")
    ap.add_argument("--base", type=Path, required=True,
                    help="the strokes' font the trial was made from (build_font.py --strokes-only's)")
    a = ap.parse_args()
    print(TABLE, dump(a.font, a.chars, a.base), "characters")


if __name__ == "__main__":
    main()
