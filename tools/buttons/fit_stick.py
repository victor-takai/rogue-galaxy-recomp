"""The battle's analog stick, traced from the console's picture.

The battle's "SKIP: L3 button" shows a small drawing of an analog stick, in
two frames (up, pressed). Above 1x the game draws it from shapes instead of
enlarging its pixels (src/button_drawings.cpp, drawStick): the cap, its flat
top, the base and the cap's shadow on it are ellipses measured on the
console's pixels (below), and the tone of each part is a smooth function
fitted here to the console's pixels of that part. This writes those numbers
to src/button_stick.inc. No art is written.

Run: python -I tools/buttons/fit_stick.py [--disc disc] [--out src/button_stick.inc] [--sheet FILE.png]
with a Python that has numpy (and Pillow for --sheet). --sheet writes the
console's frames, the drawing and the drawing brought back to 1x, for looking
at: disc art, keep it out of git. The sheet and the figures printed are of
this file's own copy of the drawing (stick()), which steps the dark edge by
whole samples where drawStick looks at the exact point: the two differ in a
few pixels of the edge. Change one, change the other.
"""
import argparse
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "disc"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import european  # noqa: E402
import find_places  # noqa: E402

W, H = find_places.STICK[3]
#: Samples a host pixel, each way.
SS = 3
#: The console's dark edge: its tone, and its width in texels.
OUTLINE = 21.0
EDGE = 1.0
#: The directions an edge is looked for in (drawStick's are the same).
TURNS = 32
#: The cap's and an up stick's base's dark edge is at their sides and below
#: only: the directions that far down (the sine of their angle).
BELOW = 0.25
#: The tones a part's function is kept within.
DARKEST, LIGHTEST = 26.0, 160.0

# Measured on the console's pixels, in texels (y down); a pressed stick's
# cap, top and shadow are the same 2 texels lower.
CAP = (17.5, 10.5, 15.5, 8.5)    # the cap: centre, half sizes
FACE = (17.0, 8.3, 12.8, 4.9)    # its flat top
SHADOW = (17.4, 18.4, 7.2, 3.3)  # the cap's shadow on the base
PRESSED = 2.0
# The base, up and pressed: centre, half width, then its half height and
# its power (2 an ellipse, more squarer) above the centre and below it.
BASES = ((17.5, 21.0, 16.5, 6.0, 2.8, 8.0, 2.0),
         (17.5, 22.0, 16.5, 5.2, 2.6, 7.0, 2.0))
#: What the base's tone is a function of: down from its centre, over this.
BASE_DOWN = 8.0


def grid(n):
    y, x = np.mgrid[0:H * n, 0:W * n]
    return (x + 0.5) / n, (y + 0.5) / n


def ellipse(x, y, e, drop=0.0):
    return np.hypot((x - e[0]) / e[2], (y - e[1] - drop) / e[3])


def base_radius(x, y, b):
    up = y < b[1]
    ry = np.where(up, b[3], b[5])
    p = np.where(up, b[4], b[6])
    return (np.abs((x - b[0]) / b[2]) ** p + np.abs((y - b[1]) / ry) ** p) ** (1.0 / p)


def parts(x, y, pressed):
    """Each part's mask, and what its tone is a function of."""
    drop = PRESSED if pressed else 0.0
    b = BASES[pressed]
    rb = ellipse(x, y, CAP, drop)
    rf = ellipse(x, y, FACE, drop)
    # Across the cap's side: 0 at the top's rim, 1 at the cap's.
    u, v = np.maximum(1.0 - rb, 0.0), np.maximum(rf - 1.0, 0.0)
    return {
        "cap": rb < 1.0, "face": rf < 1.0, "base": base_radius(x, y, b) < 1.0,
        "shadow": ellipse(x, y, SHADOW, drop) < 1.0,
        "t": v / np.maximum(v + u, 1e-6),
        "angle": np.arctan2((y - CAP[1] - drop) / CAP[3], (x - CAP[0]) / CAP[2]),
        "fx": (x - FACE[0]) / FACE[2], "fy": (y - FACE[1] - drop) / FACE[3],
        "bx": (x - b[0]) / b[2], "by": (y - b[1]) / BASE_DOWN,
    }


