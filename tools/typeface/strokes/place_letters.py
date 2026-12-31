"""Where each letter of a family's words stands: on the console's own place.

A family's letters are one drawing in every word (family_font.py), but the
console spaced each word by hand: with the font's own spacing the 193
letters of the labels' 25 words were no nearer the console than the fonts
before them, and on these places they are (word_sheet.py's edge error: mean
0.33 texels against 0.43; 2026-12-12).

Each word whose row in pieces.WORDS has pens=FAMILY is drawn whole at the
row's size (set=) and weight (grow=), from where the table centres each
letter and from the font's own spacing; then each letter, alone or with all
after it, moved by eighths of a texel to where the word comes nearest the
console's core, over and over until none moves, on each of seven baselines. A
letter away from the font's own
spacing costs PULL texels of error for each texel: where the console's pixels
do not say, the font's spacing stays. Two letters of a heavy family keep CLEAR
between them. The places go to the words of letters_FAMILY.json, which make_table.py reads, by the word's text (a text
in two sizes, MASTERED, by its size too); the ones there already stay unless
the new ones are nearer by more than KEEP.

    python -I tools/typeface/strokes/place_letters.py labels [--word TEXT ...] [--dry-run]

Run it after a letter's drawing or width changes or a word joins the family,
then remake_words.py FAMILY. Name the words that changed (--word): without it
every word of the family is placed again, and one already judged in the game
can move ("Ability List", "Item List" and "Price" would: their places are of
before the weight counted, and stay). A slanted family's letters lean here as the row
says (set='s third number). "menu" is not a family of family_font.py but the
game text's Rogue Letters Menu (TEXT), for a word on the console in that
typeface with spaces of its own; "message" the same for the message font,
Rogue Letters (the Allies' Power). The insect family's letters keep a
texel between them (CLEAR): its n, o, b and u are drawn to the console's
width, wider than Gemini drew them, and the user saw them touch ("o" and
"i" in Poison, "n" and "o" in Knockback); but for a pair the console
draws touching (PAIR_CLEAR: the a and c of Knockback), whose room the rest
of the word takes. Needs the extracted disc, fontTools, numpy and
skia-pathops.
"""
import argparse
import copy
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
import column_font  # noqa: E402
import family_font  # noqa: E402

import numpy as np  # noqa: E402
from fontTools.pens.basePen import BasePen  # noqa: E402
from fontTools.ttLib import TTFont  # noqa: E402
from PIL import Image, ImageChops, ImageDraw  # noqa: E402

import make_table  # noqa: E402
import pieces  # noqa: E402

PULL = 0.5
KEEP = 0.01  # texels
SPACE = 0.28  # em, a space's width where the font has none
Z = 8  # samples a texel, each way: a letter's step is one
PAD = 6  # texels kept clear round the console's word
# The room two neighbours keep where their outlines come closest, in texels: a
# heavy family's letters, squeezed, would run into one shape ("co", "ch"). The
# members' names keep more: with the dark edge round them they read as stuck
# together at 0.9, and at 2 as too far apart (the user, 2026-12-25).
CLEAR = {"mainmenu": 0.5, "insect": 1.0, "turn": 0.5, "party": 1.5, "hooded": 1.5}
# Pairs that keep another room than their family's: the console's insect sheet
# draws the a and c of Knockback touching, and the room they keep goes to the
# rest of the word (2026-12-20).
PAIR_CLEAR = {"insect": {"ac": 0.0}}
CROWDED = 20.0  # texels of error a texel short of that room costs
# ... and in a family whose room counts for more than the console's place: the
# end of the J's bar ran into the U of Jupis at 20.
CROWDED_BY = {"party": 100.0, "hooded": 100.0}
STEPS = [s for d in (4, 3, 2, 1) for s in (-d, d)]
# A typeface of the game's text whose words' places are kept the same way,
# its letters drawn elsewhere (letters_NAME.json holds "words" alone).
TEXT = {"menu": "RogueLettersMenu-Regular.ttf", "message": "RogueLetters-Regular.ttf"}
BASELINES = [d / 4 for d in range(-3, 4)]


class Flat(BasePen):
    """A glyph's contours as points, its curves in sixteenths."""

    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.contours = []

    def _moveTo(self, p):
        self.contours.append([p])

    def _lineTo(self, p):
        self.contours[-1].append(p)

    def _curveToOne(self, a, b, c):
        p = np.array([self._getCurrentPoint(), a, b, c], float)
        for t in np.linspace(0, 1, 17)[1:]:
            u = 1 - t
            self.contours[-1].append(tuple(np.array([u ** 3, 3 * u * u * t, 3 * u * t * t, t ** 3]) @ p))


