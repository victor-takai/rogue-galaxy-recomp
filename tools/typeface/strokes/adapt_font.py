"""A game font's letters taken from a typeface as it draws them and moved
toward the console's (profiles.py's source): the Factory's title is
Helvetica Bold at one size, stretched across, and Rogue Letters Factory is
TeX Gyre Heros Bold's (a free Helvetica) letters, changed only where the
console's differ.

Two steps against the console's letters (word_letters.py's, their cell and
the table's em for them from the base fit, andika_fit_factory.json):
- placed: one scale across, one down and one baseline for every letter (one
  font at one size, as the console's), each letter its own place across;
- adapted: each letter's outline points moved toward the console's pixels
  (the fits' blurred squares), held to the typeface's design: a point moves
  with its neighbours (LAP) and little (MAG), an upright or level line stays
  so (AXIS), a smooth join stays smooth (TURN) and every bend stays as it
  was (CURV). Freer, the curves came out uneven (the c's counter wavy, a
  dent in the a's bowl); the bends held, they stay the typeface's.
It writes the letters (the typeface's units) to the profile's table
(letters_factory.json), which build_font.py makes the font from.

    python -I tools/typeface/strokes/adapt_font.py [--font factory] [--threads 7]
"""
import argparse
import json
import sys
from multiprocessing import Pool
from pathlib import Path

import numpy as np
import torch
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import raster as fg  # noqa: E402
from profiles import PROFILES  # noqa: E402

torch.set_default_dtype(torch.float64)
# The hold on the design (cell pixels): chosen by eye on the Factory's seven
# letters drawn large, 2026-11-28.
LAP, MAG, AXIS, TURN, CURV = 30.0, 0.05, 20.0, 100.0, 60.0
STEPS = 400
LR = 0.02


class Letter:
    """A typeface's glyph as TrueType curves: its points (the typeface's
    units), on-curve flags and contour ends, as raster.Outline has them."""

    def __init__(self, coords, on, ends):
        self.coords = np.asarray(coords, dtype=np.float64).reshape(-1, 2)
        self.on = np.asarray(on, dtype=bool)
        self.ends = list(ends)

    contours = fg.Outline.contours


def source_letters(path, chars):
    """The typeface's glyphs for chars as TrueType curves (a CFF font's
    cubics made quadratic, within a unit), outer contours clockwise."""
    tt = TTFont(str(path))
    gs, cmap = tt.getGlyphSet(), tt.getBestCmap()
    out = {}
    for c in chars:
        pen = TTGlyphPen(None)
        gs[cmap[ord(c)]].draw(Cu2QuPen(pen, 1.0, reverse_direction="CFF " in tt))
        g = pen.glyph()
        out[c] = Letter(list(g.coordinates), [f & 1 for f in g.flags], g.endPtsOfContours)
    return out, tt["head"].unitsPerEm


class Frame:
    """The console's letters and the cell they are drawn in: the base fit's
    em (andika_fit_*.json, the frame's units are its Andika's)."""

    def __init__(self, font):
        prof = PROFILES[font]
        p = json.loads((HERE / prof.base).read_text(encoding="utf-8"))
        upm = TTFont(str(fg.ROOT / "thirdparty/fonts/andika" / prof.andika))["head"].unitsPerEm
        self.ras = fg.Raster(p["cw"], p["ch"], p["em_x"], p["em_y"], p["baseline"], upm)
        self.console = {g.char: g for g in fg.console_glyphs(font)}

    def target(self, c):
        return torch.tensor(np.asarray(self.console[c].cell, dtype=np.float64) / 255.0)


