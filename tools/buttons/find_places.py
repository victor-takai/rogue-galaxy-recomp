"""Where the menus' pictures show a controller's buttons.

The buttons of the game's text are special characters (gaiji2.img,
src/button_glyphs.cpp). The menus' own pictures hold copies of the same art:
the battle's suggestions (L1, L2), the pause screen's Triangle, the Factory's
and the Insectron's help lines... This finds every copy in the disc's packs
and writes src/button_places.inc: the picture's palette (dq8-gfx's hash, as
the renderer names it), where the button is in it, and which button it is.
The battle's analog stick is found the same way (its drawing's numbers are
fit_stick.py's). No art is written: hashes and places only.

Run: python -I tools/buttons/find_places.py [--disc disc] [--out src/button_places.inc] [--sheet DIR]
with a Python that has numpy (and Pillow for --sheet), as tools/typeface's
(its README's environment). The European languages' pictures are read too
when disc/EU is there (Install-European.bat); without it their places are
missing from the list. --sheet writes each place enlarged, for looking at:
disc art, keep it out of git.
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from numpy.lib.stride_tricks import sliding_window_view

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "typeface"))
sys.path.insert(0, str(ROOT / "tools" / "disc"))
import european  # noqa: E402
import pages  # noqa: E402
import pieces  # noqa: E402

#: The buttons, by their number in the list: gaiji2.img's eight cells in the
#: game's order (src/button_art.h's kCells; CELLS below), then the analog
#: stick's two frames (STICK; src/button_glyphs.cpp's kStickUp and
#: kStickPressed are 8 and 9), then the words beside it (STICK_WORDS, 10 to
#: 12) and, in a picture that has them all, the stick's frames again (13
#: and 14 in place of 8 and 9): there a keyboard's keys take the place of
#: "L3" and "START", and "button" and the stick are emptied.
NAMES = ("Cross", "Circle", "Square", "Triangle", "L1", "R1", "L2", "R2", "Stick", "Stick pressed",
         "L3 word", "button word", "START word", "Stick by its words", "Stick pressed by its words",
         "Burning Cross", "Burning Circle", "Burning Square", "Burning Triangle",
         "Burning Cross sign", "Burning Circle sign", "Burning Square sign", "Burning Triangle sign")
CELLS = ((66, 20, True), (0, 20, True), (44, 20, True), (22, 20, True),
         (32, 0, False), (64, 0, False), (0, 0, False), (96, 0, False))
FACE, PLATE = (22, 22), (32, 20)
#: A face button's circle in its cell: 20x20, a texel in.
DISC = 20
GAIJI = ("meswin\\fontset_main_en.pak", "gaiji2.img")
#: The battle's analog stick ("SKIP: L3 button"), not a button of the text:
#: its pack, picture, the TIM2 in it, its size and its two frames (up,
#: pressed). The buttons after the text's eight in the list.
STICK = ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, (36, 30), ((220, 110), (220, 140)))
#: The pieces of STICK's picture the game draws for "L3 button" (the battle)
#: and "START button" (the pause screens): "L3", then "button" and "START"
#: with the empty texels after them (x, y, width, height;
#: src/button_glyphs.cpp's placeSize has the sizes too).
STICK_WORDS = ((0, 0, 16, 16), (144, 142, 76, 18), (144, 158, 76, 18))
STICK_UP, WORDS_FROM, WORDED_FROM = 8, 10, 13
#: The Burning Strike's own picture, art of its own (not copies of the
#: text's): its file (read raw: the first TIM2 in it), its size, then for
#: Cross, Circle, Square and Triangle the corner of its row's button (34
#: texels square; buttons 15 to 18) and of the sign that flies across the
#: screen (64 square; 19 to 22). src/button_glyphs.cpp's kBurningRow and
#: kBurningSign.
BURNING = ("chn\\common.pac", (256, 128), 15, 34, ((34, 0), (0, 0), (102, 0), (68, 0)),
           19, 64, ((64, 64), (0, 64), (192, 64), (128, 64)))
#: Where the menus' pictures are (the rest of the disc is maps and models).
FOLDERS = ("menu\\", "meswin\\", "rc\\")
#: The tutorial cards (whole screens with buttons painted into them): left
#: as the game's, they are not pieces of a menu.
CARDS = ("help_board", "fac_help")
#: Drawn already by src/button_glyphs.cpp: the text's own picture (and its
#: copy for the launcher) and the loading screen's.
OWN = ("gaiji", "loading2")
#: The mean difference of a channel, over the button's own texels, under
#: which a place is the button (the copies are the same drawing in another
#: palette: under 4 measured, the stick's under 2; the nearest other art
#: is over 20).
NEAR = 8.0


def rgba_of(idx, pal, w, h):
    table = np.zeros((256, 4), dtype=np.int16)
    table[:len(pal)] = np.asarray(pal, dtype=np.int16)[:256]
    return table[np.frombuffer(idx, dtype=np.uint8)].reshape(h, w, 4)


def tims(data: bytes):
    at = data.find(b"TIM2")
    while at >= 0:
        yield at
        at = data.find(b"TIM2", at + 4)


def templates(disc):
    """For each button: its texels (RGB) and the mask of its own (opaque)
    ones, the face buttons' cut to their 20x20 circle."""
    entries = {e.name: e.data for e in european.pac_read(disc.read(GAIJI[0]))}
    data = entries[GAIJI[1]]
    w, h, idx, pal = pieces.tim2(data, next(tims(data)))
    picture = rgba_of(idx, pal, w, h)
    out = []
    for x, y, face in CELLS:
        if face:
            cell = picture[y + 1:y + 1 + DISC, x + 1:x + 1 + DISC]
        else:
            cell = picture[y:y + PLATE[1], x:x + PLATE[0]]
        out.append((cell[:, :, :3].copy(), cell[:, :, 3] > 0))
    frames, words = stick_frames(disc)
    for frame in frames + words:
        out.append((frame[:, :, :3].copy(), frame[:, :, 3] > 0))
    return out


