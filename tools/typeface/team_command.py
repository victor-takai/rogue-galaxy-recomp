"""The battle's team command panels, as shapes fitted to the console's.

At the top of the screen in battle the game shows the tactic the party
follows: a 64x22 panel of battle_menu_fix_b's picture for each (Pick Same
Target: three arrows onto a head; Fight Separately: three heads, three
arrows spreading; Go All-Out: bolts about a person; Step Back: a hand behind
a red X). Above 1x, with Typeface letters, the game draws them from shapes
instead of enlarging their texels (src/team_command.cpp). This measures the
shapes on the console's texels: the arrows, the heads, the person and the
X by the coverage of their colour (a random search from a start read off
the texels); the bolts traced straight off the texels (potrace, straight
segments only, so their points stay as sharp as the console's); the hand's
five fingers and palm read off the texels, and the X's widths over it
fitted. It takes the console's colours (the fills' bands, the arrows' from
tail to tip, the heads' from the middle out, the bolts' and the hand's
down the panel) and writes them to src/team_command.inc. No art is
written.

Units: the panel as the player sees it, 64 x 27. The game draws the 22
texel rows at 27.5 PS2 rows (rows 3, 7, 11, 15 and 19 twice, nearest): the
units are its PS2 pixels, the first row it shows at 0 (the texture's top at
-0.375). Shapes read off the texture's rows go to units by y * 1.25 - 0.375
(to_units); src/team_command.cpp draws a region's texel row v at
1.25 * (v - 1) - 0.375 (the region has a texel of margin).

The look is the user's choice of 2026-12-11 (option C of the sheet in
build/research/battle-shop-words): the console's shapes and colours, drawn
sharp; the frame's outline, border and bands as the console's. The bolts
and the hand were redone the same day, after the user saw them in game:
fitted as shapes, the bolts had lost their points and the hand read as
something else.

Run: python -I tools/typeface/team_command.py [--disc disc] [--out src/team_command.inc] [--sheet FILE.png]
with a Python that has numpy, Pillow and potracer (pip install potracer).
--sheet writes each console panel beside its drawing, enlarged: disc art,
keep it out of git.
"""
import argparse
import math
import random
import sys
from pathlib import Path

import numpy as np
import potrace
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "typeface"))
sys.path.insert(0, str(ROOT / "tools" / "disc"))
sys.path.insert(0, str(ROOT / "tools" / "buttons"))
import european  # noqa: E402
import find_places  # noqa: E402
import pieces  # noqa: E402

#: The picture (as find_places.STICK's) and the panels' top-left texels, in
#: the order of src/team_command.inc's kPanels.
PICTURE = ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4)
PLACES = {"green": (1, 109), "blue": (67, 109), "yellow": (1, 133), "red": (67, 133)}
W, UH, TH = 64, 27, 22
#: The texel row shown on each unit row (a battle captured at scale 4).
ROWS = [0, 1, 2, 3, 3, 4, 5, 6, 7, 7, 8, 9, 10, 11, 11, 12, 13, 14, 15, 15, 16, 17, 18, 19, 19, 20, 21]
OUTLINE = (0x0a, 0x0a, 0x0a)
BORDER = (0xbf, 0xbe, 0xd1)
#: A head's colours (Fight Separately's and Pick Same Target's), from the
#: middle out.
CORE, MID, RIM = (0xfe, 0x4d, 0x2f), (0xfb, 0x7a, 0x60), (0xe5, 0xa4, 0x9c)
HEAD_STOPS = [(0.0, CORE), (0.5, CORE), (0.78, MID), (1.0, RIM)]


def read_panels(disc_folder):
    """The four panels' texels (64x22 RGBA, alpha 0 or 255) of the US disc."""
    pack, name, number = PICTURE
    disc = european.disc_from_folder(Path(disc_folder))
    data = {e.name: e.data for e in european.pac_read(disc.read(pack))}[name]
    pw, ph, idx, pal = pieces.tim2(data, list(find_places.tims(data))[number])
    picture = find_places.rgba_of(idx, pal, pw, ph).astype(float)
    out = {}
    for panel, (x, y) in PLACES.items():
        crop = picture[y:y + TH, x:x + W].copy()
        crop[..., 3] = np.where(crop[..., 3] > 0, 255.0, 0.0)
        out[panel] = crop
    return out


# --- Drawing: shapes and fills in units, as src/team_command.cpp draws them.
#
# Shapes: ("poly", [(x, y), ...]), ("ellipse", cx, cy, rx, ry), ("rect", x0,
# y0, x1, y1), ("rrect", x0, y0, x1, y1, r), ("and", A, B), ("minus", A,
# B). Fills: ("flat", rgb), ("rows", [(y, rgb), ...]),
# ("linear", x0, y0, x1, y1, stops) 0 to 1 along, ("radial", cx, cy, rx, ry,
# stops) 1 at the ellipse.

