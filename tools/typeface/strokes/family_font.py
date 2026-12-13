"""One font for a family of the console's letters: every word the console
writes in one design drawn with the same letters, each letter drawn once
(the user, 2026-12-11: not "uma letra diferente para cada palavra").

- labels: Rogue Letters Labels, the menus' list and column titles
  ("Settings", "Hunter", "Equipment", "Item List"...) and the battle's
  "SKIP:". Its 42 letters were traced from three drawings Gemini
  (Google's Antigravity) made of those words and of the Insectron menu's,
  which are the same design twice as large; the drawings are not kept here.
  Then each outline was cleaned (its corners sharp, its straight runs
  straight), and the letters brought to one baseline, one x-height, one
  capitals' height and one stem width. The colon is two ovals, measured on
  "SKIP:"; the G, O and U, which only the battle's "HIGH", "LOW" and "AUTO
  Lock-On" have, are Heros Bold's own brought to the family's height, its
  stems and bars, as wide as the console's. The other glyphs are TeX Gyre Heros Bold's.
- battle: Rogue Letters Battle, the battle's slanted words: the Burning
  Strike's "Hits!", "Miss!", "Damage" and "PERFECT!", the battle's "No
  Damage", the attack chain's "PUSH!!". Its 21 letters were traced from
  drawings Gemini made of those words, stood upright (each word leans its
  own way: pieces.py's set=), cleaned and levelled the same way; the capital
  S is "Miss!"'s s at the capitals' height (the user, 2026-12-12, of the
  drawing's cut corners: "porque o S do PUSH!! é tao diferente?"; of the
  options sheet: "B"). Each word had a font of its own before, the same
  letter drawn anew in each; measured on the console's edges the one family
  is as near as they were (0.19 to 0.28 texels a word against 0.18 to 0.25).
  The other glyphs are TeX Gyre Heros Condensed Bold's.

A family's file, letters_NAME.json, is the source: "letters", each one's
"width" (its advance) and "contours" (M, L and C commands, a thousandth of an
em, a hole run the other way), and "words", where place_letters.py keeps the
letters' places in each word for the table (make_table.py's pens=).

The glyphs' order is fixed: the printable ASCII by glyph name, then an empty
slot for each accent and mark of the European texts (pages.EUR_ACCENTS), so
that drawing them later moves no glyph's number in the table. No character
maps to a slot: a word that needs one stops the table, and is not drawn
blank.

    python -I tools/typeface/strokes/family_font.py labels [--out FILE]

Needs fontTools, numpy and skia-pathops.
"""
import argparse
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
import column_font  # noqa: E402  (adds the user's site-packages)

import pathops  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

import pages  # noqa: E402

#: Each family: the typeface its other glyphs and its metrics come from, the
#: font's name, its PostScript name and its description.
FAMILIES = {
    "labels": (column_font.SOURCE, "Rogue Letters Labels", "RogueLettersLabels-Regular",
               "The letters of the list and column titles of Rogue Galaxy Recompiled, redrawn after the "
               "PlayStation 2 game's. The other glyphs: TeX Gyre Heros Bold's, www.gust.org.pl"),
    "battle": (column_font.SOURCE.with_name("texgyreheroscn-bold.otf"), "Rogue Letters Battle",
               "RogueLettersBattle-Regular",
               "The letters of the slanted battle words of Rogue Galaxy Recompiled, redrawn after the PlayStation 2 "
               "game's. The other glyphs: TeX Gyre Heros Condensed Bold's, www.gust.org.pl"),
}


def path_of(letter):
    """The letter's outline as it is."""
    path = pathops.Path()
    pen = path.getPen()
    call = {"M": pen.moveTo, "L": pen.lineTo, "C": pen.curveTo}
    for contour in letter["contours"]:
        for op, points in contour:
            call[op](*map(tuple, points))
        pen.closePath()
    return path


def write_words(file, words):
    """The family's file with these words' places, its letters as they are."""
    letters, _, _ = file.read_text(encoding="utf-8").partition('\n "words": {')
    rows = ",\n".join(f"  {json.dumps(text, ensure_ascii=False)}: {json.dumps(word)}" for text, word in words.items())
    file.write_text(f'{letters}\n "words": {{\n{rows}\n }}\n}}\n', encoding="utf-8", newline="\n")


def check_order(path):
    """The order a family's font must have: a source whose ASCII comes in
    another would move every glyph's number in the table."""
    font = TTFont(str(path))
    order, names = font.getGlyphOrder(), font.getBestCmap()
    marks = [f"uni{ord(c):04X}" for c in pages.EUR_ACCENTS]
    ascii_ = order[1:-len(marks)]
    if (order[0] != ".notdef" or order[-len(marks):] != marks or sorted(names) != list(range(0x20, 0x7F))
            or ascii_ != sorted(ascii_, key=lambda n: (n.lower(), n)) or set(names.values()) != set(ascii_)):
        raise SystemExit(f"{path}: its glyphs are not in the families' order")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("family", choices=sorted(FAMILIES))
    ap.add_argument("--out", help="by default the family's font in thirdparty/fonts/rogue-letters")
    a = ap.parse_args()
    source, family, ps_name, what = FAMILIES[a.family]
    out = Path(a.out or column_font.OUT.with_name(f"{ps_name}.otf"))
    letters = json.loads((HERE / f"letters_{a.family}.json").read_text(encoding="utf-8"))["letters"]
    column_font.build({c: (path_of(g), g["width"]) for c, g in letters.items()}, source, out, family, ps_name, what,
                      reserve=pages.EUR_ACCENTS)
    check_order(out)
    print(f"{out}: {len(letters)} letters drawn, {len(pages.EUR_ACCENTS)} slots kept")


if __name__ == "__main__":
    main()