def own_place(frame, c, L, steps=200):
    """A letter alone: its own scale across and down, its place."""
    ras = frame.ras
    plan = fg.plan_tensors(*fg.segment_plan(L))
    P0 = torch.tensor(L.coords)
    x0, y0, x1, y1 = frame.console[c].ink
    lo, hi = P0.min(0).values, P0.max(0).values
    kx = (x1 + 1 - x0) / float((hi[0] - lo[0]) * ras.sx)
    ky = (y1 + 1 - y0) / float((hi[1] - lo[1]) * ras.sy)
    lk = torch.tensor([np.log(kx), np.log(ky)], requires_grad=True)
    tx = torch.tensor(float(x0 - lo[0] * kx * ras.sx), requires_grad=True)
    dy = torch.tensor(float((ras.baseline - (y1 + 1)) / ras.sy - lo[1] * ky), requires_grad=True)
    tb = fg.blur(frame.target(c))
    opt = torch.optim.Adam([lk, tx, dy], lr=LR)
    for _ in range(steps):
        opt.zero_grad()
        k = torch.exp(lk)
        P = torch.stack([P0[:, 0] * k[0], P0[:, 1] * k[1] + dy], -1)
        ((fg.blur(ras.render(P, plan, tx)) - tb) ** 2).sum().backward()
        opt.step()
    k = torch.exp(lk).detach()
    return float(k[0]), float(k[1]), float(dy.detach())


def shared_place(frame, letters, steps=300):
    """One scale across and down and one baseline for every letter, each
    letter its own place across (started from the median of the letters'
    own)."""
    ras = frame.ras
    owns = [own_place(frame, c, L) for c, L in letters.items()]
    lk = torch.tensor([np.log(np.median([o[0] for o in owns])), np.log(np.median([o[1] for o in owns]))],
                      requires_grad=True)
    dy = torch.tensor(float(np.median([o[2] for o in owns])), requires_grad=True)
    plans, P0s, tbs, txs = {}, {}, {}, {}
    for c, L in letters.items():
        plans[c] = fg.plan_tensors(*fg.segment_plan(L))
        P0s[c] = torch.tensor(L.coords)
        tbs[c] = fg.blur(frame.target(c))
        x0, _, x1, _ = frame.console[c].ink
        mid = float((P0s[c][:, 0].min() + P0s[c][:, 0].max()) / 2) * float(torch.exp(lk[0])) * ras.sx
        txs[c] = torch.tensor((x0 + x1 + 1) / 2 - mid, requires_grad=True)
    opt = torch.optim.Adam([lk, dy] + list(txs.values()), lr=LR)
    for _ in range(steps):
        opt.zero_grad()
        k = torch.exp(lk)
        loss = 0.0
        for c in letters:
            P = torch.stack([P0s[c][:, 0] * k[0], P0s[c][:, 1] * k[1] + dy], -1)
            loss = loss + ((fg.blur(ras.render(P, plans[c], txs[c])) - tbs[c]) ** 2).sum()
        loss.backward()
        opt.step()
    k = torch.exp(lk).detach()
    return float(k[0]), float(k[1]), float(dy.detach()), {c: float(t.detach()) for c, t in txs.items()}


def turn_sin(Q, prev, nxt):
    """The sine of the outline's turn at each point."""
    a, b = Q - Q[prev], Q[nxt] - Q
    return (a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]) / (a.norm(dim=1) * b.norm(dim=1) + 1e-9)


