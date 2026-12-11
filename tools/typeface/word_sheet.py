"""The offline sheet: each word's console core, the word as the table draws
it now (before) and, with --after, as another face file would draw it
(after), at 1x enlarged with hard pixels, with each letter's edge error and
ink. No game run: it judges the letters alone (the rings, edges, shadows,
backgrounds, bold draws and the system font are drawn only by the game).

    python -I tools/typeface/word_sheet.py (FACE ... | --word TEXT ... | --all)
        [--after FACE=FONT_FILE ...] [--out build/typeface/sheet] [--zoom 6]
        [--per-page 12] [--jobs 8]

FACE: the words of a face of the table (its words_ fonts without the
prefix: heroscolumn, shop...). Writes OUT_NN.png and OUT.tsv (a row per
letter: word, picture, letter, its columns, edge error and ink before and
after) and prints each word's worst letter.

The edge error of a letter: |our coverage - the console's core| summed over
the letter's columns and one more on each side, divided by the console
core's boundary texels in its columns: a mean distance between the two
edges in texels, whatever the word's size (good drawings' letters: median
0.30, p90 0.41). The ink: our coverage over the console core's, in the same
columns (the letter's and one more on each side, for both). The core is
the console's texels at half coverage or more
(pieces.Word.glyph). A letter's columns are those of our letter in the
table's fit (make_table's letter_spans), the same for before and after:
where letters touch, the columns of two neighbours overlap (the console's
own column runs would make one letter of them).

Before is the table's fit done again (word_table with the face files the
table's second line names; check_table.py --refit says it is the table's),
the image its fit error was taken on: for a place= word (Lv, High, Off,
Slot 1/2, -, Story) the sizes it holds are not in it. Red: the console's
core missed; blue: our ink where the console has none.

The sheet holds the console's pixels: never to git; to GitHub only on the
user's yes. Needs the extracted disc."""
import argparse
import os
import sys
import time
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

GOOD = 0.40  # the review's first proposal for the gate: the good drawings' p90
_words = None


def fitted(job):
    """One word fitted with the before faces and, if its face is changed,
    the after ones: (n, text, picture, face, core, spans, touching,
    [(label, view, error)]), or (n, text, why) when it cannot be."""
    global _words
    root, n, before, after = job
    os.chdir(root)  # word_table keeps alternates copies under build/typeface
    import make_table
    import pieces
    if _words is None:
        _words = pieces.load_words(Path(root) / "disc")
    word = _words[n]
    own = word.face or word.type
    if own not in before:
        return n, word.text, f"its face {own!r} is not among the table's words_ fonts"
    out, spans = [], None
    for label, faces in (("antes", before), ("depois", after)):
        if faces is None or (label == "depois" and faces.get(own) == before.get(own)):
            continue
        try:
            w = make_table.word_table(word, Path(root) / faces[own], None)
        except (SystemExit, Exception) as e:
            # (A SystemExit would end the pool's worker, and pool.map would
            # wait for its task forever.)
            return n, word.text, f"{label}: it cannot be fitted with {faces[own]}: {e}"
        out.append((label, np.asarray(w["view"], float) / 255, w["error"]))
        spans = spans or [(c, a, b) for c, a, b in w["letters"] if a is not None]
    touching = any(b0 > a1 for (_, _, b0), (_, a1, _) in zip(spans, spans[1:]))
    return n, word.text, word.picture, own, np.asarray(word.glyph.cell, float) / 255, spans, touching, out


def measure(cov, core, runs):
    """[(letter, x0, x1, edge error, ink)] of our coverage against the core."""
    fill = core >= 0.5
    p = np.pad(fill, 1)
    inner = p[1:-1, 1:-1] & p[:-2, 1:-1] & p[2:, 1:-1] & p[1:-1, :-2] & p[1:-1, 2:]
    edge = fill & ~inner
    out = []
    for c, a, b in runs:
        a0, b0 = max(0, a - 1), min(fill.shape[1], b + 1)
        err = np.abs(cov[:, a0:b0] - fill[:, a0:b0]).sum() / max(1, edge[:, a:b].sum())
        ink = cov[:, a0:b0].sum() / max(1, fill[:, a0:b0].sum())
        out.append((c, a, b, err, ink))
    return out


def picture(cov, core, z, colour):
    m = np.kron(cov, np.ones((z, z)))
    rgb = np.stack([m * 255] * 3, -1)
    if colour:
        f = np.kron(core >= 0.5, np.ones((z, z))) > 0
        rgb[f & (m < 0.5)] = (200, 40, 40)
        rgb[~f & (m >= 0.5)] = (60, 120, 230)
    return Image.fromarray(rgb.astype(np.uint8), "RGB")


