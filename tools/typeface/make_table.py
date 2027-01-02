"""Writes src/typeface_table.inc, what src/typeface_letters.cpp draws the
game's Latin letters from a typeface with: per game font the typeface's
size, baseline and stroke growth that bring it closest to the console's
glyphs, and per character the glyph drawn (the default one, one of the
typeface's alternates, or a curly quote) with its place. The same for the
menus' digits (pieces.py), with the hashes the game knows each one by.

usage (from the repository's root, with the disc extracted; the whole
command the table is made with, each game font and words face with its
typeface, is in tools/typeface/README.md):
  python -I tools/typeface/make_table.py GAME_FONT=TYPEFACE_FILE[+alt] ... \\
      words_menu=FILE[+alt] words=FILE[+alt] words_FACE=FILE ...
  [--disc disc] [--out src/typeface_table.inc] [--work build/typeface]

`words=` fits each word of the menus' pictures (pieces.WORDS) whole, with
the menu font's glyph choices when `menu=` comes before it (or those of
`words_menu=`, the menu font fitted with the words' typeface, where `menu=`
is another than theirs). A word whose
style names a face (`face=factory`) is drawn with the typeface given as
`words_FACE=` (`words_factory=`), its letters at the size they were
drawn at (strokes/profiles.py's design_em) and each where the console's is.

`+alt` (not on a words face) lets each character take one of the
typeface's alternates where it is closer to the console's. Needs Pillow and
fontTools (pip install pillow fonttools). The console glyphs are read from
the disc into memory; only numbers, hashes and glyph indices are written.
"""
import argparse
import io
import json
import site
import sys
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.append(str(Path(__file__).resolve().parent / "strokes"))  # profiles: a face's design size

from fontTools.ttLib import TTFont  # noqa: E402
from PIL import Image, ImageChops, ImageFilter, ImageStat  # noqa: E402

import alternates  # noqa: E402
import fit  # noqa: E402
import pages  # noqa: E402
import pieces  # noqa: E402
import profiles  # noqa: E402

# The error per glyph: L1 after a small blur, which forgives a fraction of a
# pixel of place and anti-aliasing, so the shape counts more.
BLUR = ImageFilter.GaussianBlur(0.6)
# A glyph's horizontal place, in cell pixels from the console glyph's ink centre.
SHIFTS = [s / 8 for s in range(-6, 7)]
# A sign's vertical place, in cell pixels below the baseline: the typeface's
# colon, asterisk or underscore sit elsewhere than the console's.
LIFTS = [d / 4 for d in range(-28, 29)]
# Of the message font (Rogue Letters) alone, two exceptions in placing (2026-12-25):
# the ordinals, letters to Python, stand off the baseline as signs do, so they are
# lifted as signs are; and the en dash is placed at the width it is drawn at
# (EXTRA_WIDE), since at the fit's its error is level from side to side and the
# least of it stood 3/8 of a console pixel off in the smaller European font.
MESSAGE_FONT = "RogueLetters-Regular.ttf"
LIFTED = "\u00aa\u00ba"
PLACED_WIDE = "\u2013"
# The console's apostrophe and quotes are curly: the typeface's curly ones
# are candidates too.
CURLY = {"'": [0x2019], '"': [0x201D], "`": [0x2018]}
# Rogue Letters' ’ and ” traced from the European page's slanted quotes
# (strokes/traced_glyphs.py gives them glyphs of their own): candidates on
# the European pages only. On the US pages, weighed at every height, the ”
# beat the strokes' quote in the dialogue (0.18 against 0.51, lowered 1.5
# pixels) but not in the system messages, so the two would differ
# (2026-12-19); the US pages' own quotes are still to be traced.
EUROPEAN_ONLY = ("uni2019", "uni201D")
# The menus' own fonts: whole fonts, though read from pictures as the digits' sets are.
MENU_FONTS = ("menu", "menu_eur")
# The console's times sign is a large x: the typeface's x, raised, is a
# candidate for it (Andika's times sign is half the console's height).
STAND_INS = {"×": [ord("x")]}
# Alternates that are another kind of glyph, not another drawing of the same
# character: small capitals, superiors and inferiors, fractions, ordinals,
# full-width forms, a letter with a mark.
NOT_A_DRAWING = ("uniFF", ".sc", "smcp", "c2sc", ".sups", "sinf", ".subs", "numr", "dnom", "ordn",
                 "superior", "inferior", ".sinf", ".supr", "0301", "0300", "0308")
# Drawings a word's letter never takes: the tailed i (it read as a j upside
# down in Allies; the pictures' i is straight, and no font took it).
NOT_FOR_WORDS = (".TailI",)
# Steps of growth over a font's fit, picked by eye against the console (a
# step is about a tenth of a cell pixel a side, so one or two do not show).
# The message fonts are drawn bolder than they fit at 1x: enlarged, the
# console's glyph shows its soft edge texels as whole blocks and reads
# fuller; +2 matched it in the dialogue (2026-11-23, and again for Rogue
# Letters on 2026-12-01: thinner, the dialogue read lighter than the
# console's). Rogue Letters' system font is drawn 2 steps thinner than it
# fits: fuller than the console's in the Settings, its hyphen touching the
# next letter (the user, 2026-12-01).
EXTRA_GROW = {"normal": 2, "normal_eur": 2}
# Rogue Letters Digits' sets, each drawn bolder or thinner than it fits
# (DIGITS_GROW, steps) and taller (DIGITS_TALL, the em down; across, the
# renderer draws every digit as wide as the console's less the letters'
# gap, its strokes kept). The weights picked from the game's screens beside
# the console's, each set at its own (the user, "por conjunto",
# 2026-12-21), and again with the digits draw_digits.py draws, whose
# strokes are thinner than the traced ones' before them: a step under the
# fuller of two sheets, the files' the fuller ("agora sim", 2026-12-22).
# For this font alone: another given for these sets gets its fit.
DIGITS = "RogueLettersDigits-Regular.ttf"
DIGITS_GROW = {"clock": -1, "level": -2, "status": 0, "statussmall": 0, "battle": -2, "battlesmall": -1,
               "file": 0, "insectstatus": 0, "result": -2, "resultgold": -2}
DIGITS_TALL = {"clock": 1.06, "level": 1.03, "status": 1.03, "statussmall": 1.03, "insectstatus": 1.03}
# How much wider than the letters' gap leaves them these sets' digits are
# drawn (TypefaceFont::widen, tenths of a console pixel): at that gap they
# stood apart, narrower than the console's (the members' EXP: 6.75 console
# pixels and gaps of 2.25, against 8 and 1). The files' and the Insectron's
# a pixel wider than the console's ink, from an options sheet ("isso aqui
# ficou bom", the user, 2026-12-22); the others half a pixel wider: at a
# pixel the Battle Recorder's and the battle's nearly touched.
DIGITS_WIDEN = {"clock": 10, "level": 10, "status": 10, "statussmall": 10, "battle": 10, "battlesmall": 10,
                "result": 10, "resultgold": 10, "file": 15, "insectstatus": 15}
# The insect's sheet (the Insectron's picture, the insect box's, the capture's)
# draws the Vs. menu panel's digits, cell for cell: the same weight.
for _same in ("insectsheet", "insectbox", "insectcapture"):
    DIGITS_GROW[_same] = DIGITS_GROW["insectstatus"]
    for _table in (DIGITS_TALL, DIGITS_WIDEN):
        if "insectstatus" in _table:
            _table[_same] = _table["insectstatus"]
