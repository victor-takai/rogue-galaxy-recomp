"""Rogue Letters' accented letters and European marks: each of the European
text's 64 characters (pages.EUR_ACCENTS) drawn with the font's own pen
strokes, fitted to the console's European page.

An accented letter is its base letter's strokes as the font has them
(strokes.json) and a mark's strokes over or under it (an acute, a grave, a
circumflex, a dieresis, a tilde, a cedilla). The console's European page
draws its letters lower than the US page's, to leave room for the marks, and
a capital under a mark lower still: the fit first finds how the font's
letters lie in that page (its ASCII letters: a scale across and down, the
baseline's row; Work.frame), and how much lower a capital under a mark is,
then, for each accented letter, where the letter stands and the mark's nodes
and pen. A mark is then given one drawing for the small letters and one for
the capitals (the mean of its fits; each letter keeps where it sits across),
and put back in the US cell's measures, the font's own.

The other marks are drawn whole: the dashes, the guillemets, the ring, the
sharp s, the joined OE and oe and the ordinals from skeletons in the box the
console's ink takes (WHOLE); the inverted marks and the opening quotes are the
font's own marks turned round, the closing ones the font's own (FROM).

The table (accents.json, the names' accents_name.json) holds, a character:
its base (the letter, how much lower it is drawn, whether without its dot)
and its parts, each a pen and strokes as the skeletons write them, with the
nodes fitted. stroke_fit.py's --assemble draws them into the font
(add_to_font).

    python -I tools/typeface/strokes/accents.py --font normal [--chars éè] [--sheet OUT.png]

Needs the disc and the European text extracted (disc/EU), as make_table.py's
European fonts; a fit of every character takes about ten minutes.
"""
import argparse
import json
import sys
import unicodedata
from pathlib import Path

import numpy as np
import torch

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
import raster as fg  # noqa: E402
import stroke_fit as sf  # noqa: E402

# The table of a font's accents, beside the tools.
# (The menus' font is the message font's with another t and l: its accents too.)
TABLES = {"normal": "accents.json", "menu": "accents.json", "name": "accents_name.json"}
# The European page each font's accents are fitted to (pages.EUR_FONTS).
PAGES = {"normal": "normal_eur", "name": "name_eur"}
# The room left of a mark drawn whole, in cell pixels.
SIDE = 0.7
# The letters the frame is fitted on.
FRAME_CHARS = "EHONaeonx"
# The capitals the lowering of a capital under a mark is found on.
CAP_CHARS = "ÉÈÙÚÒÓ"
# A mark's name by its combining character.
COMBINING = {"̀": "grave", "́": "acute", "̂": "circumflex", "̈": "dieresis",
             "̃": "tilde", "̧": "cedilla"}
# The miter limit of a mark's corners (a circumflex's and a guillemet's are pointed).
MARK_LIMIT = 4.0

# Marks drawn whole, in the box of the console's ink: (0,0) its top left,
# (1,1) its bottom right, half a pen inside it.
WHOLE = {
    "–": ["0,0.5 1,0.5"],
    "—": ["0,0.5 1,0.5"],
    "―": ["0,0.5 1,0.5"],
    "«": ["0.45,0 0,0.5c 0.45,1", "1,0 0.55,0.5c 1,1"],
    "»": ["0,0 0.45,0.5c 0,1", "0.55,0 1,0.5c 0.55,1"],
    "°": ["0.5,0 1,0.5 0.5,1 0,0.5 z"],
}
# A guillemet drawn as the other's mirror image.
MIRRORED = {"»": "«"}
# Marks that are one of the font's own: (its character, turned round). (The
# closing quotes are the font's own apostrophe and quotes: build_font.py
# gives those their code points.)
FROM = {"‘": ("'", True), "“": ('"', True), "„": ('"', False), "¡": ("!", True),
        "¿": ("?", True)}
# The marks of WHOLE drawn with a lighter pen to start from.
LIGHT = "°«»"
# Marks whose drawing is held as it is, only its box and the pen's size
# fitted (fitted node by node, the sharp s came out lumpy under the names'
# heavy pen): the stem bending over into two bowls, the lower one closing on
# the stem as the console's does.
HELD = {"ß": ["0.06,1.09 0.06,0.3 0.22,0.04 0.55,0.0 0.78,0.12 0.74,0.32 0.45,0.46c 0.9,0.56 1,0.76 "
                "0.86,0.95 0.55,1 0.2,1"]}
# Two of the font's own letters joined, squeezed across: the first's right
# side lies on the second's left (the O's on the E's stem, as the console's).
JOINED = {"Œ": "OE", "œ": "oe"}
# The ordinals: the font's own letter, small, in the box of the console's ink.
SMALL = {"ª": "a", "º": "o"}


