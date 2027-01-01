"""Chapter 14's Congratulations!! for src/scene_pages.cpp, from a drawing.

  python -I tools/typeface/congratulations.py DRAWING [--lang fr] [--disc disc] [--sheet DIR]

DRAWING is Gemini's of the console's word (its gold letters and the rule under
them, in the console's places) on flat grey, 0x80, not kept in the repository.
It is brought onto the picture's texels at 4 times its size, and the grey
taken out: over it the word's gold stays, and what is darker than the grey
with no gold in it is the black edge's glow. The disc is only read, for the
place; none of its pixels go into the picture.
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from scene_pages import OUT, SCALE, picture, ROOT  # noqa: E402

FILE = r"event\ev14\ev14_0300_0\ev14_0300_0_cut03pic"
GREY = 128.0


def on_grey(rgba):
    a = np.minimum(1, rgba[..., 3:] / 127.0)
    return rgba[..., :3] * a + GREY * (1 - a)


def gold(rgb):
    """How much of the word's gold a pixel has (its red over its blue)."""
    return np.clip((rgb[..., 0] - rgb[..., 2]) / 60.0, 0, 1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("drawing")
    ap.add_argument("--disc", default=str(ROOT / "disc"))
    ap.add_argument("--sheet")
    ap.add_argument("--lang", choices=("en", "fr", "de", "es", "it"), default="en")
    args = ap.parse_args()
    name = "congratulations" + ("" if args.lang == "en" else "_" + args.lang) + ".png"
    rgba = picture(Path(args.disc), f"{FILE}_{args.lang}.chr")
    h, w = rgba.shape[:2]
    console = on_grey(rgba)
    drawn = Image.open(args.drawing).convert("RGB")
    goal = gold(console)
    ys, xs = np.nonzero(goal > 0.5)
    d = gold(np.asarray(drawn, float))
    dys, dxs = np.nonzero(d > 0.5)
    # The drawing's box for the whole picture: first by the gold's own box,
    # then moved and sized to the least difference.
    sx, sy = (dxs.max() - dxs.min()) / (xs.max() - xs.min()), (dys.max() - dys.min()) / (ys.max() - ys.min())
    box = [dxs.min() - xs.min() * sx, dys.min() - ys.min() * sy, 0.0, 0.0]
    box[2], box[3] = box[0] + w * sx, box[1] + h * sy

    def take(box, size):
        return np.asarray(drawn.transform(size, Image.EXTENT, box, Image.BICUBIC, fillcolor=(128, 128, 128)), float)

    def error(box):
        big = take(box, (w * 2, h * 2)).reshape(h, 2, w, 2, 3).mean((1, 3))
        return np.abs(gold(big) - goal).sum() / goal.sum()

    best = error(box)
    for step in (4.0, 2.0, 1.0, 0.5):
        moved = True
        while moved:
            moved = False
            for i in range(4):
                for s in (-step, step):
                    trial = list(box)
                    trial[i] += s
                    e = error(trial)
                    if e < best - 1e-6:
                        box, best, moved = trial, e, True
    print(f"off {best:.3f}, the picture at {[round(v, 1) for v in box]} of the drawing")
    rgb = take(box, (w * SCALE, h * SCALE))
    # The word and its rule: gold, or dark within the edge; outside, black
    # over the grey, as much as the grey is darkened.
    covered = np.clip((rgb[..., 0] - rgb[..., 2] - 6) / 18.0, 0, 1)  # a side's dull gold is as solid as a face's
    # But the rule's ends, whose gold fades into the grey.
    rule = np.flatnonzero((goal > 0.5).sum(1) > 0.8 * (xs.max() - xs.min()))
    band = slice((rule.min() - 2) * SCALE, (rule.max() + 3) * SCALE)
    ends = np.r_[0:(xs.min() + 40) * SCALE, (xs.max() - 40) * SCALE:w * SCALE]
    covered[np.ix_(range(h * SCALE)[band], ends)] = gold(rgb)[np.ix_(range(h * SCALE)[band], ends)]
    dark = np.clip((GREY - 3 - rgb.max(-1)) / (GREY - 3), 0, 1)
    light = np.clip((rgb.max(-1) - GREY - 8) / 24, 0, 1)
    alpha = np.maximum(np.maximum(covered, light), dark)
    # The colour without the grey behind it.
    a = np.maximum(alpha, 1 / 255)[..., None]
    colour = np.clip((rgb - GREY * (1 - a)) / a, 0, 255)
    colour[alpha < 1 / 255] = 0
    alpha[alpha < 4 / 255] = 0
    # Nothing beyond the console's own reach (the drawing's grey is not even).
    reach = np.asarray(Image.fromarray((rgba[..., 3] > 0).astype(np.uint8) * 255).resize((w * SCALE, h * SCALE)))
    alpha *= reach > 0
    out = Image.fromarray(np.dstack([colour, alpha * 255]).round().astype(np.uint8), "RGBA")
    out.save(OUT / name, optimize=True)
    if args.sheet:
        y0, y1 = ys.min() - 6, min(h, ys.max() + 8)
        show = Image.new("RGB", (w * SCALE, (y1 - y0) * SCALE * 2 + 8), (200, 30, 30))
        shown = np.dstack([rgba[..., :3], np.minimum(255, rgba[..., 3].astype(int) * 2)]).astype(np.uint8)
        for n, img in enumerate((Image.fromarray(shown, "RGBA").resize(out.size, Image.BILINEAR), out)):
            under = Image.new("RGBA", out.size, (60, 90, 130, 255))
            under.alpha_composite(img)
            show.paste(under.convert("RGB").crop((0, y0 * SCALE, w * SCALE, y1 * SCALE)), (0, n * ((y1 - y0) * SCALE + 8)))
        show.save(Path(args.sheet) / name)


if __name__ == "__main__":
    main()