def drawn(contours, ex, ey, slant, base, rows):
    """A letter on `rows` rows, its baseline at row `base`, leant `slant`
    texels across for each up, its pen PAD texels from the left: True where a
    sample is inside."""
    right = max(x * ex + slant * y * ey for c in contours for x, y in c)
    out = Image.new("1", ((int(right) + 2 * PAD) * Z, rows * Z))
    for c in contours:
        one = Image.new("1", out.size)
        ImageDraw.Draw(one).polygon([((x * ex + slant * y * ey + PAD) * Z - 0.5, (base - y * ey) * Z - 0.5) for x, y in c], fill=1)
        out = ImageChops.logical_xor(out, one)
    return np.asarray(out)


def grown(image, across, down):
    """The letter with its strokes' growth, `across` and `down` samples a side
    (negative: thinner), as the game draws it."""
    for samples, axis in ((across, 1), (down, 0)):
        side = image if samples > 0 else ~image
        wide = side.copy()
        for step in range(1, abs(samples) + 1):
            wide |= np.roll(side, step, axis) | np.roll(side, -step, axis)
        image = wide if samples > 0 else ~wide
    return image


def place(word, font_path, old=None):
    """(the letters' pens from the first's, their error, the error of the
    pens `old`) of the word; errors over the core's boundary texels."""
    font = TTFont(str(font_path))
    glyphs, names, upm = font.getGlyphSet(), font.getBestCmap(), font["head"].unitsPerEm
    em_x, em_y, slant = word.held
    ex, ey = em_x / upm, em_y / upm
    contours, own, pen = [], [], 0.0
    for c in word.text:
        if c != " ":
            flat = Flat(glyphs)
            glyphs[word.alternates.get(c) or names[ord(c)]].draw(flat)
            contours.append(flat.contours)
            own.append(pen)
        # (Rogue Letters Menu has no space: the game's text opens its own.)
        pen += (font["hmtx"][names[ord(c)]][0] if ord(c) in names else SPACE * upm) * ex
    own = np.array(own)
    # Where the table centres them without places (make_table.py's set=).
    bare = copy.copy(word)
    bare.pens = ""
    fit = make_table.word_table(bare, font_path, None)
    start = np.array([p for _, p, _ in fit["glyphs"]])
    left = min(p + min(x * ex + slant * y * ey for c in g for x, y in c) for p, g in zip(start, contours))
    right = max(p + max(x * ex + slant * y * ey for c in g for x, y in c) for p, g in zip(start, contours))
    ink = word.glyph.ink
    start += PAD + (ink[0] + ink[2] + 1) / 2 + fit["shift"] - (left + right) / 2
    core = np.pad(np.asarray(word.glyph.cell, float) / 255, PAD)
    rows, cols = core.shape
    fill = np.pad(core >= 0.5, 1)
    inner = fill[1:-1, 1:-1] & fill[:-2, 1:-1] & fill[2:, 1:-1] & fill[1:-1, :-2] & fill[1:-1, 2:]
    boundary = max(1, (fill[1:-1, 1:-1] & ~inner).sum())

    def sides(image):
        """The first inked sample of each row and the one after its last."""
        ink = image.any(1)
        return np.where(ink, image.argmax(1), np.inf), np.where(ink, image.shape[1] - image[:, ::-1].argmax(1), -np.inf)

    def error(images, at):
        """|coverage - core| over the word, in texels, and what the pull and
        too little room between two letters cost."""
        if min(at) < 0 or max(at) >= (cols + 2 * PAD) * Z:
            return np.inf  # a letter tried off the picture (NUEVA PARTIDA's)
        whole = np.zeros((rows * Z, (cols + 2 * PAD) * Z), bool)
        for image, x in zip(images, at):
            x = int(x)
            whole[:, x:x + image.shape[1]] |= image[:, :max(0, whole.shape[1] - x)]
        cover = whole[:, PAD * Z:(PAD + cols) * Z].reshape(rows, Z, cols, Z).mean((1, 3))
        cost = np.abs(cover - core).sum() + PULL * np.abs(np.diff(at) / Z - np.diff(own)).sum()
        if clear:
            for n in range(1, len(at)):
                room = (at[n] + edges[n][0] - at[n - 1] - edges[n - 1][1]).min() / Z
                cost += crowded * max(0.0, need[n] - room)
        return cost

    # The table's growth is in eighths of a texel times the pen's width; a
    # sample is an eighth.
    growth = [round(fit["grow"] * fit[pen]) for pen in ("pen_x", "pen_y")]
    # In samples: a letter's image starts PAD texels left of its pen, and the
    # word's array PAD texels left of the core's.
    first = np.round(start * Z)
    # From the font's own spacing too, brought to the console word's width:
    # where the console's letters touch, the table's centres can put two of
    # ours on one place, which no single move gets out of ("Passer:",
    # 2026-12-27).
    across = [[x * ex + slant * y * ey for c in g for x, y in c] for g in contours]
    over = [(max(xs), min(xs)) for xs in across]
    wide = (ink[2] + 1 - ink[0] - over[-1][0] + over[0][1]) / max(1e-6, own[-1]) if len(own) > 1 else 1.0
    spaced = np.round((PAD + ink[0] - over[0][1] + own * wide) * Z)
    best = kept = None
    clear = CLEAR.get(word.pens, 0.0)
    crowded = CROWDED_BY.get(word.pens, CROWDED)
    chars = [c for c in word.text if c != " "]
    pairs = PAIR_CLEAR.get(word.pens, {})
    need = [clear] + [pairs.get(chars[n - 1] + chars[n], clear) for n in range(1, len(chars))]
    for d in BASELINES:
        images = [grown(drawn(g, ex, ey, slant, PAD + fit["baseline"] + d, rows), *growth) for g in contours]
        edges = [sides(image) for image in images]
        near = None
        for begin in (first, spaced):
            at, now, moved = begin.copy(), error(images, begin), True
            while moved:
                moved = False
                for k in range(len(at)):
                    for step in STEPS:
                        for end in (k + 1, len(at)):
                            trial = at.copy()
                            trial[k:end] += step
                            e = error(images, trial)
                            if e < now - 1e-6:
                                at, now, moved = trial, e, True
            near = min(near or (now, at), (now, at), key=lambda b: b[0])
        best = min(best or near, near, key=lambda b: b[0])
        if old:
            # The old ones anywhere near: the word's place is the table's.
            there = np.round(np.array(old) * Z) + near[1][0]
            e = min(error(images, there + step) for step in range(-Z, Z + 1))
            kept = min(kept or e, e)
    return [round(float(v), 3) for v in (best[1] - best[1][0]) / Z], best[0] / boundary, kept and kept / boundary