# The tunings below were picked for Rogue Letters and hold for its file
# alone: another typeface given for the same game font gets its plain fit.
# (Rogue Letters Menu is Rogue Letters, wider strokes and four letters of its own;
# Rogue Letters Names is here for its fit alone, HELD.)
ROGUE = ("RogueLetters-Regular.ttf", "RogueLettersMenu-Regular.ttf", "RogueLettersNames-Regular.ttf")
# (The European fonts, Rogue Letters with its accents, take their US font's tunings.)
ROGUE_GROW = {"system": -2, "system_eur": -2}
# The steps a bold draw adds (the game draws its menus' lists past 0x80
# alpha; src/typeface_letters.cpp's kBolderSteps, 1) where a font takes
# another: Rogue Letters' message font, made wider (EXTRA_WIDE), read fuller
# than the console's in the Ranking at the dialogue's weight; a step under
# it is the middle the user took there (2026-12-01).
BOLDER = {"normal": -1, "normal_eur": -1}
# The steps the glyph of an all-black border takes off (TypefaceFont::
# overBlack in src/typeface_letters.cpp): the message fonts' +2 is the
# dialogue's, whose border has grey copies beside the glyph; over a black
# border (the story text at a new game) the console's glyph has its plain
# weight, and ours with the +2 had 36% more ink than it (2026-12-06).
OVER_BLACK = {"normal": -2, "normal_eur": -2}
# A font drawn wider than it fits: Rogue Letters' letters are narrower than
# the console's, and the game puts each on the console glyph's ink centre, so
# gaps opened inside the words (the user, 2026-11-30: the Ranking's names,
# the items' descriptions). The em across times this; picked by eye against
# the console (the console's letters measure 5-18% wider in the message
# font, about 20% in the system font).
EXTRA_WIDE = {"normal": 1.08, "system": 1.18, "normal_eur": 1.08, "system_eur": 1.18}
# A font's fit held: the em across and down, the baseline and the growth as
# given, its glyphs placed with them. Rogue Letters' menu font is the message
# font's letters narrowed (strokes/menu_letters.py): the em, the growth and
# those letters' extra width searched together over the console's cells, and
# taken by the user in the game (2026-12-26). The European set's letters are
# lower, as the European pages' are: the same width by the ratio of the two
# sets' free fits (12.857/12.791), the height searched (0.192 a glyph,
# against 0.204 for the strokes' letters).
# The message and system fonts, both sets, keep the fit their letters were
# judged with (2026-12-23): fitted again after the digits, the quotes, the
# comma and the period were redrawn, the European message font came out 2.5%
# wider and a step thinner, every letter with it. The em across is before
# EXTRA_WIDE, the growth before EXTRA_GROW and ROGUE_GROW.
# The names' fonts, both sets, keep the fit of Gemini's drawings (2026-12-26):
# fitted again after the e alone was drawn again, every letter came out
# another size.
HELD = {"menu": (12.6, 19.25, 17.0, 1), "menu_eur": (12.664, 18.2, 17.0, 1),
        "normal": (18.246481, 21.5760, 17.75, 0), "system": (13.136356, 19.3462, 16.0, 1),
        "normal_eur": (17.968981, 19.8736, 17.625, 0), "system_eur": (13.140678, 17.9742, 16.0, 1),
        "name": (15.420966, 16.752402, 13.375, 0), "name_eur": (14.838405, 16.724071, 17.0, 1)}
# A set of pieces held at the fit of the typeface its font was made from,
# with the lean (cell pixels across per pixel up): (the font's file, em
# across, em down, baseline, growth, lean). The battle's large digits are
# TeX Gyre Heros Bold's but the 2, redrawn after the console's (the user
# took Heros Bold's, 2026-12-09: "o C parece melhor"); fitted again with
# the new 2, the em across grew 0.7% and four digits moved an eighth to a
# quarter of a pixel.
HELD_SETS = {"battlebig": ("RogueLettersBigDigits-Regular.otf", 38.2481, 31.7830, 24.875, -1, 0.1925)}
# Rogue Letters Digits' sets, held at the fit the user judged their weights
# and heights with (DIGITS_GROW, DIGITS_TALL; the em down before DIGITS_TALL,
# the growth before DIGITS_GROW): fitted again after the 3, 5 and 8 were drawn
# again (2026-12-22), the members' small digits came out 4.6% taller and a
# step thinner, and the others' em across moved by up to 2.2%.
for _set, _held in {
        "clock": (8.9227, 14.607925, 13.0, 0, 0.0), "status": (9.3686, 15.135049, 13.25, -1, 0.0),
        "statussmall": (6.4599, 10.429417, 10.0, 1, 0.0), "level": (9.2606, 14.890680, 12.75, 0, 0.0),
        "file": (11.4592, 20.0, 17.0, 0, 0.0), "insectstatus": (9.3686, 15.0598, 13.25, -1, 0.0),
        "insectsheet": (9.3686, 15.0598, 13.25, -1, 0.0), "insectbox": (9.3686, 15.0598, 13.25, -1, 0.0),
        "insectcapture": (9.3686, 15.0598, 13.25, -1, 0.0),
        "battle": (9.3057, 16.4528, 12.75, 1, 0.1244), "battlesmall": (6.5964, 12.2181, 10.75, 1, 0.1404),
        "result": (10.1428, 16.4553, 14.75, 1, 0.1479), "resultgold": (9.6136, 15.9208, 15.0, 0, 0.1208)}.items():
    HELD_SETS[_set] = (DIGITS, *_held)
# The registered marks (registered_font.py): their rings on the console's, a
# step thicker and 1.2 pixels wider than the gap leaves them, picked by the
# user from the game's screen (2027-01-02).
REGISTERED = "RogueLettersRegistered-Regular.ttf"
REGISTERED_WIDEN = 12
HELD_SETS["registered"] = (REGISTERED, 17.5248, 20.4784, 15.85, 1, 0.0)
HELD_SETS["registeredbig"] = (REGISTERED, 20.4456, 23.4039, 18.83, 1, 0.0)


def blurred_error(img, o) -> float:
    return ImageStat.Stat(ImageChops.difference(img.filter(BLUR), o.blur)).sum[0] / o.blur_sum


def choose_variants(inst, target, p, table, chars, tags):
    """Per character, the default glyph or an alternate, whichever is closer
    to the console's with the fit (an alternate must win by 0.005).
    Returns {char: the string drawn}."""
    size = int(round(target.cap * fit.R * 1.4))
    font = fit.open_font(inst, size)
    probe = fit.render_glyph(font, fit.MISSING_PROBE, 4, None)
    notdef = probe.img.crop(probe.ink).tobytes() if not probe.missing else None
    chosen = {}
    # A picture's row may hold a small capital (the clock's row's P, after
    # the Battle Recorder's points, its top a pixel or more below the 0's):
    # the typeface's small capitals are candidates for such a letter, and
    # only for it (the menus' narrow W took the small w).
    small_caps = tuple(k for k in NOT_A_DRAWING if k not in (".sc", "smcp", "c2sc"))
    top = target.by_char[target.ref].ink[1]
    for c in chars:
        o = target.by_char[c]
        excluded = (small_caps if target.quant is fit.SMOOTH and c.isupper() and o.ink[1] >= top + 1
                    else NOT_A_DRAWING)
        options = [(c, None)] + [(chr(cp), f"{glyph} ({tag})") for cp, glyph, tag in table.get(c, [])
                                 if not any(k in glyph for k in excluded)]
        if len(options) == 1:
            continue
        o = target.by_char[c]
        oc = (o.ink[0] + o.ink[2] + 1) / 2
        best = None
        # A sign's candidates are weighed each at its best height, as the
        # sign is then placed (table_for): the x standing in for the times
        # sign sits raised. Weighed on the line only, the European system
        # page's apostrophe took the curly glyph, then placed at an error of
        # 0.44 where the default one places at 0.21 (2026-12-19). A picture
        # row's signs (fit.SMOOTH) are centred there instead, and letters
        # and digits stay on the line: theirs are weighed on it.
        sign = not c.isalnum() and target.quant is not fit.SMOOTH
        lifts = LIFTS if c in pages.SYMBOLS.values() or sign else [0.0]
        for drawn, name in options:
            g = fit.grown(fit.render_glyph(font, drawn, 4 * fit.R, notdef), p.grow)
            if g.missing:
                continue
            for lift in lifts:
                q = fit.Params(p.sigma, p.k, p.bl + lift, p.grow, p.slant)
                for s in (-0.5, -0.25, 0, 0.25, 0.5):
                    e = blurred_error(fit.cell_image(g, q, target.cw, target.ch, oc + s, target.quant), o)
                    if best is None or e < best[0] - 0.005:
                        best = (e, drawn, name)
        if best and best[2]:
            chosen[c] = best[1]
            tags.append(f"{c}={best[2]}")
    return chosen


