"""A picture word's letters traced from a sharp drawing of it, in place of
moving a typeface's toward the console's pixels (adapt_word.py): the
drawing (white letters on black, made elsewhere from the console's word,
never in the repository) vectorized with potrace, each letter put on the
console's word at the drawing's own proportions, its height the console
word's (or, with --texel, at the drawing's own size: for one drawn from the
console's word enlarged whose ink came out taller than its rows). It writes the same letters' file as adapt_word.py (the letters in
font units, upright, their places), which battle_font.py makes the font
from and the table places (pieces.py's pens=).

The battle's "Hits!" (2026-12-09): the user found a drawing of it by
Antigravity's image-generator (Gemini), given the console's word, closer
than the typeface moved to the console's pixels ("parece que o hits do
gemini faz mais talvez sentido").

    python -I tools/typeface/strokes/trace_word.py --word Suggestions --drawing DRAWING.jpg
        --out tools/typeface/strokes/letters_suggestions.json

The drawing's letters are its ink's parts: a part above or below another
(an i's dot, an exclamation mark's) is the same letter, and the letters
must come out as many as the word's (no two touching). A letter that comes
twice keeps its first drawing. Needs numpy, Pillow, fontTools and potracer
(pip install potracer).
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
import potrace
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from PIL import Image, ImageFilter

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import pieces  # noqa: E402

UNITS = 1000
# The cap height in font units: the word's top to its baseline.
CAP = 720
# Two parts are one letter when this share of the narrower one's columns
# are the other's too.
OVERLAP = 0.4


def parts(ink):
    """The ink's 8-connected parts: (rows, columns) of each."""
    seen = np.zeros(ink.shape, bool)
    h, w = ink.shape
    found = []
    for y0, x0 in zip(*np.nonzero(ink)):
        if seen[y0, x0]:
            continue
        stack, ys, xs = [(y0, x0)], [], []
        seen[y0, x0] = True
        while stack:
            y, x = stack.pop()
            ys.append(y)
            xs.append(x)
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    v, u = y + dy, x + dx
                    if 0 <= v < h and 0 <= u < w and ink[v, u] and not seen[v, u]:
                        seen[v, u] = True
                        stack.append((v, u))
        found.append((np.array(ys), np.array(xs)))
    return found


def letters_of(ink, count):
    """The drawing's letters, left to right: its parts, a part wholly above
    or below a bigger one and sharing columns with it (an i's dot, an
    exclamation mark's) joined to the nearest such; the specks (under a
    thousandth of the ink) left out. (Columns alone do not tell: slanted
    letters side by side share some, Miss!'s i and s.)"""
    total = ink.sum()
    ps = [p for p in parts(ink) if len(p[0]) > total / 1000]
    ps.sort(key=lambda p: -len(p[0]))
    groups = []
    for p in ps:
        ylo, yhi, xlo, xhi = p[0].min(), p[0].max(), p[1].min(), p[1].max()
        near = []
        for g in groups:
            q = g["parts"][0]
            apart = yhi < q[0].min() or ylo > q[0].max()
            shared = min(xhi, q[1].max()) - max(xlo, q[1].min())
            if apart and shared > OVERLAP * (xhi - xlo):
                near.append((abs(p[1].mean() - q[1].mean()), id(g), g))
        if near:
            min(near)[2]["parts"].append(p)
        else:
            groups.append({"parts": [p]})
    if len(groups) != count:
        raise SystemExit(f"the drawing has {len(groups)} letters, the word {count}")
    groups.sort(key=lambda g: g["parts"][0][1].min())
    out = []
    for g in groups:
        mask = np.zeros(ink.shape, bool)
        for ys, xs in g["parts"]:
            mask[ys, xs] = True
        out.append(mask)
    return out


