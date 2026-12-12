"""Rogue Letters Warning, Attack, Abilities, Hits, Miss, Damage, No Damage,
Push, Game Over, Suggestions, Status, Big Digits and Down, and the shop's
Shop, Shop Title, Buy, Sell, Sold Out, Money and Infinity: the letters of
the battle's picture words (battle_menu_fix_b_EN.img, common.img,
ga_last.img), "WARNING!!" when a
battle starts, "ATTACK!" over the field, the heading "Abilities" of the
battle's ability list, the Burning Strike's "Hits!", "Miss!" and "Damage",
"No Damage", the attack chain's "PUSH!!", the defeat's "GAME OVER", the
balloon "Suggestions", the "STATUS" over the battle menu's status balloon,
the battle's large digits (the suggestions'
counter, the damage) and the red "Down..." over a fallen member's
portrait; and of the shop's pictures (shop_menu_rc_en.pac and the main
menu's), the balloon "SHOP" over the shopkeeper, the title "Shop", the
headings "(Buy)" and "(Sell)", "Sold-out", the money's digits and the
infinity sign. No typeface has the console's letters: against the faces we
ship and commercial ones as rulers (Arial Bold and Black, Franklin Gothic,
Segoe UI Black), letter by letter, the best changes from letter to letter
(the user, 2026-12-09: "o warning principalmente é o que mais se diferente,
o atack e abilities também"). Each font is a free one, the closest, with the
word's letters moved toward the console's pixels and spaced as its word
(adapt_word.py --word), the rest as it is, only the printable ASCII kept,
renamed as the GUST Font License asks:
- WARNING!! and ATTACK!: Rogue Letters Main Menu (TeX Gyre Heros Condensed
  Bold with the main menu's heavier letters), the closest to both;
- Abilities: TeX Gyre Heros Bold;
- Hits!, Miss!, Damage, No Damage and PUSH!!: Rogue Letters Main Menu with
  the word's letters traced from a sharp drawing of the console's word
  (trace_word.py: Gemini's, which the user found closer than the letters
  moved; 2026-12-09, of the Burning Strike's words: "as fontes nao estão
  iguais, os ponto de exclamacao"), taken as they are;
- GAME OVER: TeX Gyre Heros Regular with the word's letters traced from
  Gemini's drawing of the console's thin light cores (the user,
  2026-12-10, of the Heros Regular's G: "nao tem nada a ver");
- Suggestions: TeX Gyre Heros Condensed Bold with the word's letters traced
  the same way (the user, 2026-12-10: "ok, manda"; Rogue Letters Menu's e,
  tried for the console's slanting bar, stood apart from the other letters:
  "nao parece com as outras letras");
- STATUS: TeX Gyre Heros Bold with the word's letters traced the same way
  (the user, 2026-12-10: "belezA, PODE").
- the digits: TeX Gyre Heros Bold's as they are but the 2 (MOVED), which the
  user found good beside the console's and closer than the same digits moved
  toward the console's pixels (2026-12-09: "o C parece melhor").
- Down...: Rogue Letters Main Menu with the word's letters traced from
  Gemini's drawing (closer than the font's letters: 0.18 against 0.27);
- the shop's words, each traced from Gemini's drawing of the console's
  word: SHOP, Shop, (Buy), (Sell) and the money's digits on TeX Gyre Heros
  Condensed Bold, Sold-out on Rogue Letters Main Menu (the user,
  2026-12-11, of the balloon and the digits: "ta bom"), but the S of Shop
  and (Sell) (BORROWED) and Sold-out's (REDRAWN);
- the infinity sign: drawn here (DRAWN), two rings crossing, as the
  console's.

    python -I tools/typeface/strokes/battle_font.py warning|attack|abilities|hits|miss|damage|nodamage|push|gameover|suggestions|status|bigdigits|down|shop|infinity|money|shoptitle|buy|sell|soldout [--out FILE] [--letters FILE]

Needs fontTools and skia-pathops (the infinity sign).
"""
import argparse
import json
import site
import sys
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

from fontTools import subset  # noqa: E402
from fontTools.pens.boundsPen import BoundsPen  # noqa: E402
from fontTools.pens.recordingPen import RecordingPen  # noqa: E402
from fontTools.pens.t2CharStringPen import T2CharStringPen  # noqa: E402
from fontTools.pens.transformPen import TransformPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402
import pathops  # noqa: E402

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from press_font import quadratic  # noqa: E402