class Canvas:
    """Colour and coverage at `ppu` pixels a unit, `k` samples a pixel each
    way, over `rows` rows."""

    def __init__(self, ppu, k=8, rows=UH):
        self.ppu, self.k = ppu, k
        self.w, self.h = W * ppu, rows * ppu
        ys = (np.arange(self.h * k) + 0.5) / k / ppu
        xs = (np.arange(self.w * k) + 0.5) / k / ppu
        self.yy, self.xx = np.meshgrid(ys, xs, indexing="ij")
        self.rgb = np.zeros((self.h * k, self.w * k, 3))
        self.alpha = np.zeros((self.h * k, self.w * k))

    def mask(self, s):
        kind = s[0]
        xx, yy = self.xx, self.yy
        if kind == "ellipse":
            _, cx, cy, rx, ry = s
            return (((xx - cx) / rx) ** 2 + ((yy - cy) / ry) ** 2 <= 1.0).astype(float)
        if kind == "rect":
            _, x0, y0, x1, y1 = s
            return ((xx >= x0) & (xx < x1) & (yy >= y0) & (yy < y1)).astype(float)
        if kind == "rrect":
            _, x0, y0, x1, y1, r = s
            cx, cy = np.clip(xx, x0 + r, x1 - r), np.clip(yy, y0 + r, y1 - r)
            return ((xx >= x0) & (xx <= x1) & (yy >= y0) & (yy <= y1) &
                    ((xx - cx) ** 2 + (yy - cy) ** 2 <= r * r)).astype(float)
        if kind == "poly":
            # Even-odd, sample centres, as src/team_command.cpp's.
            m = Image.new("L", (self.w * self.k, self.h * self.k), 0)
            sc = self.ppu * self.k
            ImageDraw.Draw(m).polygon([(x * sc - 0.5, y * sc - 0.5) for x, y in s[1]], fill=255)
            return np.asarray(m, float) / 255
        if kind == "and":
            return self.mask(s[1]) * self.mask(s[2])
        if kind == "minus":
            return self.mask(s[1]) * (1 - self.mask(s[2]))
        raise ValueError(kind)

    def colour(self, f):
        kind = f[0]
        if kind == "flat":
            return np.broadcast_to(np.asarray(f[1], float), self.rgb.shape)
        if kind == "rows":
            t, stops = self.yy, f[1]
        elif kind == "linear":
            _, x0, y0, x1, y1, stops = f
            dx, dy = x1 - x0, y1 - y0
            t = ((self.xx - x0) * dx + (self.yy - y0) * dy) / (dx * dx + dy * dy)
        elif kind == "radial":
            _, cx, cy, rx, ry, stops = f
            t = np.sqrt(((self.xx - cx) / rx) ** 2 + ((self.yy - cy) / ry) ** 2)
        else:
            raise ValueError(kind)
        stops = sorted(stops, key=lambda s: s[0])
        out = np.zeros(self.rgb.shape)
        for c in range(3):
            out[..., c] = np.interp(t, [s[0] for s in stops], [s[1][c] for s in stops])
        return out

    def paint(self, shape, fill, clip=False):
        m = self.mask(shape)
        if clip:
            m = m * self.mask(FILL_AREA)
        m = m[..., None]
        self.rgb = self.rgb * (1 - m) + self.colour(fill) * m
        self.alpha = np.maximum(self.alpha, m[..., 0])

    def image(self):
        k = self.k
        a = self.alpha.reshape(self.h, k, self.w, k).mean(axis=(1, 3))
        rgb = (self.rgb * self.alpha[..., None]).reshape(self.h, k, self.w, k, 3).sum(axis=(1, 3))
        cnt = self.alpha.reshape(self.h, k, self.w, k).sum(axis=(1, 3))
        return rgb / np.maximum(cnt, 1e-9)[..., None], a


#: The fill's rounded rectangle, which a clipped layer stays inside.
FILL_AREA = ("rrect", 2, 2, W - 2, UH - 2, 1.0)


def cover(shapes, rows=UH, k=8):
    """Coverage of `shapes` on the `rows` x 64 grid (units' 27 or texels' 22)."""
    c = Canvas(1, k, rows)
    m = np.zeros(c.alpha.shape)
    for s in shapes:
        m = np.maximum(m, c.mask(s))
    return m.reshape(rows, k, W, k).mean(axis=(1, 3))


def search(score, start, steps, rounds=3000, seed=1):
    """A random search: each round moves every number by a normal step,
    kept if better; the steps shrink by 0.6 every 500 rounds."""
    rng = random.Random(seed)
    best, best_s = list(start), score(start)
    scale = 1.0
    for i in range(rounds):
        cand = [v + rng.gauss(0, st * scale) for v, st in zip(best, steps)]
        s = score(cand)
        if s < best_s:
            best, best_s = cand, s
        if i % 500 == 499:
            scale *= 0.6
    return best, best_s


