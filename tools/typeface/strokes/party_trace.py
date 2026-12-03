"""The letters of the members' names (menu_pt_b_EN.img: Jaster, Lilika,
Deego, Jupis, Simon, Zegram, Kisala, Steve) taken from the console's own
drawing, for Rogue Letters Party (party_font.py): each letter's outline is
the console letter's, not a drawing after it.

A name's core (its light fill's coverage, pieces.load_words: soft at its
edges, so the edge is known within a pixel) is enlarged, leant back upright
about its baseline, cut into its letters at the lightest columns between
them (heavy letters touch) and each letter's edge followed where the
coverage is a half; the edge is then made of straight pieces and smooth
curves through few points (a corner where it turns sharply). Leaning the
letters back and drawing them leant again by as much brings back the
console's, whatever the lean taken.

Into letters_party.json: per glyph of the font, its contours in the
console's pixels (across from the letter's left, up from the baseline),
each point marked a corner or smooth.

    python -I tools/typeface/strokes/party_trace.py [--sheet OUT.png]

Needs Pillow and numpy; reads the disc.
"""
import argparse
import json
import math
import site
import sys
from pathlib import Path

site.addsitedir(site.getusersitepackages())  # a pip --user install, which -I hides

import numpy as np  # noqa: E402
from PIL import Image, ImageDraw, ImageFilter  # noqa: E402

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
import pieces  # noqa: E402

OUT = HERE / "letters_party.json"
PICTURE = "menu_pt_b_EN.img#2"
NAMES = ("Jaster", "Lilika", "Deego", "Jupis", "Simon", "Zegram", "Kisala", "Steve")
LEAN = 0.28  # pixels across per pixel up: the names' slant, about
Z = 16  # the enlargement the edge is followed at
BLUR = 0.30  # pixels: evens the texels' steps out of the enlarged coverage
STRAIGHT = 0.07  # pixels: an edge's points nearer a straight line than this are that line
CORNER = 50.0  # degrees: a sharper turn is a corner
# The font's glyph a letter is put in: a capital (a name's first letter) or
# a small capital (the rest); the J is the one with its bar, the a both of
# Andika's (the menu font's choice is the single-storey one).
CAPITAL = {"J": ["J.BarTop"]}
SMALL = {"a": ["a.sc", "a.SngStory.sc"], "g": ["g.sc", "g.SngBowl.sc"]}


def upright(cell, base):
    """The core enlarged Z times and leant back about the row `base`: a
    float array (0-1), and the columns added left (the lean moves rows)."""
    big = cell.resize((cell.width * Z, cell.height * Z), Image.BICUBIC)
    pad = int(LEAN * big.height) + 2 * Z
    wide = Image.new("L", (big.width + 2 * pad, big.height), 0)
    wide.paste(big, (pad, 0))
    out = wide.transform(wide.size, Image.AFFINE, (1, -LEAN, LEAN * base * Z, 0, 1, 0), Image.BICUBIC)
    out = out.filter(ImageFilter.GaussianBlur(BLUR * Z))
    return np.asarray(out, dtype=np.float32) / 255.0, pad


def cuts_of(field, letters):
    """The columns that part the letters: all at once, the lightest ones
    that leave each letter a share of the word like its neighbours' (a
    letter is 0.5 to 1.8 of the mean width; an I less)."""
    prof = field.mean(axis=0)
    inked = np.nonzero(prof > 0.02)[0]
    x0, x1 = int(inked[0]), int(inked[-1]) + 1
    span = x1 - x0
    n = len(letters)
    # A letter's share: narrow for I, wide for M.
    share = [0.45 if c in "iI" else 1.35 if c in "mM" else 1.0 for c in letters]
    want = [s * span / sum(share) for s in share]
    INF = float("inf")
    cost = np.full((n + 1, span + 1), INF)
    back = np.zeros((n + 1, span + 1), dtype=np.int32)
    cost[0, 0] = 0.0
    for i in range(1, n + 1):
        lo, hi = int(want[i - 1] * 0.55), int(want[i - 1] * 1.6) + 1
        for x in range(1, span + 1):
            if i == n and x != span:
                continue
            here = float(prof[x0 + x]) * 4.0 if x < span else 0.0
            widths = np.arange(lo, min(hi, x) + 1)
            if not len(widths):
                continue
            prev = cost[i - 1, x - widths] + 0.5 * ((widths - want[i - 1]) / want[i - 1]) ** 2
            k = int(np.argmin(prev))
            if prev[k] < INF:
                cost[i, x], back[i, x] = prev[k] + here, widths[k]
    ends, x = [], span
    for i in range(n, 0, -1):
        ends.append(x)
        x -= back[i, x]
    ends.reverse()
    return [x0] + [x0 + e for e in ends]


