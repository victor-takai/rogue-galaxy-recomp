"""Checks src/typeface_table.inc and src/typeface_table_system.inc after a
change to them (make_table.py, system_words.py, an edit by hand), without the
game. Nothing is written; the exit status is 1 when a check fails.

    python -I tools/typeface/check_table.py [--table FILE] [--system FILE] [--refit]

--table and --system check a table written elsewhere (make_table.py's or
system_words.py's --out) before it goes into src/.

(a) Glyph numbers. A rebuilt font moves its glyph numbers, and the table
    names glyphs by number:
    - each font row's glyph against the glyph name in its comment;
    - each word's glyphs, through the file its kWordNFont names (the
      character the cmap gives that glyph, or the glyph name before a dot),
      against the word's own letters, spaces left out;
    - each kWords row points at its own kWordN, with that word's text.
(c) The system table. The game uses a row of kSystemWords only when its
    kWordN has the row's text, and then draws that word with the system's
    Arial Black instead of the table's fit (on Windows): a word number that
    moved takes a word's Arial Black away, or gives it to another word (the
    Factory's menu and Sold-out, #128). Each row's kWordN against the row's
    comment and against the picture system_words.py lists for that text;
    every (picture, text) of system_words.py once, and no other row.
(d) No word twice: the game draws the first kWords row whose palette, box and
    hash match (lookupWord), so a second row with the same palette, hash and
    box is never reached.
(e) The command: the fonts make_table.py was given, which it writes on the
    table's second line, are README.md's command, in its order (the order
    shows only in that line), and every file named is in the checkout.
(b) With --refit: every word fitted again offline (make_table.word_table,
    with the face file the table names on its second line) and written as
    make_table.py writes it (word_block, word_row): its block and its kWords
    row must be in the table as they are. Needs the extracted disc.
"""
import argparse
import os
import re
import sys
import time
from collections import Counter
from pathlib import Path

from fontTools.ttLib import TTFont

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

FONT_BLOCK = re.compile(r"// (\w+): (\S+) \(\d+ glyphs[^\n]*\nconstexpr TypefaceGlyph k\w+Glyphs\[\] = \{\n(.*?)\n\};", re.S)
FONT_ROW = re.compile(r"\s*\{(.*?), (\d+), .*\}, // (\S+), ")
WORD_BLOCK = re.compile(
    r"// word ('(?:[^'\\]|\\.)*'|\"(?:[^\"\\]|\\.)*\") \(([^)]*), error ([\d.]+)\)\n"
    r"constexpr WordGlyph kWord(\d+)Glyphs\[\] = \{(.*?)\};\n"
    r"constexpr TypefaceFont kWord\d+Font\{\"((?:[^\"\\]|\\.)*)\", \d+, \d+, \"([^\"]+)\"")
WORD_ROW = re.compile(r"^\s*\{0x([0-9A-F]+)ull, 0x([0-9A-F]+)ull, (\d+), (\d+), (\d+), (\d+), [^&]*"
                      r"&kWord(\d+)Font, kWord(\d+)Glyphs, std::size\(kWord(\d+)Glyphs\)[^}]*\}, // (.*)$", re.M)
SYSTEM_ROW = re.compile(r"\{&kWord(\d+)Font, &kSystemWord(\d+)Font, kSystemWord(\d+)Glyphs.*?\}, // (.*)")
SYSTEM_BLOCK = re.compile(r"// word ('(?:[^'\\]|\\.)*'|\"(?:[^\"\\]|\\.)*\") \(([^)]*), error [\d.]+\)\n"
                          r"constexpr WordGlyph kSystemWord(\d+)Glyphs")


_words = None