def arrow_poly(p):
    """An arrow: its tip, the angle it points to, the head's length and half
    width, the shaft's half width and length."""
    tx, ty, ang, lh, wh, ws, ls = p
    c, s = math.cos(ang), math.sin(ang)

    def at(u, v):
        return (tx - u * c - v * s, ty - u * s + v * c)
    return ("poly", [at(0, 0), at(lh, wh), at(lh, ws), at(lh + ls, ws), at(lh + ls, -ws), at(lh, -ws), at(lh, -wh)])


def mirror(s):
    kind = s[0]
    if kind == "poly":
        return ("poly", [(W - x, y) for x, y in s[1]])
    if kind == "ellipse":
        return ("ellipse", W - s[1], *s[2:])
    if kind == "rect":
        _, x0, y0, x1, y1 = s
        return ("rect", W - x1, y0, W - x0, y1)
    if kind in ("and", "minus"):
        return (kind, mirror(s[1]), mirror(s[2]))
    raise ValueError(kind)


def mirror_fill(f):
    if f[0] == "radial":
        return ("radial", W - f[1], *f[2:])
    if f[0] == "linear":
        _, x0, y0, x1, y1, stops = f
        return ("linear", W - x0, y0, W - x1, y1, stops)
    return f


def moved(s, dx, dy):
    kind = s[0]
    if kind == "poly":
        return ("poly", [(x + dx, y + dy) for x, y in s[1]])
    if kind in ("and", "minus"):
        return (kind, moved(s[1], dx, dy), moved(s[2], dx, dy))
    raise ValueError(kind)


def unit_y(y):
    """A texture row's y in units."""
    return 1.25 * y - 0.375


def to_units(s):
    """A shape on the texture's 22 rows on the units' 27."""
    kind = s[0]
    if kind == "poly":
        return ("poly", [(x, unit_y(y)) for x, y in s[1]])
    if kind == "ellipse":
        _, cx, cy, rx, ry = s
        return ("ellipse", cx, unit_y(cy), rx, ry * 1.25)
    if kind == "rect":
        _, x0, y0, x1, y1 = s
        return ("rect", x0, unit_y(y0), x1, unit_y(y1))
    if kind in ("and", "minus"):
        return (kind, to_units(s[1]), to_units(s[2]))
    raise ValueError(kind)


# --- The console's panels, measured.

def shown(tex):
    """The texels as the player sees them: the 27 unit rows."""
    return tex[ROWS]


def fill_rows(tex):
    """The fill's colour on each unit row: the commonest dark colour of the
    row's texels near the panel's ends (columns 3 to 6 and 57 to 60: a hand's
    palm outnumbers the fill across a row, the bolts reach the ends)."""
    c = shown(tex)
    out = np.full((UH, 3), np.nan)
    ends = np.r_[3:7, 57:61]
    for y in range(2, UH - 2):
        px = c[y, ends, :3]
        px = px[px @ np.array([0.3, 0.59, 0.11]) < 0x50]
        if len(px):
            vals, counts = np.unique(px, axis=0, return_counts=True)
            out[y] = vals[counts.argmax()]
    known = [k for k in range(UH) if not np.isnan(out[k]).any()]
    for y in range(UH):
        if np.isnan(out[y]).any():
            out[y] = out[min(known, key=lambda k: abs(k - y))]
    return out


def axis_stops(tex, mask, x0, y0, x1, y1):
    """A shape's colour along a direction (0 at x0, y0, 1 at x1, y1): a
    straight line per channel through its fully covered texels (units)."""
    c = shown(tex)[..., :3]
    yy, xx = np.mgrid[0:UH, 0:W] + 0.5
    dx, dy = x1 - x0, y1 - y0
    t = ((xx - x0) * dx + (yy - y0) * dy) / (dx * dx + dy * dy)
    sel = mask > 0.9
    fit = [np.polyfit(t[sel], c[sel][:, ch], 1) for ch in range(3)]
    return [(float(g), tuple(float(np.clip(np.polyval(fit[ch], g), 0, 255)) for ch in range(3)))
            for g in np.linspace(0, 1, 5)]


def arrow_fill(tex, p, cols):
    """Light at the tail, dark at the tip, as the console's arrows."""
    tx, ty, ang, lh, wh, ws, ls = p
    tail = (tx - (lh + ls) * math.cos(ang), ty - (lh + ls) * math.sin(ang))
    m = cover([arrow_poly(p)])
    keep = np.zeros_like(m)
    keep[:, cols] = 1
    return ("linear", *tail, tx, ty, axis_stops(tex, m * keep, *tail, tx, ty))


def inner(rows=UH):
    """The fill's texels (no frame)."""
    m = np.zeros((rows, W), bool)
    if rows == UH:
        r = np.array(ROWS)
        m[(r >= 2) & (r < 20)] = True
    else:
        m[2:20] = True
    m[:, :2] = m[:, 62:] = False
    return m


