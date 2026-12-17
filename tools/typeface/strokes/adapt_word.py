"""A picture word's letters moved toward the console's pixels, the word
whole: adapt_font.py's way (each outline point moved a little, held to the
typeface's design) for a word whose letters cannot be cut apart, slanted so
that their columns overlap: the briefing screen's "Story" (its letters were
so until they were traced from a drawing, trace_word.py).

Against the console word's core (pieces.load_words), in its box as the cell:
- placed: one scale across, one down, one baseline and one slant for the
  word, each letter its own place across;
- adapted: every letter's points moved toward the console's pixels, the
  word's letters drawn together, held as adapt_font.py holds them.
It writes the letters (the typeface's units, upright) and the word's place
to the letters' file (--out; Story's and Press's own, letters_story.json
and letters_press.json, are traced now), which the word's font script makes
the font from, and a page
of the console's core, the word before and after and their differences.

    python -I tools/typeface/strokes/adapt_word.py [--steps 600] [--only ry]
    python -I tools/typeface/strokes/adapt_word.py --word Press --upright --rows 763 --top 718 --wide 0.94
        --out build/typeface/letters_press_adapted.json --base thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf

The second command (one line) is how the briefing screen's "Press" was made before its
letters were traced: an upright word, its two s one letter fitted to both.

--only: the word's place and the other letters kept as the letters' file
has them, the letters named taken again from the base font and adapted
alone (a letter redrawn in the font's script after the word was placed).

Needs fontTools, numpy and torch (the fonts project's environment).
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
import torch
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
import adapt_font as af  # noqa: E402
import pieces  # noqa: E402
import raster as fg  # noqa: E402

torch.set_default_dtype(torch.float64)
WORD = "Story"
OUT = HERE / "letters_story_adapted.json"
# The hold on the design (adapt_font.py's terms). Looser than the Factory's:
# the console's word was drawn small and each letter met its pixels its own
# way, which the user wants matched (2026-11-29: "ainda nao bate pixel com
# pixel").
LAP, MAG, AXIS, TURN, CURV = 12.0, 0.01, 4.0, 40.0, 25.0
LR = 0.02


def sheared(P, slant, ras):
    """The points leaned: `slant` cell pixels across per cell pixel up."""
    return torch.stack([P[:, 0] + slant * P[:, 1] * ras.sy / ras.sx, P[:, 1]], -1)


def word_image(ras, parts):
    """The letters drawn together: the coverage of each, summed and held to 1."""
    total = 0.0
    for P, plan, tx in parts:
        total = total + ras.render(P, plan, tx)
    return total.clamp(0.0, 1.0)


def main():
    global WORD, OUT
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--base", default=str(fg.ROOT / "build/typeface/story_base.otf"),
                    help="the font before this step")
    ap.add_argument("--disc", default=str(fg.ROOT / "disc"))
    ap.add_argument("--steps", type=int, default=600)
    ap.add_argument("--only", default="", help="the letters to adapt again, the rest kept")
    ap.add_argument("--page", help="the page; by default build/typeface/loop/WORD/adapt.png")
    ap.add_argument("--word", default=WORD, help="the picture word (pieces.WORDS)")
    ap.add_argument("--out", default=str(OUT), help="the letters' file")
    ap.add_argument("--upright", action="store_true", help="no slant sought (a word of upright letters)")
    ap.add_argument("--rows", type=float, default=676 + 14 + 222,
                    help="the base font's units the word's ink box is tall: Story's S and its y's leg")
    ap.add_argument("--top", type=float, default=690, help="the base font's units from the baseline to the box's top")
    ap.add_argument("--wide", type=float, default=1.15, help="the start's width, of the height's")
    # The battle's WARNING!! and ATTACK! (2026-12-09): spaced wider or
    # narrower than the typeface's advances, their letters started from
    # those advances slid onto their neighbours' pixels (WARNING!!'s I
    # onto an N).
    ap.add_argument("--lefts", help="each letter's first column of ink in the console's cell, by commas: "
                                    "where the letters start, in place of the typeface's advances")
    a = ap.parse_args()
    if a.word != WORD and (a.base == ap.get_default("base") or a.out == ap.get_default("out")):
        ap.error("--word %s: give --base (its typeface) and --out (its letters' file); the defaults are Story's" % a.word)
    if not a.page:
        a.page = str(fg.ROOT / "build/typeface/loop" / a.word / "adapt.png")
    torch.set_num_threads(8)
    WORD, OUT = a.word, Path(a.out)
    word = next(w for w in pieces.load_words(Path(a.disc)) if w.text == WORD)
    # The letters without the word's spaces (the battle's "No Damage",
    # 2026-12-09): a space has no outline to move, and the table puts the
    # letters of a pens= word without its spaces (make_table.word_table).
    # --lefts then names the letters' columns only.
    WORD = WORD.replace(" ", "")
    T = torch.tensor(np.asarray(word.glyph.cell, dtype=np.float64) / 255.0)
    ch, cw = T.shape
    letters, upm = af.source_letters(Path(a.base), WORD)
    from fontTools.ttLib import TTFont
    tt = TTFont(a.base)
    advance = [tt["hmtx"][tt.getBestCmap()[ord(c)]][0] for c in WORD]
    x0, y0, x1, y1 = word.glyph.ink
    # Started from the word's ink box: the S's height the box's less the y's leg.
    em = (y1 + 1 - y0) / (a.rows / upm)
    ras = fg.Raster(cw, ch, em * a.wide, em, y0 + em * a.top / upm, upm)
    plans = [fg.plan_tensors(*fg.segment_plan(letters[c])) for c in WORD]
    P0 = [torch.tensor(letters[c].coords) for c in WORD]
    pens = np.concatenate([[0.0], np.cumsum(advance[:-1])]) * ras.sx
    lk = torch.zeros(2, requires_grad=True)
    dy = torch.tensor(0.0, requires_grad=True)  # font units up
    slant = torch.tensor(0.0 if a.upright else 0.2, requires_grad=not a.upright)
    tx = torch.tensor(pens + x0 + 1.0, requires_grad=True)
    if a.lefts:
        lefts = [float(v) for v in a.lefts.split(",")]
        if len(lefts) != len(WORD):
            ap.error(f"--lefts: {len(lefts)} columns for the {len(WORD)} letters of {WORD!r}")
        # A letter's pen is left of its ink by its outline's left side.
        tx = torch.tensor([left - min(x for x, _ in letters[c].coords) * ras.sx for left, c in zip(lefts, WORD)],
                          requires_grad=True)

    def placed(points, lk, dy, slant):
        k = torch.exp(lk)
        return [sheared(torch.stack([P[:, 0] * k[0], P[:, 1] * k[1] + dy], -1), slant, ras) for P in points]

    kept = json.loads(OUT.read_text(encoding="utf-8")) if a.only else None
    if kept:
        # The word's place as it was found, and the letters not named as
        # they were adapted.
        for i, c in enumerate(WORD):
            if c not in a.only:
                P0[i] = torch.tensor(kept["letters"][c]["coords"], dtype=torch.float64)
        lk = torch.log(torch.tensor([kept["em"][0] / (ras.sx * upm), kept["em"][1] / (ras.sy * upm)]))
        dy = torch.tensor((ras.baseline - kept["baseline"]) / ras.sy)
        slant = torch.tensor(float(kept["slant"]))
        tx = torch.tensor(kept["pens"], dtype=torch.float64)
    moving = [i for i, c in enumerate(WORD) if not kept or c in a.only]
    # Placed: wide blurs first (the letters find their places), then the fit's.
    opt = torch.optim.Adam([lk, dy, tx] + ([] if a.upright else [slant]), lr=LR)
    for sigma, steps in ((2.0, 250), (1.0, 250), (0.6, 300)) if not kept else ():
        tb = fg.blur(T, sigma)
        for _ in range(steps):
            opt.zero_grad()
            img = word_image(ras, [(P, plans[i], tx[i]) for i, P in enumerate(placed(P0, lk, dy, slant))])
            ((fg.blur(img, sigma) - tb) ** 2).sum().backward()
            opt.step()
    lk, dy, slant, tx = lk.detach(), dy.detach(), slant.detach(), tx.detach()
    k = torch.exp(lk)
    before = word_image(ras, [(P, plans[i], tx[i]) for i, P in enumerate(placed(P0, lk, dy, slant))])
    print(f"placed: scale {float(k[0]):.4f} x {float(k[1]):.4f}, em {ras.sx * upm * float(k[0]):.2f} x "
          f"{ras.sy * upm * float(k[1]):.2f}, slant {float(slant):.3f}, error {fg.measure(before, T):.4f}", flush=True)

    # Adapted: each letter's points moved (cell pixels, the upright letter's),
    # held to its design.
    holds = []
    for c in WORD:
        L = letters[c]
        prev, nxt = [], []
        for idx in L.contours():
            n = len(idx)
            prev += [idx[(j - 1) % n] for j in range(n)]
            nxt += [idx[(j + 1) % n] for j in range(n)]
        holds.append((torch.tensor(prev), torch.tensor(nxt)))
    scale = torch.tensor([1.0 / ras.sx, 1.0 / ras.sy])
    base = [torch.stack([P[:, 0] * k[0], P[:, 1] * k[1] + dy], -1) for P in P0]
    cell0 = [torch.stack([B[:, 0] * ras.sx, B[:, 1] * ras.sy], -1) for B in base]
    turn0 = [af.turn_sin(C, p, n) for C, (p, n) in zip(cell0, holds)]
    axes = []
    for i, c in enumerate(WORD):
        L, (_, nxt) = letters[c], holds[i]
        up, lev = [], []
        for j in range(len(L.coords)):
            m = int(nxt[j])
            if L.on[j] and L.on[m]:
                d = cell0[i][m] - cell0[i][j]
                if abs(float(d[0])) < 0.02 < abs(float(d[1])):
                    up.append((j, m))
                elif abs(float(d[1])) < 0.02 < abs(float(d[0])):
                    lev.append((j, m))
        axes.append((torch.tensor(up, dtype=torch.long).reshape(-1, 2),
                     torch.tensor(lev, dtype=torch.long).reshape(-1, 2)))
    U = [torch.zeros_like(B, requires_grad=True) for B in base]
    # A letter that comes twice is one letter: its points move alike at both.
    U = [U[WORD.index(c)] for c in WORD]
    txa = tx.clone().requires_grad_(True)
    tb = fg.blur(T)
    opt = torch.optim.Adam([U[i] for i in moving if WORD.index(WORD[i]) == i] + ([] if kept else [txa]), lr=LR)
    with torch.no_grad():
        # The letters kept, drawn once.
        still = 0.0
        for i in range(len(WORD)):
            if i not in moving:
                still = still + ras.render(sheared(base[i], slant, ras), plans[i], txa[i])
    for step in range(a.steps):
        opt.zero_grad()
        img = still
        for i in moving:
            img = img + ras.render(sheared(base[i] + U[i] * scale, slant, ras), plans[i], txa[i])
        img = img.clamp(0.0, 1.0)
        loss = ((fg.blur(img) - tb) ** 2).sum() + 0.5 * ((img - T) ** 2).sum()
        for i in moving:
            prev, nxt = holds[i]
            up, lev = axes[i]
            ts = af.turn_sin(cell0[i] + U[i], prev, nxt)
            loss = (loss + LAP * ((U[i] - (U[i][prev] + U[i][nxt]) / 2) ** 2).sum() + MAG * (U[i] ** 2).sum()
                    + AXIS * (((U[i][up[:, 0], 0] - U[i][up[:, 1], 0]) ** 2).sum()
                              + ((U[i][lev[:, 0], 1] - U[i][lev[:, 1], 1]) ** 2).sum())
                    + TURN * (ts[turn0[i].abs() < 0.05] ** 2).sum() + CURV * ((ts - turn0[i]) ** 2).sum())
        loss.backward()
        opt.step()
    with torch.no_grad():
        final = [base[i] + U[i] * scale for i in range(len(WORD))]
        after = word_image(ras, [(sheared(final[i], slant, ras), plans[i], txa[i]) for i in range(len(WORD))])
        print(f"adapted: error {fg.measure(after, T):.4f}; pixels off by more than a quarter: "
              f"{int(((before - T).abs() > 0.25).sum())} -> {int(((after - T).abs() > 0.25).sum())} of {cw * ch}")
        table = {"word": WORD, "units": upm, "em": [round(ras.sx * upm * float(k[0]), 4),
                                                    round(ras.sy * upm * float(k[1]), 4)],
                 "baseline": round(ras.baseline - float(dy) * ras.sy, 4),
                 "slant": round(float(slant), 4), "pens": [round(float(t), 3) for t in txa],
                 "hold": {"lap": LAP, "mag": MAG, "axis": AXIS, "turn": TURN, "curv": CURV}, "letters": {}}
        for i, c in enumerate(WORD):
            own = torch.stack([final[i][:, 0] / k[0], (final[i][:, 1] - dy) / k[1]], -1)
            L = letters[c]
            table["letters"][c] = {"coords": [[int(round(float(x))), int(round(float(y)))] for x, y in own],
                                   "on": [int(v) for v in L.on], "ends": [int(e) for e in L.ends]}
    lines = [f" {json.dumps(key)}: {json.dumps(v)}" for key, v in table.items() if key != "letters"]
    inner = ",\n".join(f"  {json.dumps(c)}: {json.dumps(v)}" for c, v in table["letters"].items())
    OUT.write_text("{\n" + ",\n".join(lines) + ",\n \"letters\": {\n" + inner + "\n }\n}\n", encoding="utf-8",
                   newline="\n")
    print(OUT)
    # The page: the console's core, before, after, and each one's difference.
    z = 10
    rows = [("console", T), ("before", before), ("after", after), ("before - console", (before - T).abs()),
            ("after - console", (after - T).abs())]
    try:
        label = ImageFont.truetype("segoeui.ttf", 20)
    except OSError:
        label = ImageFont.load_default(20)
    page = Image.new("RGB", (cw * z + 20, (ch * z + 34) * len(rows) + 10), (20, 28, 52))
    d = ImageDraw.Draw(page)
    for n, (name, img) in enumerate(rows):
        y = 8 + n * (ch * z + 34)
        d.text((10, y), name, font=label, fill=(255, 255, 255))
        im = Image.fromarray((img.numpy() * 255).round().astype(np.uint8)).resize((cw * z, ch * z), Image.NEAREST)
        page.paste(im.convert("RGB"), (10, y + 28))
    Path(a.page).parent.mkdir(parents=True, exist_ok=True)
    page.save(a.page)
    print(a.page)


if __name__ == "__main__":
    main()
