"""The table's words again, without the fonts: every word of pieces.WORDS
whose face is named (the words_ fonts of make_table.py, without the prefix:
heroscn, column, shop...), or every word with --all, fitted again with the
face file the table's second line names, its block and its kWords row put
in place of the old ones. The rest of the table is kept as it is, so a
change to one family's typeface is a table in a minute instead of the
twelve minutes of make_table.py. Run it after changing a face's file;
anything else (a font row's typeface, a word added to or taken from
pieces.WORDS, another argument) needs make_table.py. So does a face file
that font rows or other faces draw with too (RogueLetters-Regular.ttf,
RogueLettersMenu-Regular.ttf, Big Digits, the two TeX Gyre Heros): its glyph numbers
move under them as well. This refuses such a face, unless --force says the
file did not change (only the words' rows in pieces.WORDS did).

    python -I tools/typeface/remake_words.py FACE [FACE ...] [--all]
        [--table src/typeface_table.inc] [--out FILE] [--jobs 8] [--force]

Prints the words whose block or row changed. Needs the extracted disc."""
import argparse
import re
import sys
import time
from collections import Counter
from multiprocessing import Pool
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("faces", nargs="*", help="the faces whose words are fitted again (words_FACE= in the table)")
    ap.add_argument("--all", action="store_true", help="every word")
    ap.add_argument("--table", default="src/typeface_table.inc")
    ap.add_argument("--out", help="where to write (default: the table itself)")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--force", action="store_true",
                    help="a face whose file other arguments also draw with: that file did not change")
    a = ap.parse_args()
    if not a.faces and not a.all:
        ap.error("name the faces, or --all")
    # The words hold characters a Windows console's code page has not (∞).
    sys.stdout.reconfigure(errors="backslashreplace")
    root = HERE.parents[1]  # this file's checkout: its pieces.WORDS go with its disc and fonts
    table = root / a.table
    inc = table.read_text(encoding="utf-8")
    lines = inc.split("\n")
    made = lines[1][3:].split() if lines[1].startswith("// ") else []
    faces = {k[len("words_"):]: v.split("+")[0] for k, v in (x.split("=", 1) for x in made)
             if k.startswith("words_")}
    unknown = [f for f in a.faces if f not in faces]
    if unknown:
        raise SystemExit(f"not a face of the table: {', '.join(unknown)} (the table has {', '.join(sorted(faces))})")
    # A file a font row or another face also draws with: changed, its glyph
    # numbers move under those rows too, which only make_table.py redoes.
    remade = set(faces) if a.all else set(a.faces)
    shared = sorted({f"{k}={v}" for k, v in (x.split("=", 1) for x in made)
                     if (k[len("words_"):] not in remade if k.startswith("words_") else True)
                     and v.split("+")[0] in {faces[f] for f in remade}})
    if shared and not a.force:
        raise SystemExit("these arguments draw with the same file: " + ", ".join(shared) + "; if the file changed, "
                         "run make_table.py (--force: the file did not change, only these words' rows)")

    import pieces
    words = pieces.load_words(root / "disc")
    blocks = {int(n): i for i, ln in enumerate(lines)
              for n in re.findall(r"^constexpr WordGlyph kWord(\d+)Glyphs\[\] = ", ln)}
    rows = {int(n): i for i, ln in enumerate(lines)
            for n in re.findall(r"^    \{0x[0-9A-F]+ull, 0x[0-9A-F]+ull, .*&kWord(\d+)Font, kWord\d+Glyphs, ", ln)}
    if len(blocks) != len(words) or len(rows) != len(words):
        raise SystemExit(f"the table has {len(blocks)} word blocks and {len(rows)} rows, pieces.WORDS {len(words)} "
                         f"words: a word was added or taken (run make_table.py), or disc/EU is missing")
    for n, w in enumerate(words):
        # (By its picture too: Lv, MASTERED and Hooded Man are in two.)
        if not lines[blocks[n] - 1].startswith(f"// word {w.text!r} ({w.picture}, "):
            raise SystemExit(f"kWord{n} is not {w.text!r} of {w.picture} in the table: pieces.WORDS changed order; "
                             f"run make_table.py")
    chosen = [n for n, w in enumerate(words) if a.all or (w.face or w.type) in a.faces]
    if not chosen:
        raise SystemExit("no word has these faces")

    from check_table import refit_one
    t0 = time.time()
    with Pool(min(a.jobs, len(chosen))) as pool:
        done = pool.map(refit_one, [(str(root), n, faces) for n in chosen])
    changed = []
    for n, text, block, row, info in done:
        if block is None:
            raise SystemExit(f"kWord{n} {text!r}: {info}")
        b = blocks[n]
        old = lines[b - 1:b + 2] + [lines[rows[n]]]
        lines[b - 1:b + 2] = block[1:]
        lines[rows[n]] = row
        if old != block[1:] + [row]:
            changed.append(f"kWord{n} {text!r}")
    out = root / (a.out or a.table)
    out.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    by_face = Counter(words[n].face or words[n].type for n in chosen)
    print(f"{len(chosen)} words fitted again ({', '.join(f'{f} {c}' for f, c in sorted(by_face.items()))}) in "
          f"{time.time() - t0:.0f} s; {len(changed)} changed; written to {out}")
    for c in changed:
        print("  ", c)


if __name__ == "__main__":
    main()