def stick_frames(disc):
    """The analog stick's two frames (RGBA, the GS's alpha) of the US disc,
    and its words' pieces."""
    pack, name, number, (w, h), corners = STICK
    data = {e.name: e.data for e in european.pac_read(disc.read(pack))}[name]
    pw, ph, idx, pal = pieces.tim2(data, list(tims(data))[number])
    picture = rgba_of(idx, pal, pw, ph)
    return ([picture[y:y + h, x:x + w] for x, y in corners],
            [picture[y:y + th, x:x + tw] for x, y, tw, th in STICK_WORDS])


def ground(picture, left, top, mask):
    """What is behind the button at (left, top): the most common colour
    (r, g, b, a; clear as zeros) of the texels beside it, up to two texels
    past its box, that are not its own."""
    th, tw = mask.shape
    y0, x0 = max(0, top - 2), max(0, left - 2)
    y1, x1 = min(picture.shape[0], top + th + 2), min(picture.shape[1], left + tw + 2)
    around = picture[y0:y1, x0:x1].copy()
    own = np.zeros(around.shape[:2], dtype=bool)
    own[top - y0:top - y0 + th, left - x0:left - x0 + tw] = mask
    texels = around[~own]
    texels[texels[:, 3] == 0] = 0
    colours, counts = np.unique(texels, axis=0, return_counts=True)
    return tuple(int(v) for v in colours[counts.argmax()])


