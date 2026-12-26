"""The game fonts drawn into typefaces of their own: the message font's
(pages.FONTS), Rogue Letters; the names', Rogue Letters Names; and two from
the menus' picture words (word_letters.SOURCES): the title screen's
capitals, Rogue Letters Title, and the Factory's title, Rogue Letters
Factory. The first three are pen strokes (STROKE_FONTS; stroke_fit.use()
points the stroke tools at one); the Factory's is a typeface's letters
moved toward the console's (source; adapt_font.py)."""
from dataclasses import dataclass


@dataclass(frozen=True)
class Profile:
    skeletons: str  # the module of its skeletons (SKELETONS, LIMIT_FOR, PULL_FOR, GLYPH_FOR); "" for a source's
    table: str  # where the fit leaves its glyphs, beside the tools
    base: str  # make_table.py's fit of Andika to it, beside the tools
    folder: str  # its files' folder under build/typeface/strokes ("" that folder itself)
    family: str
    ps_name: str  # the PostScript name, and the file's
    modified: int  # the font's modified date, fixed (seconds since 1904): the same table builds the same file
    after: str  # what its letters follow, for the font's description
    what: str  # the font's description
    # The fit's terms (stroke_fit.py's --fair, --smooth, --join) by default:
    # the message font's table was fitted before them, so its glyphs fit
    # again as their neighbours were.
    fair: float = 0.0
    smooth: float = 0.0
    join: float = 0.0
    # The Andika its glyphs take the places of (and the base fit is of):
    # the words show Andika Bold today.
    andika: str = "Andika-Regular.ttf"
    # The typeface its letters are taken from (under thirdparty/fonts), for a
    # font that is not pen strokes: adapt_font.py moves them toward the
    # console's, build_font.py makes the font from them.
    source: str = ""


PROFILES = {
    "normal": Profile("skeletons", "strokes.json", "andika_fit.json", "", "Rogue Letters", "RogueLetters-Regular",
                      # the first build's, 2026-11-25 01:27:29
                      3878414849, "after the message font of the PlayStation 2 game",
                      "The letters of Rogue Galaxy Recompiled's message font, drawn as pen strokes"),
    # The menus' own font (menu_font_EN.img: item commands, Allies, shops, and
    # the pause screen's lines) is the message font's design with another t
    # and l: the t's foot short and level where the message font's hooks up,
    # the l straight on a small foot where the message font's has a tail (the
    # user, 2026-12-01, from the pause screen: "o t, o l"). The message
    # font's table with those two drawn so; menu_letters.py then puts the
    # message font's traced letters in the strokes' place.
    "menu": Profile("skeletons", "strokes_menu.json", "andika_fit.json", "menu", "Rogue Letters Menu",
                    "RogueLettersMenu-Regular",
                    # 2026-12-01 12:00:00
                    3878971200, "after the menus' font of the PlayStation 2 game",
                    "The letters of Rogue Galaxy Recompiled's menu font: Rogue Letters with wider strokes "
                    "and the t, l, m and w of the menus"),
    "name": Profile("skeletons_name", "strokes_name.json", "andika_fit_name.json", "name", "Rogue Letters Names",
                    "RogueLettersNames-Regular",
                    # 2026-11-26 12:00:00
                    3878539200, "after the names' font of the PlayStation 2 game",
                    "The letters of Rogue Galaxy Recompiled's names font, drawn as pen strokes",
                    fair=1.0, smooth=0.2, join=5.0),
    "title": Profile("skeletons_title", "strokes_title.json", "andika_fit_title.json", "title",
                     "Rogue Letters Title", "RogueLettersTitle-Regular",
                     # 2026-11-28 12:00:00
                     3878712000, "after the title screen's capitals of the PlayStation 2 game",
                     "The capitals of Rogue Galaxy Recompiled's title screen, drawn as pen strokes",
                     fair=1.0, smooth=0.2, join=5.0, andika="Andika-Bold.ttf"),
    # The console's is Helvetica Bold: TeX Gyre Heros Bold's letters, a free
    # Helvetica (the base fit only gives the cell and the em they are
    # measured in).
    "factory": Profile("", "letters_factory.json", "andika_fit_factory.json", "factory",
                       "Rogue Letters Factory", "RogueLettersFactory-Regular",
                       # 2026-11-28 12:00:00
                       3878712000, "after the Factory's title of the PlayStation 2 game",
                       "The letters of Rogue Galaxy Recompiled's Factory title: TeX Gyre Heros Bold's, moved "
                       "a little toward the console's",
                       andika="Andika-Bold.ttf", source="tex-gyre/texgyreheros-bold.otf"),
}
# The fonts drawn as pen strokes (the stroke tools' --font).
STROKE_FONTS = sorted(name for name, p in PROFILES.items() if not p.source)


def design_em(name):
    """The em of a font's file, in cell pixels across and down, its letters
    were drawn at (make_table.py draws a face's words at it, the same in
    every word): its base fit's em, Andika's (a pen font is built in a copy
    of that Andika, in its units); for a typeface's letters, times their
    scale (letters_*.json) and their units against Andika's."""
    import json
    from pathlib import Path

    from fontTools.ttLib import TTFont
    here = Path(__file__).resolve().parent
    prof = PROFILES[name]
    base = json.loads((here / prof.base).read_text(encoding="utf-8"))
    if not prof.source:
        return base["em_x"], base["em_y"]
    letters = json.loads((here / prof.table).read_text(encoding="utf-8"))
    upm = TTFont(str(here.parents[2] / "thirdparty/fonts/andika" / prof.andika))["head"].unitsPerEm
    kx, ky = letters["scale"]
    return base["em_x"] * kx * letters["units"] / upm, base["em_y"] * ky * letters["units"] / upm