def refit_one(job):
    """(b), one word: fitted again as make_table.py does (word_table with its
    face's file), and written as make_table.py writes it."""
    global _words
    root, n, faces = job
    # word_table keeps alternates copies under build/typeface, from the checkout
    os.chdir(root)
    import make_table
    import pieces
    if _words is None:
        _words = pieces.load_words(Path(root) / "disc")
    if n >= len(_words):
        return n, "?", None, None, f"the table has kWord{n}, pieces.WORDS {len(_words)} words"
    word = _words[n]
    own = word.face or word.type
    if own not in faces:
        return n, word.text, None, None, f"its face {own!r} is not among the table's words_ fonts"
    t = time.time()
    try:
        w = make_table.word_table(word, Path(root) / faces[own], None)
    except (SystemExit, Exception) as e:
        # (A SystemExit would end the pool's worker, and pool.map would wait
        # for its task forever.)
        return n, word.text, None, None, f"it cannot be fitted: {e}"
    return n, word.text, make_table.word_block(n, w), make_table.word_row(n, w), time.time() - t


def c_string(s: str) -> str:
    """A C string literal's body as text (the table writes \\" and \\\\ only)."""
    return re.sub(r"\\(.)", r"\1", s)


class Fonts:
    def __init__(self, root: Path):
        self.files = {p.name: p for p in (root / "thirdparty/fonts").rglob("*") if p.suffix.lower() in (".ttf", ".otf")}
        self.cache = {}

    def get(self, name):
        if name not in self.cache:
            if name not in self.files:
                return None
            tt = TTFont(str(self.files[name]), lazy=True)
            order = tt.getGlyphOrder()
            rev = {}
            for cp, g in tt.getBestCmap().items():
                rev.setdefault(g, chr(cp))
            self.cache[name] = (order, rev)
        return self.cache[name]