ROOT = HERE.parents[2]
MENU = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersMainMenu-Regular.otf"
HEROS = ROOT / "thirdparty/fonts/tex-gyre/texgyreheros-bold.otf"
HEROSREG = ROOT / "thirdparty/fonts/tex-gyre/texgyreheros-regular.otf"
HEROSCN = ROOT / "thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf"
PRESS = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersPress-Regular.otf"
LABELS = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersLabels-Regular.otf"
MODIFIED = 3879662400  # 2026-12-09 12:00:00, seconds since 1904: the same source builds the same file
FACES = {
    "warning": (MENU, "Warning", "WARNING!!", "the battle's start \"WARNING!!\"",
                "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "attack": (MENU, "Attack", "ATTACK!", "battle word \"ATTACK!\"",
               "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "abilities": (HEROS, "Abilities", "Abilities", "battle heading \"Abilities\"", "TeX Gyre Heros Bold's"),
    "hits": (MENU, "Hits", "Hits!", "Burning Strike's \"Hits!\"",
             "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "miss": (MENU, "Miss", "Miss!", "Burning Strike's \"Miss!\"",
             "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "damage": (MENU, "Damage", "Damage", "Burning Strike's \"Damage\"",
               "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "nodamage": (MENU, "NoDamage", "NoDamage", "battle's \"No Damage\"",
                 "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "push": (MENU, "Push", "PUSH!!", "attack chain's \"PUSH!!\"",
             "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "gameover": (HEROSREG, "GameOver", "GAMEOVER", "defeat's \"GAME OVER\"", "TeX Gyre Heros Regular's"),
    "suggestions": (HEROSCN, "Suggestions", "Suggestions", "battle balloon \"Suggestions\"",
                    "TeX Gyre Heros Condensed Bold's"),
    "status": (HEROS, "Status", "STATUS", "battle menu's \"STATUS\"", "TeX Gyre Heros Bold's"),
    "bigdigits": (HEROS, "BigDigits", None, "battle's large digits", "TeX Gyre Heros Bold's"),
    "down": (MENU, "Down", "Down...", "battle's \"Down...\"",
             "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
    "shop": (HEROSCN, "Shop", "SHOP", "balloon \"SHOP\" over the shopkeeper", "TeX Gyre Heros Condensed Bold's"),
    "infinity": (HEROSCN, "Infinity", None, "shop's infinity sign", "TeX Gyre Heros Condensed Bold's"),
    "money": (HEROSCN, "Money", "0123456789", "menus' money digits", "TeX Gyre Heros Condensed Bold's"),
    "shoptitle": (HEROSCN, "ShopTitle", "Shop", "shop's title \"Shop\"", "TeX Gyre Heros Condensed Bold's"),
    "buy": (HEROSCN, "Buy", "(Buy)", "shop's heading \"(Buy)\"", "TeX Gyre Heros Condensed Bold's"),
    "sell": (HEROSCN, "Sell", "(Sell)", "shop's heading \"(Sell)\"", "TeX Gyre Heros Condensed Bold's"),
    "soldout": (MENU, "SoldOut", "Sold-out", "main menu's \"Sold-out\"",
                "Rogue Letters Main Menu's (TeX Gyre Heros Condensed Bold's)"),
}
# The letters with flat feet and tops. adapt_word.py leaves them a few units
# off level, each foot its own way (WARNING!!'s W: -12 and -4, a fifth of a
# console pixel; seen large, a tilted foot): the points near the word's
# baseline and cap line are put on them, the median of those letters'.
LEVEL = {"warning": "WARNI!", "attack": "ATK!", "abilities": "Ail"}
NEAR = 20  # units


def level(adapted, flat):
    """The flat letters' points within NEAR of the word's baseline or cap
    line put on it."""
    lows, highs = [], []
    for c in flat:
        ys = [y for _, y in adapted["letters"][c]["coords"]]
        lows += [y for y in ys if abs(y) <= 3 * NEAR]
        highs += [y for y in ys if y >= max(ys) - NEAR]
    low, high = sorted(lows)[len(lows) // 2], sorted(highs)[len(highs) // 2]
    for c in flat:
        for point in adapted["letters"][c]["coords"]:
            if abs(point[1] - low) <= NEAR:
                point[1] = low
            elif abs(point[1] - high) <= NEAR:
                point[1] = high
    return low, high


# Put right after the adaptation, by the console's pixels (its word's core,
# pieces.load_words; the points in the adapted file's units, its place and
# size): the adaptation weighs the whole word blurred, and small things
# weigh little in it (the user, 2026-12-09: "a exclamacao é diferente", "o
# buraco do A do warning é maior").
# - The exclamation marks: the console's are straight bars three pixels wide
#   and a dot as wide (WARNING!!: columns 118-120, rows 1 to 15 and 17 to 20;
#   ATTACK!: 55-57, rows 1 to 13 and 16 to 18); the typeface's narrow down
#   to the dot.
# - WARNING!!'s A: the console's hole is two pixels wide at its top (row 9)
#   and four at its foot (row 13); the typeface's was one and two.
# - Sold-out's S: a traced letter, drawn again. The console's ends are cut
#   at a slant (its lower end one pixel at row 9, two at row 10); Gemini's
#   drawing cut them level, and Rogue Letters Main Menu's S, tried after it,
#   too (the user, 2026-12-12: "parece errado ainda ... parece lembrar o S
#   do Shop"; of the options sheet: "acho que o D faz sentido"). This one is
#   (Sell)'s traced S, 24 units heavier, bent as a whole (a smooth lattice)
#   onto the console's pixels. For now: only this word has it, until the
#   shop's and the main menu's words share one font.
REDRAWN = {
    "warning": {
        "!": {"coords": [[196, 0], [78, 0], [78, 145], [196, 145], [196, 194], [78, 194], [78, 733], [196, 733]],
              "on": [1] * 8, "ends": [3, 7]},
    },
    "attack": {
        "!": {"coords": [[200, 6], [57, 6], [57, 103], [200, 103], [219, 190], [57, 190], [57, 721], [219, 721]],
              "on": [1] * 8, "ends": [3, 7]},
    },
    "soldout": {
        "S": {"coords": [[181, -8], [231, -7], [274, 2], [304, 34], [333, 67], [347, 118], [360, 169], [357, 232],
                         [352, 306], [325, 358], [311, 380], [304, 389], [292, 402], [278, 414], [267, 422],
                         [238, 441], [212, 458], [197, 470], [185, 478], [179, 485], [174, 491], [169, 497],
                         [165, 507], [163, 515], [161, 536], [164, 565], [169, 579], [177, 585], [187, 592],
                         [202, 591], [233, 589], [254, 545], [273, 514], [282, 514], [290, 513], [297, 520],
                         [304, 527], [310, 533], [320, 546], [330, 558], [336, 568], [346, 581], [346, 593],
                         [346, 605], [337, 622], [329, 639], [323, 649], [315, 664], [306, 675], [280, 707],
                         [247, 721], [214, 735], [180, 732], [145, 729], [118, 706], [50, 650], [48, 525], [48, 481],
                         [55, 448], [63, 410], [80, 379], [91, 358], [101, 346], [113, 332], [130, 318], [146, 305],
                         [172, 288], [200, 269], [215, 257], [227, 247], [233, 238], [238, 230], [241, 217],
                         [244, 207], [244, 190], [243, 173], [241, 166], [235, 147], [224, 139], [212, 131],
                         [192, 132], [171, 133], [159, 145], [144, 158], [127, 196], [103, 236], [38, 165],
                         [31, 148], [39, 123], [46, 104], [55, 88], [77, 48], [106, 26], [133, 4]],
              "on": [1, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0, 1, 0, 1,
                     1, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0,
                     1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0, 1, 0, 1, 0],
              "ends": [93]},
    },
}
# - WARNING!!'s R (the user, 2026-12-09: "o buraco/barriga do R do warning
#   é diferente"): the console's hole is columns 43 to 47 and rows 5 to 10,
#   its top right corner cut and its foot rising to the right (row 10:
#   columns 43 to 45 and a third of 46); the typeface's was a third of a
#   pixel smaller each side and round. Its bowl's top right corner is cut
#   at a slant (rows 1 to 4 end at columns 47, 49, 50 and 50), the
#   typeface's round and fuller; its foot meets the leg in a line.
# - ATTACK!'s T: the console's two T's have bars eight pixels wide, four
#   either side of the stem, with a dark column between them (columns 9 to
#   16, 18 to 26); the adapted T, one shape for both, was 8.4 wide and the
#   two bars ran into one (the user, 2026-12-09: "os dos T se juntando").
# - STATUS's T and A: Gemini's drawing stood them on a line of their own,
#   80 to 87 units above the S's and U's feet, so in the game their feet
#   ended half a pixel above the others' (the user, 2026-12-10: "olha como
#   o TAT não chega até a base das outras letras"); the console's four end
#   on one row. Their feet brought down to the baseline: the T's straight
#   down, each of the A's slid along its leg (the outer edge's slant, the
#   inner corner along the inner edge's), the bar where it was.
# Points of a letter put elsewhere, by their number in the adapted file (or
# the traced one).
AFTER = {
    "status": {"T": {0: (248, 9), 17: (395, 11), 18: (391, 6), 19: (349, 1), 20: (296, 0), 21: (252, 5)},
               "A": {0: (-29, 0), 1: (-33, 4), 2: (-33, 18), 3: (-20, 55), 4: (-5, 94), 11: (704, 148),
                     12: (723, 100), 13: (744, 45), 14: (752, 18), 15: (751, 9), 16: (748, 6), 17: (745, 3),
                     18: (711, 0), 19: (664, 0), 20: (616, 2), 21: (583, 5), 22: (578, 8), 33: (133, 0)}},
    "attack": {"T": {0: (476, 599), 5: (21, 599), 6: (21, 721), 7: (476, 721)}},
    "warning": {"A": {8: (315, 442), 9: (253, 442), 10: (217, 294), 11: (354, 294)},
                "R": {4: (282, 733), 5: (341, 733), 6: (482, 642), 7: (506, 535), 8: (508, 430), 9: (455, 340),
                      14: (351, 490), 15: (351, 520), 16: (310, 590), 17: (262, 590), 18: (153, 590), 19: (153, 368),
                      20: (239, 368), 21: (330, 400), 22: (351, 440)}},
}
# Letters drawn as one of our faces of the same family draws them (TeX Gyre
# Heros, the same licence), set in the adapted letter's box. Abilities' e:
# the console's looks like the briefing's "Press" e, which Rogue Letters
# Press moved to that word's pixels (the user, 2026-12-09: "o original
# parece o e que já usamos em outros lugares", then "o que vi no Press";
# Rogue Letters Main Menu's, tried first, was not it). And the S of the
# shop's Shop and (Sell), Rogue Letters Labels': Gemini's drawings cut its
# ends at a slant; the console's are near upright (the user, 2026-12-12, of
# Shop beside the shop's other words: "o S é diferente"; of the options
# sheet: "concordo com o B").
BORROWED = {"abilities": {"e": PRESS}, "shoptitle": {"S": LABELS}, "sell": {"S": LABELS}}

# A face whose letters are its source's, not adapted, with some of their
# points put elsewhere: numbered in drawing order, each contour's closing
# point its first. The big digits' 2 (the user, 2026-12-09: "ele é mais
# grosso, e a curva é um pouco diferente"; earlier "o C parece bom para o
# 5, mas para o 2 é diferente"), by the console's orange in a capture at 4x
# (its shaded rows counted): the bowl's sides are four pixels wide
# (columns 5 to 8 and 18 to 21), the typeface's over five; the top four
# rows deep (rows 2 to 5), the typeface's three and a half; the stroke down
# runs nearly flat across rows 12 to 16, then straight down four pixels
# wide (columns 3 to 6) into the foot, where the typeface's runs slanted
# from the bowl to the foot's corner. The foot is the typeface's.
MOVED = {
    "bigdigits": {"2": {0: (502, 512), 1: (502, 701), 2: (453, 726), 3: (270, 726), 4: (61, 726), 5: (58, 679),
                        6: (58, 490), 7: (58, 484), 8: (58, 476), 9: (58, 466), 10: (186, 466), 11: (186, 484),
                        12: (186, 562), 13: (209, 586), 14: (277, 586), 15: (352, 586), 16: (379, 553),
                        17: (379, 487), 18: (379, 446), 19: (343, 400), 20: (186, 352), 21: (46, 311), 22: (52, 207),
                        23: (52, 0), 26: (178, 125), 27: (178, 194), 28: (232, 230), 29: (382, 273), 30: (467, 292),
                        31: (508, 396)}},
}


def rings(width, height, overlap, stroke, side=40):
    """Two elliptic rings side by side, `overlap` units into each other (their
    bands crossing in the middle), each `stroke` thick, on the baseline:
    their outline as pen commands, and the advance."""
    k = 0.5522847498  # a quarter ellipse as one cubic

    def ellipse(cx, cy, rx, ry):
        path = pathops.Path()
        pen = path.getPen()
        pen.moveTo((cx + rx, cy))
        pen.curveTo((cx + rx, cy + k * ry), (cx + k * rx, cy + ry), (cx, cy + ry))
        pen.curveTo((cx - k * rx, cy + ry), (cx - rx, cy + k * ry), (cx - rx, cy))
        pen.curveTo((cx - rx, cy - k * ry), (cx - k * rx, cy - ry), (cx, cy - ry))
        pen.curveTo((cx + k * rx, cy - ry), (cx + rx, cy - k * ry), (cx + rx, cy))
        pen.closePath()
        return path

    across = (width + overlap) / 2
    out = None
    for left in (side, side + width - across):
        cx, cy, rx, ry = left + across / 2, height / 2, across / 2, height / 2
        ring = pathops.op(ellipse(cx, cy, rx, ry), ellipse(cx, cy, rx - stroke, ry - stroke),
                          pathops.PathOp.DIFFERENCE)
        out = ring if out is None else pathops.op(out, ring, pathops.PathOp.UNION)
    rec = RecordingPen()
    out.draw(rec)
    return rec.value, int(round(width + 2 * side))


# Signs drawn here, not a typeface's nor traced. The shop's infinity sign
# (the stock of what never runs out, beside the main menu's Sold-out): on
# the console two round rings crossing in the middle, 24 pixels by 14 with
# their dark edge, the bands two to three pixels; a typeface's infinity sign
# is a figure eight lying down, flatter, its holes drops (the user,
# 2026-12-10, of two O's: "é só duas bolas, ta errado"; of the options
# sheet: "o mais perto seria o f ou o b", f these rings).
DRAWN = {"infinity": {"\u221e": rings(1200, 700, 75, 125)}}


def moved(glyph, points):
    """The glyph's drawing with the points MOVED names put there."""
    rec = RecordingPen()
    glyph.draw(rec)
    out, n = [], 0
    for i, (op, args) in enumerate(rec.value):
        if op == "moveTo":
            first, first_n = args[0], n
        new = []
        for k, p in enumerate(args):
            closing = (op != "moveTo" and k == len(args) - 1 and p == first
                       and i + 1 < len(rec.value) and rec.value[i + 1][0] in ("closePath", "endPath"))
            new.append(tuple(points.get(first_n if closing else n, p)))
            if not closing:
                n += 1
        out.append((op, tuple(new)))
    return out


def put_right(face, adapted):
    """REDRAWN and AFTER on the word's letters."""
    for c, g in REDRAWN.get(face, {}).items():
        adapted["letters"][c] = {"coords": [list(p) for p in g["coords"]], "on": list(g["on"]),
                                 "ends": list(g["ends"])}
    for c, points in AFTER.get(face, {}).items():
        for n, p in points.items():
            adapted["letters"][c]["coords"][n] = list(p)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("face", choices=sorted(FACES))
    ap.add_argument("--out")
    ap.add_argument("--letters", help="adapt_word.py's letters; by default letters_FACE.json beside this script")
    a = ap.parse_args()
    source, name, word, what_word, what_source = FACES[a.face]
    family, ps_name = f"Rogue Letters {name}", f"RogueLetters{name}-Regular"
    out = Path(a.out or ROOT / f"thirdparty/fonts/rogue-letters/{ps_name}.otf")
    adapted = None
    if word:
        letters_file = Path(a.letters or HERE / f"letters_{a.face}.json")
        adapted = json.loads(letters_file.read_text(encoding="utf-8"))
        if adapted["word"] != word:
            raise SystemExit(f"{letters_file}: the letters of {adapted['word']!r}, not of {word!r}")
        # Letters traced from a drawing (trace_word.py: "source" names it)
        # are the drawing's: not levelled.
        if "source" not in adapted and a.face in LEVEL:
            print("level: baseline %d, cap line %d" % level(adapted, LEVEL[a.face]))
        put_right(a.face, adapted)
    font = TTFont(str(source), recalcTimestamp=False)
    # adapt_word.py names the letters by character.
    names = font.getBestCmap()
    # The word's letters as adapt_word.py moved them toward the console's
    # pixels (TrueType curves: qCurveTo), and each one's advance the
    # distance it found to the next letter (a letter twice in the word: its
    # last; the table puts each letter on the console's, pieces.py's set=,
    # so the advances space only other text in the font).
    letters = {names[ord(c)]: quadratic(g) for c, g in adapted["letters"].items()} if adapted else {}
    borrowed = {}
    for c, other in BORROWED.get(a.face, {}).items():
        # Its ink box the adapted letter's; a traced letter's, its outline's
        # (its curves' control points stand outside it).
        donor = TTFont(str(other))
        dglyphs = donor.getGlyphSet()
        dname = donor.getBestCmap()[ord(c)]
        box = BoundsPen(dglyphs)
        dglyphs[dname].draw(box)
        dx0, dy0, dx1, dy1 = box.bounds
        xs = [x for x, _ in adapted["letters"][c]["coords"]]
        ys = [y for _, y in adapted["letters"][c]["coords"]]
        if "source" in adapted:
            own = BoundsPen(None)
            for op, points in letters[names[ord(c)]]:
                getattr(own, op)(*points)
            xs, ys = own.bounds[::2], own.bounds[1::2]
        sx, sy = (max(xs) - min(xs)) / (dx1 - dx0), (max(ys) - min(ys)) / (dy1 - dy0)
        borrowed[names[ord(c)]] = (dglyphs[dname], (sx, 0, 0, sy, min(xs) - dx0 * sx, min(ys) - dy0 * sy))
        print(f"{c}: {Path(other).stem}'s, {sx:.3f} across, {sy:.3f} down")
    widths = {}
    if adapted:
        pens = adapted["pens"]
        widths = {names[ord(c)]: int(round((pens[i + 1] - pens[i]) / adapted["em"][0] * adapted["units"]))
                  for i, c in enumerate(word[:-1])}
    options = subset.Options()
    options.layout_features = []
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 10, 13, 14, 16, 17]
    options.notdef_outline = True
    sub = subset.Subsetter(options)
    sub.populate(unicodes=[*range(0x20, 0x7F), *(ord(c) for c in DRAWN.get(a.face, {}))])
    sub.subset(font)
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    glyphs = font.getGlyphSet()
    for c, points in MOVED.get(a.face, {}).items():
        letters[names[ord(c)]] = moved(glyphs[names[ord(c)]], points)
    for c, (commands, width) in DRAWN.get(a.face, {}).items():
        letters[names[ord(c)]] = commands
        widths[names[ord(c)]] = width
    for glyph, commands in letters.items():
        # A charstring holds its width less the font's nominal one.
        pen = T2CharStringPen(widths.get(glyph, glyphs[glyph].width) - top.Private.nominalWidthX, glyphs)
        if glyph in borrowed:
            drawing, transform = borrowed[glyph]
            drawing.draw(TransformPen(pen, transform))
        else:
            for op, points in commands:
                getattr(pen, op)(*points)
        old = top.CharStrings[glyph]
        top.CharStrings[glyph] = pen.getCharString(private=old.private, globalSubrs=old.globalSubrs)
    for glyph, width in widths.items():
        font["hmtx"][glyph] = (width, font["hmtx"][glyph][1])
    cff.fontNames = [ps_name]
    top.FullName, top.FamilyName = family, family
    how = ("the word's letters traced from a drawing of the PlayStation 2 game's" if adapted and "source" in adapted
           else "the word's letters moved toward the PlayStation 2 game's and respaced" if adapted else
           "its infinity sign redrawn as two rings crossing, as the PlayStation 2 game's" if a.face in DRAWN else
           f"its {' and '.join(MOVED[a.face])} moved toward the PlayStation 2 game's")
    what = (f"The letters of Rogue Galaxy Recompiled's {what_word}: {what_source}, {how}. "
            "The original: TeX Gyre Heros, www.gust.org.pl")
    text = {1: family, 2: "Regular", 3: ps_name, 4: family, 6: ps_name, 16: family, 17: "Regular"}
    changed = " Changed (c) 2026, the Rogue Galaxy Recompiled contributors."
    for record in font["name"].names:
        if record.nameID == 0 and changed.strip() not in record.toUnicode():
            # What the licence asks of a changed font: said in the font too.
            record.string = record.toUnicode() + changed
        elif record.nameID in text:
            record.string = text[record.nameID]
    for platform in sorted({(r.platformID, r.platEncID, r.langID) for r in font["name"].names}):
        font["name"].setName(what, 10, *platform)
    font["head"].modified = MODIFIED
    out.parent.mkdir(parents=True, exist_ok=True)
    font.save(str(out))
    print(out)


if __name__ == "__main__":
    main()