def table_for(font, spec, glyphs, work: Path, target=None, placed=""):
    """A font's (or a set of pieces') fit and rows. `placed`: its signs that
    are only placed, without weighing in the fit (a set's added signs).
    Rogue Letters' own tunings (HELD, EXTRA_WIDE, ROGUE_GROW, BOLDER) and
    its digits' (DIGITS_GROW, DIGITS_TALL) are applied here, so its glyphs
    are placed as they are drawn."""
    use_alt = spec.endswith("+alt")
    path = Path(spec[:-4] if use_alt else spec)
    target = target or fit.Target(font, glyphs)
    cw, ch = target.cw, target.ch
    for o in target.glyphs:
        o.blur = o.cell.filter(BLUR)
        o.blur_sum = ImageStat.Stat(o.blur).sum[0]
    chars = sorted(target.by_char)
    inst = fit.Instance(str(path))
    # The font is fitted on its ASCII characters; the game's symbols (times,
    # plus-minus...) and a European font's accents and marks are only placed,
    # so the letters stay as they were without them. A set of symbols alone
    # (the registered mark) is fitted on them.
    fitted = [c for c in chars if c.isascii() and c not in placed] or [c for c in chars if c not in placed]
    _, p = fit.fit(inst, target, fitted)
    if p is None:
        raise SystemExit(f"{path} has no H")
    size = int(round(target.cap * fit.R * 1.4))
    rogue = path.name in ROGUE
    if p.grow in fit.GROW_LIMITS and target.grow is None:
        print(f"{font}: the fit ends at the growth's limit ({p.grow}): its weight may want more than the limit gives")
    if rogue and font in HELD:
        em_x, em_y, baseline, grow = HELD[font]
        p = fit.Params(em_y * fit.R / size, em_x / em_y, baseline, grow, p.slant)
    held = HELD_SETS.get(font)
    if held and held[0] == path.name:
        em_x, em_y, baseline, grow, lean = held[1:]
        p = fit.Params(em_y * fit.R / size, em_x / em_y, baseline, grow, lean * em_y / em_x)
    # The fit's own scale across: the stroke growth's step and the lean keep it.
    fit_k = p.k
    tt = TTFont(str(path))
    cmap = tt.getBestCmap()
    table, render_inst = {}, inst
    if use_alt:
        copy = work / f"{path.stem}-alternates{path.suffix}"
        table = alternates.drawable_copy(path, copy)
        if table:
            render_inst = fit.Instance(str(copy))
    for tag, extra in (("curly", CURLY), ("stand-in", STAND_INS)):
        for c, cps in extra.items():
            for cp in cps:
                if cp in cmap and c in chars and (font in pages.EUR_FONTS or cmap[cp] not in EUROPEAN_ONLY):
                    table = {**table, c: list(table.get(c, [])) + [[cp, cmap[cp], tag]]}
    names = {chr(cp): glyph for alts in table.values() for cp, glyph, _ in alts}
    tags = []
    chosen = choose_variants(render_inst, target, p, table, chars, tags)
    hr = fit.render_set(render_inst, target, chars, chosen)
    rows = []
    for c in chars:
        o = target.by_char[c]
        g = fit.grown(hr[c], p.grow)
        glyph = names[chosen[c]] if c in chosen else cmap.get(ord(c))
        if g.missing or glyph is None:
            # The game keeps its own glyph for it: said, so a font given in
            # another's place does not lose a character unseen.
            print(f"{font}: {path.name} has no {c!r} (U+{ord(c):04X}): left as the game draws it")
            continue
        oc = (o.ink[0] + o.ink[2] + 1) / 2
        best = None
        ours = path.name == MESSAGE_FONT
        lifts = [0.0] if c.isalnum() and not (ours and c in LIFTED) else LIFTS
        k = p.k * EXTRA_WIDE.get(font, 1.0) if ours and c in PLACED_WIDE else p.k
        gap = 0.0
        if not c.isalnum() and target.quant is fit.SMOOTH and font not in MENU_FONTS:
            # A sign among a picture's digits (the clock's colon) sits centred
            # on the console's: its dots, a pixel each and farther apart than
            # the typeface's, match nowhere, and the least error would push
            # the sign out of the cell. A colon's dots are moved apart to the
            # console's height (the gap the game's code opens between them).
            # (Not the menus' fonts, pictures too: their signs are drawn after
            # the console's, so the least error places them; by whole rows the
            # "?" sat a pixel low and the colon opened, 2026-12-26.)
            drawn = fit.cell_image(g, p, cw, ch, oc, target.quant).point(lambda v: 255 if v >= 64 else 0).getbbox()
            if drawn:
                lifts = [round(((o.ink[1] + o.ink[3]) - (drawn[1] + drawn[3] - 1)) / 2 * 4) / 4]
                if c in ":;":
                    gap = max(0.0, round(((o.ink[3] - o.ink[1] + 1) - (drawn[3] - drawn[1])) * 4) / 4)
        for lift in lifts:
            q = fit.Params(p.sigma, k, p.bl + lift, p.grow, p.slant)
            for s in SHIFTS:
                e = blurred_error(fit.cell_image(g, q, cw, ch, oc + s, target.quant), o)
                if best is None or e < best[0]:
                    best = (e, s, lift)
        rows.append((c, tt.getGlyphID(glyph), glyph, best[1], best[2], best[0], gap))
    if rogue and font in EXTRA_WIDE:
        # Wider than it fits, after its glyphs are placed. Placed at the
        # drawn width instead (each glyph's least error there), the gaps of
        # the Settings' words came out less even than the console's (Messages:
        # 0.75 to 2.25 console pixels against 1.25 to 1.75 this way, the
        # console's 2 to 3; the user saw the e stand off the m, 2026-12-01).
        p = fit.Params(p.sigma, p.k * EXTRA_WIDE[font], p.bl, p.grow, p.slant)
    em_y = size * p.sigma / fit.R
    digits = path.name == DIGITS
    return {"font": font, "spec": spec, "cw": cw, "ch": ch, "file": path.name, "em_x": em_y * p.k,
            "em_y": em_y * (DIGITS_TALL.get(font, 1.0) if digits else 1.0), "baseline": p.bl,
            "grow": p.grow + EXTRA_GROW.get(font, 0) + (ROGUE_GROW.get(font, 0) if rogue else 0)
                    + (DIGITS_GROW.get(font, 0) if digits else 0),
            # The steps a bold draw adds, where not the game's one (BOLDER).
            "bolder": BOLDER.get(font) if rogue else None,
            "over_black": OVER_BLACK.get(font) if rogue else None,
            # Tenths of a console pixel drawn wider than the gap's width (DIGITS_WIDEN).
            "widen": DIGITS_WIDEN.get(font) if digits else REGISTERED_WIDEN if path.name == REGISTERED else None,
            # A step of the fit's growth is a pixel of the evenly scaled render:
            # sigma eighths of a cell pixel down, sigma * k across.
            "pen_x": p.sigma * fit_k, "pen_y": p.sigma,
            # The lean in cell pixels across per cell pixel up (fit.Params).
            "slant": p.slant * fit_k, "rows": rows, "tags": tags, "target": target,
            "chosen": chosen, "names": names, "render_inst": render_inst, "tt": tt, "table": table}


# The least gap between two neighbours' outlines in a word with its size held
# (pieces.Word.held), in cell pixels: room for the dark edge between them (0.6 still read as
# touching: the T, the I and the L of the names; 0.7 still close, "as letras
# nao estão muito proximas?", the user, 2026-12-02; the names' letters were
# made narrower with it, set=15.4, so a name stays as wide as the console's;
# Hooded Man, nine letters on a plate as wide, at 9.6: pieces.Word.held).
HELD_CLEAR = 1.1


def composed(font, glyphs, to_cell, grow):
    """A word drawn a glyph at a time, each at its pen (cell pixels from
    the word's start; glyphs: [(gid, pen, char)]), on one baseline, as the
    game draws a word: a fit.HrGlyph of the whole."""
    hr = [(fit.grown(fit.render_glyph(font, c, 4 * fit.R, None), grow), pen / to_cell) for _, pen, c in glyphs]
    left = min(round(at) - g.ax for g, at in hr)
    top = max(g.ay for g, _ in hr)
    width = max(round(at) - g.ax + g.img.width for g, at in hr) - left
    height = top + max(g.img.height - g.ay for g, _ in hr)
    img = Image.new("L", (width, height), 0)
    for g, at in hr:
        one = Image.new("L", img.size, 0)
        one.paste(g.img, (round(at) - g.ax - left, top - g.ay))
        img = ImageChops.lighter(img, one)
    return fit.HrGlyph(img, -left, top, img.getbbox() or (0, 0, 0, 0), False)


