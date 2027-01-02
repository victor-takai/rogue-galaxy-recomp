"""The signs in the art of the game's scenes, drawn sharp: src/scene_pages/*.png.

  python -I tools/typeface/scene_signs.py [SIGN...] [--sheet DIR --disc disc]
  python -I tools/typeface/scene_signs.py --trace DRAWINGS [--disc disc]

Chapter 4's EMERGENCY screen and chapter 15's SYSTEM DELETED are letters alone.
The newscast's words and the two fan club cards' stand in the disc's own art:
those pages are twice as high, the lower half telling where the page goes over
the disc's picture (white) and where that stays (black), which the game puts
together as it loads them (src/scene_pages.cpp). No pixel of the disc is in a
page: the letters' outlines and the few colours and places measured from it are
in strokes/letters_signs.json, and the disc is read only to trace and for
--sheet, whose images have its pixels: never into git.

--trace makes that file again from Gemini's drawings of the words, each
made from a sheet of the console's (DRAWINGS/SHEET/des.jpg and the sheet's
layout.json, not kept in the repository). The fan club's arched line is drawn
straight, and goes round the picture's ring here. Needs numpy, Pillow, and
potracer to trace.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "strokes"), str(HERE.parent / "disc")]
import european  # noqa: E402
import pieces  # noqa: E402
from scene_pages import OUT, ROOT, SCALE, grown, shrunk  # noqa: E402

LETTERS = HERE / "strokes" / "letters_signs.json"
FINE = 16  # pixels per texel where the outlines are filled
LARGER = 3  # the drawing, where it is traced

# The disc's pictures: file, which of its pictures, and whether its first row
# is the bottom one (a model's) or the top one.
EMERGENCY_LARGE = (r"event\ev04\ev04_0100_0\ev04_010_moni3.chr", 1, True)
EMERGENCY = (r"event\ev04\ev04_0100_0\ev04_010_moni2.chr", 4, True)
NEWSCAST = (r"event\ev05\ev05_0010_0\ev05_001_np_c11.chr", 1, True)
NEWSCAST_LOGO = (r"event\ev05\ev05_0010_0\ev05_001_np_c11.chr", 2, True)
SPACE_REPORT = (r"event\ev05\ev05_0010_0\ev05_001_np_c13.chr", 3, True)
DELETED = (r"event\ev15\ev15_0160_0\ev15_016_dis.chr", 1, True)
CARD_125 = (r"event\ev04\ev04_0060_0\ev04_0060_card.img", 0, False)
CARD_78500 = (r"event\ev05\ev05_0140_0\ev05_0140_0_cut10pic.chr", 0, True)
SIGNS = {"emergency": EMERGENCY, "emergency_large": EMERGENCY_LARGE, "newscast": NEWSCAST,
         "newscast_logo": NEWSCAST_LOGO, "space_report": SPACE_REPORT,
         "system_deleted": DELETED, "fan_card_00125": CARD_125, "fan_card_78500": CARD_78500}

# The fan club's line: along the arc of this radius past the ring's, from its
# top; its rows go out from the ring. The ring: its centre and half sizes.
ARC_FIRST, ARC_LAST, ARC_MIDDLE, ARC_LONG = 2, 26, 13, 200
RINGS = {"fan_card_00125": (256.0, 205.0, 137.0, 153.0), "fan_card_78500": (256.0, 288.0, 137.0, 153.0)}


def picture(disc, sign):
    """The sign's picture, top row first."""
    file, which, bottom_up = sign
    data = european.disc_from_folder(Path(disc)).read(file)
    at = -1
    for _ in range(which + 1):
        at = data.index(b"TIM2", at + 1)
    w, h, indices, palette = pieces.tim2(data, at)
    rgba = np.array([palette[i] for i in indices], np.uint8).reshape(h, w, 4)
    return rgba[::-1] if bottom_up else rgba


# ---- the outlines, filled


