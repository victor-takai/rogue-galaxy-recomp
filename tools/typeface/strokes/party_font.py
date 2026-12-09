"""Rogue Letters Party: the letters of the members' names in the menus
(menu_pt_b_EN.img: Jaster, Lilika, Deego, Jupis, Simon, Zegram, Kisala,
Steve, Hooded Man), on the console a grotesque of the heaviest weight,
slanted, a large capital and small capitals after it, its J under a bar.

The font is Archivo Black (the SIL Open Font License,
thirdparty/fonts/archivo-black), a free grotesque of that weight: the
names' letters taken from the console's drawing and stood upright
overlap its capitals as they do Arial Black's or Franklin
Gothic Heavy's (0.78 of 1; Andika Bold's and TeX Gyre Heros Bold's, lighter
by two weights, 0.69 and 0.70: ten rounds of letters redrawn by hand over
Andika Bold never met the console's, the user, 2026-12-02). Its capitals
with lighter level strokes and heavier upright ones, as the console's
(THIN, WIDE); five letters kept from the font before it (K, and the small
k, r, a and m: Andika Bold's K, k and r, the a and m drawn here), and the
capital M that small m at the capitals' height; the small
capitals (the lower-case letters' places: a name is
written "Jaster") its capitals at 12/14 of their size, as the console's
are; the J with a bar over its stem (BAR). Only the letters kept, renamed.
The table slants it (pieces.WORDS' "i").

    python -I tools/typeface/strokes/party_font.py [--out FILE.ttf]

Needs fontTools and skia-pathops.
"""
import argparse
import math
import site
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

import pathops  # noqa: E402
from fontTools import subset  # noqa: E402
from fontTools.pens.areaPen import AreaPen  # noqa: E402
from fontTools.pens.cu2quPen import Cu2QuPen  # noqa: E402
from fontTools.pens.reverseContourPen import ReverseContourPen  # noqa: E402
from fontTools.pens.ttGlyphPen import TTGlyphPen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "thirdparty/fonts/archivo-black/ArchivoBlack-Regular.ttf"
OUT = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersParty-Regular.ttf"
FAMILY, PS_NAME = "Rogue Letters Party", "RogueLettersParty-Regular"
MODIFIED = 3879057600  # 2026-12-02 12:00:00, seconds since 1904: the same source builds the same file