def side_basis(p):
    t, a = p["t"], p["angle"]
    turn = [np.ones_like(a), np.cos(a), np.sin(a), np.cos(2 * a), np.sin(2 * a), np.cos(3 * a), np.sin(3 * a)]
    return [r * q for r in (np.ones_like(t), t, t * t) for q in turn]


def poly(x, y, degree):
    return [x ** i * y ** j for i in range(degree + 1) for j in range(degree + 1 - i)]


#: Each part's tone: a sum of these, in drawStick's order.
BASIS = {
    "side": side_basis,
    "face": lambda p: poly(p["fx"], p["fy"], 3),
    "base": lambda p: poly(p["bx"], p["by"], 3),
    "shadow": lambda p: poly(p["bx"], p["by"], 1),
}


def regions(p, edge):
    """The part that shows at each sample: the cap over its shadow over the
    base. `edge`: the dark edge's samples, no part's."""
    cap = p["cap"]
    return {
        "face": p["face"] & cap & ~edge,
        "side": cap & ~p["face"] & ~edge,
        "shadow": p["shadow"] & p["base"] & ~cap & ~edge,
        "base": p["base"] & ~cap & ~p["shadow"] & ~edge,
    }


def eroded(mask, n, all_round):
    """`mask` less the samples within EDGE texels of its outside: all round,
    or at the sides and below only."""
    inner = mask.copy()
    step = EDGE * n
    for k in range(TURNS):
        a = 2 * np.pi * k / TURNS
        dx, dy = np.cos(a), np.sin(a)
        if not all_round and dy < BELOW:
            continue
        sx, sy = int(round(dx * step)), int(round(dy * step))
        moved = np.zeros_like(mask)
        ys = slice(max(0, -sy), mask.shape[0] - max(0, sy))
        yd = slice(max(0, sy), mask.shape[0] - max(0, -sy))
        xs = slice(max(0, -sx), mask.shape[1] - max(0, sx))
        xd = slice(max(0, sx), mask.shape[1] - max(0, -sx))
        moved[ys, xs] = mask[yd, xd]
        inner &= moved
    return inner


def edges(p, n, pressed):
    """The dark edge: the cap's, and the base's where the cap is not (a
    pressed stick's base has it all round, as the console's)."""
    cap_edge = p["cap"] & ~eroded(p["cap"], n, False)
    base_edge = p["base"] & ~eroded(p["base"], n, bool(pressed))
    return cap_edge | (base_edge & ~p["cap"])


def fit(frame, pressed):
    """Each part's tone function, fitted to `frame`'s pixels of the part
    (the dark edge's and the clear ones left out)."""
    tone, alpha = frame[:, :, :3].mean(axis=2), frame[:, :, 3]
    x, y = grid(1)
    p = parts(x, y, pressed)
    good = (alpha > 0) & (tone > 32)
    out = {}
    for name, mask in regions(p, np.zeros_like(good)).items():
        use = mask & good
        rows = np.stack([f[use] for f in BASIS[name](p)], axis=1)
        out[name] = np.linalg.lstsq(rows, tone[use], rcond=None)[0]
    return out


def stick(scale, pressed, tones):
    """The drawing at `scale` host pixels a texel: (tone, coverage 0-1)."""
    n = scale * SS
    x, y = grid(n)
    p = parts(x, y, pressed)
    edge = edges(p, n, pressed)
    grey = np.zeros(x.shape)
    for name, mask in regions(p, edge).items():
        value = sum(c * f for c, f in zip(tones[name], BASIS[name](p)))
        grey[mask] = np.clip(value, DARKEST, LIGHTEST)[mask]
    grey[edge] = OUTLINE
    cover = (p["cap"] | p["base"]).astype(np.float64)
    shape = (H * scale, SS, W * scale, SS)
    count = cover.reshape(shape).sum(axis=(1, 3))
    return (grey * cover).reshape(shape).sum(axis=(1, 3)) / np.maximum(count, 1.0), count / (SS * SS)


