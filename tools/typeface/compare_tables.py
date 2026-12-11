"""Two typeface tables compared word by word, for a table remade after a
word was added or taken (make_table.py numbers kWords anew, so a plain diff
shows every block after it as changed). A word is known by its text, its
picture and, for a text that a picture holds twice (Hooded Man, Lv), the
order it comes in; a kWords row by its palette, texel hash and box. Prints
the words only in one table, the words whose block or row changed, and
whether everything else (the fonts, the pieces) is the same.

    python -I tools/typeface/compare_tables.py OLD.inc NEW.inc"""
import re
import sys
from collections import Counter
from pathlib import Path

BLOCK = re.compile(r"// word ('(?:[^'\\]|\\.)*'|\"(?:[^\"\\]|\\.)*\") \(([^)]*), error [\d.]+\)\n"
                   r"constexpr WordGlyph kWord\d+Glyphs\[\] = (\{.*?\});\n"
                   r"constexpr TypefaceFont kWord\d+Font(\{.*?\});\n")
ROW = re.compile(r"^    \{(0x[0-9A-F]+ull, 0x[0-9A-F]+ull, \d+, \d+, \d+, \d+), (.*?)&kWord\d+Font, "
                 r"kWord\d+Glyphs, std::size\(kWord\d+Glyphs\)(.*)$", re.M)


def read(path):
    s = Path(path).read_text(encoding="utf-8").replace("\r", "")
    blocks, seen = {}, Counter()
    for text, picture, glyphs, font in BLOCK.findall(s):
        seen[(text, picture)] += 1
        blocks[(text, picture, seen[(text, picture)])] = (glyphs, font)
    rows = {key: (fit + tail) for key, fit, tail in ROW.findall(s)}
    rest = BLOCK.sub("", s)
    rest = ROW.sub("", rest)
    rest = "\n".join(ln for i, ln in enumerate(rest.split("\n")) if i != 1)  # the arguments' line
    rest = re.sub(r"\n{2,}", "\n", rest)
    return blocks, rows, rest


def name(key):
    text, picture, k = key
    return f"{text} ({picture}{', ' + str(k) if k > 1 else ''})"


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    # The words hold characters a Windows console's code page has not (∞).
    sys.stdout.reconfigure(errors="backslashreplace")
    (ab, ar, arest), (bb, br, brest) = read(sys.argv[1]), read(sys.argv[2])
    only_a = sorted(set(ab) - set(bb))
    only_b = sorted(set(bb) - set(ab))
    changed = sorted(k for k in set(ab) & set(bb) if ab[k] != bb[k])
    rows_changed = sorted(k for k in set(ar) & set(br) if ar[k] != br[k])
    print(f"words: {len(ab)} and {len(bb)}; only in the first {len(only_a)}, only in the second {len(only_b)}, "
          f"block changed {len(changed)}")
    for k in only_a:
        print("   only in the first:", name(k))
    for k in only_b:
        print("   only in the second:", name(k))
    for k in changed:
        print("   changed:", name(k))
    print(f"kWords rows: {len(ar)} and {len(br)}; boxes only in one {len(set(ar) ^ set(br))}, "
          f"rows changed {len(rows_changed)}")
    for k in rows_changed:
        print("   row changed:", k)
    print("the rest (fonts, pieces) the same:", arest == brest)
    return 0 if not (only_a or only_b or changed or rows_changed or set(ar) ^ set(br)) and arest == brest else 1


if __name__ == "__main__":
    sys.exit(main())