def decompose(c):
    """(base, mark) of an accented letter, or None."""
    d = unicodedata.normalize("NFD", c)
    if len(d) == 2 and d[1] in COMBINING:
        return d[0], COMBINING[d[1]]
    return None


def mark_specs(mark, box, pen):
    """A mark's skeleton to start from, in the box (x0, y0, x1, y1; cell
    pixels, the ink's edges) the console's mark takes."""
    x0, y0, x1, y1 = box
    h = pen / 2
    xa, xb, ya, yb = x0 + h, x1 - h, y0 + h, y1 - h
    xm = (x0 + x1) / 2
    if yb < ya + 0.3:
        ya, yb = (y0 + y1) / 2 - 0.3, (y0 + y1) / 2 + 0.3
    if mark == "acute":
        return [f"{xa:.2f},{yb:.2f} {xb:.2f},{ya:.2f}"]
    if mark == "grave":
        return [f"{xa:.2f},{ya:.2f} {xb:.2f},{yb:.2f}"]
    if mark == "circumflex":
        return [f"{xa:.2f},{yb:.2f} {xm:.2f},{ya:.2f}c {xb:.2f},{yb:.2f}"]
    if mark == "dieresis":
        r = max(0.6, min(1.1, (y1 - y0) / 2))
        ym = (y0 + y1) / 2
        return [f"dot {x0 + r:.2f},{ym:.2f} {r:.2f},{r:.2f}", f"dot {x1 - r:.2f},{ym:.2f} {r:.2f},{r:.2f}"]
    if mark == "tilde":
        w = xb - xa
        return [f"{xa:.2f},{yb:.2f} {xa + w * 0.28:.2f},{ya:.2f} {xa + w * 0.72:.2f},{yb:.2f} {xb:.2f},{ya:.2f}"]
    if mark == "cedilla":
        return [f"{xm:.2f},{y0:.2f} {xb:.2f},{(ya + yb) / 2:.2f} {xm:.2f},{yb:.2f} {xa:.2f},{yb - 0.2:.2f}"]
    raise ValueError(mark)


def in_box(specs, box, pen):
    """WHOLE's skeletons with their nodes in the cell: the unit box on the
    ink's box, half a pen inside it."""
    x0, y0, x1, y1 = box
    h = pen / 2
    out = []
    for spec in specs:
        toks = []
        for t in spec.split():
            if "," not in t:
                toks.append(t)
                continue
            kind = t[-1] if t[-1] in "cshtuj" else ""
            u, v = (float(a) for a in (t[:-1] if kind else t).split(","))
            toks.append(f"{x0 + h + u * (x1 - x0 - 2 * h):.3f},{y0 + h + v * (y1 - y0 - 2 * h):.3f}{kind}")
        out.append(" ".join(toks))
    return out


class Frame:
    """How the font's letters lie in the European page: a point (x, y) of the
    US cell goes to (tx + rx * x, bl + ry * (y - bl_us)), tx the letter's own."""

    def __init__(self, rx, ry, bl, bl_us):
        self.rx, self.ry, self.bl, self.bl_us = rx, ry, bl, bl_us

    def lower(self, k):
        """The frame of a letter drawn k as tall on the same baseline."""
        return Frame(self.rx, self.ry * k, self.bl, self.bl_us)

    def nodes(self, st, P, tx):
        """A stroke's nodes of the US cell in the European page's."""
        if st.dot or st.comma:  # a centre and radii
            return torch.stack([torch.stack([tx + self.rx * P[0, 0], self.bl + self.ry * (P[0, 1] - self.bl_us)]),
                                torch.stack([self.rx * P[1, 0], self.ry * P[1, 1]])])
        return torch.stack([tx + self.rx * P[:, 0], self.bl + self.ry * (P[:, 1] - self.bl_us)], -1)

    def back(self, st, P, tx):
        """The other way: the European page's nodes in the US cell's."""
        if st.dot or st.comma:
            return torch.stack([torch.stack([(P[0, 0] - tx) / self.rx, self.bl_us + (P[0, 1] - self.bl) / self.ry]),
                                torch.stack([P[1, 0] / self.rx, P[1, 1] / self.ry])])
        return torch.stack([(P[:, 0] - tx) / self.rx, self.bl_us + (P[:, 1] - self.bl) / self.ry], -1)

    def pen(self, pen):
        return pen * torch.tensor([self.rx, self.ry])

    def pen_back(self, pen):
        return pen / torch.tensor([self.rx, self.ry])


