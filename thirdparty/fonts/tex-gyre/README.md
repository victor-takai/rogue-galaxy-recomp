# TeX Gyre Heros Bold

`texgyreheros-bold.otf` is TeX Gyre Heros Bold, version 2.004, unmodified,
from CTAN (`fonts/tex-gyre/opentype/texgyreheros-bold.otf`): a free
Helvetica, by B. Jackowski and J. M. Nowacki for the TeX users groups, after
URW++'s Nimbus Sans. It is released under the GUST Font License
(`GUST-FONT-LICENSE.txt`, version 1.0: the LaTeX Project Public License
1.3c or later, with a request to rename derived fonts).

The game's Factory title is Helvetica Bold. Rogue Letters Factory
(`../rogue-letters/RogueLettersFactory-Regular.ttf`) is made from this font:
its letters of "Factory", moved a little toward the console's
(`tools/typeface/strokes/adapt_font.py`), respaced and renamed
(`tools/typeface/strokes/build_font.py --font factory`). This copy is kept
as the original that derived font comes from.

# The words of another family

Some of the console's picture words are not of the menu font's family, and
are drawn from these fonts as they are (`tools/typeface/pieces.py`, the
words marked `type=`), all unmodified, from the same CTAN folder and under
the same license:

- `texgyreheros-bold.otf` (above): a Helvetica Bold (the framed
  "Player", the battle's HP and AP...). Rogue Letters Column
  (`../rogue-letters/RogueLettersColumn-Regular.otf`, "Complete") is made
  from it: 21 letters redrawn after the console's
  (`tools/typeface/strokes/column_font.py`); so is Rogue Letters Labels
  (`../rogue-letters/RogueLettersLabels-Regular.otf`, the menus' list and
  column titles): 45 letters traced from drawings of the console's and two
  of Heros's own reshaped to match (`tools/typeface/strokes/family_font.py`);
  and the faces of single words in `tools/typeface/strokes/battle_font.py`
  ("'s Weapons", AP, HP and EXP, "Player Bonus!", "Acquired Items",
  "Skills"...): the word's letters traced from a drawing of the console's.
- `texgyreheroscn-bold.otf`, TeX Gyre Heros Condensed Bold: a Helvetica
  Condensed Bold (FILE, the battle's "CHALLENGE!"...), and the battle's
  damage digits. Rogue Letters Battle
  (`../rogue-letters/RogueLettersBattle-Regular.otf`, the battle's slanted
  "Hits!", "Miss!", "PUSH!!" and others) is made from it: 21 letters traced
  from drawings of the console's (`tools/typeface/strokes/family_font.py`).
  Rogue Letters Main Menu
  (`../rogue-letters/RogueLettersMainMenu-Regular.otf`, the words of the
  main menu, the transporter and the Factory's menu, and others in their
  typeface) is made from it: 46 letters redrawn after the console's
  (`tools/typeface/strokes/family_font.py`); so is Rogue Letters Press
  (`../rogue-letters/RogueLettersPress-Regular.otf`, the briefing screen's
  "Press"): the word's four letters moved toward the console's pixels
  (`tools/typeface/strokes/press_font.py`); and so are the faces of "?",
  the battle's end "Exp" and "Abilities": the word's letters traced from a
  drawing of the console's (`tools/typeface/strokes/battle_font.py`).
- `texgyreheros-regular.otf`, TeX Gyre Heros Regular: Rogue Letters Level
  (`../rogue-letters/RogueLettersLevel-Regular.otf`, the battle's end "LEVEL
  UP !") is made from it: the word's letters traced from a drawing of the
  console's (`tools/typeface/strokes/battle_font.py`).
- `texgyretermes-regular.otf`, TeX Gyre Termes Regular, a free Times: not
  drawn from as it is. Rogue Letters Story
  (`../rogue-letters/RogueLettersStory-Regular.otf`, the briefing screen's
  "Story", a Times slanted) is made from it: the word's letters traced from
  a drawing of the console's (`tools/typeface/strokes/battle_font.py`).
