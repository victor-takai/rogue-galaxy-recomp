"""Rogue Letters Story: the letters of the briefing screen's "Story"
(loading2_en.img). The console's is Times, slanted, drawn small: at that
size its S has short serifs, its r's arm ends plain and its y's leg ends
straight and thin, where the typeface drawn large shows long serifs and two
ball terminals (the user, 2026-11-29: "o S,y,r tem visivelmente coisas que o
original nao tem"). The font is TeX Gyre Termes Regular (a free Times) with
the word's five letters moved a little toward the console's and spaced as
its word (adapt_word.py), those three redrawn so, the rest of the font as
it is, renamed as the GUST Font License asks.

    python -I tools/typeface/strokes/story_font.py [--out FILE]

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
SOURCE = ROOT / "thirdparty/fonts/tex-gyre/texgyretermes-regular.otf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersStory-Regular.otf"
ADAPTED = Path(__file__).resolve().parent / "letters_story.json"
FAMILY, PS_NAME = "Rogue Letters Story", "RogueLettersStory-Regular"
MODIFIED = 3878798400  # 2026-11-29 12:00:00, seconds since 1904: the same source builds the same file

# The three letters, in the typeface's units (1000 an em), as pen commands:
# Termes's own contours, changed only at the ends named.
LETTERS = {
    # The arm ends blunt, no ball under it; the stem ends on the baseline
    # barely flared, no foot serif (the user, 2026-11-29: the r and the y
    # still off in the harness's difference).
    "r": [("moveTo", [(340, 425)]),
          ("curveTo", [(325, 450), (305, 460), (280, 460)]),
          ("curveTo", [(238, 460), (209, 437), (160, 366)]),
          ("lineTo", [(160, 458)]),
          ("lineTo", [(155, 460)]),
          ("curveTo", [(102, 438), (66, 425), (7, 406)]),
          ("lineTo", [(7, 390)]),
          ("curveTo", [(21, 393), (30, 394), (42, 394)]),
          ("curveTo", [(67, 394), (76, 378), (76, 334)]),
          ("lineTo", [(76, 40)]),
          ("lineTo", [(58, 0)]),
          ("lineTo", [(180, 0)]),
          ("lineTo", [(160, 40)]),
          ("lineTo", [(160, 315)]),
          ("curveTo", [(160, 347), (203, 397), (238, 397)]),
          ("curveTo", [(270, 397), (300, 392), (332, 378)]),
          ("closePath", [])],
    # The leg goes on straight from the right stroke and ends in a short
    # thick bar to the left, square at its end (the console's: four pixels
    # by two), no ball.
    "y": [("moveTo", [(475, 435)]),
          ("lineTo", [(475, 450)]),
          ("lineTo", [(340, 450)]),
          ("lineTo", [(340, 435)]),
          ("curveTo", [(372, 435), (388, 426), (388, 410)]),
          ("curveTo", [(388, 406), (387, 400), (384, 393)]),
          ("lineTo", [(287, 117)]),
          ("lineTo", [(172, 370)]),
          ("curveTo", [(166, 384), (162, 397), (162, 408)]),
          ("curveTo", [(162, 426), (177, 433), (220, 435)]),
          ("lineTo", [(220, 450)]),
          ("lineTo", [(14, 450)]),
          ("lineTo", [(14, 436)]),
          ("curveTo", [(40, 432), (57, 421), (65, 404)]),
          ("lineTo", [(230, 56)]),
          ("lineTo", [(187, -108)]),
          ("curveTo", [(183, -114), (175, -115), (165, -115)]),
          ("lineTo", [(55, -115)]),
          ("lineTo", [(55, -200)]),
          ("lineTo", [(150, -200)]),
          ("curveTo", [(185, -200), (205, -185), (218, -155)]),
          ("lineTo", [(273, -18)]),
          ("lineTo", [(427, 390)]),
          ("curveTo", [(440, 422), (451, 432), (475, 435)]),
          ("closePath", [])],
    # The console's structure (the user, 2026-11-29): the top and the base
    # flat to their ends, each end a short thick serif, upright on its
    # outer side (two pixels of the console's), in place of Times's long
    # thin bar and the notch where it met the stroke.
    "S": [("moveTo", [(491, 168)]),
          ("curveTo", [(491, 251), (436, 315), (304, 387)]),
          ("curveTo", [(199, 444), (157, 488), (157, 543)]),
          ("curveTo", [(157, 598), (199, 635), (261, 635)]),
          ("curveTo", [(306, 635), (348, 616), (380, 592)]),
          ("curveTo", [(398, 578), (410, 562), (418, 540)]),
          ("lineTo", [(452, 540)]),
          ("lineTo", [(447, 676)]),
          ("lineTo", [(426, 676)]),
          ("curveTo", [(405, 664), (380, 660), (350, 662)]),
          ("curveTo", [(313, 668), (277, 676), (242, 676)]),
          ("curveTo", [(203, 676), (161, 660), (129, 634)]),
          ("curveTo", [(90, 602), (71, 559), (71, 504)]),
          ("curveTo", [(71, 425), (115, 369), (227, 310)]),
          ("curveTo", [(299, 271), (351, 231), (376, 193)]),
          ("curveTo", [(385, 179), (390, 159), (390, 134)]),
          ("curveTo", [(390, 68), (340, 22), (267, 22)]),
          ("curveTo", [(205, 22), (160, 45), (133, 82)]),
          ("curveTo", [(115, 100), (103, 122), (96, 150)]),
          ("lineTo", [(62, 150)]),
          ("lineTo", [(72, -13)]),
          ("lineTo", [(94, -13)]),
          ("curveTo", [(112, 0), (140, 4), (169, 2)]),
          ("curveTo", [(207, -6), (247, -14), (287, -14)]),
          ("curveTo", [(403, -14), (491, 65), (491, 168)]),
          ("closePath", [])],
}

# Points of letters_story.json's letters put by hand, by their number there
# (they hold for that file as it is: a letter adapted or matched again has
# other points). The points once put here by hand, read off the console's
# pixels beside ours in the game, are in the file since match_word.py moved
# its letters; the ones here now came after it.
# The S's two ends cut back to the console's pixels (the user, 2026-12-07: "tem uma
# serifa que nao existe"): the top's end without the horn above the arc and its
# serif no lower than the console's fourth row, the base's end without the foot
# under the arc's line (build/typeface/harness/s_trim.py).
# The y's tail as thick through its bend as before and after it (the user,
# 2026-12-07: "podia ser mais igual na espessura quando ele tem a parte da
# dobra"): the bend's two curves about one centre, the foot no thicker than
# the tail and ending on the console's last row
# (build/typeface/harness/letter_overlay.py, y_v3.json).
AFTER = {
    "S": {8: (132, -13), 9: (105, -3), 10: (84, 7), 11: (72, 13), 38: (378, 660), 39: (409, 650),
          # Its top's end a short blunt beak, a pixel wide and two down, as the
          # console's, where it ended in a barb turned inward (the user,
          # 2026-12-07: "essa ponta do S ainda nao ta estranha?", then the
          # first of three shown large; s_v1.json: 21.9 pixels of difference
          # before, 21.0 after).
          40: (449, 624), 41: (437, 535), 42: (406, 533), 43: (402, 553), 44: (398, 573), 45: (375, 589),
          46: (309, 622)},
    "y": {5: (257, -65), 6: (202, -191), 7: (178, -223), 8: (137, -223), 9: (59, -223), 10: (60, -152),
          11: (115, -152), 12: (155, -152), 13: (183, -122), 14: (198, -63)},
    # The t above its bar: the stem's left edge goes on straight to a corner,
    # and the top is one straight line from it to the tip, where a curve
    # hollowed the corner and the top waved (the user, 2026-12-07: "a haste
    # deve ser reta verticalmente, ja na parte diagonal talvez menos
    # ondulada"; t_c.json: 15.5 pixels of difference before, 14.5 after).
    "t": {11: (43, 461), 12: (77, 462), 13: (77, 587), 14: (130, 605)},
}


def quadratic(g):
    """A letter of letters_story.json (TrueType points, on-curve flags and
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
        a.out = str(ROOT / "build/typeface/story_base.otf")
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
    what = ("The letters of Rogue Galaxy Recompiled's briefing word \"Story\": TeX Gyre Termes Regular's, "
            "the word's five letters moved toward the PlayStation 2 game's and respaced, "
            "its S, r and y redrawn after them. The original: TeX Gyre Termes, www.gust.org.pl")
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