def turned(strokes, Ps):
    """The strokes turned half round about their middle: a comma's radii
    negative (its outline turned), a dot's kept."""
    flat = torch.cat([sf.flatten_stroke(st, P)[0] for st, P in zip(strokes, Ps)])
    mid = (flat.min(0).values + flat.max(0).values)
    out = []
    for st, P in zip(strokes, Ps):
        if st.dot or st.comma:
            out.append(torch.stack([mid - P[0], -P[1] if st.comma else P[1]]))
        else:
            out.append(mid - P)
    return out


def extent(strokes, Ps):
    """(x0, y0, x1, y1) of the strokes' centre lines."""
    flat = torch.cat([sf.flatten_stroke(st, P)[0] for st, P in zip(strokes, Ps)])
    lo, hi = flat.min(0).values, flat.max(0).values
    return float(lo[0]), float(lo[1]), float(hi[0]), float(hi[1])


class Work:
    """A font's strokes and the European page's cells."""

    def __init__(self, font, limit=2.0):
        import pages
        sf.use(font)
        self.font, self.limit = font, limit
        self.table = sf.load_table()
        self.base = json.loads(sf.BASE.read_text(encoding="utf-8"))
        eur = pages.load_fonts_eur(fg.ROOT / "disc")[PAGES[font]]
        self.console = {g.char: g for g in eur if g.char and g.ink}
        self.cw, self.ch = eur[0].cell.size
        self.ras = sf.StrokeRaster(self.cw, self.ch, limit)

    def target(self, c):
        return torch.tensor(np.asarray(self.console[c].cell, dtype=np.float64) / 255.0)

    def ink(self, c):
        return np.asarray(self.console[c].cell) >= 64

    def letter(self, c, dotless=False):
        """A letter's strokes, nodes and pen from the font's table; dotless:
        without its dot (the i under a mark)."""
        strokes, Ps, pen = sf.table_strokes(self.table, c)
        if dotless:
            keep = [k for k, st in enumerate(strokes) if not st.dot]
            strokes, Ps = [strokes[k] for k in keep], [Ps[k] for k in keep]
        return strokes, Ps, pen

    def limit_for(self, c):
        return sf.LIMIT_FOR.get(c, self.limit)

    def frame(self, steps=120):
        """The frame fitted on FRAME_CHARS: the scales and the baseline's row
        (each letter's place across fitted with them)."""
        chars = [c for c in FRAME_CHARS if c in self.console and c in self.table]
        letters = {c: self.letter(c) for c in chars}
        lr = torch.zeros(2, requires_grad=True)  # log scales
        bl_us = self.base["baseline"]
        bl = torch.tensor(float(bl_us), requires_grad=True)
        tx = torch.zeros(len(chars), requires_grad=True)
        with torch.no_grad():  # each letter starts with its ink's left edge on the console's
            for k, c in enumerate(chars):
                tx[k] = self.console[c].ink[0] + 0.7 - extent(*letters[c][:2])[0]
        opt = torch.optim.Adam([{"params": [lr], "lr": 0.004}, {"params": [bl, tx], "lr": 0.03}])
        for it in range(steps):
            opt.zero_grad()
            rx, ry = torch.exp(lr[0]), torch.exp(lr[1])
            loss = 0
            for k, c in enumerate(chars):
                strokes, Ps, pen = letters[c]
                nodes = []
                for st, P in zip(strokes, Ps):
                    if st.dot or st.comma:
                        nodes.append(torch.stack([torch.stack([tx[k] + rx * P[0, 0], bl + ry * (P[0, 1] - bl_us)]),
                                                  torch.stack([rx * P[1, 0], ry * P[1, 1]])]))
                    else:
                        nodes.append(torch.stack([tx[k] + rx * P[:, 0], bl + ry * (P[:, 1] - bl_us)], -1))
                img = self.ras.render(strokes, nodes, pen * torch.stack([rx, ry]),
                                      2.0 if it < steps // 2 else 1.0, self.limit_for(c))
                loss = loss + sf.loss_img(img, self.target(c))
            loss.backward()
            opt.step()
        return (Frame(float(torch.exp(lr[0]).detach()), float(torch.exp(lr[1]).detach()), float(bl.detach()), bl_us),
                float(loss.detach()) / len(chars))

    def draw(self, strokes, Ps, pen, limit=None):
        with torch.no_grad():
            return self.ras.render(strokes, Ps, pen, limit=limit or self.limit)

    def fit_free(self, specs, T, pen0, under=None, steps=300, pull=0.01, limit=MARK_LIMIT):
        """Strokes fitted to a cell, over an image already drawn (a base
        letter): their nodes and the pen's size."""
        strokes = [sf.Stroke(s) for s in specs]
        Ps = [torch.tensor(st.xy0, requires_grad=True) for st in strokes]
        P0 = [P.detach().clone() for P in Ps]
        lpen = torch.zeros((), requires_grad=True)
        base_pen = torch.tensor([pen0, pen0])
        opt = torch.optim.Adam([{"params": Ps, "lr": 0.03}, {"params": [lpen], "lr": 0.005}])
        for it in range(steps):
            opt.zero_grad()
            sharp = 3.0 if it < steps // 3 else (2.0 if it < 2 * steps // 3 else 1.0)
            img = self.ras.render(strokes, Ps, base_pen * torch.exp(lpen), sharp, limit)
            if under is not None:
                img = torch.maximum(under, img)
            loss = sf.loss_img(img, T) + pull * sum(((P - Q) ** 2).sum() for P, Q in zip(Ps, P0))
            loss.backward()
            opt.step()
        return strokes, [P.detach() for P in Ps], (base_pen * torch.exp(lpen)).detach()

    def place_base(self, fr, b, dotless, T, keep, tx0):
        """The base letter's place across: the best of a row of places on
        the console's rows kept. Returns (tx, its image)."""
        strokes, Ps, pen = self.letter(b, dotless)
        best = None
        for d in np.arange(-1.0, 1.01, 0.125):
            img = self.draw(strokes, [fr.nodes(st, P, tx0 + d) for st, P in zip(strokes, Ps)], fr.pen(pen),
                            self.limit_for(b))
            e = float(sf.loss_img(img * keep, T * keep))
            if best is None or e < best[0]:
                best = (e, tx0 + float(d), img)
        return best[1], best[2]

    def fit_accent(self, fr, c, cap, steps=300):
        """An accented letter: its base's place across, then its mark's nodes
        and pen over the letter drawn there (the European page's measures)."""
        b, mark = decompose(c)
        dotless = b == "i"
        low = cap if b.isupper() and mark != "cedilla" else 1.0
        bf = fr.lower(low)
        strokes, Ps, pen = self.letter(b, dotless)
        T, ink = self.target(c), self.ink(c)
        x0, y0, x1, _ = extent(strokes, [bf.nodes(st, P, 0.0) for st, P in zip(strokes, Ps)])
        top = y0 - float(bf.pen(pen)[1]) / 2
        # The mark is the ink above the base's rows (a cedilla: under the baseline).
        rows = (np.arange(self.ch) >= int(round(fr.bl)) + 1 if mark == "cedilla"
                else np.arange(self.ch) < int(round(top - 0.2)))
        part = ink & rows[:, None]
        if not part.any():
            raise SystemExit(f"{c!r}: no ink of a {mark} in the console's cell (the base's top at {top:.1f})")
        yy, xx = np.nonzero(part)
        box = (float(xx.min()), float(yy.min()), float(xx.max()) + 1, float(yy.max()) + 1)
        _, xb = np.nonzero(ink & ~rows[:, None])
        keep = torch.tensor(~rows, dtype=torch.float64)[:, None]
        tx, under = self.place_base(bf, b, dotless, T, keep, (xb.min() + xb.max() + 1) / 2 - (x0 + x1) / 2)
        pen0 = float(fr.pen(pen).mean()) * 0.8
        specs = mark_specs(mark, box, pen0)
        marks, mPs, mpen = self.fit_free(specs, T, pen0, under, steps)
        img = torch.maximum(under, self.draw(marks, mPs, mpen, MARK_LIMIT))
        return {"base": b, "mark": mark, "low": low, "dotless": dotless, "tx": tx, "specs": specs, "strokes": marks,
                "nodes": mPs, "pen": mpen, "error": fg.measure(img, T)}

    def box_of(self, c):
        yy, xx = np.nonzero(self.ink(c))
        return (float(xx.min()), float(yy.min()), float(xx.max()) + 1, float(yy.max()) + 1)

    def fit_whole(self, fr, c, steps=400):
        """A mark drawn whole from WHOLE's skeleton, fitted in the console's cell."""
        T = self.target(c)
        pen0 = float(fr.pen(self.letter("o")[2]).mean()) * (0.75 if c in LIGHT else 1.0)
        specs = in_box(WHOLE[c], self.box_of(c), pen0)
        strokes, Ps, pen = self.fit_free(specs, T, pen0, None, steps, pull=0.004)
        return {"specs": specs, "strokes": strokes, "nodes": Ps, "pen": pen,
                "error": fg.measure(self.draw(strokes, Ps, pen, MARK_LIMIT), T)}

    def own(self, fr, src, Ps, pen, error=None):
        strokes = self.letter(src)[0]
        f = {"specs": list(sf.SKELETONS[src]), "strokes": strokes, "nodes": Ps, "pen": pen,
             "limit": self.limit_for(src)}
        if error is not None:
            f["error"] = error
        return f

    def fit_joined(self, fr, c):
        """Two of the font's letters across the console's ink, the place
        where they meet the best of a row."""
        T = self.target(c)
        X0, _, X1, _ = self.box_of(c)
        both = []
        for src in JOINED[c]:
            strokes, Ps, pen = self.letter(src)
            Ps = [fr.nodes(st, P, 0.0) for st, P in zip(strokes, Ps)]
            both.append((src, strokes, Ps, fr.pen(pen), extent(strokes, Ps)))
        left = X0 + float(both[0][3][0]) / 2
        right = X1 - float(both[1][3][0]) / 2
        best = None
        def placed_at(k, xa, xb):
            src, strokes, Ps, pen, e = both[k]
            r = (xb - xa) / (e[2] - e[0])
            Q = [torch.stack([xa + (P[:, 0] - e[0]) * r, P[:, 1]], -1) for P in Ps]
            return (src, Q, pen), self.draw(strokes, Q, pen, self.limit_for(src))

        for at in np.arange(0.30, 0.651, 0.0125):
            mid = left + at * (right - left)
            second, img2 = placed_at(1, mid, right)
            for over in np.arange(-0.75, 0.751, 0.125):  # the first's side left or right of the second's
                first, img1 = placed_at(0, left, mid + over)
                err = fg.measure(torch.maximum(img1, img2), T)
                if best is None or err < best[0]:
                    best = (err, [first, second], (float(at), float(over)))
        err, placed, at = best
        f = self.own(fr, *placed[0], error=err)
        f["more"] = [self.own(fr, *placed[1])]
        f["at"] = at
        return f

    def fit_small(self, fr, c):
        """One of the font's letters small, on the console's ink; its pen the
        best of a row of lighter ones."""
        src = SMALL[c]
        T = self.target(c)
        X0, Y0, X1, Y1 = self.box_of(c)
        strokes, Ps, pen = self.letter(src)
        Ps = [fr.nodes(st, P, 0.0) for st, P in zip(strokes, Ps)]
        e = extent(strokes, Ps)
        best = None
        for k in np.arange(0.55, 1.001, 0.05):
            q = fr.pen(pen) * float(k)
            hx, hy = float(q[0]) / 2, float(q[1]) / 2
            for grow in np.arange(-0.4, 0.41, 0.1):  # the box a little larger or smaller than the ink's
                xa, xb, ya, yb = X0 + hx - grow, X1 - hx + grow, Y0 + hy - grow, Y1 - hy + grow
                kx, ky = (xb - xa) / (e[2] - e[0]), (yb - ya) / (e[3] - e[1])
                Q = [torch.stack([xa + (P[:, 0] - e[0]) * kx, ya + (P[:, 1] - e[1]) * ky], -1) for P in Ps]
                err = fg.measure(self.draw(strokes, Q, q, self.limit_for(src)), T)
                if best is None or err < best[0]:
                    best = (err, Q, q)
        return self.own(fr, src, best[1], best[2], error=best[0])

    def fit_held(self, fr, c):
        """A mark of HELD: its skeleton in the console's ink box, the box's
        sides and the pen's size moved a step at a time while the error falls."""
        T = self.target(c)
        o = float(fr.pen(self.letter("o")[2]).mean())
        X0, Y0, X1, Y1 = self.box_of(c)

        def at(q):  # the box's place across, its width more, its top, its bottom, the pen's share
            pen0 = o * q[4]
            specs = in_box(HELD[c], (X0 + q[0], Y0 + q[2], X1 + q[0] + q[1], Y1 + q[3]), pen0)
            strokes, Ps, pen = self.fit_free(specs, T, pen0, None, 0)
            return fg.measure(self.draw(strokes, Ps, pen, MARK_LIMIT), T), specs, strokes, Ps, pen

        q = [0.0, 0.0, 0.0, 0.0, 1.0]
        best = at(q)
        for step in (0.5, 0.25, 0.125):
            moved = True
            while moved:
                moved = False
                for i in range(5):
                    for d in (step, -step):
                        q2 = list(q)
                        q2[i] += d * (0.1 if i == 4 else 1.0)
                        r = at(q2)
                        if r[0] < best[0] - 1e-4:
                            q, best, moved = q2, r, True
        err, specs, strokes, Ps, pen = best
        return {"specs": specs, "strokes": strokes, "nodes": Ps, "pen": pen, "error": err}

    def fit_from(self, fr, c):
        """A mark that is one of the font's own, turned round or not: placed
        where the console's ink is (its ink's box on the console's)."""
        src, turn = FROM[c]
        strokes, Ps, pen = self.letter(src)
        Ps = [fr.nodes(st, P, 0.0) for st, P in zip(strokes, Ps)]
        if turn:
            Ps = turned(strokes, Ps)
        T = self.target(c)
        img = self.draw(strokes, Ps, fr.pen(pen), self.limit_for(src))
        yy, xx = np.nonzero(img.numpy() >= 0.25)
        bx = self.box_of(c)
        dx0 = (bx[0] + bx[2]) / 2 - (xx.min() + xx.max() + 1) / 2
        dy0 = (bx[1] + bx[3]) / 2 - (yy.min() + yy.max() + 1) / 2
        best = None
        for dx in np.arange(-0.75, 0.76, 0.125):
            for dy in np.arange(-0.75, 0.76, 0.125):
                d = torch.tensor([dx0 + dx, dy0 + dy])
                Q = [torch.stack([P[0] + d, P[1]]) if st.dot or st.comma else P + d for st, P in zip(strokes, Ps)]
                e = fg.measure(self.draw(strokes, Q, fr.pen(pen), self.limit_for(src)), T)
                if best is None or e < best[0]:
                    best = (e, Q)
        return {"specs": list(sf.SKELETONS[src]), "strokes": strokes, "nodes": best[1], "pen": fr.pen(pen),
                "error": best[0], "limit": self.limit_for(src)}


def even_marks(fits):
    """One drawing a mark for the small letters and one for the capitals:
    the mean of its fits' nodes about their middles, the mean pen, the mean
    height over the baseline; each letter keeps its mark's place across. The
    i's marks stay their own (narrower, over a stem)."""
    groups = {}
    for c, f in fits.items():
        if f["base"] == "i":
            continue
        groups.setdefault((f["mark"], f["base"].isupper()), []).append(c)
    for chars in groups.values():
        mids = {}
        for c in chars:
            x0, y0, x1, y1 = extent(fits[c]["strokes"], fits[c]["nodes"])
            mids[c] = torch.tensor([(x0 + x1) / 2, (y0 + y1) / 2])
        n = len(chars)
        y = sum(float(m[1]) for m in mids.values()) / n
        pen = sum(fits[c]["pen"] for c in chars) / n
        shape = []
        for k, st in enumerate(fits[chars[0]]["strokes"]):
            rel = []
            for c in chars:
                P = fits[c]["nodes"][k]
                rel.append(torch.stack([P[0] - mids[c], P[1]]) if st.dot else P - mids[c])
            shape.append(sum(rel) / n)
        for c in chars:
            mid = torch.tensor([float(mids[c][0]), y])
            fits[c]["nodes"] = [torch.stack([P[0] + mid, P[1]]) if st.dot else P + mid
                                for st, P in zip(fits[c]["strokes"], shape)]
            fits[c]["pen"] = pen


def entry_of(fr, f):
    """The table's entry: the parts' nodes and pens in the US cell's measures."""
    tx = f.get("tx", 0.0)
    nodes = [fr.back(st, P, tx) for st, P in zip(f["strokes"], f["nodes"])]
    e = {"parts": [{"pen": [round(float(v), 4) for v in fr.pen_back(f["pen"])],
                    "specs": f["specs"], "limit": f.get("limit", MARK_LIMIT),
                    "nodes": [[[round(float(x), 3), round(float(y), 3)] for x, y in P] for P in nodes]}]}
    for more in f.get("more", []):
        e["parts"] += entry_of(fr, more)["parts"]
    if "base" in f:
        e["base"] = {"char": f["base"], "low": f["low"], "dotless": f["dotless"]}
    return e


def entry_strokes(letter, baseline, limit_for, e):
    """An entry's parts as (strokes, nodes, pen, limit), its base's first
    (lowered about the baseline), in the US cell's measures. letter(c,
    dotless) gives a letter's strokes, nodes and pen."""
    parts = []
    if "base" in e:
        b = e["base"]
        strokes, Ps, pen = letter(b["char"], b["dotless"])
        k = b["low"]
        low = []
        for st, P in zip(strokes, Ps):
            if st.dot or st.comma:
                low.append(torch.stack([torch.stack([P[0, 0], baseline + k * (P[0, 1] - baseline)]),
                                        torch.stack([P[1, 0], k * P[1, 1]])]))
            else:
                low.append(torch.stack([P[:, 0], baseline + k * (P[:, 1] - baseline)], -1))
        parts.append((strokes, low, pen * torch.tensor([1.0, k]), limit_for(b["char"])))
    for p in e["parts"]:
        parts.append(([sf.Stroke(s) for s in p["specs"]], [torch.tensor(n) for n in p["nodes"]],
                      torch.tensor(p["pen"]), p["limit"]))
    return parts


def entry_image(w, fr, e, T):
    """An entry drawn in the European page's cell at its best place across
    (and down, without a base: the typeface table places a sign so), and its
    error there."""
    parts = entry_strokes(w.letter, w.base["baseline"], w.limit_for, e)
    x0 = min(extent(s, P)[0] for s, P, _, _ in parts)
    _, xx = np.nonzero(T.numpy() >= 0.25)
    best = None
    for dy in ([0.0] if "base" in e else np.arange(-0.5, 0.51, 0.125)):
        f2 = Frame(fr.rx, fr.ry, fr.bl + float(dy), fr.bl_us)
        for d in np.arange(-1.5, 1.51, 0.125):
            tx = float(xx.min()) + 0.7 - x0 * fr.rx + d
            img = None
            for strokes, Ps, pen, limit in parts:
                one = w.draw(strokes, [f2.nodes(st, P, tx) for st, P in zip(strokes, Ps)], f2.pen(pen), limit)
                img = one if img is None else torch.maximum(img, one)
            err = fg.measure(img, T)
            if best is None or err < best[0]:
                best = (err, img)
    return best


def add_to_font(tt, font, letter, limit_for, baseline, sx, sy, txs, names):
    """The table's characters drawn into a font being assembled
    (stroke_fit.assemble_step): letter(c, dotless) gives a letter's strokes,
    nodes and pen, sx and sy are cell pixels a font unit, txs each letter's
    place in the em (the cell column of the em's origin), names the glyph
    each character takes. An accented letter stands where its base does, as
    wide; a mark drawn whole SIDE from the origin. Returns {character: glyph}."""
    import pathops
    from fontTools.pens.areaPen import AreaPen
    from fontTools.pens.cu2quPen import Cu2QuPen
    from fontTools.pens.reverseContourPen import ReverseContourPen
    from fontTools.pens.ttGlyphPen import TTGlyphPen
    from fontTools.ttLib.tables import ttProgram
    glyf, hmtx = tt["glyf"], tt["hmtx"]
    done = {}
    for c, e in load(font).items():
        parts = entry_strokes(letter, baseline, limit_for, e)
        if "base" in e:
            tx = txs[e["base"]["char"]]
        else:
            tx = min(extent(st, P)[0] - float(pen[0]) / 2 for st, P, pen, _ in parts) - SIDE
        merged = pathops.Path()
        for strokes, Ps, pen, limit in parts:
            g = sf.outline_glyph(strokes, Ps, pen, (sx, sy, tx, baseline), limit)
            path = pathops.Path()
            g.draw(path.getPen(), glyf)
            path.simplify(fix_winding=True, keep_starting_points=False)
            merged = pathops.op(merged, path, pathops.PathOp.UNION)
        merged.simplify(fix_winding=True, keep_starting_points=False)
        area = AreaPen()
        merged.draw(area)
        pen_tt = TTGlyphPen(None)
        merged.draw(Cu2QuPen(ReverseContourPen(pen_tt) if area.value > 0 else pen_tt, max_err=1.0,
                             reverse_direction=False))
        g = pen_tt.glyph()
        g.program = ttProgram.Program()
        g.program.fromBytecode(b"")
        name = names[c]
        glyf[name] = g
        g.recalcBounds(glyf)
        if "base" in e:
            hmtx[name] = (hmtx[names[e["base"]["char"]]][0], g.xMin)
        else:
            hmtx[name] = (g.xMax + int(round(SIDE / sx)), g.xMin)
        for cmap in tt["cmap"].tables:
            if cmap.isUnicode():
                cmap.cmap[ord(c)] = name
        done[c] = name
    return done


def load(font):
    path = HERE / TABLES[font]
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}


