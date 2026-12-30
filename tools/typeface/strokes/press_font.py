"""Rogue Letters Press: the letters of the briefing screen's "Press"
(loading2_en.img). No typeface has the console's: against some fifty sans
serifs, letter by letter, Helvetica Bold and its condensed cut are the
closest and good at the P, the r and the e, and none is at the s; the
console's small letters are tall (four fifths of the P) and go a pixel
under its baseline (the user, 2026-12-07: "sao as letras mesmo ...
principalmente na parte do e e s"). The font is TeX Gyre Heros Condensed
Bold (a free Helvetica) with the word's four letters moved toward the
console's pixels and spaced as its word (adapt_word.py --word Press), the
rest of the font as it is, renamed as the GUST Font License asks.

    python -I tools/typeface/strokes/press_font.py [--out FILE]

Needs fontTools.
"""
import argparse
import json
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

from fontTools.pens.t2CharStringPen import T2CharStringPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersPress-Regular.otf"
ADAPTED = Path(__file__).resolve().parent / "letters_press.json"
FAMILY, PS_NAME = "Rogue Letters Press", "RogueLettersPress-Regular"
MODIFIED = 3879489600  # 2026-12-07 12:00:00, seconds since 1904: the same source builds the same file

# No letter drawn whole by hand: the letters are adapt_word.py's, the e and
# the r with points put by hand after them (AFTER).
LETTERS = {}
# Points of letters_press.json's letters put by hand, by their number there
# (they hold for that file as it is: a letter adapted again has other
# points, and its entry here must go or be made again).
# The e as the console's (the user, 2026-12-07: "o e do press parece
# levemente angulado no original, e essa parte termina apontando pra cima,
# e buraco do e parece maior"): its bar rising to the right by some five
# degrees, its end cut across the stroke so that it points up, its hole
# and its opening a quarter of a pixel larger than the console's core,
# whose dark edge is faint inside them where ours is whole
# (build/typeface/harness/letter_overlay.py, e_try3.json: 8.3 pixels of
# difference in the letter's box before, 8.1 after).
AFTER = {"e": {0: (434, 238), 1: (138, 215), 2: (142, 159), 3: (190, 93), 4: (241, 93), 5: (321, 94), 6: (335, 180),
               7: (430, 145), 8: (425, 63), 19: (434, 260), 20: (314, 332), 21: (319, 439), 22: (218, 439),
               23: (166, 439), 24: (127, 382), 25: (119, 318)},
         # The r by the console's pixels, Arial Narrow Bold beside it as a
         # ruler (the one letter a typeface measured closer at: its arm ends
         # a pixel further right and is thinner, a nick where it leaves the
         # stem; r_try1.json: 4.5 pixels of difference before, 1.3 after).
         "r": {0: (309, 426), 1: (299, 425), 2: (285, 423), 3: (273, 422), 4: (169, 420), 5: (168, 340), 6: (168, 18),
               7: (60, 18), 8: (60, 539), 9: (155, 539), 10: (168, 494), 11: (183, 516), 12: (221, 539), 13: (244, 539),
               14: (292, 539), 15: (304, 539), 16: (309, 537)}}


def quadratic(g):
    """A letter of letters_press.json (TrueType points, on-curve flags and
    contour ends) as pen commands."""
    commands, start = [], 0
    for end in g["ends"]:
        pts = [tuple(p) for p in g["coords"][start:end + 1]]
        on = g["on"][start:end + 1]
        first = on.index(1)
        pts, on = pts[first:] + pts[:first], on[first:] + on[:first]
        commands.append(("moveTo", [pts[0]]))
        run = []
        for p, o in list(zip(pts[1:], on[1:])) + [(pts[0], 1)]:
            run.append(p)
            if o:
                commands.append(("lineTo", run) if len(run) == 1 else ("qCurveTo", run))
                run = []
        commands.append(("closePath", []))
        start = end + 1
    return commands


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=str(OUT))
    ap.add_argument("--base", action="store_true",
                    help="the letters as redrawn here only, before adapt_word.py moves them (to build/typeface)")
    a = ap.parse_args()
    if a.base:
        a.out = str(ROOT / "build/typeface/press_base.otf")
        Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    letters, widths = dict(LETTERS), {}
    if not a.base and ADAPTED.exists():
        # The word's letters as adapt_word.py moved them toward the console's
        # pixels (TrueType curves: qCurveTo), and each one's advance the
        # distance it found to the next letter, so the word is spaced as
        # the console's.
        adapted = json.loads(ADAPTED.read_text(encoding="utf-8"))
        for name, g in adapted["letters"].items():
            for n, point in AFTER.get(name, {}).items():
                g["coords"][n] = list(point)
            letters[name] = quadratic(g)
        pens, word = adapted["pens"], adapted["word"]
        for i, name in enumerate(word[:-1]):
            widths[name] = int(round((pens[i + 1] - pens[i]) / adapted["em"][0] * adapted["units"]))
    font = TTFont(str(SOURCE), recalcTimestamp=False)
    if letters:
        # The letters the Factory's button adds in the European languages
        # ("Appuyez sur", "drücken", "Pulsa", "Premi"), traced from Gemini's
        # drawing of them (2026-12-30): each one's width and a side.
        for char, g in adapted["european"].items():
            name = font.getBestCmap()[ord(char)]
            letters[name], widths[name] = quadratic(g), max(x for x, _ in g["coords"]) + 50
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    glyphs = font.getGlyphSet()
    for name, commands in letters.items():
        # A charstring holds its width less the font's nominal one.
        pen = T2CharStringPen(widths.get(name, glyphs[name].width) - top.Private.nominalWidthX, glyphs)
        for op, points in commands:
            getattr(pen, op)(*points)
        old = top.CharStrings[name]
        new = pen.getCharString(private=old.private, globalSubrs=old.globalSubrs)
        top.CharStrings[name] = new
    for name, width in widths.items():
        font["hmtx"][name] = (width, font["hmtx"][name][1])
    cff.fontNames = [PS_NAME]
    top.FullName, top.FamilyName = FAMILY, FAMILY
    what = ("The letters of Rogue Galaxy Recompiled's briefing word \"Press\": TeX Gyre Heros Condensed Bold's, "
            "the word's four letters moved toward the PlayStation 2 game's and respaced. "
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
    font.save(a.out)
    print(a.out)


if __name__ == "__main__":
    main()