def blue(tex):
    """Fight Separately: three heads, an arrow up below each, the side ones
    spreading (their own shape, mirrored)."""
    c = shown(tex)[..., :3]
    R, B = c[..., 0], c[..., 2]
    fb = np.zeros(UH)
    for y in range(UH):
        vals, counts = np.unique(c[y, 2:62, 2], return_counts=True)
        fb[y] = vals[counts.argmax()]
    red = R - B > 20
    arrow = np.where(inner() & ~red, np.clip((B - fb[:, None]) / (0xf1 - fb[:, None]), 0, 1), 0)
    head = np.where(inner() & ~(~red & (B > R)), np.clip((R - 0x12) / (0xf0 - 0x12), 0, 1), 0)
    tgt = np.zeros_like(arrow)
    tgt[:, 24:40] = arrow[:, 24:40]

    def s_mid(p):
        ty, lh, wh, ws, ls = p
        if min(lh, wh, ws, ls) <= 0.25 or ws >= wh:
            return 1e9
        return float(((cover([arrow_poly([32, ty, -math.pi / 2, lh, wh, ws, ls])]) - tgt) ** 2).sum())
    mid, _ = search(s_mid, [9.0, 6.0, 5.25, 2.0, 6.5], [0.25, 0.4, 0.4, 0.15, 0.4])
    mid = [32, mid[0], -math.pi / 2, *mid[1:]]
    tgt = np.zeros_like(arrow)
    tgt[:, :24], tgt[:, 40:] = arrow[:, :24], arrow[:, 40:]

    def s_side(p):
        if min(p[3:]) <= 0.25 or p[5] >= p[4]:
            return 1e9
        a = arrow_poly(p)
        return float(((cover([a, mirror(a)]) - tgt) ** 2).sum())
    side, _ = search(s_side, [49.6, 11.0, math.radians(-63.8), *mid[3:]], [0.25, 0.25, 0.05, 0.3, 0.3, 0.12, 0.3],
                     rounds=4000)

    def s_heads(p):
        sx, sy, srx, sry, my, mrx, mry = p
        if min(srx, sry, mrx, mry) <= 0.5:
            return 1e9
        e = [("ellipse", sx, sy, srx, sry), ("ellipse", W - sx, sy, srx, sry), ("ellipse", 32, my, mrx, mry)]
        return float(((cover(e) - head) ** 2).sum())
    hd, _ = search(s_heads, [12.9, 8.45, 3.75, 3.4, 7.0, 3.6, 3.2], [0.2, 0.2, 0.15, 0.15, 0.2, 0.15, 0.15])
    layers = [(arrow_poly(mid), arrow_fill(tex, mid, slice(24, 40)))]
    sf = arrow_fill(tex, side, slice(40, 64))
    layers += [(arrow_poly(side), sf), (mirror(arrow_poly(side)), mirror_fill(sf))]
    for cx, cy, rx, ry in ((hd[0], hd[1], hd[2], hd[3]), (32, hd[4], hd[5], hd[6]), (W - hd[0], hd[1], hd[2], hd[3])):
        layers.append((("ellipse", cx, cy, rx, ry), ("radial", cx, cy, rx, ry, HEAD_STOPS)))
    return layers


def green(tex):
    """Pick Same Target: three arrows down onto a head seen from above (a
    dome cut flat at the fill's bottom, in a light grey ring)."""
    c = shown(tex)[..., :3]
    R, B = c[..., 0], c[..., 2]
    fill = fill_rows(tex)[:, None, :]
    blue_ = (B > R + 40) & inner()
    arrow = np.where(blue_, np.clip((B - fill[..., 2]) / (0xf5 - fill[..., 2]), 0, 1), 0)
    red = (R > B + 40) & inner()
    grey = (np.abs(R - B) < 30) & (R > 0x40) & inner() & ~red
    head_red = np.where(red, np.clip((R - fill[..., 0]) / (0xfe - fill[..., 0]), 0, 1), 0)
    head_all = np.maximum(head_red, np.where(grey, 1.0, 0))
    tgt = np.zeros_like(arrow)
    tgt[:, 24:40] = arrow[:, 24:40]

    def s_mid(p):
        ty, lh, wh, ws, ls = p
        if min(lh, wh, ws, ls) <= 0.3 or ws >= wh:
            return 1e9
        return float(((cover([arrow_poly([32, ty, math.pi / 2, lh, wh, ws, ls])]) - tgt) ** 2).sum())
    mid, _ = search(s_mid, [18.0, 4.5, 5.0, 2.0, 9.0], [0.4, 0.4, 0.4, 0.2, 0.5])
    mid = [32, mid[0], math.pi / 2, *mid[1:]]
    tgt = np.zeros_like(arrow)
    tgt[:, :24], tgt[:, 40:] = arrow[:, :24], arrow[:, 40:]

    def s_side(p):
        if min(p[3:]) <= 0.3 or p[5] >= p[4]:
            return 1e9
        a = arrow_poly(p)
        return float(((cover([a, mirror(a)]) - tgt) ** 2).sum())
    side, _ = search(s_side, [21.0, 18.0, math.radians(40), 4.5, 4.5, 2.0, 9.0], [0.4, 0.4, 0.05, 0.4, 0.4, 0.2, 0.5],
                     rounds=4000)

    def s_head(p):
        cy, rx, ry, ring, cut = p
        if min(rx, ry) <= 1 or ring < 0:
            return 1e9
        cut_r = ("rect", 0, 0, W, cut)
        inner_ = ("and", ("ellipse", 32, cy, rx, ry), cut_r)
        outer = ("and", ("ellipse", 32, cy, rx + ring, ry + ring), cut_r)
        return float(((cover([inner_]) - head_red) ** 2).sum() + ((cover([outer]) - head_all) ** 2).sum())
    (cy, rx, ry, ring, cut), _ = search(s_head, [23.0, 5.0, 5.0, 1.0, 23.0], [0.3, 0.3, 0.3, 0.15, 0.2])
    cut_r = ("rect", 0, 0, W, cut)
    layers = [(("and", ("ellipse", 32, cy, rx + ring, ry + ring), cut_r), ("flat", (0x96, 0x95, 0x98)), True),
              (("and", ("ellipse", 32, cy, rx, ry), cut_r), ("radial", 32, cy, rx, ry, HEAD_STOPS), True)]
    sf = arrow_fill(tex, side, slice(0, 24))
    layers += [(arrow_poly(side), sf), (mirror(arrow_poly(side)), mirror_fill(sf)),
               (arrow_poly(mid), arrow_fill(tex, mid, slice(24, 40)))]
    return layers


