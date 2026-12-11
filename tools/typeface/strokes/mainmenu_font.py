"""Makes thirdparty/fonts/rogue-letters/RogueLettersMainMenu-Regular.otf: the
letters of the main menu's words ("Items", "Allies", "Strategy"...), TeX Gyre
Heros Condensed Bold with their 24 letters redrawn after the console's
(mainmenu_letters.json), which are heavier: stems two pixels wide, small
counters. The work is column_font.py's.

    python tools/typeface/strokes/mainmenu_font.py
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import column_font  # noqa: E402

ROOT = HERE.parents[2]

if __name__ == "__main__":
    sys.argv = [sys.argv[0],
                "--letters", str(HERE / "mainmenu_letters.json"),
                "--out", str(ROOT / "thirdparty/fonts/rogue-letters/RogueLettersMainMenu-Regular.otf"),
                "--source", str(ROOT / "thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf"),
                "--family", "Rogue Letters Main Menu", "--ps-name", "RogueLettersMainMenu-Regular",
                "--what", ("The letters of the words of Rogue Galaxy Recompiled's main menu: TeX Gyre Heros Condensed Bold's, "
                           "24 of them redrawn after the PlayStation 2 game's. "
                           "The original: TeX Gyre Heros, www.gust.org.pl")] + sys.argv[1:]
    column_font.main()
