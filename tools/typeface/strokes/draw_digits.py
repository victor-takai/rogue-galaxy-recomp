"""Rogue Letters Digits' ten digits, drawn: one pen for all, its paths set by
the console's save files' digits, the largest the menus draw, in their
pixels (10 across, the 1 6 and the 5 9; 15 down, y down). Level strokes
2.6 pixels thick, upright ones 2.4; the corners a little squarer than a
circle's. The belly of the 5, the 6 and the 9 leaves the stem in an arc, a
small notch between the two, as the console's does.

Writes them into letters_digits.json, each at its own advance's middle; the
slash there, traced from a drawing, is left as it is. digits_font.py puts
the file into the font. Needs skia-pathops.

    python -I tools/typeface/strokes/draw_digits.py [--out FILE.json]
"""
import argparse
import json
import math
import site
import sys
from pathlib import Path

sys.path.append(site.getusersitepackages())
import pathops  # noqa: E402
from fontTools.pens.cu2quPen import Cu2QuPen  # noqa: E402
from fontTools.pens.ttGlyphPen import TTGlyphPen  # noqa: E402

TABLE = Path(__file__).resolve().parent / "letters_digits.json"
# Font units a console pixel, across and down, and the digits' height.
UNIT_X, UNIT_Y, TOP = 183.2064, 102.4, 1536
# The drawing is made this much larger: skia's strokes are too coarse at a pixel a unit.
SCALE = 256.0
LEVEL, UPRIGHT = 2.6, 2.4
RATIO = LEVEL / UPRIGHT
# The corners' radius along the pen's middle, and their handles over a circle's.
CORNER, SQUARER = 2.7, 1.25
# The arc in which a belly leaves its stem: across, down, its handles.
ARC_X, ARC_Y, ARC_HANDLE = 2.6, 2.4, 0.55
WIDTH = {"1": 6, "5": 9}
# The pen's middle at the left, the top, the right and the bottom of a digit.
L, T, E, B = UPRIGHT / 2, LEVEL / 2, 10 - UPRIGHT / 2, 15 - LEVEL / 2


def line(path, points, closed=False):
    """A polyline into path; a vertex (x, y, r) rounded by r."""
    points = [tuple(v * SCALE for v in p) for p in points]
    n = len(points)

    def corner(i):
        x, y, r = (*points[i], 0)[:3]
        if not r or (not closed and i in (0, n - 1)):
            return (x, y), (x, y), None
        (ax, ay), (bx, by) = points[i - 1][:2], points[(i + 1) % n][:2]
        la, lb = math.hypot(ax - x, ay - y), math.hypot(bx - x, by - y)
        ux, uy, wx, wy = (ax - x) / la, (ay - y) / la, (bx - x) / lb, (by - y) / lb
        turn = math.pi - math.acos(max(-1.0, min(1.0, ux * wx + uy * wy)))
        t = min(r * math.tan(turn / 2), la, lb)
        k = min(4 / 3 * math.tan(turn / 4) * t / math.tan(turn / 2) * SQUARER, t * 0.95)
        s, e = (x + ux * t, y + uy * t), (x + wx * t, y + wy * t)
        return s, e, ((s[0] - ux * k, s[1] - uy * k), (e[0] - wx * k, e[1] - wy * k))

    path.moveTo(*corner(0)[1])
    for i in list(range(1, n)) + ([0] if closed else []):
        s, e, c = corner(i)
        path.lineTo(*s)
        if c:
            path.cubicTo(*c[0], *c[1], *e)
    if closed:
        path.close()


def mapped(path, f):
    out = pathops.Path()
    pen = out.getPen()
    for op, points in path.segments:
        getattr(pen, op)(*[f(p) for p in points])
    return out


def stroked(path):
    """The path stroked, LEVEL thick level and UPRIGHT upright: drawn with x
    widened by their ratio, and narrowed back."""
    path.stroke(LEVEL * SCALE, pathops.LineCap.BUTT_CAP, pathops.LineJoin.MITER_JOIN, 4)
    path.simplify(fix_winding=True)
    return mapped(path, lambda p: (p[0] / RATIO, p[1]))


def pen(points, closed=False):
    path = pathops.Path()
    line(path, [(p[0] * RATIO, *p[1:]) for p in points], closed)
    return stroked(path)


def belly(right, middle, bottom, end, shoulder):
    """The belly of the 5 and the 6: from the stem up in an arc to the middle
    bar, down the right side and back along the bottom, up to end."""
    left = L + 0.03  # off the stem's own edges: skia's union breaks on edges that lie on each other
    path, rest = pathops.Path(), pathops.Path()
    line(rest, [((left + ARC_X) * RATIO, middle), (right * RATIO, middle, shoulder), (right * RATIO, bottom, CORNER),
                (left * RATIO, bottom, CORNER), (left * RATIO, end)])

    def at(x, y):
        return x * RATIO * SCALE, y * SCALE

    path.moveTo(*at(left, middle + ARC_Y))
    path.cubicTo(*at(left, middle + ARC_Y * (1 - ARC_HANDLE)), *at(left + ARC_X * (1 - ARC_HANDLE), middle),
                 *at(left + ARC_X, middle))
    out = path.getPen()
    for op, points in list(rest.segments)[1:]:
        if op != "endPath":
            getattr(out, op)(*points)
    out.endPath()
    return stroked(path)


