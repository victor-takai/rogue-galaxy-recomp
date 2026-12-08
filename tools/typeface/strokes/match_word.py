"""A picture word's letters moved until the game's picture of the word,
brought down to the console's size, is the console's, pixel for pixel as far
as it goes: the briefing screen's "Story" (story_font.py).

The game takes over a minute to show one change (word_loop.py). This draws
the word as the game does (typeface_letters.cpp's draw: the outlines at 32
render pixels a cell pixel, leant, thinned by the table's growth, ringed by
the dark edge, averaged to the picture's 4 a cell pixel, the core in its
row's colour over the edge), from the letters' points and the table's fit,
in a few hundredths of a second, and then:
- checks itself against the game's own picture of the word (a sheet of
  word_loop.py's): where the word stands, the colours, and how many pixels
  of the console's size the two differ by. It must be a handful, or what
  follows is not about the game;
- follows the game's rule for the word's place: its ink's box is centred
  on the console word's, so a point moved at the word's left or right end
  moves the whole word (the first run here missed it: 42 pixels off by this
  drawing were 322 in the game);
- moves each point of each letter a little, one way and the other, keeping
  a move when fewer pixels differ from the console's (word_loop.py's count,
  and the summed difference), less a hold on the outline's smoothness (a
  point moved apart from its neighbours), until no move helps.
It writes the letters to --out as letters_story.json has them; the game's
own picture (word_loop.py) is the judge of the result.

A point moved alone left the outlines shaky, drawn large (the user,
2026-11-30): a move takes a stretch of the curve with it (--steps), and
changes read off the pixels by eye are weighed one by one (--groups).

The console's dark edge is not a ring of one width around the letter: with
an outline of its own for each letter's edge, moved as the letters', 7
pixels stayed off of 52. It was tried and taken out: drawn large, the
uneven edge looked like a small picture enlarged.

    python -I tools/typeface/strokes/match_word.py SHEET.png [--sweeps 6] [--hold 0.003]
    python -I tools/typeface/strokes/match_word.py SHEET.png --groups CHANGES.json

Needs fontTools, numpy and torch (the fonts project's environment).
"""
import argparse
import copy
import json
import re
import sys
from pathlib import Path

import numpy as np
import torch
import torch.nn.functional as F
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE))
import story_font  # noqa: E402

WORD = "Story"
R = 32  # render pixels a cell pixel (typeface_letters.cpp's kRender)
S = 4  # the sheet's pixels a cell pixel
GROUND = np.array([63.0, 104.0, 160.0])  # the sheet's blue


def table_fit(text):
    """The word's fit in the table: em across and down, baseline, growth,
    the pen's widths, the slant, and each letter's pen."""
    table = (ROOT / "src/typeface_table.inc").read_text(encoding="utf-8")
    m = re.search(r"constexpr WordGlyph (kWord\d+)Glyphs\[\] = \{(.*?)\};\nconstexpr TypefaceFont \1Font\{\"%s\", "
                  r"\d+, \d+, \"[^\"]+\", ([-\d.]+)f, ([-\d.]+)f, ([-\d.]+)f, (-?\d+), ([-\d.]+)f, ([-\d.]+)f, "
                  r"([-\d.]+)f" % re.escape(text), table)
    pens = [float(v) for v in re.findall(r"\{\d+, ([-\d.]+)f\}", m.group(2))]
    em_x, em_y, baseline, grow, pen_x, pen_y, slant = (float(v) for v in m.groups()[2:])
    return {"em_x": em_x, "em_y": em_y, "baseline": baseline, "grow": int(grow), "pen_x": pen_x, "pen_y": pen_y,
            "slant": slant, "pens": pens}


def letters_now():
    """The letters as the font has them: letters_story.json's, with
    story_font.py's AFTER points."""
    adapted = json.loads(story_font.ADAPTED.read_text(encoding="utf-8"))
    for name, g in adapted["letters"].items():
        for n, point in story_font.AFTER.get(name, {}).items():
            g["coords"][n] = list(point)
    return adapted