class Report:
    def __init__(self):
        self.failed = 0

    def line(self, name, checked, bad, details):
        status = "ok" if not bad else "FAIL"
        print(f"{status:4} {name}: {checked} checked, {len(bad)} bad")
        for d in bad[:details]:
            print("       ", d)
        if len(bad) > details:
            print(f"        ... and {len(bad) - details} more")
        self.failed += bool(bad)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--table", help="the table to check (default: ROOT/src/typeface_table.inc)")
    ap.add_argument("--system", help="the system table (default: ROOT/src/typeface_table_system.inc)")
    ap.add_argument("--refit", action="store_true",
                    help="(b): every word fitted again offline against the table (about 40 s on 8 processes; "
                         "needs the extracted disc)")
    ap.add_argument("--jobs", type=int, default=8, help="processes for --refit")
    ap.add_argument("--details", type=int, default=12, help="bad rows shown per check")
    a = ap.parse_args()
    # The words hold characters a Windows console's code page has not (∞).
    sys.stdout.reconfigure(errors="backslashreplace")
    # The checkout is this file's: its modules (pieces, make_table,
    # system_words) and README.md go with its disc and fonts.
    root = HERE.parents[1]
    t0 = time.time()
    inc = Path(a.table or root / "src/typeface_table.inc").read_text(encoding="utf-8")
    sysinc = Path(a.system or root / "src/typeface_table_system.inc").read_text(encoding="utf-8")
    fonts = Fonts(root)
    rep = Report()

    # (a) font rows
    bad, n = [], 0
    for gname, file, body in FONT_BLOCK.findall(inc):
        font = fonts.get(file)
        if font is None:
            bad.append(f"font {gname}: {file} is not in thirdparty/fonts")
            continue
        order = font[0]
        for line in body.split("\n"):
            m = FONT_ROW.match(line)
            if not m:
                continue
            n += 1
            gid, name = int(m.group(2)), m.group(3)
            if gid >= len(order) or order[gid] != name:
                bad.append(f"font {gname} ({file}) {m.group(1)}: glyph {gid} is "
                           f"{order[gid] if gid < len(order) else 'out of range'}, the comment says {name}")
    rep.line("(a) font rows: glyph against its comment", n, bad, a.details)

    # (a) word blocks
    words = {}
    bad = []
    for text_repr, picture, err, num, body, text, file in WORD_BLOCK.findall(inc):
        num = int(num)
        comment_text = c_string(text_repr[1:-1])
        text = c_string(text)
        if num in words:
            bad.append(f"kWord{num}: two blocks")
        words[num] = {"text": text, "picture": picture, "file": file}
        if comment_text != text:
            bad.append(f"kWord{num}: the comment says {comment_text!r}, the font {text!r}")
        font = fonts.get(file)
        if font is None:
            bad.append(f"kWord{num} {text!r}: {file} is not in thirdparty/fonts")
            continue
        order, rev = font
        got = []
        for g in (int(g) for g in re.findall(r"\{(\d+), -?[\d.]+f\}", body)):
            name = order[g] if g < len(order) else "?"
            got.append(rev.get(name) or name.split(".")[0])
        want = [c for c in text if c != " "]
        # a glyph named by more than one letter (a ligature, "uni2026") passes
        if len(got) != len(want) or not all(x == y or len(x) > 1 for x, y in zip(got, want)):
            bad.append(f"kWord{num} {text!r} ({file}): its glyphs read {''.join(got)!r}")
    rep.line("(a) word blocks: glyphs against the word's letters", len(words), bad, a.details)

    # (a) kWords rows
    rows = WORD_ROW.findall(inc)
    bad = []
    for i, (pal, h, x, y, w, ht, nf, ng, ns, comment) in enumerate(rows):
        if not nf == ng == ns:
            bad.append(f"row {i} ({comment}): kWord{nf}Font with kWord{ng}Glyphs and kWord{ns}Glyphs")
        num = int(nf)
        if num not in words:
            bad.append(f"row {i} ({comment}): no block kWord{num}")
        elif words[num]["text"] != comment:
            bad.append(f"row {i}: kWord{num} is {words[num]['text']!r}, the comment says {comment!r}")
    used = Counter(int(r[6]) for r in rows)
    bad += [f"kWord{n} in {c} rows" for n, c in sorted(used.items()) if c > 1]
    bad += [f"kWord{n} ({words[n]['text']!r}) in no row" for n in sorted(words) if n not in used]
    rep.line("(a) kWords rows: each its own word", len(rows), bad, a.details)

    # (c) the system table
    sys.path.insert(0, str(HERE))
    import system_words  # noqa: E402  (its WORDS: picture and text, no fitting at import)
    want = Counter((picture, text) for picture, texts in system_words.WORDS for text in texts)
    sys_pictures = {int(n): (picture, c_string(t[1:-1])) for t, picture, n in SYSTEM_BLOCK.findall(sysinc)}
    sysrows = SYSTEM_ROW.findall(sysinc)
    bad = []
    seen = Counter()
    for wn, sn, sg, comment in sysrows:
        wn, sn = int(wn), int(sn)
        word = words.get(wn)
        if word is None:
            bad.append(f"system row {comment!r}: no kWord{wn}")
            continue
        if not sn == int(sg) == wn:
            bad.append(f"system row {comment!r}: kWord{wn} with kSystemWord{sn}/{sg}")
        if word["text"] != comment:
            bad.append(f"system row {comment!r}: kWord{wn} is {word['text']!r} (the game skips the row)")
        sp = sys_pictures.get(sn)
        if sp and sp != (word["picture"], word["text"]):
            bad.append(f"system row {comment!r}: kSystemWord{sn} was fitted on {sp}, kWord{wn} is "
                       f"{(word['picture'], word['text'])}")
        key = (word["picture"], word["text"])
        seen[key] += 1
        if key not in want:
            bad.append(f"system row {comment!r}: kWord{wn} {key} is not in system_words.WORDS "
                       f"(Arial Black would take it over on Windows)")
    for key, count in want.items():
        if seen[key] != count:
            bad.append(f"system_words.WORDS {key}: {seen[key]} rows in the system table, {count} wanted")
    rep.line("(c) system table: rows against system_words.WORDS", len(sysrows), bad, a.details)

    # (d) no word twice
    keys = Counter((pal, h, x, y, w, ht) for pal, h, x, y, w, ht, *_ in rows)
    bad = []
    for key, count in keys.items():
        if count > 1:
            names = [r[9] for r in rows if tuple(r[:6]) == key]
            bad.append(f"palette {key[0]} hash {key[1]} box {key[2]},{key[3]} {key[4]}x{key[5]}: {count} rows {names}")
    rep.line("(d) kWords: no palette, hash and box twice", len(rows), bad, a.details)

    # (e) the make_table command: the table's second line holds the fonts it
    # was made with; the README's command must be that one, so a table made
    # again from the README is the same table
    header = inc.split("\n")[1]
    made = header[3:].split() if header.startswith("// ") else []
    readme = (HERE / "README.md").read_text(encoding="utf-8")
    block = re.search(r"```\npython -I tools/typeface/make_table\.py \\\n(.*?)\n```", readme, re.S)
    told = [ln.strip().rstrip("\\").strip() for ln in block.group(1).split("\n")] if block else []
    bad = []
    if not made:
        bad.append("the table's second line names no fonts")
    if not block:
        bad.append("README.md: no make_table.py command found")
    made_by, told_by = dict(x.split("=", 1) for x in made), dict(x.split("=", 1) for x in told)
    for key in sorted(set(made_by) | set(told_by)):
        if made_by.get(key) != told_by.get(key):
            bad.append(f"{key}: the table was made with {made_by.get(key)}, README says {told_by.get(key)}")
    if not bad and made != told:
        bad.append("the same arguments in another order")
    for key, path in made_by.items():
        if not (root / path.split("+")[0]).is_file():
            bad.append(f"{key}: {path} is not in the checkout")
    rep.line("(e) make_table's fonts: the table's against README.md", len(made), bad, a.details)

    if a.refit:
        # (b) every word fitted again offline, with the face file the table
        # was made with, and written as make_table.py writes it: its block
        # and its kWords row must be in the table as they are
        from multiprocessing import Pool
        import pieces
        listed = [text for *_, ws in pieces.WORDS for text, *_ in ws]
        faces = {k[len("words_"):]: v.split("+")[0] for k, v in made_by.items() if k.startswith("words_")}
        t1 = time.time()
        with Pool(a.jobs) as pool:
            done = pool.map(refit_one, [(str(root), n, faces) for n in sorted(words) if n < len(listed)])
        table_lines = set(inc.split("\n"))
        # A word added to or taken from pieces.WORDS without the table made again.
        bad = [f"kWord{n} {words[n]['text']!r}: in the table, but pieces.WORDS has {len(listed)} words"
               for n in sorted(words) if n >= len(listed)]
        bad += [f"pieces.WORDS word {n} {listed[n]!r}: not in the table" for n in range(len(listed)) if n not in words]
        cpu = 0.0
        for n, text, block, row, info in done:
            if block is None:
                bad.append(f"kWord{n} {text!r}: {info}")
                continue
            cpu += info
            body = "\n".join(block[1:])
            if body not in inc:
                have = [ln for ln in block[1:] if ln not in table_lines]
                bad.append(f"kWord{n} {text!r}: its block is not the table's; fitted again, the first line "
                           f"not in the table: {have[0] if have else body[:120]}")
            if row not in table_lines:
                bad.append(f"kWord{n} {text!r}: its kWords row is not the table's; fitted again: {row.strip()[:160]}")
        rep.line(f"(b) words fitted again offline ({time.time() - t1:.0f} s, {cpu:.0f} s of CPU, {a.jobs} processes)",
                 len(done), bad, a.details)

    print(f"{time.time() - t0:.1f} s")
    return 1 if rep.failed else 0


if __name__ == "__main__":
    sys.exit(main())