def red_bar(p, w):
    """A bar of Step Back's X: from (x0, y0) to (x1, y1), w each side of
    its line, each end a point t beyond."""
    x0, y0, x1, y1, t = p
    dx, dy = x1 - x0, y1 - y0
    n = math.hypot(dx, dy)
    ux, uy, nx, ny = dx / n, dy / n, -dy / n, dx / n
    return ("poly", [(x0 - ux * t, y0 - uy * t), (x0 + nx * w, y0 + ny * w), (x1 + nx * w, y1 + ny * w),
                     (x1 + ux * t, y1 + uy * t), (x1 - nx * w, y1 - ny * w), (x0 - nx * w, y0 - ny * w)])


def runs(row):
    """The runs of True in a row of booleans: (first, past the last)."""
    out, start = [], None
    for x, v in enumerate(list(row) + [False]):
        if v and start is None:
            start = x
        elif not v and start is not None:
            out.append((start, x))
            start = None
    return out


def hand_outline(fingers, gaps, left, right, bottom, tip=1.25, corner=1.25):
    """Step Back's hand as one outline on the texture's rows: up and over
    each finger (x0, x1, top; its tip half an ellipse `tip` rows tall), down
    each gap between two to the gap's bottom, the palm's bottom corners
    round."""
    q = [math.pi / 2 * k / 4 for k in range(5)]
    pts = [(left + corner - corner * math.sin(a), bottom - corner + corner * math.cos(a)) for a in q]
    for i, (x0, x1, top) in enumerate(fingers):
        hw, xc = (x1 - x0) / 2, (x0 + x1) / 2
        pts.append((x0, top + tip))
        pts += [(xc - hw * math.cos(math.pi * k / 8), top + tip - tip * math.sin(math.pi * k / 8)) for k in range(1, 8)]
        pts.append((x1, top + tip))
        if i < len(gaps):
            pts += [(x1, gaps[i]), (fingers[i + 1][0], gaps[i])]
    pts += [(right - corner + corner * math.sin(a), bottom - corner + corner * math.cos(a)) for a in reversed(q)]
    return ("poly", pts)


