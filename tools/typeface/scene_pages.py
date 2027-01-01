"""The texts printed on the game's scenes, drawn sharp: src/scene_pages/*.png.

Four pictures of the disc (event\\...\\*_en.chr) are a page of text a scene shows
on a flat model of its own: the three lines that open chapter 9, chapter 10's
letter, the epilogue and THE END; the European text has each in its language. Each is
drawn here with our own letters, 4 times the picture's size, every letter where the
console's is; the game puts the page in the picture's place (src/scene_pages.cpp). Chapter 14's
Congratulations!! is a drawing (src/scene_pages/congratulations.png,
congratulations.py).

  python -I tools/typeface/scene_pages.py [PAGE...] [--disc disc] [--sheet DIR]

Needs numpy, Pillow and the player's extracted disc with the European text
(Install-European.bat), which are only read: the sizes, weights and places
come from its pictures, and none of its pixels go into the pages. --sheet writes the console's page beside ours, which has the
disc's pixels: never into git.
"""
import argparse
import os
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "disc"))
import european  # noqa: E402
import pieces  # noqa: E402
from pages import eur_read  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "src" / "scene_pages"
LETTERS = ROOT / "thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf"
NAMES = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersNames-Regular.ttf"
TITLE = ROOT / "thirdparty/fonts/rogue-letters/RogueLettersTitle-Regular.otf"
SQUARED = ROOT / "thirdparty/fonts/michroma/Michroma-Regular.ttf"
PLAIN = ROOT / "thirdparty/fonts/tex-gyre/texgyreheros-regular.otf"
SCALE = 4  # the page's pixels per texel
FITTED, FINE = 8, 16  # pixels per texel where the size is fitted, and the letters placed

# The console's I and l are bare bars and its quotes are straight in these
# pages, where the dialogue's font has serifs, a tail and slanted ones.
BARE = "Il'\""

# A group of lines: the font of its letters, and the ink a letter's cell holds,
# in texels (chapter 9's second and third lines are in another typeface, its a
# of two storeys, each letter in a cell of one width, the m and the w squeezed
# into theirs); None: as the font spaces them.
DIALOGUE, CELLS, CAPITALS = (LETTERS, None), (NAMES, 9.0), (PLAIN, None)
# THE END in the other languages: small letters too, of another typeface.
FIN = (SQUARED, None)
# The fit starts from Ende's size, the one of its three words with the most to
# measure.
FIN_SIZE = (22.35, 34.35, 0.54)
# Its e, wider, higher and thinner than the other letters' size makes it: em
# across and down, growth and how far under the baseline, in texels.
OWN = {"e": (24.32, 35.37, 0.28, 0.25)}
# THE END's D, squarer than Heros's: the title's, its heavier strokes (113 of
# a thousandth of the em to 93) brought to the others'.
SQUARE = {"D": (TITLE, -0.01)}