def flat(contour):
    """A contour's points, its curves in steps."""
    start, segs = contour
    points = [start]
    for kind, *p in segs:
        if kind == "line":
            points.append(p[0])
            continue
        a, t = np.array(points[-1]), np.linspace(0, 1, 17)[1:, None]
        b, c, d = map(np.array, p)
        points += [tuple(q) for q in (1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d]
    return points


def filled(letters, size, place):
    """The letters' shape on a picture of `size` (h, w) texels, FINE pixels a
    texel; place: a point's texel."""
    h, w = size
    out = np.zeros((h * FINE, w * FINE), bool)
    for letter in letters:
        shape = np.zeros_like(out)
        for contour in letter:
            points = [tuple(v * FINE - 0.5 for v in place(x, y)) for x, y in flat(contour)]
            mask = Image.new("1", (w * FINE, h * FINE))
            ImageDraw.Draw(mask).polygon(points, fill=1)
            shape ^= np.asarray(mask)
        out |= shape
    return out


def at(x0, y0, sx=1.0, sy=1.0):
    return lambda x, y: (x0 + x * sx, y0 + y * sy)


def on_arc(ring):
    """The fan club's line round the ring."""
    cx, cy, rx, ry = ring

    def place(x, y):
        r, t = ry + ARC_LAST - y, (x - ARC_LONG / 2) / (ry + ARC_MIDDLE)
        return cx + np.sin(t) * r * rx / ry, cy - np.cos(t) * r
    return place


def boxes(size, *rects):
    """A shape of plain boxes (x0, y0, x1, y1)."""
    out = np.zeros((size[0] * FINE, size[1] * FINE), bool)
    for rect in rects:
        x0, y0, x1, y1 = (round(v * FINE) for v in rect)
        out[y0:y1, x0:x1] = True
    return out


def frame(size, x0, y0, x1, y1, thick, corner):
    """A line round a box, its corners cut straight; `corner` is the cut's side."""
    image = Image.new("1", (size[1] * FINE, size[0] * FINE))
    draw = ImageDraw.Draw(image)
    for by, fill in ((0, 1), (thick, 0)):
        # A line as thick along the cut as along the sides.
        cut = corner - by * (2 - 2 ** 0.5)
        a, b, c, d = x0 + by, y0 + by, x1 - by, y1 - by
        draw.polygon([(x * FINE - 0.5, y * FINE - 0.5) for x, y in (
            (a + cut, b), (c - cut, b), (c, b + cut), (c, d - cut), (c - cut, d), (a + cut, d), (a, d - cut), (a, b + cut))],
            fill=fill)
    return np.asarray(image)


def plate(size, words, box):
    """The newscast's blue plate in a box: how much of it covers each pixel, and
    its colours, from left to right."""
    found = words["plate"]
    x0, y0, x1, y1 = box
    wide, high = (x1 - x0) / 1000, (y1 - y0) / 1000  # the plate is measured in thousandths of its box
    image = Image.new("1", (size[1] * FINE, size[0] * FINE))
    draw = ImageDraw.Draw(image)

    def put(points, fill):
        draw.polygon([((x0 + x * wide) * FINE - 0.5, (y0 + y * high) * FINE - 0.5) for x, y in points], fill=fill)
    rx, ry = found["corner"]
    turns = np.linspace(0, np.pi / 2, 40)
    put([(cx + rx * np.cos(t + k), cy + ry * np.sin(t + k)) for cx, cy, k in (
        (1000 - rx, 1000 - ry, 0), (rx, 1000 - ry, np.pi / 2), (rx, ry, np.pi), (1000 - rx, ry, 1.5 * np.pi)) for t in turns], 1)
    t = np.linspace(0, 1, 200)[:, None]
    a, b, c, d = np.array(found["curve"], float)
    line = (1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d
    put([(-20, a[1]), *line, (d[0], found["under"]), (-20, found["under"])], 0)
    left, top, right, bottom = -20, *found["slit"]
    put([(left, top), (right, top), (right, bottom), (left, bottom)], 0)
    x = ((np.arange(size[1] * SCALE) + 0.5) / SCALE - x0) / wide
    stops = np.array(found["colours"], float)
    rgb = np.stack([np.interp(x, stops[:, 0], stops[:, k]) for k in (1, 2, 3)], -1)
    return small(np.asarray(image)), np.broadcast_to(rgb, (size[0] * SCALE, *rgb.shape))


def small(shape):
    return shrunk(shape.astype(float), FINE // SCALE)


# ---- the pages


def mixed(back, ink, cover):
    return np.asarray(back, float) + (np.asarray(ink, float) - np.asarray(back, float)) * cover[..., None]


def emergency(words, scale=0.5):
    """The word over itself in two colours; the large screen's is twice this."""
    size, ink = (round(128 * scale), round(256 * scale)), words["EMERGENCY"]
    h, w = size[0] * SCALE, size[1] * SCALE
    rgb, cover = np.broadcast_to(np.array((51.0, 0, 1)), (h, w, 3)), np.zeros((h, w))
    for colour, (x, y) in (((255, 0, 0), ink["at"][0]), ((255, 226, 2), ink["at"][1])):
        part = small(filled(ink["letters"], size, at(x * 2 * scale, y * 2 * scale, scale, scale)))
        rgb, cover = mixed(rgb, colour, part), np.maximum(cover, part)
    return np.dstack([rgb, cover * 255]), None


def system_deleted(words):
    size = (64, 128)
    shape = boxes(size, *words["system_deleted"]["boxes"])
    for word in ("SYSTEM", "DELETED"):
        shape |= filled(words[word]["letters"], size, at(*words[word]["at"][0]))
    cover = small(shape)
    return np.dstack([mixed((0, 0, 0), (197, 55, 55), cover), cover * 255]), None


def newscast(words):
    size = (128, 256)
    cream = np.zeros((size[0] * FINE, size[1] * FINE), bool)
    for word in ("DAYTRON", "Factory"):
        cream |= filled(words[word]["letters"], size, at(*words[word]["at"][0]))
    red = filled(words["LIVE"]["letters"], size, at(*words["LIVE"]["at"][0]))
    edge = grown(cream | red, words["newscast"]["edge"] * FINE)
    edge |= ~grown(~grown(grown(red, words["newscast"]["edge"] * FINE), FINE), FINE)  # none between LIVE's E's arms
    line = frame(size, 4, 100, 124, 124, 2, 4)
    rgb = mixed(mixed((0, 0, 0), (255, 251, 213), small(cream)), (249, 5, 5), small(red | line))
    blue, blues = plate(size, words, words["newscast"]["plate"])
    there = (blue > 0)[..., None]
    return (np.dstack([np.where(there, blues, rgb), np.maximum(small(edge | line), blue) * 255]),
            np.ones((size[0] * SCALE, size[1] * SCALE)))


def newscast_logo(words):
    """SPACE-REPORT up the picture's left side: purple on a white copy of it."""
    logo, size = words["newscast_logo"], (26, 106)  # the strip, turned to be read
    (x, y), (sx, sy), (right, down) = logo["at"], logo["scale"], logo["under"]
    letters = words["SPACE-REPORT"]["letters"]
    purple = small(filled(letters, size, at(x, y, sx, sy)))
    white = small(filled(letters, size, at(x + right, y + down, sx, sy)))
    strip = np.dstack([mixed((255, 255, 255), (143, 63, 150), purple), np.maximum(purple, white) * 255])
    rgba, ours = np.zeros((128 * SCALE, 256 * SCALE, 4)), np.zeros((128 * SCALE, 256 * SCALE))
    top = 10 * SCALE
    rgba[top:top + 106 * SCALE, :26 * SCALE] = np.rot90(strip, -1)
    ours[top:top + 106 * SCALE, :24 * SCALE] = 1
    return rgba, ours


def space_report(words):
    size = (256, 512)
    white = small(filled(words["SPACE-REPORT"]["letters"], size, at(*words["SPACE-REPORT"]["at"][0])))
    purple = np.zeros_like(white)
    for word in ("SPACE", "-REPORT"):
        purple = np.maximum(purple, small(filled(words[word]["letters"], size, at(*words[word]["at"][0]))))
    ours = np.zeros_like(white)
    for x0, y0, x1, y1 in ((88, 8, 508, 55), (136, 55, 412, 139), (5, 139, 392, 256)):  # clear of the stars
        ours[y0 * SCALE:y1 * SCALE, x0 * SCALE:x1 * SCALE] = 1
    blue, blues = plate(size, words, words["plate"]["box"])
    rgb = np.where((blue > 0)[..., None], blues, mixed((255, 255, 255), (143, 63, 150), purple))
    return np.dstack([rgb, np.maximum(np.maximum(white, purple), blue) * 255]), ours


def surface(terms, x, y):
    """A colour over a box: terms[i][j] of x^i y^j, each -1 to 1 across it."""
    return sum(np.asarray(c) * (x ** i * y ** j)[..., None] for i, row in enumerate(terms) for j, c in enumerate(row))


def soft(a, by):
    """`a` (0 to 1) blurred, `by` texels."""
    return np.asarray(Image.fromarray((a * 255).round().astype(np.uint8)).filter(ImageFilter.GaussianBlur(by * SCALE)),
                      float) / 255


def lit(cover):
    """How near a letter's upper left edge is, and its lower right one."""
    cover, k = soft(cover, 0.5), round(0.75 * SCALE)
    pad = np.pad(cover, k)
    return np.clip(cover - pad[:-2 * k, :-2 * k], 0, 1), np.clip(cover - pad[2 * k:, 2 * k:], 0, 1)


def fan_card(words, name):
    card = words[name]
    size = card["size"]
    h, w = size[0] * SCALE, size[1] * SCALE
    rgb, ours = np.zeros((h, w, 3)), np.zeros((h, w))
    for part in card["parts"]:
        letters = [(words[word]["letters"], on_arc(RINGS[name]) if where is None else at(*where))
                   for word, where in part["words"]]
        cover = small(np.any([filled(shapes, size, place) for shapes, place in letters], axis=0))
        x0, y0, x1, y1 = part["box"]
        x, y = ((np.arange(n * SCALE) + 0.5) / SCALE for n in (size[1], size[0]))
        x, y = np.meshgrid((x - x0) / (x1 - x0) * 2 - 1, (y - y0) / (y1 - y0) * 2 - 1)
        up, down = lit(cover)
        x, y = np.clip(x, -1, 1), np.clip(y, -1, 1)
        back = surface(part["back"], x, y)
        ink = surface(part["ink"], x, y)
        ink += (np.array(part["light"]) - ink) * np.minimum(1, up * part["shine"])[..., None]
        ink += down[..., None] * part["dark"]
        # Ours round the letters, past the console's soft edge, and out softly.
        near = soft(grown(cover > 0.5, 2.0 * SCALE), 0.5)
        picked = near > 0
        rgb[picked] = mixed(back, ink, cover)[picked]
        ours = np.maximum(ours, near)
    return np.dstack([np.clip(rgb, 0, 255), np.full((h, w), 255.0)]), ours


def page(name, words):
    """(the page, top row first; where it is ours, None for all of it)."""
    made = {"emergency": emergency, "emergency_large": lambda words: emergency(words, 1.0),
            "newscast_logo": newscast_logo, "system_deleted": system_deleted, "newscast": newscast,
            "space_report": space_report}.get(name)
    return made(words) if made else fan_card(words, name)


def saved(rgba, ours, bottom_up):
    """As the game reads it: a picture of the disc whose first row is the top
    one is kept upside down, for the game turns every page over."""
    halves = [rgba] if ours is None else [rgba, np.dstack([ours * 255] * 3 + [np.full(ours.shape, 255.0)])]
    halves = [half if bottom_up else half[::-1] for half in halves]
    return Image.fromarray(np.concatenate(halves).round().astype(np.uint8), "RGBA")


# ---- the outlines, traced


def sampled(ink, x0, y0, sx, sy, h, w, fine=6):
    """The drawing's ink in h by w texels, a texel sx by sy of its pixels."""
    x = np.clip((x0 + (np.arange(w * fine) + 0.5) / fine * sx).astype(int), 0, ink.shape[1] - 1)
    y = np.clip((y0 + (np.arange(h * fine) + 0.5) / fine * sy).astype(int), 0, ink.shape[0] - 1)
    return ink[np.ix_(y, x)].reshape(h, fine, w, fine).mean((1, 3))


def alike(a, b):
    return np.minimum(a, b).sum() / max(1e-9, np.maximum(a, b).sum())


def climbed(start, steps, score):
    best, value = list(start), score(start)
    for step in (1.0, 0.5, 0.25, 0.1):
        moved = True
        while moved:
            moved = False
            for i, size in enumerate(steps):
                for d in (-size * step, size * step):
                    trial = list(best)
                    trial[i] += d
                    got = score(trial)
                    if got > value + 1e-6:
                        best, value, moved = trial, got, True
    return best, value


def alone(mask, drawn):
    """One letter of the drawing LARGER times its size, its edge smooth."""
    near = np.asarray(Image.fromarray(mask).filter(ImageFilter.MaxFilter(5)))
    grey = Image.fromarray(np.where(near, np.asarray(drawn), 0).astype(np.uint8))
    grey = grey.resize((grey.width * LARGER, grey.height * LARGER), Image.LANCZOS)
    return np.asarray(grey.filter(ImageFilter.GaussianBlur(LARGER * 0.8))) > 127


def levelled(contour):
    """A contour with the lines that are all but level, or upright, made so."""
    start, segs = contour
    points = [list(start)] + [list(p) for _, *ps in segs for p in ps]
    k = 0
    for kind, *ps in segs:
        if kind == "line":
            a, b = points[k], points[k + 1]
            for along, off in ((0, 1), (1, 0)):
                if abs(b[along] - a[along]) > 2 and abs(b[off] - a[off]) < 0.06 * abs(b[along] - a[along]):
                    a[off] = b[off] = (a[off] + b[off]) / 2
        k += len(ps)
    # The last point is the first again.
    if np.hypot(points[-1][0] - start[0], points[-1][1] - start[1]) < 1e-6 + 0.6:
        points[0] = points[-1]
    out, k = [], 1
    for kind, *ps in segs:
        out.append((kind, *(tuple(p) for p in points[k:k + len(ps)])))
        k += len(ps)
    return [tuple(points[0]), out]


def traced(drawings, sheet, one_shape):
    """{word: (letters, in the sheet's texels)} of a drawing. With one_shape,
    a letter drawn several times keeps the drawing that fits all its places."""
    import trace_word  # noqa: E402 (potracer)
    folder = Path(drawings) / sheet
    drawn = Image.open(folder / "des.jpg").convert("L")
    console = np.asarray(Image.open(folder / "ref.png"), float) / 255
    unit = drawn.width / console.shape[1]
    top = (drawn.height - console.shape[0] * unit) / 2
    ink = np.asarray(drawn.filter(ImageFilter.GaussianBlur(0.8))) > 127
    layout = json.loads((folder / "layout.json").read_text(encoding="utf-8"))
    out, seen = {}, {}
    for word in layout:
        h, w, z = *word["shape"], word["z"]
        goal = console[np.ix_((word["y"] + (np.arange(h) + 0.5) * z).astype(int),
                              (word["x"] + (np.arange(w) + 0.5) * z).astype(int))]
        (x0, y0, sx, sy), fit = climbed(
            [word["x"] * unit, word["y"] * unit + top, z * unit, z * unit], [z, z, 0.02 * z, 0.03 * z],
            lambda v: alike(sampled(ink.astype(float), *v, h, w), goal))
        print(f"{sheet}: {word['text']} {fit:.3f}")
        a, b = max(0, int(y0)), int(y0 + h * sy) + 1
        c, d = max(0, int(x0)), int(x0 + w * sx) + 1
        cut = np.zeros_like(ink)
        cut[a:b, c:d] = ink[a:b, c:d]
        text = word["text"].replace(" ", "").replace("-", "")
        masks = trace_word.letters_of(cut, len(text)) if one_shape else [cut]
        letters = []
        for mask in masks:
            contours = [[((s[0] / LARGER - x0) / sx, (s[1] / LARGER - y0) / sy),
                         [(kind, *(((p[0] / LARGER - x0) / sx, (p[1] / LARGER - y0) / sy) for p in points))
                          for kind, *points in segs]]
                        for s, segs in trace_word.trace(alone(mask, drawn), 1.2)]
            letters.append([levelled(c) for c in contours] if one_shape else contours)
        out[word["text"]] = letters
        for i, (ch, letter) in enumerate(zip(text, letters) if one_shape else ()):
            if "-" + "".join(text[i:]) == word["text"][word["text"].find("-"):]:
                continue  # the R the dash runs into
            seen.setdefault((ch, round(h * 0.2) if sheet == "pesado" else word["text"] == "SPACE-REPORT"), []).append(
                (word["text"], i, letter, goal))
    for places in seen.values():
        if len(places) < 2:
            continue
        # Each drawing of the letter in every place of it.
        tries = []
        for _, _, letter, _ in places:
            put = [settled(letter, other, goal) for _, _, other, goal in places]
            tries.append((min(v for _, v in put), [p for p, _ in put]))
        _, put = max(tries, key=lambda t: t[0])
        for (word, i, _, _), letter in zip(places, put):
            out[word][i] = letter
    return out


def bounds(letter):
    points = np.array([p for contour in letter for p in flat(contour)])
    return points.min(0), points.max(0)


def moved(letter, dx, dy):
    return [[(s[0] + dx, s[1] + dy), [(kind, *((p[0] + dx, p[1] + dy) for p in points)) for kind, *points in segs]]
            for s, segs in letter]


def settled(letter, other, goal):
    """`letter` where `other` stands, on the console's texels: (it, likeness)."""
    lo, hi = bounds(letter)
    olo, ohi = bounds(other)
    start = ((olo[0] + ohi[0] - lo[0] - hi[0]) / 2, ohi[1] - hi[1])
    x0, x1 = max(0, int(olo[0]) - 2), min(goal.shape[1], int(ohi[0]) + 3)
    shape = shrunk(filled([other], goal.shape, at(0, 0)).astype(float), FINE)[:, x0:x1]
    near = goal[:, x0:x1] * (np.asarray(Image.fromarray((shape > 0).astype(np.uint8)).filter(ImageFilter.MaxFilter(3))) > 0)

    def score(v):
        return alike(shrunk(filled([moved(letter, *v)], goal.shape, at(0, 0)).astype(float), FINE)[:, x0:x1], near)
    best, value = climbed(start, [0.5, 0.5], score)
    return moved(letter, *best), value


def rounded(value, digits=4):
    if isinstance(value, (list, tuple)):
        return [rounded(v, digits) for v in value]
    return value if isinstance(value, (str, bool, int)) or value is None else round(float(value), digits)


def placed(letters, goal, start, scale=1.0):
    """Where the letters' sheet starts on the picture."""
    def score(v):
        return alike(shrunk(filled(letters, goal.shape, at(*v, scale, scale)).astype(float), FINE), goal)
    return climbed(start, [0.5, 0.5], score)


def fitted(values, x, y, across, down):
    """The surface through values: terms[i][j], a colour each."""
    terms = np.stack([x ** i * y ** j for i in range(across + 1) for j in range(down + 1)], -1)
    return np.linalg.lstsq(terms, values, rcond=None)[0].reshape(across + 1, down + 1, -1)


def card_part(rgb, words, names, ring, box):
    """The colours of a card's line: the card's behind it, the letters', and
    the light and the dark along their edges."""
    h, w = rgb.shape[:2]
    shape = np.any([filled(words[n], (h, w), on_arc(ring) if where is None else at(*where)) for n, where in names], axis=0)
    fine = small(shape)
    cover = shrunk(fine, SCALE)
    up, down = (shrunk(v, SCALE) for v in lit(fine))
    x0, y0, x1, y1 = box
    yy, xx = np.mgrid[:h, :w]
    x, y = (xx + 0.5 - x0) / (x1 - x0) * 2 - 1, (yy + 0.5 - y0) / (y1 - y0) * 2 - 1
    inside = (abs(x) <= 1) & (abs(y) <= 1)
    far = grown(cover > 0.02, 2)
    near = grown(cover > 0.02, 5)
    if ring and names[0][1] is None:  # clear of the ring and of the card's line above
        cx, cy, rx, ry = ring
        inside &= np.hypot((xx + 0.5 - cx) / rx * ry, yy + 0.5 - cy) > ry + 3
    ground = inside & near & ~far
    back = fitted(rgb[ground], x[ground], y[ground], 4, 2)
    core = inside & (cover > 0.5)
    under = surface(back, x, y)
    ways = [x ** i * y ** j for i in range(4) for j in range(2)]
    # The console's letters are blurred: ours are compared blurred alike.
    tries = []
    for by in (0.4, 0.6, 0.8, 1.0):
        def blurred(a):
            way = np.exp(-0.5 * (np.arange(-4, 5) / by) ** 2)
            for axis in (0, 1):
                a = sum(np.roll(a, k - 4, axis) * v for k, v in enumerate(way / way.sum()))
            return a
        for shine in np.arange(0.3, 1.3, 0.1):
            lighter = np.minimum(1, up * shine)
            terms = np.stack([blurred(way * cover * (1 - lighter))[core] for way in ways]
                             + [blurred(way * cover)[core] for way in (down, lighter)], -1)
            card = (under * (1 - blurred(cover))[..., None])[core]
            found = np.linalg.lstsq(terms, rgb[core] - card, rcond=None)[0]
            tries.append((np.abs(terms @ found + card - rgb[core]).mean(), by, shine, found))
    off, by, shine, found = min(tries, key=lambda t: t[0] + (1e3 if t[3][9].max() > 250 else 0))
    print(f"  blur {by}, shine {shine:.1f} of {found[9].round()}, dark {found[8].round()}: off by {off:.1f}")
    made = under
    print("  the card round them off by", np.abs(made - rgb)[ground].mean().round(1))
    return {"words": names, "box": box, "back": back.tolist(), "ink": found[:8].reshape(4, 2, -1).tolist(),
            "shine": float(shine), "light": found[9].tolist(), "dark": found[8].tolist()}


def plate_of(rgba):
    """The blue plate, by SPACE-REPORT's picture, where it is twice as large."""
    cover = np.minimum(1, rgba[..., 3] / 127.0)
    x0, x1 = 20 - cover[216:226, 5:20].sum(1).mean(), 380 + cover[170:200, 380:392].sum(1).mean()
    y0, y1 = 145 - cover[139:145, 100:300].sum(0).mean(), 245 + cover[245:256, 100:300].sum(0).mean()
    under = 222 - cover[215:222, 100:300].sum(0).mean()
    slit = (300 + (1 - cover[229:231, 300:315]).sum(1).mean(),
            222 + cover[222:229, 100:300].sum(0).mean(), 236 - cover[229:236, 100:300].sum(0).mean())
    # The swoosh: a curve through where the plate's upper part ends.
    tip = 300.0 + np.nonzero(cover[214:216, 300:380].min(0) < 0.9)[0].max() + 1
    xs = np.r_[12:40, 40:int(tip) - 4:4]
    ends = np.array([y0 + cover[139:215, x].sum() for x in xs])

    def points(v):
        return np.array(((x0, v[0]), (v[1], v[2]), (v[3], v[4]), (tip, under)))

    def off(v):
        t = np.linspace(0, 1, 400)[:, None]
        a, b, c, d = points(v)
        line = (1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d
        # In the steep part a texel is as far along the curve as down it.
        slope = np.gradient(ends, xs)
        return -np.sqrt((((np.interp(xs + 0.5, line[:, 0], line[:, 1]) - ends) ** 2) / (1 + slope ** 2)).mean())
    curve, error = climbed((148.0, 80.0, 196.0, 200.0, 210.0), (2.0, 16.0, 8.0, 16.0, 4.0), off)
    print(f"the plate's curve: off by {-error:.2f} texels")

    def part(x, y):
        return [(x - x0) / (x1 - x0) * 1000, (y - y0) / (y1 - y0) * 1000]
    right, top = part(slit[0], slit[1])
    # The corner: the box's less what is missing from it.
    lower = cover[238:256, 370:392]
    missing = (x1 - 370) * (y1 - 238) - lower.sum()
    corner = (missing / (1 - np.pi / 4)) ** 0.5
    colours = [[part(x + 0.5, 0)[0], *rgba[222, x, :3].tolist()] for x in range(14, 384, 23)]
    return {"box": [float(v) for v in (x0, y0, x1, y1)],
            "corner": [corner / (x1 - x0) * 1000, corner / (y1 - y0) * 1000],
            "curve": [part(*p) for p in points(curve)], "under": part(0, under)[1],
            "slit": [top, right, part(0, slit[2])[1]], "colours": colours}


def trace(drawings, disc):
    words = {}
    for sheet, one_shape in (("pesado", True), ("inclinado", True), ("jornal", True), ("cartao", False)):
        words.update(traced(drawings, sheet, one_shape))
    pictures = {name: picture(disc, sign).astype(float) for name, sign in SIGNS.items()}
    shown = {name: np.minimum(1, rgba[..., 3] / 127) for name, rgba in pictures.items()}
    out = {}

    def put(word, goal, *starts, scale=1.0):
        found = []
        for start in starts:
            x, y = start
            h, w = goal.shape
            high, wide = bounds([c for letter in words[word] for c in letter])[1][::-1]
            rows = np.zeros_like(goal)
            rows[max(0, int(y)):min(h, int(y + high * scale) + 3), max(0, int(x)):min(w, int(x + wide * scale) + 3)] = 1
            where, fit = placed(words[word], goal * rows, start, scale)
            print(f"{word} at {where[0]:.2f},{where[1]:.2f}: {fit:.3f}")
            found.append(where)
        out[word] = {"at": found, "letters": words[word]}

    put("EMERGENCY", shown["emergency"], (1, 4), (1, 36), scale=0.5)
    put("SYSTEM", shown["system_deleted"], (2, 6))
    put("DELETED", shown["system_deleted"], (2, 36))
    light = np.clip(pictures["newscast"][..., 0] / 255, 0, 1)
    light[:, 200:] *= light[:, 200:] > 0.2
    put("DAYTRON", light, (34, 6))
    put("Factory", light, (108, 33))
    put("LIVE", np.clip(pictures["newscast"][..., 0] / 249, 0, 1), (30, 68))
    put("SPACE-REPORT", shown["space_report"], (90, 10))
    purple = np.clip((255 - pictures["space_report"][..., 1]) / (255 - 63), 0, 1) * (shown["space_report"] > 0.15)
    put("SPACE", purple, (142, 58))
    put("-REPORT", purple, (140, 98))

    # The logo's SPACE-REPORT, by its purple, then the white copy by the cover.
    strip = np.rot90(pictures["newscast_logo"][10:116, :26], 1)
    cover = np.minimum(1, strip[..., 3] / 127)
    goal = np.clip((strip[..., 0] - strip[..., 1]) / 80, 0, 1) * cover

    def logo(v):
        return shrunk(filled(words["SPACE-REPORT"], goal.shape, at(*v)).astype(float), FINE)
    at_logo, fit = climbed((9.0, 9.5, 0.225, 0.225), (0.5, 0.5, 0.003, 0.01), lambda v: alike(logo(v), goal))
    under, whole = climbed((1.0, 1.0), (0.5, 0.5), lambda v: alike(np.maximum(
        logo(at_logo), logo((at_logo[0] + v[0], at_logo[1] + v[1], *at_logo[2:]))), cover))
    print(f"the logo's SPACE-REPORT at {np.round(at_logo, 3)}: {fit:.3f}; white {np.round(under, 2)}: {whole:.3f}")
    out["newscast_logo"] = {"at": at_logo[:2], "scale": at_logo[2:], "under": under}

    # The square and the dash after the words, by their ink.
    cover = shown["system_deleted"]
    rects = []
    for x0, y0, x1, y1 in ((99, 4, 127, 34), (106, 50, 127, 63)):
        part = cover[y0:y1, x0:x1]
        across, down = part.max(0), part.max(1)
        xs, ys = np.nonzero(across > 0.5)[0], np.nonzero(down > 0.5)[0]
        rects.append([x0 + xs[0] - across[:xs[0]].sum(), y0 + ys[0] - down[:ys[0]].sum(),
                      x0 + xs[-1] + 1 + across[xs[-1] + 1:].sum(), y0 + ys[-1] + 1 + down[ys[-1] + 1:].sum()])
    out["system_deleted"] = {"boxes": rects}

    # The newscast's black edge: as wide as its cover's.
    size = (128, 256)
    shape = np.any([filled(out[n]["letters"], size, at(*out[n]["at"][0])) for n in ("DAYTRON", "Factory", "LIVE")], axis=0)
    goal = shown["newscast"].copy()
    goal[96:], goal[68:, 128:] = 0, 0
    edge = max((alike(shrunk(grown(shape, r * FINE).astype(float), FINE), goal), r) for r in np.arange(1.0, 3.3, 0.125))
    print(f"the newscast's edge {edge[1]} texels: {edge[0]:.3f}")
    out["newscast"] = {"edge": edge[1]}
    out["plate"] = plate_of(pictures["space_report"])
    there = shown["newscast"][68:, 128:]
    out["newscast"]["plate"] = [float(v) for v in (
        140 - there[104 - 68:107 - 68, :12].sum(1).mean(), 84 - there[:16, 32:112].sum(0).mean(),
        245 + there[16:32, 117:].sum(1).mean(), 112 + there[44:, 32:112].sum(0).mean())]
    for name in ("space_report", "newscast"):
        box = out["plate"]["box"] if name == "space_report" else out["newscast"]["plate"]
        cover = shown[name]
        x0, y0, x1, y1 = int(box[0]) - 2, int(box[1]) - 1, int(box[2]) + 3, int(box[3]) + 2
        ours = shrunk(plate(cover.shape, out, box)[0], SCALE)
        print(f"{name}'s plate at {np.round(box, 2)}: {alike(ours[y0:y1, x0:x1], cover[y0:y1, x0:x1]):.3f}")

    for name, top, number, row in (("fan_card_00125", 0, "00125", 362), ("fan_card_78500", 83, "78500", 442)):
        rgb = pictures[name][..., :3]
        print(name)
        under = [["members No,", [118, 362 + top]], [number, [305, row]]]
        over = [["MIO fan club", None]]
        ring = RINGS[name]
        out[name] = {"size": list(rgb.shape[:2]), "parts": [
            card_part(rgb, words, under, None, [112, 360 + top, 416, 398 + top]),
            card_part(rgb, words, over, ring, [166, 26 + top, 346, 76 + top])]}
    for word in ("members No,", "00125", "78500", "MIO fan club"):
        out[word] = {"letters": words[word]}
    text = json.dumps({"source": "Gemini's drawings of the console's words, traced (scene_signs.py --trace)",
                       "signs": {k: {a: rounded(b) for a, b in v.items()} if "parts" not in v else
                                 {"size": v["size"], "parts": [{a: rounded(b, 2) for a, b in p.items()} for p in v["parts"]]}
                                 for k, v in out.items()}}, separators=(",", ":"))
    LETTERS.write_text(text.replace('"],"', '"],\n"').replace('},"', '},\n"') + "\n", encoding="utf-8", newline="\n")


def sheet(name, rgba, ours, disc, folder):
    """The console's picture and ours on it, 4 times the size."""
    console = picture(disc, SIGNS[name])
    full = np.zeros((rgba.shape[0] // SCALE, rgba.shape[1] // SCALE, 4), np.uint8)
    full[:console.shape[0], :console.shape[1]] = console
    larger = np.asarray(Image.fromarray(full, "RGBA").resize((rgba.shape[1], rgba.shape[0]), Image.BILINEAR), float)
    where = np.ones(rgba.shape[:2]) if ours is None else ours
    new = rgba * np.array([1, 1, 1, 128 / 255])
    both = larger * (1 - where[..., None]) + new * where[..., None]
    shown = []
    for image in (larger, both):
        a = np.minimum(1, image[..., 3:] / 127)
        shown.append(image[..., :3] * a + np.array([90.0, 110, 90]) * (1 - a))
    Image.fromarray(np.concatenate(shown, 0 if rgba.shape[1] > 1.5 * rgba.shape[0] else 1).round().astype(np.uint8)).save(
        Path(folder) / f"{name}.png")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("signs", nargs="*", choices=[[], *SIGNS], default=[])
    ap.add_argument("--disc", default=str(ROOT / "disc"))
    ap.add_argument("--trace", metavar="DRAWINGS")
    ap.add_argument("--sheet", metavar="DIR")
    args = ap.parse_args()
    if args.trace:
        trace(args.trace, args.disc)
    signs = json.loads(LETTERS.read_text(encoding="utf-8"))["signs"]
    for sign in args.signs or SIGNS:
        rgba, ours = page(sign, signs)
        saved(rgba, ours, SIGNS[sign][2]).save(OUT / f"{sign}.png", optimize=True)
        print("wrote", OUT / f"{sign}.png")
        if args.sheet:
            sheet(sign, rgba, ours, args.disc, args.sheet)
