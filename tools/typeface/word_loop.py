"""One round on one picture word drawn with a typeface of its own
(pieces.WORDS' face= or type=), from a change to the game's own answer in a
few minutes: the word's font made again (FONTS), the word alone fitted and
its lines put into the table, the game built, run hidden until it has drawn
the word, and a page made of the console's word, ours, ours at the
console's size and their difference pixel against pixel, with its count.

    python -I tools/typeface/word_loop.py Story [--index 0] [--no-fit] [--note "S serifs short"]

The whole table (make_table.py) takes ten minutes and a full run of the game
another; this takes the same code through one word. The rounds are kept,
numbered, in --out (build/typeface/loop/WORD): NN.png, and NN.txt with the
fit and the note.

The game needs a save whose load shows the word and an input script that
reaches it (--input, --card, --settings: the maintainer's, outside the
repository). It is never started beside the player's own game
(tools/bench/games.ps1), runs hidden and mute with settings of its own, and
only the process started here is stopped.
"""
import argparse
import os
import re
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
import make_table  # noqa: E402
import pieces  # noqa: E402

# The words' own typefaces (make_table.py's words_NAME=), and the script that
# makes one from its source, when it has one.
FACES = {
    "title": "thirdparty/fonts/rogue-letters/RogueLettersTitle-Regular.otf",
    "factory": "thirdparty/fonts/rogue-letters/RogueLettersFactory-Regular.ttf",
    "heros": "thirdparty/fonts/tex-gyre/texgyreheros-bold.otf",
    "heroscn": "thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf",
    "herosreg": "thirdparty/fonts/tex-gyre/texgyreheros-regular.otf",
    "heroslevel": "thirdparty/fonts/rogue-letters/RogueLettersLevel-Regular.otf",
    "labels": "thirdparty/fonts/rogue-letters/RogueLettersLabels-Regular.otf",
    "battle": "thirdparty/fonts/rogue-letters/RogueLettersBattle-Regular.otf",
    "battlebig": "thirdparty/fonts/rogue-letters/RogueLettersBigDigits-Regular.otf",
    "mainmenu": "thirdparty/fonts/rogue-letters/RogueLettersMainMenu-Regular.otf",
    "rogue": "thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf",
    "party": "thirdparty/fonts/rogue-letters/RogueLettersParty-Regular.otf",
    "hooded": "thirdparty/fonts/rogue-letters/RogueLettersHooded-Regular.otf",
    "turn": "thirdparty/fonts/rogue-letters/RogueLettersTurn-Regular.otf",
    "roguemenu": "thirdparty/fonts/rogue-letters/RogueLettersMenu-Regular.ttf",
    "story": "thirdparty/fonts/rogue-letters/RogueLettersStory-Regular.otf",
    "press": "thirdparty/fonts/rogue-letters/RogueLettersPress-Regular.otf",
    "pressstart": "thirdparty/fonts/rogue-letters/RogueLettersPressStart-Regular.otf",
    "flow": "thirdparty/fonts/rogue-letters/RogueLettersFlow-Regular.otf",
    "framed": "thirdparty/fonts/rogue-letters/RogueLettersFramed-Regular.otf",
    "sell": "thirdparty/fonts/rogue-letters/RogueLettersSell-Regular.otf",
    "versus": "thirdparty/fonts/rogue-letters/RogueLettersVersus-Regular.otf",
}
FONTS = {"story": "tools/typeface/strokes/battle_font.py story", "press": "tools/typeface/strokes/press_font.py",
         "heroslevel": "tools/typeface/strokes/battle_font.py level",
         "labels": "tools/typeface/strokes/family_font.py labels",
         "battle": "tools/typeface/strokes/family_font.py battle",
         "mainmenu": "tools/typeface/strokes/family_font.py mainmenu",
         "party": "tools/typeface/strokes/family_font.py party",
         "hooded": "tools/typeface/strokes/family_font.py hooded",
         "turn": "tools/typeface/strokes/family_font.py turn",
         "pressstart": "tools/typeface/strokes/battle_font.py pressstart",
         "flow": "tools/typeface/strokes/battle_font.py flow",
         "framed": "tools/typeface/strokes/battle_font.py framed",
         "sell": "tools/typeface/strokes/battle_font.py sell",
         "versus": "tools/typeface/strokes/battle_font.py versus"}
TABLE = ROOT / "src/typeface_table.inc"