# The small capitals' height against the capitals' (the console's: 12
# pixels beside 14).
SMALL = 12 / 14
# The J's bar, in the capitals' height: the console's is 2 pixels of 14
# thick and reaches, the letter upright, 4 pixels left of the stem and 2.8
# right of it (a stem of 4).
BAR = {"thick": 2 / 14, "left": 4.4 / 14, "right": 3.2 / 14}
# The console's level strokes are half as thick as its upright ones (an E's
# arms 2 pixels, its stem 4: its counters open, an S's bars light and its
# middle heavy); Archivo Black's are about alike (its E "muito mais gordo,
# quase nao tem espaço nos buracos", its S's counters small, the user,
# 2026-12-02). So every capital is drawn with its level strokes THIN of the
# capitals' height thinner at each edge (the letters as tall as before) and
# its upright strokes WIDE of it wider at each side.
THIN = 0.052
WIDE = 0.018
# The V's hollow ends this far up the letter (the console's: over half way;
# Archivo Black's reaches near the foot: "o V deve ter o vão mais para
# cima"), and the T's bar reaches this much of the capitals' height farther
# each side ("a linha horizontal do T e o J deve ser levemente mais larga").
V_FILLED = 0.5
T_LONGER = 0.035
# The S (the user, 2026-12-02, with the console's drawn over in red: wider
# hollows, lighter ends, the middle the heavy part, and curves all the way):
# Archivo Black's S with its edge drawn in all round, by S_THIN of the
# capitals' height up and down and S_NARROW sideways, then made as large as
# it was. One even move of the edge, so its curves stay curves (the level
# and upright moves made apart, as the other letters', left facets and
# corners on it).
S_SHAPE = (0.052, 0.045)
# Four letters the user kept as they were before Archivo Black ("o A / o K /
# o M / o R anterior era melhor", 2026-12-02): Andika Bold's K, small K and
# small R (thirdparty/fonts/andika, the same licence), and the small A and M
# drawn here after the console's (in Andika's units: small capitals 1221
# high). Each heavier than drawn, to stand beside Archivo Black's: its
# upright edges out by KEPT_WIDER of the capitals' height, and its edge all
# round by KEPT_HEAVIER.
ANDIKA = ROOT / "thirdparty/fonts/andika/Andika-Bold.ttf"
ANDIKA_CAP, ANDIKA_SMALL = 1460, 1221
KEPT_WIDER = 0.035
KEPT_HEAVIER = 0.008
# The small A lighter than the other three: its hollow as large as the one
# the user approved ("o A ta com vao menor mesmo, corrija").
A_WIDER = 0.024
A_HEAVIER = 0.004
# The small R's hollow larger ("o vão/buraco do R também deve ser maior",
# the user, 2026-12-02): its edge moved into the letter by this much of the
# capitals' height all round, the outside of the letter as it was.
R_HOLLOW = 0.016
# The P's hollow wider ("o P do Jupis nao deveria ter o buraco mais
# grande?", the user, 2026-12-06: Archivo Black's, with the upright strokes
# widened, came out a slit): its edge moved into the letter sideways by this
# much of the capitals' height, the hollow as tall as it was. Picked by the
# user from the game's own drawing of "Jupis" at 0, 0.05, 0.08, 0.12 and
# 0.16 (the last two lower as well: "gigantesco"). Its right side round,
# as the letter's outside is ("seria mais arredondado na barriga do
# buraco"; of square corners, half round and all round, the user took all
# round): P_ROUND of the largest radius the hollow's box takes.
P_HOLLOW = 0.05
P_ROUND = 1.0
# The L, the I and the T keep Archivo Black's own stem ("o L nao ta grosso
# demais na linha vertical?", then "sim, afine o i e o t", the user,
# 2026-12-02): no WIDE for them.
PLAIN_STEM = "LIT"
# The small A as the console's slanted one, drawn upright: its right leg,
# three pixels wide, stands upright once slanted (so it leans left here) and
# carries the flat top; the left leg, two pixels wide, runs from the foot up
# to that top; the bar low and the counter large, toward the left leg.
SMALL_A = [[(40, 0), (660, 1221), (990, 1221), (1360, 0), (1050, 0), (958, 305), (395, 305), (240, 0)],
           [(471, 455), (912, 455), (747, 999)]]
# The small M: upright stems, and a V between their tops that stops over
# the baseline (the console's ends above it; a little higher still, the user,
# 2026-12-02: "subindo a linha que separa os primeiros traços no meio").
SMALL_M = [[(140, 0), (140, 1221), (480, 1221), (860, 540), (1240, 1221), (1580, 1221), (1580, 0), (1300, 0),
            (1300, 880), (1000, 260), (720, 260), (420, 880), (420, 0)]]


def path_of(glyphs, name):
    path = pathops.Path()
    glyphs[name].draw(path.getPen())
    return path


def drawn(path):
    """A skia path as a TrueType glyph (its outer contours clockwise)."""
    area = AreaPen()
    path.draw(area)
    pen = TTGlyphPen(None)
    target = ReverseContourPen(pen) if area.value > 0 else pen
    path.draw(Cu2QuPen(target, max_err=0.5, reverse_direction=False))
    return pen.glyph()


def edge_band(path, by):
    """The band `by` each side of a path's edge."""
    band = pathops.Path()
    path.draw(band.getPen())
    band.stroke(2 * by, pathops.LineCap.ROUND_CAP, pathops.LineJoin.ROUND_JOIN, 4.0)
    band.convertConicsToQuads(0.25)
    band.simplify(fix_winding=True, keep_starting_points=False)
    return band


SHORT = 3.0