def adapt(job):
    """One letter moved toward the console's, held to its design: its
    points (the typeface's units) and the errors before and after."""
    font, c, L, (kx, ky, dy, tx0), threads = job
    torch.set_num_threads(threads)
    frame = Frame(font)
    ras = frame.ras
    plan = fg.plan_tensors(*fg.segment_plan(L))
    P0 = torch.tensor(L.coords)
    base = torch.stack([P0[:, 0] * kx, P0[:, 1] * ky + dy], -1)
    T = frame.target(c)
    tb = fg.blur(T)
    # Each point's neighbours along its contour.
    prev, nxt = [], []
    for idx in L.contours():
        n = len(idx)
        prev += [idx[(k - 1) % n] for k in range(n)]
        nxt += [idx[(k + 1) % n] for k in range(n)]
    prev, nxt = torch.tensor(prev), torch.tensor(nxt)
    cell0 = torch.stack([base[:, 0] * ras.sx, -base[:, 1] * ras.sy], -1)  # cell pixels, y down
    upright, level = [], []
    for i in range(len(L.coords)):
        j = int(nxt[i])
        if L.on[i] and L.on[j]:
            d = cell0[j] - cell0[i]
            if abs(float(d[0])) < 0.02 < abs(float(d[1])):
                upright.append((i, j))
            elif abs(float(d[1])) < 0.02 < abs(float(d[0])):
                level.append((i, j))
    upright = torch.tensor(upright, dtype=torch.long).reshape(-1, 2)
    level = torch.tensor(level, dtype=torch.long).reshape(-1, 2)
    turn0 = turn_sin(cell0, prev, nxt)
    smooth = turn0.abs() < 0.05
    scale = torch.tensor([1.0 / ras.sx, -1.0 / ras.sy])
    U = torch.zeros_like(base, requires_grad=True)  # cell pixels, y down
    tx = torch.tensor(tx0, requires_grad=True)
    opt = torch.optim.Adam([U, tx], lr=LR)
    for _ in range(STEPS):
        opt.zero_grad()
        img = ras.render(base + U * scale, plan, tx)
        ts = turn_sin(cell0 + U, prev, nxt)
        loss = (((fg.blur(img) - tb) ** 2).sum()
                + LAP * ((U - (U[prev] + U[nxt]) / 2) ** 2).sum()
                + MAG * (U ** 2).sum()
                + AXIS * (((U[upright[:, 0], 0] - U[upright[:, 1], 0]) ** 2).sum()
                          + ((U[level[:, 0], 1] - U[level[:, 1], 1]) ** 2).sum())
                + TURN * (ts[smooth] ** 2).sum()
                + CURV * ((ts - turn0) ** 2).sum())
        loss.backward()
        opt.step()
    with torch.no_grad():
        before = fg.measure(ras.render(base, plan, torch.tensor(tx0)), T)
        P = base + U * scale
        after = fg.measure(ras.render(P, plan, tx), T)
        own = torch.stack([P[:, 0] / kx, (P[:, 1] - dy) / ky], -1)
    return c, {"before": round(before, 4), "after": round(after, 4),
               "coords": [[int(round(float(x))), int(round(float(y)))] for x, y in own],
               "on": [int(v) for v in L.on], "ends": [int(e) for e in L.ends]}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--font", default="factory", choices=sorted(n for n, p in PROFILES.items() if p.source))
    ap.add_argument("--threads", type=int, default=7, help="letters adapted at once")
    args = ap.parse_args()
    prof = PROFILES[args.font]
    import word_letters
    chars = "".join(dict.fromkeys("".join(word_letters.SOURCES[args.font].words).replace(" ", "")))
    letters, upm = source_letters(fg.ROOT / "thirdparty/fonts" / prof.source, chars)
    frame = Frame(args.font)
    torch.set_num_threads(8)
    kx, ky, dy, txs = shared_place(frame, letters)
    print(f"one scale {kx:.4f} x {ky:.4f}, baseline {dy:.2f}", flush=True)
    jobs = [(args.font, c, L, (kx, ky, dy, txs[c]), 2) for c, L in letters.items()]
    with Pool(min(args.threads, len(jobs))) as pool:
        done = dict(pool.map(adapt, jobs))
    for c in chars:
        print(f"{c!a}: {done[c]['before']:.3f} -> {done[c]['after']:.3f}")
    table = {"source": prof.source, "units": upm, "scale": [round(kx, 6), round(ky, 6)], "baseline": round(dy, 4),
             "hold": {"lap": LAP, "mag": MAG, "axis": AXIS, "turn": TURN, "curv": CURV}}
    lines = [f" {json.dumps(k)}: {json.dumps(v)}" for k, v in table.items()]
    lines += [f" {json.dumps(c, ensure_ascii=False)}: {json.dumps(done[c])}" for c in chars]
    out = HERE / prof.table
    out.write_text("{\n" + ",\n".join(lines) + "\n}\n", encoding="utf-8", newline="\n")
    print(out)


if __name__ == "__main__":
    main()
