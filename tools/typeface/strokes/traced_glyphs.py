"""Rogue Letters' characters traced from Gemini's drawings: the glyphs that
take the place of the pen strokes' in the message font (`letters_rogue.json`),
in the names' (`letters_names.json`) and, four letters, in the menus'
(`letters_rogue_menu.json`; menu_letters.py makes its others).

Each table holds each traced character's glyph as the font holds
it (TrueType contours in font units, each point with its on-curve bit), its
advance, and the name of a glyph of its own when it gets one; under
"alternates", the glyphs a word asks for by name (I.Bar, the plain I of the
Factory's "Incomplete": pieces.py's "I=I.Bar"). The tracing
itself reads the drawings, which hold the console's letters, so it is not in
the repository (tools/typeface/README.md, "Rogue Letters from Gemini's
drawings"); it writes a trial font, and this file takes the traced glyphs
out of it:

    python -I tools/typeface/strokes/build_font.py --strokes-only --dest build/typeface/strokes/only
    python -I tools/typeface/strokes/traced_glyphs.py --from TRIAL.ttf --chars "abc..." \
        --base build/typeface/strokes/only/RogueLetters-Regular.ttf

(both with --font name for the names' font, RogueLettersNames-Regular.ttf, or
--font menu for the menus', RogueLettersMenu-Regular.ttf.)
build_font.py puts them into the font (apply), after the strokes'.
"""
import argparse
import array
import json
import sys
from pathlib import Path

from fontTools.feaLib.builder import addOpenTypeFeaturesFromString
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables import ttProgram
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from alternates import alternates_of  # noqa: E402

TABLE = HERE / "letters_rogue.json"
TABLES = {"normal": TABLE, "name": HERE / "letters_names.json",
          "menu": HERE / "letters_rogue_menu.json"}
SOURCE = ("traced from drawings Gemini (Google's image model) made of the console's {} font, a sheet of words "
          "at a time, in the console glyphs' cells")
SOURCES = {"normal": SOURCE.format("message"), "name": SOURCE.format("names"),
           "menu": SOURCE.format("menu")}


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


def add_alternate(tt, name, char, feature, glyph, width):
    """A glyph of its own at the end of the glyph order, `feature`'s alternate
    of the character's (alternates.py reads it). One for a font: the feature
    code replaces the font's GSUB, so a second would drop the first's."""
    if "GSUB" in tt:
        raise SystemExit(f"{name}: the font has features already")
    tt["glyf"][name] = glyph
    tt["hmtx"][name] = (width, glyph.xMin)
    addOpenTypeFeaturesFromString(tt, f"feature {feature} {{ sub {tt.getBestCmap()[ord(char)]} by {name}; }} {feature};")


def apply(tt, table=TABLE):
    """The traced characters into a built font of the strokes: each one's glyph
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
    for name, alt in data.get("alternates", {}).items():
        g = make_glyph(alt["contours"], glyf)
        add_alternate(tt, name, alt["char"], alt["feature"], g, alt["width"])
    return len(data["letters"])


def dump(font, chars, base, which="normal"):
    """The font's table (TABLES) from a trial font: the characters' glyphs as it holds them;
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
    alternates = {name: {"char": next(chr(c) for c, n in sorted(cmap.items()) if n == base), "feature": tag,
                         "width": tt["hmtx"][name][0], "contours": glyph_points(glyf[name], glyf)}
                  for base, alts in alternates_of(tt).items() for name, tag in alts.items()
                  if which != "menu"}  # the menus' I.Bar is bar_i.py's
    alts = ",\n".join(f"  {json.dumps(n)}: {json.dumps(a, separators=(',', ':'))}" for n, a in alternates.items())
    alts = f',\n "alternates": {{\n{alts}\n }}' if alts else ""
    head = json.dumps({"source": SOURCES[which], "units": tt["head"].unitsPerEm}, ensure_ascii=False)[:-1]
    TABLES[which].write_text(f'{head},\n "letters": {{\n{rows}\n }}{alts}\n}}\n', encoding="utf-8", newline="\n")
    return len(letters)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--font", dest="which", default="normal", choices=sorted(TABLES), help="as build_font.py's")
    ap.add_argument("--from", dest="font", type=Path, required=True, help="the tracing's trial font")
    ap.add_argument("--chars", required=True, help="its traced characters")
    ap.add_argument("--base", type=Path, required=True,
                    help="the strokes' font the trial was made from (build_font.py --strokes-only's)")
    a = ap.parse_args()
    print(TABLES[a.which], dump(a.font, a.chars, a.base, a.which), "characters")


if __name__ == "__main__":
    main()
