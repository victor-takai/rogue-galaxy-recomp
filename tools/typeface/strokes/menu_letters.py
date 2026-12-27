"""Rogue Letters Menu's letters from the message font's. The console's menu
font is its message font drawn narrower with heavier stems, so each character
the two fonts share is Rogue Letters' own outline (traced from Gemini's
drawings, traced_glyphs.py), its strokes WIDER cell pixels wider across; the
em across (make_table.HELD["menu"]) does the narrowing. The four the console
draws differently in its menus, t, l, m and w, are traced from a drawing
Gemini made of the menu font's own small letters (letters_rogue_menu.json).

build_font.py --font menu calls apply(), before the plain I and the tilde.
Each letter's ink keeps the middle and the advance of the strokes' glyph it
takes the place of: the places of the words drawn with this font
(letters_menu.json) are of those middles. ’ and ” share the glyphs of ' and "
here, which take the message font's upright ones, the menus' own.
"""
import math
from pathlib import Path

from fontTools.ttLib import TTFont

import traced_glyphs

MESSAGE = Path(__file__).resolve().parents[3] / "thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf"
# How much wider a stroke gets, in the menu cell's pixels, and that cell's
# pixels an em across and down (make_table.HELD["menu"]: change them together,
# as tilde.py's).
WIDER = 0.4
EM_X, EM_Y = 12.6, 19.25
SHARED = (0x2019, 0x201D)  # drawn by the glyphs of ' and "


def wider(contour, by, aspect):
    """A contour (points [x, y, on]) with each leg of its polygon moved `by`
    font units outward across: a steep one all of it, a level one none, so a
    bar keeps its thickness and a curve stays smooth. A point goes where its
    two moved legs meet, or by their mean where they are nearly in line.
    aspect: how much longer a unit down is than one across, on the screen."""
    points = [p for i, p in enumerate(contour) if p[:2] != contour[i - 1][:2]]
    n = len(points)
    legs, moves, level = [], [], []
    for i, (x, y, _) in enumerate(points):
        dx, dy = points[(i + 1) % n][0] - x, points[(i + 1) % n][1] - y
        # The ink is on the right of an outer contour (clockwise) and of a
        # hole's alike, so outward is to the left.
        across = -dy / math.hypot(dx / aspect, dy)
        legs.append((dx, dy))
        moves.append(max(-1.0, min(1.0, 1.5 * across)) * by)
        level.append(abs(dy) < 0.12 * abs(dx) / aspect)
    out = []
    for i, (x, y, on) in enumerate(points):
        (ax, ay), (bx, by_) = legs[i - 1], legs[i]
        a, b = moves[i - 1], moves[i]
        cross = ax * by_ - ay * bx
        nx, ny = x + (a + b) / 2, y
        if level[i - 1] != level[i]:
            nx = x + (b if level[i - 1] else a)
        elif not level[i] and abs(cross) >= 0.17 * math.hypot(ax, ay) * math.hypot(bx, by_):
            t = (b - a) * by_ / cross
            mx, my = a + t * ax, t * ay
            if math.hypot(mx, my) <= 2.5 * by:
                nx, ny = x + mx, y + my
        out.append([round(nx), round(ny), on])
    return out


def apply(tt, message=MESSAGE):
    """The message font's letters, wider, into a built menu font of the
    strokes, then the menus' own four. Returns how many of each."""
    src = TTFont(str(message))
    upem = tt["head"].unitsPerEm
    if src["head"].unitsPerEm != upem:
        raise SystemExit(f"{message}: in {src['head'].unitsPerEm} units an em, the menu font in {upem}")
    theirs, ours = src.getBestCmap(), tt.getBestCmap()
    glyf, hmtx = tt["glyf"], tt["hmtx"]
    by = WIDER / 2 * upem / EM_X
    done = set()
    for code, name in sorted(ours.items()):
        if code not in theirs or code in SHARED or name in done:
            continue
        contours = traced_glyphs.glyph_points(src["glyf"][theirs[code]], src["glyf"])
        if not contours:
            continue  # the space
        done.add(name)
        contours = [wider(c, by, EM_Y / EM_X) for c in contours]
        old = glyf[name]
        old.recalcBounds(glyf)
        xs = [x for c in contours for x, _, _ in c]
        move = round((old.xMin + old.xMax) / 2 - (min(xs) + max(xs)) / 2)
        glyph = traced_glyphs.make_glyph([[[x + move, y, on] for x, y, on in c] for c in contours], glyf)
        glyf[name] = glyph
        hmtx[name] = (hmtx[name][0], glyph.xMin)
    return len(done), traced_glyphs.apply(tt, traced_glyphs.TABLES["menu"])
