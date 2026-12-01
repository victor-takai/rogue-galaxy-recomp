"""Letters cut out of the menus' picture words (pieces.WORDS), a game font of
their own: the title screen's capitals (NEW GAME, CONTINUE, OPTIONS,
INSECTRON), drawn as pen strokes, and the Factory's title, a typeface's
letters moved toward them (adapt_font.py). Their letters are
another design than any font page's, and each word is a picture: the
letters are its core's (pieces.load_words) runs of inked columns, one a
letter (pieces.letter_runs: the cores of these words never touch).

A letter met in several words (the title's N four times) is taken where it
is nearest the others: the console drew each at its own fraction of a
pixel, so they differ by a column's softness.
"""
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
import pages  # noqa: E402
import pieces  # noqa: E402

CORE = 64  # a core texel at this alpha or more is ink (pieces.load_words' ink box)


@dataclass(frozen=True)
class Source:
    picture: str  # pieces.Word.picture: "entry#tim"
    words: tuple  # the words its letters come from, in pieces.WORDS
    cell: tuple  # (cw, ch): the cell the letters are put in, the words' height
    ref: str  # the letter the fit takes the height from (fit.Target's ref)


SOURCES = {
    "title": Source("rogue_title_b_EN.img#0", ("NEW GAME", "CONTINUE", "OPTIONS", "INSECTRON"), (20, 15), "E"),
    "factory": Source("fac_menu_EN.img#5", ("Factory",), (20, 19), "F"),
}


def words_of(font, disc=ROOT / "disc"):
    """The words a source's letters come from (pieces.Word), in its order."""
    src = SOURCES[font]
    found = {w.text: w for w in pieces.load_words(disc) if w.picture == src.picture and w.text in src.words}
    missing = [t for t in src.words if t not in found]
    if missing:
        raise SystemExit(f"{font}: no word {', '.join(map(repr, missing))} of {src.picture} in pieces.WORDS")
    return [found[t] for t in src.words]


def cut(word, x0, x1, cell):
    """A letter's columns of a word's core in a cell of its own, its ink
    centred across (whole columns), the word's rows kept."""
    cw, ch = cell
    core = np.asarray(word.glyph.cell, dtype=np.uint8)
    if core.shape[0] != ch:
        raise SystemExit(f"{word.text!r}: {core.shape[0]} rows, the cell {ch}")
    # One clear column each side, so a soft edge texel next to the run comes too.
    a0, a1 = max(0, x0 - 1), min(core.shape[1] - 1, x1 + 1)
    part = core[:, a0:a1 + 1]
    left = (cw - (x1 - x0 + 1)) // 2 - (x0 - a0)
    if left < 0 or left + part.shape[1] > cw:
        raise SystemExit(f"{word.text!r}: a letter {part.shape[1]} columns wide, the cell {cw}")
    out = np.zeros((ch, cw), dtype=np.uint8)
    out[:, left:left + part.shape[1]] = part
    return out


def ink_box(a):
    on = a >= CORE
    if not on.any():
        return None
    ys, xs = np.nonzero(on)
    return int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max())


def nearest(cells):
    """The one of a letter's cells nearest the others: the least summed
    difference, each pair at its best whole-column shift (-1, 0, 1)."""
    if len(cells) == 1:
        return 0
    f = [c.astype(np.int32) for c in cells]

    def diff(a, b):
        return min(np.abs(a - np.roll(b, s, axis=1)).sum() for s in (-1, 0, 1))
    return min(range(len(f)), key=lambda i: sum(diff(f[i], f[j]) for j in range(len(f)) if j != i))


def load(font, disc=ROOT / "disc"):
    """[pages.Glyph]: each letter of a source once, in a cell of its own (its
    code the character's, its width its ink's), the instance nearest the
    others."""
    src = SOURCES[font]
    found = {}
    for w in words_of(font, disc):
        for c, x0, x1 in pieces.letter_runs(w, CORE):
            found.setdefault(c, []).append(cut(w, x0, x1, src.cell))
    glyphs = []
    for c in sorted(found):
        a = found[c][nearest(found[c])]
        ink = ink_box(a)
        glyphs.append(pages.Glyph(ord(c), c, ink[2] - ink[0] + 1, Image.fromarray(a, "L"), ink))
    return glyphs


def placed(font, disc=ROOT / "disc"):
    """Per word of a source: (word, [(char, ink centre across)]), the centre
    of each letter's core in the word's box, where a specimen puts ours."""
    return [(w, [(c, (x0 + x1 + 1) / 2) for c, x0, x1 in pieces.letter_runs(w, CORE)])
            for w in words_of(font, disc)]


def spacing(font, disc=ROOT / "disc"):
    """The console's mean gap between two letters' cores of a source's
    words, and across a space (None without spaces), in cell pixels: the
    font's letters get half the gap each side, a space the rest
    (build_font.py), so a word's fit lays them out about as the console's."""
    gaps, spaces = [], []
    for w in words_of(font, disc):
        runs = pieces.letter_runs(w, CORE)
        # The letters a space comes before (their index among the letters).
        after_space, n = set(), 0
        for ch in w.text:
            if ch == " ":
                after_space.add(n)
            else:
                n += 1
        for i in range(1, len(runs)):
            (spaces if i in after_space else gaps).append(runs[i][1] - runs[i - 1][2] - 1)
    return float(np.mean(gaps)), (float(np.mean(spaces)) if spaces else None)
