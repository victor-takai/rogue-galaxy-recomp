"""The digits of the menus' pictures, read from the extracted disc: the game
draws a menu's numbers (the clock, the files' numbers, the money, the
levels) a digit at a time, each from its cell of a row of digits in one of
the menus' pictures (TIM2s in menu\\rc\\*_en.pac). Each set here is one such
row: where it lies, its cell, its characters and whether it slants.

A digit is drawn as a light core inside a dark edge (a pixel wide), the
core often shaded from top to bottom. For the fit, each cell's core is
taken as coverage: how far each opaque texel's lightness goes from the
edge's to its row's lightest (the edge's own texels count none).

For the game to know a digit when it is drawn, each cell's texels are
hashed as the renderer hands them over (RGBA, the GS's alpha), at the
sizes a draw may sample (up to two texels less or one more across, a texel
less or more down: the battle's small slash is drawn 8x12 of its 10x13),
with the
hash of the picture's palette as dq8-gfx makes it. Everything is read into
memory; only numbers go into the table.
"""
import multiprocessing
import re
import struct
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "disc"))
import european  # noqa: E402

import pages  # noqa: E402
from pages import Glyph  # noqa: E402


@dataclass
class SetSpec:
    pack: str
    entry: str
    tim: int  # which TIM2 of the entry, from 0
    x0: int
    y0: int
    pitch: int
    cw: int
    ch: int
    chars: str
    italic: bool = False
    # A font of the menus laid out by a setting text (pack, entry): line 1
    # its characters, line 2 its cell width and height, the page's width,
    # then each character's width, as UiGlyphTableBuild reads it. Character
    # n is then at its cell (cells row by row) and drawn its width wide.
    setting: tuple | None = None
    ref: str = "0"  # the character the fit takes the height from
    # Signs in the cells after `chars` (the attributes' slash): placed on
    # the console's, without weighing in the set's fit.
    signs: str = ""
    # Sprites besides the cell's own that show every character: x and y of the
    # corner in the cell (it may start before it), width, height.
    cuts: tuple = ()
    # Which text's pictures hold it: "all" (the digits: the European text's
    # pictures hold them in the same cells, in palettes of their own), "en"
    # (the English menu font) or "eur" (the European one).
    text: str = "all"


# The European languages: each has its copy of the menus' pictures (the same
# cells, its own palettes), disc/EU/<LANG>.DAT.
EUR_LANGS = ("FR", "DE", "ES", "IT")

# The sets, by the name the table gives them.
SETS = {
    # The menus' own font (item commands, Allies, shops): letters drawn one
    # by one from menu_font_EN.img, as the digits are from their pictures.
    "menu": SetSpec("menu\\rc\\menu_static_img_en.pac", "menu_font_EN.img", 0, 0, 0, 0, 0, 0, "",
                    setting=("menu\\rc\\menu_static_res_en.pac", "menu_font_setting_EN.txt"), ref="H", text="en"),
    # The European text's menu font: the same page in the four languages,
    # its setting listing the accents as bytes 0xA0 on (pages.EUR_ACCENTS).
    "menu_eur": SetSpec("menu\\rc\\menu_static_img_en.pac", "menu_font_EN.img", 0, 0, 0, 0, 0, 0, "",
                        setting=("menu\\rc\\menu_static_res_en.pac", "menu_font_setting_EN.txt"), ref="H",
                        text="eur"),
    # The clock and the play time (the main and load menus, the transporter),
    # and the row's letters after it: the Battle Recorder's points ("P");
    # the dot between (a space here) is left as it is.
    # The Revelation Flow's panel to place an item (Stock, Open Spaces) cuts
    # the same digits 14 rows tall (2027-01-01).
    "clock": SetSpec("menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, 0, 0, 12, 12, 16,
                     "0123456789/: zPX",
                     cuts=((0, 0, 12, 14),)),
    # The members' levels and attributes (Allies), large and small, and the
    # slash between the HP and AP and their most (the small one drawn from
    # a sprite inside its cell, 8x10 two texels in).
    "status": SetSpec("menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, 0, 16, 12, 12, 15,
                      "0123456789", signs="/:"),
    "statussmall": SetSpec("menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, 0, 32, 10, 10, 12,
                           "0123456789", signs="/"),
    # The small digits beside "Lv" (the transporter's list of members).
    "level": SetSpec("menu\\rc\\transport_menu_rc_en.pac", "tp_menu_top_EN.img", 2, 0, 0, 12, 12, 14,
                     "0123456789"),
    # The files' numbers (FILE 01 in the load and save menus).
    "file": SetSpec("menu\\rc\\transport_menu_rc_en.pac", "tp_menu_save_EN.img", 1, 0, 0, 14, 14, 20,
                    "0123456789"),
    # The insects' HP and attributes on the Insectron's Vs. menu (View team:
    # HP 184, Str 26, Def 19), a row of its own in the menu's picture with the
    # members' digits' drawing (status), a slash after them.
    "insectstatus": SetSpec("menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 0, 0, 112, 12, 12, 16,
                            "0123456789", signs="/"),
    # The same digits on the insect's sheet (its Str and Def values), in the
    # Insectron's picture, in the insect box's and in the capture screen's, the
    # same cells as the Vs. menu's row but in palettes of their own
    # (2026-12-21; the capture's is the box's in English and Italian alone).
    "insectsheet": SetSpec("menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 1, 0, 18, 12, 12, 16,
                           "0123456789", signs="/"),
    "insectbox": SetSpec("menu\\rc\\insect_box_rc_en.pac", "ins_cap_EN.img", 1, 0, 18, 12, 12, 16,
                         "0123456789", signs="/"),
    "insectcapture": SetSpec("menu\\rc\\insect_capture_rc_en.pac", "ins_cap_EN.img", 1, 0, 18, 12, 12, 16,
                             "0123456789", signs="/"),
    # The money, slanted (the items menu).
    "money": SetSpec("menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 3, 0, 106, 14, 14, 22,
                     "0123456789", italic=True),
    # In battle: the members' HP and AP, large and small.
    "battle": SetSpec("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, 0, 83, 12, 12, 15,
                      "0123456789", italic=True),
    "battlesmall": SetSpec("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, 0, 98, 10, 10, 13,
                           "0123456789/", italic=True),
    # In battle: the damage dealt, in chrome; in digits traced from Gemini's
    # drawing of them (Rogue Letters Damage; the user, 2026-12-27).
    # The leader's panel tints the same digits yellow (the Burning Strike's
    # presses), cut 20x26 from one texel before the cell
    # (LeaderHudGaugeLevelRefresh, 0x507FF0: the count times 20).
    "damage": SetSpec("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 5, 1, 0, 20, 19, 25,
                      "0123456789/", italic=True,
                      cuts=((-1, 0, 20, 26),)),
    # After a battle: the experience and money won, and the levels (gold).
    "result": SetSpec("menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, 0, 4, 14, 14, 18,
                      "0123456789/", italic=True),
    "resultgold": SetSpec("menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, 0, 22, 14, 14, 18,
                          "0123456789", italic=True),
    # The registered mark of the memory card's messages ("PlayStation®2"): a
    # special character of the text, its picture the smaller of the two in
    # gaiji2.img (the buttons' picture, beside the fonts' pages), drawn 15x20.
    # The European text's own gaiji2.img has it in the same cell.
    "registered": SetSpec("meswin\\fontset_main_en.pak", "gaiji2.img", 0, 18, 236, 15, 15, 20, "®", ref="®"),
    # In battle: the damage over the enemies and the party (orange, the
    # party's tinted pink when drawn) and the suggestions' counter in its
    # circle, large.
    "battlebig": SetSpec("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, 0, 228, 24, 24, 28,
                         "0123456789", italic=True),
    # The registered mark where the message is in the dialogue's letters (the
    # Insectron battle's, about a Memory Card's Insectors): the larger of the
    # two (FontFindGaijiMetric takes the smaller for the system font alone).
    "registeredbig": SetSpec("meswin\\fontset_main_en.pak", "gaiji2.img", 0, 0, 234, 16, 16, 22, "Ⓡ", ref="Ⓡ"),
}


@dataclass
class PieceSet:
    name: str
    spec: SetSpec
    glyphs: list  # [Glyph], the core as the cell
    palette: int  # dq8-gfx's hash of the picture's palette
    # char -> [(width, height, hash of the RGBA, x and y of the sprite in the cell)]
    variants: dict = field(default_factory=dict)


# The place names' font (map\\caption\\common_caption.pac; the Insectron's match
# captions too): the game draws each character as a piece of its own, its cell
# CAPTION_CELL tall and its advance wide, from a page of CAPTION_COLUMNS cells a
# row. Each is a word of one letter here. The console's letters are the menus'
# words' typeface, larger and in relief. {character: (cell, advance)}, the US
# page's, which the European ones keep.
CAPTION_PACK, CAPTION_IMAGE = "map\\caption\\common_caption.pac", "common_caption.img"
CAPTION_COLUMNS, CAPTION_CELL = 13, (28, 50)
CAPTION_GLYPHS = dict(zip(
    "0123456789:\u2019ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz",
    enumerate((20, 16, 20, 18, 19, 19, 19, 19, 19, 19, 14, 10,
               24, 20, 22, 22, 20, 18, 22, 22, 12, 15, 21, 17, 24, 22, 24, 20, 24, 20, 19, 20, 21, 22, 28, 22, 21, 20,
               20, 20, 18, 20, 18, 14, 20, 18, 10, 14, 18, 12, 24, 19, 19, 19, 19, 16, 16, 16, 20, 19, 25, 20, 19, 18), 1)))
# The letters of each size's own: the menus' words' at the size that fits the
# whole alphabet, and what that font lacks or draws unlike the console. The
# digits are the battle's large ones, but the 1 and 2 (the 2 narrower) the
# menus' and the 3 the message font's, its ends cut aslant as the console's (the
# user, 2026-12-31, from a sheet of four), the 0, 2 and 3 grown to the others'
# weight against the console's (the user, 2027-01-01: the 2 stood out heavier).
CAPTION_MARKS = "relief=1.5,0.5 rim=0.75"
CAPTION_STYLE = "type=mainmenu grow=0 set=30.14,36.76,0"
CAPTION_STYLES = {
    **dict.fromkeys("456789", "type=battlebig grow=2 set=26.5,39.1,0"),
    "0": "type=battlebig grow=3 set=27,39.1,0",
    "2": "type=mainmenu grow=-2 set=27.4,36.76,0",
    "3": "type=roguemenu grow=5 set=25.6,38.7,0",
    # (Half a texel left of its fit: its piece ends at the console letter's side.)
    "s": "type=mainmenu grow=0 place=30.14,36.76,22.65,0,-0.25",
    "\u2019": "type=press grow=0 place=36,42,33.25,0,0",
    "-": "type=mainmenu grow=0 place=36,21,9.7,0,0",
    "\u201c": "type=heroscn grow=2 place=33,42,35.25,0,0",
    "\u201d": "type=heroscn grow=2 place=33,42,33.25,0,0",
    "\u201e": "type=heroscn grow=2 place=33,42,9.75,0,0",
    "\u00b0": "type=heroscn grow=2 place=22,28,23.8,0,0",
    **dict.fromkeys("\u00e2\u00df", "type=heroscn grow=2 set=30.5,38.8,0"),
    "\u00c1": "type=heroscn grow=2 place=30.5,38,38.75,0,0",
}


def caption_words(glyphs: dict) -> list:
    """The rows of WORDS for {character: (cell, advance)} of a page."""
    (w, h), columns = CAPTION_CELL, CAPTION_COLUMNS
    return [(c, cell % columns * w, cell // columns * h, advance, h,
             f"{CAPTION_MARKS} {CAPTION_STYLES.get(c, CAPTION_STYLE)}") for c, (cell, advance) in glyphs.items()]


