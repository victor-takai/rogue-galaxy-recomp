"""The repository's font file from stroke_fit.py's assembly: only the
game font's characters, no hinting nor Andika's layout tables, named anew
(Andika's licence reserves "Andika" and "SIL"), the OFL kept. The message
font's is Rogue Letters; --font name makes the names' (Rogue Letters
Names; profiles.py).

The message and names fonts' characters traced from Gemini's drawings
(letters_rogue.json, letters_names.json; traced_glyphs.py) take the strokes'
place in them; the menus' takes the message font as built, its strokes wider
(menu_letters.py), so build it after that one; --strokes-only leaves them out.

--font factory makes the Factory title's, Rogue Letters Factory, from its
typeface's letters as adapt_font.py moved them (letters_factory.json): TeX
Gyre Heros Bold's, under the GUST Font License, renamed as it asks, with
what changed and where the original is in its names.

    python -I tools/typeface/strokes/build_font.py [--font name] [--src build/typeface/strokes]
        [--dest thirdparty/fonts/rogue-letters] [--strokes-only]
"""
import argparse
import json
import shutil
import sys
from pathlib import Path

from fontTools import subset
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables import ttProgram
from fontTools.ttLib.tables._g_l_y_f import Glyph, GlyphCoordinates

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
from bar_i import add_bar_i  # noqa: E402
from tilde import add_tilde  # noqa: E402
import menu_letters  # noqa: E402
import traced_glyphs  # noqa: E402
from profiles import PROFILES  # noqa: E402
from word_letters import SOURCES, spacing  # noqa: E402

VERSION = "0.1"
OURS = "the Rogue Galaxy Recompiled contributors"
GUST = "http://tug.org/fonts/licenses/GUST-FONT-LICENSE.txt"