def places(picture, temps):
    """[(button, x, y, difference, ground)]: the buttons in `picture` (RGBA),
    (x, y) the top-left of the circle or the plate, and what is behind it
    (ground())."""
    found = []
    rgb = picture[:, :, :3]
    for button, (cell, mask) in enumerate(temps):
        th, tw = mask.shape
        if rgb.shape[0] < th or rgb.shape[1] < tw:
            continue
        # A coarse pass on the middle, then the whole button where it is near.
        my, mx = th // 2 - 5, tw // 2 - 5
        middle = cell[my:my + 10, mx:mx + 10]
        windows = sliding_window_view(rgb, (10, 10, 3))[:, :, 0]
        coarse = np.abs(windows - middle).mean(axis=(2, 3, 4))
        for y, x in zip(*np.where(coarse < 3 * NEAR)):
            top, left = int(y) - my, int(x) - mx
            if top < 0 or left < 0 or top + th > rgb.shape[0] or left + tw > rgb.shape[1]:
                continue
            box = picture[top:top + th, left:left + tw]
            if (box[:, :, 3][mask] == 0).any():
                continue
            difference = float(np.abs(box[:, :, :3][mask] - cell[mask]).mean())
            if difference < NEAR:
                found.append((button, left, top, difference, ground(picture, left, top, mask)))
    # One button a place: the nearest.
    found.sort(key=lambda f: f[3])
    kept = []
    for f in found:
        if all(abs(f[1] - k[1]) > 8 or abs(f[2] - k[2]) > 8 for k in kept):
            kept.append(f)
    # The stick's words count only together, and where they are in STICK's
    # picture; then the stick's frames are the ones beside words.
    is_word = range(WORDS_FROM, WORDS_FROM + len(STICK_WORDS))
    kept = [f for f in kept if f[0] not in is_word or (f[1], f[2]) == STICK_WORDS[f[0] - WORDS_FROM][:2]]
    words = {f[0] for f in kept if f[0] in is_word}
    if len(words) == len(STICK_WORDS):
        kept = [(f[0] + WORDED_FROM - STICK_UP,) + f[1:] if f[0] in (STICK_UP, STICK_UP + 1) else f for f in kept]
    else:
        kept = [f for f in kept if f[0] not in is_word]
    return sorted(kept, key=lambda f: (f[2], f[1]))


def sources(disc_folder, everything):
    """(name, data) of every file to read: the US disc's menus' packs (all
    its packs with `everything`), then each European language's."""
    def wanted(low):
        if not low.endswith((".pac", ".pak", ".img")) or low == GAIJI[0] or any(part in low for part in CARDS):
            return False
        return everything or low.startswith(FOLDERS)

    disc = european.disc_from_folder(disc_folder)
    for name in sorted(disc.names()):
        if wanted(name.lower()):
            yield name, disc.read(name)
    for lang in pieces.EUR_LANGS:
        index = disc_folder / "EU" / f"{lang.upper()}.idx"
        if not index.exists():
            print(f"no {index}: the {lang} pictures' places are left out", file=sys.stderr)
            continue
        for line in index.read_text(encoding="utf-8").splitlines():
            name = line.split("\t")[0]
            if wanted(name.lower()):
                yield f"{lang}:{name}", pages.eur_read(disc_folder, lang, name)