def font(size):
    for name in ("C:/Windows/Fonts/segoeui.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("faces", nargs="*", help="the faces whose words go in the sheet")
    ap.add_argument("--word", action="append", default=[], help="a word's text (repeat for more)")
    ap.add_argument("--all", action="store_true", help="every word")
    ap.add_argument("--after", action="append", default=[], help="FACE=FONT_FILE, a face drawn with another file")
    ap.add_argument("--table", default="src/typeface_table.inc")
    ap.add_argument("--out", default="build/typeface/sheet")
    ap.add_argument("--zoom", type=int, default=6)
    ap.add_argument("--per-page", type=int, default=12)
    ap.add_argument("--jobs", type=int, default=8)
    a = ap.parse_args()
    # The words hold characters a Windows console's code page has not (∞).
    sys.stdout.reconfigure(errors="backslashreplace")
    if not (a.faces or a.word or a.all):
        ap.error("name the faces, --word, or --all")
    root = HERE.parents[1]  # this file's checkout: its pieces.WORDS go with its disc and fonts
    lines = (root / a.table).read_text(encoding="utf-8").split("\n")
    made = lines[1][3:].split() if lines[1].startswith("// ") else []
    before = {k[len("words_"):]: v.split("+")[0] for k, v in (x.split("=", 1) for x in made)
              if k.startswith("words_")}
    after = None
    if a.after:
        after = dict(before)
        for spec in a.after:
            face, path = spec.split("=", 1)
            if face not in before:
                raise SystemExit(f"--after {spec}: {face!r} is not a face of the table")
            if not (root / path).is_file():
                raise SystemExit(f"--after {spec}: no such file under {root}")
            after[face] = path
    unknown = [f for f in a.faces if f not in before]
    if unknown:
        raise SystemExit(f"not a face of the table: {', '.join(unknown)} (the table has {', '.join(sorted(before))})")

    import pieces
    words = pieces.load_words(root / "disc")
    chosen = [n for n, w in enumerate(words)
              if a.all or (w.face or w.type) in a.faces or w.text in a.word]
    missing = set(a.word) - {words[n].text for n in chosen}
    if missing:
        raise SystemExit(f"no such word in pieces.WORDS: {', '.join(sorted(missing))}")
    t0 = time.time()
    with Pool(max(1, min(a.jobs, len(chosen)))) as pool:
        done = pool.map(fitted, [(str(root), n, before, after) for n in chosen])
    print(f"{len(done)} words fitted in {time.time() - t0:.0f} s")

    z, big, small = a.zoom, font(18), font(15)
    out = root / a.out
    out.parent.mkdir(parents=True, exist_ok=True)
    tsv = ["n\tpalavra\tfigura\tface\tletra\tx0\tx1\tborda antes\ttinta antes\tborda depois\ttinta depois"]
    blocks = []
    failed = [r for r in done if len(r) == 3]
    for n, text, why in failed:
        print(f"{text!r:28s} {why}")
    for n, text, pic, face, core, runs, touching, fits in (r for r in done if len(r) > 3):
        per = {label: (cov, err, measure(cov, core, runs)) for label, cov, err in fits}
        for i, (c, x0, x1) in enumerate(runs):
            row = [str(n), text, pic, face, c, str(x0), str(x1)]
            for label in ("antes", "depois"):
                if label in per:
                    _, _, m = per[label]
                    row += [f"{m[i][3]:.3f}", f"{m[i][4]:.3f}"]
                else:
                    row += ["", ""]
            tsv.append("\t".join(row))
        worst = {label: max(m, key=lambda v: v[3]) for label, (_, _, m) in per.items()}
        print(f"{text!r:28s} {face:14s} " + "  ".join(
            f"{label}: pior {w[0]} {w[3]:.2f}" for label, w in worst.items()) + ("  (letras encostadas)" if touching else ""))
        # The block: a title, then console | before | after, each with its letters' numbers under it.
        h, w = core.shape
        cols = [("console", core, None, None)] + [(label, cov, err, m) for label, (cov, err, m) in per.items()]
        probe = ImageDraw.Draw(Image.new("RGB", (1, 1)))
        numbers = [sum(probe.textlength(f"{c} {e:.2f}", font=small) + 10 for c, _, _, e, _ in m)
                   for _, _, _, m in cols if m is not None]
        cell_w = int(max([w * z, 260] + numbers))
        bh = 34 + h * z + 8 + 22 * 2
        img = Image.new("RGB", (16 + len(cols) * (cell_w + 16), bh), (24, 24, 28))
        d = ImageDraw.Draw(img)
        d.text((10, 6), f"{n}. {text}   ({pic}, {face})" + ("   letras encostadas: colunas que se sobrepõem" if touching else ""),
               fill=(235, 235, 235), font=big)
        for i, (label, cov, err, m) in enumerate(cols):
            x = 16 + i * (cell_w + 16)
            img.paste(picture(cov, core, z, label != "console"), (x, 34))
            y = 34 + h * z + 6
            if m is None:
                d.text((x, y), "console (miolo)", fill=(200, 200, 200), font=small)
                continue
            d.text((x, y), f"{label}: erro do encaixe {err:.2f}", fill=(200, 200, 200), font=small)
            tx = x
            for c, x0, x1, e, ink in m:
                s = f"{c} {e:.2f}"
                d.text((tx, y + 20), s, fill=(240, 110, 110) if e > GOOD else (170, 220, 170), font=small)
                tx += d.textlength(s, font=small) + 10
        blocks.append(img)
    pages = [blocks[i:i + a.per_page] for i in range(0, len(blocks), a.per_page)]
    for k, page in enumerate(pages, 1):
        W = max(b.width for b in page)
        sheet = Image.new("RGB", (W, sum(b.height + 6 for b in page)), (40, 40, 46))
        y = 0
        for b in page:
            sheet.paste(b, (0, y))
            y += b.height + 6
        sheet.save(f"{out}_{k:02d}.png")
    Path(f"{out}.tsv").write_text("\n".join(tsv) + "\n", encoding="utf-8")
    print(f"{len(pages)} pages: {out}_01.png ...; the letters in {out}.tsv "
          f"(red: edge error over {GOOD} texel)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