def letter_spans(font, glyphs, to_cell, p, cw, ch, center, quant):
    """Each letter's columns in the word's 1x cell, [(char, first, end)]
    (end exclusive; None, None for a letter with no texel): the word drawn
    as composed() draws it and placed as fit.cell_image places it, then
    each letter alone in the same frame, its columns those with a texel at
    a quarter coverage or more. Letters that touch get columns that
    overlap, where the console's column runs would make one letter."""
    hr = [(fit.grown(fit.render_glyph(font, c, 4 * fit.R, None), p.grow), pen / to_cell) for _, pen, c in glyphs]
    left = min(round(at) - g.ax for g, at in hr)
    top = max(g.ay for g, _ in hr)
    size = (max(round(at) - g.ax + g.img.width for g, at in hr) - left, top + max(g.img.height - g.ay for g, _ in hr))
    ones = []
    for g, at in hr:
        one = Image.new("L", size, 0)
        one.paste(g.img, (round(at) - g.ax - left, top - g.ay))
        ones.append(one)
    whole = ones[0]
    for one in ones[1:]:
        whole = ImageChops.lighter(whole, one)
    leant = fit.slanted(fit.HrGlyph(whole, -left, top, whole.getbbox() or (0, 0, 0, 0), False), p.slant)
    upright = fit.Params(p.sigma, p.k, p.bl, p.grow, 0.0)
    spans = []
    for (_, _, c), one in zip(glyphs, ones):
        g = fit.slanted(fit.HrGlyph(one, -left, top, one.getbbox() or (0, 0, 0, 0), False), p.slant)
        # (Placed by the whole word's ink, as the word is.)
        img = fit.cell_image(fit.HrGlyph(g.img, leant.ax, leant.ay, leant.ink, False), upright, cw, ch, center, quant)
        cols = [x for x in range(cw) if max(img.crop((x, 0, x + 1, ch)).getdata()) >= 64]
        spans.append((c, cols[0], cols[-1] + 1) if cols else (c, None, None))
    return spans


