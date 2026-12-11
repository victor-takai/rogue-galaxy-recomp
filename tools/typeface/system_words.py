"""Writes src/typeface_table_system.inc: the picture words the console set in
a squeezed Arial Black (the main menu's, the transporter's), fitted with the
player's own Arial Black, which the game reads from the system when it is
there (src/typeface_letters.cpp, the system face). Arial Black is not ours
to ship: without it the game draws these words with the table's own fit
(Rogue Letters Main Menu, redrawn after the console's).

    python tools/typeface/system_words.py [--font C:/Windows/Fonts/ariblk.ttf]

The glyphs are named by character, not by glyph number, and the advances of
the letters used are written down: the game uses a system file only when its
units per em and those advances are the ones fitted here.
"""
import argparse
import site
import sys
from multiprocessing import Pool
from pathlib import Path

sys.path.append(site.getusersitepackages())
HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

# The words, by picture and text (their numbers in pieces.load_words move as
# words are added): the main menu's, the transporter's, the load screen's
# slots, MASTERED (the Battle Recorder's, the battle's end) and the Factory's
# menu. Not the main menu's Sold-out: its own letters, traced from a drawing
# of the console's word (Rogue Letters Sold Out), come closer than Arial
# Black's (0.12 against 0.25).
WORDS = (
    ("main_menu_top_a2_EN.img#2", ("Items", "Allies", "Strategy", "Revelation", "Battle Recorder", "Frog Log",
                                   "Factory", "System", "Settings", "Help")),
    ("tp_menu_top_EN.img#2", ("Save", "Teleport", "Exchange Points", "Load", "Item Storage")),
    ("tp_menu_save_EN.img#1", ("Slot 1", "Slot 2")),
    ("menu_item_b_EN.img#2", ("MASTERED",)),
    ("battle_menu_ed_EN.img#0", ("MASTERED",)),
    ("fac_menu_EN.img#6", ("Blueprints", "Place", "Move", "Remove", "Set Material", "User's Manual", "Run",
                           "Go Back")),
)
# Words of one size on the console, held to one fit: fitted alone first, then
# again at the mean of their sizes and baselines.
ALIKE = ((("tp_menu_save_EN.img#1", "Slot 1"), ("tp_menu_save_EN.img#1", "Slot 2")),)


def numbers():
    """WORDS' and ALIKE's numbers in pieces.load_words."""
    import pieces
    words = pieces.load_words(ROOT / "disc")

    def number(picture, text):
        found = [n for n, w in enumerate(words) if w.picture == picture and w.text == text]
        if len(found) != 1:
            raise SystemExit(f"{picture} {text!r}: {len(found)} words in pieces.py")
        return found[0]
    return ([number(picture, text) for picture, texts in WORDS for text in texts],
            [tuple(number(*key) for key in group) for group in ALIKE])
FILE = "ariblk.ttf"


def one(job):
    n, font, held, measure = job
    import make_table
    import pieces
    from fontTools.ttLib import TTFont
    word = pieces.load_words(ROOT / "disc")[n]
    # A fit held in pieces.py is the table's own typeface's, not this one's.
    word.place = held
    w = make_table.word_table(word, Path(font), None)
    if measure:
        return n, w
    t = TTFont(font, lazy=True)
    chars = {name: code for code, name in t.getBestCmap().items() if 32 < code < 127}
    order = t.getGlyphOrder()
    glyphs = [(chr(chars[order[gid]]), pen) for gid, pen, _ in w["glyphs"]]
    lines = [f"// word {word.text!r} ({word.picture}, error {w['error']:.2f})",
             f"constexpr WordGlyph kSystemWord{n}Glyphs[] = {{"
             + ", ".join(f"{{{ord(c)}, {pen:.3f}f}}" for c, pen in glyphs) + "};",
             f"constexpr TypefaceFont kSystemWord{n}Font{{\"{word.text}\", {word.box[2]}, {word.box[3]}, "
             f"\"{FILE}\", {w['em_x']:.4f}f, {w['em_y']:.4f}f, {w['baseline']:.4f}f, {w['grow']}, "
             f"{w['pen_x']:.4f}f, {w['pen_y']:.4f}f, {w['slant']:.4f}f, nullptr, 0}};"]
    row = (f"    {{&kWord{n}Font, &kSystemWord{n}Font, kSystemWord{n}Glyphs, std::size(kSystemWord{n}Glyphs), "
           f"{w['shift']:.3f}f}}, // {word.text}")
    return n, "\n".join(lines), row, {c for c, _ in glyphs}, f"{n} {word.text!r}: error {w['error']:.3f}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", default="C:/Windows/Fonts/ariblk.ttf")
    ap.add_argument("--out", default=str(ROOT / "src/typeface_table_system.inc"))
    a = ap.parse_args()
    from fontTools.ttLib import TTFont
    words, alike = numbers()
    with Pool(6) as pool:
        held = {}
        for group in alike:
            alone = dict(pool.map(one, [(n, a.font, None, True) for n in group]))
            mean = lambda key: sum(w[key] for w in alone.values()) / len(alone)
            for n, w in alone.items():
                held[n] = (mean("em_x"), mean("em_y"), mean("baseline"), w["slant"], w["shift"])
        done = pool.map(one, [(n, a.font, held.get(n), False) for n in words])
    t = TTFont(a.font, lazy=True)
    cmap, hmtx = t.getBestCmap(), t["hmtx"]
    used = sorted(set().union(*(d[3] for d in done)))
    out = ["// Written by tools/typeface/system_words.py: the words fitted with the system's",
           "// Arial Black. Not written by hand.", ""]
    for _, block, _, _, note in done:
        out += [block, ""]
        print(note, flush=True)
    out += ["constexpr SystemWord kSystemWords[] = {"] + [d[2] for d in done] + ["};", ""]
    out += ["// The file fitted: its units per em and the advances of the letters used.",
            f"constexpr int kSystemUnitsPerEm = {t['head'].unitsPerEm};",
            "constexpr SystemAdvance kSystemAdvances[] = {"
            + ", ".join(f"{{{ord(c)}, {hmtx[cmap[ord(c)]][0]}}}" for c in used) + "};", ""]
    Path(a.out).write_text("\n".join(out), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