def outline(g, coords):
    """A letter's contours as polylines (font units): TrueType curves, a
    point implied between two off-curve ones."""
    lines, start = [], 0
    for end in g["ends"]:
        pts = coords[start:end + 1]
        on = g["on"][start:end + 1]
        n = len(pts)
        first = on.index(1)
        pts = np.concatenate([pts[first:], pts[:first]])
        on = on[first:] + on[:first]
        line, at, i = [pts[0]], pts[0], 1
        while i <= n:
            p, o = pts[i % n], on[i % n]
            if o:
                line.append(p)
                at = p
                i += 1
                continue
            q, oq = pts[(i + 1) % n], on[(i + 1) % n]
            to = q if oq else (p + q) / 2
            for t in np.linspace(0.125, 1.0, 8):
                line.append((1 - t) ** 2 * at + 2 * (1 - t) * t * p + t * t * to)
            at = to
            i += 2 if oq else 1
        lines.append(np.array(line))
        start = end + 1
    return lines


class Drawing:
    """The word drawn as the game draws it, over a sheet's size."""

    def __init__(self, fit, w, h, units):
        self.fit, self.w, self.h, self.units = fit, w, h, units
        self.tx = self.ty = 0.0  # the word's origin, cell pixels (calibrated)
        self.rows = None  # the core's colour, each sheet row
        self.edge = None  # the edge's colour as shown over the ground
        gx = max(0, int(round(-fit["grow"] * fit["pen_x"] * R / 8.0)))
        gy = max(0, int(round(-fit["grow"] * fit["pen_y"] * R / 8.0)))
        self.thin = (gx, gy)
        # The ring's round pen, a cell pixel in radius, at 8 a cell pixel.
        yy, xx = np.mgrid[-8:9, -8:9]
        self.disc = torch.tensor((xx * xx + yy * yy <= 8.5 ** 2).astype(np.float32))[None, None]

    def mask(self, g, coords, pen, x0, x1, y0=0, y1=None):
        """A letter's coverage at R, columns x0..x1 and rows y0..y1 (cell
        pixels; the sheet's rows when not given), 0/1."""
        f = self.fit
        y1 = self.h if y1 is None else y1
        img = Image.new("L", ((x1 - x0) * R, (y1 - y0) * R), 0)
        d = ImageDraw.Draw(img)
        lines = outline(g, np.asarray(coords, dtype=float))
        areas = [0.5 * float(np.sum(l[:, 0] * np.roll(l[:, 1], -1) - np.roll(l[:, 0], -1) * l[:, 1])) for l in lines]
        outer = np.sign(areas[int(np.argmax(np.abs(areas)))])
        for l, area in sorted(zip(lines, areas), key=lambda t: -abs(t[1])):
            up = l[:, 1] * f["em_y"] / self.units
            x = (self.tx + pen - x0 + l[:, 0] * f["em_x"] / self.units + f["slant"] * up) * R
            y = (self.ty - y0 - up) * R
            d.polygon(list(zip(x.tolist(), y.tolist())), fill=255 if np.sign(area) == outer else 0)
        return torch.from_numpy(np.asarray(img, dtype=np.float32) / 255.0)

    def picture(self, cover_r, ringed=True):
        """The word's coverage and its edge's at S a cell pixel, from its
        coverage at R: thinned, ringed, averaged."""
        gx, gy = self.thin
        c = cover_r[None, None]
        if gx:
            c = -F.max_pool2d(-c, (1, 2 * gx + 1), 1, (0, gx))
        if gy:
            c = -F.max_pool2d(-c, (2 * gy + 1, 1), 1, (gy, 0))
        cover = F.avg_pool2d(c, R // S)
        if not ringed:
            return cover[0, 0].numpy(), None
        eighth = F.avg_pool2d(c, R // 8)
        ring = (F.conv2d((eighth >= 0.5).float(), self.disc, padding=8) > 0.5).float()
        edge = F.avg_pool2d(torch.maximum(eighth, ring), 8 // S)[0, 0].numpy()
        return cover[0, 0].numpy(), edge

    def coloured(self, cover, edge, y0=0):
        rows = self.rows[y0:y0 + cover.shape[0], None, :]
        under = GROUND + edge[..., None] * (self.edge - GROUND)
        return rows * cover[..., None] + (1.0 - cover[..., None]) * under


def small(img):
    """A picture at S a cell pixel brought to the console's size."""
    h, w = img.shape[:2]
    return img.reshape(h // S, S, w // S, S, 3).mean((1, 3))


def score(ours, console):
    off = np.abs(ours - console).max(-1)
    return (off > 32).sum() + off.sum() / 64.0, int((off > 32).sum())


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("sheet", help="the game's sheet of the word as the letters are now (word_loop.py's)")
    ap.add_argument("--sweeps", type=int, default=6)
    ap.add_argument("--hold", type=float, default=0.003, help="the smoothness hold, a squared unit")
    ap.add_argument("--steps", default="20:3,10:3,10:2,5:2",
                    help="the moves tried, largest first: font units, and after a colon over how many points "
                         "each way along the outline the move fades (a stretch of the curve moved together; "
                         "without it one point alone, which left the outlines shaky)")
    ap.add_argument("--groups", help="a JSON file of changes drawn by hand, {name: {letter: {point: [x, y]}}}: "
                                     "each is tried on the whole word, alone and after the ones kept, and kept "
                                     "when fewer pixels differ; nothing else is moved")
    ap.add_argument("--out", default=str(ROOT / "build/typeface/letters_story_matched.json"))
    ap.add_argument("--page", default=str(ROOT / "build/typeface/loop/Story/match.png"))
    a = ap.parse_args()
    torch.set_num_threads(8)
    sheet = Path(a.sheet)
    w, h, s = (int(v) for v in re.search(r"_(\d+)x(\d+)_(\d+)x\.png$", sheet.name).groups())
    if s != S:
        raise SystemExit(f"{sheet}: a sheet at {S}x is wanted")
    both = Image.open(sheet).convert("RGB")
    console = np.asarray(both.crop((4, 4, 4 + w * S, 4 + h * S)).resize((w, h), Image.BOX), dtype=float)
    game = np.asarray(both.crop((8 + w * S, 4, 8 + 2 * w * S, 4 + h * S)), dtype=float)
    adapted = letters_now()
    fit = table_fit(WORD)
    draw = Drawing(fit, w, h, adapted["units"])
    count = len(WORD)
    letters = [adapted["letters"][c] for c in WORD]
    points = [np.array(g["coords"], dtype=float) for g in letters]

    def covers(points, x0=0, x1=w, skip=None):
        """The letters' coverage at R."""
        cover = torch.zeros((h * R, (x1 - x0) * R))
        for i, g in enumerate(letters):
            if i != skip:
                cover = torch.maximum(cover, draw.mask(g, points[i], fit["pens"][i], x0, x1))
        return cover

    def drawn(points):
        return draw.picture(covers(points))

    # Where the word stands: the game's light body's box against ours, then
    # the place, to a render pixel, where the two pictures differ least.
    body = (game[..., 0] - game[..., 2] > 40) & (game.sum(-1) > 380)
    ys, xs = np.nonzero(body)
    # First the two boxes' centres (the word drawn with room around it);
    # then by render pixels around that.
    draw.tx = draw.ty = 0.0
    far = torch.zeros((3 * h * R, (w + 40) * R))
    for i, g in enumerate(letters):
        far = torch.maximum(far, draw.mask(g, points[i], fit["pens"][i], -20, w + 20, -h, 2 * h))
    my, mx = np.nonzero(far.numpy() > 0.5)
    tx0 = (xs.min() + xs.max() + 1) / 2 / S - ((mx.min() + mx.max() + 1) / 2 / R - 20)
    ty0 = (ys.min() + ys.max() + 1) / 2 / S - ((my.min() + my.max() + 1) / 2 / R - h)
    for span, step in ((24, 8), (8, 2), (2, 1)):
        best = None
        for dy in range(-span, span + 1, step):
            for dx in range(-span, span + 1, step):
                draw.tx, draw.ty = tx0 + dx / R, ty0 + dy / R
                cover, _ = draw.picture(covers(points), ringed=False)
                err = float(np.abs(cover - body).sum())
                if best is None or err < best[0]:
                    best = (err, draw.tx, draw.ty)
        _, tx0, ty0 = best
    draw.tx, draw.ty = tx0, ty0
    cover, edge = drawn(points)
    # The colours from the game's picture: each row's core where the word
    # covers whole, the edge's where only the edge does.
    rows = np.zeros((h * S, 3))
    known = []
    for y in range(h * S):
        m = cover[y] > 0.995
        if m.sum() >= 2:
            rows[y] = np.median(game[y][m], axis=0)
            known.append(y)
    for y in range(h * S):
        if y not in known:
            rows[y] = rows[min(known, key=lambda k: abs(k - y))]
    draw.rows = rows
    draw.edge = np.median(game[(cover < 0.005) & (edge > 0.995)], axis=0)
    mine = draw.coloured(cover, edge)
    _, apart = score(small(mine), small(game))
    start, start_off = score(small(mine), console)
    _, game_off = score(small(game), console)
    print(f"the word at {draw.tx:.3f}, {draw.ty:.3f}; this drawing against the game's: {apart} pixels apart of "
          f"{w * h}; against the console: this {start_off}, the game {game_off}", flush=True)

    def write(points):
        out = copy.deepcopy(adapted)
        for n, c in enumerate(WORD):
            out["letters"][c]["coords"] = [[int(round(x)), int(round(y))] for x, y in points[n]]
        out["matched"] = {"hold": a.hold, "steps": a.steps, "sheet": sheet.name}
        lines = [f" {json.dumps(key)}: {json.dumps(v)}" for key, v in out.items() if key != "letters"]
        inner = ",\n".join(f"  {json.dumps(c)}: {json.dumps(v)}" for c, v in out["letters"].items())
        lines.append(f" \"letters\": {{\n{inner}\n }}")
        Path(a.out).write_text("{\n" + ",\n".join(lines) + "\n}\n", encoding="utf-8", newline="\n")
        print(a.out)

    # The moves. A letter's change is drawn in its own columns (and four
    # cell pixels each side), the other letters' coverage kept.
    first = [p.copy() for p in points]
    spans = []
    for i, g in enumerate(letters):
        m = draw.mask(g, points[i], fit["pens"][i], 0, w).numpy()
        xs = np.nonzero(m.max(0) > 0)[0]
        spans.append((max(0, xs.min() // R - 4), min(w, xs.max() // R + 5)))
    ring = []
    for g in letters:
        prev, nxt, start_at = [], [], 0
        for end in g["ends"]:
            n = end + 1 - start_at
            prev += [start_at + (j - 1) % n for j in range(n)]
            nxt += [start_at + (j + 1) % n for j in range(n)]
            start_at = end + 1
        ring.append((np.array(prev), np.array(nxt)))

    def reach(i, p):
        """The letter's ink across, leant, from the word's origin (cell pixels)."""
        l = np.concatenate(outline(letters[i], p))
        x = fit["pens"][i] + (l[:, 0] * fit["em_x"] + fit["slant"] * l[:, 1] * fit["em_y"]) / draw.units
        return float(x.min()), float(x.max())

    def centre(reaches):
        return (min(r[0] for r in reaches) + max(r[1] for r in reaches)) / 2

    # The game centres the ink's box on the console word's: the word's
    # origin follows the box.
    reaches = [reach(i, points[i]) for i in range(count)]
    anchor = draw.tx + centre(reaches)

    def whole(pts):
        cover, edge = drawn(pts)
        return score(small(draw.coloured(cover, edge)), console)[0]

    def held(i, p):
        u = p - first[i]
        prev, nxt = ring[i]
        return a.hold * float(((u - (u[prev] + u[nxt]) / 2) ** 2).sum())

    others = {}

    def window(i, p):
        """The letter's columns' score with its points p."""
        x0, x1 = spans[i]
        if i not in others:
            others.clear()
            others[i] = covers(points, x0, x1, skip=i)
        cover, edge = draw.picture(torch.maximum(others[i], draw.mask(letters[i], p, fit["pens"][i], x0, x1)))
        return score(small(draw.coloured(cover, edge)), console[:, x0:x1])[0]

    if a.groups:
        # Changes read off the console's pixels by eye: each weighed by the
        # game's own count, since a reading can have the direction wrong.
        groups = json.loads(Path(a.groups).read_text(encoding="utf-8"))
        best = whole(points)
        kept = True
        while kept:
            kept = False
            for name, change in list(groups.items()):
                trial = [q.copy() for q in points]
                for c, moved in change.items():
                    for n, xy in moved.items():
                        trial[WORD.index(c)][int(n)] = xy
                there = [reach(i, trial[i]) for i in range(count)]
                tx = draw.tx
                draw.tx = anchor - centre(there)
                value = whole(trial)
                print(f"{name}: {value - best:+.1f}", flush=True)
                if value < best - 1e-6:
                    points, reaches, best, kept = trial, there, value, True
                    del groups[name]
                else:
                    draw.tx = tx
        cover, edge = drawn(points)
        print("kept all but:", ", ".join(groups) or "none", "; pixels off",
              score(small(draw.coloured(cover, edge)), console)[1])
        a.steps = ""

    def fades(i, over):
        """Each point's move's share for every point of its outline: a bell
        `over` points wide along it (the point alone at 0)."""
        n = len(points[i])
        if not over:
            return np.eye(n)
        share = np.zeros((n, n))
        start_at = 0
        for end in letters[i]["ends"]:
            idx = np.arange(end + 1 - start_at)
            d = np.abs(idx[:, None] - idx[None, :])
            d = np.minimum(d, len(idx) - d)
            share[start_at:end + 1, start_at:end + 1] = np.exp(-0.5 * (d / over) ** 2) * (d <= 3 * over)
            start_at = end + 1
        return share

    for spec in filter(None, a.steps.split(",")):
        step, _, over = spec.partition(":")
        step, over = float(step), float(over or 0)
        share = [fades(i, over) for i in range(len(letters))]
        for sweep in range(a.sweeps):
            moved = 0
            for i in range(count):
                others.clear()
                now = window(i, points[i]) + held(i, points[i])
                for n in range(len(points[i])):
                    for dx, dy in ((step, 0), (-step, 0), (0, step), (0, -step)):
                        trial = points[i] + share[i][n][:, None] * np.array([dx, dy])
                        there = reaches[:i] + [reach(i, trial)] + reaches[i + 1:]
                        if abs(centre(there) - centre(reaches)) < 1e-9:
                            value = window(i, trial) + held(i, trial)
                            if value < now - 1e-6:
                                points[i], now, reaches = trial, value, there
                                moved += 1
                                break
                            continue
                        # The word's box changes: the whole word moves, and
                        # is weighed whole.
                        tx = draw.tx
                        before = whole(points) + held(i, points[i])
                        draw.tx = anchor - centre(there)
                        after = whole(points[:i] + [trial] + points[i + 1:]) + held(i, trial)
                        if after < before - 1e-6:
                            points[i], reaches = trial, there
                            others.clear()
                            now = window(i, points[i]) + held(i, points[i])
                            moved += 1
                            break
                        draw.tx = tx
            cover, edge = drawn(points)
            total, off = score(small(draw.coloured(cover, edge)), console)
            print(f"step {step:g} over {over:g}, sweep {sweep + 1}: {moved} moves, {off} pixels off, "
                  f"score {total:.1f}", flush=True)
            if not moved:
                break
    write(points)
    # The page: the console, the game's picture, this drawing before and after.
    cover, edge = drawn(points)
    after = draw.coloured(cover, edge)
    z = 2
    tiles = [np.kron(console, np.ones((S, S, 1))), game, mine, after]
    page = Image.new("RGB", (w * S * z + 20, (h * S * z + 10) * len(tiles) + 10), (20, 28, 52))
    for n, t in enumerate(tiles):
        im = Image.fromarray(np.clip(t, 0, 255).astype(np.uint8)).resize((w * S * z, h * S * z), Image.LANCZOS)
        page.paste(im, (10, 10 + n * (h * S * z + 10)))
    page.save(a.page)
    print(a.page)


if __name__ == "__main__":
    main()