def points_moved(path, across, down, hollows=False):
    """A path with its upright edges moved out by `across` and its level
    ones by `down` (less than nothing draws them in), and a leaning one by
    both: every point of the outline goes where its two sides, each moved
    so, meet. The curves keep their points, so they stay
    curves (the edge moved by strokes in a space stretched one way left
    facets on the round letters' sides). With `hollows`, only the rings
    round a hollow move."""
    glyph = drawn(path)
    points = list(glyph.coordinates)
    out, start = [], 0
    for end in glyph.endPtsOfContours:
        ring = points[start:end + 1]
        start = end + 1
        # drawn() turns the outer rings clockwise: a hollow's goes the other way.
        turn = sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(ring, ring[1:] + ring[:1]))
        if hollows and turn < 0:
            out.append(ring)
            continue
        lines = []
        for i, (x0, y0) in enumerate(ring):
            x1, y1 = ring[(i + 1) % len(ring)]
            long = ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
            if long < SHORT:
                # A side this short has no direction worth following.
                lines.append(None)
                continue
            # Out of the ink: the left of the way round (drawn() keeps the
            # ink on the right).
            nx, ny = -(y1 - y0) / long, (x1 - x0) / long
            # The side goes `across` sideways and `down` up or down, whole: what
            # that moves it along its own normal.
            by = across * abs(nx) + down * abs(ny)
            lines.append((x0 + nx * by, y0 + ny * by, x1 - x0, y1 - y0, nx * by, ny * by))
        moved = []
        for i, (x, y) in enumerate(ring):
            # The side before it and the one after, short ones passed over.
            j = i - 1
            while lines[j] is None:
                j -= 1
            k = i
            while lines[k % len(ring)] is None:
                k += 1
            ax, ay, adx, ady, aox, aoy = lines[j]
            bx, by_, bdx, bdy, box_, boy = lines[k % len(ring)]
            cross = adx * bdy - ady * bdx
            if abs(cross) <= 0.05 * (adx * adx + ady * ady) ** 0.5 * (bdx * bdx + bdy * bdy) ** 0.5:
                # On one line with its neighbours: placed after them, below.
                moved.append(None)
                continue
            t = ((bx - ax) * bdy - (by_ - ay) * bdx) / cross
            px, py = ax + adx * t, ay + ady * t
            # A corner sharper than this would reach too far.
            if (px - x) ** 2 + (py - y) ** 2 > 16 * max(across * across, down * down, 1.0):
                px, py = x + (aox + box_) / 2, y + (aoy + boy) / 2
            moved.append((px, py))
        if all(p is None for p in moved):
            raise SystemExit("points_moved: an outline with no corner")
        # A point on one line with its neighbours keeps its place between
        # the corners either side of it (moved along its side's normal it
        # would slide along the line, and the curve through it change).
        for i, p in enumerate(moved):
            if p is not None:
                continue
            j = i - 1
            while moved[j] is None or isinstance(moved[j], list):
                j -= 1
            k = i + 1
            while moved[k % len(ring)] is None or isinstance(moved[k % len(ring)], list):
                k += 1
            (x0, y0), (x1, y1), (x, y) = ring[j], ring[k % len(ring)], ring[i]
            span = (x1 - x0) ** 2 + (y1 - y0) ** 2
            at = ((x - x0) * (x1 - x0) + (y - y0) * (y1 - y0)) / span if span else 0.5
            (m0x, m0y), (m1x, m1y) = moved[j], moved[k % len(ring)]
            moved[i] = [m0x + (m1x - m0x) * at, m0y + (m1y - m0y) * at]
        out.append([tuple(p) for p in moved])
    flat = [p for ring in out for p in ring]
    glyph.coordinates = type(glyph.coordinates)(flat)
    result = pathops.Path()
    glyph.draw(result.getPen(), None)
    result.simplify(fix_winding=True, keep_starting_points=False)
    return result