def word_table(word, path: Path, menu):
    """A word of the menus' pictures (pieces.WORDS) fitted whole: the
    typeface's size, horizontal scale, baseline and stroke growth that bring
    the word, drawn with the menus' font's choice of glyphs (`menu`, its
    table_for result, or None), closest to the console word's core (fitted
    again when a letter then takes another drawing); its place, and each
    glyph with its pen position from the word's start. A word with a face
    of its own (pieces.Word.face: its typeface's glyphs, menu None) keeps
    the size and weight its letters were drawn at, each placed on the
    console letter."""
    o = word.glyph
    # A face's letters keep the weight they were drawn at too (no growth,
    # unless the list names one): left free, the growth trades off against
    # the size the face branch then sets, the Factory's fit taking -1.
    grow = word.grow if word.grow is not None else (0 if word.face else None)
    target = fit.Target(word.text, [o], cell=word.box[2:], ref=word.text, quant=fit.SMOOTH, italic=word.italic,
                        grow=grow, descends=True, k=word.k, hold_size=word.spaced)
    o.blur = o.cell.filter(BLUR)
    o.blur_sum = ImageStat.Stat(o.blur).sum[0]
    chosen = dict(menu["chosen"]) if menu else {}
    names = menu["names"] if menu else {}
    render_inst = menu["render_inst"] if menu else fit.Instance(str(path))
    tt = menu["tt"] if menu else TTFont(str(path))
    cmap = tt.getBestCmap()
    table = menu["table"] if menu else {}
    if not menu and (word.small_caps or word.alternates):
        # A word of another typeface than the menu font's that takes small
        # capitals or a named drawing: that typeface's own alternates copy,
        # in memory (words of one typeface are fitted side by side by
        # check_table.py and the other tools: a file would be written by one
        # while another reads it).
        copy = io.BytesIO()
        table = alternates.drawable_copy(path, copy, word.text)
        if table:
            # (No copy is written for a typeface without alternates.)
            render_inst = fit.Instance(copy.getvalue())
        names = {chr(cp): glyph for alts in table.values() for cp, glyph, _ in alts}
    if word.small_caps:
        # A small-capital word's lower-case letters as the typeface's small
        # capitals: each letter's alternate that is one (the alternates copy
        # holds them at private code points; Andika's single-storey a has
        # a.SngStory.sc).
        for c in set(word.text):
            if not c.islower():
                continue
            small = [cp for cp, glyph, _ in table.get(c, []) if glyph.endswith(".sc")]
            if not small:
                raise SystemExit(f"{word.text!r}: no small capital for {c!r}")
            chosen[c] = chr(small[0])
    for c, glyph_name in word.alternates.items():
        # A drawing the list names for a character: an alternate (the names'
        # J), or the default one where the menu font took an alternate (the
        # story title's y with its tail).
        if glyph_name == cmap.get(ord(c)):
            chosen.pop(c, None)
            continue
        named = [cp for cp, glyph, _ in table.get(c, []) if glyph == glyph_name]
        if not named:
            raise SystemExit(f"{word.text!r}: no alternate {glyph_name} for {c!r}")
        chosen[c] = chr(named[0])
    def fitted(text):
        """The fit of the word drawn as `text`, with the alternates copy (it
        holds the menu font's choices, the small capitals and the named
        drawings at private code points)."""
        target.by_char = {text: o}
        target.ref = text
        _, q = fit.fit(render_inst, target, [text])
        if q is None:
            raise SystemExit(f"{word.text!r} cannot be drawn")
        return q

    drawn = "".join(chosen.get(c, c) for c in word.text)
    p = fitted(drawn)
    size = int(round(target.cap * fit.R * 1.4))
    oc = (o.ink[0] + o.ink[2] + 1) / 2
    if word.spaced:
        # Sized and placed on its first letter (its letters stand apart, and
        # the console's descenders are shorter than the typeface's, so the
        # whole word's height would shrink it): that letter's height and
        # bottom (the baseline) the console's.
        inked = [x for x in range(o.cell.width) if any(o.cell.getpixel((x, y)) >= 64 for y in range(o.cell.height))]
        end = inked[0]
        while end + 1 in inked:
            end += 1
        rows = [y for y in range(o.cell.height) if any(o.cell.getpixel((x, y)) >= 64 for x in range(inked[0], end + 1))]
        g0 = fit.render_set(render_inst, target, [drawn[0]])[drawn[0]]
        sigma = (rows[-1] + 1 - rows[0]) * fit.R / max(1, g0.ink[3] - g0.ink[1])
        # Its width the console's too: the word's own fit, its letters drawn
        # side by side, stretches them across the gaps (the MAX's came out
        # 13% wide, its letters touching).
        k = (end + 1 - inked[0]) * fit.R / (sigma * max(1, g0.ink[2] - g0.ink[0])) if word.k is None else p.k
        p = fit.Params(sigma, k, float(rows[-1] + 1), p.grow, p.slant)

    def placed(text):
        """(error, shift) of the word drawn as `text` at its best place."""
        g = fit.grown(fit.render_set(render_inst, target, [word.text], {word.text: text})[word.text], p.grow)
        return min((blurred_error(fit.cell_image(g, p, target.cw, target.ch, oc + s, target.quant), o), s)
                   for s in SHIFTS)

    best = placed(drawn)
    first = drawn
    # Each letter may take another of the typeface's drawings where the word
    # comes closer (by 0.005): an alternate (a name's J with its bar on top),
    # or its default drawing where the menu font took an alternate (the y
    # with its tail, closer to some words' y than the menu font's straight one).
    table = menu["table"] if menu else {}
    # (Not for a spaced word: its letters stand elsewhere than the drawing
    # weighed, which would pick another drawing than its plain twin's.)
    for c in sorted(set(word.text)) if not word.spaced else []:
        if c == " " or (word.small_caps and c.islower()) or c in word.alternates:
            continue
        default = [(ord(c), cmap[ord(c)], "default")] if c in chosen and ord(c) in cmap else []
        for cp, glyph, tag in default + table.get(c, []):
            if any(k in glyph for k in NOT_A_DRAWING + NOT_FOR_WORDS):
                continue
            trial = "".join(chr(cp) if ch == c else chosen.get(ch, ch) for ch in word.text)
            e = placed(trial)
            if e[0] < best[0] - 0.005:
                best = e
                if cp == ord(c):
                    del chosen[c]
                else:
                    chosen[c] = chr(cp)
        drawn = "".join(chosen.get(ch, ch) for ch in word.text)
    if drawn != first:
        # The fit again, on the letters taken.
        p = fitted(drawn)
        best = placed(drawn)
    font = fit.open_font(render_inst, size)
    # Render pixels to cell pixels across (fit.cell_image's sx).
    to_cell = p.sigma * p.k / fit.R
    glyphs = []
    for i, c in enumerate(word.text):
        if c == " ":
            continue
        name = names[chosen[c]] if c in chosen else cmap.get(ord(c))
        if name is None:
            raise SystemExit(f"{word.text!r}: no glyph for {c!r}")
        glyphs.append((tt.getGlyphID(name), font.getlength(drawn[:i]) * to_cell, c))
    if word.held:
        # The size and the lean as given (pieces.Word.held), each letter put
        # on the console's: the console word leant back upright about its
        # baseline, cut into its letters at the lightest column near where
        # ours end (heavy letters touch, so no clear column tells them
        # apart), and each of ours centred on its letter's ink. The baseline
        # and the place weighed on the word drawn so.
        em_x, em_y, slant = word.held
        k = em_x / em_y
        p = fit.Params(em_y * fit.R / size, k, p.bl, p.grow, slant / k)
        to_cell = p.sigma * p.k / fit.R
        letters = [(i, c) for i, c in enumerate(word.text) if c != " "]
        hr = [fit.grown(fit.render_glyph(font, drawn[i], 4 * fit.R, None), p.grow) for i, _ in letters]
        # Each of ours: its ink's left and right from its pen, in cell pixels.
        inks = [((g.ink[0] - g.ax) * to_cell, (g.ink[2] - g.ax) * to_cell) for g in hr]
        pens = [font.getlength(drawn[:i]) * to_cell for i, _ in letters]
        z = 8
        base = o.ink[3] + 1
        big = o.cell.resize((o.cell.width * z, o.cell.height * z), Image.BILINEAR)
        pad = int(abs(slant) * big.height) + z
        wide = Image.new("L", (big.width + 2 * pad, big.height), 0)
        wide.paste(big, (pad, 0))
        up = wide.transform(wide.size, Image.AFFINE, (1, -slant, slant * base * z, 0, 1, 0), Image.BILINEAR)
        prof = [v / 255 for v in up.resize((up.width, 1), Image.BOX).getdata()]
        inked = [x for x, v in enumerate(prof) if v > 0.04]
        left, right = (inked[0] - pad) / z, (inked[-1] + 1 - pad) / z
        # Ours laid side by side from the console's left edge, stretched to
        # its width: where each boundary is looked for.
        ours_l, ours_r = pens[0] + inks[0][0], pens[-1] + inks[-1][1]
        scale = (right - left) / max(1e-6, ours_r - ours_l)
        # The guesses: ours' boundaries on that stretch. The cuts: all at
        # once, the lightest columns that leave each letter about as wide as
        # guessed (one at a time, near its guess, a cut fell inside a
        # neighbour's thin leg: Lilika's last A stood off its K).
        bounds = [0.0] + [((pens[n - 1] + inks[n - 1][1] + pens[n] + inks[n][0]) / 2 - ours_l) * scale
                          for n in range(1, len(pens))] + [right - left]
        want = [max(1.0, bounds[n + 1] - bounds[n]) * z for n in range(len(pens))]
        x0, x1 = inked[0], inked[-1] + 1
        span = x1 - x0
        INF = float("inf")
        # cost[n][x]: the first n letters end at column x0 + x.
        cost = [[INF] * (span + 1) for _ in range(len(pens) + 1)]
        back = [[0] * (span + 1) for _ in range(len(pens) + 1)]
        cost[0][0] = 0.0
        for n in range(1, len(pens) + 1):
            lo, hi = int(want[n - 1] * 0.5), int(want[n - 1] * 1.6) + 1
            for x in range(1, span + 1):
                if n == len(pens) and x != span:
                    continue
                here = prof[x0 + x] if x < span else 0.0
                best_c, best_w = INF, 0
                for w_ in range(lo, min(hi, x) + 1):
                    c = cost[n - 1][x - w_]
                    if c == INF:
                        continue
                    c += 0.5 * ((w_ - want[n - 1]) / want[n - 1]) ** 2
                    if c < best_c:
                        best_c, best_w = c, w_
                if best_c < INF:
                    cost[n][x], back[n][x] = best_c + here, best_w
        if cost[len(pens)][span] == INF:
            raise RuntimeError(f"{word.text!r}: its letters at this size do not span the console word's ink")
        ends, x = [], span
        for n in range(len(pens), 0, -1):
            ends.append(x)
            x -= back[n][x]
        ends.reverse()
        cuts = [left] + [(x0 + e - pad) / z for e in ends[:-1]]
        cuts.append(right)
        centres = []
        for n in range(len(pens)):
            cols = [x for x in range(int(cuts[n] * z) + pad, int(cuts[n + 1] * z) + pad) if prof[x] > 0.04]
            centres.append(((cols[0] + cols[-1] + 1) / 2 - pad) / z if cols else (cuts[n] + cuts[n + 1]) / 2)
        mids = [(a0 + a1) / 2 for a0, a1 in inks]
        pens = [centres[n] - centres[0] - (mids[n] - mids[0]) for n in range(len(pens))]
        if word.pens:
            # The places adapt_word.py or place_letters.py found, each letter
            # on the console's pixels (pieces.Word.pens), at the size held.
            adapted = json.loads((Path(__file__).resolve().parent / "strokes" / f"letters_{word.pens}.json").read_text(encoding="utf-8"))
            if "words" in adapted:  # a family's: the places of each of its words
                places = adapted["words"]
                adapted = places.get(pieces.sized_key(word)) or places.get(word.text)
                if not adapted:
                    raise SystemExit(f"{word.text!r}: letters_{word.pens}.json has no places for it "
                                     f"(strokes/place_letters.py {word.pens})")
            if adapted["word"] != word.text.replace(" ", "") or abs(adapted["em"][0] - em_x) > 1e-3:
                raise SystemExit(f"{word.text!r}: pens={word.pens} holds the letters of {adapted['word']!r} "
                                 f"at {adapted['em'][0]} across, not at set='s {em_x}")
            pens = [v - adapted["pens"][0] for v in adapted["pens"]]
        # Two neighbours stay HELD_CLEAR apart where their outlines come
        # closest, row by row (not their boxes: an A's foot stands under a
        # J's bar): the console's heavy letters touch, with a dark texel
        # between them; ours drawn so ran into one shape (the user,
        # 2026-12-02: Kisala's L on its A, Jaster's S on its A).
        def sides(g):
            px, out = g.img.load(), {}
            for y in range(g.img.height):
                xs = [x for x in range(g.img.width) if px[x, y] >= 128]
                if xs:
                    out[y - g.ay] = ((xs[0] - g.ax) * to_cell, (xs[-1] + 1 - g.ax) * to_cell)
            return out
        edges = [sides(g) for g in hr]
        # (Not for places adapted on the console's pixels: they are its gaps.)
        for n in range(1, len(pens)) if not word.pens else ():
            rows = set(edges[n - 1]) & set(edges[n])
            if not rows:
                continue
            clear = min(pens[n] + edges[n][r][0] - (pens[n - 1] + edges[n - 1][r][1]) for r in rows)
            if clear < HELD_CLEAR:
                pens[n:] = [pen + HELD_CLEAR - clear for pen in pens[n:]]
        glyphs = [(gid, pen, c) for (gid, _, c), pen in zip(glyphs, pens)]
        whole = composed(font, [(0, pen, drawn[i]) for pen, (i, _) in zip(pens, letters)], to_cell, p.grow)
        # (Its place looked for farther than a fitted word's: the letters
        # kept apart can make it a little wider than the console's.)
        best = min((blurred_error(fit.cell_image(whole, fit.Params(p.sigma, p.k, bl, p.grow, p.slant),
                                                 target.cw, target.ch, oc + s, target.quant), o), s, bl)
                   for s in [d / 8 for d in range(-16, 17)] for bl in [p.bl + d / 8 for d in range(-8, 9)])
        p = fit.Params(p.sigma, p.k, best[2], p.grow, p.slant)
        held_view = fit.cell_image(whole, p, target.cw, target.ch, oc + best[1], target.quant)
    if word.face:
        # Its letters at the size they were drawn at, the same in every word
        # of the face (a word's own fit stretched them toward its console
        # word's spacing, which their places below already follow), each
        # where the console's is: alone on the console letter (its columns,
        # a run of the word's core), at its closest; the pens from the first
        # letter's. The baseline and the word's place weighed on the word
        # drawn so; the letters placed again on that baseline.
        em_x, em_y = profiles.design_em(word.face)
        p = fit.Params(em_y * fit.R / size, em_x / em_y, p.bl, p.grow, p.slant)
        to_cell = p.sigma * p.k / fit.R
        hr = {c: fit.grown(fit.render_glyph(font, c, 4 * fit.R, None), p.grow) for c in set(word.text) if c != " "}
        mids = [((hr[c].ink[0] + hr[c].ink[2]) / 2 - hr[c].ax) * to_cell for _, _, c in glyphs]
        runs = pieces.letter_runs(word)
        centres = [(x0 + x1 + 1) / 2 for _, x0, x1 in runs]
        for _ in range(2):
            pens = [(gid, centres[n] - centres[0] - (mids[n] - mids[0]), c) for n, (gid, _, c) in enumerate(glyphs)]
            whole = composed(font, pens, to_cell, p.grow)
            best = min((blurred_error(fit.cell_image(whole, fit.Params(p.sigma, p.k, bl, p.grow, p.slant),
                                                     target.cw, target.ch, oc + s, target.quant), o), s, bl)
                       for s in SHIFTS for bl in [p.bl + d / 8 for d in range(-8, 9)])
            p = fit.Params(p.sigma, p.k, best[2], p.grow, p.slant)
            for n, (_, x0, x1) in enumerate(runs):
                # The letter's columns and one each side, both blurred.
                box = (max(0, x0 - 1), 0, min(target.cw, x1 + 2), target.ch)
                theirs = o.blur.crop(box)
                c = glyphs[n][2]
                centres[n] = min((ImageStat.Stat(ImageChops.difference(
                    fit.cell_image(hr[c], p, target.cw, target.ch, (x0 + x1 + 1) / 2 + s, target.quant)
                    .filter(BLUR).crop(box), theirs)).sum[0], (x0 + x1 + 1) / 2 + s) for s in SHIFTS)[1]
        glyphs = [(gid, centres[n] - centres[0] - (mids[n] - mids[0]), c) for n, (gid, _, c) in enumerate(glyphs)]
        whole = composed(font, glyphs, to_cell, p.grow)
        best = min((blurred_error(fit.cell_image(whole, p, target.cw, target.ch, oc + s, target.quant), o), s)
                   for s in SHIFTS)
    elif word.spaced and len(glyphs) > 1:
        # Letters standing far apart (the framed Player): the pens spread
        # evenly until the word is as wide as the console's, centred on it.
        g = fit.render_set(render_inst, target, [word.text], {word.text: drawn})[word.text]
        natural = (g.ink[2] - g.ink[0]) * to_cell
        step = ((o.ink[2] - o.ink[0] + 1) - natural) / (len(glyphs) - 1)
        glyphs = [(gid, pen + n * step, c) for n, (gid, pen, c) in enumerate(glyphs)]
        best = (best[0], 0.0)
    # The word as fitted, at the console's size: what its error was taken on
    # (a held word's preview; word_sheet.py's sheet). A place= word's held
    # sizes are not in it.
    if word.face:
        view = fit.cell_image(whole, p, target.cw, target.ch, oc + best[1], target.quant)
    elif word.held:
        view = held_view
    elif word.spaced and len(glyphs) > 1:
        letters = [drawn[i] for i, c in enumerate(word.text) if c != " "]
        whole = composed(font, [(gid, pen, d) for (gid, pen, _), d in zip(glyphs, letters)], to_cell, p.grow)
        view = fit.cell_image(whole, p, target.cw, target.ch, oc + best[1], target.quant)
    else:
        g = fit.grown(fit.render_set(render_inst, target, [word.text], {word.text: drawn})[word.text], p.grow)
        view = fit.cell_image(g, p, target.cw, target.ch, oc + best[1], target.quant)
    # Each letter's columns in that view (the letters drawn as the fit drew
    # them: a face's own, else the drawings chosen).
    shown = [c for _, _, c in glyphs] if word.face else [drawn[i] for i, c in enumerate(word.text) if c != " "]
    spans = letter_spans(font, [(gid, pen, d) for (gid, pen, _), d in zip(glyphs, shown)], to_cell, p, target.cw,
                         target.ch, oc + best[1], target.quant)
    spans = [(c, a, b) for (_, a, b), (_, _, c) in zip(spans, glyphs)]
    em_y = size * p.sigma / fit.R
    w = {"word": word, "em_x": em_y * p.k, "em_y": em_y, "baseline": p.bl, "grow": p.grow - word.thin,
         "pen_x": p.sigma * p.k, "pen_y": p.sigma, "slant": p.slant * p.k, "shift": best[1],
         "error": best[0], "glyphs": glyphs, "file": path.name,
         "drawings": sorted({names[chosen[c]] for c in word.text if c in chosen}), "view": view,
         "letters": spans}
    if word.place:
        # The fit held (pieces.Word.place): the sizes, the baseline, the
        # slant and the shift as given, the pens and the pen's widths scaled
        # with them. The error stays the fit's own.
        em_x, em_y_held, baseline, slant, shift = word.place
        across, down = em_x / w["em_x"], em_y_held / w["em_y"]
        w.update(em_x=em_x, em_y=em_y_held, baseline=baseline, slant=slant, shift=shift,
                 pen_x=w["pen_x"] * across, pen_y=w["pen_y"] * down,
                 glyphs=[(gid, pen * across, c) for gid, pen, c in glyphs])
    return w