def loops_of(mask):
    """The closed edges of a mask (ink on the left of each step), as lists
    of (x, y) corners of the enlarged texels."""
    h, w = mask.shape
    padded = np.zeros((h + 2, w + 2), dtype=bool)
    padded[1:-1, 1:-1] = mask
    steps = {}
    ys, xs = np.nonzero(padded)
    for y, x in zip(ys.tolist(), xs.tolist()):
        # Each side of an inked texel that faces a clear one, walked with the ink on the left
        # (y down the page here: the loops are turned over when put up the page).
        if not padded[y - 1, x]:
            steps.setdefault((x + 1, y), []).append((x, y))
        if not padded[y + 1, x]:
            steps.setdefault((x, y + 1), []).append((x + 1, y + 1))
        if not padded[y, x - 1]:
            steps.setdefault((x, y), []).append((x, y + 1))
        if not padded[y, x + 1]:
            steps.setdefault((x + 1, y + 1), []).append((x + 1, y))
    loops = []
    while steps:
        start = next(iter(steps))
        loop, at, came = [], start, None
        while True:
            nexts = steps[at]
            if len(nexts) > 1 and came is not None:
                # Two edges meet at a point (texels touching by a corner): turn
                # so that each stays its own loop.
                dx, dy = at[0] - came[0], at[1] - came[1]
                nexts.sort(key=lambda p: -((p[0] - at[0]) * -dy + (p[1] - at[1]) * dx))
            to = nexts.pop(0)
            if not nexts:
                del steps[at]
            loop.append(at)
            came, at = at, to
            if at == start:
                break
        loops.append([(x - 1, y - 1) for x, y in loop])
    return loops


def straightened(points, tol):
    """A closed line's points left where it bends: those within `tol` of
    the line between their neighbours kept go (Douglas-Peucker, closed)."""
    def far(a, b, pts):
        (ax, ay), (bx, by) = a, b
        n = math.hypot(bx - ax, by - ay) or 1.0
        best, at = -1.0, -1
        for i, (px, py) in enumerate(pts):
            d = abs((bx - ax) * (ay - py) - (ax - px) * (by - ay)) / n
            if d > best:
                best, at = d, i
        return best, at

    def simplify(pts):
        if len(pts) < 3:
            return pts
        d, i = far(pts[0], pts[-1], pts[1:-1])
        if d <= tol:
            return [pts[0], pts[-1]]
        left = simplify(pts[:i + 2])
        return left[:-1] + simplify(pts[i + 1:])
    # Opened at its two farthest-apart points.
    a = max(range(len(points)), key=lambda i: (points[i][0] - points[0][0]) ** 2 + (points[i][1] - points[0][1]) ** 2)
    one, other = simplify(points[:a + 1]), simplify(points[a:] + [points[0]])
    return one[:-1] + other[:-1]


def marked(points):
    """[(x, y, corner)]: each point of a closed line, a corner where the
    line turns by more than CORNER degrees."""
    out = []
    n = len(points)
    for i, p in enumerate(points):
        a, b = points[i - 1], points[(i + 1) % n]
        t1 = math.atan2(p[1] - a[1], p[0] - a[0])
        t2 = math.atan2(b[1] - p[1], b[0] - p[0])
        turn = abs((math.degrees(t2 - t1) + 180) % 360 - 180)
        out.append((p[0], p[1], turn > CORNER))
    return out


def letters_of(word):
    """[(char, contours)] of a name: each letter's contours in pixels,
    across from its left edge and up from the baseline."""
    cell = word.glyph.cell
    base = word.glyph.ink[3] + 1
    field, pad = upright(cell, base)
    text = word.text
    cuts = cuts_of(field, text)
    out = []
    for n, c in enumerate(text):
        part = field[:, cuts[n]:cuts[n + 1]] >= 0.5
        loops = [lp for lp in loops_of(part) if len(lp) >= 4 * Z]
        if not loops:
            raise SystemExit(f"{text!r}: no ink for its {c!r}")
        left = min(x for lp in loops for x, _ in lp)
        contours = []
        for lp in loops:
            pts = straightened([(float(x), float(y)) for x, y in lp], STRAIGHT * Z)
            if len(pts) < 3:
                continue
            contours.append([((x - left) / Z, (base * Z - y) / Z, corner) for x, y, corner in marked(pts)])
        out.append((c, contours))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--disc", default=str(ROOT / "disc"))
    ap.add_argument("--sheet", default=None, help="a picture of the letters taken, large, for a look")
    a = ap.parse_args()
    words = {w.text: w for w in pieces.load_words(Path(a.disc)) if w.picture == PICTURE and w.small_caps}
    taken = {}
    for name in NAMES:
        for i, (c, contours) in enumerate(letters_of(words[name])):
            glyphs = CAPITAL.get(c, [c]) if i == 0 else SMALL.get(c, [c + ".sc"])
            # The first of a letter kept (the names repeat their letters).
            for glyph in glyphs:
                taken.setdefault(glyph, {"from": f"{name} {i}", "contours": [
                    [[round(x, 3), round(y, 3), int(corner)] for x, y, corner in contour] for contour in contours]})
    OUT.write_text(json.dumps({"lean": LEAN, "letters": taken}, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(OUT, len(taken), "glyphs:", " ".join(sorted(taken)))
    if a.sheet:
        k, x0 = 26, 20
        names = sorted(taken)
        im = Image.new("L", (int(sum(max(x for ct in taken[g]["contours"] for x, _, _ in ct) for g in names) * k)
                             + 30 * len(names) + 40, 16 * k + 40), 0)
        d = ImageDraw.Draw(im)
        for g in names:
            for ct in sorted(taken[g]["contours"], key=lambda ct: -abs(sum(
                    p[0] * q[1] - q[0] * p[1] for p, q in zip(ct, ct[1:] + ct[:1])))):
                pts = [(x0 + x * k, 15 * k + 20 - y * k) for x, y, _ in ct]
                area = sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(pts, pts[1:] + pts[:1]))
                d.polygon(pts, fill=255 if ct is max(taken[g]["contours"], key=len) or area < 0 else 0)
            x0 += int(max(x for ct in taken[g]["contours"] for x, _, _ in ct) * k) + 30
        im.save(a.sheet)
        print(a.sheet)


if __name__ == "__main__":
    main()