def contrasted(path, high, thin, wide):
    """A letter `high` tall with lighter level strokes and heavier upright
    ones: each level edge drawn in by `thin` and each upright one moved out
    by `wide`, then the letter made as tall as it was."""
    return points_moved(path, wide, -thin).transform(1, 0, 0, high / (high - 2 * thin), 0,
                                                     -thin * high / (high - 2 * thin))


def s_shaped(path, cap, thin, narrow):
    """The S: see S_SHAPE."""
    x0, y0, x1, y1 = path.bounds
    k = thin / narrow
    wide = path.transform(k, 0, 0, 1, 0, 0)
    worn = pathops.op(wide, edge_band(wide, thin * cap), pathops.PathOp.DIFFERENCE)
    worn.simplify(fix_winding=True, keep_starting_points=False)
    worn = worn.transform(1 / k, 0, 0, 1, 0, 0)
    w0, v0, w1, v1 = worn.bounds
    sx, sy = (x1 - x0) / (w1 - w0), (y1 - y0) / (v1 - v0)
    return worn.transform(sx, 0, 0, sy, x0 - w0 * sx, y0 - v0 * sy)


def box(x0, y0, x1, y1):
    path = pathops.Path()
    path.moveTo(x0, y0)
    path.lineTo(x1, y0)
    path.lineTo(x1, y1)
    path.lineTo(x0, y1)
    path.close()
    return path


def shaped(c, path, high, cap):
    """The changes a letter takes whatever its size: the V's hollow filled
    from its foot up, the T's bar longer."""
    x0, _, x1, _ = path.bounds
    if c == "V":
        # Between its legs, from the foot up to the level.
        level = V_FILLED * high
        a0, a1 = stem_of(path, level)
        f0, f1 = stem_of(path, 2.0)
        fill = pathops.Path()
        fill.moveTo(f0, 0)
        fill.lineTo(f1, 0)
        fill.lineTo(a1, level)
        fill.lineTo(a0, level)
        fill.close()
        path = pathops.op(path, fill, pathops.PathOp.UNION)
    if c == "T":
        # Its bar's own thickness, read at the bar's left end.
        probe = pathops.op(path, box(x0, 0, x0 + 4, high), pathops.PathOp.INTERSECTION)
        _, y0, _, y1 = probe.bounds
        path = pathops.op(path, box(x0 - T_LONGER * cap, y0, x1 + T_LONGER * cap, y1), pathops.PathOp.UNION)
    path.simplify(fix_winding=True, keep_starting_points=False)
    return path


def p_rounded(path, share):
    """The P with its hollow's right side round: the hollow's box kept, its two right corners turned by `share` of
    the largest radius the box takes (half its height, or its width)."""
    parts = sorted(path.contours, key=lambda c: (c.bounds[2] - c.bounds[0]) * (c.bounds[3] - c.bounds[1]))
    x0, y0, x1, y1 = parts[0].bounds
    r = share * min((y1 - y0) / 2.0, x1 - x0)
    points = [(x0, y0), (x1 - r, y0)]
    points += [(x1 - r + r * math.sin(t), y0 + r - r * math.cos(t)) for t in (math.pi / 2 * k / 8 for k in range(1, 9))]
    points += [(x1 - r + r * math.cos(t), y1 - r + r * math.sin(t)) for t in (math.pi / 2 * k / 8 for k in range(0, 9))]
    points += [(x0, y1)]
    outer = pathops.Path()
    for part in parts[1:]:
        outer.addPath(part)
    out = pathops.op(outer, polygons([points]), pathops.PathOp.DIFFERENCE)
    out.simplify(fix_winding=True, keep_starting_points=False)
    return out


def to_height(path, high):
    """A path stretched or squeezed up and down to stand from the baseline
    to `high`."""
    _, y0, _, y1 = path.bounds
    tall = high / (y1 - y0)
    return path.transform(1, 0, 0, tall, 0, -y0 * tall)


def polygons(contours):
    path = pathops.Path()
    for contour in contours:
        path.moveTo(*contour[0])
        for point in contour[1:]:
            path.lineTo(*point)
        path.close()
    path.simplify(fix_winding=True, keep_starting_points=False)
    return path