# The words of the menus' pictures (step 3 of the menus' letters): a picture
# (pack, entry, TIM2), and per word its text and a window around it in the
# picture; the word's box is the texels with ink inside the window. The game
# draws a word as a piece holding it and nothing else (a clear background
# around it), and redraws are made for such pieces, other art two texels or
# more away kept; a word printed on a button's fill only when marked
# "button" (its fill put back under it). Typed by hand from the
# pictures: only places and words, no image. A sixth field, when there,
# holds the word's style: "i" slanted, "sc" its lower-case letters drawn
# as the typeface's small capitals (the members' names), "C=GLYPH" the
# character C drawn as the typeface's glyph GLYPH: an alternate (the names'
# J with its bar on top, which the fit alone does not pick) or C's default
# glyph where the menu font took an alternate (the story title's y with its
# tail, like the console's italic y), "shadow" a soft dark
# shadow under it instead of an edge (the battle's end: Exp, Skills),
# "shadow edge" the shadow and a dark edge as well (the Battle Recorder's
# list words),
# "band=DX,DY,BLUR,STRENGTH" a dark edge and a shadow held as given, the
# word fitted as an edged one (LEVEL UP !: a hard black band two texels
# under each letter, which the shadow's fit, a soft one, does not reach);
# with "shadow edge", the core read as a shadowed word's and only the shadow
# held (the menus' column titles, one shadow for the eight),
# "grow=N" its strokes' growth held at N eighths of a texel a side (the fit
# alone drew Acquired Items bolder than Exp and Skills beside it), "button"
# printed on a button's fill (the framed Player): the word told from the
# fill by colour (button_kind), the fill put back under the new word,
# "bar" printed on a band of colour across its whole box (the items' MAX on
# its blue bar): a row of the box opaque at both ends is the band's, and its
# texels but the word's core (bar_kind) are the band, put back under the new
# word from one end of the row to the other, "art" printed on art (the
# Revelation Flow's title on the frame's wood): its texels told from the
# art's by colour (art_kind), its box theirs, and the art put back under the
# new word, each run of the word's texels in a row filled from the art left
# and right of it, "plate" printed on a plate of the word's own colour (the
# Factory's Complete, gold on a gold oval): the word's texels told from the
# plate's by their lightness (plate_kind), and the plate put back from its
# own shading, the colour at each distance from the piece's middle, "strip"
# printed on a bar of the word's own colour, lighter along its middle than a
# plate (strip_kind), each row put back from its two ends,
# "scale=X" its letters' horizontal scale held at X (a word whose letters
# stand far apart would be stretched to them), "spaced" its size held at the
# console letters' height and its letters spread to the console word's width,
# "face=NAME" drawn with a typeface of its own design (make_table.py's
# words_NAME=: the English title of the Factory), each letter
# where the console's is (letter_runs),
# "type=NAME" fitted as any word, with another typeface (make_table.py's
# words_NAME=: the console's word is of another family than the menu font's),
# "place=EM_X,EM_Y,BASELINE,SLANT,SHIFT" its fit held whole (Word.place;
# the three Lv, High and Off hold theirs since the a, c, e, o of their font
# were straightened: no letter of theirs changed, and the fit moved),
# "thin=N" its strokes N steps thinner than fitted (Word.thin),
# "set=EM_X,EM_Y,SLANT" its size and lean held, each letter put on the
# console's (Word.held), "pens=NAME" with set=, the letters' places one from
# the next those of strokes/letters_NAME.json (Word.pens),
# "type=labels" the menus' list and column titles and the battle's SKIP:, one
# lettering on the console, small: one font for them all (Rogue Letters
# Labels, strokes/family_font.py), at one size (the SKIP: taller), each
# letter on the console's place (strokes/place_letters.py); the menus' eight
# column titles were a step bolder and had no shadow until 2026-12-22 (the
# user, from a sheet: a step thinner, with the console's soft shadow). The
# user, 2026-12-12, from a sheet of the 25
# beside the console's and the five fonts they had: the edge error a letter
# 0.43 texels before, 0.33 now; Item List and Ability List, chosen apart
# before, now as their neighbours,
# "ring=X" its dark edge X of a cell pixel wide (Word.ring),
# "shade=X" a shadowed word's dark edge at X of its full strength (Word.edge),
# "frame" printed on its frame's metal (the shop's "Shop" title): its texels
# its lilac core and those touching it, darker (frame_word), its box theirs,
# the frame put back under the new word as art's is (Word.frame),
# "balloon" printed on a balloon of its own colour (the "SHOP" over the
# shopkeeper): as "plate", its dark edge lighter (balloon_kind), the balloon
# put back by the distance from its oval's middle (Word.balloon),
# "tag" on a tag of one colour a row (the insect sheet's Larva), its window
# the tag inside its frame: each row put back in its own colour (Word.tag),
# "shape" on a flat shape it covers in part (the shop's "ALL" on a head's
# outline): put back in the colour both ends of a texel's diagonal have (the
# box wide enough to hold them), or else the shape's colour or nothing, as
# the nearest texel that is not the word's has it (Word.shape),
# "label" printed, with its dark edge, over a dark label the game draws apart
# (the Galaxy Map's planets): the edge's colour its darkest texels'
# (Word.label),
# "flat" its console letters of one colour, every row in it (Word.flat),
# "bevel" its console letters' first core row a bevel, in the row inside's
# colour (Word.bevel),
# "darkedge" its dark edge's colour the darker half of the console's edge
# texels, not their mean (Word.dark_edge),
# "block" its dark edge a square a cell pixel round each letter, and that
# block again a cell pixel right and down (Word.block),
# "relief=W,D" its console letters in relief, their sides W cell pixels wide and
# the lower and right ones D darker than the faces (Word.relief), on a clear
# background or a "shape"; "relief=W,D,L" the others L of the way to white,
# "ruled" a rule under it inside its shadow, its window ending over the rule,
# which a letter's tail may cross (Word.ruled),
# "halo", with "shadow edge", on a light glow of no colour (the Factory's
# ERROR, red on white): the glow's texels told from the letters' by colour
# (halo_texel), the letters read without them, and the glow drawn as the
# console has it, in place of a shadow (Word.halo),
# "boxed" inside a frame the game draws in the same piece, a clear texel
# from it (Word.boxed),
# "foot" its dark edge a cell pixel deeper at the letters' feet (Word.foot),
# "rim=A" its dark edge A opaque and of its darkest texels' colour, with
# relief= alone (Word.rim),
# "card" on a name card, a whole picture of a name, or of an epithet and a
# name, and nothing else (Card): every word of the picture has the mark, with
# "shadow" (the cards' own, CARD_SHADOW), and the card is drawn whole or stays
# the game's.
WORDS = [
    # The main menu's, the transporter's, the slots' and the Factory's words,
    # and the other type=mainmenu ones, are one typeface on the console, a
    # heavy grotesque squeezed across: one font here, Rogue Letters Main Menu
    # (family_font.py), each letter on the console's own place (pens=; the
    # user, 2026-12-13, from a sheet of the 41 words). Their sizes are the
    # console's own two: capitals 13 rows tall where a word of the same list
    # has a descender, 14 where none has, and the small pictures' apart; a
    # word's width is its own. Not grown (grow=0: the fit's weight read
    # fatter than the console's, the user, 2026-12-01), but the slots and
    # "Hunter's License", which the console has a step heavier.
    # The tag beside a Help card not read yet.
    ("menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 1, [("New", 142, 36, 28, 13, "i type=labels grow=1 set=10.3,11,0.18")]),
    ("menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, [
        ("Items", 0, 45, 40, 18, "flat type=mainmenu grow=0 set=16.05,18.51,0 pens=mainmenu"), ("Allies", 0, 65, 41, 18, "flat type=mainmenu grow=0 set=16.74,18.51,0 pens=mainmenu"), ("Strategy", 0, 84, 60, 20, "flat type=mainmenu grow=0 set=16.38,16.72,0 pens=mainmenu"),
        ("Revelation", 0, 105, 73, 18, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"), ("Battle Recorder", 86, 45, 86, 18, "flat type=mainmenu grow=0 set=13.07,18.51,0 pens=mainmenu"), ("Frog Log", 86, 64, 62, 20, "flat type=mainmenu grow=0 set=16.62,16.72,0 pens=mainmenu"),
        ("Factory", 86, 84, 53, 20, "flat type=mainmenu grow=0 set=15.78,16.72,0 pens=mainmenu"), ("System", 86, 104, 51, 20, "flat type=mainmenu grow=0 set=16.41,16.72,0 pens=mainmenu"), ("Settings", 172, 84, 59, 20, "flat type=mainmenu grow=0 set=16.41,16.72,0 pens=mainmenu"),
        ("Help", 172, 104, 33, 20, "flat type=mainmenu grow=0 set=16.56,16.72,0 pens=mainmenu"), ("Sold-out", 204, 64, 48, 16, "flat type=mainmenu grow=0 set=12.96,15.33,0 pens=mainmenu"), ("?", 172, 64, 20, 20, "flat type=question grow=0 set=18.0556,18.0556,0"), ("AP", 205, 2, 18, 13, "flat type=heros"),
        ("EXP", 232, 0, 24, 13, "flat type=heros"), ("HP", 238, 14, 18, 13, "flat type=heros"), ("Lv", 204, 16, 19, 16, "flat type=rogue place=15.9572,17.1080,12.1274,0,0.5"), ("AP", 238, 28, 18, 13, "flat type=heros"),
        ("Lv", 238, 42, 15, 13, "flat type=rogue place=11.7189,12.5031,10.0,0,0.25")]),
    ("menu\\rc\\transport_menu_rc_en.pac", "tp_menu_top_EN.img", 2, [
        ("Save", 0, 14, 86, 20, "flat type=mainmenu grow=0 set=16.16,18.51,0 pens=mainmenu"), ("Teleport", 0, 34, 86, 20, "flat type=mainmenu grow=0 set=15.88,16.72,0 pens=mainmenu"), ("Exchange Points", 86, 14, 86, 20, "flat type=mainmenu grow=0 set=11.84,16.72,0 pens=mainmenu"),
        ("Load", 172, 14, 84, 20, "flat type=mainmenu grow=0 set=16.37,18.51,0 pens=mainmenu"), ("Item Storage", 86, 34, 86, 20, "flat type=mainmenu grow=0 set=15.36,16.72,0 pens=mainmenu"), ("Lv", 120, 0, 18, 14, "type=rogue thin=2 place=12.5567,13.7087,10.75,0,0")]),
    # The Settings' values are the message font's letters (type=rogue).
    # Normal and Mono hold the growth they had with the strokes' letters (1):
    # left free, the fit gave the traced letters a step or two less, which
    # measures worse (Normal 0.43 against 0.34, Mono 0.21 against 0.16) and
    # reads fainter (2026-12-19). Low is at its neighbours' size, a step
    # thinner than it was (the user, 2026-12-22, from a sheet; 0.24 against
    # 0.20 at its own size).
    ("menu\\rc\\title_menu_rc_en.pac", "tp_menu_load_EN.img", 2, [
        ("Settings", 72, 0, 56, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("On", 87, 38, 25, 18, "flat shadow edge type=rogue set=14.5,15.8,0 shade=0.7"), ("High", 12, 56, 36, 19, "flat shadow edge type=rogue set=14.5,15.8,0 grow=0 place=14.5,15.8,12.3222,0,-0.375 shade=0.7"), ("Low", 75, 56, 31, 18, "flat shadow edge type=rogue set=14.5,15.8,0 grow=1 shade=0.7"),
        ("Normal", 4, 74, 52, 18, "flat shadow edge type=rogue grow=1 shade=0.7"), ("Reversed", 60, 74, 60, 18, "flat shadow edge type=rogue shade=0.7"), ("Stereo", 4, 92, 52, 18, "flat shadow edge type=rogue set=14.5,15.8,0 shade=0.7"),
        ("Mono", 68, 92, 43, 18, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7"), ("Active", 5, 110, 50, 18, "flat shadow edge type=rogue set=14.5,15.8,0 shade=0.7"), ("Off", 76, 110, 28, 18, "flat shadow edge type=rogue set=14.5,15.8,0 grow=1 place=14.5,15.8,12.7538,0,0.125 shade=0.7")]),
    ("menu\\rc\\transport_menu_rc_en.pac", "tp_menu_save_EN.img", 1, [
        ("FILE", 140, 0, 41, 19, "flat type=heroscn"), ("NEW DATA", 0, 20, 102, 19, "flat block type=rogue grow=1 set=20.4,19.2,0 pens=message"), ("Slot 1", 0, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0 pens=mainmenu"), ("Slot 2", 56, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0 pens=mainmenu")]),
    ("menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 1, [
        ("Player", 2, 0, 44, 16, "shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels"), ("Party", 5, 17, 39, 15, "shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels"),
        # The framed button with Player printed on its fill (Allies, Strategy):
        # the box is the word and its edge, the fill left and right of it. Its
        # letters are a wide Helvetica Bold's (the P 11 pixels across and 10
        # tall), traced from Gemini's drawing of them (the fit's error 0.13;
        # TeX Gyre Heros Bold's stretched across, until 2026-12-27, 0.30).
        ("Player", 19, 70, 58, 12, "button band=1,1,0.30,4.0 type=framed grow=0 set=13.8695,13.8695,0 pens=framed")]),
    ("menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 2, [
        ("Jaster", 0, 0, 64, 18, "type=party grow=0 set=18.432,19.2,0 pens=party"), ("Lilika", 76, 0, 56, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Deego", 0, 18, 60, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"), ("Jupis", 76, 18, 53, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"), ("Simon", 0, 36, 58, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"), ("Zegram", 76, 36, 73, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Kisala", 0, 54, 60, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"), ("Hooded Man", 76, 53, 75, 19, "flat type=hooded grow=0 set=18.432,19.2,0 pens=hooded"),
        ("Steve", 0, 72, 57, 18, "flat type=party grow=0 set=18.432,19.2,0 pens=party"), ("Hooded Man", 76, 71, 76, 19, "flat type=hooded grow=0 set=18.432,19.2,0 pens=hooded"),
        ("'s Weapons", 0, 90, 81, 18, "flat type=weapons grow=0 set=16.9444,16.9444,0 pens=weapons"),
        # The weapon lists' tabs (M - W, S - W: main and sub weapon), a letter a piece: Rogue Letters Tabs, the three
        # traced from one drawing of the console's (strokes/battle_font.py). The dash's size held (place=) below the
        # freest fit's: beside the console's on the same screen it stood shorter (the user, 2026-12-07).
        ("M", 1, 107, 13, 17, "flat type=tabs grow=0 set=16.6667,16.6667,0"), ("S", 15, 107, 12, 17, "flat type=tabs grow=0 set=16.6667,16.6667,0"), ("W", 27, 107, 16, 17, "flat type=tabs grow=0 set=16.6667,16.6667,0"),
        ("-", 44, 107, 8, 17, "type=heros grow=0 place=16.6,15.0,6.3,0,0"),
        ("Equipment", 152, 0, 92, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00"), ("Base", 152, 18, 92, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00"), ("Defense Status", 152, 36, 104, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00"),
        ("Ability List", 152, 53, 80, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00"), ("Equipped", 152, 72, 92, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00")]),
    ("menu\\rc\\main_menu_img_en.pac", "menu_tac_a_EN.img", 0, [
        ("Suggestion Settings", 0, 60, 128, 17, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7")]),
    # The letter icons of the text's special characters (gaiji2.img, the buttons' picture; 2026-12-25). The framed M (a
    # main weapon), S (a sub weapon) and "?", on their frames' flat dark inside ("shape"). Without a frame,
    # what the game puts after an item's name (EX) and a weapon's (+ S X Z and the Greek two), each drawn alone from its
    # 14x16 cell: Rogue Letters Icons, Suffix and Ex, traced from drawings of the console's (strokes/battle_font.py).
    # The "?" a quarter of a texel lower than its fit (place=): there its outline ran over the frame's top line.
    ("meswin\\fontset_main_en.pak", "gaiji2.img", 0, [
        ("M", 69, 129, 16, 16, "shape flat darkedge type=icons grow=0 set=19.4444,19.4444,0"),
        ("S", 91, 129, 16, 16, "shape flat darkedge type=icons grow=0 set=19.4444,19.4444,0"),
        ("?", 26, 128, 14, 18, "shape flat darkedge type=icons grow=0 set=22.2222,22.2222,0 place=22.2222,22.2222,17,0,0"),
        ("EX", 0, 148, 14, 16, "flat darkedge type=ex grow=0 set=16.6667,16.6667,0"),
        ("+", 14, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"), ("S", 28, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("X", 42, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"), ("Z", 56, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("\u03a3", 70, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"), ("\u03a9", 84, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0")]),
    # The Revelation Flow's title, printed on the wood of its frame.
    ("menu\\rc\\main_menu_img_en.pac", "menu_imgboard_EN.img", 0, [
        ("Revelation Flow", 20, 16, 156, 18, "art type=flow grow=0 set=20.1841,20.1841,0 pens=flow")]),
    ("menu\\rc\\main_menu_img_en.pac", "menu_br_a_EN.img", 0, [
        ("Hunter", 164, 0, 49, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("Name", 164, 16, 41, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("Points", 164, 32, 46, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Monster", 164, 48, 57, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("Target", 164, 64, 48, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("List", 164, 80, 29, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Total", 164, 96, 39, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("Rank", 164, 112, 37, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("Hunted", 164, 128, 51, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Quarries", 13, 129, 64, 19, "flat type=mainmenu grow=0 set=15.74,15.69,0 pens=mainmenu"), ("Hunting Record", 2, 149, 86, 19, "flat type=mainmenu grow=0 set=13.24,15.69,0 pens=mainmenu"), ("Ranking", 15, 169, 60, 19, "flat type=mainmenu grow=0 set=14.95,15.69,0 pens=mainmenu"),
        ("Hunter Points", 162, 184, 94, 19, "flat type=rogue grow=1 set=13.5,19.5,0")]),
    # Power: the traced letters a step thinner than the strokes' were (grow
    # 2, not 3), each at the console's place (pens=message, place_letters.py),
    # the user's pick by eye on a sheet of the Allies (2026-12-19).
    ("menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 3, [
        ("Power", 0, 0, 47, 16, "type=rogue grow=2 set=14.86,16.51,0 pens=message"), ("Skills", 0, 16, 40, 16, "type=heros"), ("S", 40, 16, 12, 16, "flat type=skills"), ("P", 52, 16, 12, 16, "flat type=bonus")]),
    # A weapon's Skills when they are all learned (MAX, its letters apart on
    # a blue band) and when mastered.
    ("menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 2, [
        ("MAX", 0, 48, 54, 16, "bar spaced type=heroscn"), ("MASTERED", 55, 48, 55, 16, "type=mainmenu grow=0 set=11.43,13.8,0 pens=mainmenu")]),
    ("menu\\rc\\main_menu_img_en.pac", "menu_item_sp_EN.img", 0, [
        ("Rare Items", 160, 70, 75, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"), ("Ancient Key Pieces", 0, 86, 132, 17, "shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Power of the Heart", 1, 104, 132, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7")]),
    # The story screen's title is a serif italic (a Times): drawn with Rogue
    # Letters Story (strokes/battle_font.py), its letters traced from
    # Gemini's drawing of the console's, slanted as drawn (set='s slant 0).
    ("rc\\loading2_en.img", "loading2_en.img", 0, [
        ("Story", 26, 0, 102, 27, "shadow edge type=story grow=0 set=25.2894,25.2894,0"), ("Press", 25, 41, 54, 22, "type=press ring=0.7")]),
    # The battle's end: Skills, Exp, Acquired Items and Player Bonus!, each in a face of its own, its letters
    # traced from a drawing of the console's word (strokes/battle_font.py; the user, 2026-12-17, from sheets of two
    # drawings each). Lv UP! in the main menu's letters (0.16, TeX Gyre Heros
    # Cn's 0.20), its "!" an even bar and its P squarer as the console's
    # (exclam.Straight, P.Square, family_font.py; the user, 2026-12-27; not
    # seen in the game), its edge a tenth wider so the P's hole is filled.
    ("menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, [
        ("Skills", 169, 0, 45, 22, "flat shadow type=skills grow=0 set=16.2879,16.2879,0"), ("Exp", 217, 0, 34, 24, "flat shadow type=endexp grow=0 set=16.2463,16.2463,0"),
        ("Acquired Items", 0, 64, 112, 23, "flat shadow type=acquired grow=0 set=16.5022,16.5022,0"),
        ("Player Bonus!", 56, 108, 107, 20, "bevel type=bonus grow=0 set=18.8825,18.8825,0"), ("MASTERED", 160, 22, 70, 20, "i bevel type=mainmenu grow=0 set=14.23,16.65,0 pens=mainmenu"), ("Lv", 139, 22, 21, 20, "i bevel type=heroscn"),
        ("LEVEL UP !", 97, 42, 106, 22, "type=heroslevel grow=0 pens=level set=23.6842,23.6842,0 band=0,2,0.30,4.0"), ("Lv UP!", 0, 42, 40, 15, "!=exclam.Straight P=P.Square foot ring=1.1 type=mainmenu grow=1 set=14.28,11.73,0")]),
    # The pause screen's lines are a narrow, tall bold of their own on the
    # console (a single-storey a as the game's font, but a plain cross for t,
    # a straight l, an upright e): no typeface here is it. Drawn with Rogue
    # Letters, a step bolder than drawn, the closest the user found
    # (2026-12-01: Andika's G and C were wrong, a Helvetica "very different");
    # a face of their own is still to draw.
    # The pause screen's lines are drawn with the colon before them (its
    # piece holds both, a texel apart): the colon is the word's, listed
    # before the word alone.
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        (":Continue", 122, 76, 66, 17, "type=roguemenu grow=1 set=12.0,17.7,0"), (":Go back to title", 122, 96, 112, 17, "type=roguemenu grow=1 set=12.0,17.7,0"), ("PAUSE", 188, 236, 68, 20, "type=pause grow=0 set=21.732,21.732,0"),
        ("Continue", 127, 76, 61, 17, "type=roguemenu grow=1 set=12.0,17.7,0"), ("Go back to title", 127, 96, 107, 17, "type=roguemenu grow=1 set=12.0,17.7,0"), ("AP", 215, 197, 20, 13, "type=heros set=11.2,12.24,0.14 grow=0"),
        ("HP", 237, 197, 18, 13, "type=heros set=11.2,12.24,0.14 grow=0"), ("SKIP:", 216, 209, 40, 16, "flat type=labels set=12.5,15.2,0 pens=labels"),
        # The battle's "Suggestions" balloon: on its panel, a texel of it
        # round the word (the frame's curl, kept, then stands apart from the S).
        # Its letters traced from Gemini's drawing (2026-12-10; the fit's error
        # 0.21, TeX Gyre Heros Condensed Bold's 0.30); its e, S and s from
        # our other fonts (the user, 2026-12-29).
        ("Suggestions", 52, 177, 60, 17, "panel type=suggestions grow=0 pens=suggestions set=17.334,17.334,0")]),
    # The pause screen's "START button": two words of the battle's picture.
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, [
        ("button", 144, 142, 42, 16, "flat type=mainmenu grow=0 set=14.23,14.99,0 pens=mainmenu"), ("START", 144, 158, 38, 17, "flat type=mainmenu grow=0 set=13.38,15.9,0 pens=mainmenu"),
        # A scene's pause screen: ":Skip", set as ":Continue" is.
        (":Skip", 196, 20, 37, 18, "flat type=roguemenu grow=1 set=12.0,17.7,0"),
        # The battle's "SKIP: L3 button", beside the analog stick's drawing.
        ("L3", 0, 0, 17, 16, "flat type=l3 grow=0 set=16.6667,16.6667,0 pens=l3")]),
    # The title screen's choices (the same picture in the TGS demo's pack),
    # in capitals of their own design (Rogue Letters Title). Only the
    # trade show demo shows "Press the START button", in the choices' place
    # (IsTgsDemoBuild, 0x207F20: always 0 in this game).
    ("menu\\rc\\title_menu_rc_en.pac", "rogue_title_b_EN.img", 0, [
        ("NEW GAME", 20, 0, 104, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"), ("CONTINUE", 19, 16, 105, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("OPTIONS", 26, 32, 91, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"), ("INSECTRON", 13, 48, 116, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("Press the START button", 140, 0, 187, 17, "type=pressstart grow=1 set=19.6581,19.6581,0 pens=pressstart")]),
    # The Factory's commands and its materials' kinds. The game draws each
    # command from an 86x20 piece: Run's R starts two columns before its
    # piece (its dark edge, under User's Manual's button bracket), so User's
    # Manual's box takes those two columns and Run's starts after them. Its
    # apostrophe straight, as the console's (the fit took the curly one).
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Blueprints", 0, 0, 80, 20, "flat type=mainmenu grow=0 set=16.25,16.72,0 pens=mainmenu"), ("Place", 84, 0, 42, 20, "flat type=mainmenu grow=0 set=15.28,18.51,0 pens=mainmenu"), ("Move", 170, 0, 42, 20, "flat type=mainmenu grow=0 set=16.59,18.51,0 pens=mainmenu"),
        ("Remove", 254, 0, 58, 20, "flat type=mainmenu grow=0 set=16.05,18.51,0 pens=mainmenu"), ("Set Material", 0, 20, 85, 19, "flat type=mainmenu grow=0 set=16.6,18.51,0 pens=mainmenu"),
        ("User's Manual", 86, 20, 86, 19, "flat type=mainmenu grow=0 set=13.94,18.51,0 pens=mainmenu"),
        ("Run", 172, 20, 30, 19, "flat type=mainmenu grow=0 set=15.49,18.51,0 pens=mainmenu"), ("Go Back", 254, 20, 61, 19, "flat type=mainmenu grow=0 set=16.28,18.51,0 pens=mainmenu"), ("Metal", 0, 213, 43, 21, "flat type=mainmenu grow=0 set=18,17.4,0 pens=mainmenu"),
        ("Mecha", 51, 213, 46, 21, "flat type=mainmenu grow=0 set=16.15,17.4,0 pens=mainmenu"), ("Circuit", 103, 213, 47, 21, "flat type=mainmenu grow=0 set=15.51,17.4,0 pens=mainmenu"), ("Gem", 155, 213, 36, 21, "flat type=mainmenu grow=0 set=17.06,17.4,0 pens=mainmenu"),
        ("Alchemy", 206, 213, 54, 21, "flat type=mainmenu grow=0 set=14.3,17.4,0 pens=mainmenu")]),
    # The Factory's title, printed on its frame's metal, in letters of their
    # own design (Rogue Letters Factory, strokes/), as heavy as they were
    # fitted (the word's fit took a step thinner, lighter than the console's).
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 5, [
        ("Factory", 50, 16, 106, 22, "art face=factory grow=0")]),
    # The battle's end: a weapon's Skills all learned (MAX on its blue band,
    # as the items screen's).
    ("menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, [
        ("MAX", 84, 85, 64, 16, "bar spaced type=heroscn")]),
    # A Blueprint's plans all met: gold letters on the gold oval they light
    # (the oval's rim outside the window). The message font's letters, as
    # the screen's text around it ("Plans", "Use this production plan?").
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Complete", 254, 50, 71, 18, "plate type=rogue")]),
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Success!", 70, 86, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=60.4,57.1,0.16 pens=mainmenu"),
        ("Failure...", 70, 150, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=60.4,57.1,0.16 pens=mainmenu")]),
    # What the Factory shows as making an item fails (FactoryProducePollResult,
    # its layout's node 140): red letters in relief on a white glow.
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 0, [
        ("ERROR", 60, 0, 136, 36, "relief=1,0.44,0.25 halo shadow edge ring=0.4 type=mainmenu grow=0 set=40.8,32.4,0 pens=mainmenu")]),
    # The Factory's button after a production, its Press inside the frame.
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 7, [
        ("Press", 79, 7, 46, 18, "shape type=press grow=0 set=17.21,17.58,0")]),
    # The same button under a Help card.
    ("menu\\rc\\main_menu_img_en.pac", "menu_sys_EN.img", 3, [
        ("Press", 79, 7, 46, 18, "shape type=press grow=0 set=17.21,17.58,0")]),
    # A Blueprint not yet met: grey letters on a slate box, as a button's
    # (the box's pale frame outside the window).
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 2, [
        ("Incomplete", 21, 2, 84, 20, "button I=I.Bar type=rogue set=14.7,18.7,0"),
        # The same bar once met, gold.
        ("Complete", 32, 26, 64, 20, "strip type=rogue grow=1 set=14.7,18.7,0 pens=message")]),
    # A material kind not found yet, after the kinds' names and as they are.
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("? ? ?", 261, 213, 47, 21, "type=questions grow=0 set=18.0556,18.0556,0 pens=questions")]),
    # The Factory running: green letters inside a green frame (outside the
    # window, in the same piece), a shadow right of and under them, as dark as the
    # console's since 2026-12-27 (the user, of a sheet: a band, its edge at
    # 0.8; the colours' difference from the console's 13.5, 19.5 before).
    ("menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("OPERATING", 6, 47, 146, 31, "boxed shadow edge band=2,2,0.70,4.0 shade=0.8 type=operating grow=0 set=37.7956,37.7956,0")]),
    # The battle's words (2026-12-09). WARNING!! and ATTACK!: faces of their
    # own (strokes/battle_font.py), their letters traced from drawings of
    # the console's words (ATTACK!'s Gemini's, 2026-12-16; WARNING!!'s Gemini
    # 3 Pro Image's, 2026-12-17). ATTACK!'s at the size of its file (set=)
    # and where its file puts them (pens=). WARNING!!'s centred on the
    # console's, at the size that puts their tops and feet on the console's
    # rows 1 and 21 (set=28.26: the tracing fitted the drawing's G, which
    # passed the others' top and foot, to the console's height, so its
    # letters came out a third of a texel short; the fit's error 0.142 at
    # the earlier set=27.7778, 0.125 now), at the weight they were drawn
    # (grow=0), with
    # a hard shadow and a whole dark edge a pixel and a half wide (the user
    # picked it, "E", from a sheet of edges beside the console's: band= with
    # the measured offset, ring=1.5).
    # The slanted ones, the Burning Strike's Miss!, Hits!, Damage and
    # PERFECT! (every press on time), the battle's No Damage and the attack
    # chain's PUSH!!: one font, each letter drawn once (Rogue Letters Battle,
    # strokes/family_font.py), each word's size and lean its own, measured on
    # the console's pixels, its strokes one or two steps thinner (the user,
    # 2026-12-12, of the sheet beside the console's and the font each had:
    # "certo"; of PUSH!!'s S, the round one of Miss! at the capitals' height:
    # "B"). Miss!'s edge is a hair wider (ring=1.65) and the i of Miss! and
    # Hits! an eighth of a texel nearer the letter before it than measured:
    # their stems run alongside, and the background showed between the two
    # edges as a thread. CHALLENGE! and the heading Abilities: faces of their
    # own (strokes/battle_font.py), their letters traced from drawings of the
    # console's (2026-12-17 and 18; CHALLENGE!'s "!" since 2026-12-28 from the
    # drawing of SFIDA!, the console's narrowing less than TeX Gyre Heros
    # Condensed Bold's, the user); earlier that typeface as it is, about as near the
    # console's as a font of their own then (0.22 and 0.20 texels against 0.19
    # and 0.18; the same sheet, the same yes).
    # Edge E on all but
    # PUSH!!, whose edge was left as it was (the user: "a firme faz mais
    # sentido"). STATUS, over the battle menu's status balloon: a face of its
    # own, its letters traced from a sharp drawing of the console's word
    # (strokes/trace_word.py: Gemini's, which the user found closer than
    # letters moved; 2026-12-10, the fit's error 0.15, TeX Gyre Heros Bold's
    # 0.28), held lower than drawn (set='s 11.4 down, 12.5 across: the
    # user, "a altura das letras do gemini está incorreta"; its light
    # letters then rows 2 to 10, as the console's), its edge as it was.
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, [
        ("Abilities", 0, 21, 68, 19, "shadow edge type=abilities grow=0 set=19.1903,19.1903,0 band=1,2,0.30,4.0 ring=1.5"), ("No Damage", 24, 40, 66, 20, "i shadow edge type=battle grow=-2 set=17.13,17.96,0.10 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("ATTACK!", 196, 38, 60, 23, "shadow edge type=attack grow=0 pens=attack set=25,25,0 band=1,1,0.30,4.0 ring=1.5"), ("STATUS", 63, 214, 56, 13, "shadow edge type=status grow=0 pens=status set=12.5,11.4,0 band=1,1,0.30,4.0 ring=1.5"),
        ("WARNING!!", 120, 202, 134, 26, "shadow edge bevel type=warning grow=0 set=28.26,28.26,0 band=2,2,0.30,4.0 ring=1.5"),
        ("Miss", 121, 90, 31, 18, "shadow edge type=battle grow=-2 set=16.44,16.44,0.11 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 5, [
        ("Miss!", 92, 84, 72, 32, "i shadow edge !=exclam.Straight type=battle grow=-2 set=31.54,36.88,0.25 pens=battle band=1,2,0.30,4.0 ring=1.65"),
        ("CHALLENGE!", 54, 25, 148, 26, "shadow edge bevel type=challenge grow=1 set=25.2,26.85,0 band=1,2,0.30,4.0 ring=1.5"),
        ("PERFECT!", 64, 52, 128, 31, "i shadow edge !=exclam.Straight type=battle grow=-2 set=31.84,37.06,0.27 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("chn\\common.pac", "common.img", 1, [
        ("Hits!", 0, 0, 47, 22, "i shadow edge type=battle grow=-1 set=21.44,23.59,0.12 pens=battle band=1,2,0.30,4.0 ring=1.5"), ("Damage", 0, 26, 70, 26, "i shadow edge type=battle grow=-1 set=23.87,24.05,0.12 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("chn\\common.pac", "common.img", 0, [
        ("PUSH!!", 24, 34, 58, 20, "i shadow edge bevel type=battle grow=-2 set=21.04,16.8,0.28 pens=battle shade=0.7")]),
    # The defeat's GAME OVER: its own picture, the whole screen, black with the
    # word in the middle (drawn as one sprite, first red, then lilac, then
    # blue: the game tints it); the box is the word's and its glow's, a texel
    # round them. Its letters traced from Gemini's drawing (2026-12-10), each
    # centred on the console's letter, not at the drawing's places (no
    # pens=): the drawing's GAME stood two or three texels tighter (the fit's
    # error 0.74 at its places, 0.25 so; TeX Gyre Heros Regular's 0.45).
    ("event\\ev00\\ev00_gameover\\ga_last.img", "ga_last.img", 0, [
        ("GAME OVER", 120, 212, 273, 26, "screen type=gameover grow=0 set=27.3569,27.3569,0")]),
    # The shop's words, each drawn with the typeface of its family on the
    # console (2026-12-10, the fit's error beside the other typefaces'):
    # the Buy and Sell buttons the main menu's (0.16, 0.18), held a step
    # thinner as those are; the dimmed Sell a condensed Helvetica (0.20);
    # the list's Item List, Stock and Price the column headings', with their
    # letters (Rogue Letters Labels). The headings (Buy) and (Sell), and the
    # title Shop below: the same letters larger, the h and the l no taller
    # than the capitals there (h.Low, l.Low). Until 2026-12-12 each had a font
    # of its own, traced from a drawing (the user, of one letter drawn for each
    # word: "nao ter uma letra diferente para cada palavra"; of the sheet of
    # both: "sim"): the edge error, place_letters.py's, 0.25 and 0.22 (the
    # letters free, 0.22 and 0.21; their own fonts' 0.21 and 0.25).
    ("menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 4, [
        ("Buy", 0, 0, 30, 21, "flat type=mainmenu grow=0 set=17.05,19.6,0 pens=mainmenu"), ("Sell", 0, 23, 30, 20, "flat type=mainmenu grow=0 set=16.05,21.15,0 pens=mainmenu")]),
    ("menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("(Buy)", 159, 156, 48, 24, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=17.4,20,0 pens=labels shade=0.7"), ("(Sell)", 208, 156, 47, 24, "flat shadow edge band=1,2,0.80,0.001 l=l.Low type=labels grow=0 set=17.4,20,0 pens=labels shade=0.7"),
        ("Sell", 70, 180, 28, 16, "flat type=sell grow=0 set=16.6667,16.6667,0 pens=sell"), ("Item List", 98, 180, 62, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00"),
        ("Stock", 174, 180, 42, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00"), ("Price", 216, 180, 38, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels band=1,1,1.10,1.00")]),
    # The battle's "Down..." over a fallen member's portrait, slanted, red:
    # its letters traced from Gemini's drawing of the console's, at their
    # places in the drawing (2026-12-10: the fit's error 0.18; Rogue Letters
    # Menu, the closest of our typefaces, 0.27; the letters each centred on
    # the console's, 0.50).
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("Down...", 95, 223, 78, 29, "relief=1,0.45,0.10 type=down grow=0 pens=down set=31.0432,31.0432,0")]),
    # The shop's title "Shop", printed on the frame's metal beside "(Buy)"
    # and "(Sell)" and of their typeface on the console, at their size: the
    # edge error 0.23 (its own font's, until 2026-12-12, 0.20; TeX Gyre Heros
    # Bold 0.26, Rogue Letters Main Menu 0.30). The three without the console's
    # soft shadow, a stain on the frame's light band (the user, 2026-12-28).
    # (Its strength is 0.001: at 0 the edge's own, shade=, is not applied.)
    ("menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("Shop", 44, 15, 52, 23, "frame band=1,2,0.80,0.001 h=h.Low type=labels grow=0 set=17.4,20,0 pens=labels shade=0.7")]),
    # The balloon "SHOP" over the shopkeeper: its letters traced from
    # Gemini's third drawing (the agent Gemini 4 Neon XHigh, told the
    # console's letters are embossed and to draw them solid, the S's spine
    # slanting; 2026-12-10). The console's are a light rim round a darker
    # middle, which the first two drawings took for outline letters (0.005
    # and 0.46 of its fill) and the first's traced S for a 5 (a flat
    # middle bar). Fitted freely: the error 0.30 (TeX Gyre Heros Condensed
    # Bold 0.39, narrowed for room between the letters 0.42), the gaps two
    # pixels each (the user, of Heros Cn's: "um pouquinho mais de espaço
    # entre as letras"; its were 1.5, 1.75 and 1.5).
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("SHOP", 205, 263, 41, 16, "balloon type=shop")]),
    # The shop's infinity sign (the stock of what never runs out), beside
    # the main menu's Sold-out: two round rings crossing on the console,
    # traced from Gemini's drawing of it into Rogue Letters Infinity (two O's
    # of Rogue Letters Menu, a gap between them, were "só duas bolas", the
    # user, 2026-12-10; a typeface's infinity sign is flatter, its holes
    # drops; two rings drawn in code stood until 2026-12-17).
    ("menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, [
        ("\u221e", 202, 47, 30, 18, "flat type=infinity grow=0 pens=infinity set=16.6667,16.6667,0")]),
    # The battle's lines still in the console's pixels (2026-12-12): the
    # camera's height (CAMERA: HIGH, CAMERA: LOW) and the lock's, in the
    # menus' titles' letters (Rogue Letters Labels) at SKIP:'s tall narrow
    # cut; the tactics list's title, on its dark plate, in the messages'. The
    # camera's and the lock's with a hard shadow a texel right and down under
    # their dark edge, as the console's (band=; the user, 2026-12-18, from a
    # sheet of three shadows beside the console's: the hard one).
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("CAMERA:", 80, 297, 77, 17, "band=1,1,0.30,4.0 :=colon.High type=labels grow=1 set=13.8,16.9,0 pens=labels"), ("HIGH", 157, 297, 40, 17, "band=1,1,0.30,4.0 type=labels grow=1 set=13.8,16.9,0 pens=labels"),
        ("LOW", 198, 297, 41, 17, "band=1,1,0.30,4.0 type=labels grow=1 set=13.8,16.9,0 pens=labels"), ("AUTO Lock-On", 80, 280, 110, 17, "band=1,1,0.30,4.0 type=labels grow=0 set=13.8,15.9,0 pens=labels"),
        ("Team Command", 11, 258, 84, 16, "panel type=rogue grow=1 set=10.9,18.9,0 pens=menu")]),
    # The shop's words still in the console's pixels (2026-12-12): "(In
    # Development)" and "(Coming Soon)", at one size, in the game text's
    # letters (each letter free, the edge error 0.19 and 0.31, Rogue Letters
    # Main Menu's 0.27 and 0.32), with the plain I of the Factory's
    # "Incomplete"; and "Hunter's License" in the main menu's, as Buy and
    # Sell (no screen was found to draw it: an item that needs the license
    # shows its card, "You need a Platinum License." in plain text), its
    # shadow the console's hard one, a texel right and down (2026-12-27). And the
    # "ALL" of the item everyone can equip, on a head's outline, partly off it
    # ("shape", 2026-12-22), in the main menu's too (the edge error 0.16).
    ("menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("(In Development)", 32, 216, 106, 20, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=11.7,15.4,0 pens=menu"),
        ("(Coming Soon)", 44, 236, 94, 20, "flat shadow edge type=roguemenu grow=1 set=11.7,15.4,0 pens=menu")]),
    ("menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 2, [
        ("Hunter's License", 168, 37, 88, 19, "type=mainmenu grow=1 set=11.5,16.4,0 pens=mainmenu band=1,1,0.30,4.0"),
        ("ALL", 126, 21, 25, 16, "shape flat type=mainmenu grow=-1 set=15.1,18.83,0 pens=mainmenu")]),
    # The Galaxy Map's planets (2026-12-13), at one size, and its title,
    # which the console has a step thinner: the main menu's typeface on the
    # planets (the edge error 0.22 of a texel), and the title in it too, for
    # one lettering on the screen (0.26; TeX Gyre Heros Condensed 0.23).
    ("menu\\rc\\spacewarp_rc_en.pac", "g_map_b_EN.img", 1, [
        ("Rosa", 0, 257, 32, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"), ("Rose Nebula", 100, 257, 70, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Juraika", 0, 275, 44, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"), ("Zerard", 100, 275, 44, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Vedan", 0, 293, 40, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"), ("Mariglenn", 100, 293, 54, 17, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Ghost Ship", 0, 311, 62, 17, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"), ("Alistia", 100, 311, 40, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Galaxy Map", 40, 330, 88, 21, "flat shadow type=mainmenu grow=-1 set=16.5,16,0 pens=mainmenu")]),
    # The name cards (2026-12-13): the bosses', then the area masters', each a
    # whole picture a scene shows as they come in.
    ("event\\boss_name\\en\\04110boss_en.img", "04110boss_en.img", 0, [
        ("Rosencaster", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\05030boss_en.img", "05030boss_en.img", 0, [
        ("Max", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\06040boss_en.img", "06040boss_en.img", 0, [
        ("Morarty Clan", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\08010boss_en.img", "08010boss_en.img", 0, [
        ("Longardian Soldier", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\08100boss_en.img", "08100boss_en.img", 0, [
        ("Dark Gigants", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\09060boss_en.img", "09060boss_en.img", 0, [
        ("Beast Seed", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e001_bn_en.img", "e001_bn_en.img", 0, [
        ("Mark VIII Salamander", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e002_bn_en.img", "e002_bn_en.img", 0, [
        ("Giants", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e003_bn_en.img", "e003_bn_en.img", 0, [
        ("Mud Whooper", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e004_bn_en.img", "e004_bn_en.img", 0, [
        ("Individer", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e005_bn_en.img", "e005_bn_en.img", 0, [
        ("Rosencaster", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e006_bn_en.img", "e006_bn_en.img", 0, [
        ("Jupis Robot", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e006a_bn_en.img", "e006a_bn_en.img", 0, [
        ("Jupis Robot DX", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e007_bn_en.img", "e007_bn_en.img", 0, [
        ("Early Model Drill Rig", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e009_bn_en.img", "e009_bn_en.img", 0, [
        ("Attack Walkers", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e011_bn_en.img", "e011_bn_en.img", 0, [
        ("Phantom Logan", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e012_bn_en.img", "e012_bn_en.img", 0, [
        ("Phantom Gazel", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e013_bn_en.img", "e013_bn_en.img", 0, [
        ("Seed", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e015_bn_en.img", "e015_bn_en.img", 0, [
        ("Ragnar", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e016_bn_en.img", "e016_bn_en.img", 0, [
        ("Sand Kraken", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e017_bn_en.img", "e017_bn_en.img", 0, [
        ("Johanna", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e018_bn_en.img", "e018_bn_en.img", 0, [
        ("Beast Albioth", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e019a_bn_en.img", "e019a_bn_en.img", 0, [
        ("Mother", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e021_bn_en.img", "e021_bn_en.img", 0, [
        ("Arabis", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e022_bn_en.img", "e022_bn_en.img", 0, [
        ("Mad Witch", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e023_bn_en.img", "e023_bn_en.img", 0, [
        ("The Jungle Master", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Beast Leone", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e025_bn_en.img", "e025_bn_en.img", 0, [
        ("Demon Battleship", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e033_bn_en.img", "e033_bn_en.img", 0, [
        ("Arabis", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e035_bn_en.img", "e035_bn_en.img", 0, [
        ("Gale", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e064_bn_en.img", "e064_bn_en.img", 0, [
        ("Ganymedis", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\boss_name\\en\\e435boss_en.img", "e435boss_en.img", 0, [
        ("Assault Walkers", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e232_en.img", "e232_en.img", 0, [
        ("The Winged Traveler", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Brutish Hawk", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e233_en.img", "e233_en.img", 0, [
        ("The Rogue Pirates", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Lil' Devils", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e234_en.img", "e234_en.img", 0, [
        ("The Shapeless Assassin", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Megalomantis", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e235_en.img", "e235_en.img", 0, [
        ("The Desert Idol", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Demonlord Ronfaoh", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e236_en.img", "e236_en.img", 0, [
        ("The Fallen Monarch", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Winged Garuda VII", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e237_en.img", "e237_en.img", 0, [
        ("The Steel Shipwright", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Strike Ogre", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e238boss_en.img", "e238boss_en.img", 0, [
        ("The Wayward Phantasm", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Dark Messiah", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e240_en.img", "e240_en.img", 0, [
        ("The Tower Predator", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Lepognon Mammoth", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e241_en.img", "e241_en.img", 0, [
        ("The Tomb Guardian", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Flabbergazer", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e242_en.img", "e242_en.img", 0, [
        ("The Voracious Wanderer", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Hammerhead", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e243_en.img", "e243_en.img", 0, [
        ("The Cave Bandit", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Paul the Ripper", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e244_en.img", "e244_en.img", 0, [
        ("The Sin-Steeped Drifter", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tengulsam", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e245_en.img", "e245_en.img", 0, [
        ("The Ancient Fairy", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Kemkul Muk", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e246_en.img", "e246_en.img", 0, [
        ("The Rock 'n' Roller", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Burning Tortoise", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e247_en.img", "e247_en.img", 0, [
        ("The Envoy From On High", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Sacred Thunder Dragon", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e248_en.img", "e248_en.img", 0, [
        ("The Labyrinth Terror", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Pandora", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e249_en.img", "e249_en.img", 0, [
        ("The Rumored Ladyhunter", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuski", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e250_en.img", "e250_en.img", 0, [
        ("The Tower Matador", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("King Raiden", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e495_en.img", "e495_en.img", 0, [
        ("The Seaside Terror", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Skeldon", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("event\\area_master_name\\en\\e496_en.img", "e496_en.img", 0, [
        ("The Ferry to the Underworld", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Oedious's Vessel", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    # The Insectron's words (2026-12-14): its Vs. menu's titles, the menus'
    # titles' typeface twice as large, at one size but the first (the edge
    # error 0.18 to 0.23 of a texel), each drawn in a piece as wide as the
    # picture, over a shadow a texel right and two down; Load and Save (0.14
    # to 0.17) in the main menu's; the insect's sheet, in two pictures alike
    # but for their palettes, in Rogue Letters Insect, one drawing of its ten
    # words (2026-12-20). The sheet's HP and EXP
    # are in the main menu's too (0.10 and 0.11, 2026-12-27), at one size.
    # The Vs. menu's panel of an insect (View team) has
    # an HP of its own, beside its digits (insectstatus), at the sheet's HP's
    # size, a step heavier (0.09, TeX Gyre Heros's 0.20; 2026-12-27). And the
    # Frog Log's title over a member's weapons,
    # Combine List.
    ("menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 2, [
        ("Insectron", 0, 89, 160, 26, "flat type=labels grow=-1 set=34.8,28.1,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("2-Player Battle", 0, 116, 184, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"), ("Password Battle", 0, 144, 196, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Watch Battle", 0, 172, 156, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"), ("Registration", 0, 200, 145, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Register from password", 0, 228, 282, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"), ("Register from save data", 0, 256, 282, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("View registered team", 0, 284, 254, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"), ("Delete registered team", 0, 312, 270, 27, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Battle Start!!", 0, 62, 164, 26, "relief=1,0.46 ring=1.2 type=mainmenu grow=0 set=28.6,23.1,0 pens=mainmenu"),
        ("Load", 0, 340, 40, 20, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"), ("Save", 83, 340, 38, 20, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        # The load panel's title: 1P or 2P, then the Load above (InsectVsLoadPanelLayout, the layout's node 35010).
        ("1P", 0, 360, 26, 20, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"), ("2P", 26, 360, 26, 20, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu")]),
    ("menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 0, [
        ("Load", 172, 33, 40, 18, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("Str", 216, 89, 28, 17, "flat darkedge type=insect grow=-1 set=14.64,16.74,0 pens=insect"), ("Def", 216, 109, 30, 17, "flat darkedge type=insect grow=-1 set=15.94,17.27,0 pens=insect"),
        ("HP", 132, 112, 24, 16, "flat type=mainmenu grow=-1 set=16.81,16.25,0 pens=mainmenu")]),
    ("menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 4, [
        ("Not enough free space.", 18, 92, 188, 21, "shape flat block type=rogue grow=2 set=15.4,19.8,0 pens=message")]),
    ("menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 1, [
        # In place of an unknown enemy's numbers (InsectBattleParamWindowLayout, 0x4F3620). Narrower than its fit
        # (16.8) and a quarter of a texel right (place=): the game shows about 11 of its cell's 12 columns, and cut the edge.
        ("?", 60, 0, 12, 16, "flat darkedge type=names grow=1 set=15.5,13.9,0 place=15.5,13.9,11.1875,0,0.25"),
        # The game draws EXP from column 27, inside its dark edge: its window starts there.
        ("HP", 0, 174, 24, 16, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"), ("EXP", 27, 174, 34, 16, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("Str", 0, 54, 24, 16, "flat darkedge type=insect grow=-1 set=14.64,16.74,0 pens=insect"), ("Def", 50, 54, 30, 16, "flat darkedge type=insect grow=-1 set=15.94,17.27,0 pens=insect"),
        ("Resistance", 127, 156, 78, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Knockback", 0, 257, 64, 18, "flat darkedge type=insect grow=-1 set=16.95,17.82,0 pens=insect"), ("Confusion", 64, 257, 60, 18, "flat darkedge type=insect grow=-1 set=15.00,17.89,0 pens=insect"),
        ("Cut", 128, 257, 24, 17, "flat darkedge type=insect grow=-1 set=14.48,17.72,0 pens=insect"), ("Explosion", 190, 257, 60, 19, "flat darkedge type=insect grow=-1 set=16.61,17.69,0 pens=insect"),
        ("Throw", 0, 277, 42, 17, "flat darkedge type=insect grow=-1 set=17.25,16.95,0 pens=insect"), ("Poison", 64, 277, 42, 17, "flat darkedge type=insect grow=-1 set=16.61,17.73,0 pens=insect"),
        # Between the two sides' names in the Insectron battle: gold letters in
        # relief on a see-through dark diamond, traced from Gemini's drawing
        # (the user, 2026-12-27), a step heavier than drawn: the drawing is of
        # the lit faces alone (the fit's error 0.13, 0.33 as drawn).
        ("VS", 219, 218, 34, 25, "relief=1.5,0.49 shape type=versus grow=4 set=26.2,27.09,0"),
        ("Condition:", 16, 33, 68, 18, "flat darkedge type=insect grow=-1 set=15.67,15.53,0 pens=insect"), ("Satiety", 84, 33, 48, 19, "flat darkedge type=insect grow=-1 set=15.46,15.43,0 pens=insect"),
        ("Adult", 138, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"), ("Larva", 180, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"),
        ("Thinking...", 22, 99, 78, 22, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"), ("Thinking...", 22, 297, 78, 22, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message")]),
    ("menu\\rc\\insect_vs_load_rc_en.pac", "insect_vs_load_EN.img", 4, [
        ("NEW DATA", 0, 20, 102, 19, "flat block type=rogue grow=1 set=20.4,19.2,0 pens=message")]),
    ("menu\\rc\\insect_vs_pw_rc_en.pac", "insect_vs_pw_EN.img", 4, [
        ("NEW DATA", 0, 20, 102, 19, "flat block type=rogue grow=1 set=20.4,19.2,0 pens=message")]),
    ("menu\\rc\\seventh_mystery_rc_en.pac", "think_circle_EN.img", 0, [
        ("SEVENTH", 0, 0, 96, 24, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,24.6,0 pens=mainmenu"), ("MYSTERY", 0, 24, 96, 24, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,24.6,0 pens=mainmenu")]),
    ("menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 2, [
        # The game draws the results from rows 64, 128, 256 and 320, 62 rows
        # each: a word's window starts there, not on the shadow's row above.
        ("BATTLE START", 0, 0, 384, 48, "relief=3,0.46 ruled shadow edge type=mainmenu grow=0 set=51.4,49.5,0.155 pens=mainmenu"),
        ("YOU WIN!", 60, 62, 270, 50, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"), ("YOU LOSE...", 60, 128, 270, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("1P WINS!", 60, 256, 270, 48, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"), ("2P WINS!", 60, 320, 270, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        # The same turns, small and upright on a light glow, at the battle's top. Each
        # window is the piece the game shows (InsectBattleMenuEndTurn, 0x4FDA60).
        ("PLAYER'S TURN", 0, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=17,17,0 pens=mainmenu"),
        ("ENEMY'S TURN", 126, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=17,17,0 pens=mainmenu"),
        ("PLAYER 1'S TURN", 0, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=15,17,0 pens=mainmenu"),
        ("PLAYER 2'S TURN", 126, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=15,17,0 pens=mainmenu")]),
    ("menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 3, [
        ("PLAYER'S TURN", 0, 0, 256, 32, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=32.9,30.8,0.16 pens=mainmenu"), ("ENEMY'S TURN", 0, 32, 256, 32, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=32.9,30.8,0.16 pens=mainmenu"),
        ("PLAYER 1'S TURN", 0, 64, 256, 32, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=32.9,30.8,0.16 pens=mainmenu"), ("PLAYER 2'S TURN", 0, 96, 256, 32, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=32.9,30.8,0.16 pens=mainmenu")]),
    ("menu\\rc\\insect_box_rc_en.pac", "ins_cap_EN.img", 1, [
        # The game draws EXP from column 27, inside its dark edge: its window starts there.
        ("HP", 0, 174, 24, 16, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"), ("EXP", 27, 174, 34, 16, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("Str", 0, 54, 24, 16, "flat darkedge type=insect grow=-1 set=14.64,16.74,0 pens=insect"), ("Def", 50, 54, 30, 16, "flat darkedge type=insect grow=-1 set=15.94,17.27,0 pens=insect"),
        ("Resistance", 127, 156, 78, 18, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Knockback", 0, 257, 64, 18, "flat darkedge type=insect grow=-1 set=16.95,17.82,0 pens=insect"), ("Confusion", 64, 257, 60, 18, "flat darkedge type=insect grow=-1 set=15.00,17.89,0 pens=insect"),
        ("Cut", 128, 257, 24, 17, "flat darkedge type=insect grow=-1 set=14.48,17.72,0 pens=insect"), ("Explosion", 190, 257, 60, 19, "flat darkedge type=insect grow=-1 set=16.61,17.69,0 pens=insect"),
        ("Throw", 0, 277, 42, 17, "flat darkedge type=insect grow=-1 set=17.25,16.95,0 pens=insect"), ("Poison", 64, 277, 42, 17, "flat darkedge type=insect grow=-1 set=16.61,17.73,0 pens=insect"),
        ("Condition:", 16, 33, 68, 18, "flat darkedge type=insect grow=-1 set=15.67,15.53,0 pens=insect"), ("Satiety", 84, 33, 48, 19, "flat darkedge type=insect grow=-1 set=15.46,15.43,0 pens=insect"),
        ("Adult", 138, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"), ("Larva", 180, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"),
        ("Now thinking...", 4, 99, 110, 22, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"), ("Now thinking...", 4, 297, 110, 22, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message")]),
    ("menu\\rc\\main_menu_img_en.pac", "menu_sys_EN.img", 0, [
        ("Combine List", 0, 112, 122, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7")]),
    # The battle's BOSS, under its life bar: its window without the ring's
    # last column, at its left (2026-12-27).
    ("menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("BOSS", 29, 295, 32, 14, "i boxed type=mainmenu grow=0 set=13.6,14.4,0.12 pens=mainmenu")]),
    # The field's compass: the console's edge is two texels wide (ring=2).
    # The S is the main menu's too, picked by the user although the
    # Insectron's fits a little closer (2026-12-31).
    ("rc\\compass.chr", "compass.img", 2, [
        ("N", 0, 0, 32, 32, "flat darkedge ring=2 type=mainmenu grow=1 set=18,15.5,0"), ("S", 32, 0, 32, 32, "flat darkedge ring=2 type=mainmenu grow=0 set=21.75,15.5,0"),
        ("W", 0, 32, 32, 32, "flat darkedge ring=2 type=mainmenu grow=1 set=19.25,15.5,0"), ("E", 32, 32, 32, 32, "flat darkedge ring=2 type=mainmenu grow=0 set=22.5,15.5,0")]),
    # A skill's point at the battle's end, one picture in the five languages:
    # held 0.45 texel under its fit, which followed the + and left the 1 high.
    ("menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 1, [
        ("+1", 40, 22, 20, 22, "flat darkedge type=names grow=0 place=15.9403,17.6548,13.4275,0,0.000")]),
]

# The European languages' own words (2026-12-27): the same pictures of each
# language's copy (disc/EU), a language apart since the words, their places and
# their palettes differ: (language, pack, picture file, the TIM2 in it, words)
# as in WORDS, the pack and the file by their US names. They follow WORDS in
# the table. Only words whose every letter one of our fonts holds.
# Their labels are not grown (grow=0): a step bolder they fitted the console
# closer, and looked heavier than it (the user, from a sheet, 2026-12-27);
# VISUALE: a step thinner still, its stems then the console's. The first A of
# KAMERA: stands a texel right of the console's, whose K touches it (its place
# in strokes/letters_labels.json, put there by hand: place_letters.py would
# move it back), and so do the t and the a of Saltar:, which touched.
# The battle's words (type=battle, 2026-12-28), their places in
# strokes/letters_battle.json: where the console's letters touch, ours keep
# about a texel apart, put there after the fit (the "es" of Golpes, the "ts"
# of Pas de dégâts, Treffer, Verfehlt, Appuyez!!, Drück!! and Nessun danno, the
# last five a little narrower; the user, from a sheet: place_letters.py would
# move these back too). The words for a miss with an a, e or o of the
# console's other drawing name ours (a.Miss..., strokes/family_font.py), and
# ¡Pulsa! its ¡, which the console stands higher than in ¡Fallo! (the user).
# The large ones' ! and ¡ are even bars, as the console's (exclam.Straight).
# CHALLENGE!, ATTACK! and WARNING!! in the four languages (2026-12-28) take the
# English words' faces and marks, each at a size of its own: the console
# squeezes them to the same room. Where its letters touch (ATTACK!'s four and
# HERAUSFORDERUNG!) the cut put ours up to two texels off, so their places are
# held (pens=, the "words" of the face's letters file).
# The battle's screen in the four languages (2026-12-28: Down..., SHOP, STATUS,
# Abilities, L3, Suggestions, AUTO Lock-On, CAMERA: and SKIP:) takes the English
# words' marks. DE, ES and IT Suggestions are the menus' font, whose leaning e
# and hooked g the console's have. Of the user's (2026-12-29): the four red ones
# in relief, their light side lighter than Down...'s, whose console red is
# darker; the shop's a step heavier (grow=1), Tienda's and Bottega's letters
# closer than the console's; STATUS and its two a hard shadow, close to the
# letters; and the e leaning in the Abilities and AUTO Lock-On rows.
# The French Suggestions is held at the English one's height (place=).
# The battle's end in the four languages (2026-12-29) takes the English words'
# marks: the greys Rogue Letters Acquired's, the player's bonus Rogue Letters
# Bonus's, the level ones Rogue Letters Main Menu's, each at one size but where
# the console squeezes a word. Lv and MAX are the English pictures in the
# languages' own palettes, so they need rows of their own.
# The main menu, the transporter, the Load and Save lists and the red "not
# enough free space" in the four languages (2026-12-29) take the English words'
# faces and marks, a word the console squeezes a size of its own. Long words
# whose letters touch have no set=: their places are the fit's. The Spanish
# red sentence crosses its frame: its window stops at the letters' edge, and
# still takes seven texels of the frame's line beside the N, which are wiped.
# A word's window is the rectangle the game draws, no larger: a box that takes
# in a texel past it is never the game's piece. The L3 rows are the "L3" that
# src/button_glyphs.cpp cuts from "Touche L3" and the others.
# The members' screen, the items and the shop in the four languages
# (2026-12-29) take the English words' faces and marks. The members' names are
# the English pictures in the languages' own palettes, so they need rows of
# their own; "Simón" is lower (i.Low...). "Armes de" and the three like it are
# lighter than "'s Weapons" on the console: a face of their own (weaponsof).
# Where the console's letters touch, the places are held (pens=).
# The Battle Recorder and the Galaxy Map in the four languages (2026-12-30)
# take the English words' faces and marks too. A word the console squeezes has
# a width of its own in set=; "Total" and "Monster", which sit a little apart
# in each language, have a width apart for each, so each keeps its own places.
# The stamps over the quarries stay the console's.
# The Factory in the four languages (2026-12-30): the English words' faces and
# marks. The title has a face of its own (factorytitle), and each of its four
# words, of the plates' and of the banners with a tail (Erfolg!, Fehlschlag...,
# ¡Lo has conseguido!) the size the console squeezes it to. "? ? ?" is the
# English picture in the languages' own palettes.
# The Insectron in the four languages (2026-12-30): the English words' faces and
# marks, at the English size or, where the console squeezes a word, at its own.
# The Spanish and Italian turn notices have a face of their own (turn), whose
# lower case is their small capitals. "Erwachsen" stands in its tag in
# two lines, a row each, drawn together (lookupWord).
# The insect box's sheet is the battle's, palette and all, in these languages (in
# English its palette differs): the battle's rows serve both.
# The last of the menus' in the four languages (2026-12-30): the title screen's
# choices, the settings' values, "Désactiver suggestions", the main menu's
# "Appuyez sur", "Le Septième mystère", "Flux de révélations" (in the shop
# titles' face, labels: the English one's, flow, has no accents) and the
# battle's PC and PV. A box stays in the rectangle the game cuts (Invertita's
# starts at column 60, "Désactiver suggestions" at row 60). The letter icons'
# picture is one for the four languages, under FR: the English ones' cells in
# another palette, with the framed P, H and Z of their weapons besides.
EUR_WORDS = [
    ("FR", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        (": Continuer à jouer", 122, 75, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        (": Retour écran-titre", 122, 95, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("PAUSE", 188, 236, 68, 20, "type=pause grow=0 set=21.732,21.732,0"),
        ("Passer:", 216, 210, 40, 16, "flat type=labels grow=0 set=9.8,14.8,0 pens=labels"),
        ("Suggestions", 52, 177, 60, 17, "panel type=suggestions grow=0 pens=suggestions set=17.334,17.334,0 place=17.334,17.334,14.4315,0,0.25"),
        ("Verroullage auto", 80, 280, 114, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=12.85,13.4,0 pens=labels"),
        ("Basse", 198, 296, 42, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=11.6,13.4,0 pens=labels"),
        ("Ordre équipe", 11, 258, 88, 17, "panel type=rogue grow=1 set=13.6,18.0,0 pens=message"),
        ("BOSS", 29, 295, 32, 14, "i boxed type=mainmenu grow=0 set=13.6,14.4,0.12 pens=mainmenu"),
        ("CAMÉRA:", 80, 296, 76, 16, "band=1,1,0.30,4.0 :=colon.Low type=labels grow=0 set=14.33,14.6,0 pens=labels"),
        ("Elevée", 156, 296, 42, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=12.08,14.84,0 pens=labels"),
        ("A terre...", 96, 224, 76, 28, "relief=1,0.40,0.25 type=down grow=0 set=28.59,30.96,0 pens=down"),
        ("Magasin", 202, 264, 47, 15, "balloon type=shop grow=1 set=16.11,16.67,0 pens=shop")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, [
        (": Passer", 134, 136, 86, 20, "flat type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("START", 196, 17, 40, 12, "boxed type=mainmenu grow=0 set=10.0,8.0,0 pens=mainmenu"),
        ("Pas de dégâts", 24, 40, 84, 20, "i shadow edge type=battle grow=-2 set=16.89,15.92,0.139 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Raté", 155, 158, 33, 18, "i shadow edge a=a.Miss é=uni00E9.Miss type=battle grow=-2 set=18.84,17.1,0.114 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("ATTAQUER!", 196, 38, 60, 23, "shadow edge type=attack grow=0 set=16.68,20.65,0 pens=attack band=1,1,0.30,4.0 ring=1.5"),
        ("ATTENTION !", 120, 202, 134, 26, "shadow edge bevel type=warning grow=0 set=28.21,28.06,0 band=2,2,0.30,4.0 ring=1.5"),
        ("L3", 41, 0, 17, 16, "flat type=l3 grow=0 set=16.6667,16.6667,0 pens=l3"),
        ("Capacités", 0, 19, 68, 22, "shadow edge i=i.Narrow t=t.Narrow s=s.Narrow type=abilities grow=0 set=15.15,17.3,0 pens=abilities band=1,2,0.30,4.0 ring=1.5"),
        ("ÉTAT", 64, 214, 54, 14, "shadow edge type=labels grow=0 set=11.4,11.5,0 band=1,1,0.30,4.0 ring=1.5")]),
    ("FR", "menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, [
        ("MAITRISE", 160, 22, 72, 20, "i bevel type=mainmenu grow=0 set=16.0,16.8,0 pens=mainmenu"),
        ("Lv UP!", 0, 42, 40, 15, "!=exclam.Straight P=P.Square foot ring=1.1 type=mainmenu grow=1 set=14.28,11.73,0"),
        ("Exp", 216, 0, 36, 24, "flat shadow type=endexp grow=0 set=16.2463,16.2463,0"),
        ("Objets acquis", 0, 64, 104, 22, "flat shadow type=acquired grow=0 set=16.5,16.5,0"),
        ("Compétences", 168, 64, 88, 24, "flat shadow type=acquired grow=0 set=13.8,16.5,0"),
        ("Bonus joueur !", 56, 108, 116, 20, "bevel type=bonus grow=0 set=18.8825,18.8825,0"),
        ("+1 NIVEAU !", 98, 42, 112, 24, "+=plus.Tall type=mainmenu grow=0 set=20.6,21.3,0 band=0,2,0.30,4.0"),
        ("Nv", 140, 24, 20, 16, "i bevel type=heroscn"),
        ("MAX", 86, 86, 60, 14, "bar spaced type=heroscn")]),
    ("FR", "chn\\common.pac", "common.img", 1, [
        ("Coups", 0, 0, 54, 26, "i shadow edge type=battle grow=-1 set=22.08,23.47,0.131 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Dégâts", 0, 26, 60, 27, "i shadow edge type=battle grow=-1 set=23.73,21.32,0.124 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("FR", "chn\\common.pac", "common.img", 0, [
        ("Appuyez!!", 24, 34, 58, 20, "i shadow edge bevel type=battle grow=-2 set=15.19,16.03,0.265 pens=battle shade=0.7")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 5, [
        ("Raté !", 88, 84, 82, 33, "i shadow edge !=exclam.Straight a=a.Miss é=uni00E9.Miss type=battle grow=-2 set=35.64,37.8,0.276 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("PARFAIT !", 63, 52, 132, 32, "i shadow edge !=exclam.Straight type=battle grow=-2 set=34.07,35.95,0.277 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("DÉFI !", 93, 25, 71, 26, "shadow edge bevel type=challenge grow=1 set=24.36,23.16,0 band=1,2,0.30,4.0 ring=1.5")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        (":Weiterspielen", 122, 75, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        (":Zurück zum Titel", 122, 95, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("PAUSE", 188, 236, 68, 20, "type=pause grow=0 set=21.732,21.732,0"),
        ("KAMERA:", 80, 296, 76, 16, "band=1,1,0.30,4.0 :=colon.Low type=labels grow=0 set=13.8,16.9,0 pens=labels"),
        ("Hoch", 156, 296, 42, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=10.85,17.3,0 pens=labels"),
        ("Niedrig", 198, 296, 42, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=10.0,16.8,0 pens=labels"),
        ("Teambefehl", 16, 258, 76, 17, "panel type=rogue grow=1 set=13.6,17.6,0 pens=message"),
        ("BOSS", 29, 295, 32, 14, "i boxed type=mainmenu grow=0 set=13.6,14.4,0.12 pens=mainmenu"),
        ("Überspr.:", 216, 210, 40, 16, "flat :=colon.Low type=labels grow=0 set=8.22,13.22,0 pens=labels"),
        ("Autom. Anvisieren", 80, 279, 114, 17, "band=1,1,0.30,4.0 e=e.Slant type=labels grow=0 set=12.55,15.63,0 pens=labels"),
        ("Vorschläge", 54, 179, 62, 16, "panel type=roguemenu"),
        ("AmEnde...", 96, 224, 76, 28, "relief=1,0.40,0.25 type=down grow=0 set=25.3,30.5,0 pens=down"),
        ("Geschäft", 199, 264, 51, 15, "balloon type=shop grow=1 set=16.99,16.47,0 pens=shop")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, [
        (":Überspringen", 134, 136, 86, 20, "flat type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("START", 196, 17, 40, 12, "boxed type=mainmenu grow=0 set=10.0,8.0,0 pens=mainmenu"),
        ("STATUS", 63, 214, 56, 13, "shadow edge type=status grow=0 pens=status set=12.5,11.4,0 band=1,1,0.30,4.0 ring=1.5"),
        ("Kein Schaden", 24, 41, 84, 17, "i shadow edge type=battle grow=-2 set=17.82,17.87,0.128 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Verfehlt", 146, 159, 52, 17, "i shadow edge type=battle grow=-2 set=17.52,16.74,0.125 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("ANGRIFF!", 196, 38, 60, 23, "shadow edge type=attack grow=0 set=20.88,24.55,0 pens=attack band=1,1,0.30,4.0 ring=1.5"),
        ("ACHTUNG!!", 120, 202, 134, 26, "shadow edge bevel type=warning grow=0 set=26.35,28.06,0 band=2,2,0.30,4.0 ring=1.5"),
        ("L3", 0, 0, 17, 16, "flat type=l3 grow=0 set=16.6667,16.6667,0 pens=l3"),
        ("Fähigkeiten", 0, 19, 68, 22, "shadow edge i=i.Narrow t=t.Narrow e=e.Narrow type=abilities grow=0 set=14.12,16.98,0 pens=abilities band=1,2,0.30,4.0 ring=1.5")]),
    ("DE", "menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, [
        ("GEMEISTERT", 160, 22, 72, 20, "i bevel type=mainmenu grow=0 set=12.05,16.0,0 pens=mainmenu"),
        ("Lv UP!", 0, 42, 40, 15, "!=exclam.Straight P=P.Square foot ring=1.1 type=mainmenu grow=1 set=14.28,11.73,0"),
        ("Erlangte Gegenstände", 0, 64, 164, 22, "flat shadow type=acquired grow=0 set=16.5,16.5,0"),
        ("Leistung", 168, 64, 88, 24, "flat shadow type=acquired grow=0 set=16.5,16.5,0"),
        ("Erf", 216, 0, 36, 24, "flat shadow type=acquired grow=0 set=16,16,0"),
        ("Spieler-Bonus!", 56, 108, 116, 20, "bevel type=bonus grow=0 set=18.8825,18.8825,0"),
        ("LEVEL HOCH!", 98, 42, 112, 24, "type=mainmenu grow=0 set=19.2,21.3,0 band=0,2,0.30,4.0"),
        ("Lv", 139, 22, 21, 20, "i bevel type=heroscn"),
        ("MAX", 86, 86, 60, 14, "bar spaced type=heroscn")]),
    ("DE", "chn\\common.pac", "common.img", 1, [
        ("Treffer", 0, 0, 59, 24, "i shadow edge type=battle grow=-1 set=22.28,23.12,0.12 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Schaden", 0, 26, 72, 23, "i shadow edge type=battle grow=-1 set=22.93,23.69,0.131 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("DE", "chn\\common.pac", "common.img", 0, [
        ("Drück!!", 24, 34, 58, 20, "i shadow edge bevel type=battle grow=-2 set=20.96,17.09,0.296 pens=battle shade=0.7")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 5, [
        ("Verfehlt!", 75, 84, 111, 33, "i shadow edge !=exclam.Straight e=e.Miss type=battle grow=-2 set=35.64,38.72,0.265 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("PERFEKT!", 64, 52, 130, 32, "i shadow edge !=exclam.Straight type=battle grow=-2 set=33.75,36.69,0.274 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("HERAUSFORDERUNG!", 44, 25, 169, 26, "shadow edge bevel type=challenge grow=1 set=18.35,26.8,0 pens=challenge band=1,2,0.30,4.0 ring=1.5")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        (":Continuar jugando", 122, 75, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        (":Volver al inicio", 122, 95, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("PAUSA", 188, 236, 68, 20, "type=pause grow=0 set=20,20.9,0"),
        ("Saltar:", 216, 210, 40, 16, "flat type=labels grow=0 set=11.0,15.2,0 pens=labels"),
        ("ALTA", 156, 296, 42, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=12.6,15.2,0 pens=labels"),
        ("Orden de equipo", 9, 258, 110, 17, "panel type=rogue grow=1 set=12.6,18.4,0 pens=message"),
        ("JEFE", 29, 295, 32, 14, "i boxed type=mainmenu grow=0 set=14.3,14.5,0.198 pens=mainmenu"),
        ("Autofijar Enemigo", 80, 279, 114, 17, "band=1,1,0.30,4.0 e=e.Slant type=labels grow=0 set=12.6,12.55,0 pens=labels"),
        ("CÁMARA:", 80, 296, 76, 16, "band=1,1,0.30,4.0 :=colon.Low type=labels grow=0 set=14.48,14.39,0 pens=labels"),
        ("BAJA", 198, 296, 42, 16, "band=1,1,0.30,4.0 type=labels grow=0 set=13.59,14.41,0 pens=labels"),
        ("Sugerencias", 50, 176, 66, 19, "panel type=roguemenu"),
        ("Caído", 96, 224, 76, 28, "relief=1,0.40,0.25 type=down grow=0 set=30.91,29.19,0 pens=down"),
        ("Tienda", 201, 264, 49, 14, "balloon type=shop grow=1 set=19.9,16.53,0 pens=shop")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, [
        (":Saltar", 134, 136, 86, 20, "flat type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("START", 196, 17, 40, 12, "boxed type=mainmenu grow=0 set=10.0,8.0,0 pens=mainmenu"),
        ("Sin daño", 33, 41, 67, 17, "i shadow edge type=battle grow=-2 set=21.58,16.97,0.176 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Fallo", 155, 159, 33, 17, "i shadow edge type=battle grow=-2 set=17.75,17.26,0.121 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("¡ATACAR!", 196, 38, 60, 23, "shadow edge type=attack grow=0 set=20.69,23.35,0 pens=attack band=1,1,0.30,4.0 ring=1.5"),
        ("¡CUIDADO!", 120, 202, 134, 26, "shadow edge bevel type=warning grow=0 set=27.96,27.72,0 band=2,2,0.30,4.0 ring=1.5"),
        ("L3", 33, 0, 17, 16, "flat type=l3 grow=0 set=16.6667,16.6667,0 pens=l3"),
        ("Habilidades", 0, 19, 68, 22, "shadow edge b=b.Narrow i=i.Narrow l=l.Narrow e=e.Narrow s=s.Narrow type=abilities grow=0 set=13.76,16.91,0 pens=abilities band=1,2,0.30,4.0 ring=1.5"),
        ("ESTADO", 64, 214, 54, 14, "shadow edge type=mainmenu grow=0 set=14.5,10.7,0 band=1,1,0.30,4.0 ring=1.5")]),
    ("ES", "menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, [
        ("DOMINADO", 160, 22, 72, 20, "i bevel type=mainmenu grow=0 set=13.7,16.6,0 pens=mainmenu"),
        ("Lv UP!", 0, 42, 40, 15, "!=exclam.Straight P=P.Square foot ring=1.1 type=mainmenu grow=1 set=14.28,11.73,0"),
        ("Exp", 216, 0, 36, 24, "flat shadow type=endexp grow=0 set=16.2463,16.2463,0"),
        ("Objetos conseg.:", 0, 64, 122, 22, "flat shadow type=acquired grow=0 set=16.5,16.5,0"),
        ("Aptitudes", 168, 64, 88, 24, "flat shadow type=acquired grow=0 set=15,16.5,0"),
        ("¡Bonificación de jugador!", 56, 108, 178, 20, "bevel type=bonus grow=0 set=16.5,18.8825,0"),
        ("¡NIVEL +1!", 98, 42, 112, 24, "+=plus.Tall type=mainmenu grow=0 set=21.2,21.3,0 band=0,2,0.30,4.0"),
        ("Nv", 140, 24, 20, 16, "i bevel type=heroscn"),
        ("MÁX", 86, 86, 60, 14, "bar type=heroscn grow=1 set=21,10.6,0")]),
    ("ES", "chn\\common.pac", "common.img", 1, [
        ("Golpes", 0, 0, 55, 26, "i shadow edge o=o.Hit p=p.Hit e=e.Hit s=s.Hit type=battle grow=-1 set=21.13,23.12,0.09 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Daño", 0, 26, 45, 23, "i shadow edge type=battle grow=-1 set=23.33,21.42,0.15 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("ES", "chn\\common.pac", "common.img", 0, [
        ("¡Pulsa!", 24, 34, 58, 20, "i shadow edge bevel ¡=uni00A1.Turned type=battle grow=-2 set=18.3,16.9,0.3 pens=battle shade=0.7")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 5, [
        ("¡Fallo!", 83, 84, 88, 33, "i shadow edge !=exclam.Straight ¡=uni00A1.Straight a=a.Miss o=o.Miss type=battle grow=-2 set=35.96,30.53,0.341 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("¡PERFECTO!", 47, 52, 160, 32, "i shadow edge !=exclam.Straight ¡=uni00A1.Straight type=battle grow=-2 set=33.91,29.06,0.342 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("¡DESAFÍO!", 69, 25, 120, 26, "shadow edge bevel type=challenge grow=1 set=24.96,19.07,0 band=1,2,0.30,4.0 ring=1.5")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        (":Continua", 122, 75, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        (":Torna al titolo", 122, 95, 134, 20, "type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("PAUSA", 188, 236, 68, 20, "type=pause grow=0 set=20,20.9,0"),
        ("Salta:", 216, 210, 40, 16, "flat type=labels grow=0 set=11.5,15.2,0 pens=labels"),
        ("VISUALE:", 80, 296, 76, 16, "band=1,1,0.30,4.0 :=colon.Low type=labels grow=-1 set=14.3,17.7,0 pens=labels"),
        ("Alta", 156, 296, 42, 16, "sc band=1,1,0.30,4.0 type=labels grow=0 set=13.8,17.07,0 pens=labels"),
        ("Bassa", 198, 296, 42, 16, "sc band=1,1,0.30,4.0 type=labels grow=0 set=12.75,17.07,0 pens=labels"),
        ("Comandi team", 10, 258, 97, 17, "panel type=rogue grow=1 set=12.6,18.4,0 pens=message"),
        ("BOSS", 29, 295, 32, 14, "i boxed type=mainmenu grow=0 set=13.6,14.4,0.12 pens=mainmenu"),
        ("Funzione di Aggancio", 80, 279, 114, 17, "band=1,1,0.30,4.0 e=e.Slant type=labels grow=0 set=10.13,13.0,0 pens=labels"),
        ("Consigli", 50, 176, 66, 19, "panel type=roguemenu"),
        ("KO...", 96, 224, 76, 28, ".=period.Wide relief=1,0.40,0.25 type=down grow=0 set=29.32,29.71,0 pens=down"),
        ("Bottega", 202, 264, 47, 15, "balloon type=shop grow=1 set=16.0,16.66,0 pens=shop")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 4, [
        (":Salta", 134, 136, 86, 20, "flat type=roguemenu grow=1 set=12.0,17.7,0 pens=menu"),
        ("START", 196, 17, 40, 12, "boxed type=mainmenu grow=0 set=10.0,8.0,0 pens=mainmenu"),
        ("STATUS", 63, 214, 56, 13, "shadow edge type=status grow=0 pens=status set=12.5,11.4,0 band=1,1,0.30,4.0 ring=1.5"),
        ("Nessun danno", 24, 40, 84, 19, "i shadow edge type=battle grow=-2 set=15.47,20.02,0.096 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("Mancato", 144, 159, 56, 17, "i shadow edge type=battle grow=-2 set=17.26,17.92,0.117 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("ATTACCO!", 196, 38, 60, 23, "shadow edge type=attack grow=0 set=18.88,25.0,0 pens=attack band=1,1,0.30,4.0 ring=1.5"),
        ("ATTENZIONE!!", 120, 202, 134, 26, "shadow edge bevel type=warning grow=0 set=23.56,28.06,0 band=2,2,0.30,4.0 ring=1.5"),
        ("L3", 32, 0, 17, 16, "flat type=l3 grow=0 set=16.6667,16.6667,0 pens=l3"),
        ("Abilità", 0, 19, 68, 22, "shadow edge type=abilities grow=0 set=17.8,16.92,0 pens=abilities band=1,2,0.30,4.0 ring=1.5")]),
    ("IT", "menu\\rc\\battle_endinfo_menu_rc_en.pac", "battle_menu_ed_EN.img", 0, [
        ("MAESTRO", 160, 22, 72, 20, "i bevel type=mainmenu grow=0 set=16.0,16.4,0 pens=mainmenu"),
        ("Lv UP!", 0, 42, 40, 15, "!=exclam.Straight P=P.Square foot ring=1.1 type=mainmenu grow=1 set=14.28,11.73,0"),
        ("Oggetti acquisiti", 0, 64, 122, 22, "flat shadow type=acquired grow=0 set=16.5,16.5,0"),
        ("Abilità", 168, 64, 88, 24, "flat shadow type=acquired grow=0 set=16.5,16.5,0"),
        ("Esp", 216, 0, 36, 24, "flat shadow type=acquired grow=0 set=16,16,0"),
        ("Bonus giocatore!", 56, 108, 132, 20, "bevel type=bonus grow=0 set=18.8825,18.8825,0"),
        ("LV AUMENTATO!", 98, 42, 112, 24, "type=mainmenu grow=0 set=14.7,21.3,0 band=0,2,0.30,4.0"),
        ("Lv", 139, 22, 21, 20, "i bevel type=heroscn"),
        ("MAX", 86, 86, 60, 14, "bar spaced type=heroscn")]),
    ("IT", "chn\\common.pac", "common.img", 1, [
        ("Colpi", 0, 0, 50, 26, "i shadow edge type=battle grow=-1 set=22.08,23.94,0.128 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("di danno", 0, 26, 73, 23, "i shadow edge type=battle grow=-1 set=22.87,23.57,0.135 pens=battle band=1,2,0.30,4.0 ring=1.5")]),
    ("IT", "chn\\common.pac", "common.img", 0, [
        ("Premi!!", 24, 34, 57, 20, "i shadow edge bevel type=battle grow=-2 set=21.46,16.97,0.295 pens=battle shade=0.7")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 5, [
        ("Mancato!", 68, 84, 122, 33, "i shadow edge !=exclam.Straight a=a.Miss o=o.Miss type=battle grow=-2 set=34.85,39.09,0.276 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("PERFETTO!", 55, 52, 147, 32, "i shadow edge !=exclam.Straight type=battle grow=-2 set=34.07,36.69,0.27 pens=battle band=1,2,0.30,4.0 ring=1.5"),
        ("SFIDA!", 88, 25, 80, 26, "shadow edge bevel type=challenge grow=1 set=24.92,26.88,0 band=1,2,0.30,4.0 ring=1.5")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 1, [("Nou.", 142, 36, 28, 13, "i type=labels grow=1 set=10.3,11,0.18")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, [
        ("Objets", 0, 45, 46, 18, "flat type=mainmenu grow=0 set=16.0,16.6,0"),
        ("Alliés", 0, 65, 39, 18, "flat type=mainmenu grow=0 set=16.1,18.3,0"),
        ("Stratégie", 0, 84, 63, 19, "flat type=mainmenu grow=0 set=15.6,16.6,0"),
        ("Révélation", 1, 105, 71, 18, "flat type=mainmenu grow=0 set=15.7,18.3,0"),
        ("Enregistreur", 87, 45, 81, 18, "flat type=mainmenu grow=0"),
        ("Crapo-journal", 87, 65, 84, 18, "flat type=mainmenu grow=0"),
        ("Usine", 88, 86, 39, 17, "flat type=mainmenu grow=0 set=16.6,18.3,0"),
        ("Système", 86, 104, 59, 19, "flat type=mainmenu grow=0 set=15.9,16.6,0"),
        ("Epuisé", 208, 64, 39, 16, "flat type=mainmenu grow=0 set=13.3,13.4,0"),
        ("Configuration", 173, 85, 81, 18, "flat type=mainmenu grow=0 set=13.8,16.6,0"),
        ("Aide", 173, 106, 32, 17, "flat type=mainmenu grow=0 set=15.8,18.3,0"),
        ("PC", 206, 3, 16, 11, "flat type=heros"),
        ("EXP", 233, 1, 22, 11, "flat type=heros"),
        ("PV", 239, 15, 16, 11, "flat type=heros"),
        ("PC", 239, 29, 16, 11, "flat type=heros"),
        ("Nv", 205, 17, 18, 14, "flat type=rogue"),
        ("Nv", 239, 43, 16, 11, "flat type=rogue"),
        ("?", 174, 66, 11, 15, "flat type=question grow=0 set=18.0556,18.0556,0"),
        ("∞", 205, 49, 24, 14, "flat type=infinity grow=0 set=16.6667,16.6667,0")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 1, [("Neu", 142, 36, 28, 13, "i type=labels grow=1 set=10.3,11,0.18")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, [
        ("Gegenstände", 1, 45, 80, 18, "flat type=mainmenu grow=0"),
        ("Verbündete", 1, 66, 79, 17, "flat type=mainmenu grow=0 set=15.7,18.3,0"),
        ("Strategie", 1, 85, 64, 18, "flat type=mainmenu grow=0 set=16.0,16.6,0"),
        ("Enthüllung", 1, 105, 72, 18, "flat type=mainmenu grow=0 set=15.9,16.6,0"),
        ("Kampf-Rekorder", 87, 45, 84, 18, "flat type=mainmenu grow=0"),
        ("Rezepte", 87, 65, 54, 18, "flat type=mainmenu grow=0 set=16.1,16.6,0"),
        ("Fabrik", 87, 86, 43, 17, "flat type=mainmenu grow=0 set=15.6,18.3,0"),
        ("System", 86, 105, 50, 18, "flat type=mainmenu grow=0 set=15.9,16.6,0"),
        ("Ausverk.", 205, 65, 46, 14, "flat type=mainmenu grow=0 set=12.4,15,0"),
        ("Einstell.", 173, 86, 56, 17, "flat type=mainmenu grow=0 set=16.0,18.3,0"),
        ("Hilfe", 173, 106, 32, 17, "flat type=mainmenu grow=0 set=15.8,18.3,0"),
        ("FP", 206, 3, 16, 11, "flat type=heros"),
        ("ERF", 233, 1, 22, 11, "flat type=heros"),
        ("GP", 239, 15, 16, 12, "flat type=heros"),
        ("FP", 239, 29, 16, 11, "flat type=heros"),
        ("Lv", 205, 17, 17, 14, "flat type=rogue"),
        ("Lv", 239, 43, 14, 11, "flat type=rogue"),
        ("?", 174, 66, 11, 15, "flat type=question grow=0 set=18.0556,18.0556,0"),
        ("∞", 205, 49, 24, 14, "flat type=infinity grow=0 set=16.6667,16.6667,0")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 1, [("Nue.", 142, 36, 28, 13, "i type=labels grow=1 set=10.3,11,0.18")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, [
        ("Objetos", 1, 45, 53, 18, "flat type=mainmenu grow=0 set=15.9,16.6,0"),
        ("Aliados", 1, 66, 51, 17, "flat type=mainmenu grow=0 set=15.8,18.3,0"),
        ("Estrategia", 1, 85, 69, 18, "flat type=mainmenu grow=0 set=15.7,16.6,0"),
        ("Revelación", 1, 105, 72, 18, "flat type=mainmenu grow=0 set=15.5,18.3,0"),
        ("Regis. combates", 87, 45, 84, 18, "flat type=mainmenu grow=0 set=12.2,16.6,0"),
        ("Diario de rana", 87, 66, 83, 17, "flat type=mainmenu grow=0 set=13.8,18.3,0"),
        ("Fábrica", 87, 85, 50, 18, "flat type=mainmenu grow=0 set=15.6,18.3,0"),
        ("Sistema", 87, 106, 55, 17, "flat type=mainmenu grow=0 set=16.0,18.3,0"),
        ("Agotado", 205, 65, 46, 14, "flat type=mainmenu grow=0 set=12.5,12.5,0"),
        ("Opciones", 173, 85, 65, 18, "flat type=mainmenu grow=0 set=16.2,16.6,0"),
        ("Ayuda", 173, 105, 39, 18, "flat type=mainmenu grow=0 set=14.1,16.6,0"),
        ("PA", 206, 3, 16, 11, "flat type=heros"),
        ("EXP", 233, 1, 23, 11, "flat type=heros"),
        ("PS", 239, 15, 16, 12, "flat type=heros"),
        ("PA", 239, 29, 16, 11, "flat type=heros"),
        ("Nv", 205, 17, 18, 14, "flat type=rogue"),
        ("Nv", 239, 43, 16, 11, "flat type=rogue"),
        ("?", 174, 66, 11, 15, "flat type=question grow=0 set=18.0556,18.0556,0"),
        ("∞", 205, 49, 24, 14, "flat type=infinity grow=0 set=16.6667,16.6667,0")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 1, [("Nuo.", 142, 36, 28, 13, "i type=labels grow=1 set=10.3,11,0.18")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "main_menu_top_a2_EN.img", 2, [
        ("Oggetti", 1, 45, 50, 18, "flat type=mainmenu grow=0 set=15.6,16.6,0"),
        ("Alleati", 1, 66, 43, 17, "flat type=mainmenu grow=0 set=15.3,18.3,0"),
        ("Strategia", 1, 85, 62, 18, "flat type=mainmenu grow=0 set=15.4,16.6,0"),
        ("Eureka", 1, 106, 45, 17, "flat type=mainmenu grow=0 set=15.2,18.3,0"),
        ("RegistraBatt.", 87, 45, 84, 18, "flat type=mainmenu grow=0 set=15.2,16.6,0"),
        ("Albo CraCra", 87, 66, 78, 17, "flat type=mainmenu grow=0 set=15.1,18.3,0"),
        ("Officina", 87, 86, 53, 17, "flat type=mainmenu grow=0 set=15.6,18.3,0"),
        ("Sistema", 87, 106, 52, 17, "flat type=mainmenu grow=0 set=14.9,18.3,0"),
        ("Esaurito", 205, 65, 46, 14, "flat type=mainmenu grow=0 set=13.0,15,0"),
        ("Configura", 173, 85, 63, 18, "flat type=mainmenu grow=0 set=14.9,16.6,0"),
        ("Guida", 173, 106, 39, 17, "flat type=mainmenu grow=0 set=15.7,18.3,0"),
        ("PA", 206, 3, 16, 11, "flat type=heros"),
        ("ESP", 233, 0, 22, 13, "flat type=heros"),
        ("PV", 239, 15, 16, 11, "flat type=heros"),
        ("PA", 239, 29, 16, 11, "flat type=heros"),
        ("Lv", 205, 17, 17, 14, "flat type=rogue"),
        ("Lv", 239, 43, 13, 11, "flat type=rogue"),
        ("?", 174, 66, 11, 15, "flat type=question grow=0 set=18.0556,18.0556,0"),
        ("∞", 205, 49, 24, 14, "flat type=infinity grow=0 set=16.6667,16.6667,0")]),
    ("FR", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_top_EN.img", 2, [
        ("Sauvegarder", 0, 15, 82, 18, "flat type=mainmenu grow=0 set=14.7,16.6,0"),
        ("Téléportation", 1, 34, 84, 19, "flat type=mainmenu grow=0 set=14.4,16.6,0"),
        ("Echanger points", 87, 15, 84, 18, "flat type=mainmenu grow=0"),
        ("Charger", 173, 15, 54, 18, "flat type=mainmenu grow=0 set=15.5,16.6,0"),
        ("Stockage objets", 86, 35, 85, 18, "flat type=mainmenu grow=0"),
        ("Nv", 121, 1, 15, 12, "type=rogue thin=2")]),
    ("DE", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_top_EN.img", 2, [
        ("Speichern", 0, 15, 69, 19, "flat type=mainmenu grow=0 set=15.9,16.6,0"),
        ("Teleportieren", 1, 35, 83, 18, "flat type=mainmenu grow=0 set=14.4,16.6,0"),
        ("Punkte tauschen", 87, 16, 84, 17, "flat type=mainmenu grow=0"),
        ("Laden", 173, 16, 41, 17, "flat type=mainmenu grow=0 set=15.6,18.3,0"),
        ("Ggst.-Lagerung", 87, 35, 84, 18, "flat type=mainmenu grow=0"),
        ("Lv", 121, 1, 15, 12, "type=rogue thin=2")]),
    ("ES", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_top_EN.img", 2, [
        ("Guardar", 1, 16, 54, 17, "flat type=mainmenu grow=0 set=15.3,18.3,0"),
        ("Teletransporte", 1, 36, 84, 17, "flat type=mainmenu grow=0 set=12.6,16.6,0"),
        ("Cambiar puntos", 87, 15, 84, 18, "flat type=mainmenu grow=0 set=12.5,16.6,0"),
        ("Cargar", 173, 15, 45, 18, "flat type=mainmenu grow=0 set=15.2,16.6,0"),
        ("Inventario", 87, 36, 68, 17, "flat type=mainmenu grow=0 set=15.9,18.3,0"),
        ("Nv", 121, 1, 15, 12, "type=rogue thin=2")]),
    ("IT", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_top_EN.img", 2, [
        ("Salva", 0, 16, 38, 17, "flat type=mainmenu grow=0 set=15.4,18.3,0"),
        ("Teletrasporto", 1, 35, 84, 18, "flat type=mainmenu grow=0"),
        ("Scambia punti", 86, 15, 84, 18, "flat type=mainmenu grow=0 set=13.7,16.6,0"),
        ("Carica", 173, 16, 43, 17, "flat type=mainmenu grow=0 set=15.4,18.3,0"),
        ("Inventario", 88, 36, 70, 17, "flat type=mainmenu grow=0 set=16.2,18.3,0"),
        ("Lv", 121, 1, 15, 12, "type=rogue thin=2")]),
    ("FR", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_save_EN.img", 1, [
        ("Fichier", 141, 2, 39, 16, "flat type=heroscn grow=1 set=13.4,19.6,0"),
        ("Nouvelles données", 1, 21, 102, 18, "flat block type=rogue grow=2 set=10.5,19.9,0"),
        ("Slot 1", 0, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0"),
        ("Slot 2", 56, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0")]),
    ("FR", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 4, [
        ("Espace libre insuffisant.", 24, 90, 196, 24, "shape flat block type=rogue grow=2 set=15.4,18.8,0")]),
    ("DE", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_save_EN.img", 1, [
        ("Datei", 141, 2, 39, 16, "flat type=heroscn grow=1 set=19.2,19.6,0"),
        ("Neue Daten", 2, 21, 101, 18, "flat block type=rogue grow=1 set=18.5,19.2,0"),
        ("Slot 1", 0, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0"),
        ("Slot 2", 56, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0")]),
    ("DE", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 4, [
        ("Nicht genug Speicherplatz.", 24, 90, 200, 24, "shape flat block type=rogue grow=2 set=14.5,18.8,0")]),
    ("ES", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_save_EN.img", 1, [
        ("Archivo", 141, 1, 39, 17, "flat type=heroscn grow=1 set=11.4,19.6,0"),
        ("Nuevos Datos", 1, 21, 102, 18, "flat block type=rogue grow=1 set=15.5,19.9,0"),
        ("Slot 1", 0, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0"),
        ("Slot 2", 56, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0")]),
    ("ES", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 4, [
        ("No hay espacio libre suficiente.", 10, 91, 217, 22, "shape flat block type=rogue grow=2 set=13.5,18.8,0")]),
    ("IT", "menu\\rc\\transport_menu_rc_en.pac", "tp_menu_save_EN.img", 1, [
        ("File", 141, 2, 28, 16, "flat type=heroscn grow=1 set=19.2,19.2,0"),
        ("Nuovi Dati", 4, 21, 96, 18, "flat block type=rogue grow=1 set=20,19.2,0"),
        ("Slot 1", 0, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0"),
        ("Slot 2", 56, 40, 56, 16, "flat type=mainmenu grow=1 set=17.6,18.03,0")]),
    ("IT", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 4, [
        ("Spazio libero insufficiente.", 24, 90, 196, 24, "shape flat block type=rogue grow=2 set=14.5,18.8,0")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 1, [
        ("Joueur", 2, 2, 44, 12, "shadow edge type=labels grow=0 set=11.82,13.00,0 pens=labels"),
        ("Groupe", 2, 18, 44, 13, "shadow edge type=labels grow=0 set=11.72,11.90,0 pens=labels"),
        ("Joueur", 18, 70, 61, 12, "button band=1,1,0.30,4.0 type=framed grow=0 set=14.42,13.8695,0")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 2, [
        ("Jaster", 1, 1, 62, 16, "type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Lilika", 77, 1, 54, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Deego", 1, 19, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Jupis", 77, 19, 51, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Simon", 1, 37, 56, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Zegram", 77, 37, 71, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Kisala", 1, 55, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Steve", 1, 73, 56, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("La Capuche", 77, 55, 73, 16, "flat type=hooded grow=0 set=18.73,19.2,0 pens=hooded"),
        ("La Capuche", 77, 73, 73, 16, "flat type=hooded grow=0 set=18.73,19.2,0 pens=hooded"),
        ("Armes de", 0, 90, 70, 16, "flat type=weaponsof grow=0 set=16.9444,17.4,0 pens=weaponsof"),
        ("P", 2, 109, 10, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("S", 15, 109, 11, 15, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("A", 29, 109, 13, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("-", 44, 107, 8, 17, "type=heros grow=0 place=16.6,15.0,6.3,0,0"),
        ("Equipement", 153, 1, 78, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Base", 153, 20, 33, 12, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Statut défense", 152, 37, 98, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Aptitudes", 153, 55, 65, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Equipé", 154, 73, 46, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 2, [
        ("MAX", 1, 49, 52, 13, "bar spaced type=heroscn"),
        ("MAITRISE", 55, 49, 52, 13, "type=mainmenu grow=0 set=11.89,13.8,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 3, [
        ("Pouvoir", 1, 1, 51, 14, "type=rogue grow=2 set=14.27,16.51,0 pens=message"),
        ("Compét.", 1, 17, 38, 14, "type=rogue set=9.49,13.86,0 pens=message"),
        ("S", 41, 17, 10, 13, "flat type=skills"),
        ("P", 53, 17, 10, 13, "flat type=bonus")]),
    ("FR", "menu\\rc\\main_menu_img_en.pac", "menu_item_sp_EN.img", 0, [
        ("Objets rares", 161, 70, 82, 16, "flat shadow edge type=labels grow=0 set=11.68,11.5,0 shade=0.7 pens=labels"),
        ("Anciens morceaux de clé", 1, 87, 159, 14, "flat shadow edge type=labels grow=0 set=11.68,11.5,0 shade=0.7 pens=labels"),
        ("Pouvoir du coeur", 2, 105, 113, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels")]),
    ("FR", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("Magasin", 40, 15, 72, 23, "frame band=1,2,0.80,0.001 type=labels grow=0 set=16.01,20,0 shade=0.7 pens=labels"),
        ("(Acheter)", 159, 157, 80, 22, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=17.40,20,0 shade=0.7 pens=labels"),
        ("(Vendre)", 159, 233, 75, 22, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=16.01,20,0 shade=0.7 pens=labels"),
        ("Objets", 99, 181, 46, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Stock", 175, 181, 40, 14, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Prix", 217, 181, 28, 13, "flat shadow edge type=labels grow=0 set=13.21,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("(En cours de dév.)", 24, 217, 111, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=11.23,15.4,0 pens=menu"),
        ("(Prochainement)", 37, 237, 98, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=10.30,15.4,0 pens=menu")]),
    ("FR", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 2, [
        ("Permis de chasse", 169, 40, 86, 15, "type=mainmenu grow=1 band=1,1,0.30,4.0 set=11.73,15.70,0 pens=mainmenu"),
        ("TOUS", 114, 21, 38, 17, "shape flat type=mainmenu grow=-1 set=14.50,18.83,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 4, [
        ("Acheter", 0, 1, 58, 17, "flat type=mainmenu grow=0 set=16.37,19.6,0 pens=mainmenu"),
        ("Vendre", 0, 24, 53, 19, "flat type=mainmenu grow=0 set=16.05,21.15,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 1, [
        ("Spieler", 1, 1, 46, 14, "shadow edge type=labels grow=0 set=12.70,11.5,0 pens=labels"),
        ("Team", 5, 18, 38, 11, "shadow edge type=labels grow=0 set=12.19,11.5,0 pens=labels"),
        ("Spieler", 16, 70, 64, 12, "button band=1,1,0.30,4.0 type=framed grow=0 set=12.21,13.8695,0")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 2, [
        ("Jaster", 1, 1, 62, 16, "type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Lilika", 77, 1, 54, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Deego", 1, 19, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Jupis", 77, 19, 51, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Simon", 1, 37, 56, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Zegram", 77, 37, 71, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Kisala", 1, 55, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Steve", 1, 73, 55, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Kapuzenm.", 77, 55, 74, 16, "flat type=hooded grow=0 set=20.43,19.2,0 pens=hooded"),
        ("Kapuzenm.", 77, 73, 74, 16, "flat type=hooded grow=0 set=20.43,19.2,0 pens=hooded"),
        ("Waffen von", 1, 91, 79, 14, "flat type=weaponsof grow=0 set=16.9444,17.4,0 pens=weaponsof"),
        ("H", 2, 109, 11, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("Z", 16, 109, 10, 14, "flat type=mainmenu grow=0 set=15.5,15.8,0"),
        ("W", 29, 109, 14, 14, "flat type=mainmenu grow=0 set=16.2,15.8,0"),
        ("-", 44, 107, 8, 17, "type=heros grow=0 place=16.6,15.0,6.3,0,0"),
        ("Ausrüstung", 153, 1, 73, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Basis", 153, 19, 36, 13, "flat shadow edge type=labels grow=0 set=11.68,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Verteidigungsstatus", 153, 37, 102, 15, "flat shadow edge type=labels grow=0 band=1,1,1.10,1.00 set=10.06,11.47,0 pens=labels"),
        ("Fähigkeiten", 153, 55, 76, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Ausgerüstet", 153, 73, 80, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 2, [
        ("MAX", 1, 49, 52, 13, "bar spaced type=heroscn"),
        ("GEMEISTERT", 55, 49, 52, 13, "type=mainmenu grow=0 set=8.69,13.8,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 3, [
        ("Kraft", 2, 1, 36, 14, "type=rogue grow=2 set=14.74,16.49,0 pens=message"),
        ("Leistung", 1, 17, 38, 15, "type=rogue set=9.29,15.06,0 pens=message"),
        ("S", 41, 17, 10, 13, "flat type=skills"),
        ("P", 53, 17, 10, 13, "flat type=bonus")]),
    ("DE", "menu\\rc\\main_menu_img_en.pac", "menu_item_sp_EN.img", 0, [
        ("Seltenes Stück", 160, 71, 95, 14, "flat shadow edge type=labels grow=0 set=11.68,11.5,0 shade=0.7 pens=labels"),
        ("Antike Schlüsselteile", 1, 87, 137, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels"),
        ("Kraft des Herzens", 1, 105, 122, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels")]),
    ("DE", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("Geschäft", 40, 15, 72, 23, "frame band=1,2,0.80,0.001 type=labels grow=0 set=14.62,20,0 shade=0.7 pens=labels"),
        ("(kaufen)", 159, 157, 68, 22, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=16.01,20,0 shade=0.7 pens=labels"),
        ("(Verkaufen)", 159, 233, 81, 22, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=13.22,20,0 shade=0.7 pens=labels"),
        ("Gegenstände", 99, 181, 75, 15, "flat shadow edge type=labels grow=0 band=1,1,1.10,1.00 set=10.87,11.51,0 pens=labels"),
        ("Vorrat", 175, 181, 40, 14, "flat shadow edge type=labels grow=0 band=1,1,1.10,1.00 set=11.44,11.53,0 pens=labels"),
        ("Preis", 217, 181, 36, 13, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("(In Entwicklung)", 38, 217, 97, 19, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=10.8,15.4,0 pens=menu"),
        ("(Demnächst)", 59, 237, 76, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=10.76,15.4,0 pens=menu")]),
    ("DE", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 2, [
        ("Jagdlizenz", 200, 40, 55, 18, "type=mainmenu grow=1 set=11.50,16.4,0 band=1,1,0.30,4.0 pens=mainmenu"),
        ("ALLE", 114, 21, 38, 17, "shape flat type=mainmenu grow=-1 set=16.5,18.83,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 4, [
        ("Kaufen", 2, 2, 51, 19, "flat type=mainmenu grow=0 set=15.69,19.6,0 pens=mainmenu"),
        ("Verkaufen", 1, 24, 75, 19, "flat type=mainmenu grow=0 set=16.05,21.15,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 1, [
        ("Jugador", 1, 1, 46, 14, "shadow edge type=labels grow=0 set=10.67,11.5,0 pens=labels"),
        ("Grupo", 3, 18, 43, 13, "shadow edge type=labels grow=0 set=12.70,11.5,0 pens=labels"),
        ("Jugador", 15, 70, 66, 12, "button band=1,1,0.30,4.0 type=framed grow=0 set=12.21,13.8695,0")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 2, [
        ("Jaster", 1, 1, 62, 16, "type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Lilika", 77, 1, 54, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Deego", 1, 19, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Jupis", 77, 19, 51, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Simón", 1, 37, 56, 16, "flat i=i.Low m=m.Low n=n.Low type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Zegram", 77, 37, 71, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Kisala", 1, 55, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Steve", 1, 73, 55, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Encapuch.", 77, 54, 73, 17, "flat type=hooded grow=0 set=20.49,19.2,0 pens=hooded"),
        ("Encapuch.", 77, 72, 73, 17, "flat type=hooded grow=0 set=20.49,19.2,0 pens=hooded"),
        ("Armas de", 0, 91, 70, 14, "flat type=weaponsof grow=0 set=16.9444,17.4,0 pens=weaponsof"),
        ("P", 2, 109, 10, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("S", 15, 109, 11, 15, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("A", 29, 109, 13, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("-", 44, 107, 8, 17, "type=heros grow=0 place=16.6,15.0,6.3,0,0"),
        ("Equipamiento", 153, 1, 92, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Base", 153, 20, 33, 12, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Estado de defensa", 153, 37, 103, 14, "flat shadow edge type=labels grow=0 set=10.16,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Habilidades", 153, 55, 79, 13, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Equipado", 153, 73, 64, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 2, [
        ("MÁX", 1, 49, 52, 13, "bar spaced type=heroscn"),
        ("DOMINADO", 55, 49, 52, 13, "type=mainmenu grow=0 set=10.83,13.80,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 3, [
        ("Poder", 1, 1, 42, 14, "type=rogue grow=2 set=14.27,16.51,0 pens=message"),
        ("Capac.", 1, 17, 38, 15, "type=rogue set=11.31,14.91,0 pens=message"),
        ("S", 41, 17, 10, 13, "flat type=skills"),
        ("P", 53, 17, 10, 13, "flat type=bonus")]),
    ("ES", "menu\\rc\\main_menu_img_en.pac", "menu_item_sp_EN.img", 0, [
        ("Objetos raros", 161, 71, 93, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 shade=0.7 pens=labels"),
        ("Piezas de llave antigua", 2, 86, 181, 16, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels"),
        ("Poder del corazón", 2, 105, 124, 13, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels")]),
    ("ES", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("Tienda", 40, 15, 72, 23, "frame band=1,2,0.80,0.001 type=labels grow=0 set=17.40,20,0 shade=0.7 pens=labels"),
        ("(Comprar)", 160, 157, 80, 23, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=15.31,20,0 shade=0.7 pens=labels"),
        ("(Vender)", 160, 233, 72, 22, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=16.01,20,0 shade=0.7 pens=labels"),
        ("objetos", 98, 181, 48, 15, "flat shadow edge type=labels grow=0 set=11.68,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Stock", 175, 181, 34, 14, "flat shadow edge type=labels grow=0 set=11.2,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Precio", 217, 181, 37, 13, "flat shadow edge type=labels grow=0 band=1,1,1.10,1.00 set=10.83,11.52,0 pens=labels"),
        ("(En desarrollo)", 45, 217, 90, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=10.76,15.4,0 pens=menu"),
        ("(Próximamente)", 41, 237, 94, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=10.30,15.4,0 pens=menu")]),
    ("ES", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 2, [
        ("Licencia de cazador", 155, 40, 100, 15, "type=mainmenu grow=1 set=10.58,16.4,0 band=1,1,0.30,4.0 pens=mainmenu"),
        ("TODO", 114, 21, 38, 17, "shape flat type=mainmenu grow=-1 set=15.70,18.83,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 4, [
        ("Comprar", 0, 1, 63, 20, "flat type=mainmenu grow=0 set=16.37,19.6,0 pens=mainmenu"),
        ("Vender", 0, 24, 53, 19, "flat type=mainmenu grow=0 set=16.05,21.15,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 1, [
        ("Gioc.", 6, 1, 36, 14, "shadow edge type=labels grow=0 set=13.92,15.78,0 pens=labels"),
        ("Gruppo", 2, 17, 45, 14, "shadow edge type=labels grow=0 set=11.18,11.5,0 pens=labels"),
        ("Giocatore", 13, 70, 70, 12, "button band=1,1,0.30,4.0 type=framed grow=0 set=12.21,13.8695,0")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "menu_pt_b_EN.img", 2, [
        ("Jaster", 1, 1, 62, 16, "type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Lilika", 77, 1, 54, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Deego", 1, 19, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Jupis", 77, 19, 51, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Simon", 1, 37, 56, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Zegram", 77, 37, 71, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Kisala", 1, 55, 58, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Steve", 1, 73, 55, 16, "flat type=party grow=0 set=18.432,19.2,0 pens=party"),
        ("Incapucc.", 77, 55, 74, 16, "flat type=hooded grow=0 set=22.08,19.2,0 pens=hooded"),
        ("Incapucc.", 77, 73, 74, 16, "flat type=hooded grow=0 set=22.08,19.2,0 pens=hooded"),
        ("Armi di", 1, 91, 55, 14, "flat type=weaponsof grow=0 set=16.9444,17.4,0 pens=weaponsof"),
        ("P", 2, 109, 10, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("S", 15, 109, 11, 15, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("A", 29, 109, 13, 14, "flat type=mainmenu grow=0 set=16.7,15.8,0"),
        ("-", 44, 107, 8, 17, "type=heros grow=0 place=16.6,15.0,6.3,0,0"),
        ("Equipagg.", 153, 1, 67, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Base", 153, 20, 34, 12, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Difesa stato", 153, 37, 80, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Abilità", 153, 55, 46, 14, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Equipaggiato", 153, 73, 88, 15, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 band=1,1,1.10,1.00 pens=labels")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 2, [
        ("MAX", 1, 49, 52, 13, "bar spaced type=heroscn"),
        ("MAESTRO", 55, 49, 52, 13, "type=mainmenu grow=0 set=11.89,13.8,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "menu_item_b_EN.img", 3, [
        ("Potere", 1, 1, 44, 14, "type=rogue grow=2 set=13.67,16.51,0 pens=message"),
        ("Abilità", 1, 17, 38, 14, "type=rogue grow=2 set=10.5,15,0 pens=message"),
        ("S", 41, 17, 10, 13, "flat type=skills"),
        ("P", 53, 17, 10, 13, "flat type=bonus")]),
    ("IT", "menu\\rc\\main_menu_img_en.pac", "menu_item_sp_EN.img", 0, [
        ("Ogg. rari", 161, 71, 61, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 shade=0.7 pens=labels"),
        ("Frammenti chiave", 1, 87, 116, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels"),
        ("Potere del Cuore", 1, 105, 113, 14, "flat shadow edge type=labels grow=0 set=12.19,11.5,0 shade=0.7 pens=labels")]),
    ("IT", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 0, [
        ("Bottega", 40, 15, 72, 23, "frame band=1,2,0.80,0.001 type=labels grow=0 set=16.01,20,0 shade=0.7 pens=labels"),
        ("(Compra)", 168, 157, 72, 23, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=15.31,20,0 shade=0.7 pens=labels"),
        ("(Vendi)", 168, 233, 65, 22, "flat shadow edge band=1,2,0.80,0.001 type=labels grow=0 set=17.40,20,0 shade=0.7 pens=labels"),
        ("Oggetti", 99, 181, 52, 15, "flat shadow edge type=labels grow=0 set=12.70,11.5,0 band=1,1,1.10,1.00 pens=labels"),
        ("Scorta", 175, 182, 40, 13, "flat shadow edge type=labels grow=0 band=1,1,1.10,1.00 set=11.47,11.41,0 pens=labels"),
        ("Prezzo", 217, 182, 38, 12, "flat shadow edge type=labels grow=0 band=1,1,1.10,1.00 set=10.57,11.65,0 pens=labels"),
        ("(In sviluppo)", 61, 217, 74, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=11.23,15.4,0 pens=menu"),
        ("(In arrivo)", 74, 237, 61, 18, "flat shadow edge I=I.Bar type=roguemenu grow=1 set=10.76,15.4,0 pens=menu")]),
    ("IT", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 2, [
        ("Licenza di caccia", 167, 40, 88, 15, "type=mainmenu grow=1 set=11.50,16.4,0 band=1,1,0.30,4.0 pens=mainmenu"),
        ("TUTTI", 114, 21, 38, 17, "shape flat type=mainmenu grow=-1 set=13.29,18.83,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\shop_menu_rc_en.pac", "shop_menu_EN.img", 4, [
        ("Compra", 0, 1, 57, 20, "flat type=mainmenu grow=0 set=16.37,19.6,0 pens=mainmenu"),
        ("Vendi", 0, 24, 42, 19, "flat type=mainmenu grow=0 set=16.05,21.15,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\main_menu_img_en.pac", "menu_br_a_EN.img", 0, [
        ("Hunter", 165, 1, 47, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Name", 165, 17, 39, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Points", 165, 33, 44, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Monstres", 165, 49, 62, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Cibles", 165, 65, 42, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("List", 165, 81, 27, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Total", 164, 97, 37, 14, "flat shadow edge type=labels grow=0 set=12.65,11.5,0 shade=0.7 pens=labels"),
        ("Classem.", 165, 113, 46, 14, "flat shadow edge type=labels grow=0 set=9.90,11.5,0 shade=0.7 pens=labels"),
        ("Chassé", 165, 129, 49, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Nom Chasseur", 143, 146, 95, 14, "flat shadow edge type=labels grow=0 set=12.53,11.5,0 shade=0.7 pens=labels"),
        ("Proies", 22, 130, 46, 15, "flat type=mainmenu grow=0 set=15.74,15.69,0 pens=mainmenu"),
        ("Résultat chasse", 1, 149, 88, 15, "flat type=mainmenu grow=0 set=13.24,15.69,0 pens=mainmenu"),
        ("Classement", 8, 170, 75, 14, "flat type=mainmenu grow=0 set=15.20,15.69,0 pens=mainmenu"),
        ("Points chasseur", 162, 185, 93, 17, "flat type=rogue grow=1 set=12.3,19.5,0 pens=message")]),
    ("FR", "menu\\rc\\spacewarp_rc_en.pac", "g_map_b_EN.img", 1, [
        ("Rosa", 1, 258, 28, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Nébuleuse de la Rose", 101, 258, 98, 13, "label type=mainmenu grow=0 set=10.84,14.2,0 pens=mainmenu"),
        ("Juraika", 1, 276, 40, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Zerard", 101, 276, 39, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Vedan", 1, 294, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Mariglenn", 101, 294, 50, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Vaisseau fantôme", 0, 312, 89, 13, "label type=mainmenu grow=0 set=11.54,14.2,0 pens=mainmenu"),
        ("Alistia", 101, 312, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Carte de la Galaxie", 44, 331, 117, 16, "flat shadow type=mainmenu grow=-1 set=15,16,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\main_menu_img_en.pac", "menu_br_a_EN.img", 0, [
        ("Hunter", 165, 1, 47, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Name", 165, 17, 39, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Punkte", 165, 33, 48, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Monster", 165, 49, 54, 14, "flat shadow edge type=labels grow=0 set=12.65,11.5,0 shade=0.7 pens=labels"),
        ("Ziel", 165, 65, 27, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("List", 165, 81, 27, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Gesamt", 165, 98, 52, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Rang", 165, 114, 34, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Gejagt", 165, 129, 45, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Jägername", 143, 144, 74, 16, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Beute", 24, 130, 42, 15, "flat type=mainmenu grow=0 set=15.74,15.69,0 pens=mainmenu"),
        ("Jagdergebnis", 2, 150, 85, 17, "flat type=mainmenu grow=0 set=14.89,15.69,0 pens=mainmenu"),
        ("Rangliste", 11, 170, 68, 17, "flat type=mainmenu grow=0 set=15.74,15.69,0 pens=mainmenu"),
        ("Jägerpunkte", 174, 185, 81, 19, "flat type=rogue grow=1 set=13.5,19.5,0 pens=message")]),
    ("DE", "menu\\rc\\spacewarp_rc_en.pac", "g_map_b_EN.img", 1, [
        ("Rosa", 1, 258, 28, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Rosennebel", 101, 258, 61, 13, "label type=mainmenu grow=0 set=12.46,14.2,0 pens=mainmenu"),
        ("Juraika", 1, 276, 40, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Zerard", 101, 276, 39, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Vedan", 1, 294, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Mariglenn", 101, 294, 50, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Geisterschiff", 1, 312, 65, 13, "label type=mainmenu grow=0 set=11.95,14.2,0 pens=mainmenu"),
        ("Alistia", 101, 312, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Galaxie-Karte", 44, 331, 96, 16, "flat shadow type=mainmenu grow=-1 set=16.32,16,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\main_menu_img_en.pac", "menu_br_a_EN.img", 0, [
        ("Hunter", 165, 1, 47, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Name", 165, 17, 39, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Puntos", 165, 34, 48, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Monstruos", 165, 49, 71, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Objetiv.", 164, 65, 54, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("List", 165, 80, 27, 15, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Total", 164, 97, 38, 14, "flat shadow edge type=labels grow=0 set=12.75,11.5,0 shade=0.7 pens=labels"),
        ("Nivel", 165, 113, 34, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Cazados", 165, 129, 59, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Nombre Cazador", 143, 146, 109, 14, "flat shadow edge type=labels grow=0 set=12.56,11.5,0 shade=0.7 pens=labels"),
        ("Presas", 21, 130, 49, 15, "flat type=mainmenu grow=0 set=15.74,15.69,0 pens=mainmenu"),
        ("Resultados de caza", 1, 150, 88, 14, "flat type=mainmenu grow=0 set=11.3,15.69,0 pens=mainmenu"),
        ("Clasificación", 4, 169, 82, 15, "flat type=mainmenu grow=0 set=14.69,15.69,0 pens=mainmenu"),
        ("Puntos de cazador", 159, 184, 96, 19, "flat type=rogue grow=1 set=11.5,19.5,0 pens=message")]),
    ("ES", "menu\\rc\\spacewarp_rc_en.pac", "g_map_b_EN.img", 1, [
        ("Rosa", 1, 258, 28, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Nebulosa de Rosa", 101, 258, 93, 13, "label type=mainmenu grow=0 set=12.29,14.2,0 pens=mainmenu"),
        ("Juraika", 1, 276, 40, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Zerard", 101, 276, 39, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Vedan", 1, 294, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Mariglenn", 101, 294, 50, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Nave fantasma", 1, 312, 77, 13, "label type=mainmenu grow=0 set=11.99,14.2,0 pens=mainmenu"),
        ("Alistia", 101, 312, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Mapa de la Galaxia", 44, 331, 122, 18, "flat shadow type=mainmenu grow=-1 set=16.2,16,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\main_menu_img_en.pac", "menu_br_a_EN.img", 0, [
        ("Hunter", 165, 1, 47, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Name", 165, 17, 39, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Punti", 165, 33, 37, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Mostri", 165, 49, 44, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Obiettivi", 164, 65, 59, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("List", 165, 81, 27, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Totale", 164, 97, 45, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Grado", 165, 113, 42, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Cacciato", 165, 129, 58, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Nome Caccia", 143, 146, 86, 14, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 shade=0.7 pens=labels"),
        ("Ricercati", 16, 130, 59, 15, "flat type=mainmenu grow=0 set=15.74,15.69,0 pens=mainmenu"),
        ("Diario di caccia", 1, 150, 88, 14, "flat type=mainmenu grow=0 set=13.24,15.69,0 pens=mainmenu"),
        ("Grado", 21, 170, 49, 14, "flat type=mainmenu grow=0 set=18.59,15.69,0 pens=mainmenu"),
        ("Punti Caccia", 169, 185, 86, 18, "flat type=rogue grow=1 set=14.1,19.5,0 pens=message")]),
    ("IT", "menu\\rc\\spacewarp_rc_en.pac", "g_map_b_EN.img", 1, [
        ("Rosa", 1, 258, 28, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Nebula Rosa", 101, 258, 66, 13, "label type=mainmenu grow=0 set=12.46,14.2,0 pens=mainmenu"),
        ("Juraika", 1, 276, 40, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Zerard", 101, 276, 39, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Vedan", 1, 294, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Mariglenn", 101, 294, 50, 16, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Nave Fantasma", 1, 312, 80, 13, "label type=mainmenu grow=0 set=12.17,14.2,0 pens=mainmenu"),
        ("Alistia", 101, 312, 35, 13, "label type=mainmenu grow=0 set=12.5,14.2,0 pens=mainmenu"),
        ("Mappa galattica", 44, 331, 112, 18, "flat shadow type=mainmenu grow=-1 set=16.5,16,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Plans", 1, 1, 38, 15, "flat type=mainmenu grow=0 set=15.98,16.72,0 pens=mainmenu"),
        ("Placer", 87, 2, 43, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Déplacer", 173, 1, 60, 18, "flat type=mainmenu grow=0 set=15.53,16.72,0 pens=mainmenu"),
        ("Retirer", 257, 2, 47, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Matériau", 1, 21, 60, 17, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Manuel", 87, 22, 49, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Exécuter", 173, 21, 60, 17, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Retour", 257, 22, 46, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Métal", 6, 214, 40, 17, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Méca.", 60, 214, 39, 17, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Circuit", 108, 215, 45, 16, "flat type=mainmenu grow=0 set=15.51,17.4,0 pens=mainmenu"),
        ("Gemme", 158, 215, 48, 16, "flat type=mainmenu grow=0 set=15.17,17.4,0 pens=mainmenu"),
        ("Alchimie", 209, 216, 50, 15, "flat type=mainmenu grow=0 set=13.13,17.4,0 pens=mainmenu"),
        ("Terminé", 253, 50, 71, 18, "plate type=rogue set=17.77,18.69,0"),
        ("Réussite", 70, 86, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=60.4,57.1,0.16 pens=mainmenu"),
        ("Echec...", 70, 150, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=60.4,57.1,0.16 pens=mainmenu"),
        ("EN COURS", 6, 47, 146, 31, "boxed shadow edge band=2,2,0.70,4.0 shade=0.8 type=operating grow=1 set=37.7956,37.7956,0"),
        ("? ? ?", 265, 215, 41, 16, "type=questions grow=0 set=18.0556,18.0556,0 pens=questions")]),
    ("DE", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Entwürfe", 1, 1, 61, 17, "flat type=mainmenu grow=0 set=15.72,18.51,0 pens=mainmenu"),
        ("Platzieren", 87, 2, 68, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Bewegen", 173, 2, 61, 17, "flat type=mainmenu grow=0 set=15.78,16.72,0 pens=mainmenu"),
        ("Entfernen", 257, 2, 67, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Material", 1, 22, 56, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Handbuch", 87, 22, 65, 16, "flat type=mainmenu grow=0 set=14.83,18.51,0 pens=mainmenu"),
        ("Start", 172, 22, 36, 16, "flat type=mainmenu grow=0 set=15.56,18.51,0 pens=mainmenu"),
        ("Zurück", 257, 21, 48, 17, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Metall", 3, 216, 45, 16, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Mechanik", 53, 216, 50, 16, "flat type=mainmenu grow=0 set=12.37,17.4,0 pens=mainmenu"),
        ("Schaltkreis", 105, 215, 50, 16, "flat type=mainmenu grow=0 set=10.23,17.4,0 pens=mainmenu"),
        ("Edelstein", 157, 216, 50, 15, "flat type=mainmenu grow=0 set=12.59,17.4,0 pens=mainmenu"),
        ("Alchemie", 208, 216, 51, 15, "flat type=mainmenu grow=0 set=12.65,17.4,0 pens=mainmenu"),
        ("Vollständig", 250, 50, 77, 18, "plate type=rogue set=13.94,19.41,0"),
        ("Erfolg!", 70, 86, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=58.8,53,0.16 pens=mainmenu place=58.8,53,45.2,0.16,0.375"),
        ("Fehlschlag...", 31, 150, 324, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=57.1,53,0.16 pens=mainmenu place=57.1,53,44.2,0.16,-0.125"),
        ("IN BETRIEB", 6, 47, 146, 31, "boxed shadow edge band=2,2,0.70,4.0 shade=0.8 type=operating grow=1 set=37.7956,37.7956,0"),
        ("? ? ?", 266, 215, 41, 16, "type=questions grow=0 set=18.0556,18.0556,0 pens=questions")]),
    ("ES", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Planos", 1, 2, 46, 16, "flat type=mainmenu grow=0 set=16.10,18.51,0 pens=mainmenu"),
        ("Colocar", 87, 2, 53, 16, "flat type=mainmenu grow=0 set=15.73,18.51,0 pens=mainmenu"),
        ("Mover", 173, 2, 43, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Quitar", 257, 2, 43, 18, "flat type=mainmenu grow=0 set=15.27,16.72,0 pens=mainmenu"),
        ("Material", 1, 22, 56, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Manual", 87, 22, 49, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Encender", 173, 22, 63, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Atrás", 257, 21, 38, 17, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Metal", 6, 216, 40, 15, "flat type=mainmenu grow=0 set=18,17.4,0 pens=mainmenu"),
        ("Mecánica", 53, 214, 50, 17, "flat type=mainmenu grow=0 set=12.46,17.4,0 pens=mainmenu"),
        ("Circuito", 105, 215, 50, 16, "flat type=mainmenu grow=0 set=14.45,17.4,0 pens=mainmenu"),
        ("Gema", 161, 215, 43, 16, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Alquimia", 208, 216, 51, 17, "flat type=mainmenu grow=0 set=13.26,17.4,0 pens=mainmenu"),
        ("Completo", 253, 50, 73, 18, "plate type=rogue set=15.76,18.40,0"),
        ("¡Lo has conseguido!", 8, 86, 370, 52, "relief=3.5,0.54 ruled shadow edge ¡=uni00A1.Under type=mainmenu grow=0 set=40.8,53.5,0.16 pens=mainmenu place=40.8,53.5,44.2,0.16,0.125"),
        ("Has fracasado...", 16, 150, 350, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=44.9,57.1,0.16 pens=mainmenu"),
        ("FUNCIONANDO", 6, 47, 146, 31, "boxed shadow edge band=2,2,0.70,4.0 shade=0.8 type=operating grow=0 set=29.78,37.7956,0"),
        ("? ? ?", 266, 215, 41, 16, "type=questions grow=0 set=18.0556,18.0556,0 pens=questions")]),
    ("IT", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 6, [
        ("Progetti", 1, 1, 55, 18, "flat type=mainmenu grow=0 set=15.86,16.72,0 pens=mainmenu"),
        ("Posiziona", 87, 2, 63, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Muovi", 173, 2, 40, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Rimuovi", 257, 2, 54, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Materiale", 1, 22, 63, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Manuale", 87, 22, 55, 16, "flat type=mainmenu grow=0 set=15.45,18.51,0 pens=mainmenu"),
        ("Avvia", 173, 22, 38, 16, "flat type=mainmenu grow=0 set=15.41,18.51,0 pens=mainmenu"),
        ("Indietro", 257, 22, 55, 16, "flat type=mainmenu grow=0 set=16.25,18.51,0 pens=mainmenu"),
        ("Metallo", 1, 216, 50, 15, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Mech", 60, 216, 36, 15, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Circuito", 105, 215, 50, 16, "flat type=mainmenu grow=0 set=14.45,17.4,0 pens=mainmenu"),
        ("Gemma", 158, 215, 49, 16, "flat type=mainmenu grow=0 set=16.2,17.4,0 pens=mainmenu"),
        ("Alchimia", 208, 216, 50, 15, "flat type=mainmenu grow=0 set=13.19,17.4,0 pens=mainmenu"),
        ("Completo", 253, 50, 73, 18, "plate type=rogue set=15.76,18.77,0"),
        ("Evviva!", 70, 86, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=60.4,57.1,0.16 pens=mainmenu"),
        ("Nulla...", 70, 150, 250, 52, "relief=3.5,0.54 ruled shadow edge type=mainmenu grow=0 set=60.4,57.1,0.16 pens=mainmenu"),
        ("FUNZIONANTE", 6, 47, 146, 31, "boxed shadow edge band=2,2,0.70,4.0 shade=0.8 type=operating grow=1 set=31.14,37.7956,0"),
        ("? ? ?", 266, 215, 41, 16, "type=questions grow=0 set=18.0556,18.0556,0 pens=questions")]),
    ("FR", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 2, [
        ("Incomplet", 26, 2, 77, 20, "button I=I.Bar type=rogue set=14.7,18.7,0"),
        ("Terminé", 14, 26, 102, 20, "strip type=rogue grow=1 set=14.7,18.7,0 pens=message")]),
    ("DE", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 2, [
        ("Nicht fertig", 19, 2, 91, 20, "button type=rogue grow=1 set=14.7,18.7,0"),
        ("Vollständig", 14, 26, 102, 20, "strip type=rogue grow=1 set=14.7,18.7,0 pens=message")]),
    ("ES", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 2, [
        ("Incompleto", 21, 2, 85, 20, "button I=I.Bar type=rogue set=14.7,18.7,0"),
        ("Completo", 14, 26, 102, 20, "strip type=rogue grow=1 set=14.7,18.7,0 pens=message")]),
    ("IT", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 2, [
        ("Non completato", 4, 2, 120, 20, "button type=rogue set=14.7,18.7,0"),
        ("Completato", 12, 26, 106, 20, "strip type=rogue grow=1 set=14.7,18.7,0 pens=message")]),
    ("FR", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 0, [
        ("ERREUR", 50, 0, 155, 36, "relief=1,0.44,0.25 halo shadow edge ring=0.4 type=mainmenu grow=0 set=40.8,32.4,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 0, [
        ("FEHLER", 52, 0, 151, 36, "relief=1,0.44,0.25 halo shadow edge ring=0.4 type=mainmenu grow=0 set=40.8,32.4,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 0, [
        ("ERRORE", 50, 0, 155, 36, "relief=1,0.44,0.25 halo shadow edge ring=0.4 type=mainmenu grow=0 set=40.8,32.4,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 5, [
        ("Usine", 49, 15, 96, 19, "art type=factorytitle grow=0 set=33.84,17.90,0")]),
    ("DE", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 5, [
        ("Fabrik", 51, 15, 108, 19, "art type=factorytitle grow=0 set=33.39,17.93,0")]),
    ("ES", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 5, [
        ("Fábrica", 49, 14, 112, 20, "art type=factorytitle grow=0 set=29.50,18.39,0")]),
    ("IT", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 5, [
        ("Officina", 48, 15, 110, 19, "art type=factorytitle grow=0 set=26.21,18.14,0")]),
    ("FR", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 7, [
        ("Appuyez sur", 52, 7, 102, 21, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("DE", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 7, [
        ("drücken", 100, 8, 59, 19, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("ES", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 7, [
        ("Pulsa", 79, 8, 46, 19, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("IT", "menu\\rc\\factory_menu_rc_en.pac", "fac_menu_EN.img", 7, [
        ("Premi", 79, 8, 48, 19, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("FR", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 2, [
        ("Début du combat !", 0, 62, 187, 26, "relief=1,0.46 ring=1.2 type=mainmenu grow=0 set=24.77,25.42,0 pens=mainmenu"),
        ("Insectron", 1, 91, 154, 23, "flat type=labels grow=-1 set=34.8,28.1,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Combat en duel", 1, 117, 170, 22, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Combat mot de passe", 1, 145, 208, 26, "flat type=labels grow=0 set=20.3,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Observer combat", 1, 173, 177, 22, "flat type=labels grow=0 set=21.33,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Inscription", 1, 201, 112, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Inscription mot de passe", 1, 229, 274, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Inscription sauvegarde", 1, 257, 263, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Voir équipe inscrite", 0, 285, 229, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Effacer équipe inscrite", 2, 313, 262, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Charger", 1, 341, 54, 18, "flat type=mainmenu grow=1 set=14.81,16.11,0 pens=mainmenu"),
        ("Sauvegarder", 84, 341, 82, 18, "flat type=mainmenu grow=1 set=15.3,16.11,0 pens=mainmenu"),
        ("J1", 4, 362, 15, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("J2", 30, 362, 17, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 2, [
        ("Kampfbeginn!!", 1, 63, 156, 24, "relief=1,0.46 ring=1.2 type=mainmenu grow=0 set=26.46,20.36,0 pens=mainmenu"),
        ("Insektron", 1, 89, 154, 25, "flat type=labels grow=-1 set=34.8,28.1,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Zweikampf", 0, 117, 130, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Passwort-Kampf", 0, 145, 195, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Kampf ansehen", 1, 173, 177, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Anmeldung", 0, 201, 133, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Über Passwort anmelden", 0, 229, 293, 25, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Über Datei anmelden", 0, 257, 246, 25, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Angemeldetes Team ansehen", 1, 285, 297, 26, "flat type=labels grow=0 set=21.13,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Angemeldetes Team löschen", 1, 313, 291, 26, "flat type=labels grow=0 set=21.26,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Laden", 1, 342, 41, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("Speichern", 84, 342, 69, 18, "flat type=mainmenu grow=1 set=15.4,16.11,0 pens=mainmenu"),
        ("S1", 3, 362, 17, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("S2", 29, 362, 19, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 2, [
        ("¡Empieza la batalla!", 1, 63, 170, 24, "relief=1,0.46 ring=1.2 type=mainmenu grow=0 set=21.13,20.62,0 pens=mainmenu"),
        ("Insectron", 1, 91, 154, 23, "flat type=labels grow=-1 set=34.8,28.1,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Batalla de 2 jugadores", 0, 117, 227, 26, "flat type=labels grow=0 set=21.39,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Batalla con contraseña", 0, 145, 231, 22, "flat type=labels grow=0 set=21,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Observar batalla", 1, 173, 168, 22, "flat type=labels grow=0 set=20.9,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Registro", 0, 201, 98, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Registrarse con contraseña", 0, 229, 275, 26, "flat type=labels grow=0 set=20.89,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Registrarse con datos guardados", 1, 257, 290, 26, "flat type=labels grow=0 set=18.41,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Ver equipo registrado", 0, 285, 244, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Borrar equipo registrado", 0, 313, 263, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Cargar", 1, 341, 45, 19, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("Guardar", 85, 341, 54, 15, "flat type=mainmenu grow=1 set=15.4,16.11,0 pens=mainmenu"),
        ("J1", 4, 360, 22, 19, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("J2", 26, 360, 21, 19, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 2, [
        ("Inizio Scontro!!", 0, 62, 173, 26, "relief=1,0.46 ring=1.2 type=mainmenu grow=0 set=28.6,23.1,0 pens=mainmenu"),
        ("Insectron", 1, 91, 154, 23, "flat type=labels grow=-1 set=34.8,28.1,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Scontro a 2", 1, 118, 136, 21, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Password", 0, 145, 113, 22, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Segui scontro", 1, 173, 160, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Registrazione", 0, 201, 158, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Registra da password", 0, 229, 251, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Registra da dati salvati", 0, 257, 266, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Vedi team registrato", 0, 285, 239, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Elimina team registrato", 1, 313, 265, 26, "flat type=labels grow=0 set=24.1,23.7,0 pens=labels band=1,2,0.50,0.55 shade=0.9"),
        ("Carica", 1, 342, 43, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("Salva", 84, 342, 38, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("G1", 4, 362, 18, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("G2", 30, 362, 20, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 0, [
        ("Charger", 173, 33, 54, 18, "flat type=mainmenu grow=1 set=14.81,16.11,0 pens=mainmenu"),
        ("For", 219, 91, 24, 14, "flat darkedge type=insect grow=-1 set=18.64,16.74,0 pens=insect"),
        ("Déf", 218, 110, 25, 15, "flat darkedge type=insect grow=-1 set=17.68,17.27,0 pens=insect"),
        ("PV", 134, 113, 20, 14, "flat type=mainmenu grow=-1 set=16.81,16.25,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 0, [
        ("Laden", 173, 34, 41, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("Kft", 214, 90, 21, 15, "flat darkedge type=insect grow=-1 set=17.87,16.74,0 pens=insect"),
        ("Vert.", 213, 111, 36, 14, "flat darkedge type=insect grow=-1 set=17.84,17.27,0 pens=insect"),
        ("GP", 134, 113, 20, 14, "flat type=mainmenu grow=-1 set=16.81,16.25,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 0, [
        ("Cargar", 173, 33, 45, 18, "flat type=mainmenu grow=1 set=14.81,16.11,0 pens=mainmenu"),
        ("Frz", 219, 91, 23, 14, "flat darkedge type=insect grow=-1 set=18.53,16.74,0 pens=insect"),
        ("Def.", 218, 110, 29, 15, "flat darkedge type=insect grow=-1 set=17.19,17.27,0 pens=insect"),
        ("PS", 134, 113, 19, 14, "flat type=mainmenu grow=-1 set=16.81,16.25,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\insect_vs_rc_en.pac", "insect_vs_EN.img", 0, [
        ("Carica", 173, 34, 43, 17, "flat type=mainmenu grow=1 set=15.4,17.5,0 pens=mainmenu"),
        ("For", 218, 91, 24, 14, "flat darkedge type=insect grow=-1 set=18.64,16.74,0 pens=insect"),
        ("Dif", 218, 110, 21, 15, "flat darkedge type=insect grow=-1 set=17.98,17.27,0 pens=insect"),
        ("PV", 134, 113, 20, 14, "flat type=mainmenu grow=-1 set=16.81,16.25,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 1, [
        ("?", 60, 0, 12, 16, "flat darkedge type=names grow=1 set=15.5,13.9,0 place=15.5,13.9,11.1875,0,0.25"),
        ("PV", 1, 175, 23, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("EXP", 27, 175, 26, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("For", 1, 55, 24, 14, "flat darkedge type=insect grow=-1 set=18.64,16.74,0 pens=insect"),
        ("Déf", 53, 54, 25, 15, "flat darkedge type=insect grow=-1 set=17.68,17.27,0 pens=insect"),
        ("Résistance", 129, 159, 73, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Choc", 1, 258, 32, 15, "flat darkedge type=insect grow=-1 set=16.00,17.82,0 pens=insect"),
        ("Confusion", 65, 258, 58, 15, "flat darkedge type=insect grow=-1 set=15.00,17.89,0 pens=insect"),
        ("Coupure", 129, 258, 50, 18, "flat darkedge type=insect grow=-1 set=16.00,17.72,0 pens=insect"),
        ("Explosion", 193, 258, 55, 17, "flat darkedge type=insect grow=-1 set=16.61,17.69,0 pens=insect"),
        ("Lancer", 1, 278, 40, 15, "flat darkedge type=insect grow=-1 set=15.75,16.95,0 pens=insect"),
        ("Poison", 65, 278, 38, 15, "flat darkedge type=insect grow=-1 set=16.61,17.73,0 pens=insect"),
        ("Condition:", 18, 36, 64, 13, "flat darkedge type=insect grow=-1 set=15.67,15.53,0 pens=insect"),
        ("Satiété", 86, 35, 45, 15, "flat darkedge type=insect grow=-1 set=15.46,15.43,0 pens=insect"),
        ("Adulte", 138, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=13.39,16.9,0 pens=mainmenu"),
        ("Larve", 180, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"),
        ("Réflexion...", 22, 100, 77, 17, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("Réflexion...", 22, 298, 77, 17, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("VS", 219, 218, 34, 25, "relief=1.5,0.49 shape type=versus grow=4 set=26.2,27.09,0")]),
    ("DE", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 1, [
        ("?", 60, 0, 12, 16, "flat darkedge type=names grow=1 set=15.5,13.9,0 place=15.5,13.9,11.1875,0,0.25"),
        ("GP", 1, 175, 23, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("ERF", 27, 175, 24, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("Kft", 1, 54, 21, 15, "flat darkedge type=insect grow=-1 set=17.87,16.74,0 pens=insect"),
        ("Vert.", 52, 55, 36, 14, "flat darkedge type=insect grow=-1 set=17.84,17.27,0 pens=insect"),
        ("Widerstand", 129, 159, 77, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Rückstoß", 1, 257, 55, 15, "flat darkedge type=insect grow=-1 set=16.50,17.82,0 pens=insect"),
        ("Verwirrung", 64, 257, 63, 18, "flat darkedge type=insect grow=-1 set=15.00,17.89,0 pens=insect"),
        ("Schnitt", 129, 257, 43, 15, "flat darkedge type=insect grow=-1 set=15.50,17.72,0 pens=insect"),
        ("Explosion", 193, 257, 55, 18, "flat darkedge type=insect grow=-1 set=16.61,17.69,0 pens=insect"),
        ("Wurf", 1, 277, 29, 15, "flat darkedge type=insect grow=-1 set=15.49,16.95,0 pens=insect"),
        ("Gift", 65, 277, 23, 15, "flat darkedge type=insect grow=-1 set=15.00,17.73,0 pens=insect"),
        ("Zustand:", 28, 36, 55, 13, "flat darkedge type=insect grow=-1 set=15.67,15.53,0 pens=insect"),
        ("Sättigung", 85, 35, 48, 16, "flat darkedge type=insect grow=-1 set=12.82,15.43,0 pens=insect"),
        ("Erwach-", 138, 32, 38, 10, "tag flat type=mainmenu grow=-1 set=10.85,10.75,0 pens=mainmenu"),
        ("sen", 138, 42, 38, 8, "tag flat type=mainmenu grow=-1 set=14.63,11.72,0 pens=mainmenu"),
        ("Larve", 180, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"),
        ("Überlegen...", 19, 99, 84, 22, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("Überlegen...", 19, 297, 84, 22, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("VS", 219, 218, 34, 25, "relief=1.5,0.49 shape type=versus grow=4 set=26.2,27.09,0")]),
    ("ES", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 1, [
        ("?", 60, 0, 12, 16, "flat darkedge type=names grow=1 set=15.5,13.9,0 place=15.5,13.9,11.1875,0,0.25"),
        ("PS", 1, 175, 23, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("EXP", 27, 175, 26, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("Frz", 1, 55, 23, 14, "flat darkedge type=insect grow=-1 set=18.53,16.74,0 pens=insect"),
        ("Def.", 53, 54, 29, 15, "flat darkedge type=insect grow=-1 set=17.19,17.27,0 pens=insect"),
        ("Resistencia", 129, 159, 77, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Rechazar", 1, 258, 57, 15, "flat darkedge type=insect grow=-1 set=16.25,17.82,0 pens=insect"),
        ("Confusión", 65, 258, 57, 15, "flat darkedge type=insect grow=-1 set=14.75,17.89,0 pens=insect"),
        ("Cortar", 129, 258, 38, 15, "flat darkedge type=insect grow=-1 set=15.00,17.72,0 pens=insect"),
        ("Explosión", 193, 258, 55, 17, "flat darkedge type=insect grow=-1 set=15.50,17.69,0 pens=insect"),
        ("Lanzar", 1, 278, 40, 15, "flat darkedge type=insect grow=-1 set=15.75,16.95,0 pens=insect"),
        ("Veneno", 65, 278, 44, 15, "flat darkedge type=insect grow=-1 set=15.50,17.73,0 pens=insect"),
        ("Salud:", 43, 35, 40, 14, "flat darkedge type=insect grow=-1 set=16.50,15.53,0 pens=insect"),
        ("Nutrido", 86, 36, 47, 14, "flat darkedge type=insect grow=-1 set=16.42,15.43,0 pens=insect"),
        ("Adulto", 138, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=13.53,16.9,0 pens=mainmenu"),
        ("Larva", 180, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"),
        ("Pensando...", 18, 100, 81, 17, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("Pensando...", 18, 298, 81, 17, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("VS", 219, 218, 34, 25, "relief=1.5,0.49 shape type=versus grow=4 set=26.2,27.09,0")]),
    ("IT", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 1, [
        ("?", 60, 0, 12, 16, "flat darkedge type=names grow=1 set=15.5,13.9,0 place=15.5,13.9,11.1875,0,0.25"),
        ("PV", 1, 175, 23, 14, "flat darkedge type=mainmenu grow=-2 set=16.81,16.25,0 pens=mainmenu"),
        ("ESP", 27, 175, 25, 14, "flat darkedge type=mainmenu grow=-2 set=15.16,16.25,0 pens=mainmenu"),
        ("For", 1, 55, 24, 14, "flat darkedge type=insect grow=-1 set=18.64,16.74,0 pens=insect"),
        ("Dif", 53, 54, 21, 15, "flat darkedge type=insect grow=-1 set=17.98,17.27,0 pens=insect"),
        ("Resistenza", 129, 159, 73, 13, "flat shadow edge type=labels grow=0 set=12.7,11.5,0 pens=labels shade=0.7"),
        ("Spinta", 1, 258, 38, 17, "flat darkedge type=insect grow=-1 set=16.00,17.82,0 pens=insect"),
        ("Confusione", 65, 258, 62, 15, "flat darkedge type=insect grow=-1 set=14.50,17.89,0 pens=insect"),
        ("Taglio", 128, 258, 38, 17, "flat darkedge type=insect grow=-1 set=16.61,17.72,0 pens=insect"),
        ("Esplosione", 193, 258, 61, 17, "flat darkedge type=insect grow=-1 set=15.75,17.69,0 pens=insect"),
        ("Lancio", 1, 278, 40, 15, "flat darkedge type=insect grow=-1 set=16.00,16.95,0 pens=insect"),
        ("Veleno", 65, 278, 41, 15, "flat darkedge type=insect grow=-1 set=15.50,17.73,0 pens=insect"),
        ("Condizione:", 9, 36, 74, 13, "flat darkedge type=insect grow=-1 set=15.67,15.53,0 pens=insect"),
        ("Sazietà", 85, 35, 47, 15, "flat darkedge type=insect grow=-1 set=15.46,15.43,0 pens=insect"),
        ("Adulto", 138, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=13.53,16.9,0 pens=mainmenu"),
        ("Larva", 180, 32, 38, 18, "tag flat type=mainmenu grow=-1 set=15.45,16.9,0 pens=mainmenu"),
        ("Sto pensando...", 7, 100, 104, 20, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("Sto pensando...", 7, 298, 104, 20, "flat type=rogue grow=2 set=14.8,18.6,0 pens=message"),
        ("VS", 219, 218, 34, 25, "relief=1.5,0.49 shape type=versus grow=4 set=26.2,27.09,0")]),
    ("FR", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 2, [
        ("DÉBUT COMBAT", 8, 0, 364, 48, "relief=3,0.46 ruled shadow edge type=mainmenu grow=0 set=50.41,42.52,0.155 pens=mainmenu"),
        ("VOUS AVEZ GAGNÉ !", 11, 65, 363, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=41.92,43.12,0.155 pens=mainmenu"),
        ("VOUS AVEZ PERDU...", 20, 132, 344, 42, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=39.96,43.26,0.155 pens=mainmenu"),
        ("J1 A GAGNÉ !", 58, 256, 268, 48, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=47.71,39.82,0.155 pens=mainmenu"),
        ("J2 A GAGNÉ !", 57, 320, 268, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=47.71,39.82,0.155 pens=mainmenu"),
        ("AU JOUEUR", 0, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=18.5,16.4,0 pens=mainmenu"),
        ("À L'ENNEMI", 126, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=19,16.4,0 pens=mainmenu"),
        ("TOUR DU JOUEUR 1", 0, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=14.5,16.4,0 pens=mainmenu"),
        ("TOUR DU JOUEUR 2", 126, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=14.5,16.4,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 2, [
        ("KAMPFBEGINN", 10, 1, 361, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=0 set=51.4,49.5,0.155 pens=mainmenu"),
        ("DU GEWINNST!", 37, 65, 310, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("DU VERLIERST...", 25, 128, 333, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("S1 GEWINNT!", 49, 257, 287, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("S2 GEWINNT!", 49, 320, 287, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("SPIELER IST DRAN", 0, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=15.3,16.8,0 pens=mainmenu"),
        ("FEIND IST DRAN", 126, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=16.12,16.8,0 pens=mainmenu"),
        ("SPIELER 1 IST DRAN", 0, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=14,16.8,0 pens=mainmenu"),
        ("SPIELER 2 IST DRAN", 126, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=mainmenu grow=1 set=13.6,16.8,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 2, [
        ("EMPIEZA LA BATALLA", 9, 2, 362, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=0 set=39.21,49.5,0.155 pens=mainmenu"),
        ("¡GANAS!", 90, 65, 204, 47, "relief=3,0.46 ruled shadow edge ¡=uni00A1.Under type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu place=49.4,49.3,45.253,0.155,-0.625"),
        ("HAS PERDIDO...", 31, 128, 321, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("¡GANA EL J1!", 37, 257, 312, 47, "relief=3,0.46 ruled shadow edge ¡=uni00A1.Under type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu place=49.4,49.3,45.253,0.155,-0.625"),
        ("¡GANA EL J2!", 37, 320, 312, 46, "relief=3,0.46 ruled shadow edge ¡=uni00A1.Under type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu place=49.4,49.3,44.253,0.155,-0.625"),
        ("Turno Del Jugador", 0, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=14.65,17.1,0 pens=turn"),
        ("Turno Del Enemigo", 126, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=14.65,17.1,0 pens=turn"),
        ("Turno Del Jugador 1", 0, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=13.4,17.1,0 pens=turn"),
        ("Turno Del Jugador 2", 126, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=13.4,17.1,0 pens=turn")]),
    ("IT", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 2, [
        ("INIZIO SCONTRO", 10, 1, 360, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=0 set=51.4,49.5,0.155 pens=mainmenu"),
        ("HAI VINTO!", 67, 65, 249, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("HAI PERSO...", 62, 128, 261, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("VINCE IL G1!", 62, 257, 260, 47, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu place=49.4,49.3,45.261,0.155,0.875"),
        ("VINCE IL G2!", 62, 320, 260, 46, "relief=3,0.46 ruled shadow edge type=mainmenu grow=1 set=49.4,49.3,0.155 pens=mainmenu"),
        ("Turno Giocatore", 0, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=16.9,17,0 pens=turn"),
        ("Turno Nemico", 126, 188, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=19.7,17,0 pens=turn"),
        ("Turno G1", 0, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=20.6,17,0 pens=turn"),
        ("Turno G2", 126, 380, 126, 22, "relief=1,0.46 halo shadow edge ring=0.4 type=turn grow=1 set=20.6,17,0 pens=turn")]),
    ("FR", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 3, [
        ("AU JOUEUR", 37, 7, 180, 24, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=35.97,24.4,0.16 pens=mainmenu"),
        ("À L'ENNEMI", 35, 33, 184, 29, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=34.63,24.26,0.16 pens=mainmenu"),
        ("TOUR DU JOUEUR 1", 2, 71, 249, 24, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=29,24.53,0.16 pens=mainmenu"),
        ("TOUR DU JOUEUR 2", 2, 103, 252, 24, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=30.1,24.53,0.16 pens=mainmenu")]),
    ("DE", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 3, [
        ("SPIELER IST DRAN", 1, 1, 255, 30, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=32.9,30.8,0.16 pens=mainmenu"),
        ("FEIND IST DRAN", 16, 33, 224, 30, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=32.9,30.8,0.16 pens=mainmenu"),
        ("SPIELER 1 IST DRAN", 0, 65, 256, 30, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=29.75,30.8,0.16 pens=mainmenu"),
        ("SPIELER 2 IST DRAN", 0, 97, 256, 30, "relief=2,0.46 ring=2 type=mainmenu grow=2 set=28.76,30.8,0.16 pens=mainmenu")]),
    ("ES", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 3, [
        ("Turno Del Jugador", 6, 2, 245, 29, "relief=2,0.46 ring=2 type=turn grow=2 set=31.5,31.5,0.16 pens=turn"),
        ("Turno Del Enemigo", 7, 34, 243, 29, "relief=2,0.46 ring=2 type=turn grow=2 set=31.5,31.5,0.16 pens=turn"),
        ("Turno Del Jugador 1", 2, 66, 251, 29, "relief=2,0.46 ring=2 type=turn grow=2 set=28.29,30.8,0.16 pens=turn"),
        ("Turno Del Jugador 2", 2, 97, 253, 30, "relief=2,0.46 ring=2 type=turn grow=2 set=29.33,30.8,0.16 pens=turn")]),
    ("IT", "menu\\rc\\insectron_rc_en.pac", "insect01_EN.img", 3, [
        ("Turno Giocatore", 2, 1, 253, 30, "relief=2,0.46 ring=2 type=turn grow=2 set=34.4,31.5,0.16 pens=turn"),
        ("Turno Nemico", 18, 34, 222, 29, "relief=2,0.46 ring=2 type=turn grow=2 set=36.5,31.5,0.16 pens=turn"),
        ("Turno G1", 52, 65, 150, 30, "relief=2,0.46 ring=2 type=turn grow=2 set=36.5,31.5,0.16 pens=turn"),
        ("Turno G2", 52, 97, 154, 30, "relief=2,0.46 ring=2 type=turn grow=2 set=36.5,31.5,0.16 pens=turn")]),
    ("FR", "menu\\rc\\title_menu_rc_en.pac", "tp_menu_load_EN.img", 2, [
        ("Oui", 87, 39, 26, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Elevée", 6, 57, 49, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Basse", 67, 57, 46, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Normal", 5, 75, 50, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Inversée", 62, 75, 57, 16, "flat shadow edge I=I.Bar type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Stéréo", 5, 93, 50, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Mono", 69, 93, 41, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Actif", 11, 111, 38, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Non", 75, 111, 30, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message")]),
    ("DE", "menu\\rc\\title_menu_rc_en.pac", "tp_menu_load_EN.img", 2, [
        ("Ein", 86, 39, 28, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Hoch", 11, 57, 38, 15, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Niedrig", 65, 57, 50, 17, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Normal", 5, 75, 50, 14, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message band=1,1,1.10,2.00"),
        ("Umgekehrt", 62, 75, 57, 17, "flat shadow edge type=rogue grow=1 set=11.19,15.8,0 shade=0.7 pens=message"),
        ("Stereo", 5, 93, 50, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Mono", 69, 93, 41, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Aktiv", 10, 111, 40, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Aus", 75, 111, 30, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message")]),
    ("ES", "menu\\rc\\title_menu_rc_en.pac", "tp_menu_load_EN.img", 2, [
        ("Sí", 91, 39, 18, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Alta", 13, 57, 33, 14, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message band=1,1,1.10,2.00"),
        ("Baja", 73, 57, 34, 17, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message band=1,1,1.10,2.00"),
        ("Normal", 5, 75, 50, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Invertida", 62, 75, 56, 16, "flat shadow edge I=I.Bar type=rogue grow=1 set=12.58,15.8,0 shade=0.7 pens=message"),
        ("Estéreo", 3, 93, 54, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Mono", 69, 93, 41, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Activo", 5, 111, 49, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("No", 80, 111, 21, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message")]),
    ("IT", "menu\\rc\\title_menu_rc_en.pac", "tp_menu_load_EN.img", 2, [
        ("Sì", 91, 39, 18, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Alta", 13, 57, 33, 15, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Bassa", 69, 57, 42, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Normale", 2, 75, 56, 16, "flat shadow edge type=rogue grow=1 set=13.8,15.8,0 shade=0.7 pens=message"),
        ("Invertita", 60, 75, 58, 16, "flat shadow edge I=I.Bar type=rogue grow=1 set=13.63,15.8,0 shade=0.7 pens=message"),
        ("Stereo", 5, 93, 50, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Mono", 69, 93, 41, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("Attivo", 7, 111, 46, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message"),
        ("No", 80, 111, 21, 16, "flat shadow edge type=rogue grow=1 set=14.5,15.8,0 shade=0.7 pens=message")]),
    ("FR", "menu\\rc\\main_menu_img_en.pac", "menu_tac_a_EN.img", 0, [
        ("Désactiver suggestions", 1, 60, 126, 16, "flat shadow edge type=labels grow=0 set=11.4,11.5,0 shade=0.7 pens=labels")]),
    ("DE", "menu\\rc\\main_menu_img_en.pac", "menu_tac_a_EN.img", 0, [
        ("Vorschläge ausschalten", 1, 60, 127, 16, "flat shadow edge type=labels grow=0 set=11.4,11.5,0 shade=0.7 pens=labels")]),
    ("ES", "menu\\rc\\main_menu_img_en.pac", "menu_tac_a_EN.img", 0, [
        ("Desactivar sugerencias", 1, 60, 127, 16, "flat shadow edge type=labels grow=0 set=12,11.5,0 shade=0.7 pens=labels")]),
    ("IT", "menu\\rc\\main_menu_img_en.pac", "menu_tac_a_EN.img", 0, [
        ("Disattiva consigli", 1, 60, 108, 16, "flat shadow edge type=labels grow=0 set=12,11.5,0 shade=0.7 pens=labels")]),
    ("FR", "menu\\rc\\main_menu_img_en.pac", "menu_sys_EN.img", 3, [
        ("Appuyez sur", 52, 7, 102, 21, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("DE", "menu\\rc\\main_menu_img_en.pac", "menu_sys_EN.img", 3, [
        ("drücken", 100, 8, 59, 19, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("ES", "menu\\rc\\main_menu_img_en.pac", "menu_sys_EN.img", 3, [
        ("Pulsa", 79, 8, 46, 19, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("IT", "menu\\rc\\main_menu_img_en.pac", "menu_sys_EN.img", 3, [
        ("Premi", 79, 8, 48, 19, "shape type=press grow=0 set=17.21,17.58,0")]),
    ("FR", "menu\\rc\\seventh_mystery_rc_en.pac", "think_circle_EN.img", 0, [
        ("Le Septième", 14, 0, 112, 23, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu"),
        ("mystère", 4, 24, 72, 24, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu")]),
    ("DE", "menu\\rc\\seventh_mystery_rc_en.pac", "think_circle_EN.img", 0, [
        ("Das Siebte", 27, 2, 99, 19, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu"),
        ("Geheimnis", 4, 26, 93, 19, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu")]),
    ("ES", "menu\\rc\\seventh_mystery_rc_en.pac", "think_circle_EN.img", 0, [
        ("El Séptimo", 29, 0, 97, 23, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu"),
        ("Misterio", 4, 25, 73, 19, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu")]),
    ("IT", "menu\\rc\\seventh_mystery_rc_en.pac", "think_circle_EN.img", 0, [
        ("Il Settimo", 39, 1, 87, 19, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu"),
        ("Segreto", 4, 25, 71, 23, "flat darkedge ring=0.7 type=mainmenu grow=-1 set=21.6,21.3,0 pens=mainmenu")]),
    ("FR", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("PC", 217, 197, 17, 13, "type=heros set=11.2,12.24,0.14 grow=0"),
        ("PV", 237, 198, 18, 11, "type=heros set=11.2,12.24,0.14 grow=0")]),
    ("DE", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("FP", 217, 198, 17, 11, "type=heros set=11.2,12.24,0.14 grow=0"),
        ("GP", 237, 197, 17, 13, "type=heros set=10.7,12.24,0.14 grow=0")]),
    ("ES", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("PA", 217, 198, 17, 11, "type=heros set=11.2,12.24,0.14 grow=0"),
        ("PS", 237, 197, 17, 13, "type=heros set=11.2,12.24,0.14 grow=0")]),
    ("IT", "menu\\rc\\menu_static_img_en.pac", "battle_menu_fix_b_EN.img", 0, [
        ("PA", 217, 198, 17, 11, "type=heros set=11.2,12.24,0.14 grow=0"),
        ("PV", 237, 198, 17, 11, "type=heros set=11.2,12.24,0.14 grow=0")]),
    ("FR", "menu\\rc\\main_menu_img_en.pac", "menu_imgboard_EN.img", 0, [
        ("Flux de révélations", 20, 16, 156, 18, "art type=labels grow=0 set=15.9,19.1,0 pens=labels")]),
    ("DE", "menu\\rc\\main_menu_img_en.pac", "menu_imgboard_EN.img", 0, [
        ("Enthüllungsfluss", 20, 16, 156, 23, "art type=labels grow=0 set=18.04,19.1,0 pens=labels")]),
    ("ES", "menu\\rc\\main_menu_img_en.pac", "menu_imgboard_EN.img", 0, [
        ("Flujo de revelación", 19, 16, 156, 24, "art type=labels grow=0 set=16.97,19.1,0 pens=labels")]),
    ("IT", "menu\\rc\\main_menu_img_en.pac", "menu_imgboard_EN.img", 0, [
        ("Flusso Eureka", 19, 16, 156, 18, "art type=labels grow=0 set=21.4,19.1,0 pens=labels")]),
    ("FR", "menu\\rc\\title_menu_rc_en.pac", "rogue_title_b_EN.img", 0, [
        ("NOUVELLE PARTIE", 2, 0, 138, 15, "type=title grow=1 set=15.8,16.2,0 pens=title"),
        ("CONTINUER", 17, 16, 109, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("OPTIONS", 28, 32, 87, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("INSECTRON", 15, 48, 112, 15, "type=title grow=1 set=16.6,16.2,0 pens=title")]),
    ("DE", "menu\\rc\\title_menu_rc_en.pac", "rogue_title_b_EN.img", 0, [
        ("NEUES SPIEL", 14, 0, 116, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("WEITER", 34, 16, 74, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("OPTIONEN", 21, 32, 100, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("INSEKTRON", 16, 48, 111, 15, "type=title grow=1 set=16.6,16.2,0 pens=title")]),
    ("ES", "menu\\rc\\title_menu_rc_en.pac", "rogue_title_b_EN.img", 0, [
        ("NUEVA PARTIDA", 5, 0, 134, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("CONTINUAR", 14, 16, 115, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("OPCIONES", 21, 32, 101, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("INSECTRON", 15, 48, 112, 15, "type=title grow=1 set=16.6,16.2,0 pens=title")]),
    ("IT", "menu\\rc\\title_menu_rc_en.pac", "rogue_title_b_EN.img", 0, [
        ("NUOVA PARTITA", 7, 0, 130, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("CONTINUA", 21, 16, 102, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("OPZIONI", 32, 32, 79, 15, "type=title grow=1 set=16.6,16.2,0 pens=title"),
        ("INSECTRON", 15, 48, 112, 15, "type=title grow=1 set=16.6,16.2,0 pens=title")]),
    ("FR", "meswin\\fontset_main_en.pak", "gaiji2.img", 0, [
        ("M", 69, 129, 16, 16, "shape flat darkedge type=icons grow=0 set=19.4444,19.4444,0"),
        ("S", 91, 129, 16, 16, "shape flat darkedge type=icons grow=0 set=19.4444,19.4444,0"),
        ("?", 26, 128, 14, 18, "shape flat darkedge type=icons grow=0 set=22.2222,22.2222,0 place=22.2222,22.2222,17,0,0"),
        ("EX", 0, 148, 14, 16, "flat darkedge type=ex grow=0 set=16.6667,16.6667,0"),
        ("+", 14, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("S", 28, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("X", 42, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("Z", 56, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("Σ", 70, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("Ω", 84, 148, 14, 16, "flat darkedge type=suffix grow=0 set=16.6667,16.6667,0"),
        ("P", 112, 85, 16, 16, "shape flat darkedge type=title grow=0 set=19.7,19.2,0"),
        ("H", 112, 107, 16, 16, "shape flat darkedge type=icons grow=0 set=20.44,19.09,0"),
        ("Z", 112, 129, 16, 16, "shape flat darkedge type=icons grow=0 set=21.55,19.28,0")]),
    # The name cards (2026-12-31), as the English ones: one row a picture, the first
    # language's ("Seed" is one picture in the four). Twelve words the console
    # squeezes, or writes smaller, to fit the picture.
    ("FR", "event\\boss_name\\en\\04110boss_en.img", "04110boss_en.img", 0, [
        ("Rosencaster", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\05030boss_en.img", "05030boss_en.img", 0, [
        ("Max", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\06040boss_en.img", "06040boss_en.img", 0, [
        ("Clan Morarty", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\08010boss_en.img", "08010boss_en.img", 0, [
        ("Longardian Soldier", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\08100boss_en.img", "08100boss_en.img", 0, [
        ("Colosses noirs", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\09060boss_en.img", "09060boss_en.img", 0, [
        ("Bête Seed", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e001_bn_en.img", "e001_bn_en.img", 0, [
        ("Salamandre Mark VIII", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e002_bn_en.img", "e002_bn_en.img", 0, [
        ("Géants", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e003_bn_en.img", "e003_bn_en.img", 0, [
        ("Whooper", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e004_bn_en.img", "e004_bn_en.img", 0, [
        ("Individeur", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e006_bn_en.img", "e006_bn_en.img", 0, [
        ("Robot Jupis", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e006a_bn_en.img", "e006a_bn_en.img", 0, [
        ("Robot Jupis DX", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e007_bn_en.img", "e007_bn_en.img", 0, [
        ("Ancienne plateforme", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e009_bn_en.img", "e009_bn_en.img", 0, [
        ("Marcheurs d'attaque", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e011_bn_en.img", "e011_bn_en.img", 0, [
        ("Fantôme de Logan", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e012_bn_en.img", "e012_bn_en.img", 0, [
        ("Fantôme de Gazel", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e013_bn_en.img", "e013_bn_en.img", 0, [
        ("Seed", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e015_bn_en.img", "e015_bn_en.img", 0, [
        ("Ragnar", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e016_bn_en.img", "e016_bn_en.img", 0, [
        ("Kraken des sables", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e017_bn_en.img", "e017_bn_en.img", 0, [
        ("Johanna", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e018_bn_en.img", "e018_bn_en.img", 0, [
        ("Bête Albioth", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e019a_bn_en.img", "e019a_bn_en.img", 0, [
        ("Mère", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e021_bn_en.img", "e021_bn_en.img", 0, [
        ("Arabis", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e022_bn_en.img", "e022_bn_en.img", 0, [
        ("Sorcière folle", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e023_bn_en.img", "e023_bn_en.img", 0, [
        ("Le maître de la jungle", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Bête Leone", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=32.7,26.3,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e025_bn_en.img", "e025_bn_en.img", 0, [
        ("Vaisseau démoniaque", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e035_bn_en.img", "e035_bn_en.img", 0, [
        ("Gale", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e064_bn_en.img", "e064_bn_en.img", 0, [
        ("Ganymède", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e232_en.img", "e232_en.img", 0, [
        ("Le voyageur ailé", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Faucon brutal", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e233_en.img", "e233_en.img", 0, [
        ("Les pirates renégats", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("'Ti diable", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e234_en.img", "e234_en.img", 0, [
        ("L'assassin sans forme", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Megalomantis", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e235_en.img", "e235_en.img", 0, [
        ("L'idole du désert", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Seigneur démon Ronfaoh", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e236_en.img", "e236_en.img", 0, [
        ("Le monarque déchu", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuda ailé VII", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e237_en.img", "e237_en.img", 0, [
        ("Le constructeur", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Ogre de frappe", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e238boss_en.img", "e238boss_en.img", 0, [
        ("Le fantasme rebelle", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Messie noir", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e240_en.img", "e240_en.img", 0, [
        ("Le prédateur de la tour", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Mammouth Lepognon", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e241_en.img", "e241_en.img", 0, [
        ("Le gardien des tombes", 0, 0, 256, 29, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Flabbergazer", 0, 29, 256, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e242_en.img", "e242_en.img", 0, [
        ("Voyageur vorace", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tête de marteau", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e243_en.img", "e243_en.img", 0, [
        ("Le bandit des grottes", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Paul l'Eventreur", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e244_en.img", "e244_en.img", 0, [
        ("Le mauvais gars errant", 0, 0, 256, 29, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tengulsam", 0, 29, 256, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e245_en.img", "e245_en.img", 0, [
        ("La fée ancienne", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Kemkul Muk", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e246_en.img", "e246_en.img", 0, [
        ("Le rocker", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tortue en feu", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e247_en.img", "e247_en.img", 0, [
        ("L'envoyé du Très-Haut", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Dragon du tonnerre sacré", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e248_en.img", "e248_en.img", 0, [
        ("La terreur des labyrinthes", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=22.6,17.9,0 pens=mainmenu"),
        ("Pandore", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e249_en.img", "e249_en.img", 0, [
        ("Le chasseur de femmes", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuski", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e250_en.img", "e250_en.img", 0, [
        ("Le matador de la tour", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Roi Raiden", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\boss_name\\en\\e435boss_en.img", "e435boss_en.img", 0, [
        ("Marcheur d'assaut", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e495_en.img", "e495_en.img", 0, [
        ("La Menace marine", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Skeldon", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("FR", "event\\area_master_name\\en\\e496_en.img", "e496_en.img", 0, [
        ("Radeau de l'au-delà", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Navire d'Oedious", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\04110boss_en.img", "04110boss_en.img", 0, [
        ("Rosenwerfer", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\06040boss_en.img", "06040boss_en.img", 0, [
        ("Morarty-Klan", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\08100boss_en.img", "08100boss_en.img", 0, [
        ("Dunkle Riesen", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\09060boss_en.img", "09060boss_en.img", 0, [
        ("Bestien-Seed", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e001_bn_en.img", "e001_bn_en.img", 0, [
        ("Mark VIII Salamander", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e002_bn_en.img", "e002_bn_en.img", 0, [
        ("Riesen", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e003_bn_en.img", "e003_bn_en.img", 0, [
        ("Schlammschreier", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e004_bn_en.img", "e004_bn_en.img", 0, [
        ("Spinnling", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e006_bn_en.img", "e006_bn_en.img", 0, [
        ("Jupis-Roboter", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e006a_bn_en.img", "e006a_bn_en.img", 0, [
        ("Jupis-Roboter DX", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e007_bn_en.img", "e007_bn_en.img", 0, [
        ("Alter Bohrer", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e009_bn_en.img", "e009_bn_en.img", 0, [
        ("Angriffsschreiter", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e011_bn_en.img", "e011_bn_en.img", 0, [
        ("Phantom Logan", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e012_bn_en.img", "e012_bn_en.img", 0, [
        ("Phantom Gazel", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e013_bn_en.img", "e013_bn_en.img", 0, [
        ("Seed", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e016_bn_en.img", "e016_bn_en.img", 0, [
        ("Sandkrake", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e018_bn_en.img", "e018_bn_en.img", 0, [
        ("Bestie Albioth", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e019a_bn_en.img", "e019a_bn_en.img", 0, [
        ("Mutter", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e022_bn_en.img", "e022_bn_en.img", 0, [
        ("Verrückte Hexe", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e023_bn_en.img", "e023_bn_en.img", 0, [
        ("Dschungelmeister", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Bestie Leone", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e025_bn_en.img", "e025_bn_en.img", 0, [
        ("Dämonen-Kampfschiff", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e035_bn_en.img", "e035_bn_en.img", 0, [
        ("Gale", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e064_bn_en.img", "e064_bn_en.img", 0, [
        ("Ganymedis", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e232_en.img", "e232_en.img", 0, [
        ("Geflügelter Reisender", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Bestialischer Habicht", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e233_en.img", "e233_en.img", 0, [
        ("Rogue-Piraten", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Kleine Teufel", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e234_en.img", "e234_en.img", 0, [
        ("Formloser Meuchelmörder", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=21.8,17.9,0 pens=mainmenu"),
        ("Megalomantis", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e235_en.img", "e235_en.img", 0, [
        ("Wüstengötze", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Dämonenfürst Ronfaoh", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e236_en.img", "e236_en.img", 0, [
        ("Gefallener Monarch", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Geflügelter Garuda VII", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e237_en.img", "e237_en.img", 0, [
        ("Stählerner Schiffsbauer", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=22.8,17.9,0 pens=mainmenu"),
        ("Kampf-Oger", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e238boss_en.img", "e238boss_en.img", 0, [
        ("Launisches Trugbild", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Dunkler Messias", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e240_en.img", "e240_en.img", 0, [
        ("Turm-Raubtier", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Lepognon-Gigant", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e241_en.img", "e241_en.img", 0, [
        ("Grabwächter", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Schockstarrer", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e242_en.img", "e242_en.img", 0, [
        ("Gieriger Wanderer", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Hammerhai", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e243_en.img", "e243_en.img", 0, [
        ("Höhlenräuber", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Paul der Schlitzer", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e244_en.img", "e244_en.img", 0, [
        ("Sündiger Herumtreiber", 0, 0, 256, 29, "card shadow type=mainmenu grow=0 set=18.7,16.2,0 pens=mainmenu"),
        ("Tengulsam", 0, 29, 256, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e245_en.img", "e245_en.img", 0, [
        ("Uralte Fee", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Kemkul Muk", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e246_en.img", "e246_en.img", 0, [
        ("Rock 'n' Roller", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Brennende Schildkröte", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e247_en.img", "e247_en.img", 0, [
        ("Gesandter von Oben", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Heiliger Donnerdrache", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e248_en.img", "e248_en.img", 0, [
        ("Labyrinth-Schrecken", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Pandora", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e249_en.img", "e249_en.img", 0, [
        ("Berüchtigter Frauenjäger", 0, 0, 384, 29, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuski", 0, 29, 384, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e250_en.img", "e250_en.img", 0, [
        ("Turm-Matador", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("König Raiden", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\boss_name\\en\\e435boss_en.img", "e435boss_en.img", 0, [
        ("Sturmschreiter", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e495_en.img", "e495_en.img", 0, [
        ("Küstenschrecken", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Skeldon", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("DE", "event\\area_master_name\\en\\e496_en.img", "e496_en.img", 0, [
        ("Fähre in die Unterwelt", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Oedious' Kahn", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\04110boss_en.img", "04110boss_en.img", 0, [
        ("Rosencaster", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\08100boss_en.img", "08100boss_en.img", 0, [
        ("Gigantes oscuros", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\09060boss_en.img", "09060boss_en.img", 0, [
        ("Bestia Seed", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e001_bn_en.img", "e001_bn_en.img", 0, [
        ("Mark VIII Salamandra", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e002_bn_en.img", "e002_bn_en.img", 0, [
        ("Gigantes", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e003_bn_en.img", "e003_bn_en.img", 0, [
        ("Bramador del barro", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=32.7,26.3,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e004_bn_en.img", "e004_bn_en.img", 0, [
        ("Indivisorio", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e006a_bn_en.img", "e006a_bn_en.img", 0, [
        ("DX robot Jupis", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e007_bn_en.img", "e007_bn_en.img", 0, [
        ("Primer modelo de perforador", 0, 0, 512, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e009_bn_en.img", "e009_bn_en.img", 0, [
        ("Rondadores de ataque", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=28.1,23.9,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e011_bn_en.img", "e011_bn_en.img", 0, [
        ("Fantasma Logan", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e012_bn_en.img", "e012_bn_en.img", 0, [
        ("Fantasma Gazel", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e016_bn_en.img", "e016_bn_en.img", 0, [
        ("Kraken de arena", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e018_bn_en.img", "e018_bn_en.img", 0, [
        ("Bestia Albioth", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e019a_bn_en.img", "e019a_bn_en.img", 0, [
        ("Madre", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e022_bn_en.img", "e022_bn_en.img", 0, [
        ("Bruja loca", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e023_bn_en.img", "e023_bn_en.img", 0, [
        ("El maestro de la selva", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Bestia Leone", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e025_bn_en.img", "e025_bn_en.img", 0, [
        ("Nave de combate demoníaca", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=32.7,26.3,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e035_bn_en.img", "e035_bn_en.img", 0, [
        ("Gale", 0, 0, 128, 64, "card shadow type=mainmenu grow=0 set=32.2,26,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e064_bn_en.img", "e064_bn_en.img", 0, [
        ("Ganímedes", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e232_en.img", "e232_en.img", 0, [
        ("El viajero alado", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Halcón Bruto", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e233_en.img", "e233_en.img", 0, [
        ("Los piratas granujas", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Diablillos", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e234_en.img", "e234_en.img", 0, [
        ("El asesino amorfo", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Megalómano", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e235_en.img", "e235_en.img", 0, [
        ("El ídolo del desierto", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Señor demoníaco Ronfaoh", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e236_en.img", "e236_en.img", 0, [
        ("El monarca caído", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuda VII el Alado", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e237_en.img", "e237_en.img", 0, [
        ("El armador de acero", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Ogro certero", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e238boss_en.img", "e238boss_en.img", 0, [
        ("El fantasma caprichoso", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Mesías oscuro", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e240_en.img", "e240_en.img", 0, [
        ("El depredador de la torre", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Mamut Lepognon", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e241_en.img", "e241_en.img", 0, [
        ("El guardián de la tumba", 0, 0, 256, 29, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Oteador orondo", 0, 29, 256, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e242_en.img", "e242_en.img", 0, [
        ("El merodeador voraz", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Cabezamartillo", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e243_en.img", "e243_en.img", 0, [
        ("El bandido de la cueva", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Paul el Destripador", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e244_en.img", "e244_en.img", 0, [
        ("El pecador", 0, 0, 256, 29, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tengulsam", 0, 29, 256, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e245_en.img", "e245_en.img", 0, [
        ("El hada anciana", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Kemkul Muk", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e246_en.img", "e246_en.img", 0, [
        ("El roquero", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tortuga incandescente", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e247_en.img", "e247_en.img", 0, [
        ("El enviado de los cielos", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Sagrado Dragón del Trueno", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=33.2,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e248_en.img", "e248_en.img", 0, [
        ("El terror del laberinto", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Pandora", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e249_en.img", "e249_en.img", 0, [
        ("El rumoreado cazadamas", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuski", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e250_en.img", "e250_en.img", 0, [
        ("El matador de la torre", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Rey Raiden", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\boss_name\\en\\e435boss_en.img", "e435boss_en.img", 0, [
        ("Caminante de asalto", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=29.4,26.1,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e495_en.img", "e495_en.img", 0, [
        ("El terror costero", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Skeldon", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("ES", "event\\area_master_name\\en\\e496_en.img", "e496_en.img", 0, [
        ("El barco al inframundo", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Navío de Oedio", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\08100boss_en.img", "08100boss_en.img", 0, [
        ("Giganti oscuri", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\09060boss_en.img", "09060boss_en.img", 0, [
        ("Seed Bestia", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e001_bn_en.img", "e001_bn_en.img", 0, [
        ("Salamandra Mark VIII", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e002_bn_en.img", "e002_bn_en.img", 0, [
        ("Giganti", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e003_bn_en.img", "e003_bn_en.img", 0, [
        ("Urlo fangoso", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e004_bn_en.img", "e004_bn_en.img", 0, [
        ("Aracnis", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e006_bn_en.img", "e006_bn_en.img", 0, [
        ("RoboJupis", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e006a_bn_en.img", "e006a_bn_en.img", 0, [
        ("RoboJupis DX", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e007_bn_en.img", "e007_bn_en.img", 0, [
        ("Vecchia trivella", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e009_bn_en.img", "e009_bn_en.img", 0, [
        ("RoboAggressori", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e011_bn_en.img", "e011_bn_en.img", 0, [
        ("Logan lo Spettro", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e012_bn_en.img", "e012_bn_en.img", 0, [
        ("Gazel lo Spettro", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e016_bn_en.img", "e016_bn_en.img", 0, [
        ("Kraken di Sabbia", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e018_bn_en.img", "e018_bn_en.img", 0, [
        ("Albioth Bestia", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e022_bn_en.img", "e022_bn_en.img", 0, [
        ("Strega matta", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e023_bn_en.img", "e023_bn_en.img", 0, [
        ("Il Re della Giungla", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Leonida", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e025_bn_en.img", "e025_bn_en.img", 0, [
        ("Nave demoniaca", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e064_bn_en.img", "e064_bn_en.img", 0, [
        ("Ganymede", 0, 0, 384, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e232_en.img", "e232_en.img", 0, [
        ("Il Viandante alato", 0, 0, 384, 25, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Aquila bestiale", 0, 25, 384, 103, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e233_en.img", "e233_en.img", 0, [
        ("I Piratelli", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Diavoletti", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e234_en.img", "e234_en.img", 0, [
        ("L'Assassino informe", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Megalomante", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e235_en.img", "e235_en.img", 0, [
        ("L'Idolo del Deserto", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Ronfaoh il Demone", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=32.7,26.3,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e236_en.img", "e236_en.img", 0, [
        ("Il Monarca caduto", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuda alato VII", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e237_en.img", "e237_en.img", 0, [
        ("Il Costruttore navale", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Orco d'attacco", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e238boss_en.img", "e238boss_en.img", 0, [
        ("Il Fantasma ribelle", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Messia oscuro", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e240_en.img", "e240_en.img", 0, [
        ("Il Predatore della Torre", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Mammut Lepognon", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e241_en.img", "e241_en.img", 0, [
        ("Il Guardiano di Myna", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Occhiuto", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e242_en.img", "e242_en.img", 0, [
        ("Il Vagabondo vorace", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Stolto", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e243_en.img", "e243_en.img", 0, [
        ("Il Bandito della Cava", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Paul lo Squartatore", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e244_en.img", "e244_en.img", 0, [
        ("Il Peccatore errante", 0, 0, 256, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tengulsam", 0, 28, 256, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e245_en.img", "e245_en.img", 0, [
        ("La Fata antica", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Kemkul Muk", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e246_en.img", "e246_en.img", 0, [
        ("Il Rock 'n' Roller", 0, 0, 384, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Tartaruga ardente", 0, 27, 384, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e247_en.img", "e247_en.img", 0, [
        ("Il Messaggero dei Cieli", 0, 0, 384, 28, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Drago del Tuono sacro", 0, 28, 384, 100, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e248_en.img", "e248_en.img", 0, [
        ("Il Terrore del Labirinto", 0, 0, 256, 27, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Pandora", 0, 27, 256, 101, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e249_en.img", "e249_en.img", 0, [
        ("La Cacciatrice maligna", 0, 0, 384, 29, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Garuski", 0, 29, 384, 99, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e250_en.img", "e250_en.img", 0, [
        ("Il Matador della Torre", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Re Raiden", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\boss_name\\en\\e435boss_en.img", "e435boss_en.img", 0, [
        ("RoboAssalitori", 0, 0, 256, 64, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e495_en.img", "e495_en.img", 0, [
        ("Il Terrore dei Mari", 0, 0, 256, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Scheldon", 0, 26, 256, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
    ("IT", "event\\area_master_name\\en\\e496_en.img", "e496_en.img", 0, [
        ("La Zattera infernale", 0, 0, 384, 26, "card shadow type=mainmenu grow=0 set=25.5,17.9,0 pens=mainmenu"),
        ("Vascello di Oedious", 0, 26, 384, 102, "card shadow type=mainmenu grow=0 set=35,28.2,0 pens=mainmenu")]),
]


# The place names' pages, after EUR_WORDS (at the end: no older word's number
# moves): the US one, and the European ones, whose letters are one picture in the
# four languages: in each, the accented ones and the signs its own names use
# (european.py's build_caption_pack), and a sign two languages have in the first.
CAPTION_WORDS = [
    (None, CAPTION_PACK, CAPTION_IMAGE, 0, caption_words(CAPTION_GLYPHS)),
    ("FR", CAPTION_PACK, CAPTION_IMAGE, 0, caption_words({
        **CAPTION_GLYPHS, "\u00e9": (65, 18), "\u00e8": (66, 18), "\u00f4": (67, 20), "\u00ea": (68, 20), "\u00e2": (69, 20),
        "-": (85, 18), "\u201c": (77, 16), "\u201d": (83, 16)})),
    ("DE", CAPTION_PACK, CAPTION_IMAGE, 0, caption_words({
        "\u00fc": (65, 20), "\u00f6": (66, 20), "\u00e4": (67, 20), ".": (88, 12), "\u201e": (84, 16), "\u00df": (70, 20)})),
    ("ES", CAPTION_PACK, CAPTION_IMAGE, 0, caption_words({
        "\u00e1": (65, 20), "\u00f3": (66, 19), "\u00c1": (67, 24)})
        # The ª: on the console a small a, no line under it.
        + [("a", 336, 300, 20, 50, f"{CAPTION_MARKS} type=mainmenu grow=2 set=21.5,27,0")]),
    ("IT", CAPTION_PACK, CAPTION_IMAGE, 0, caption_words({
        "(": (86, 16), ")": (87, 16), "\u00b0": (72, 14), ",": (89, 12)})),
]


def all_words():
    """WORDS, EUR_WORDS, CAPTION_WORDS: (language or None, pack, entry, TIM2, words)."""
    return [(None, *row) for row in WORDS] + EUR_WORDS + CAPTION_WORDS


@dataclass
class Card:
    """A name card: the picture a scene shows whole as a boss or an area
    master comes in (event\\boss_name, event\\area_master_name)."""
    # The picture's file, in lower case, and the others of its folder that hold
    # the same picture (the Mother's three): a scene asks for it by its file.
    files: tuple
    size: tuple
    hash: int  # hash_rgba of the whole picture
    letters: tuple  # its letters' one flat colour
    shadow: tuple  # its shadow's: the dark texels' mean, weighted by their alpha


@dataclass
class Word:
    text: str
    picture: str
    box: tuple  # (x, y, w, h) in the picture
    palette: int
    hash: int  # hash_rgba of the box's texels
    glyph: Glyph  # the core, the box as its cell
    italic: bool = False
    small_caps: bool = False
    alternates: dict = field(default_factory=dict)  # character -> the typeface's glyph name
    # A soft shadow's offset (cell pixels across and down), blur (its
    # Gaussian's sigma in cell pixels) and strength (0-1); None: an edge.
    shadow: tuple | None = None
    grow: int | None = None  # the strokes' growth held (fit.Params.grow); None: fitted
    button: bool = False  # printed on a button's fill (its box is the word's and the fill's)
    k: float | None = None  # the extra horizontal scale held (fit.Params.k); None: fitted
    spaced: bool = False  # its letters stand far apart: size held, pens spread to the console word's width
    bar: bool = False  # printed on a flat band of colour (its box is the word's and the band's)
    art: bool = False  # printed on art (its box is its own texels', the art's in between)
    # Drawn with a typeface of its own (make_table.py's words_FACE=), its
    # letters each where the console's is (letter_runs); None: the menu font's.
    face: str | None = None
    # Fitted as any word, with another typeface (make_table.py's
    # words_TYPE=); None: the menu font's.
    type: str | None = None
    # The fit held whole: (em across, em down, baseline, slant, shift), as
    # the table has them: a word whose font changed after it was placed (Lv,
    # High, Off: some letters of their font straightened), fitted again,
    # lands elsewhere; the weapon tabs' dash, held by eye. None: fitted.
    place: tuple | None = None
    # Steps taken off the fitted stroke growth: the Factory's words came out
    # fuller than the console's (the user, 2026-12-01), two steps less by eye.
    thin: int = 0
    # The size and the lean held, the same in a family of words: (em across,
    # em down, slant), as the table has them; each letter is then put on the
    # console's (the word leant back upright and cut into its letters). The members' names: each fitted
    # alone, one name's S came out narrower, heavier and more upright than
    # another's (the user, 2026-12-02). Hooded Man, nine letters and a space
    # on a plate as wide as the others' (the console squeezes it too), keeps
    # their height, lean and growth step (grow=1), narrower: 9.6, the
    # nearest the console's of the widths tried (8.7 to 12.6), its strokes
    # narrower with it. Fitted free, it came out bolder and
    # more upright than the other names (picked by the user from the game's
    # drawing, 2026-12-09). None: fitted.
    held: tuple | None = None
    plate: bool = False  # printed on a plate of its own colour (as a button, told by lightness: plate_kind)
    # A shadowed word's dark edge as well (the Battle Recorder's list words:
    # a pixel of edge all round, the shadow down and right of it): its
    # strength, 0 none. The rare items' three headings ("Rare Items") are at
    # 0.7: at 1 the edge was heavier than the console's (the user,
    # 2026-12-07; "Rare Items" in the game at 4x is also the nearest to the
    # console there; the other two were not seen in the game). So are the
    # Battle Recorder's list words, "Suggestion Settings", and the
    # Settings' heading and values (the user, 2026-12-08, from the game at
    # 4x beside the console's: each nearer at 0.7; Hunted and Active were
    # not seen). "Story" stays whole: 1206 pixels off at 1, 1290 at 0.7.
    edge: float = 0.0
    # The dark edge's width, of a cell pixel. The briefing's "Press": its
    # console edge is thinner than a pixel, and with a whole one the holes of
    # the e and the s closed (the user, 2026-12-07); measured in the game at
    # 4x, 299 pixels of the word off at 1, 249 at 0.8, 233 at 0.7, 235 at
    # 0.6. Not the same for every word: "Story" is nearest at 1 (117 off;
    # 153 at 0.8) and the title's words change little (NEW GAME 180 at 1,
    # 151 at 0.8, 215 at 0.7).
    ring: float = 1.0
    # With held (set=): the letters' places, one from the next, from a face's
    # adapted letters (strokes/letters_NAME.json, adapt_word.py's, or a
    # family's, place_letters.py's: each letter moved alone onto the
    # console's pixels), not from the console word cut into its letters.
    # ATTACK!'s A stands under its T's bar and the cut put them two pixels
    # left (2026-12-09). None: cut.
    pens: str | None = None
    # Printed on a flat dark panel inside a frame (the battle's "Suggestions"
    # balloon): the box's light texels joined to its border are the frame's
    # (panel_frame), kept; the rest of its light texels the word's.
    panel: bool = False
    # Printed on one colour filling a whole picture (the GAME OVER, on black,
    # 512x448): the box, the word's and its glow's, put back in that colour.
    screen: bool = False
    # Printed on its frame's metal (the shop's "Shop" title): its texels
    # told from the frame's by its lilac core and what touches it
    # (frame_word), the frame put back under the new word as art's is.
    frame: bool = False
    # Printed on a balloon of its own colour (the "SHOP" over the
    # shopkeeper, 2026-12-10): as on a plate, told by lightness (balloon_kind:
    # its dark edge lighter than the Factory's plate's), the balloon put back
    # from its shading by the distance from the oval's middle, the oval the
    # piece's rows at least half as wide as its widest (the tail left out).
    # Put in the game for the user to judge by eye, its letters' fit below
    # the other words' (Gemini's drawing 0.54 of the console's fill).
    balloon: bool = False
    # Over a dark label the game draws apart (the Galaxy Map's planets,
    # 2026-12-13): the mean of the texels round the word, which holds the
    # letters' own half tones, drew a grey ring on the label, 13 to 26 where
    # the console has 10 and the label 9; the edge is the darker half of them
    # (typeface_letters.cpp's pieceColours). The other edged words' edges stay
    # the mean, as they were judged.
    label: bool = False
    # Its console letters of one colour (2026-12-14, the Insectron's words):
    # every row takes the lightest texel's, not the row's mean, which its half
    # tones darken where a bar is thinner than a texel: a grey band across the
    # word (typeface_letters.cpp's flatRows). The 100 older words whose
    # console letters are one colour took it on 2026-12-16 (the user, from a
    # sheet of 12 of them, console | the mean | flat): their rows' means had
    # spread 13 to 39 grey levels in the letters' core, where the console's
    # spread 4 to 25 (build/research/padronizar-fontes/faixas). One colour
    # means the lightest texel of each row within 4 levels of the others'.
    flat: bool = False
    # Its console letters' first core row a bevel (2026-12-18, the battle's
    # CHALLENGE!: its flat letters' tops a dark olive, its round ones' a pale
    # gold): that row takes the colour of the row inside it. The renderer
    # drops a first row much darker than the next as a bevel, but here a row
    # of stray texels over it came first, and the bevel's mean spread a grey
    # band over the new letters' tops (the user: "essa pequena sombra"; from
    # a sheet of it, the band, and a pale one, typeface_letters.cpp's
    # pieceColours). Seven words more, their first row 0.62 to 0.80 as light as
    # the next, picked by the user from a sheet (2026-12-22).
    bevel: bool = False
    # Its dark edge the darker half of the console's edge texels, not their
    # mean (2026-12-19, the Insectron's insect sheet: the user asked why
    # Satiety's edge was greyer than Condition:'s). The ten words' console
    # edges are 9 or 10 at the median, but a few of the letters' light texels
    # touch the clear background where the rim is missing, and the mean the
    # renderer took ran 14 to 26 (Satiety 23.5, Condition: 14.4); the darker
    # half is 7.7 to 8.8 in all ten (typeface_letters.cpp's pieceColours,
    # darkRim, as a label's edge is taken). Its opacity stays every edge
    # texel's: the darker half of Cut's on insect01 is the half-clear fringe
    # alone (0x5D of 0x80; the review, 2026-12-21).
    dark_edge: bool = False
    # Its dark edge the console's square block, twice: a cell pixel round each
    # letter, and again a cell pixel right and down of it. The user,
    # 2026-12-22, of "Not enough free space.", from sheets of round edges and
    # shadows: "a sombra não é redonda, ela é quadrada"; of the two square
    # ones, the one whose corners step as the console's.
    block: bool = False
    # Its console letters in relief (2026-12-26, the Insectron's and the
    # Factory's banners, the TURN words, Battle Start!!): how wide their
    # bevelled sides are, in cell pixels, and how much darker than the faces
    # the lower and right ones, one flat tone each (Relief in
    # src/typeface_letters.cpp). Measured on the console's texels: 3 pixels and
    # 0.46 on the banners, 3.5 and 0.54 on the Factory's, 2 and 0.46 on the TURN
    # words. A smooth shade in their place looked wrong (the user, 2026-12-26:
    # the letters good, the shading not). The core is read by its brightest
    # channel (relief_core), the sides with it.
    relief: tuple | None = None
    # A rule under it inside its own shadow (the banners'): its window ends
    # over the rule, and the piece from there down stays the game's, but where a
    # letter's tail crosses it (Erfolg!'s g).
    ruled: bool = False
    # On a light glow of no colour (the Factory's ERROR).
    halo: bool = False
    # Its dark edge a cell pixel deeper at the letters' feet, and nowhere else
    # (the battle's end's "Lv UP!", the user, 2026-12-27: two rows of edge
    # under the word, one under the P's bowl, where a shadow drew two). It
    # follows their outline: straight down from the baseline, the U and the v
    # had a step on each side.
    foot: bool = False
    # Inside a frame the game draws in the same piece, a clear texel from it
    # (2026-12-27: without it the game never swapped OPERATING).
    boxed: bool = False
    # Its dark edge's opacity given, and its colour the darkest of its texels
    # (the place names' letters, 2027-01-01): each letter is a word of its own
    # there, and its edge read from its own texels ran from 0.59 (i, l) to 0.99
    # (the s, cut by its piece's side), one name's letters unlike.
    rim: float = 0.0
    # The name card it is on, the same one for each of the card's words.
    card: Card | None = None
    # On a tag of one colour a row, its box the tag inside its frame, and on a
    # flat shape the word covers in part (2026-12-22; tag_word, shape_word).
    tag: bool = False
    shape: bool = False
    # On a bar of its own colour (the Factory's Complete under a Blueprint):
    # as on a plate, its bar as light as 145 along its middle (strip_kind).
    strip: bool = False
    lang: str | None = None  # of a European language's copy of the picture (EUR_WORDS)


def unswizzle8(buf: bytes, width: int, height: int) -> bytearray:
    """PSMT8 texels from the PSMCT32-swizzled order some TIM2s keep."""
    out = bytearray(width * height)
    for y in range(height):
        for x in range(width):
            block = (y & ~0xF) * width + (x & ~0xF) * 2
            swap = (((y + 2) >> 2) & 1) * 4
            row = (((y & ~3) >> 1) + (y & 1)) & 7
            column = row * width * 2 + ((x + swap) & 7) * 4
            at = block + column + ((y >> 1) & 1) + ((x >> 2) & 2)
            out[y * width + x] = buf[at] if at < len(buf) else 0
    return out


def roughness(idx, width: int) -> int:
    """How many texels differ from the one to their right."""
    return sum(1 for i in range(len(idx) - 1) if (i + 1) % width and idx[i] != idx[i + 1])


def tim2(d: bytes, at: int):
    """(width, height, indices, palette as [(r, g, b, a)] in index order) of
    the 4- or 8-bit TIM2 at `at`."""
    if d[at:at + 4] != b"TIM2":
        raise ValueError("not a TIM2")
    pic = at + (0x80 if d[at + 5] == 1 else 0x10)
    _total, clut_size, image_size, head, _colours = struct.unpack_from("<IIIHH", d, pic)
    clut_type, img_type = d[pic + 0x12], d[pic + 0x13]
    w, h = struct.unpack_from("<HH", d, pic + 0x14)
    pixels = d[pic + head:pic + head + image_size]
    clut = d[pic + head + image_size:pic + head + image_size + clut_size]
    if img_type == 4:
        idx = bytearray(w * h)
        for i, b in enumerate(pixels[:w * h // 2]):
            idx[2 * i] = b & 0xF
            idx[2 * i + 1] = b >> 4
    elif img_type == 5:
        idx = bytearray(pixels[:w * h])
        # Some are kept in the GS's order (always those with format byte 5,
        # some others too, with nothing in the header to say so): the order
        # whose neighbouring texels differ less is the picture.
        swizzled = unswizzle8(idx, w, h)
        if d[pic + 0x10] == 5 or roughness(swizzled, w) < roughness(idx, w):
            idx = swizzled
    else:
        raise ValueError(f"image type {img_type}")
    pal = [tuple(clut[4 * i:4 * i + 4]) for i in range(clut_size // 4)]
    if img_type == 5 and (clut_type & 0x80) == 0 and len(pal) == 256:
        # The 8-bit palettes are stored in the GS's order (blocks of 8 swapped).
        pal = [pal[(i & ~0x18) | ((i & 0x08) << 1) | ((i & 0x10) >> 1)] for i in range(256)]
    return w, h, bytes(idx), pal


#: Slips in the pictures that the game fixes as it registers them
#: (src/art_fixes.cpp), so the hashes here are of what it draws: (entry, TIM2
#: number) -> (the indices replaced, the index they take, how many texels).
#: Pty_02's "Player" and "Party" have opaque magenta at their edges' outer
#: corners, the clear index taken instead.
ART_FIXES = {
    ("menu_pt_b_EN.img", 1): ((74, 83, 90), 98, 14),
}


def fix_art(entry: str, tim: int, idx: bytes) -> bytes:
    """`idx` (a TIM2's indices) as the game draws them: ART_FIXES applied."""
    fix = ART_FIXES.get((entry, tim))
    if fix is None:
        return idx
    slips, clear, count = fix
    found = sum(1 for v in idx if v in slips)
    if found != count:
        raise ValueError(f"{entry}#{tim}: {found} texels of {slips}, not the {count} src/art_fixes.cpp clears")
    return bytes(clear if v in slips else v for v in idx)


FNV_SEED, FNV_PRIME, MASK = 0xCBF29CE484222325, 0x100000001B3, (1 << 64) - 1


def hash_rgba(data: bytes) -> int:
    """FNV-1a over the bytes, as src/typeface_letters.cpp's hashRgba."""
    h = FNV_SEED
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK
    return h


def palette_hash(pal, entries: int) -> int:
    """dq8-gfx's GsTextureCache::hashClutWindow for a CT32 palette (CSM1)."""
    h = 1469598103934665603

    def step(h, value):
        for byte in range(8):
            h = ((h ^ ((value >> (byte * 8)) & 0xFF)) * 1099511628211) & MASK
        return h

    h = step(step(h, 0), 0)
    for i in range(entries):
        r, g, b, a = pal[i] if i < len(pal) else (0, 0, 0, 0)
        h = step(h, r | g << 8 | b << 16 | a << 24)
    return h


def lightness(r, g, b):
    return (3 * r + 6 * g + b) / 10


def core_cells(rgba, w, cw, ch, origins):
    """Each cell's core as coverage 0-1 (a list of rows), by the set's edge
    colour and each row's lightest opaque texel."""
    cells = [[[rgba[(y0 + y) * w + x0 + x] for x in range(cw)] for y in range(ch)] for x0, y0 in origins]
    # The edge: the opaque texels next to a clear one, their mean lightness.
    edge = []
    for cell in cells:
        for y, row in enumerate(cell):
            for x, (r, g, b, a) in enumerate(row):
                if a < 0x40:
                    continue
                near = [cell[yy][xx][3] for yy, xx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1))
                        if 0 <= yy < ch and 0 <= xx < cw]
                if len(near) < 4 or min(near) < 0x20:
                    edge.append(lightness(r, g, b))
    dark = sum(edge) / len(edge) if edge else 0.0
    light = [max([lightness(*t[:3]) for cell in cells for t in cell[y] if t[3] >= 0x70] or [dark])
             for y in range(ch)]
    out = []
    for cell in cells:
        cov = []
        for y, row in enumerate(cell):
            span = light[y] - dark
            cov.append([0.0 if a < 0x70 or span < 24 else
                        max(0.0, min(1.0, (lightness(r, g, b) - dark) / (0.65 * span)))
                        for r, g, b, a in row])
        out.append(cov)
    return out


def pack_reader(disc_folder: Path, lang: str | None):
    """pack -> {entry: data}: the US disc's, or a European language's
    (disc/EU), its pack and entries named by their US names."""
    if lang is None:
        disc = european.disc_from_folder(disc_folder)
        return lambda pack: {e.name: e.data for e in european.pac_read(disc.read(pack))}

    def read(pack):
        name = re.sub(r"_en(?=\.pa[ck]$)", f"_{lang.lower()}", pack, flags=re.IGNORECASE)
        entries = european.pac_read(pages.eur_read(disc_folder, lang, name))
        return {re.sub(r"_" + lang + r"(?=[._])", "_EN", e.name, flags=re.IGNORECASE): e.data for e in entries}
    return read


def load_pieces(disc_folder: Path = ROOT / "disc", names=None, lang: str | None = None):
    """{set name: PieceSet} for the sets asked (all by default), from the US
    pictures, or with `lang` a European language's (the sets its text has).
    A European set alone (menu_eur) is read from the first European language."""
    readers = {}
    packs = {}
    out = {}
    for name, spec in SETS.items():
        if names is not None and name not in names:
            continue
        if lang is not None and spec.text == "en":
            continue
        used = lang if lang is not None else (EUR_LANGS[0] if spec.text == "eur" else None)
        if used not in readers:
            readers[used] = pack_reader(disc_folder, used)
        if (used, spec.pack) not in packs:
            packs[(used, spec.pack)] = readers[used](spec.pack)
        d = packs[(used, spec.pack)][spec.entry]
        at = d.find(b"TIM2")
        for _ in range(spec.tim):
            at = d.find(b"TIM2", at + 4)
        w, h, idx, pal = tim2(d, at)
        if used is None:
            idx = fix_art(spec.entry, spec.tim, idx)
        rgba = [pal[i] if i < len(pal) else (0, 0, 0, 0) for i in idx]
        chars, cw, ch = spec.chars, spec.cw, spec.ch
        if spec.setting:
            pack, entry = spec.setting
            if (used, pack) not in packs:
                packs[(used, pack)] = readers[used](pack)
            lines = packs[(used, pack)][entry].decode("latin-1").splitlines()
            numbers = [int(v) for v in lines[1].split(",") if v.strip()]
            chars, (cw, ch, page) = lines[0], numbers[:3]
            if used is not None:
                # The European setting's accents, one byte each from 0xA0.
                chars = "".join(pages.EUR_ACCENTS[ord(c) - 0xA0] if 0xA0 <= ord(c) < 0xA0 + len(pages.EUR_ACCENTS)
                                else c for c in chars)
            per_row = page // cw
            origins = [((n % per_row) * cw, (n // per_row) * ch) for n in range(len(chars))]
            widths = numbers[3:3 + len(chars)]
            spec = SetSpec(spec.pack, spec.entry, spec.tim, 0, 0, cw, cw, ch, chars, spec.italic, spec.setting,
                           spec.ref, text=spec.text)
        else:
            origins = [(spec.x0 + n * spec.pitch, spec.y0) for n in range(len(chars) + len(spec.signs))]
            widths = [cw] * len(origins)
        # The characters' cores as the set alone gives them (the edge's and
        # the rows' lightness from its cells), the signs' after.
        cores = core_cells(rgba, w, cw, ch, origins[:len(chars)])
        if spec.signs:
            cores += core_cells(rgba, w, cw, ch, origins)[len(chars):]
        chars += spec.signs
        glyphs, variants = [], {}
        for n, c in enumerate(chars):
            img = Image.new("L", (cw, ch))
            img.putdata([int(round(v * 255)) for row in cores[n] for v in row])
            box = img.point(lambda v: 255 if v >= 64 else 0).getbbox()
            ink = (box[0], box[1], box[2] - 1, box[3] - 1) if box else None
            glyphs.append(Glyph(n, c, widths[n], img, ink))
            x0, y0 = origins[n]
            # (width, height, hash, x and y of its corner in the cell): the
            # cell's corner, and for a sign a sprite starting inside the cell
            # too (the small slash, two texels in and one down).
            sizes = [(0, 0, rw, rh) for rw in (widths[n] - 2, widths[n] - 1, widths[n], widths[n] + 1)
                     for rh in (ch - 1, ch, ch + 1)]
            if c in spec.signs:
                sizes += [(ox, oy, cw - ox - dw, ch - oy - dh) for ox, oy in ((1, 0), (2, 0), (0, 1), (1, 1), (2, 1))
                          for dw in (0, 1, 2) for dh in (0, 1, 2)]
            sizes += spec.cuts
            seen = []
            for ox, oy, rw, rh in sizes:
                if rw <= 0 or rh <= 0 or x0 + ox < 0 or x0 + ox + rw > w or y0 + oy + rh > h:
                    continue
                data = bytes(v for y in range(rh) for x in range(rw)
                             for v in rgba[(y0 + oy + y) * w + x0 + ox + x])
                seen.append((rw, rh, hash_rgba(data), ox, oy))
            variants[c] = seen
        out[name] = PieceSet(name, spec, glyphs, palette_hash(pal, 16 if len(pal) <= 16 else 256), variants)
    return out


def button_kind(t):
    """A texel of a word printed on a button: "core" (the word's grey),
    "edge" (its dark edge) or "fill" (the button's blue). typeface_letters.cpp's
    buttonTexel is the same."""
    r, g, b, _ = t
    light = lightness(r, g, b)
    if light < 45:
        return "edge"
    return "core" if b - r < 0x38 and light > 90 else "fill"


def bar_kind(t):
    """A texel of a word printed on a band (the items' MAX): "core" (the
    word's pale blue), "edge" (its dark blue edge, and the band's) or "fill"
    (the band's saturated blue). typeface_letters.cpp's barTexel is the same."""
    r, g, b, _ = t
    light = lightness(r, g, b)
    if light < 70:
        return "edge"
    return "fill" if b - r > 110 and light < 115 else "core"


def art_kind(t):
    """A texel of a word printed on art (the Revelation Flow's title on the
    frame's wood): "word" (its lavender core, grey bevel, black edge: blue as
    much as red or more) or "art" (the wood and the frame, red well above
    blue). typeface_letters.cpp's artTexel is the same."""
    r, g, b, a = t
    return "word" if a >= 0x40 and b + 4 >= r else "art"


def plate_kind(t):
    """A texel of a word printed on a plate of its own colour (the Factory's
    Complete on its gold oval): "core" (the word's light gold, 131 and over;
    the oval inside its rim is 70 to 129), "edge" (its dark edge, under 50)
    or "fill" (the plate). typeface_letters.cpp's plateTexel is the same."""
    r, g, b, _ = t
    light = lightness(r, g, b)
    return "edge" if light < 50 else "core" if light >= 131 else "fill"


def strip_kind(t):
    """A texel of a word printed on a bar of its own colour (the Factory's
    Complete under a Blueprint): as plate_kind, the bar up to 145 along its
    middle. typeface_letters.cpp's stripTexel is the same."""
    r, g, b, _ = t
    light = lightness(r, g, b)
    return "edge" if light < 50 else "core" if light >= 150 else "fill"


def balloon_kind(t):
    """A texel of a word printed on a balloon of its own colour (the "SHOP"
    over the shopkeeper, gold on a gold oval): "core" (the word's light gold,
    131 and over), "edge" (its dark edge, under 75: lighter than the
    Factory's plate's, 42 to 68) or "fill" (the balloon inside its rim, 82 to
    130, and the letters' shaded middles as dark as it).
    typeface_letters.cpp's balloonTexel is the same."""
    r, g, b, _ = t
    light = lightness(r, g, b)
    return "edge" if light < 75 else "core" if light >= 131 else "fill"


def balloon_shine(rgba, w, x0, y0, bw, bh):
    """The texels of a balloon word's box that are the oval's own shine, a
    shade lighter than it over the middle (131 to 147) and level with the tops
    of the taller European words: the runs of eight and more texels under 150
    in a row, longer than any stroke. Left out of the word's core; the game
    puts the balloon back over them as over the letters."""
    shine = set()
    for y in range(y0, y0 + bh):
        run = []
        for x in range(x0, x0 + bw + 1):
            t = rgba[y * w + x] if x < x0 + bw else None
            if t and balloon_kind(t) == "core" and lightness(*t[:3]) < 150:
                run.append((x, y))
                continue
            if len(run) >= 8:
                shine.update(run)
            run = []
    return shine


def frame_core(t):
    """A texel of the lilac core of a word printed on its frame's metal (the
    shop's "Shop" title): light and well bluer than red. The metal is as
    blue but darker; the frame's light rail under the word is as light but
    grey. typeface_letters.cpp's frameCore is the same."""
    r, g, b, a = t
    return a >= 0x40 and lightness(r, g, b) >= 150 and b - r >= 30


def frame_word(rgba, w, h, x, y):
    """A texel of a word printed on its frame's metal: its core, or a texel
    touching the core (eight ways) darker than the core is, its bevel and
    its black edge (the rail's light grey beside the p's tail is the
    frame's). typeface_letters.cpp's frameWord is the same."""
    t = rgba[y * w + x]
    if frame_core(t):
        return True
    if t[3] < 0x40 or lightness(t[0], t[1], t[2]) >= 150:
        return False
    return any(frame_core(rgba[ny * w + nx]) for ny in range(max(0, y - 1), min(h, y + 2))
               for nx in range(max(0, x - 1), min(w, x + 2)))


def panel_light(t):
    """A light texel of a word on a panel (the battle's "Suggestions"
    balloon): the word's grey core and bevel or the frame's, not the panel's
    dark grey. typeface_letters.cpp's panelLight is the same."""
    r, g, b, a = t
    return a >= 0x40 and lightness(r, g, b) >= 70


def panel_frame(rgba, w, x0, y0, bw, bh):
    """The frame's texels in a panel word's box (as (x, y) in it): its light
    texels joined, side by side, to a light texel just outside the box. The
    word's letters can reach the box's edge (the g's tails its bottom row),
    the frame's run on outside it (its top line, the curl).
    Joined there by two texels of 76 and over: the V of "Vorschläge" touches
    the frame's line by a half tone of 74.
    typeface_letters.cpp's panelFrame is the same."""
    h = len(rgba) // w
    light = lambda x, y: 0 <= x < w and 0 <= y < h and panel_light(rgba[y * w + x])
    clear = lambda x, y: light(x, y) and lightness(*rgba[y * w + x][:3]) >= 76
    frame = {(x, y) for y in range(bh) for x in range(bw)
             if clear(x0 + x, y0 + y) and ((x == 0 and clear(x0 - 1, y0 + y)) or (x == bw - 1 and clear(x0 + bw, y0 + y))
                                           or (y == 0 and clear(x0 + x, y0 - 1))
                                           or (y == bh - 1 and clear(x0 + x, y0 + bh)))}
    todo = list(frame)
    while todo:
        x, y = todo.pop()
        for n in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= n[0] < bw and 0 <= n[1] < bh and n not in frame and light(x0 + n[0], y0 + n[1]):
                frame.add(n)
                todo.append(n)
    return frame


def tag_word(cell):
    """A word on a tag of one colour a row (the insect sheet's Larva and
    Adult), `cell` its box's rows, the tag inside its frame: (its light
    texels, each row's colour). The core is 142 of lightness and over (the
    tags run from 141, the Italian Larva's, down to 66); a texel of 100 and over beside it (four
    ways) is its half tone, the tag never touching the core. A row's colour
    is its lightest texel two or more from any core texel: the word's edge and
    soft shadow only darken it. A row the word covers from end to end (the
    European "Adulto") takes the colour of the clean row above it, or of the
    first one below; one darker than the row below it takes that row's (the tags
    only darken downward: beside the German "Erwach-" the only free texels of two
    rows are blends with its edge). typeface_letters.cpp's tagWord is the same."""
    bh, bw = len(cell), len(cell[0])
    core = {(x, y) for y in range(bh) for x in range(bw) if lightness(*cell[y][x][:3]) >= 142}
    light = core | {(x, y) for y in range(bh) for x in range(bw) if lightness(*cell[y][x][:3]) >= 100
                    and core & {(x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)}}
    rows = []
    for y in range(bh):
        free = [cell[y][x] for x in range(bw)
                if not any((x + dx, y + dy) in core for dx in (-1, 0, 1) for dy in (-1, 0, 1))]
        rows.append(max(free, key=lambda t: lightness(*t[:3])) if free else rows[-1] if rows else None)
    first = next((r for r in rows if r is not None), None)
    rows = [first if r is None else r for r in rows]
    for y in range(bh - 2, -1, -1):
        if lightness(*rows[y][:3]) < lightness(*rows[y + 1][:3]):
            rows[y] = rows[y + 1]
    return light, rows


def shape_word(cell):
    """A word on a flat shape it covers in part (the shop's "ALL" on a head's
    outline), `cell` its box's rows: (its light texels, the texels that are
    the word's: those, what touches them (eight ways), and the texels under 20
    of lightness three or less away, its edge: 10, a shape's own rim 26 and
    over). Light: 90 and over (the shapes are 37 and 73). In a box with no
    clear texel (the framed S, all inside its frame) every texel but the
    commonest of the others, the shape's colour, is the word's.
    typeface_letters.cpp's shapeWord is the same."""
    bh, bw = len(cell), len(cell[0])
    light = {(x, y) for y in range(bh) for x in range(bw)
             if cell[y][x][3] >= 0x40 and lightness(*cell[y][x][:3]) >= 90}
    near = lambda x, y, r: any((x + dx, y + dy) in light for dx in range(-r, r + 1) for dy in range(-r, r + 1))
    taken = {(x, y) for y in range(bh) for x in range(bw) if cell[y][x][3]
             and (near(x, y, 1) or (lightness(*cell[y][x][:3]) < 20 and near(x, y, 3)))}
    if all(t[3] for row in cell for t in row):
        behind = Counter(tuple(cell[y][x]) for y in range(bh) for x in range(bw) if (x, y) not in taken)
        if behind:
            fill = behind.most_common(1)[0][0]
            taken |= {(x, y) for y in range(bh) for x in range(bw) if tuple(cell[y][x]) != fill}
    return light, taken


#: The name cards' shadow (dx, dy, sigma, strength), one for the 51 of them:
#: the letters' cover blurred and raised, at most 1, then drawn at the
#: console's 0.84 of opacity (cardJob in src/typeface_letters.cpp): flat and
#: dark right at the letters, gone six texels away. A fit for each word, which
#: shadow_core makes with neither limit, came out wider and paler.
CARD_SHADOW = (0, 0, 2.25, 2.5)


def relief_core(rgba, w, x0, y0, bw, bh):
    """The core of letters drawn in relief, as coverage (rows): lit faces and
    dark lower sides, down to a third as light as the faces and dark blue or
    red, which core_cells and shadow_core take for the edge or the shadow. A
    texel's brightest channel by its alpha tells them from both: the sides
    are 90 and over, the dark texels round the letters 45 and under."""
    lit = lambda t: max(t[:3]) * min(t[3], 128) / 128
    return [[max(0.0, min(1.0, (lit(rgba[(y0 + y) * w + x0 + x]) - 50) / 40)) for x in range(bw)] for y in range(bh)]


def halo_texel(t) -> bool:
    """A light glow's texel, or one between it and the letters' dark edge: see-
    through and of no colour, as typeface_letters.cpp's haloTexel tells it."""
    return 0 < t[3] <= 0x60 and lightness(*t[:3]) >= 90 and max(t[:3]) - min(t[:3]) < 48


def shadow_core(rgba, w, x0, y0, bw, bh, edge=False, relief=False):
    """A shadowed word's core as coverage (rows), and its shadow fitted: the
    core is its light texels (their alpha, toward their row's lightest), the
    shadow its dark ones; the shadow taken as the core blurred, moved and
    faded, (dx, dy, sigma, strength) the closest. With an edge as well, the
    shadow is fitted to the dark texels the edge (a pixel round the core)
    does not reach."""
    from PIL import ImageFilter
    cell = [[rgba[(y0 + y) * w + x0 + x] for x in range(bw)] for y in range(bh)]
    top = max(lightness(*t[:3]) for row in cell for t in row if t[3])
    dark = [[t[3] / 128 if t[3] and lightness(*t[:3]) < 0.35 * top else 0.0 for t in row] for row in cell]
    rows_light = [max([lightness(*t[:3]) for t in row if t[3] >= 0x70] or [top]) for row in cell]
    core = [[min(1.0, t[3] / 127) * max(0.0, min(1.0, (lightness(*t[:3]) - 0.35 * top)
                                                     / max(1.0, 0.5 * (light - 0.35 * top))))
             if t[3] else 0.0 for t in row] for row, light in zip(cell, rows_light)]
    if relief:
        core = relief_core(rgba, w, x0, y0, bw, bh)
        dark = [[t[3] / 128 if c < 0.3 else 0.0 for t, c in zip(row, line)] for row, line in zip(cell, core)]
    img = Image.new("L", (bw, bh))
    img.putdata([int(round(v * 255)) for row in core for v in row])
    ring = list(img.filter(ImageFilter.MaxFilter(3)).getdata()) if edge else None
    best = None
    for sigma in (0.5, 0.8, 1.1, 1.5, 2.0, 2.5, 3.0):
        blurred = img.filter(ImageFilter.GaussianBlur(sigma))
        b = list(blurred.getdata())
        for dy in (0, 1, 2):
            for dx in (0, 1, 2):
                pairs = []
                for y in range(bh):
                    for x in range(bw):
                        if core[y][x] >= 0.3 or (ring and ring[y * bw + x] >= 128):
                            continue
                        sx, sy = x - dx, y - dy
                        value = b[sy * bw + sx] / 255 if 0 <= sx < bw and 0 <= sy < bh else 0.0
                        pairs.append((value, dark[y][x]))
                den = sum(v * v for v, _ in pairs)
                k = max(0.0, min(2.0, sum(v * s for v, s in pairs) / den)) if den else 0.0
                err = sum((k * v - s) ** 2 for v, s in pairs)
                if best is None or err < best[0]:
                    best = (err, (dx, dy, sigma, k))
    return core, best[1]


def word_picture_palettes(disc_folder: Path, lang: str) -> dict:
    """{palette hash: picture} of a European language's copies of the WORDS
    pictures (a picture the language has no copy of left out, one the same
    texel for texel as the English, the Spanish ERROR's, and the name cards,
    which the game knows by the whole picture's texels)."""
    read, read_us = pack_reader(disc_folder, lang), pack_reader(disc_folder, None)
    packs = {}
    us = {}

    def picture(d, tim):
        at = d.find(b"TIM2")
        for _ in range(tim):
            at = d.find(b"TIM2", at + 4)
        return tim2(d, at)
    out = {}
    for pack, entry, tim, words in WORDS:
        if any("card" in "".join(style).split() for _, _, _, _, _, *style in words):
            continue
        try:
            if pack not in packs and pack.lower().endswith(".img"):
                name = re.sub(r"_en(?=\.img$)", f"_{lang.lower()}", pack, flags=re.IGNORECASE)
                packs[pack] = {entry: pages.eur_read(disc_folder, lang, name)}
            elif pack not in packs:
                packs[pack] = read(pack)
        except ValueError:
            packs[pack] = {}
        d = packs[pack].get(entry)
        if d is None:
            continue
        w, h, idx, pal = picture(d, tim)
        if not pack.lower().endswith(".img"):
            if pack not in us:
                us[pack] = read_us(pack)
            if entry in us[pack] and (w, h, idx, pal) == picture(us[pack][entry], tim):
                continue
        out[palette_hash(pal, 16 if len(pal) <= 16 else 256)] = f"{lang} {entry}#{tim}"
    return out


def same_pictures(disc, name: str) -> tuple:
    """`name`, a loose picture file, and the others of its folder that hold the
    same picture (all but the name in their headers), the folder left out. Not
    the European languages' copies: the one alike (Rosencaster's, e005) is in a
    file no scene asks for."""
    def picture(file):
        data = disc.read(file)
        return data[data.find(b"TIM2"):]

    folder = name.lower().rpartition("\\")[0]
    mine = picture(name)
    others = sorted(n for n in disc.names() if n and n.lower().rpartition("\\")[0] == folder
                    and n.lower() != name.lower() and picture(n) == mine)
    return tuple(n.lower().rpartition("\\")[2] for n in (name, *others))


def european_cards(disc_folder: Path) -> dict:
    """{path: data} of the European languages' name cards (disc/EU), read once."""
    if disc_folder not in EUR_CARDS:
        found = EUR_CARDS[disc_folder] = {}
        for lang in ("FR", "DE", "ES", "IT"):
            data = (disc_folder / "EU" / f"{lang}.DAT").read_bytes()
            for line in (disc_folder / "EU" / f"{lang}.idx").read_text(encoding="utf-8").splitlines():
                fields = line.split("\t")
                if len(fields) == 3 and re.match(r"event\\(boss|area_master)_name\\", fields[0], re.IGNORECASE):
                    at = int(fields[1]) * 2048
                    found[fields[0].lower()] = data[at:at + int(fields[2])]
    return EUR_CARDS[disc_folder]


EUR_CARDS = {}


def european_card(name: str, lang: str) -> str:
    """The language's file of an English card's (event\\boss_name\\en\\e001_bn_en.img)."""
    lang = lang.lower()
    return re.sub(r"_en(?=\.img$)", f"_{lang}", name.lower().replace("\\en\\", f"\\{lang}\\"))


def same_european_pictures(disc_folder: Path, name: str) -> tuple:
    """`name`, a language's card, and the others of the four languages that
    hold the same picture ("Seed" is one picture in all of them), the folders
    left out: one row of EUR_WORDS, the first language's, is for them all."""
    cards = european_cards(disc_folder)

    def picture(file):
        return cards[file][cards[file].find(b"TIM2"):]

    mine = picture(name)
    others = sorted(n for n in cards if n != name and picture(n) == mine)
    return tuple(n.rpartition("\\")[2] for n in (name, *others))


def name_card(entry: str, files: tuple, rgba, w: int, h: int, boxes) -> Card:
    """The card of a picture whose words are all marked "card", at `boxes`."""
    if any(rgba[y * w + x][3] and not any(bx <= x < bx + bw and by <= y < by + bh for bx, by, bw, bh in boxes)
           for y in range(h) for x in range(w)):
        raise ValueError(f"{entry}: a card's picture holds only its words")
    inked = [t for t in rgba[:w * h] if t[3]]
    top = max(lightness(*t[:3]) for t in inked)
    letters = [t for t in inked if t[3] >= 0x70 and lightness(*t[:3]) >= 0.97 * top]
    dark = [t for t in inked if lightness(*t[:3]) < 0.35 * top]
    strength = sum(t[3] for t in dark)
    if not letters or not dark:
        raise ValueError(f"{entry}: a card is light letters over a dark shadow")
    return Card(files, (w, h), hash_rgba(bytes(v for t in rgba[:w * h] for v in t)),
                tuple(int(sum(t[c] for t in letters) / len(letters) + 0.5) for c in range(3)),
                tuple(int(sum(t[c] * t[3] for t in dark) / strength + 0.5) for c in range(3)))


def load_words(disc_folder: Path = ROOT / "disc"):
    """[Word] of all_words: each word's box (the texels with ink in its window),
    the hash of the box's texels, its core (as core_cells takes it, from the
    word's own edge and rows) and the picture's palette hash. Without the
    European text's files (disc/EU) only WORDS, which come first: their
    numbers are the table's all the same."""
    disc = european.disc_from_folder(disc_folder)
    rows = all_words()
    if not (disc_folder / "EU").is_dir():
        rows = rows[:len(WORDS)]
        if multiprocessing.current_process().name == "MainProcess":
            print(f"{disc_folder / 'EU'} is missing: the European words and the place names' are left out "
                  f"(python setup.py extract-european)", file=sys.stderr)
    packs = {}
    out = []
    for lang, pack, us_entry, tim, words in rows:
        loose = pack.lower().endswith(".img")
        entry = re.sub(r"_EN(?=\.img$)", f"_{lang}", us_entry) if lang else us_entry
        if lang and loose:
            entry = european_card(us_entry, lang)
        if (lang, pack) not in packs:
            if lang and loose:
                # A name card: the language's own file.
                packs[lang, pack] = {us_entry: european_cards(disc_folder)[european_card(pack, lang)]}
            elif lang:
                packs[lang, pack] = pack_reader(disc_folder, lang)(pack)
            elif pack.lower().endswith(".img"):
                # A loose picture file (an IM3), its entry its own name.
                packs[lang, pack] = {entry: disc.read(pack)}
            else:
                packs[lang, pack] = {e.name: e.data for e in european.pac_read(disc.read(pack))}
        d = packs[lang, pack][us_entry]
        at = d.find(b"TIM2")
        for _ in range(tim):
            at = d.find(b"TIM2", at + 4)
        w, h, idx, pal = tim2(d, at)
        idx = fix_art(entry, tim, idx)
        rgba = [pal[i] if i < len(pal) else (0, 0, 0, 0) for i in idx]
        palette = palette_hash(pal, 16 if len(pal) <= 16 else 256)
        for text, wx, wy, ww, wh, *style in words:
            flags = style[0].split() if style else []
            named = dict(f.split("=", 1) for f in flags if "=" in f)
            backings = {"button", "bar", "art", "plate", "panel", "screen", "frame", "balloon", "tag", "shape", "strip"} & set(flags)
            if len(backings) > 1 and backings & {"frame", "balloon", "tag", "shape", "strip"}:
                raise ValueError(f"{entry}#{tim}: {text!r}: one backing, not {sorted(backings)}")
            if "card" in flags and (backings or "label" in flags or "shadow" not in flags):
                raise ValueError(f"{entry}#{tim}: {text!r}: card is for a shadowed word on a clear background")
            if "label" in flags and (backings or "shadow" in flags or any(f.startswith(("band=", "ring=")) for f in flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: label is for a plain edged word")
            if "flat" in flags and (backings - {"tag", "shape"} or {"label", "card"} & set(flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: flat is for a word on a clear background, a tag or a shape")
            if "bevel" in flags and (backings or {"label", "card", "flat"} & set(flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: bevel is for a word of shaded rows on a clear background")
            if "darkedge" in flags and (backings - {"shape"} or {"label", "card", "shadow"} & set(flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: darkedge is for an edged word on a clear background or a shape")
            if "block" in flags and ({"label", "card", "shadow"} & set(flags) or any(f.startswith(("band=", "ring=")) for f in flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: block is an edged word's whole edge, with no shadow")
            if {"relief", "ruled"} & (set(named) | set(flags)) and (
                    backings - (set() if "ruled" in flags else {"shape"})
                    or {"label", "card", "flat", "bevel", "darkedge", "block"} & set(flags)
                    or ("shape" in flags and ({"shadow", "halo"} & set(flags) or "band" in named))):
                raise ValueError(f"{entry}#{tim}: {text!r}: relief= and ruled are for a word of shaded rows on a clear background, "
                                 "relief= alone on a shape too")
            if "boxed" in flags and (backings or {"label", "card", "flat", "bevel", "darkedge", "block", "ruled", "halo", "foot"} & set(flags)
                                     or "relief" in named):
                raise ValueError(f"{entry}#{tim}: {text!r}: boxed is for an edged or shadowed word on a clear background")
            if "rim" in named and ("relief" not in named or backings or "band" in named
                                   or {"ruled", "halo", "foot", "boxed", "shadow"} & set(flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: rim= is for a word with relief= alone on a clear background")
            if "foot" in flags and (backings or {"label", "card", "shadow", "flat", "bevel", "darkedge", "block", "ruled"} & set(flags)
                                    or {"relief", "band"} & set(named)):
                raise ValueError(f"{entry}#{tim}: {text!r}: foot is for a plain edged word of shaded rows")
            if "halo" in flags and (backings or {"label", "card", "flat", "bevel", "darkedge", "block", "ruled"} & set(flags)
                                    or not {"shadow", "edge"} <= set(flags)):
                raise ValueError(f"{entry}#{tim}: {text!r}: halo is for a word with \"shadow edge\" on a clear background")
            ink = [(x, y) for y in range(wy, min(h, wy + wh)) for x in range(wx, min(w, wx + ww))
                   if rgba[y * w + x][3] and ("art" not in flags or art_kind(rgba[y * w + x]) == "word")
                   and ("plate" not in flags or plate_kind(rgba[y * w + x]) == "core")
                   and ("strip" not in flags or strip_kind(rgba[y * w + x]) == "core")
                   and ("balloon" not in flags or balloon_kind(rgba[y * w + x]) == "core")
                   and ("frame" not in flags or frame_word(rgba, w, h, x, y))]
            if not ink:
                raise ValueError(f"{entry}#{tim}: no ink for {text!r}")
            x0, y0 = min(x for x, _ in ink), min(y for _, y in ink)
            bw, bh = max(x for x, _ in ink) - x0 + 1, max(y for _, y in ink) - y0 + 1
            data = bytes(v for y in range(bh) for x in range(bw) for v in rgba[(y0 + y) * w + x0 + x])
            shadow = None
            if "shadow" in flags:
                read = [(0, 0, 0, 0) if halo_texel(t) else t for t in rgba] if "halo" in flags else rgba
                core, shadow = shadow_core(read, w, x0, y0, bw, bh, "edge" in flags, "relief" in named)
                if "halo" in flags:
                    shadow = (0, 0, 1.0, 1.0)  # the glow is drawn in its place
                if "card" in flags:
                    shadow = CARD_SHADOW
            elif "relief" in named and "shape" not in flags:
                core = relief_core(rgba, w, x0, y0, bw, bh)
            elif "button" in flags:
                # Printed on a button: the button's fill cleared out of the
                # box first, the word's core then read as any word's.
                cleared = list(rgba)
                for y in range(y0, y0 + bh):
                    for x in range(x0, x0 + bw):
                        if button_kind(rgba[y * w + x]) == "fill":
                            cleared[y * w + x] = (0, 0, 0, 0)
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            elif {"plate", "balloon", "strip"} & set(flags):
                # Printed on a plate (a balloon, a bar): the plate cleared out of
                # the box, and the core read flat (it shades down to near the
                # plate's own lightness, which would read as a lighter stroke).
                cleared = list(rgba)
                kind_of = balloon_kind if "balloon" in flags else strip_kind if "strip" in flags else plate_kind
                shine = balloon_shine(rgba, w, x0, y0, bw, bh) if "balloon" in flags else ()
                for y in range(y0, y0 + bh):
                    for x in range(x0, x0 + bw):
                        kind = "fill" if (x, y) in shine else kind_of(rgba[y * w + x])
                        cleared[y * w + x] = ((0, 0, 0, 0) if kind == "fill" else (230, 230, 230, 0x7F) if kind == "core"
                                              else rgba[y * w + x])
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            elif "frame" in flags:
                # Printed on its frame's metal: the frame's texels (all but
                # the word's core and what touches it, darker) cleared out of
                # the box.
                cleared = list(rgba)
                for y in range(y0, y0 + bh):
                    for x in range(x0, x0 + bw):
                        if not frame_word(rgba, w, h, x, y):
                            cleared[y * w + x] = (0, 0, 0, 0)
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            elif "art" in flags:
                # Printed on art: the art's texels cleared out of the box.
                cleared = list(rgba)
                for y in range(y0, y0 + bh):
                    for x in range(x0, x0 + bw):
                        if art_kind(rgba[y * w + x]) == "art":
                            cleared[y * w + x] = (0, 0, 0, 0)
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            elif "screen" in flags:
                # Printed on one colour filling a whole picture (the GAME
                # OVER's black): the box's commonest colour cleared out of it,
                # and its other texels but the light ones of one colour, the
                # rim's (those beside a light texel, as typeface_letters.cpp
                # reads the edge's), so the core is the light texels alone:
                # read against the rim and its glow, its blue half as light,
                # it took a texel of rim round the letters for core (the ink
                # 269x22, the light 267x20; 2026-12-10).
                box_texels = [rgba[(y0 + y) * w + x0 + x] for y in range(bh) for x in range(bw)]
                fill = Counter(box_texels).most_common(1)[0][0]
                lit = {(x, y) for y in range(bh) for x in range(bw) if panel_light(rgba[(y0 + y) * w + x0 + x])}
                rim = [rgba[(y0 + y) * w + x0 + x] for y in range(bh) for x in range(bw)
                       if (x, y) not in lit and rgba[(y0 + y) * w + x0 + x] != fill
                       and rgba[(y0 + y) * w + x0 + x][3] >= 0x40
                       and any(n in lit for n in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)))]
                edge = tuple(int(sum(t[c] for t in rim) / len(rim) + 0.5) for c in range(3)) + (0x7F,)
                cleared = list(rgba)
                for y in range(bh):
                    for x in range(bw):
                        t = rgba[(y0 + y) * w + x0 + x]
                        if t == fill:
                            cleared[(y0 + y) * w + x0 + x] = (0, 0, 0, 0)
                        elif (x, y) not in lit:
                            cleared[(y0 + y) * w + x0 + x] = edge
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            elif "panel" in flags:
                # Printed on a panel: the frame's texels cleared out of the
                # box, and its other texels but the word's light ones of one
                # dark colour (its opaque dark texels' mean: alpha 0x78 and
                # over, of the console's 0x80), so the core is
                # read against its own edge as any word's (a row of the frame's
                # line alone would read its darker texels as core).
                frame = panel_frame(rgba, w, x0, y0, bw, bh)
                dark = [rgba[(y0 + y) * w + x0 + x] for y in range(bh) for x in range(bw) if (x, y) not in frame
                        and rgba[(y0 + y) * w + x0 + x][3] >= 0x78 and not panel_light(rgba[(y0 + y) * w + x0 + x])]
                edge = tuple(int(sum(t[c] for t in dark) / len(dark) + 0.5) for c in range(3)) + (0x7F,)
                cleared = list(rgba)
                for y in range(bh):
                    for x in range(bw):
                        t = rgba[(y0 + y) * w + x0 + x]
                        if (x, y) in frame:
                            cleared[(y0 + y) * w + x0 + x] = (0, 0, 0, 0)
                        elif t[3] and not panel_light(t):
                            cleared[(y0 + y) * w + x0 + x] = edge
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            elif "tag" in flags or "shape" in flags:
                # Printed on a tag or a flat shape: all but the word's light
                # texels takes its edge's colour (the mean of its texels under
                # 45 of lightness), so the core is read against its own edge;
                # on a shape, what is not the word's is cleared.
                cell = [[rgba[(y0 + y) * w + x0 + x] for x in range(bw)] for y in range(bh)]
                if "tag" in flags:
                    light, rows = tag_word(cell)
                    if None in rows or any(t[3] < 0x40 for row in cell for t in row):
                        raise ValueError(f"{entry}#{tim}: {text!r}: a tag's box is its inside, each row with clean texels")
                    taken = {(x, y) for y in range(bh) for x in range(bw)}
                else:
                    light, taken = shape_word(cell)
                dark = [cell[y][x] for x, y in taken - light if lightness(*cell[y][x][:3]) < 45 and cell[y][x][3] >= 0x40]
                edge = tuple(int(sum(t[c] for t in dark) / len(dark) + 0.5) for c in range(3)) + (0x7F,)
                cleared = list(rgba)
                for y in range(bh):
                    for x in range(bw):
                        if (x, y) not in light:
                            cleared[(y0 + y) * w + x0 + x] = edge if (x, y) in taken else (0, 0, 0, 0)
                core = (relief_core(cleared, w, x0, y0, bw, bh) if "relief" in named
                        else core_cells(cleared, w, bw, bh, [(x0, y0)])[0])
            elif "bar" in flags:
                # Printed on a band: in the band's rows (opaque at both ends
                # of the box) all but the word's core takes its edge's colour
                # (the mean of its edge in the other rows), so the core is read
                # against its own edge as any word's.
                rows = [y for y in range(y0, y0 + bh)
                        if rgba[y * w + x0][3] >= 0x40 and rgba[y * w + x0 + bw - 1][3] >= 0x40]
                edges = [rgba[y * w + x] for y in range(y0, y0 + bh) if y not in rows for x in range(x0, x0 + bw)
                         if rgba[y * w + x][3] >= 0x40 and bar_kind(rgba[y * w + x]) == "edge"]
                if not edges:
                    raise ValueError(f"{entry}#{tim}: {text!r} has no edge outside its band's rows")
                # Rounded as typeface_letters.cpp rounds it (halves up).
                edge = tuple(int(sum(t[c] for t in edges) / len(edges) + 0.5) for c in range(3)) + (0x7F,)
                cleared = list(rgba)
                for y in rows:
                    for x in range(x0, x0 + bw):
                        if bar_kind(rgba[y * w + x]) != "core":
                            cleared[y * w + x] = edge
                core = core_cells(cleared, w, bw, bh, [(x0, y0)])[0]
            else:
                core = core_cells(rgba, w, bw, bh, [(x0, y0)])[0]
            img = Image.new("L", (bw, bh))
            img.putdata([int(round(v * 255)) for row in core for v in row])
            box = img.point(lambda v: 255 if v >= 64 else 0).getbbox()
            core_ink = (box[0], box[1], box[2] - 1, box[3] - 1) if box else None
            if "band" in named:
                dx, dy, blur, strength = named["band"].split(",")
                shadow = (int(dx), int(dy), float(blur), float(strength))
            edged = "band" in named or ("shadow" in flags and "edge" in flags)
            if "shade" in named and not (edged and 0.0 < float(named["shade"]) <= 1.0):
                raise ValueError(f"{text}: shade= is for a shadowed word's edge (\"shadow edge\" or band=), over 0 up to 1")
            out.append(Word(text, f"{entry}#{tim}", (x0, y0, bw, bh), palette, hash_rgba(data),
                            Glyph(0, text, bw, img, core_ink), "i" in flags, "sc" in flags,
                            {c: g for c, g in named.items() if len(c) == 1}, shadow,
                            int(named["grow"]) if "grow" in named else None, "button" in flags,
                            float(named["scale"]) if "scale" in named else None, "spaced" in flags,
                            "bar" in flags, "art" in flags, named.get("face"), named.get("type"),
                            tuple(float(v) for v in named["place"].split(",")) if "place" in named else None,
                            int(named.get("thin", 0)),
                            tuple(float(v) for v in named["set"].split(",")) if "set" in named else None,
                            "plate" in flags,
                            float(named.get("shade", 1.0)) if edged else 0.0,
                            float(named.get("ring", 1.0)), named.get("pens"), "panel" in flags, "screen" in flags,
                            "frame" in flags, "balloon" in flags, "label" in flags, "flat" in flags,
                            bevel="bevel" in flags, dark_edge="darkedge" in flags,
                            tag="tag" in flags, shape="shape" in flags, strip="strip" in flags, block="block" in flags,
                            relief=tuple(float(v) for v in named["relief"].split(",")) if "relief" in named else None, ruled="ruled" in flags,
                            halo="halo" in flags, foot="foot" in flags, rim=float(named.get("rim", 0.0)),
                            boxed="boxed" in flags, lang=lang))
        marked = ["card" in (style[0].split() if style else []) for _, _, _, _, _, *style in words]
        if any(marked):
            if not all(marked) or len(words) > 2:
                raise ValueError(f"{entry}#{tim}: a card is one word or two, each marked \"card\"")
            files = same_european_pictures(disc_folder, european_card(pack, lang)) if lang else same_pictures(disc, pack)
            card = name_card(entry, files, rgba, w, h, [word.box for word in out[-len(words):]])
            for word in out[-len(words):]:
                word.card = card
    return out


def sized_key(word: Word) -> str:
    """A word's key in its family's "words" (strokes/letters_NAME.json) where
    the console has its text in two sizes (MASTERED): the text and its em
    across."""
    return f"{word.text} {word.held[0]:g}"


def letter_runs(word: Word, core: int = 64):
    """[(char, x0, x1)]: each letter of a word and its core's columns
    (inclusive, at `core` alpha or more), from the runs of inked columns; a
    word whose runs are not its letters (letters touching) stops the tools."""
    cell = word.glyph.cell
    cols = [any(cell.getpixel((x, y)) >= core for y in range(cell.height)) for x in range(cell.width)]
    runs, x = [], 0
    while x < len(cols):
        if cols[x]:
            s = x
            while x < len(cols) and cols[x]:
                x += 1
            runs.append((s, x - 1))
        else:
            x += 1
    letters = word.text.replace(" ", "")
    if len(runs) != len(letters):
        raise SystemExit(f"{word.text!r} ({word.picture}): {len(runs)} runs of ink for {len(letters)} letters")
    return [(c, x0, x1) for c, (x0, x1) in zip(letters, runs)]