# Each page: the disc's file but its language, its group, and its lines by
# language; the European ones are the installed European text's
# (Install-European.bat).
TEXTS = {
    "three_key_pieces": (r"event\ev09\ev09_0010_0\ev09_0010_0_cut00pic", DIALOGUE, {
        "en": ["After collecting all three Key Pieces,", "The crew moored the Dorgenark in safe space",
               "and reported to Captain Dorgengoa."],
        "fr": ["Apr\u00e8s avoir r\u00e9cup\u00e9r\u00e9 les 3 morceaux de cl\u00e9,", "l'\u00e9quipage mit le Dorgenark en lieu s\u00fbr",
               "et alla faire son rapport au capitaine Dorgengoa."],
        "de": ["Nachdem sie alle drei Schl\u00fcsselteile gesammelt hatten,",
               "brachte die Besatzung die Dorgenark an einen sicheren Ort",
               "und erstattete Kapit\u00e4n Dorgengoa Bericht."],
        "es": ["Tras reunir las tres piezas clave,", "la tripulaci\u00f3n amarra el Dorgenarca a salvo",
               "e informa al Capit\u00e1n Dorgengoa."],
        "it": ["Dopo aver trovato tutti e tre gli Emblemi,", "l'equipaggio attracc\u00f2 la Dorgenark al sicuro",
               "e fece rapporto al Capitano Dorgengoa."]}),
    "letter": (r"event\ev10\ev10_0030_0\ev10_0030_0_cut04pic", DIALOGUE, {
        "en": ["\u201cMy dear wife that's waiting for me...", "it doesn't seem like I'll be able to",
               "get back home.", "I wanted to bring this money", "to you before I part this world,",
               "but it doesn't look like", "I'll be able to do so.", "I'm sorry, Emily.\u201d"],
        "fr": ["\u201cMa ch\u00e8re \u00e9pouse, j'ignore ce qui m'attend,", "mais j'ai peur de ne pas pouvoir rentrer...",
               "Je voulais t'apporter cet argent", "avant de quitter ce monde,", "mais je crains de ne pas y arriver.",
               "Je suis d\u00e9sol\u00e9, Emilie.\u201d"],
        "de": ["\u201eMeine liebe Frau, du wartest auf mich ...", "Aber ich werde vermutlich nicht",
               "in der Lage sein, zu dir zur\u00fcckzukommen.", "Ich wollte dir dieses Geld bringen,",
               "bevor ich von dieser Welt gehe,", "aber es sieht nicht so aus,", "als w\u00fcrde ich das schaffen.",
               "Es tut mir Leid, Emily.\""],
        "es": ["\u201cMi querida esposa me espera...", "parece que no conseguir\u00e9 volver a casa.",
               "Quer\u00eda entregarte este dinero antes", "de partir de este mundo,",
               "pero parece que no lo voy a conseguir.", "Lo siento, Emilia.\u201d"],
        "it": ["\u201cLa mia benamata consorte mi sta aspettando...", "Ma, a quanto pare, non potr\u00f2 tornare a casa.",
               "Volevo portarti un po' di denaro prima", "di lasciare questo mondo,",
               "ma credo proprio che non ci riuscir\u00f2.", "Perdonami, Emily.\u201d"]}),
    "epilogue": (r"event\ev13\ev13_0070_1\ev13_0070_1_cut144_mess", DIALOGUE, {
        "en": ["On that fateful day, Dorgengoa and his crew", "made off with their \"ultimate treasure.\"",
               "Historical records indicate it may have been",
               "the very last heist they ever pulled off as pirates..."],
        "fr": ["Ce jour-l\u00e0, Dorgengoa et son \u00e9quipage", "s'enfuirent avec leur \"fabuleux tr\u00e9sor\".",
               "C'est sans doute le dernier coup", "qu'ils r\u00e9alis\u00e8rent en tant que pirates..."],
        "de": ["An diesem schicksalreichen Tag machten sich", "Dorgengoa und seine Besatzung mit ihrem",
               "\u201eultimativen Schatz\" aus dem Staub.", "Berichten zufolge k\u00f6nnte es der letzte Raub",
               "gewesen sein, den sie als Piraten machten ..."],
        "es": ["En ese gran d\u00eda, Dorgengoa y los suyos se", "llevaron el \"tesoro definitivo\".",
               "Y, seg\u00fan se asegura, fue el \u00faltimo bot\u00edn que se", "agenciaron como piratas.."],
        "it": ["In quel fatidico giorno, Dorgengoa e il suo", "equipaggio rubarono il \"sommo tesoro\".",
               "A quanto narra la storia, quello fu probabilmente", "l'ultimo furto che commisero da pirati..."]}),
    "the_end": (r"event\ev13\ev13_0070_1\ev13_0070_1_the_end", CAPITALS, {
        # the Spanish page is the French one
        "en": ["THE END"], "fr": ["Fin"], "de": ["Ende"], "it": ["Fine"]}),
}
# Lines of another group than their page's.
OTHERS = {("three_key_pieces", "en", 1): CELLS, ("three_key_pieces", "en", 2): CELLS,
          **{("the_end", lang, 0): FIN for lang in ("fr", "de", "it")}}
# name, as src/scene_pages/ has it (English without its language): (the disc's
# file, its lines, each with its group).
PAGES = {name + ("" if lang == "en" else "_" + lang): (
    f"{file}_{lang}.chr", [(OTHERS.get((name, lang, i), group), line) for i, line in enumerate(lines)])
    for name, (file, group, texts) in TEXTS.items() for lang, lines in texts.items()}

def picture(disc, name):
    """The page's texels, top row first (the disc has them bottom up)."""
    lang = name[-6:-4]  # ..._fr.chr
    data = european.disc_from_folder(disc).read(name) if lang == "en" else eur_read(disc, lang, name)
    w, h, indices, palette = pieces.tim2(data, data.find(b"TIM2"))
    return np.array([palette[i] for i in indices], np.uint8).reshape(h, w, 4)[::-1]