def fit_word(n, word, path):
    """The word fitted (make_table.word_table) and its lines in the table
    replaced: its comment, glyphs and font, and its shift in kWords."""
    w = make_table.word_table(word, path, None)
    lines = TABLE.read_text(encoding="utf-8").split("\n")
    at = next(i for i, l in enumerate(lines) if l.startswith(f"constexpr WordGlyph kWord{n}Glyphs[]"))
    if not lines[at - 1].startswith(f"// word {word.text!r}"):
        raise SystemExit(f"{TABLE}: word {n} is not {word.text!r}: make the whole table (make_table.py)")
    lines[at - 1] = f"// word {word.text!r} ({word.picture}, error {w['error']:.2f})"
    lines[at] = (f"constexpr WordGlyph kWord{n}Glyphs[] = {{"
                 + ", ".join(f"{{{gid}, {pen:.3f}f}}" for gid, pen, _ in w["glyphs"]) + "};")
    lines[at + 1] = (f"constexpr TypefaceFont kWord{n}Font{{\"{word.text}\", {word.box[2]}, {word.box[3]}, "
                     f"\"{w['file']}\", {w['em_x']:.4f}f, {w['em_y']:.4f}f, {w['baseline']:.4f}f, {w['grow']}, "
                     f"{w['pen_x']:.4f}f, {w['pen_y']:.4f}f, {w['slant']:.4f}f, nullptr, 0}};")
    row = next(i for i, l in enumerate(lines) if f"&kWord{n}Font," in l)
    lines[row], count = re.subn(r"-?\d+\.\d+f, (&kWord\d+Font,)", f"{w['shift']:.3f}f, \\1", lines[row])
    if count != 1:
        raise SystemExit(f"{TABLE}: the row of word {n} has no shift")
    TABLE.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    return (f"em {w['em_x']:.2f} x {w['em_y']:.2f}, grow {w['grow']}, slant {w['slant']:.3f}, "
            f"error {w['error']:.2f}")


def sheet_name(n, text):
    """The start of the word's sheet's name, as the game writes it
    (typeface_letters.cpp's writePieceSheet): the text with a '-' for each
    byte (two in an accented letter) that is no letter or digit, and the word's place in its
    picture, from its row of the table."""
    row = next(l for l in TABLE.read_text(encoding="utf-8").split("\n") if f"&kWord{n}Font," in l)
    x, y = re.match(r"\s*\{0x\w+ull, 0x\w+ull, (\d+), (\d+),", row).groups()
    return "piece_word_" + re.sub(rb"[^0-9A-Za-z]", b"-", text.encode("utf-8")).decode() + f"_{x}-{y}_"