def from_source(font, dest):
    """A font from its typeface's letters as adapt_font.py left them: those
    letters and the space alone, each letter with half the console's gap
    between letters each side (as the strokes' fonts, below), the typeface's
    metrics, named anew; its licence's file beside it."""
    prof = PROFILES[font]
    letters = json.loads((HERE / prof.table).read_text(encoding="utf-8"))
    src = TTFont(str(ROOT / "thirdparty/fonts" / prof.source))
    if letters["source"] != prof.source or letters["units"] != src["head"].unitsPerEm:
        raise SystemExit(f"{prof.table}: from {letters['source']}, not {prof.source}: run adapt_font.py")
    chars = [c for c in letters if len(c) == 1]
    base = json.loads((HERE / prof.base).read_text(encoding="utf-8"))
    andika_upm = TTFont(str(ROOT / "thirdparty/fonts/andika" / prof.andika))["head"].unitsPerEm
    # The typeface's units a cell pixel across: adapt_font placed a unit
    # scale[0] of the base fit's (Andika's) units, em_x cell pixels an em.
    per_pixel = andika_upm / (letters["scale"][0] * base["em_x"])
    gap, across = spacing(font)
    half = int(round(gap / 2 * per_pixel))
    cmap = src.getBestCmap()
    space = cmap[ord(" ")]
    order = [".notdef", space] + [cmap[ord(c)] for c in chars]
    glyphs, metrics = {}, {}
    glyphs[".notdef"], glyphs[space] = TTGlyphPen(None).glyph(), TTGlyphPen(None).glyph()
    metrics[".notdef"] = (src["hmtx"][".notdef"][0], 0)
    space_width = int(round((across - gap) * per_pixel)) if across is not None else src["hmtx"][space][0]
    metrics[space] = (space_width, 0)
    for c in chars:
        L = letters[c]
        xmin = min(x for x, _ in L["coords"])
        g = Glyph()
        g.coordinates = GlyphCoordinates([(x - xmin + half, y) for x, y in L["coords"]])
        g.flags = bytearray(L["on"])
        g.endPtsOfContours = list(L["ends"])
        g.numberOfContours = len(L["ends"])
        g.program = ttProgram.Program()
        g.program.fromBytecode(b"")
        name = cmap[ord(c)]
        glyphs[name] = g
        xmax = max(x for x, _ in L["coords"]) - xmin + half
        metrics[name] = (xmax + half, half)
    fb = FontBuilder(src["head"].unitsPerEm, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({ord(" "): space, **{ord(c): cmap[ord(c)] for c in chars}})
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics(metrics)
    hh, os2 = src["hhea"], src["OS/2"]
    fb.setupHorizontalHeader(ascent=hh.ascent, descent=hh.descent, lineGap=hh.lineGap)
    original = src["name"].getDebugName(0)
    names = {
        "copyright": f"{original} Changed (c) 2026, {OURS}.",
        "familyName": prof.family,
        "styleName": "Regular",
        "uniqueFontIdentifier": f"{prof.family} Regular {VERSION}",
        "fullName": f"{prof.family} Regular",
        "version": f"Version {VERSION}",
        "psName": prof.ps_name,
        "manufacturer": OURS,
        "designer": f"{OURS}, {prof.after}; from TeX Gyre Heros (B. Jackowski, J. M. Nowacki)",
        "description": f"{prof.what}. Made from TeX Gyre Heros Bold {src['head'].fontRevision:.3f} "
                       "(thirdparty/fonts/tex-gyre, and CTAN fonts/tex-gyre): its letters of the Factory "
                       "title alone, each moved a little toward the console's "
                       "(tools/typeface/strokes/adapt_font.py), respaced and renamed.",
        "licenseDescription": f"This work is released under the GUST Font License; see {GUST}.",
        "licenseInfoURL": GUST,
    }
    fb.setupNameTable(names, mac=False)
    fb.setupOS2(sTypoAscender=os2.sTypoAscender, sTypoDescender=os2.sTypoDescender,
                sTypoLineGap=os2.sTypoLineGap, usWinAscent=os2.usWinAscent, usWinDescent=os2.usWinDescent,
                usWeightClass=400, fsSelection=0x40, achVendID="NONE", fsType=0)  # regular, as the others
    fb.setupPost()
    tt = fb.font
    tt["head"].fontRevision = float(VERSION)
    tt["head"].created = tt["head"].modified = prof.modified
    dest.mkdir(parents=True, exist_ok=True)
    out = dest / f"{prof.ps_name}.ttf"
    tt.recalcTimestamp = False
    tt.save(str(out))
    licence = ROOT / "thirdparty/fonts" / Path(prof.source).parent / "GUST-FONT-LICENSE.txt"
    shutil.copyfile(licence, dest / licence.name)
    check = TTFont(str(out))
    print(out, out.stat().st_size, "bytes,", len(check.getGlyphOrder()), "glyphs,",
          len(check.getBestCmap()), "characters")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--font", default="normal", choices=sorted(PROFILES), help="as stroke_fit.py's")
    ap.add_argument("--src", type=Path, default=None,
                    help="stroke_fit.py's output (Fitted-Regular.ttf, fit_report.json; default: the font's)")
    ap.add_argument("--dest", type=Path, default=ROOT / "thirdparty/fonts/rogue-letters")
    ap.add_argument("--strokes-only", action="store_true",
                    help="the message, names or menu font without the characters traced from Gemini's drawings (traced_glyphs.py): "
                         "the font a new tracing starts from")
    args = ap.parse_args()
    prof = PROFILES[args.font]
    if prof.source:
        from_source(args.font, args.dest)
        return
    FAMILY, PS_NAME = prof.family, prof.ps_name
    args.src = args.src or ROOT / "build/typeface/strokes" / prof.folder
    src = args.src / "Fitted-Regular.ttf"
    report = json.loads((args.src / "fit_report.json").read_text(encoding="utf-8"))
    tt = TTFont(str(src), recalcTimestamp=False)
    cmap = {}
    for table in tt["cmap"].tables:
        if table.isUnicode():
            cmap = table.cmap
            break
    if args.font in SOURCES:
        # Letters of words: the space too, which their words' fit lays out;
        # each letter with half the console's gap between letters each
        # side, a space the rest of the gap across it (the game then puts
        # each letter where the console's is).
        unicodes = sorted({ord(c) for c in report} | {ord(" ")})
        base = json.loads((HERE / prof.base).read_text(encoding="utf-8"))
        per_pixel = tt["head"].unitsPerEm / base["em_x"]  # font units a cell pixel
        gap, across = spacing(args.font)
        half = int(round(gap / 2 * per_pixel))
        glyf, hmtx = tt["glyf"], tt["hmtx"]
        for c, rep in report.items():
            g = glyf[rep["glyph"]]
            g.coordinates.translate((half - g.xMin, 0))
            g.recalcBounds(glyf)
            hmtx[rep["glyph"]] = (g.xMax + half, g.xMin)
        if across is not None:
            space = cmap[ord(" ")]
            hmtx[space] = (int(round((across - gap) * per_pixel)), hmtx[space][1])
    else:
        # The curly quotes the table weighs against the straight ones
        # (make_table's CURLY) are ours too, so it never picks Andika's.
        extra = {0x2019: cmap[ord("'")], 0x201D: cmap[ord('"')]}
        for table in tt["cmap"].tables:
            if table.isUnicode():
                table.cmap.update(extra)
        # The European text's accented letters and marks (accents.py).
        eur = args.src / "accents_report.json"
        eur = json.loads(eur.read_text(encoding="utf-8")) if eur.exists() else {}
        unicodes = sorted({ord(c) for c in report} | set(extra) | {ord(c) for c in eur})
    opts = subset.Options()
    opts.hinting = False
    opts.layout_features = []
    opts.name_IDs = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14]
    opts.drop_tables += ["Silt", "GDEF", "GPOS", "GSUB"]
    opts.glyph_names = True
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=unicodes)
    sub.subset(tt)
    if args.font == "menu" and not args.strokes_only:
        print("the message font's letters, wider, and the menus' own:", *menu_letters.apply(tt))
    elif args.font in traced_glyphs.TABLES and not args.strokes_only:
        # The characters traced from Gemini's drawings (traced_glyphs.py): the
        # strokes' glyphs replaced where they are, a glyph of a character's own
        # added at the end, so no glyph's index moves (the table names glyphs
        # by index).
        print("traced from Gemini's drawings:", traced_glyphs.apply(tt, traced_glyphs.TABLES[args.font]),
              "characters")

    andika_copyright = "Copyright (c) 2004-2022 SIL International (http://www.sil.org/)"
    names = {
        0: f"{andika_copyright}, with Reserved Font Names \"Andika\" and \"SIL\". "
           f"Copyright (c) 2026, {OURS}.",
        1: FAMILY,
        2: "Regular",
        3: f"{FAMILY} Regular {VERSION}",
        4: f"{FAMILY} Regular",
        5: f"Version {VERSION}",
        6: PS_NAME,
        8: OURS,
        9: f"{OURS}, {prof.after}; from Andika "
           f"(Victor Gaultney, Annie Olsen, Julie Remington, Don Collingsworth, Eric Hays, Becca Hirsbrunner)",
        10: prof.what,
    }
    name = tt["name"]
    for rec in list(name.names):
        if rec.nameID in (7, 11, 12):  # Andika's trademark line and SIL's addresses
            name.names.remove(rec)
        elif rec.nameID in names:
            rec.string = names[rec.nameID]
    for rec in name.names:
        if rec.nameID == 13:
            text = rec.toUnicode()
            rec.string = text.replace(
                "Copyright (c) 2004-2022 SIL International (http://www.sil.org/) with Reserved Font Names "
                "\"Andika\" and \"SIL\".",
                names[0])
    tt["OS/2"].achVendID = "NONE"
    # One style, Regular, and its weight and style bits say so too.
    tt["OS/2"].usWeightClass = 400
    tt["OS/2"].fsSelection = (tt["OS/2"].fsSelection & ~0b100001) | 0b1000000  # not italic nor bold: regular
    tt["head"].macStyle = 0
    tt["head"].fontRevision = float(VERSION)
    tt["head"].modified = prof.modified
    args.dest.mkdir(parents=True, exist_ok=True)
    out = args.dest / f"{PS_NAME}.ttf"
    if args.font == "menu":
        # The plain I of the words the console's artists drew without serifs.
        add_bar_i(tt)
        # The tilde only the menus' font has.
        add_tilde(tt)
    tt.save(str(out))
    # The licence goes with the fonts: Andika's, with our lines added (Rogue
    # Letters Digits', digits_font.py's, and Rogue Letters Registered's,
    # registered_font.py's, are the same licence: their lines too).
    ofl = (ROOT / "thirdparty/fonts/andika/OFL.txt").read_text(encoding="utf-8")
    head = ("Copyright (c) 2004-2022 SIL International  (http://www.sil.org/)\n"
            "with Reserved Font Names \"Andika\" and \"SIL\".\n")
    assert ofl.startswith(head), ofl[:200]
    ofl = (head + f"Copyright (c) 2026, {OURS}\n(Rogue Letters, Rogue Letters Menu and "
           "Rogue Letters Names, made from Andika).\n"
           "Copyright 2011 The Michroma Project Authors (https://github.com/googlefonts/Michroma-font)\n"
           f"Copyright (c) 2026, {OURS}\n(Rogue Letters Digits, made from Michroma, and "
           "Rogue Letters Registered, made\nfrom it and from Andika).\n" + ofl[len(head):])
    (args.dest / "OFL.txt").write_text(ofl, encoding="utf-8", newline="\n")
    check = TTFont(str(out))
    print(out, out.stat().st_size, "bytes,", len(check.getGlyphOrder()), "glyphs,",
          len(check.getBestCmap()), "characters")


if __name__ == "__main__":
    main()