def c_char(c):
    """The C character for c; 0 for a symbol beyond ASCII (found by its code)."""
    if not c.isascii():
        return "0"
    return "'\\''" if c == "'" else "'\\\\'" if c == "\\" else f"'{c}'"


def word_block(n, w):
    """Word n's lines of the table (word_table's result w): its glyphs, each
    at its pen position, and its fit, after a blank line. check_table.py
    --refit compares them with the table's."""
    word = w["word"]
    return ["", f"// word {word.text!r} ({word.picture}, error {w['error']:.2f})",
            f"constexpr WordGlyph kWord{n}Glyphs[] = {{"
            + ", ".join(f"{{{gid}, {pen:.3f}f}}" for gid, pen, _ in w["glyphs"]) + "};",
            f"constexpr TypefaceFont kWord{n}Font{{\"{word.text}\", {word.box[2]}, {word.box[3]}, "
            f"\"{w['file']}\", {w['em_x']:.4f}f, {w['em_y']:.4f}f, {w['baseline']:.4f}f, {w['grow']}, "
            f"{w['pen_x']:.4f}f, {w['pen_y']:.4f}f, {w['slant']:.4f}f, nullptr, 0}};"]


def card_rows(words):
    """The rows of kNameCards, from pieces.load_words' words in kWords' order."""
    rows = []
    for n, word in enumerate(words):
        card = word.card
        if not card or (n and words[n - 1].card is card):
            continue
        count = sum(w.card is card for w in words[n:])
        rows.append(f"    {{\"{' '.join(card.files)}\", 0x{word.palette:016X}ull, 0x{card.hash:016X}ull, {card.size[0]}, "
                    f"{card.size[1]}, {n}, {count}, {{{', '.join(map(str, card.letters))}}}, "
                    f"{{{', '.join(map(str, card.shadow))}}}}}, // " + ", ".join(w.text for w in words[n:n + count]))
    return rows or ["    {nullptr, 0u, 0u, 0, 0, 0, 0, {0, 0, 0}, {0, 0, 0}},"]