def polygon(points):
    path = pathops.Path()
    line(path, points, True)
    return path


def union(a, b):
    return pathops.op(a, b, pathops.PathOp.UNION, fix_winding=True)


def snapped(path, width):
    """The points belly()'s small offset left beside the digit's sides and the
    stems' inner edges, put on them."""
    def f(p):
        x, y = p[0] / SCALE, p[1] / SCALE
        for side in (0, UPRIGHT, width - UPRIGHT, width):
            x = side if abs(x - side) < 0.05 else x
        for side in (0, 15):
            y = side if abs(y - side) < 0.05 else y
        return x * SCALE, y * SCALE
    out = mapped(path, f)
    out.simplify(fix_winding=True)
    return out


def digits():
    c, waist = CORNER, CORNER - 0.3
    six = union(belly(E - 0.03, 6.55, B - 0.03, 8.6, c), pen([(L, 11), (L, T, c), (E, T, c), (E, 4.6)]))
    nine = mapped(six, lambda p: (10 * SCALE - p[0], 15 * SCALE - p[1]))
    stem = 6 - LEVEL - 0.25
    return {
        "0": pen([(L, T, c), (E, T, c), (E, B, c), (L, B, c)], True),
        "1": polygon([(0, 0), (6, 0), (6, 15), (stem, 15), (stem, LEVEL + 0.2), (0, LEVEL + 0.2)]),
        "2": pen([(L, 5.4), (L, T, c), (E, T, c), (E, 6.95, 1.9), (L, 9.75, 1.9), (L, B), (10, B)]),
        "3": union(pen([(L, 4.9), (L, T, c), (E, T, c), (E, 7.25, waist), (2.4, 7.25)]),
                   pen([(2.4, 7.25), (E, 7.25, waist), (E, B, c), (L, B, c), (L, 9.9)])),
        "4": pathops.op(polygon([(6.9, 0), (9.45, 0), (9.45, 9.25), (10.05, 9.25), (10.05, 12), (9.45, 12), (9.45, 15),
                                 (6.95, 15), (6.95, 12), (0, 12), (0, 9.45)]),
                        polygon([(6.95, 4.35, 0.15), (6.95, 9.25, 0.15), (3.1, 9.25, 0.15)]),
                        pathops.PathOp.DIFFERENCE, fix_winding=True),
        "5": snapped(union(pen([(9, T), (L, T), (L, 8.8)]), belly(9 - UPRIGHT / 2, 6.35, B, 10.4, 2.4)), 9),
        "6": snapped(six, 10),
        "7": polygon([(0, 0), (10, 0), (10, 2.2, 0.8), (3.85, 15), (0.85, 15), (6.45, LEVEL + 0.3), (0, LEVEL + 0.3)]),
        "8": union(pen([(L, T, c), (E, T, c), (E, 7.35, waist), (L, 7.35, waist)], True),
                   pen([(L, 7.35, waist), (E, 7.35, waist), (E, B, c), (L, B, c)], True)),
        "9": snapped(nine, 10),
    }


def contours(path, left):
    """The path's contours in font units, on the baseline, the outer ones clockwise as TrueType's are."""
    glyph_pen = TTGlyphPen(None)
    quadratic = Cu2QuPen(glyph_pen, 1.0)
    for op, points in path.segments:
        getattr(quadratic, op)(*[(left + x / SCALE * UNIT_X, TOP - y / SCALE * UNIT_Y) for x, y in points])
    glyph = glyph_pen.glyph()
    out, start = [], 0
    for end in glyph.endPtsOfContours:
        out.append([[round(glyph.coordinates[i][0]), round(glyph.coordinates[i][1]), glyph.flags[i] & 1]
                    for i in range(start, end + 1)])
        start = end + 1
    areas = [sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(c, c[1:] + c[:1])) for c in out]
    return [c[::-1] for c in out] if max(areas, key=abs) > 0 else out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=Path, default=TABLE)
    args = ap.parse_args()
    data = json.loads(TABLE.read_text(encoding="utf-8"))
    for ch, path in digits().items():
        width = data["letters"][ch]["width"]
        data["letters"][ch]["contours"] = contours(path, width / 2 - WIDTH.get(ch, 10) / 2 * UNIT_X)
    rows = ",\n".join(f"  {json.dumps(ch)}: {json.dumps(letter, separators=(',', ':'))}"
                      for ch, letter in sorted(data["letters"].items()))
    head = json.dumps({k: v for k, v in data.items() if k != "letters"}, ensure_ascii=False)
    args.out.write_text(f'{head[:-1]},\n "letters": {{\n{rows}\n }}\n}}\n', encoding="utf-8", newline="\n")
    print(args.out)


if __name__ == "__main__":
    main()