def stem_of(path, at):
    """The left and right of a glyph's ink on the level `at` (its stem's,
    where the level crosses it once)."""
    band = pathops.Path()
    lo, hi = path.bounds[0] - 10, path.bounds[2] + 10
    band.moveTo(lo, at - 1)
    band.lineTo(hi, at - 1)
    band.lineTo(hi, at + 1)
    band.lineTo(lo, at + 1)
    band.close()
    cut = pathops.op(path, band, pathops.PathOp.INTERSECTION)
    return cut.bounds[0], cut.bounds[2]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=str(OUT))
    a = ap.parse_args()
    font = TTFont(str(SOURCE), recalcTimestamp=False)
    options = subset.Options()
    options.layout_features = []
    options.glyph_names = True
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 10, 13, 14, 16, 17]
    options.notdef_outline = True
    options.hinting = False
    sub = subset.Subsetter(options)
    sub.populate(unicodes=[0x20, *range(0x41, 0x5B), *range(0x61, 0x7B)])
    sub.subset(font)
    glyphs = font.getGlyphSet()
    cmap = font.getBestCmap()
    glyf, hmtx = font["glyf"], font["hmtx"]
    cap = font["OS/2"].sCapHeight
    plain = {c: path_of(glyphs, cmap[ord(c)]) for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"}
    for path in plain.values():
        path.simplify(fix_winding=True, keep_starting_points=False)
    low = cap * SMALL
    capitals = {c: shaped(c, s_shaped(path, cap, *S_SHAPE) if c == "S" else
                          contrasted(path, cap, THIN * cap, 0.0 if c in PLAIN_STEM else WIDE * cap), cap, cap) for c, path in plain.items()}
    # The P's hollow wider and round (P_HOLLOW, P_ROUND).
    capitals["P"] = points_moved(capitals["P"], -P_HOLLOW * cap, 0.0, hollows=True)
    capitals["P"] = p_rounded(capitals["P"], P_ROUND)
    # The small capitals: the capitals smaller, each the same letter at two
    # sizes ("porque o S do Jaster é diferente do S do Simon e Steve? é pra
    # ser a mesma letra", the user, 2026-12-02; made with strokes as heavy as
    # the capitals' their hollows closed, the E's too).
    smalls = {c: path.transform(SMALL, 0, 0, SMALL, 0, 0) for c, path in capitals.items()}
    # The J under its bar (the capital; the small one likewise, at its size):
    # the bar's top the letter's, over the stem.
    reach = {}
    for letters, high in ((capitals, cap), (smalls, low)):
        left, right = stem_of(letters["J"], high * 0.7)
        x0, x1 = left - BAR["left"] * high, right + BAR["right"] * high
        if high == cap:
            letters["J"] = pathops.op(letters["J"], box(x0, high - BAR["thick"] * cap, x1, high), pathops.PathOp.UNION)
            letters["J"].simplify(fix_winding=True, keep_starting_points=False)
            smalls["J"] = letters["J"].transform(SMALL, 0, 0, SMALL, 0, 0)
        reach[high] = (x0, x1)
    for c in plain:
        upper, lower = cmap[ord(c)], cmap[ord(c.lower())]
        advance, _ = hmtx[upper]
        for name, path, high, scale in ((upper, capitals[c], cap, 1.0), (lower, smalls[c], low, SMALL)):
            wide = advance * scale
            if c == "J":
                # Room for the bar each side.
                x0, x1 = reach[high]
                move = max(0.0, 40 - x0)
                path = path.transform(1, 0, 0, 1, move, 0)
                wide = max(wide + move, x1 + move + 40)
            glyf[name] = drawn(path)
            glyf[name].recalcBounds(glyf)
            hmtx[name] = (round(wide), glyf[name].xMin)
    # The five letters kept: put at this font's sizes.
    andika = TTFont(str(ANDIKA))
    theirs = andika.getGlyphSet()
    big, small = cap / ANDIKA_CAP, cap * SMALL / ANDIKA_SMALL
    kept = {cmap[ord("K")]: (path_of(theirs, "K"), andika["hmtx"]["K"][0], big),
            cmap[ord("k")]: (path_of(theirs, "k.sc"), andika["hmtx"]["k.sc"][0], small),
            cmap[ord("r")]: (path_of(theirs, "r.sc"), andika["hmtx"]["r.sc"][0], small),
            cmap[ord("a")]: (polygons(SMALL_A), 1380, small),
            cmap[ord("m")]: (polygons(SMALL_M), 1720, small)}
    made = {}
    for name, (path, advance, scale) in kept.items():
        path.simplify(fix_winding=True, keep_starting_points=False)
        wider, more = (A_WIDER, A_HEAVIER) if name == cmap[ord("a")] else (KEPT_WIDER, KEPT_HEAVIER)
        path = points_moved(path.transform(scale, 0, 0, scale, 0, 0), (wider + more) * cap, more * cap)
        if name == cmap[ord("r")]:
            path = points_moved(path, -R_HOLLOW * cap, -R_HOLLOW * cap, hollows=True)
        if name != cmap[ord("a")]:
            # As tall as the letters beside it, its foot on the baseline:
            # made heavier all round, it reached 6 past their height above
            # and below, a pixel at 4x (the M's first, "o M não tá alto
            # demais?", then the K's, k's, r's and m's, the user,
            # 2026-12-09). The small A, 3 past, is left as it was.
            path = to_height(path, cap if name == cmap[ord("K")] else low)
        made[name] = (path, advance * scale)
        glyf[name] = drawn(path)
        glyf[name].recalcBounds(glyf)
        hmtx[name] = (round(advance * scale), glyf[name].xMin)
    # The capital M: the small one at the capitals' size, its V down near
    # the foot as the console's capital's is ("o M do Hooded Man não é o
    # mesmo M do Simon", then "o meio do M tá diferente", the user,
    # 2026-12-09: Archivo Black's M, its V ending half way up, beside the
    # small M drawn here). The same letter at two sizes, as the S's, as tall
    # as the other capitals.
    path, advance = made[cmap[ord("m")]]
    path = to_height(path.transform(1 / SMALL, 0, 0, 1 / SMALL, 0, 0), cap)
    upper = cmap[ord("M")]
    glyf[upper] = drawn(path)
    glyf[upper].recalcBounds(glyf)
    hmtx[upper] = (round(advance / SMALL), glyf[upper].xMin)
    for table in ("fpgm", "prep", "cvt ", "hdmx", "VDMX", "LTSH", "DSIG", "gasp", "kern", "GPOS", "GSUB", "GDEF"):
        if table in font:
            del font[table]
    what = ("The members' names of Rogue Galaxy Recompiled's menus: Archivo Black's capitals, its small capitals "
            "those capitals smaller, its J under a bar, after the PlayStation 2 game's; its K and its small K and R "
            "are Andika Bold's, Copyright (c) 2004-2022 SIL International, under the same licence; its small A and "
            "M, and its capital M, are drawn after the game's. The original: "
            "Archivo Black, github.com/Omnibus-Type/ArchivoBlack")
    text = {1: FAMILY, 2: "Regular", 3: PS_NAME, 4: FAMILY, 6: PS_NAME, 16: FAMILY, 17: "Regular"}
    for record in font["name"].names:
        if record.nameID == 0:
            record.string = record.toUnicode() + " Changed (c) 2026, the Rogue Galaxy Recompiled contributors."
        elif record.nameID in text:
            record.string = text[record.nameID]
    for platform in sorted({(r.platformID, r.platEncID, r.langID) for r in font["name"].names}):
        font["name"].setName(what, 10, *platform)
    font["head"].modified = MODIFIED
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    font.save(a.out)
    print(a.out, Path(a.out).stat().st_size, "bytes,", len(font.getGlyphOrder()), "glyphs")


if __name__ == "__main__":
    main()