def word_row(n, w):
    """Word n's row of kWords (word_table's result w)."""
    word = w["word"]
    x0, _, x1, y1 = word.glyph.ink
    shadow = ""
    if word.shadow:
        dx, dy, sigma, strength = word.shadow
        shadow = f", {dx}, {dy}, {sigma:.2f}f, {strength:.3f}f"
    # On a button, a band, art, a plate, a panel, a screen's fill, a frame's
    # metal, a balloon, a tag, a shape or a bar: its backing (PieceWord), 1 to 11.
    backing = next((k for k, on in enumerate((word.button, word.bar, word.art, word.plate, word.panel, word.screen,
                                              word.frame, word.balloon, word.tag, word.shape, word.strip), 1) if on), 0)
    backed = backing != 0
    if backed:
        shadow = (shadow or ", 0, 0, 0.00f, 0.000f") + f", {backing}"
    if word.edge:
        shadow += ("" if backed else ", 0") + f", {word.edge:.3f}f"
    if word.ring != 1.0:
        # The fields before it, as PieceWord has them by default.
        if not shadow:
            shadow = ", 0, 0, 0.00f, 0.000f"
        if not word.edge:
            shadow += ("" if backed else ", 0") + ", 0.000f"
        shadow += f", {word.ring:.3f}f"
    if word.label:
        # The fields before it at PieceWord's defaults: a label's word has
        # neither shadow, backing nor ring (load_words).
        shadow = ", 0, 0, 0.00f, 0.000f, 0, 0.000f, 1.000f, true"
    if word.flat:
        # The fields before it, as PieceWord has them by default (load_words:
        # on no backing but a tag or a shape, on neither a label nor a card).
        dx, dy, sigma, strength = word.shadow or (0, 0, 0.0, 0.0)
        shadow = (f", {dx}, {dy}, {sigma:.2f}f, {strength:.3f}f, {backing}, {word.edge:.3f}f, {word.ring:.3f}f, "
                  "false, false, true")
    if word.card:
        dx, dy, sigma, strength = word.shadow
        shadow = f", {dx}, {dy}, {sigma:.2f}f, {strength:.3f}f, 0, {word.edge:.3f}f, {word.ring:.3f}f, false, true"
    if word.bevel:
        # The fields before it, as PieceWord has them by default (load_words:
        # neither backed, on a label, on a card nor flat).
        dx, dy, sigma, strength = word.shadow or (0, 0, 0.0, 0.0)
        shadow = (f", {dx}, {dy}, {sigma:.2f}f, {strength:.3f}f, 0, {word.edge:.3f}f, {word.ring:.3f}f, "
                  "false, false, false, true")
    if word.dark_edge:
        # The fields before it, as PieceWord has them by default (load_words:
        # on no backing but a shape, neither shadowed, on a label nor on a
        # card), flat and bevel as the word has them.
        shadow = (f", 0, 0, 0.00f, 0.000f, {backing}, {word.edge:.3f}f, {word.ring:.3f}f, false, false, "
                  f"{str(word.flat).lower()}, {str(word.bevel).lower()}, true")
    if word.block:
        # The fields before it, as PieceWord has them by default (load_words:
        # neither shadowed, on a label nor on a card, its edge a cell pixel).
        shadow = (f", 0, 0, 0.00f, 0.000f, {backing}, 0.000f, 1.000f, false, false, "
                  f"{str(word.flat).lower()}, {str(word.bevel).lower()}, {str(word.dark_edge).lower()}, true")
    if word.relief or word.ruled or word.halo:
        # The fields before them, as PieceWord has them by default (load_words:
        # on no backing but a shape, neither flat, on a label nor on a card).
        dx, dy, sigma, strength = word.shadow or (0, 0, 0.0, 0.0)
        wide, shade, shine = (*(word.relief or (0.0, 0.0)), 0.0)[:3]
        shadow = (f", {dx}, {dy}, {sigma:.2f}f, {strength:.3f}f, {backing}, {word.edge:.3f}f, {word.ring:.3f}f, "
                  f"false, false, false, false, false, false, {wide:.1f}f, {shade:.2f}f, {str(word.ruled).lower()}"
                  + (", true" if word.halo else ", false" if shine else "") + (f", {shine:.2f}f" if shine else ""))
    if word.foot:
        # The fields before it, as PieceWord has them by default (load_words).
        shadow = (f", 0, 0, 0.00f, 0.000f, 0, 0.000f, {word.ring:.3f}f, false, false, false, false, false, false, "
                  "0.0f, 0.00f, false, false, 0.00f, true")
    if word.boxed:
        # The fields before it, as PieceWord has them by default (load_words:
        # on a clear background, a shadow and its edge at most).
        dx, dy, sigma, strength = word.shadow or (0, 0, 0.0, 0.0)
        shadow = (f", {dx}, {dy}, {sigma:.2f}f, {strength:.3f}f, 0, {word.edge:.3f}f, {word.ring:.3f}f, false, false, "
                  "false, false, false, false, 0.0f, 0.00f, false, false, 0.00f, false, true")
    if word.rim:
        # The fields before it, as PieceWord has them by default (load_words:
        # with relief= alone, on a clear background).
        wide, shade, shine = (*word.relief, 0.0)[:3]
        shadow = (f", 0, 0, 0.00f, 0.000f, 0, 0.000f, {word.ring:.3f}f, false, false, false, false, false, false, "
                  f"{wide:.1f}f, {shade:.2f}f, false, false, {shine:.2f}f, false, false, {word.rim:.2f}f")
    return (f"    {{0x{word.palette:016X}ull, 0x{word.hash:016X}ull, {word.box[0]}, {word.box[1]}, "
            f"{word.box[2]}, {word.box[3]}, {x0}, {x1 + 1}, {y1 + 1}, {w['shift']:.3f}f, &kWord{n}Font, "
            f"kWord{n}Glyphs, std::size(kWord{n}Glyphs){shadow}}}, // {word.text}")