def drop_stale(words, keys, texts):
    """Without the rows of these texts under a key no row of pieces.WORDS has
    now: a text that had two sizes and has one leaves its sized keys, which
    make_table.py reads before the text's own, and the other way round."""
    def of(key):
        text, _, size = key.rpartition(" ")
        return text if key not in keys and size.replace(".", "", 1).isdigit() else key
    for key in [k for k in words if k not in keys and of(k) in texts]:
        print(f"{key:20s} dropped: no word of the family has this size", flush=True)
        del words[key]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("family", choices=sorted([*family_font.FAMILIES, *TEXT]))
    ap.add_argument("--word", action="append", default=[], help="only this word (repeat for more)")
    ap.add_argument("--dry-run", action="store_true", help="write nothing")
    a = ap.parse_args()
    font = column_font.OUT.with_name(TEXT.get(a.family) or f"{family_font.FAMILIES[a.family][2]}.otf")
    file = HERE / f"letters_{a.family}.json"
    words = json.loads(file.read_text(encoding="utf-8"))["words"]
    mine = [w for w in pieces.load_words(family_font.ROOT / "disc") if w.pens == a.family]
    missing = set(a.word) - {w.text for w in mine}
    if missing:
        raise SystemExit(f"no word of the family in pieces.WORDS: {', '.join(sorted(missing))}")
    # A letter nobody drew is the base font's, thinner and lower than the
    # family's: Rose Nebula had its N so until it was seen (2026-12-13).
    drawn_letters = json.loads(file.read_text(encoding="utf-8")).get("letters")
    for w in mine:
        if undrawn := sorted({c for c in w.text if c != " " and drawn_letters and c not in drawn_letters}):
            print(f"{w.text:20s} the family has no drawing of {' '.join(undrawn)}: the base font's is used", flush=True)
    sizes = {}
    for w in mine:
        sizes.setdefault(w.text, set()).add(tuple(w.held[:2]))
    keys = [pieces.sized_key(w) if len(sizes[w.text]) > 1 else w.text for w in mine]
    for key, w in zip(keys, mine):
        if a.word and w.text not in a.word:
            continue
        row = words.get(key, {})
        # (At another size, or of other letters, the old places say nothing.)
        old = row.get("pens") if row.get("em") == list(w.held[:2]) else None
        pens, error, before = place(w, font, old)
        if before is not None and before <= error + KEEP:
            print(f"{w.text:20s} error {before:.3f}: its places stay (new ones {error:.3f})", flush=True)
            continue
        print(f"{w.text:20s} error {error:.3f}" + ("" if before is None else f", was {before:.3f}"), flush=True)
        words[key] = {"word": w.text.replace(" ", ""), "em": list(w.held[:2]), "pens": pens}
    drop_stale(words, set(keys), {w.text for w in mine if not a.word or w.text in a.word})
    if not a.dry_run:
        family_font.write_words(file, words)


if __name__ == "__main__":
    main()