def red(tex):
    """Step Back: a hand (five fingers and the palm) behind a red X. Over
    the hand the X is wider, bright red with a dark red edge; between the
    fingers it is the X over the fill."""
    R, G, B = tex[..., 0], tex[..., 1], tex[..., 2]
    lum = tex[..., :3] @ np.array([0.3, 0.59, 0.11])
    box = np.zeros((TH, W), bool)
    box[2:20, 21:43] = True
    # The hand's texels: its own colours (green from 0x2c) and the X's red
    # over it (green from 0x10, or 0x69040b, the darkest); the X over the
    # fill and the fill have green under 0x10.
    skin = box & (G >= 0x2c)
    reds = box & ~skin & (((G >= 0x10) & (G < 0x2c)) | ((R == 0x69) & (B == 0x0b)))
    hand = skin | reds
    # The fingers: the hand's runs across texel row 11, where the five stand
    # apart, each from the first row it shows; each gap down to the last row
    # it shows; the palm from the hand's ends and bottom.
    fingers = [(x0, x1, min(y for y in range(TH) if hand[y, x0:x1].any())) for x0, x1 in runs(hand[11])]
    cols = np.nonzero(hand.any(axis=0))[0]
    left, right, bottom = int(cols[0]), int(cols[-1]) + 1, int(np.nonzero(hand.any(axis=1))[0][-1]) + 1
    gaps = [1 + max(y for y in range(bottom) if not hand[y, x1]) for _, x1, _ in fingers[:-1]]
    outline = hand_outline(fingers, gaps, left, right, bottom)
    # The X's line and width, on its texels left and right of the hand.
    fill = np.zeros((TH, 3))
    for y in range(2, 20):
        vals, counts = np.unique(tex[y, 2:62, :3], axis=0, return_counts=True)
        fill[y] = vals[counts.argmax()]
    fr = fill[:, 0:1]
    over_fill = inner(TH) & ~box & (G < 0x10)
    bars = np.where(over_fill, np.clip((R - fr) / (0xba - fr), 0, 1), 0)
    side = inner(TH) & ~box

    def s_x(p):
        if p[5] <= 0.2 or p[4] < 0:
            return 1e9
        a = red_bar(p[:5], p[5])
        return float((((cover([a, mirror(a)], rows=TH) - bars) ** 2)[side]).sum())
    xp, _ = search(s_x, [11.65, 4.74, 52.33, 17.8, 2.0, 1.0], [0.4, 0.3, 0.4, 0.3, 0.3, 0.1], rounds=4000)
    line, width = xp[:5], xp[5]
    # Over the hand the X is wider: bright red (red from 0x9f) on its line,
    # the darker reds at its edge; each width fitted on the hand's texels.
    bright = reds & (R >= 0x9f)

    def s_over(target):
        def score(p):
            if p[0] <= 0.2:
                return 1e9
            a = red_bar(line, p[0])
            return float((((cover([a, mirror(a)], rows=TH) - target) ** 2)[hand]).sum())
        return score
    (outer,), _ = search(s_over(reds.astype(float)), [1.6], [0.2], rounds=600)
    (core,), _ = search(s_over(bright.astype(float)), [1.1], [0.2], rounds=600)

    def mean(m):
        return tuple(float(v) for v in tex[m][:, :3].mean(0))
    light = skin & (lum >= 137)
    skin_fill = ("rows", [(unit_y(y + 0.5), tuple(float(v) for v in tex[y][light[y]][:, :3].mean(0)))
                          for y in range(TH) if light[y].any()])
    layers = [(to_units(s), ("flat", mean(over_fill & (R >= 0xb0))), True)
              for s in (red_bar(line, width), mirror(red_bar(line, width)))]
    layers.append((to_units(outline), skin_fill, True))
    # Both edges, then both middles: near the crossing the nearer line's
    # colour is the one left.
    for w, colour in ((outer, mean(reds & ~bright)), (core, mean(bright))):
        for s in (red_bar(line, w), mirror(red_bar(line, w))):
            layers.append((to_units(("and", s, outline)), ("flat", colour), True))
    return layers


def trace(mask, turdsize=2):
    """The outlines of a mask's texels, as polygons (texel units, y down):
    potrace's straight segments only, so the corners stay corners. No
    holes: a hole would be drawn filled."""
    out = []
    for c in potrace.Bitmap(~mask).trace(turdsize=turdsize, alphamax=0.0, opticurve=True, opttolerance=0.2):
        pts = [(c.start_point.x, c.start_point.y)]
        for s in c.segments:
            if not s.is_corner:
                raise ValueError("a curve in a straight trace")
            pts += [(s.c.x, s.c.y), (s.end_point.x, s.end_point.y)]
        out.append(pts[:-1])
    signs = {math.copysign(1, sum(p[i][0] * p[i - 1][1] - p[i - 1][0] * p[i][1] for i in range(len(p)))) for p in out}
    if len(signs) > 1:
        raise ValueError("a hole in a traced mask")
    return out


def person(p):
    """Go All-Out's person on the texture's rows: head, neck, body."""
    hy, hrx, hry, ty, tw, sy, bw, by = p
    return (("ellipse", 32, hy, hrx, hry), ("rect", 31, hy + hry - 0.6, 33, ty + 0.1),
            ("poly", [(32 - tw, ty), (32 + tw, ty), (32 + bw, sy), (32 + bw, by), (32 - bw, by), (32 - bw, sy)]))