def write(font, table):
    import pages
    order = [c for c in pages.EUR_ACCENTS if c in table]
    lines = [f" {json.dumps(c, ensure_ascii=False)}: {json.dumps(table[c], ensure_ascii=False)}" for c in order]
    (HERE / TABLES[font]).write_text("{\n" + ",\n".join(lines) + "\n}\n", encoding="utf-8", newline="\n")


def sheet(path, cells, per=8, k=8):
    """A picture of (label, console cell, fitted image) pairs, enlarged."""
    from PIL import Image, ImageDraw, ImageFont
    ch, cw = cells[0][1].shape
    rows = (len(cells) + per - 1) // per
    im = Image.new("RGB", (per * (2 * cw * k + 10), rows * (ch * k + 20)), (30, 30, 60))
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype("arial.ttf", 14)
    for i, (label, a, b) in enumerate(cells):
        x, y = (i % per) * (2 * cw * k + 10), (i // per) * (ch * k + 20)
        for j, arr in enumerate((a, b)):
            g = Image.fromarray((np.clip(arr, 0, 1) * 255).astype(np.uint8)).resize((cw * k, ch * k), Image.NEAREST)
            im.paste(g, (x + j * (cw * k + 2), y))
        d.text((x + 2, y + ch * k + 2), label, font=f, fill=(255, 255, 0))
    im.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--font", default="normal", choices=sorted(TABLES))
    ap.add_argument("--chars", default=None, help="the characters to fit (default: every one)")
    ap.add_argument("--sheet", type=Path, default=None, help="a picture of the table's characters beside the console's")
    ap.add_argument("--frame", action="store_true", help="fit the frame again (kept in build/ otherwise)")
    ap.add_argument("--no-fit", action="store_true", help="only the sheet, from the table")
    ap.add_argument("--threads", type=int, default=8)
    args = ap.parse_args()
    torch.set_num_threads(args.threads)
    import pages
    w = Work(args.font)
    cache = sf.OUT / "eur_frame.json"
    v = json.loads(cache.read_text(encoding="utf-8")) if cache.exists() and not args.frame else {}
    if "rx" not in v:
        fr, loss = w.frame()
        v = {"rx": fr.rx, "ry": fr.ry, "bl": fr.bl, "loss": loss}
    fr = Frame(v["rx"], v["ry"], v["bl"], w.base["baseline"])
    if "cap" not in v:
        tried = {}
        for cap in (1.0, 0.97, 0.94, 0.91, 0.88, 0.85):
            tried[cap] = sum(w.fit_accent(fr, c, cap, steps=150)["error"] for c in CAP_CHARS)
            print(f"capitals under a mark {cap} as tall: error {tried[cap]:.3f}", flush=True)
        v["cap"] = min(tried, key=tried.get)
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(v), encoding="utf-8")
    cap = v["cap"]
    print(f"frame: across {fr.rx:.4f}, down {fr.ry:.4f}, baseline {fr.bl:.3f} (US {fr.bl_us:.3f}); "
          f"a capital under a mark {cap} as tall", flush=True)
    table = load(args.font)
    chars = args.chars or pages.EUR_ACCENTS
    if not args.no_fit:
        fits = {}
        for c in chars:
            if decompose(c):
                fits[c] = w.fit_accent(fr, c, cap)
            elif c in FROM:
                fits[c] = w.fit_from(fr, c)
            elif c in JOINED:
                fits[c] = w.fit_joined(fr, c)
            elif c in SMALL:
                fits[c] = w.fit_small(fr, c)
            elif c in HELD:
                fits[c] = w.fit_held(fr, c)
            elif c in WHOLE and c not in MIRRORED:
                fits[c] = w.fit_whole(fr, c)
            else:
                continue
            print(f"{c!a} {fits[c].get('base', '')} {fits[c].get('mark', '')}: fit {fits[c]['error']:.3f}  "
                  f"pen {[round(float(x), 2) for x in fits[c]['pen']]}", flush=True)
        if not args.chars:
            even_marks({c: f for c, f in fits.items() if "base" in f})
        for c, f in fits.items():
            table[c] = entry_of(fr, f)
        for c, src in MIRRORED.items():
            if src in table and c in chars:
                e = json.loads(json.dumps(table[src]))
                for p in e["parts"]:
                    xs = [x for P in p["nodes"] for x, _ in P]
                    turn = min(xs) + max(xs)
                    p["nodes"] = [[[round(turn - x, 3), y] for x, y in P] for P in p["nodes"]]
                table[c] = e
        write(args.font, table)
    cells, total = [], 0.0
    for c in pages.EUR_ACCENTS:
        if c in table and (not args.chars or c in args.chars):
            err, img = entry_image(w, fr, table[c], w.target(c))
            total += err
            cells.append((f"{c} {err:.2f}", w.target(c).numpy(), img.numpy()))
            print(f"{c!a} in the table: error {err:.3f}", flush=True)
    print(f"{len(cells)} characters, mean error {total / max(len(cells), 1):.3f}")
    if args.sheet and cells:
        sheet(args.sheet, cells)
        print(args.sheet)


if __name__ == "__main__":
    main()