def run_game(a, sheet, name):
    """The game run hidden until the word's sheet is in `sheet`."""
    games = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                            str(ROOT / "tools/bench/games.ps1"), "-Folder", str(ROOT)],
                           capture_output=True, text=True)
    # Its last line is "end": without it the list is not whole, and the
    # player's game may be running.
    if games.returncode or not re.search(r"^end\s*\Z", games.stdout, re.M):
        raise SystemExit(f"not starting the game: could not list the games (tools/bench/games.ps1)\n{games.stderr}")
    if re.search(r"^(player|here)", games.stdout, re.M):
        raise SystemExit(f"not starting the game: {games.stdout.strip()}")
    env = dict(os.environ, RG_SETTINGS_FILE=str(Path(a.settings).resolve()), RG_MUTE="1",
               DQ8_GFX_HIDDEN_WINDOW="1", RG_MC0_DIR=str(Path(a.card).resolve()),
               RG_INPUT=Path(a.input).read_text().strip(), RG_INPUT_CLOCK="pad", RG_TYPEFACE_SHEET=str(sheet),
               RG_NATIVE_RENDERER=os.environ.get("RG_NATIVE_RENDERER") or "0")
    with open(sheet / "game.log", "w") as log:
        game = subprocess.Popen([str(ROOT / "build/game/src/roguegalaxy.exe"), "disc/SCUS_974.90"], cwd=ROOT,
                                env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            end = time.time() + a.seconds
            while time.time() < end and game.poll() is None:
                found = sorted(p for p in sheet.glob("piece_word_*.png") if p.name.startswith(name))
                if found:
                    time.sleep(1.0)  # written whole
                    return found[0]
                time.sleep(0.5)
        finally:
            game.kill()
            game.wait()
    raise SystemExit(f"the game did not draw {name!r} in {a.seconds} s ({sheet / 'game.log'})")


def page(sheet_png, out, title):
    """The console's word, ours, and ours at the console's size (each of its
    pixels the mean of ours over it), one under the other."""
    both = Image.open(sheet_png).convert("RGB")
    # The sheet (typeface_letters.cpp's writePieceSheet): a margin of 4, the
    # console's piece enlarged, 4, ours, 4.
    w, h, scale = (int(v) for v in re.search(r"_(\d+)x(\d+)_(\d+)x\.png$", sheet_png.name).groups())
    gap, half, size = 4, w * scale, (w, h)
    if both.size != (2 * half + 3 * gap, h * scale + 2 * gap):
        raise SystemExit(f"{sheet_png}: not a piece sheet's size")
    console = both.crop((gap, gap, gap + half, gap + h * scale))
    ours = both.crop((2 * gap + half, gap, 2 * gap + 2 * half, gap + h * scale))
    both = console  # the rows' height
    one, theirs = ours.resize(size, Image.BOX), console.resize(size, Image.BOX)
    small = one.resize(ours.size, Image.NEAREST)
    # Pixel against pixel: each pixel's greatest difference of the three
    # colours (0-255), shown four times as light; a pixel "off" differs by
    # more than 32.
    off = [max(abs(x - y) for x, y in zip(m, t)) for m, t in zip(one.getdata(), theirs.getdata())]
    diff = Image.new("L", size)
    diff.putdata([min(255, 4 * v) for v in off])
    diff = diff.resize(ours.size, Image.NEAREST).convert("RGB")
    score = f"pixels off: {sum(v > 32 for v in off)} of {len(off)}, mean difference {sum(off) / len(off):.1f}"
    z = max(1, 1400 // half)
    try:
        label = ImageFont.truetype("segoeui.ttf", 22)
    except OSError:
        label = ImageFont.load_default(22)
    rows = [("console", console), ("ours", ours), ("ours at the console's size", small),
            ("the difference, pixel against pixel: " + score, diff)]
    img = Image.new("RGB", (half * z + 20, (both.height * z + 40) * len(rows) + 40), (20, 28, 52))
    d = ImageDraw.Draw(img)
    d.text((10, 6), title, font=label, fill=(255, 255, 255))
    for n, (name, im) in enumerate(rows):
        y = 40 + n * (both.height * z + 40)
        d.text((10, y), name, font=label, fill=(200, 210, 230))
        img.paste(im.resize((im.width * z, im.height * z), Image.NEAREST if im is not ours else Image.LANCZOS),
                  (10, y + 30))
    img.save(out)
    return score


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("word")
    ap.add_argument("--index", type=int, default=0, help="which of the words of this text (pieces.WORDS' order)")
    ap.add_argument("--no-fit", action="store_true", help="the table's fit kept: only the font changed a little")
    ap.add_argument("--no-font", action="store_true", help="the font's file kept as it is")
    ap.add_argument("--note", default="")
    ap.add_argument("--disc", default="disc")
    ap.add_argument("--out", default=None)
    ap.add_argument("--input", default="build/places/in_loop.txt")
    ap.add_argument("--card", default="build/places/card")
    ap.add_argument("--settings", default="build/places/settings.ini")
    ap.add_argument("--seconds", type=int, default=120)
    a = ap.parse_args()
    os.chdir(ROOT)
    started = time.time()
    words = list(enumerate(pieces.load_words(Path(a.disc))))
    n, word = [(n, w) for n, w in words if w.text == a.word][a.index]
    own = word.face or word.type
    if not own:
        raise SystemExit(f"{a.word!r} is drawn with the menu font's typeface: make the whole table (make_table.py)")
    if own in FONTS and not a.no_font:
        subprocess.run([sys.executable, "-I", *FONTS[own].split()], check=True)
    if own not in FACES:
        raise SystemExit(f"{a.word!r} is drawn with the face {own!r}, which FACES does not name")
    fit = "the table's fit kept" if a.no_fit else fit_word(n, word, ROOT / FACES[own])
    print(fit, flush=True)
    build = subprocess.run(["cmake", "--build", "build/game"], capture_output=True, text=True)
    if build.returncode:
        raise SystemExit(build.stdout[-3000:] + build.stderr[-3000:])
    out = Path(a.out or f"build/typeface/loop/{a.word}")
    out.mkdir(parents=True, exist_ok=True)
    number = 1 + max([int(p.stem) for p in out.glob("[0-9][0-9].png")], default=0)
    sheet = (out / f"sheet_{number:02d}").resolve()
    sheet.mkdir(exist_ok=True)
    png = run_game(a, sheet, sheet_name(n, a.word))
    title = f"{a.word} #{number:02d}: {fit}" + (f"; {a.note}" if a.note else "")
    score = page(png, out / f"{number:02d}.png", title)
    (out / f"{number:02d}.txt").write_text(f"{title}\n{score}\n", encoding="utf-8", newline="\n")
    print(score)
    print(f"{(out / f'{number:02d}.png').resolve()} ({time.time() - started:.0f} s)")


if __name__ == "__main__":
    main()