def cover(rgba):
    """The letters' cover of each texel (0-1), and the page's two colours."""
    light = rgba[..., :3].astype(float).sum(-1) * np.minimum(rgba[..., 3], 128) / 128
    ink = rgba[light >= light.max() - 1][0][:3].astype(int)
    shown = rgba[(rgba[..., 3] > 0) & (light < light.max() * 0.2)][:, :3]
    values, counts = np.unique(shown, axis=0, return_counts=True)
    back = values[counts.argmax()].astype(int)
    c = (rgba[..., 0].astype(float) - back[0]) / (ink[0] - back[0])
    return np.clip(c, 0, 1) * (rgba[..., 3] > 0), ink, back


def runs(marked, least=1):
    """[start, stop) of each run of marked places, runs `least` or less apart joined."""
    out = []
    for i in np.flatnonzero(marked):
        if out and i - out[-1][1] < least:
            out[-1][1] = i + 1
        else:
            out.append([int(i), int(i) + 1])
    return out


def grown(mask, r):
    """A mask's shape r pixels fatter (thinner when negative), round."""
    if r == 0:
        return mask
    if r < 0:
        return ~grown(~mask, -r)
    out = np.zeros_like(mask)
    for dy in range(-int(r), int(r) + 1):
        dx = int((r * r - dy * dy) ** 0.5)
        row = np.zeros_like(mask)
        src = mask[max(0, -dy):mask.shape[0] - max(0, dy)]
        row[max(0, dy):max(0, dy) + src.shape[0]] = src
        sums = np.cumsum(np.pad(row, ((0, 0), (dx + 1, dx))), axis=1, dtype=np.int32)
        out |= (sums[:, 2 * dx + 1:] - sums[:, :-2 * dx - 1]) > 0
    return out