def off_line(p, a, b):
    """p's distance from the line through a and b."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    n = (dx * dx + dy * dy) ** 0.5
    if n < 1e-9:
        return ((p[0] - a[0]) ** 2 + (p[1] - a[1]) ** 2) ** 0.5
    return abs((p[0] - a[0]) * dy - (p[1] - a[1]) * dx) / n


def tidy(start, segs, flat):
    """A contour with its straight runs as straight lines: a curve whose
    controls lie within flat of its chord made a line, and a point between
    two lines that lies within flat of the line past it taken out (a JPEG's
    edge, traced, wavers: an H's stem came out as twenty curves)."""
    segs = [("line", s[3]) if s[0] == "curve" and max(off_line(s[1], a, s[3]), off_line(s[2], a, s[3])) < flat
            else s for a, s in zip([start] + [s[-1] for s in segs[:-1]], segs)]
    changed = True
    while changed and len(segs) > 3:
        changed = False
        for i in range(len(segs)):
            here, nxt = segs[i], segs[(i + 1) % len(segs)]
            if here[0] != "line" or nxt[0] != "line":
                continue
            before = segs[i - 1][-1] if i else start
            if off_line(here[1], before, nxt[1]) < flat:
                del segs[i]
                if i == len(segs):
                    # The contour's last line: its end is the start.
                    start = segs[-1][-1]
                changed = True
                break
    return start, segs


def trace(mask, flat):
    """A letter's contours: lists of ("line", p) and ("curve", c1, c2, p)
    after a start point, in the drawing's pixels (y down)."""
    ys, xs = np.nonzero(mask)
    y0, y1, x0, x1 = ys.min() - 2, ys.max() + 3, xs.min() - 2, xs.max() + 3
    crop = mask[max(0, y0):y1, max(0, x0):x1]
    oy, ox = max(0, y0), max(0, x0)
    # potracer traces the False pixels.
    curves = potrace.Bitmap(~crop).trace(turdsize=8, alphamax=1.0, opticurve=True, opttolerance=0.5)
    out = []
    for c in curves:
        start = (c.start_point.x + ox, c.start_point.y + oy)
        segs = []
        for s in c.segments:
            if s.is_corner:
                segs.append(("line", (s.c.x + ox, s.c.y + oy)))
                segs.append(("line", (s.end_point.x + ox, s.end_point.y + oy)))
            else:
                segs.append(("curve", (s.c1.x + ox, s.c1.y + oy), (s.c2.x + ox, s.c2.y + oy),
                             (s.end_point.x + ox, s.end_point.y + oy)))
        out.append(tidy(start, segs, flat))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--word", required=True, help="the picture word (pieces.WORDS)")
    ap.add_argument("--drawing", required=True, help="white letters on black")
    ap.add_argument("--out", required=True, help="the letters' file")
    ap.add_argument("--disc", default=str(HERE.parents[2] / "disc"))
    ap.add_argument("--stretch", action="store_true",
                    help="the drawing stretched across to the console word's width (by default its own proportions)")
    ap.add_argument("--texel", type=float, help="the drawing's pixels to one of the console's: the letters at the "
                    "drawing's own size (by default the drawing's height is made the console word's)")
    ap.add_argument("--blur", type=float, default=2.0, help="the drawing's pixels blurred before tracing")
    a = ap.parse_args()
    word = next(w for w in pieces.load_words(Path(a.disc)) if w.text == a.word)
    text = a.word.replace(" ", "")
    img = Image.open(a.drawing).convert("L")
    # The drawing's JPEG noise smoothed away before the threshold.
    g = np.asarray(img.filter(ImageFilter.GaussianBlur(a.blur)), float) / 255
    ink = g > 0.5
    masks = letters_of(ink, len(text))
    dys, dxs = np.nonzero(ink)
    d_top, d_bot, d_left, d_right = dys.min(), dys.max() + 1, dxs.min(), dxs.max() + 1
    # The drawing's baseline: the commonest bottom of its letters (a
    # descender's lower).
    bottoms = sorted(int(np.nonzero(m.any(1))[0].max()) + 1 for m in masks)
    d_base = bottoms[len(bottoms) // 2]
    x0, y0, x1, y1 = word.glyph.ink
    # The drawing's ink box on the console word's, top and bottom.
    s = 1 / a.texel if a.texel else (y1 + 1 - y0) / (d_bot - d_top)
    sx = (x1 + 1 - x0) / (d_right - d_left) if a.stretch else s
    cx = (x0 + x1 + 1) / 2 - (d_left + d_right) / 2 * sx

    def cell(p):
        return p[0] * sx + cx, (p[1] - d_top) * s + y0

    baseline = (d_base - d_top) * s + y0
    em_y = (baseline - y0) / (CAP / UNITS)
    em_x = em_y * sx / s
    print(f"drawing ink {d_right - d_left}x{d_bot - d_top}, baseline row {d_base}; console ink "
          f"{x1 + 1 - x0}x{y1 + 1 - y0}; the drawing at its proportions is "
          f"{(d_right - d_left) * s:.2f} wide; em {em_x:.4f} x {em_y:.4f}, baseline {baseline:.4f}")
    table = {"word": text, "units": UNITS, "em": [round(em_x, 4), round(em_y, 4)], "baseline": round(baseline, 4),
             "slant": 0.0, "pens": [], "source": Path(a.drawing).name, "letters": {}}
    for c, mask in zip(text, masks):
        # Straight within a tenth of a console pixel.
        contours = trace(mask, 0.1 / s)
        xs = np.nonzero(mask.any(0))[0]
        pen_x = cell((xs.min(), 0))[0]
        table["pens"].append(round(pen_x, 3))

        def units(p):
            x, y = cell(p)
            return ((x - pen_x) * UNITS / em_x, (baseline - y) * UNITS / em_y)

        if c in table["letters"]:
            continue
        tt = TTGlyphPen(None)
        pen = Cu2QuPen(tt, 1.0)
        for start, segs in contours:
            pen.moveTo(units(start))
            for seg in segs:
                if seg[0] == "line":
                    pen.lineTo(units(seg[1]))
                else:
                    pen.curveTo(units(seg[1]), units(seg[2]), units(seg[3]))
            pen.closePath()
        glyph = tt.glyph()
        table["letters"][c] = {"coords": [[int(x), int(y)] for x, y in glyph.coordinates],
                               "on": [f & 1 for f in glyph.flags], "ends": list(glyph.endPtsOfContours)}
        print(f"{c}: {len(contours)} contours, {len(glyph.coordinates)} points")
    lines = [f" {json.dumps(key)}: {json.dumps(v)}" for key, v in table.items() if key != "letters"]
    inner = ",\n".join(f"  {json.dumps(c)}: {json.dumps(v)}" for c, v in table["letters"].items())
    Path(a.out).write_text("{\n" + ",\n".join(lines) + ",\n \"letters\": {\n" + inner + "\n }\n}\n", encoding="utf-8",
                           newline="\n")
    print(a.out)


if __name__ == "__main__":
    main()