def main():
    # A word's sign the console cannot print (the shop's infinity sign, on a
    # Windows console or a log redirected there): an escape in its place.
    sys.stdout.reconfigure(errors="backslashreplace")
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("fonts", nargs="+", help="GAME_FONT=TYPEFACE_FILE[+alt]")
    ap.add_argument("--disc", default="disc")
    ap.add_argument("--out", default="src/typeface_table.inc")
    ap.add_argument("--work", default="build/typeface", help="where the alternates' copies go")
    ap.add_argument("--eur-lang", default="FR", help="the European language whose pack holds the EUR pages")
    a = ap.parse_args()
    asked = [arg.split("=", 1)[0] for arg in a.fonts]
    glyphs = pages.load_fonts(Path(a.disc)) if any(f in pages.FONTS for f in asked) else {}
    if any(f in pages.EUR_FONTS for f in asked):
        glyphs.update(pages.load_fonts_eur(Path(a.disc), a.eur_lang))
    asked_sets = [f for f in asked if f in pieces.SETS]
    sets = pieces.load_pieces(Path(a.disc), asked_sets) if asked_sets else {}
    # The European text's copies of the sets' pictures: the same cells in
    # palettes of their own, each language's, so more hashes of the same glyphs.
    eur_sets = {}
    eur_asked = [s for s in asked_sets if pieces.SETS[s].text != "en"]
    if eur_asked:
        if not (Path(a.disc) / "EU").is_dir():
            # Without them the table would lose the European text's digits.
            raise SystemExit(f"{Path(a.disc) / 'EU'} is missing: the European copies of the menus' pictures "
                             f"come from it (python setup.py extract-european)")
        eur_sets = {lang: pieces.load_pieces(Path(a.disc), eur_asked, lang) for lang in pieces.EUR_LANGS}
    extra_palettes, eur_palettes = set(), set()
    lines = ["// Generated by tools/typeface/make_table.py (tools/typeface/README.md): do not edit by hand.",
             "// " + " ".join(a.fonts),
             "// Per game font: the typeface, cell pixels per em across and down, the baseline's",
             "// row from the cell's top, the stroke growth in steps, a step in eighths of a cell",
             "// pixel across and down, and the lean (cell pixels across per pixel up); per",
             "// character the glyph index drawn, its shift (cell pixels) from the console glyph's",
             "// ink centre and how far below the baseline it sits (a sign put where the",
             "// console's is)."]
    piece_fonts, piece_rows = [], []
    menu, words_menu, words_spec, faces = None, None, None, {}
    for arg in a.fonts:
        font, spec = arg.split("=", 1)
        if font == "words":
            words_spec = spec
            continue
        if font == "words_menu":
            # The menu font fitted with the words' typeface, for its choice of
            # glyphs alone (nothing of it is written): the menu font is drawn
            # with another typeface than the words still are.
            ps = sets.get("menu") or pieces.load_pieces(Path(a.disc), ["menu"])["menu"]
            target = fit.Target("menu", ps.glyphs, cell=(ps.spec.cw, ps.spec.ch), ref=ps.spec.ref, quant=fit.SMOOTH,
                                italic=ps.spec.italic)
            words_menu = table_for("menu", spec, ps.glyphs, Path(a.work), target, placed=ps.spec.signs)
            continue
        if font.startswith("words_"):
            # A face of the words that name it (pieces.Word.face): its own
            # letters, each where the console's is, so no alternates.
            if spec.endswith("+alt"):
                raise SystemExit(f"{font}={spec}: a words face takes no +alt")
            faces[font[len("words_"):]] = Path(spec)
            continue
        ps = sets.get(font)
        if ps:
            target = fit.Target(font, ps.glyphs, cell=(ps.spec.cw, ps.spec.ch), ref=ps.spec.ref, quant=fit.SMOOTH,
                                italic=ps.spec.italic)
            t = table_for(font, spec, ps.glyphs, Path(a.work), target, placed=ps.spec.signs)
        elif font in pages.EUR_FONTS and font in glyphs:
            # A European font: its own page's cell (the names' 16x22) and
            # alpha levels.
            target = fit.Target(font, glyphs[font], cell=pages.EUR_FONTS[font][1:3], quant=pages.EUR_QUANT[font])
            t = table_for(font, spec, glyphs[font], Path(a.work), target)
        elif font in glyphs:
            t = table_for(font, spec, glyphs[font], Path(a.work))
        else:
            raise SystemExit(f"{font}: not a game font ({', '.join([*pages.FONTS, *pages.EUR_FONTS])}) nor a set "
                             f"of digits ({', '.join(pieces.SETS)})")
        # A European font's glyphs are found by their code (its page's map,
        # not the US width table's characters): every row holds it.
        by_code = font in pages.EUR_FONTS
        name = "".join(part.capitalize() for part in font.split("_"))
        tags = f"; {' '.join(t['tags'])}" if t["tags"] else ""
        lines += ["", f"// {font}: {t['file']} ({len(t['rows'])} glyphs{tags})",
                  f"constexpr TypefaceGlyph k{name}Glyphs[] = {{"]
        for c, gid, glyph, shift, lift, err, gap in t["rows"]:
            extra = f", {gap:.2f}f" if gap or not c.isascii() or by_code else ""
            if not c.isascii() or by_code:
                # A symbol (pages.SYMBOLS) or a European font's glyph: the game's code for it.
                extra += f", {t['target'].by_char[c].code}"
            lines.append(f"    {{{c_char(c)}, {gid}, {shift:.3f}f, {lift:.2f}f{extra}}}, // {glyph}, {err:.2f}")
        lines.append("};")
        # The last fields, where they are not the default: found by code, and
        # the bold draws' steps (which needs the one before it written).
        last = (f", {str(by_code).lower()}, {t['bolder']}" if t["bolder"] is not None
                else ", true" if by_code else "")
        if t.get("over_black") is not None:  # with BOLDER's, always: the field before it is written
            last += f", {t['over_black']}"
        if t.get("widen"):
            # The fields before it written, at their defaults where the font has none.
            if t["bolder"] is None:
                last = f", {str(by_code).lower()}, 1"
            if t.get("over_black") is None:
                last += ", 0"
            last += f", {t['widen']}"
        lines.append(f"constexpr TypefaceFont k{name}Font{{\"{font}\", {t['cw']}, {t['ch']}, \"{t['file']}\", "
                     f"{t['em_x']:.4f}f, {t['em_y']:.4f}f, {t['baseline']:.4f}f, {t['grow']}, "
                     f"{t['pen_x']:.4f}f, {t['pen_y']:.4f}f, {t['slant']:.4f}f, k{name}Glyphs, "
                     f"std::size(k{name}Glyphs){last}}};")
        print(f"{font}: {t['file']}, {len(t['rows'])} glyphs, em {t['em_x']:.3f} x {t['em_y']:.3f}, "
              f"baseline {t['baseline']}, grow {t['grow']}, slant {t['slant']:.3f}{tags}")
        if font == "menu":
            menu = t
        if ps:
            row_of = {c: i for i, (c, *_rest) in enumerate(t["rows"])}
            # The set's own picture, then each European language's copy (its
            # glyphs' ink as that copy has it).
            copies = [ps] + [lang_sets[font] for lang_sets in eur_sets.values() if font in lang_sets]
            eur_palettes |= {copy.palette for copy in copies[1:]}
            for copy in copies:
                inks = {g.char: g.ink for g in copy.glyphs}
                for c, variants in copy.variants.items():
                    if c not in row_of or not inks.get(c):
                        continue
                    x0, _, x1, y1 = inks[c]
                    for w, h, value, ox, oy in variants:
                        # The console's ink in the sprite drawn (its corner ox, oy
                        # in the cell), and the row it starts at; a sprite cutting
                        # into the ink is no sprite the game draws.
                        if x0 < ox or y1 < oy:
                            continue
                        piece_rows.append((value, len(piece_fonts), row_of[c], w, h, x0 - ox, x1 + 1 - ox,
                                           y1 + 1 - oy, oy, font, c))
                extra_palettes.add(copy.palette)
            piece_fonts.append((name, ps.palette))
    words = []
    if words_spec:
        path = Path(words_spec[:-4] if words_spec.endswith("+alt") else words_spec)
        menu = words_menu or menu
        if menu and path.name != menu["file"]:
            # The words take the menu font's glyph choices and indices.
            raise SystemExit(f"words={path.name}: the words are drawn with the menu font's typeface "
                             f"({menu['file']})")
        if not (Path(a.disc) / "EU").is_dir():
            # Without them the table would lose the European words.
            raise SystemExit(f"{Path(a.disc) / 'EU'} is missing: the European words' pictures come from it "
                             f"(python setup.py extract-european)")
        for n, word in enumerate(pieces.load_words(Path(a.disc))):
            own = word.face or word.type
            if own and own not in faces:
                raise SystemExit(f"{word.text!r} is drawn with the face {own!r}: give words_{own}=")
            if not own and path.name.startswith("Andika"):
                # Andika is no longer inside the executable: the word would
                # stay the console's, with nothing said.
                raise SystemExit(f"{word.text!r} names no face (type= or face= in pieces.WORDS), and {path.name} "
                                 f"is not a typeface the game holds")
            w = word_table(word, faces[own], None) if own else word_table(word, path, menu)
            words.append(w)
            lines += word_block(n, w)
            print(f"word {word.text!r}: em {w['em_x']:.2f} x {w['em_y']:.2f}, grow {w['grow']}, "
                  f"error {w['error']:.2f}; {' '.join(w['drawings']) or 'default glyphs'}")
    # The game takes a picture's words by its palette: a European picture
    # with an English one's palette could have an English word redrawn among
    # its own, which stay the game's (half redrawn).
    eur_pictures = {p: "a European copy of a digit set's picture" for p in eur_palettes}
    if words:
        for lang in pieces.EUR_LANGS:
            eur_pictures.update(pieces.word_picture_palettes(Path(a.disc), lang))
    shared = sorted(set(eur_pictures) & {w["word"].palette for w in words if not w["word"].lang})
    if shared:
        raise SystemExit("a European picture has an English word's palette: "
                         + ", ".join(f"{p:016X} ({eur_pictures[p]})" for p in shared))
    if piece_fonts or words:
        palettes = sorted({p for _, p in piece_fonts} | extra_palettes | {w["word"].palette for w in words})
        piece_rows = sorted(set(piece_rows))
        lines += ["", "// The menus' digits and font (tools/typeface/pieces.py): the palettes of their",
                  "// pictures as dq8-gfx hashes them, the sets' fonts, and each digit or letter by the",
                  "// hash of its texels at each size a draw samples (sorted): its set, its row in the",
                  "// set's glyphs, the size, and the console glyph's ink (first and past-the-last",
                  "// column, the row past its lowest) in the sprite drawn, and the row of the cell a",
                  "// sprite starting inside it starts at.",
                  "constexpr uint64_t kPiecePalettes[] = {" + ", ".join(f"0x{p:016X}ull" for p in palettes) + "};",
                  "constexpr const TypefaceFont *kPieceFonts[] = {"
                  + (", ".join(f"&k{name}Font" for name, _ in piece_fonts) or "nullptr") + "};",
                  "constexpr Piece kPieces[] = {"]
        # The game finds a piece by its texels' hash and size alone: two
        # characters with the same ones would be drawn as one of them.
        seen = {}
        for value, s, row, w, h, left, right, bottom, top, font, c in piece_rows:
            other = seen.setdefault((value, w, h), (font, c))
            if other[1] != c:
                raise SystemExit(f"{font} {c!r} and {other[0]} {other[1]!r} at {w}x{h}: the same texels")
        for value, s, row, w, h, left, right, bottom, top, font, c in sorted(piece_rows):
            extra = f", {top}" if top else ""
            lines.append(f"    {{0x{value:016X}ull, {s}, {row}, {w}, {h}, {left}, {right}, {bottom}{extra}}}, "
                         f"// {font} {c_char(c)} {w}x{h}")
        if not piece_rows:
            lines.append("    {0u, 0, 0, 0, 0, 0, 0, 0},")
        lines.append("};")
    else:
        lines += ["", "constexpr uint64_t kPiecePalettes[] = {0u};",
                  "constexpr const TypefaceFont *kPieceFonts[] = {nullptr};",
                  "constexpr Piece kPieces[] = {{0u, 0, 0, 0, 0, 0, 0, 0}};"]
    lines += ["", "// The menus' words (tools/typeface/pieces.py WORDS): each by its picture's palette",
              "// and the hash of its box's texels, the box's place and size in the picture, the",
              "// console word's ink in the box, its shift from the console's ink centre, its fit",
              "// (above) and its glyphs; a shadowed word its shadow's offset (cell pixels across",
              "// and down), blur (sigma, cell pixels) and strength; a word on a button 1 last, on",
              "// a band 2, on art 3, on a plate 4, on a panel 5, on a screen's fill 6, on a frame 7,",
              "// on a balloon 8, on a tag 9, on a flat shape 10, on a bar 11 (0 none); then a shadowed word's dark edge as",
              "// well, its strength; then the dark edge's width, of a cell pixel, where not one.",
              "constexpr PieceWord kWords[] = {"]
    for n, w in enumerate(words):
        lines.append(word_row(n, w))
    if not words:
        lines.append("    {0u, 0u, 0, 0, 0, 0, 0, 0, 0, 0.0f, nullptr, nullptr, 0},")
    lines.append("};")
    lines += ["", "// The name cards (tools/typeface/pieces.py, the words marked \"card\"): each by its",
              "// picture's file, palette and texels' hash; its size, its first word in kWords and",
              "// how many, and the colours of its letters and of its shadow.",
              "constexpr NameCard kNameCards[] = {", *card_rows([w["word"] for w in words]), "};"]
    Path(a.out).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(a.out)


if __name__ == "__main__":
    main()