def burning(disc_folder):
    """(name, palette) of the Burning Strike's picture in the US disc and in
    each European language's: checked to be the size expected, each box
    holding art and clear at its corners."""
    file, size, _, row_side, row_at, _, sign_side, sign_at = BURNING
    sources_ = [("", european.disc_from_folder(disc_folder).read(file))]
    for lang in pieces.EUR_LANGS:
        if (disc_folder / "EU" / f"{lang.upper()}.idx").exists():
            try:
                sources_.append((f"{lang}:", pages.eur_read(disc_folder, lang, file)))
            except Exception:  # the language has no file of its own
                pass
    for prefix, data in sources_:
        w, h, idx, pal = pieces.tim2(data, next(tims(data)))
        picture = rgba_of(idx, pal, w, h)
        if (w, h) != size:
            raise SystemExit(f"{prefix}{file}: its first picture is {w}x{h}, not the Burning Strike's")
        for side, corners in ((row_side, row_at), (sign_side, sign_at)):
            for x, y in corners:
                box = picture[y:y + side, x:x + side, 3]
                if not box.any() or box[0, 0] or box[0, -1] or box[-1, 0] or box[-1, -1]:
                    raise SystemExit(f"{prefix}{file}: no button in the box at {x},{y}")
        yield f"{prefix}common.pac #0", pieces.palette_hash(pal, 16 if len(pal) <= 16 else 256)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--disc", type=Path, default=ROOT / "disc")
    parser.add_argument("--out", type=Path, default=ROOT / "src" / "button_places.inc")
    parser.add_argument("--sheet", type=Path)
    parser.add_argument("--everything", action="store_true",
                        help="every pack of the US disc, not the menus' folders alone (hours)")
    args = parser.parse_args()
    temps = templates(european.disc_from_folder(args.disc))
    rows = {}
    for name, data in sources(args.disc, args.everything):
        print("reading", name, file=sys.stderr, flush=True)
        if name.lower().endswith(".img"):
            entries = [(name.replace("\\", "/").rsplit("/", 1)[-1], data)]
        else:
            try:
                entries = [(e.name, e.data) for e in european.pac_read(data)]
            except Exception:  # not a pack this reader knows
                continue
        for entry, d in entries:
            if any(part in entry.lower() for part in OWN):
                continue
            for n, at in enumerate(tims(d)):
                try:
                    w, h, idx, pal = pieces.tim2(d, at)
                    picture = rgba_of(idx, pal, w, h)
                except Exception:
                    continue
                found = places(picture, temps)
                if not found:
                    continue
                palette = pieces.palette_hash(pal, 16 if len(pal) <= 16 else 256)
                for button, x, y, difference, behind in found:
                    key = (palette, x, y, button)
                    row = rows.setdefault(key, (behind, []))
                    if row[0] != behind:
                        raise SystemExit(f"{name} {entry} #{n}: {NAMES[button]} at {x},{y} is on {behind}, "
                                         f"on {row[0]} in {row[1][0]} with the same palette")
                    row[1].append(f"{entry} #{n}")
                    print(f"{name} {entry} #{n} {w}x{h} {palette:016X}: {NAMES[button]} at {x},{y}"
                          f" ({difference:.1f}, on {behind})")
                    if args.sheet:
                        from PIL import Image
                        args.sheet.mkdir(parents=True, exist_ok=True)
                        mask = temps[button - (WORDED_FROM - STICK_UP) if button >= WORDED_FROM else button][1]
                        th, tw = mask.shape
                        x0, y0 = max(0, x - 24), max(0, y - 8)
                        x1, y1 = min(w, x + tw + 60), min(h, y + th + 8)
                        both = []
                        for emptied in (False, True):
                            view = picture.copy()
                            if emptied:
                                view[y:y + th, x:x + tw][mask] = behind
                            crop = view[y0:y1, x0:x1].astype(np.uint8)
                            crop[:, :, 3] = np.minimum(255, crop[:, :, 3].astype(np.int32) * 2)
                            under = Image.new("RGBA", (x1 - x0, y1 - y0), (90, 40, 90, 255))
                            under.alpha_composite(Image.fromarray(crop, "RGBA"))
                            both.append(under.resize(((x1 - x0) * 6, (y1 - y0) * 6), Image.NEAREST))
                        pair = Image.new("RGB", (both[0].width, both[0].height * 2 + 4))
                        pair.paste(both[0], (0, 0))
                        pair.paste(both[1], (0, both[0].height + 4))
                        safe = (name.split(":")[0] + "_" if ":" in name else "") + entry.replace(".", "_")
                        pair.save(args.sheet / f"{safe}_{n}_{NAMES[button]}_{x}_{y}.png")
    for name, palette in burning(args.disc):
        file, _, row, row_side, row_at, sign, sign_side, sign_at = BURNING
        for first, corners in ((row, row_at), (sign, sign_at)):
            for i, (x, y) in enumerate(corners):
                rows.setdefault((palette, x, y, first + i), ((0, 0, 0, 0), []))[1].append(name)
                print(f"{name} {palette:016X}: {NAMES[first + i]} at {x},{y}")
    lines = [
        "// The controller's buttons in the menus' pictures: generated by",
        "// tools/buttons/find_places.py from the disc, never edited by hand.",
        "// {the picture's palette, x, y, the button (the game's order; 8 and 9",
        "// the battle's analog stick, up and pressed; 10 to 12 the words' pieces",
        "// beside it and 13 and 14 the stick by them; 15 to 18 the Burning Strike's",
        "// row of buttons and 19 to 22 its flying signs), the colour behind the button",
        "// (r, g, b, a; a 0 is clear)}.",
    ]
    for (palette, x, y, button), (behind, where) in sorted(rows.items()):
        names = ", ".join(sorted(set(where)))
        r, g, b, a = behind
        lines.append(f"{{0x{palette:016X}ull, {x}, {y}, {button}, {{{r}, {g}, {b}, {a}}}}}, // {NAMES[button]}: {names}")
    args.out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(len(rows), "places in", len({k[0] for k in rows}), "palettes ->", args.out)


if __name__ == "__main__":
    main()