def yellow(tex):
    """Go All-Out: two bolts each side (the right ones the left ones
    mirrored), yellow above, cream below, a light rim below and left and a
    tan one above and right; a grey person in a dark outline between."""
    lum = tex[..., :3] @ np.array([0.3, 0.59, 0.11])
    bands = fill_rows(tex)
    band_lum = np.array([bands[ROWS.index(y)] @ np.array([0.3, 0.59, 0.11]) for y in range(TH)])[:, None]
    bolt = np.clip((lum - band_lum) / (0xd8 - band_lum), 0, 1) * inner(TH)
    bolt[:, 26:38] = 0
    # The left bolts traced off their texels (the right ones are their
    # mirror): a bolt's texel is brighter than 0x80 (the fill is under 0x50;
    # the bolts' grey and brown edge texels, half fill, under 0x80).
    mask = np.zeros((TH, W), bool)
    mask[2:20, 2:26] = lum[2:20, 2:26] >= 0x80
    polys = trace(mask)
    grey = (np.abs(tex[..., 0] - tex[..., 2]) < 30) & (np.abs(tex[..., 1] - tex[..., 2]) < 30) & (lum > 0x70)
    body = np.zeros_like(bolt)
    body[2:20, 26:38] = np.where(grey[2:20, 26:38], np.clip((lum[2:20, 26:38] - 0x30) / (0xbc - 0x30), 0, 1), 0)

    def s_person(p):
        if min(p[1], p[2], p[4], p[6]) <= 0.5:
            return 1e9
        return float(((cover(list(person(p)), rows=TH) - body) ** 2).sum())
    pp, _ = search(s_person, [9.0, 3.9, 4.0, 14.0, 4.6, 15.2, 6.0, 19.0], [0.2, 0.15, 0.15, 0.15, 0.15, 0.15, 0.15, 0.15])
    # The bolts' colour down the panel: their yellow and cream texels' mean
    # on each texture row (not their grey or tan rims).
    core = (lum > 0xd0) & (np.abs(tex[..., 0] - tex[..., 2]) > 40) & (bolt > 0.9)
    core[:, 26:38] = False
    stops = [(unit_y(y + 0.5), tuple(float(v) for v in tex[y, :, :3][core[y]].mean(0)))
             for y in range(TH) if core[y].sum() >= 2]
    rim = 0.45
    layers = []
    for p in polys:
        for s, d in ((("poly", p), rim), (mirror(("poly", p)), -rim)):
            layers.append((to_units(s), ("rows", stops), True))
            layers.append((to_units(("minus", s, moved(s, d, -rim))), ("flat", (0xd6, 0xd5, 0xde)), True))
            layers.append((to_units(("minus", s, moved(s, -d, rim))), ("flat", (0xcd, 0xaf, 0x7e)), True))
    hy, hrx, hry, ty, tw, sy, bw, by = pp
    head, neck, torso = person(pp)
    o = 0.7
    layers.append((to_units(("ellipse", 32, hy, hrx + o, hry + o)), ("flat", (0x32, 0x2e, 0x0d)), True))
    layers.append((to_units(("poly", [(32 - tw - o, ty - o), (32 + tw + o, ty - o), (32 + bw + o, sy - o / 2),
                                       (32 + bw + o, by + o), (32 - bw - o, by + o), (32 - bw - o, sy - o / 2)])),
                   ("flat", (0x2b, 0x27, 0x06)), True))
    layers.append((to_units(head), ("flat", (0xbf, 0xbe, 0xd1)), True))
    layers.append((to_units(neck), ("flat", (0x89, 0x88, 0x8b)), True))
    layers.append((to_units(torso), ("rows", [(unit_y(14.5), (0xbf, 0xbe, 0xd1)), (unit_y(15.5), (0xb3, 0xb4, 0xd2)),
                                               (unit_y(16.5), (0xab, 0xaa, 0xb6)), (unit_y(17.5), (0x9c, 0x9c, 0x9d)),
                                               (unit_y(18.5), (0x8f, 0x8d, 0x99))]), True))
    for x0 in (28, 35):  # the arms apart from the body
        layers.append((to_units(("rect", x0, 16.6, x0 + 1, by + o)), ("flat", (0x2b, 0x27, 0x06)), True))
    return layers


ICONS = {"green": green, "blue": blue, "yellow": yellow, "red": red}


def frame(tex):
    """The outline, the border and the fill's bands, as the console's."""
    rows = fill_rows(tex)
    return [(("rrect", 0, 0, W, UH, 2.5), ("flat", OUTLINE)),
            (("rrect", 1, 1, W - 1, UH - 1, 1.75), ("flat", BORDER)),
            (("rrect", 2, 2, W - 2, UH - 2, 1.0), ("rows", [(y + 0.5, tuple(rows[y])) for y in range(UH)]))]