def measure(frame, pressed, tones):
    """How far the drawing at 1x is from the console's frame: the mean
    difference of tone where both are there, and of coverage (percent)."""
    tone, cover = stick(1, pressed, tones)
    theirs, alpha = frame[:, :, :3].mean(axis=2), frame[:, :, 3] > 0
    both = (cover > 0.5) & alpha
    return float(np.abs(tone - theirs)[both].mean()), float(np.abs(cover - alpha).mean() * 100.0)


def numbers(values):
    return ", ".join(f"{float(v):.5f}f" for v in values)


def sheet(path, frames, tones):
    from PIL import Image
    big, small = 10, 4
    rows = []
    for kind in ("console", "drawn", "back"):
        tiles = []
        for scale in (big, small):
            for i in (0, 1):
                if kind == "console":
                    tone, cover = frames[i][:, :, :3].mean(axis=2), (frames[i][:, :, 3] > 0) * 1.0
                else:
                    tone, cover = stick(1 if kind == "back" else scale, i, tones[i])
                rgba = np.stack([tone, tone, tone, cover * 255.0], axis=-1).astype(np.uint8)
                im = Image.fromarray(rgba, "RGBA").resize((W * scale, H * scale), Image.NEAREST)
                under = Image.new("RGBA", im.size, (196, 170, 104, 255) if scale == small else (26, 32, 56, 255))
                under.alpha_composite(im)
                tiles.append(under)
        rows.append(tiles)
    gap = 16
    out = Image.new("RGB", (sum(t.width + gap for t in rows[0]) + gap, (H * big + gap) * len(rows) + gap), (26, 32, 56))
    for r, tiles in enumerate(rows):
        left = gap
        for tile in tiles:
            out.paste(tile, (left, gap + r * (H * big + gap)))
            left += tile.width + gap
    out.save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--disc", type=Path, default=ROOT / "disc")
    parser.add_argument("--out", type=Path, default=ROOT / "src" / "button_stick.inc")
    parser.add_argument("--sheet", type=Path)
    args = parser.parse_args()
    frames = [f.astype(np.float64) for f in find_places.stick_frames(european.disc_from_folder(args.disc))[0]]
    tones = [fit(frames[0], 0), fit(frames[1], 1)]
    # The cap is the same drawing in both frames: one fit for it.
    for name in ("face", "side"):
        tones[1][name] = tones[0][name]
    for i in (0, 1):
        print("frame %d: tone %.1f, shape %.2f%%" % ((i,) + measure(frames[i], i, tones[i])))
    lines = [
        "// The battle's analog stick as shapes: generated by",
        "// tools/buttons/fit_stick.py from the disc, never edited by hand.",
        "// Texels, y down; what each number is, in that file.",
        f"constexpr int kStickSamples = {SS};",
        f"constexpr int kStickTurns = {TURNS};",
        f"constexpr float kStickOutline = {OUTLINE:.1f}f, kStickEdge = {EDGE:.2f}f, kStickBelow = {BELOW:.2f}f;",
        f"constexpr float kStickDarkest = {DARKEST:.1f}f, kStickLightest = {LIGHTEST:.1f}f;",
        f"constexpr int kStickFitWidth = {W}, kStickFitHeight = {H};",
        f"constexpr float kStickDrop = {PRESSED:.1f}f, kStickBaseDown = {BASE_DOWN:.1f}f;",
        f"constexpr float kStickCap[4] = {{{numbers(CAP)}}};",
        f"constexpr float kStickFace[4] = {{{numbers(FACE)}}};",
        f"constexpr float kStickShadow[4] = {{{numbers(SHADOW)}}};",
        "// Up, pressed.",
        "constexpr float kStickBase[2][7] = {" + ", ".join("{" + numbers(b) + "}" for b in BASES) + "};",
        f"constexpr float kStickSideTone[21] = {{{numbers(tones[0]['side'])}}};",
        f"constexpr float kStickFaceTone[10] = {{{numbers(tones[0]['face'])}}};",
        "constexpr float kStickBaseTone[2][10] = {" + ", ".join("{" + numbers(t["base"]) + "}" for t in tones) + "};",
        "constexpr float kStickShadowTone[2][3] = {" + ", ".join("{" + numbers(t["shadow"]) + "}" for t in tones) + "};",
    ]
    args.out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("->", args.out)
    if args.sheet:
        sheet(args.sheet, frames, tones)


if __name__ == "__main__":
    main()