class Letters:
    """Letters of one size and weight, `fine` pixels a texel: em across and
    down and growth in texels; with `own`, OWN's letters at their own."""
    EM = 512

    def __init__(self, across, down, grow, fine, group, own=False):
        self.across, self.down, self.grow, self.fine, self.group = across, down, grow, fine, group
        self.own = own
        self.cache = {}
        self.fonts = {p: ImageFont.truetype(str(p), self.EM) for p in (group[0], PLAIN, TITLE)}

    def font(self, c):
        if self.group is CAPITALS and c in SQUARE:
            return self.fonts[SQUARE[c][0]]
        return self.fonts[PLAIN if c in BARE else self.group[0]]

    def advance(self, c):
        return self.font(c).getlength(c) / self.EM * self.across

    def mask(self, c):
        """(the letter's shape, its left from the pen and top from the baseline, in pixels)."""
        if c not in self.cache:
            pad, em, f = 64, self.EM, self.font(c)
            img = Image.new("L", (em * 2, em * 2))
            ImageDraw.Draw(img).text((pad, em * 3 // 2), c, font=f, fill=255, anchor="ls")
            across, down, grow, under = self.across, self.down, self.grow, 0.0
            if self.group is CAPITALS and c in SQUARE:
                grow += SQUARE[c][1] * across
            if self.own and c in OWN:
                across, down, grow, under = OWN[c]
            # In the steps the size is fitted at, so a letter drawn finer is as
            # heavy as the one measured.
            grow = int(grow * FITTED) / FITTED
            sx, sy = across * self.fine / em, down * self.fine / em
            if self.group[1]:
                box = img.getbbox()
                sx = min(sx, (self.group[1] - 2 * grow) * self.fine / (box[2] - box[0]))
            size = (round(em * 2 * sx), round(em * 2 * sy))
            shape = np.asarray(img.resize(size, Image.BOX)) >= 128
            edge = int(abs(grow) * self.fine) + 2
            shape = grown(np.pad(shape, edge), grow * self.fine)
            ys, xs = np.nonzero(shape)
            x0, y0 = xs.min(), ys.min()
            self.cache[c] = (shape[y0:ys.max() + 1, x0:xs.max() + 1], x0 - edge - pad * sx,
                             y0 - edge - em * 3 // 2 * sy + under * self.fine)
        return self.cache[c]

    def draw(self, canvas, c, pen, baseline):
        shape, left, top = self.mask(c)
        x, y = round(pen * self.fine + left), round(baseline * self.fine + top)
        h, w = shape.shape
        x0, y0, x1, y1 = max(0, x), max(0, y), min(canvas.shape[1], x + w), min(canvas.shape[0], y + h)
        if x0 < x1 and y0 < y1:
            canvas[y0:y1, x0:x1] |= shape[y0 - y:y1 - y, x0 - x:x1 - x]


def shrunk(canvas, by):
    h, w = canvas.shape
    return canvas.reshape(h // by, by, w // by, by).mean((1, 3))


def words_of(line, console, group):
    """[(word, its console columns)]: the line's widest gaps are its spaces."""
    words = line.split(" ")
    if group in (CAPITALS, FIN):  # spaced out, each letter on its own
        words = list(line.replace(" ", ""))
    spans = runs((console > 0.3).any(0))
    while len(spans) > len(words):
        gaps = [b[0] - a[1] for a, b in zip(spans, spans[1:])]
        i = int(np.argmin(gaps))
        spans[i][1] = spans.pop(i + 1)[1]
    return list(zip(words, spans))


def place(line, console, letters, baseline, refine=True):
    """Each letter's pen and the line's error, on the line's own rows."""
    h, w = console.shape
    pens, off = [], 0.0
    for word, (x0, x1) in words_of(line, console, letters.group):
        a, b = max(0, x0 - 3), min(w, x1 + 3)
        goal = console[:, a:b]
        total = goal.sum()
        at, pen = [], 0.0
        for c in word:
            at.append(pen)
            pen += letters.advance(c)
        first, last = letters.mask(word[0]), letters.mask(word[-1])
        left = first[1] / letters.fine
        right = at[-1] + (last[1] + last[0].shape[1]) / letters.fine
        # The word's ends on the console's, the letters spread between.
        stretch = ((x1 - x0) - (right - left)) / max(1, len(word) - 1)
        at = [x0 - a - left + p + i * stretch for i, p in enumerate(at)]
        if letters.group[1] and len(word) > 1:
            # Even steps: each letter's middle on its cell's.
            half = [(m[1] + m[0].shape[1] / 2) / letters.fine for m in map(letters.mask, word)]
            first, last = at[0] + half[0], at[-1] + half[-1]
            at = [first + (last - first) * i / (len(word) - 1) - m for i, m in enumerate(half)]

        def error(at):
            canvas = np.zeros((h * letters.fine, (b - a) * letters.fine), bool)
            for c, p in zip(word, at):
                letters.draw(canvas, c, p, baseline)
            return np.abs(shrunk(canvas, letters.fine) - goal).sum()

        def settled(at, tails):
            """`at` with each letter moved to where the error is least; first,
            with `tails`, each with all the letters after it."""
            best = error(at)
            for together in (True, False) if tails else (False,):
                for step in (1.0, 0.5, 0.25) if refine else (1.0,):
                    for _ in range(3):
                        moved = False
                        for i in range(len(at)):
                            for d in (-step, step):
                                n = len(at) if together else i + 1
                                trial = at[:i] + [p + d for p in at[i:n]] + at[n:]
                                e = error(trial)
                                if e < best - 1e-6:
                                    at, best, moved = trial, e, True
                        if not moved:
                            break
            return at, best

        start = at
        at, best = settled(start, False)
        if refine and "'" in word[:-1]:
            # An apostrophe closer to its letters than the font's leaves the
            # ones after it a letter off, each then held by the next.
            other, e = settled(start, True)
            if e < best * 0.8:
                at, best = other, e
        pens += [(c, p + a) for c, p in zip(word, at)]
        off += best / total * len(word)
    return pens, off / len(line.replace(" ", ""))


def rows_of(console, count):
    """The rows of each line: a dot or a tail apart from its letters joined."""
    spans = runs((console > 0.3).any(1))
    while len(spans) > count:
        gaps = [(b[0] - a[1]) + 0.3 * min(a[1] - a[0], b[1] - b[0]) for a, b in zip(spans, spans[1:])]
        i = int(np.argmin(gaps))
        spans[i][1] = spans.pop(i + 1)[1]
    return spans


def fit_size(lines, group):
    """One size and weight for lines of (text, console rows), a baseline each."""
    def measure(size, fine=FITTED):
        letters = Letters(*size[:3], fine, group)
        return sum(place(t, c, letters, b, refine=False)[1] for (t, c), b in zip(lines, size[3:])) / len(lines)

    high = float(np.median([c.shape[0] for _, c in lines])) - 8
    size = [high * 1.05, high * 1.05, 0.1] + [c.shape[0] - 4 - (high * 0.25 if set(t) & set("gjpqy,") else 0)
                                             for t, c in lines]
    if group is FIN:
        size[:3] = FIN_SIZE
    best = measure(size)
    for step in (1.0, 0.5, 0.25, 0.125):
        moved = True
        while moved:
            moved = False
            for i in range(len(size)):
                for d in (-step, step):
                    trial = list(size)
                    trial[i] += d * (0.25 if i == 2 else 1.0)
                    if not (4 < trial[0] < 60 and 4 < trial[1] < 60 and -0.5 <= trial[2] <= 1.0):
                        continue
                    e = measure(trial)
                    if e < best - 1e-6:
                        size, best, moved = trial, e, True
    return size, best


def blurred(a, sigma):
    r = int(3 * sigma + 1)
    k = np.exp(-np.arange(-r, r + 1) ** 2 / (2 * sigma * sigma))
    k /= k.sum()
    a = np.apply_along_axis(lambda v: np.convolve(v, k, "same"), 0, a)
    return np.apply_along_axis(lambda v: np.convolve(v, k, "same"), 1, a)


def glow_of(rgba, console):
    """The soft dark edge round the letters, as the cover blurred and raised
    (sigma in texels, strength), where the page is not opaque."""
    goal = np.minimum(1, rgba[..., 3] / 127.0)
    return min(((np.abs(np.minimum(1, blurred(console, s) * k) - goal).sum(), s, k)
                for s in np.arange(0.6, 2.6, 0.2) for k in np.arange(1.0, 8.1, 0.5)))


def page(name, disc, sheet=None):
    file, lines = PAGES[name]
    rgba = picture(disc, file)
    console, ink, back = cover(rgba)
    h, w = console.shape
    spans = rows_of(console, len(lines))
    cut = [(max(0, a - 4), min(h, b + 4)) for a, b in spans]
    hi = SCALE * 8
    canvas = np.zeros((h * SCALE, w * SCALE))
    for group in dict.fromkeys(g for g, _ in lines):
        members = [i for i, (g, _) in enumerate(lines) if g == group]
        size, _ = fit_size([(lines[i][1], console[slice(*cut[i])]) for i in members], group)
        letters, fine = (Letters(*size[:3], f, group, own=group is FIN) for f in (FINE, hi))
        for i, baseline in zip(members, size[3:]):
            a, b = cut[i]
            pens, off = place(lines[i][1], console[a:b], letters, baseline)
            print(f"{name}: em {size[0]:.3f}x{size[1]:.3f} grow {size[2]:+.3f} off {off:.3f}  {lines[i][1]}", flush=True)
            a0, b0 = max(0, a - 8), min(h, b + 8)
            strip = np.zeros(((b0 - a0) * hi, w * hi), bool)
            for c, pen in pens:
                fine.draw(strip, c, pen, baseline + a - a0)
            part = canvas[a0 * SCALE:b0 * SCALE]
            np.maximum(part, shrunk(strip, hi // SCALE), out=part)
    colour = back + (ink - back) * canvas[..., None]
    if rgba[..., 3].min() == 0:
        _, sigma, strength = glow_of(rgba, console)
        print(f"{name}: glow {sigma:.1f} texels, {strength:.1f}")
        alpha = np.maximum(canvas, np.minimum(1, blurred(canvas, sigma * SCALE) * strength))
        out = Image.fromarray(np.dstack([colour, alpha * 255]).round().astype(np.uint8), "RGBA")
    else:
        out = Image.fromarray(colour.round().astype(np.uint8), "RGB")
        if (back == back[0]).all() and (ink == ink[0]).all():
            out = out.convert("L")
    OUT.mkdir(exist_ok=True)
    out.save(OUT / f"{name}.png", optimize=True)
    if sheet:
        top, bottom = cut[0][0], cut[-1][1]
        show = Image.new("RGB", (w * SCALE, (bottom - top) * SCALE * 2 + 8), (200, 30, 30))
        ground = (70, 90, 70, 255)
        shown = np.dstack([rgba[..., :3], np.minimum(255, rgba[..., 3].astype(int) * 2)]).astype(np.uint8)
        for n, img in enumerate((Image.fromarray(shown, "RGBA").resize((w * SCALE, h * SCALE), Image.BILINEAR),
                                 out.convert("RGBA"))):
            under = Image.new("RGBA", img.size, ground)
            under.alpha_composite(img)
            show.paste(under.convert("RGB").crop((0, top * SCALE, w * SCALE, bottom * SCALE)),
                       (0, n * ((bottom - top) * SCALE + 8)))
        show.save(Path(sheet) / f"{name}.png")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("pages", nargs="*", choices=[[], *PAGES], default=[])
    ap.add_argument("--disc", default=str(ROOT / "disc"))
    ap.add_argument("--sheet")
    args = ap.parse_args()
    with ProcessPoolExecutor(min(8, os.cpu_count() or 1)) as pool:
        for done in [pool.submit(page, name, Path(args.disc), args.sheet) for name in args.pages or PAGES]:
            done.result()