def panel_hash(tex):
    """FNV-1a of the panel's opaque texels' RGB, row by row: how
    src/team_command.cpp knows it."""
    h = 0xCBF29CE484222325
    for y in range(TH):
        for x in range(W):
            if tex[y, x, 3] == 0:
                continue
            for c in tex[y, x, :3]:
                h = ((h ^ int(c)) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


# --- src/team_command.inc

class Inc:
    def __init__(self):
        self.points, self.stops, self.layers, self.panels = [], [], [], []

    def prim(self, s):
        k = s[0]
        if k == "poly":
            first = len(self.points)
            self.points += [(float(x), float(y)) for x, y in s[1]]
            return f"{{Kind::Poly, 0, 0, 0, 0, 0, {first}, {len(s[1])}}}"
        if k in ("ellipse", "rect"):
            name = "Ellipse" if k == "ellipse" else "Rect"
            return "{Kind::%s, %s, 0, 0, 0}" % (name, ", ".join(f"{float(v):.4f}f" for v in s[1:5]))
        if k == "rrect":
            return "{Kind::RRect, %s, 0, 0}" % ", ".join(f"{float(v):.4f}f" for v in s[1:6])
        raise ValueError(k)

    def fill(self, f):
        k = f[0]
        first = len(self.stops)
        if k == "flat":
            self.stops.append((0.0, *map(float, f[1])))
            return f"{{FillKind::Flat, 0, 0, 0, 0, {first}, 1}}"
        stops = sorted(f[1] if k == "rows" else f[5], key=lambda s: s[0])
        self.stops += [(float(t), *map(float, c)) for t, c in stops]
        if k == "rows":
            return f"{{FillKind::Rows, 0, 0, 0, 0, {first}, {len(stops)}}}"
        name = {"linear": "Linear", "radial": "Radial"}[k]
        return "{FillKind::%s, %s, %d, %d}" % (name, ", ".join(f"{float(v):.4f}f" for v in f[1:5]), first, len(stops))

    def layer(self, shape, fill, clip):
        op, other = "Op::None", "{}"
        if shape[0] in ("and", "minus"):
            op, other, shape = ("Op::And" if shape[0] == "and" else "Op::Minus"), self.prim(shape[2]), shape[1]
        self.layers.append(f"    {{{self.prim(shape)}, {op}, {other}, {self.fill(fill)}, {'true' if clip else 'false'}}},")

    def text(self):
        lines = ["// Written by tools/typeface/team_command.py: the battle's team command",
                 "// panels as shapes in units (the panel as the player sees it, 64 x 27),",
                 "// fitted to the console's texels, and its colours. Numbers only.",
                 "", "constexpr Point kPoints[] = {"]
        for i in range(0, len(self.points), 4):
            lines.append("    " + " ".join(f"{{{x:.4f}f, {y:.4f}f}}," for x, y in self.points[i:i + 4]))
        lines += ["};", "", "constexpr Stop kStops[] = {"]
        lines += [f"    {{{t:.4f}f, {r:.1f}f, {g:.1f}f, {b:.1f}f}}," for t, r, g, b in self.stops]
        lines += ["};", "", "constexpr Layer kLayers[] = {"] + self.layers + ["};", "", "constexpr Panel kPanels[] = {"]
        return "\n".join(lines + self.panels + ["};", ""])


def layers_of(tex, name):
    out = []
    for layer in frame(tex) + ICONS[name](tex):
        out.append((layer[0], layer[1], len(layer) > 2 and layer[2]))
    return out


def drawn(layers, ppu=12):
    c = Canvas(ppu, 4)
    for shape, fill, clip in layers:
        c.paint(shape, fill, clip)
    rgb, a = c.image()
    bg = np.array([40.0, 60.0, 110.0])
    return Image.fromarray((bg * (1 - a[..., None]) + rgb * a[..., None]).astype(np.uint8))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--disc", default=str(ROOT / "disc"))
    ap.add_argument("--out", default=str(ROOT / "src" / "team_command.inc"))
    ap.add_argument("--sheet")
    args = ap.parse_args()
    panels = read_panels(args.disc)
    inc = Inc()
    rows = []
    for name in PLACES:
        tex = panels[name]
        layers = layers_of(tex, name)
        first = len(inc.layers)
        for shape, fill, clip in layers:
            inc.layer(shape, fill, clip)
        inc.panels.append(f"    {{0x{panel_hash(tex):016X}ull, {first}, {len(inc.layers) - first}}}, // {name}")
        rows.append((name, tex, layers))
        print(name, len(layers), "layers")
    Path(args.out).write_text(inc.text(), encoding="utf-8", newline="\n")
    print(args.out, len(inc.points), "points,", len(inc.stops), "stops,", len(inc.layers), "layers")
    if args.sheet:
        ppu = 12
        tw, th = W * ppu, UH * ppu
        sheet = Image.new("RGB", (2 * tw + 30, len(rows) * (th + 10) + 10), (25, 25, 25))
        for i, (name, tex, layers) in enumerate(rows):
            a = shown(tex)
            bg = np.array([40.0, 60.0, 110.0])
            con = (bg * (1 - a[..., 3:] / 255) + a[..., :3] * a[..., 3:] / 255).astype(np.uint8)
            sheet.paste(Image.fromarray(con).resize((tw, th), Image.NEAREST), (10, 10 + i * (th + 10)))
            sheet.paste(drawn(layers, ppu), (20 + tw, 10 + i * (th + 10)))
        sheet.save(args.sheet)
        print(args.sheet)


if __name__ == "__main__":
    main()
