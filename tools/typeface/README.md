# The typeface letters' table

`src/typeface_letters.cpp` (the menu's HD interface, Text) draws the game's
Latin letters from a free typeface above 1x. Which glyph of the typeface
each character takes, at what size and where in its cell, comes from
`src/typeface_table.inc`, which `make_table.py` writes by fitting the
typeface to the console's glyphs:

```
python -I tools/typeface/make_table.py \
    normal=thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf \
    system=thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf \
    name=thirdparty/fonts/rogue-letters/RogueLettersNames-Regular.ttf \
    normal_eur=thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf \
    system_eur=thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf \
    name_eur=thirdparty/fonts/rogue-letters/RogueLettersNames-Regular.ttf \
    menu=thirdparty/fonts/rogue-letters/RogueLettersMenu-Regular.ttf \
    menu_eur=thirdparty/fonts/rogue-letters/RogueLettersMenu-Regular.ttf \
    clock=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    status=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    statussmall=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    level=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    file=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    insectstatus=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    insectsheet=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    insectbox=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    insectcapture=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    money=thirdparty/fonts/rogue-letters/RogueLettersMoney-Regular.otf \
    battle=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    battlesmall=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    damage=thirdparty/fonts/rogue-letters/RogueLettersDamage-Regular.otf \
    result=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    resultgold=thirdparty/fonts/rogue-letters/RogueLettersDigits-Regular.ttf \
    registered=thirdparty/fonts/rogue-letters/RogueLettersRegistered-Regular.ttf \
    words_menu=thirdparty/fonts/andika/Andika-Bold.ttf+alt \
    words=thirdparty/fonts/andika/Andika-Bold.ttf+alt \
    words_title=thirdparty/fonts/rogue-letters/RogueLettersTitle-Regular.otf \
    words_factory=thirdparty/fonts/rogue-letters/RogueLettersFactory-Regular.ttf \
    words_story=thirdparty/fonts/rogue-letters/RogueLettersStory-Regular.otf \
    words_press=thirdparty/fonts/rogue-letters/RogueLettersPress-Regular.otf \
    words_rogue=thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf \
    words_party=thirdparty/fonts/rogue-letters/RogueLettersParty-Regular.otf \
    words_hooded=thirdparty/fonts/rogue-letters/RogueLettersHooded-Regular.otf \
    words_turn=thirdparty/fonts/rogue-letters/RogueLettersTurn-Regular.otf \
    words_roguemenu=thirdparty/fonts/rogue-letters/RogueLettersMenu-Regular.ttf \
    words_heros=thirdparty/fonts/tex-gyre/texgyreheros-bold.otf \
    words_heroscn=thirdparty/fonts/tex-gyre/texgyreheroscn-bold.otf \
    words_herosreg=thirdparty/fonts/tex-gyre/texgyreheros-regular.otf \
    words_heroslevel=thirdparty/fonts/rogue-letters/RogueLettersLevel-Regular.otf \
    words_mainmenu=thirdparty/fonts/rogue-letters/RogueLettersMainMenu-Regular.otf \
    words_insect=thirdparty/fonts/rogue-letters/RogueLettersInsect-Regular.otf \
    battlebig=thirdparty/fonts/rogue-letters/RogueLettersBigDigits-Regular.otf \
    registeredbig=thirdparty/fonts/rogue-letters/RogueLettersRegistered-Regular.ttf \
    words_battlebig=thirdparty/fonts/rogue-letters/RogueLettersBigDigits-Regular.otf \
    words_warning=thirdparty/fonts/rogue-letters/RogueLettersWarning-Regular.otf \
    words_attack=thirdparty/fonts/rogue-letters/RogueLettersAttack-Regular.otf \
    words_battle=thirdparty/fonts/rogue-letters/RogueLettersBattle-Regular.otf \
    words_gameover=thirdparty/fonts/rogue-letters/RogueLettersGameOver-Regular.otf \
    words_suggestions=thirdparty/fonts/rogue-letters/RogueLettersSuggestions-Regular.otf \
    words_status=thirdparty/fonts/rogue-letters/RogueLettersStatus-Regular.otf \
    words_down=thirdparty/fonts/rogue-letters/RogueLettersDown-Regular.otf \
    words_shop=thirdparty/fonts/rogue-letters/RogueLettersShop-Regular.otf \
    words_infinity=thirdparty/fonts/rogue-letters/RogueLettersInfinity-Regular.otf \
    words_labels=thirdparty/fonts/rogue-letters/RogueLettersLabels-Regular.otf \
    words_pause=thirdparty/fonts/rogue-letters/RogueLettersPause-Regular.otf \
    words_operating=thirdparty/fonts/rogue-letters/RogueLettersOperating-Regular.otf \
    words_weapons=thirdparty/fonts/rogue-letters/RogueLettersWeapons-Regular.otf \
    words_weaponsof=thirdparty/fonts/rogue-letters/RogueLettersWeaponsOf-Regular.otf \
    words_factorytitle=thirdparty/fonts/rogue-letters/RogueLettersFactoryTitle-Regular.otf \
    words_tabs=thirdparty/fonts/rogue-letters/RogueLettersTabs-Regular.otf \
    words_icons=thirdparty/fonts/rogue-letters/RogueLettersIcons-Regular.otf \
    words_suffix=thirdparty/fonts/rogue-letters/RogueLettersSuffix-Regular.otf \
    words_ex=thirdparty/fonts/rogue-letters/RogueLettersEx-Regular.otf \
    words_l3=thirdparty/fonts/rogue-letters/RogueLettersL3-Regular.otf \
    words_question=thirdparty/fonts/rogue-letters/RogueLettersQuestion-Regular.otf \
    words_questions=thirdparty/fonts/rogue-letters/RogueLettersQuestions-Regular.otf \
    words_bonus=thirdparty/fonts/rogue-letters/RogueLettersBonus-Regular.otf \
    words_acquired=thirdparty/fonts/rogue-letters/RogueLettersAcquired-Regular.otf \
    words_skills=thirdparty/fonts/rogue-letters/RogueLettersSkills-Regular.otf \
    words_endexp=thirdparty/fonts/rogue-letters/RogueLettersEndExp-Regular.otf \
    words_abilities=thirdparty/fonts/rogue-letters/RogueLettersAbilities-Regular.otf \
    words_challenge=thirdparty/fonts/rogue-letters/RogueLettersChallenge-Regular.otf \
    words_pressstart=thirdparty/fonts/rogue-letters/RogueLettersPressStart-Regular.otf \
    words_flow=thirdparty/fonts/rogue-letters/RogueLettersFlow-Regular.otf \
    words_framed=thirdparty/fonts/rogue-letters/RogueLettersFramed-Regular.otf \
    words_sell=thirdparty/fonts/rogue-letters/RogueLettersSell-Regular.otf \
    words_versus=thirdparty/fonts/rogue-letters/RogueLettersVersus-Regular.otf \
    words_names=thirdparty/fonts/rogue-letters/RogueLettersNames-Regular.ttf
```

The whole run takes about twelve minutes and writes the table as it is in
the repository (checked 2026-12-06). Every word of `pieces.WORDS` names its
face (`type=` or `face=`): `words=` and `words_menu=` still name Andika,
which the game no longer holds, and a word without a face is refused.

It needs the disc extracted (`disc/`), the European text built
(`setup.py extract-european`, `disc/EU/`) for the `_eur` fonts and the
European words (`pieces.EUR_WORDS`: words of the battle's pictures in French,
German, Spanish and Italian, a list apart, numbered after `pieces.WORDS`;
those with a letter none of the fonts here holds are not in it) and the place
names' letters (`pieces.CAPTION_WORDS`, numbered last), Pillow and
fontTools (`pip install pillow fonttools`). The
console's glyphs are read from the disc into memory; the table holds only
numbers, hashes and glyph indices.

`check_table.py` checks the table as it is, without writing anything:
each font row's glyph against its comment, each word's glyphs against its
letters, each kWords row pointing at its own word, no word box twice, and
the fonts on the table's second line against the command above. With
`--refit` it also fits every word of `pieces.WORDS`
again (about 40 s on 8 processes, the disc extracted) and finds its block
and its row in the table as they are. It exits 1 on a difference; run it
after `make_table.py` or a change to `pieces.WORDS`:

```
python -I tools/typeface/check_table.py --refit
```

A change to one face's file (a `words_` font: `labels`, `shop`...)
needs only its words fitted again: `remake_words.py` fits the words of the
faces named (or `--all`) with the files the table's second line names, and
puts their blocks and kWords rows in place of the old ones, the rest kept
(the 32 words of `labels` in about 10 s, all 163 in about 40 s on 8
processes). Anything else (a font row's typeface, a word added to or taken
from `pieces.WORDS`, another argument) needs `make_table.py`, and so does a
face file that font rows or other faces draw with too (`RogueLetters`,
`RogueLetters Menu`, Big Digits, the two TeX Gyre Heros: their glyph numbers move under
those rows as well); `remake_words.py` refuses such a face unless `--force`
says the file did not change:

```
python -I tools/typeface/remake_words.py labels
```

`word_sheet.py` is the sheet that needs no game run: each word's console
core, the word as the table draws it (its fit done again) and, with
`--after FACE=FILE`, as another face file would draw it, at 1x enlarged,
with each letter's edge error (a mean distance between our edge and the
console's, in texels) and ink. It judges the letters alone: edges, rings,
shadows, backgrounds and bold draws are the game's, and a `place=` word's
held sizes are not in it. Against 53 words captured in game, 42 came within
0.10 texel of the game's edge error; the others have edges, rings or
shadows, or are `place=` words.

```
python -I tools/typeface/word_sheet.py labels --after labels=NEW.otf --out build/typeface/labels
```

`compare_tables.py OLD NEW` compares two tables word by word, by text,
picture and order (a picture can hold the same text twice), and kWords row
by box: what `make_table.py`'s renumbering hides from a plain diff when a
word is added.

- **The fonts.** `normal` (dialogue and messages, 18x22 cells), `system`
  (menus, the same design narrowed, 16x20) and `name` (names over heads,
  16x18; the game draws them a row short): the pages
  `FontTex_<font>_EN_0.tm2` of `meswin\fontset_main_EN.pak`, glyph code n
  in cell n, and the characters and widths of the executable's table at
  0x44E850 (`pages.py`). The table names the game's symbols 0; plus-minus,
  times, middle dot and reference mark (`pages.SYMBOLS`) are drawn too,
  found by their code, and placed without weighing in the font's fit (the
  times sign may take the typeface's x, raised: the console's is a large
  x); the arrows stay the game's (Andika's are hairlines).
- **The message font's own typeface** (`normal`): Rogue Letters
  (`thirdparty/fonts/rogue-letters`, the SIL Open Font License, made from
  Andika). Each of its 93 characters is drawn as a few pen strokes whose
  nodes and pen width were fitted to the console's glyph; the comma (the
  apostrophe, the semicolon's and the quotes' too) is drawn, a round head
  and a tail. It has no
  alternates (no `+alt`), and its glyphs are already as wide as the
  console's ink, so the game keeps their widths (`drawnAfterConsole` in
  `typeface_letters.cpp`) where it evens the gaps of Andika's. It is drawn
  with the tools in `strokes/` (below). The system font (`system`) and
  the menus' own font (`menu`) are drawn from it too, and the European fonts
  with them: the accented letters and marks of the European text are drawn
  with the same pen (`strokes/accents.py`, below). Its letters, and most of
  its signs and European marks, were then traced from drawings Gemini made
  of the console's glyphs, in place of the strokes' ("Rogue Letters from
  Gemini's drawings", below); the menus' own font is made from it
  (`strokes/menu_letters.py`, below).
- **The names font's own typeface** (`name`): Rogue Letters Names, drawn
  the same way from the console's names font, another design than the
  message font's (below), and drawn the same way in the game (its widths
  kept). The European names font is the same font, with its accents.
- **The European fonts** (`normal_eur`, `system_eur`, `name_eur`): the European
  text's pages, `FontTex_<font>_EUR_0.tm2` of the language's
  `meswin\fontset_main_<lang>.pak` in `disc/EU` (one pack for the four
  languages, `--eur-lang` picks whose). Their glyphs are redrawn (other alpha
  levels), so they get fits of their own; the names' cells are 16x22. Codes
  0-95 are the US pages', 96-106 the symbols in another order, 107-170 the accents
  and marks of `src/text_language.cpp`'s kAccentTags (`pages.EUR_FONTS`). The
  table finds their glyphs by code, every row holding it. A font is fitted on
  its ASCII characters; the symbols and accents are placed. The menus'
  pictures have a copy in each language too (`pieces.pack_reader`): the digits
  in the same cells, in palettes of their own, so the table gets their hashes
  as more rows of the same glyphs; and a menu font of their own, the same page
  in the four languages with the accents after the ASCII (`menu_eur`, its
  setting's bytes from 0xA0 being `pages.EUR_ACCENTS`). Their words are the
  language's and stay the game's.
- **The fit** (`fit.py`). Each candidate glyph is drawn at 8 times the
  game's size, box-filtered into the game's cell and quantized to its 16
  alpha levels; the score is its difference with the console's glyph over
  the ink. The typeface's size, an extra horizontal scale, the baseline and
  a growth of the strokes in eighths of a pixel are fitted for the whole
  font; each glyph then gets its horizontal place, and a sign (`:` `*`
  `_`...) also its height, where the console's sits. The message fonts are
  then drawn two steps bolder than their fit (`EXTRA_GROW`): enlarged, the
  console's glyph shows its soft edge texels as whole blocks and reads
  fuller than its 1x weight.
- **Picked by eye over the fit**, each with its reason and date in
  `make_table.py`: steps of growth added or taken (`EXTRA_GROW`; a step is
  about a tenth of a cell pixel a side, so one or two do not show; and
  `DIGITS_GROW` and `DIGITS_TALL`, Rogue Letters Digits' growth and
  height per set, picked beside the console's in the game; and
  `DIGITS_WIDEN`, how much wider than the letters' gap leaves them its
  digits are drawn: they stood narrower and farther apart than the
  console's); a font
  drawn wider than it fits (`EXTRA_WIDE`: Rogue Letters' letters are
  narrower than the console's, which opened gaps inside the words); the
  steps a bold draw adds, where not the game's one (`BOLDER`: the game
  draws its menus' lists bold and the dialogue not, so the message font has
  a weight for each); a fit held as given (`HELD`: the menu font's, the names';
  `HELD_SETS`: the battle's large digits and Rogue Letters Digits' sets,
  at the fit their weights were judged with, when a glyph is drawn again); a
  word drawn steps thinner than it fits (`thin=N` in its style: the
  Factory's); a word's dark edge narrower than a cell pixel (`ring=X` in
  its style: the briefing's "Press"); a shadowed word's dark edge fainter
  than whole (`shade=X` in its style: the rare items' headings, the Battle
  Recorder's list words, the Settings' heading and values).
- **`+alt`** (`alternates.py`): a character may take one of the typeface's
  OpenType alternates (cvNN, ssNN, salt, aalt) where it is closer. Andika's
  give the console's straight-legged 9, tailed l, baseless 1 and straight
  y. The curly apostrophe and quotes are candidates too.
- **The menus' digits** (`pieces.py`). The menus' words and numbers are
  pictures, not a font: the game draws a number a digit at a time, each
  from its cell of a row of digits in one of the menus' pictures (`clock`,
  the clock and play time; `status` and `statussmall`, the members' levels
  and attributes; `level`, the transporter's levels and the
  items' counts; `file`, the files' numbers; `insectstatus`, the insects'
  HP and attributes on the Insectron's Vs. menu and their counts in its
  save list; `insectsheet`, `insectbox` and `insectcapture`, the same
  digits on the insect's sheet, in the Insectron's picture, the insect
  box's and the capture screen's; `money`; in battle `battle`
  and `battlesmall`, the members' HP and AP, `damage` (the leader's panel shows
  the same digits in yellow, the Burning Strike's presses, cut one texel to
  the left: the set's `cuts`), and `battlebig`, the
  large orange digits of the suggestions' counter and the damage, shaded
  as the console's (`draw()` in `src/typeface_letters.cpp`); after a battle
  `result` and `resultgold`), and the registered mark of the memory card's
  messages (`registered`, a special character of the text drawn from
  `gaiji2.img`, the buttons' picture, the European text's own copy too;
  `registeredbig`, the larger one the game takes where the message is in the
  dialogue's letters). Their font is Rogue Letters Digits' R
  inside the ring of Andika's (`strokes/registered_font.py`): the console's R has a
  straight leg.
  The menus' own font (`menu`: item commands,
  Allies, shops) is drawn the same way, a letter at a time from
  `menu_font_EN.img`, each its width (from `menu_font_setting_EN.txt`)
  wide. Each set is fitted as a font, on the
  digits' light core (typeface_letters.cpp draws the dark edge around the
  typeface's glyph, in the colours read from the piece), with a slant for
  the slanted ones. The table also gets each
  digit's hash as the renderer hands it over (`hash_rgba`, at the cell's
  size, up to two texels narrower or one wider, and a row less or more) and
  the hash of each picture's palette as dq8-gfx makes it, so the game knows
  the digits when they are drawn (two characters with the same texels stop
  the tool); the
  colours come from the digit itself in the game. A sign among the digits
  (the clock's colon) is centred on the console's (the menus' own fonts'
  signs go where they differ least, as letters do across); a small capital among
  them (the clock row's P) may take the typeface's small capital.
- **The menus' words** (`pieces.WORDS`, `words=`): the words of the
  pictures (Items, Save, FILE, Equipment, the Battle Recorder's...), listed
  by hand as a window around each in its picture (places and words only).
  Each is fitted whole (size, width, baseline, growth) on its core, drawn
  with the menu font's glyph choices, a letter taking another drawing (an
  alternate, or the default one) where the word comes closer, and the table
  gets its box, the hash
  of the box's texels and each glyph's pen position. A word's style may
  be slanted, in small capitals (the members' names), with a letter's
  drawing named (their J with its bar; the story title's y with its tail,
  where the menu font takes the straight one), or shadowed: a soft dark shadow
  instead of an edge (Exp, Skills), whose offset, blur and
  strength the tool fits on the console word (with a dark edge as well
  where the console has both: the Battle Recorder's list words). Its stroke growth may be held
  where the fit alone draws it bolder than the words beside it (Acquired
  Items). The game redraws a word
  when the piece it draws holds that word on a clear background, other art
  two texels or more away being kept as the game draws it (the story
  screen's "Press" and its button). A word inside a frame of its own piece, a
  clear texel from it (the Factory's "OPERATING", marked "boxed"), is redrawn
  with the frame kept, however near, and its shadow ends at the frame. A word printed on a button's fill (the
  framed Player, marked "button" in the list) is redrawn with the fill put
  back under it, each row from the fill left of the word to the fill right
  of it. A word printed on a band of colour across its box (the items'
  MAX, marked "bar") is redrawn with the band put back: a row of the box
  opaque at both ends is the band's, all of it but the word's core. A word
  printed on art (the Revelation Flow's title on its frame's wood, marked
  "art") is told from the art by colour (the word's texels are as blue as
  red or more, the wood's red well above blue), and the art is put back
  under the new word, each run of the word's texels in a row filled from
  the art left of it to the art right of it (the wood's grain runs along
  the rows). A word printed on a shaded plate (the Factory's "Complete" on
  its oval, marked "plate") is told from the plate by lightness, and the
  plate is put back from its own shading: the colour at each distance from
  the piece's middle, read from the plate's clean texels, given to the
  word's box and a margin round it, short of the rim. A word on a bar of its
  own colour (the Factory's gold "Complete" under a Blueprint, marked
  "strip") is told by a higher lightness, the bar being as light as 145 along
  its middle, and each row is put back from its two ends. A word printed on a
  see-through panel inside a frame (the battle's "Suggestions" balloon,
  marked "panel") keeps the frame's texels in its box (its light texels
  joined to a light texel just outside the box: the balloon's curl), and
  the rest of the console word, its edge and soft shadow take the panel's
  colour (the box's commonest see-through dark colour). A word on one
  colour filling a whole picture (the defeat's GAME OVER on black, 512x448,
  marked "screen") has its box put back in that colour (the box's
  commonest); it is the only kind of word looked for in a piece wider than
  384 texels or taller than 64, and its colours are read from its box
  alone. A word printed on its frame's metal (the shop's "Shop" title,
  marked "frame") is its lilac core and the texels touching it darker than
  the core (its bevel and black edge; the frame's light rail is as light
  but grey), and the frame is put back under the new word as art is. A
  word printed on a balloon of its own colour (the "SHOP" over the
  shopkeeper, marked "balloon") is told from it by lightness, as on a
  plate, its dark edge lighter, and the balloon is put back as a plate is,
  by the distance from its oval's middle (the rows at least half as wide as
  the widest, its tail left out). A word on a tag of one colour a row (the
  insect sheet's Larva and Adult, marked "tag") has as its box the tag
  inside its frame, and each row is put back in its lightest texel away from
  the letters. A word that covers a flat shape in part (the shop's "ALL" on
  a head's outline, the "Press" of the Factory's button and of a Help card's in its frame, marked
  "shape") is its light texels and those round
  them, and each is put back in the colour of the texels at both ends of its
  diagonal when they are alike (the slanted corner under "Not enough free
  space."), or else as the nearest texel that is not the word's has it: the
  shape's commonest colour, or clear (behind letters in relief, the
  Insectron's "VS" on its diamond, always so). A word over a dark label the
  game draws apart (the Galaxy Map's planets, marked "label") takes its edge's colour
  from the darker half of its edge's texels, the others being the letters'
  half tones. A word marked "flat" (every word whose console letters are
  one colour: the Insectron's, and the menus' older ones) takes one colour, its
  lightest texel's, not each row's mean, which the letters' half tones
  darken: a grey band across the word at the bar of its e's. A word marked
  "bevel" (the battle's CHALLENGE!, 2026-12-18) gives its console letters'
  first core row, under a row of stray texels, the colour of the row inside
  it: that row is a bevel (a dark olive over the flat letters, a pale gold
  over the round ones), and its mean laid a grey band over the new letters'
  tops; five more words had the same band fainter (WARNING!!, PUSH!!, the
  battle's Lv, Player Bonus! and MASTERED; 2026-12-22). A
  word marked "darkedge" (the Insectron's insect sheet, 2026-12-19)
  takes its dark edge's colour from the darker half of its edge's texels, as a
  label's word, and its opacity from all of them: a few of its letters' light
  texels touch the clear background where the rim is missing, and the mean
  made Satiety's edge greyer than Condition:'s. A word marked "block" ("Not
  enough free space.", 2026-12-22) has the console's square edge: a square a
  cell pixel round each letter, and that block again a cell pixel right and
  down, its slits under two thirds of a cell pixel filled. A word marked
  "relief=W,D" (the Insectron's and the Factory's banners, its TURN words and
  Battle Start!!, 2026-12-26) has console letters in relief: the renderer
  draws a bevel W cell pixels wide along their edges, its lower and right
  sides one flat tone D darker than the faces, both measured on the console's
  texels, and on a word with a shadow the dark edge fades away from the
  letters as the console's, and such a word is redrawn in a piece taller than
  the others' 32 rows (the place names' letters, 50; "rim=A" gives them all one dark edge, A
  opaque); "relief=W,D,L" also draws the sides toward the
  light L of the way to white. A word marked "halo" (the Factory's ERROR,
  2026-12-27) is on a light glow of no colour: its letters are read without
  the glow's texels, which would pass for the lightest of them, each row's
  colour is its faces' middle one, its dark edge falls a cell pixel right and
  down, and the glow is drawn as the console's. A word marked "foot" (the
  battle's end's Lv UP!, 2026-12-27) has a dark edge a cell pixel deeper at
  the letters' feet, following their outline, and nowhere else. "ruled" is a word with a rule under it inside its
  own shadow (the banners): its box ends over the rule, from which the piece
  stays the game's, and the rule's shadow above it is kept; where a letter's
  tail crosses the rule (Erfolg!'s g), the console's is taken out of the rule
  and ours drawn over it. A name card (a boss's or an area master's, up to 512x64 or
  384x128, each word marked "card") is a whole picture of a name, or of an epithet
  over a name, and nothing else: `kNameCards` has its file (and the others
  of the disc with the same picture, as the Mother's three), its texels'
  hash, its words and its two colours, so the game draws every word of it
  in one picture, or leaves the card as it is, and starts when the scene
  asks for the file, seconds before the card shows (`cardRequested`). Its
  shadow is one for all the cards (`CARD_SHADOW`). A European language's
  cards are files of their own (`european_cards`); a picture several
  languages share has one row, the first language's. A
  word of a design of its own (the English title of the Factory), marked
  `face=NAME`, is drawn with the typeface given as `words_NAME=` (drawn
  for it with `strokes/`, below), at the size its letters were drawn at,
  the same in every word (`strokes/profiles.py`'s `design_em`), and each of
  its letters is put where the console's is: alone on the console letter (a
  run of inked columns of the word's core), where it comes closest. A word
  of another family than the menu font's (the Helvetica of Allies or
  Items, marked `type=NAME`) is fitted as any word, with the typeface given
  as `words_NAME=`. `words_menu=` names the typeface the menu font is
  fitted with for the words' glyph choices, where `menu=` is another than
  the words'.
- **Pictures the game fixes** (`pieces.ART_FIXES`): a slip that
  `src/art_fixes.cpp` mends in a picture as the game registers it (the
  magenta at the corners of Pty_02's Player and Party) is mended here too
  as the picture is read, so the words' hashes and fits are of what the
  game draws.

The choice of Andika, and the search over Google Fonts' sans-serif families
it came from, are in the research notes of the work
(`build/research/font-replacement`, outside the repository). Another
typeface goes the same way: its file (under a licence that allows it) in
`thirdparty/fonts`, embedded by `src/CMakeLists.txt`, named in
`g_typefaces` in `src/typeface_letters.cpp`, and this command with its
path.

In the game, `RG_TYPEFACE_SHEET=DIR` writes each font's glyphs, the
console's beside the typeface's, as the pages are read (docs/DEVELOPMENT.md).

`src/menu_pairs.inc`, which `menu_pairs.py` writes, lists the pairs of menu
letters set a pixel closer with Typeface letters on. The game sets each letter
of the menus' own font its cell's width less two after the one before, and the
smooth letters read as two words ("Us ar", "Ge tta"). Run it again after a
change to `RogueLettersMenu-Regular.ttf` or to its rows in the table:

```bash
python -I tools/typeface/menu_pairs.py
```

Its two limits were fitted to the pieces the game drew (pairs closer than they
should be touch: "di" with an accent, "rt"). `src/text_language.cpp`
(`closeMenuLetters`) moves the letters, and shows the last column of each, where
the edge of a wide one was cut.

The same table has the pairs of two more fonts, in English and in the European
pages: the items' and effects' names (`system`: "Calis to", "Uncons cious") and
the messages (`normal`: "des tructive", "F ederation"), each with its own limits
(`PAGE_FONTS`). Run the tool again after a change to `RogueLetters-Regular.ttf`
or to their rows too. There the game adds up the letters' widths, so
`src/text_language.cpp` (`closerToNext`) answers the width of a pair's first
letter a pixel less, where a text is measured and where it is placed. The names'
font is left as the game sets it: its letters stand evenly, and the same rule
crowded them.

## The battle's team command panels

The tactic's picture at the top of the screen in battle (four 64x22
panels of battle_menu_fix_b's picture: arrows, heads, bolts, a hand behind
an X) holds no letters; with Typeface letters, above 1x,
`src/team_command.cpp` draws it from shapes instead of enlarging its
texels. `team_command.py` measures the shapes on the console's texels
(the arrows, heads, person and X as polygons, ellipses and rounded
rectangles placed by a random search on their coverage; the bolts traced
straight off the texels with potrace, straight segments only, so their
points stay sharp; the hand's five fingers and palm read off the texels),
takes the console's colours (the fills' bands, the arrows' from tail to
tip, the heads' from the middle out) and writes them to
`src/team_command.inc`, numbers only:

```bash
python -I tools/typeface/team_command.py [--disc disc] [--sheet sheet.png]
```

It needs numpy, Pillow and potracer (`pip install potracer`); `--sheet`
writes each console panel beside its drawing (disc art: keep it out of
git). The game draws a panel's 22 rows at 27.5 PS2 rows: the shapes are in
the panel's shown units (64 x 27); `src/team_command.cpp` draws them
squeezed onto the texture's rows, and the game's stretch makes them as the
console shows them. A panel is known by a hash of its texels (`kPanels`): the English
picture's only.

## Rogue Letters: drawing the glyphs

`strokes/` draws Rogue Letters, the message font's typeface: each character
is a few pen strokes whose nodes and pen are fitted to the console's glyph.
It needs the disc extracted (`disc/`) and, besides Pillow and fontTools,
numpy, skia-pathops and PyTorch (the CPU build is enough), best in a virtual
environment under `build/`:

```
python -m venv build/venv
build/venv/Scripts/python -m pip install numpy pillow fonttools skia-pathops
build/venv/Scripts/python -m pip install torch --index-url https://download.pytorch.org/whl/cpu
```

(`build/venv/bin/python` on Linux.) The commands below are run from the
repository's root with that Python.

The a, c, e and o of `strokes.json` and `strokes_menu.json`, and the
copies of them in `accents.json` (the œ's two halves, the ª's bowl, the
º), are not the fit's as it left them: the console's pixels fall unevenly
on these round letters and the fitted strokes leaned, so each stroke's
nodes were moved down by 0.11 of their distance right of the letter's
middle (the a's stem kept; the user's pick, 2026-12-06). Fitting one of
them again brings the lean back: apply the same move after it.

- **`skeletons.py`**: each character's strokes, as nodes in its 18x22 cell
  where the fit starts them: lines and curves (corners, smooth nodes, ends
  cut level), dots, and the comma as drawn (`stroke_fit.COMMA`, which the
  fit leaves as it is; the apostrophe, the semicolon and the quotes use it
  too). Its docstring has the notation;
  `dump_cells.py CHARS` prints the console's cells to read nodes from.
- **`strokes.json`**: where the fit left each glyph's nodes, and its pen
  (an ellipse, cell pixels across and down), with the skeleton's form they
  were fitted to (its strokes' and nodes' kinds; a skeleton changed in
  form, or its comma moved, has to be fitted again before assembling). The
  font is built from it, so a glyph fitted again shows in a diff as its
  line.
- **`andika_fit.json`**: `make_table.py`'s fit of Andika Regular (with its
  alternates) to the message font, which Rogue Letters started from: the em
  in cell pixels the strokes are drawn in, and for each character the
  Andika glyph whose place in the font its strokes take. `stroke_fit.py
  --base` writes it again (a few minutes); with `--font` another font's
  (`andika_fit_factory.json`: Andika Bold fitted
  to the letters cut out of the word).
- **`stroke_fit.py`**: fits glyphs and writes each into `strokes.json`
  (`--chars ",;'"`; all of them with neither `--chars` nor `--part`: about
  three quarters of an hour with four runs side by side, `--part 0/4` to
  `--part 3/4`), then assembles (`--assemble` alone): every glyph stroked
  into outlines with skia, merged and put in a copy of Andika, into
  `build/typeface/strokes/Fitted-Regular.ttf`, with `fit_report.json`
  (each glyph's difference with the console's: Andika's, the fit's and the
  outline's as written). Three terms keep the drawing a type designer's,
  not a copy of the console's pixel steps; each font has its weights in
  `profiles.py`: on for the names' font, off for the message font's, whose
  table was fitted before them, so a glyph of it fits again as its
  neighbours did:
  - a guard (`--fair`; `FAIR_SPACING`, `FAIR_TURN`): two neighbouring nodes
    stay at least half as far apart as the skeleton sets them, and a smooth
    node turns little more sharply than in the skeleton (else a dent; a
    glyph still breaking it is marked `KINKS` in the fit's line);
  - fair curves (`--smooth`, the names' 0.2): the change of curvature along each
    stroke weighs in, within its pieces and across its smooth nodes (else
    the bend gathers at the nodes, flat between them: a polygon with
    rounded corners at 4x);
  - joins (`--join`): an end marked `j` in the skeleton stays on the centre
    line of the stroke it joins, near its place there, and is drawn round
    (else it stands out of that stem, a blot).
- **`check_glyphs.py`**: checks the assembled glyphs as they come out
  large: blots out of the console's ink, counters (the holes of a, e, o,
  8) as many as the console's, uneven curves, bends tighter than the pen,
  joins off their stroke and ends touching a stroke without `j`; into
  `check.json` beside the font. A round is shown only once it lists none.
- **`review_page.py`**: a page a round
  (`build/typeface/strokes/.../review/round-N/index.html`, for a browser):
  each glyph numbered, the console's at 4x beside ours at 4x and ours big,
  with the checks' notes and a mark on the glyphs changed since the round
  before, and names set in both, a dark ring around (`--lang pt` writes it
  in Portuguese). It holds the console's glyphs: never for the
  repository.
- **`build_font.py`**: the repository's font from that copy:
  `thirdparty/fonts/rogue-letters/RogueLetters-Regular.ttf` (the message
  font's characters only, no hinting nor layout tables, Rogue Letters'
  names, a fixed date, so the same table builds the same file) and its
  `OFL.txt`.
- **`preview_sheet.py`** (`--chars`, `--scale`): a sheet of the console's
  glyphs beside Andika's and the strokes', drawn as the game draws them
  but placed as the table placed Andika (a mark can sit up to half a pixel
  off the game's);
  **`overlay_strokes.py --chars`**: the outline over the console's pixels,
  enlarged. Both write into `build/typeface/strokes`: they hold the
  console's glyphs, never for the repository.

- **`accents.py`** (`--font normal` or `name`, `--sheet OUT.png`): the
  European text's 64 characters (`pages.EUR_ACCENTS`), fitted to the console's
  European page. An accented letter is its base letter's strokes and a mark's
  (one drawing a mark for the small letters, one for the capitals, each letter
  keeping where its mark sits across); the console's European letters are
  lower than the US page's, and a capital of the message font under a mark
  lower still (0.91), which the fit finds and the glyph keeps. The dashes,
  guillemets and ring are drawn whole; the sharp s too, its drawing held
  and only its box and pen fitted (fitted node by node it came out lumpy
  under the names' heavy pen); the inverted marks and
  opening quotes are the font's own turned round; the joined OE and oe are
  the font's own two letters squeezed across, the first's right side on the
  second's left, and the ordinals its own a and o, small with a lighter pen
  (drawn free, they came out as a C joined to an E and a crooked a).
  Its tables are `accents.json` (the message font's and, the same, the
  menus') and `accents_name.json`; `stroke_fit.py --assemble` draws them
  into the font and `build_font.py` keeps them. About a quarter of an hour
  a font.

Redrawing a glyph: change its skeleton, fit it, look, then build the font
and the table again (the table's places come from the font):

```
build/venv/Scripts/python -I tools/typeface/strokes/stroke_fit.py --chars ","
build/venv/Scripts/python -I tools/typeface/strokes/stroke_fit.py --assemble
build/venv/Scripts/python -I tools/typeface/strokes/preview_sheet.py --chars ",;'"
build/venv/Scripts/python -I tools/typeface/strokes/build_font.py
build/venv/Scripts/python -I tools/typeface/make_table.py normal=... (the command above)
```

`stroke_fit.py --assemble` and `build_font.py` with the table as it is
give back the font in the repository byte for byte.

### Rogue Letters from Gemini's drawings

The message font's letters, and most of its signs and European marks, are
no longer the strokes' (2026-12-19): Gemini drew the console's glyphs and
the drawings were traced, the way the menus' words' letters were (#140).
`strokes/letters_rogue.json` holds each traced character's glyph as the
font holds it (TrueType points in font units), its advance (the strokes'
glyph's), and the name of a glyph of its own when it gets one;
`build_font.py` puts them in place of the strokes' glyphs
(`traced_glyphs.apply`), and `--strokes-only` leaves them out. The one
character not in the file, `º`, keeps its strokes. Under `"alternates"` it holds a glyph a word asks for by
name: `I.Bar`, the plain I of the Factory's "Incomplete" (feature `cv01`,
`I=I.Bar` in `pieces.WORDS`), whose letters are otherwise this font's.

- **The drawings.** A sheet of words the console writes, set from the
  console's glyphs at the game's advances, white on black, hard pixels,
  enlarged six to nine times (the letters' sheets with every letter, some
  twice; the signs' with every sign; the European page's with its 64
  characters); each sheet's drawing is registered on it, so every letter
  of it falls in its glyph's 18x22 cell. The capitals and the small letters
  are two drawings by Gemini (Antigravity); the signs and marks two by
  Gemini 3 Pro Image (Nano Banana Pro). Before tracing, the small spurs
  where the bars of A, B, D, F, H, P and R meet the stem (the console's
  pixels show them; the drawing had smoothed them away) were added to the
  capitals' drawing along its own edges.
- **The tracing**, outside the repository (it reads the drawings, made
  from the console's glyphs): each character's copy nearest the console's
  (the best of its copies in the sheets), potrace on it enlarged, straight
  runs kept straight; levelled (a flat foot on the baseline, a flat top on
  the capitals' or the small letters' line, moves under a third of a
  pixel; the signs as drawn); into font units with the strokes' em
  (`andika_fit.json`) for the US page's characters and the table's
  European fit for the European page's, centred where the strokes' glyph
  is. A trial font from it; `traced_glyphs.py --from TRIAL.ttf --chars ...
  --base` (the `--strokes-only` font) writes the file.
- **Glyphs of their own.** The strokes' font draws `'` and the European
  `’` with one glyph, `"` and `”` with another; the console draws them
  apart (the English page's upright ticks, the European page's slanted
  ones). A traced character that shares its glyph with one the console
  draws otherwise gets a glyph of its own, at the end of the glyph order,
  so no other glyph's index moves. Those two are drawings of the European
  page's quotes: the table offers them for `'` and `"` on the European
  pages only (`make_table.py`'s `EUROPEAN_ONLY`).
- **The gate.** Each traced sign and mark is measured in the table's fit
  against the strokes' (`make_table`'s error, in the four text fonts: one
  glyph serves them all, so they are weighed together) and looked at
  large over the console's; a character worse by more than 0.03 stays the
  strokes' unless the difference is only the drawing's style (rounded
  ends, the quotes' wedges). The `@`, the braces, the en dash, the `¡` and
  the ordinals of these drawings failed it and kept their strokes until
  others were made (below). The other signs worse by more than 0.03 differ by style,
  rounded ends and bars a little heavier, and were kept: the worst are the
  hyphen (0.08 to 0.20 in the US dialogue) and the underscore (0.05 to
  0.17); the middle dot is worse in the US dialogue (0.05 to 0.24) and
  better in the three others (0.31 to 0.51 down to 0.13 to 0.16). The
  letters were judged by eye instead, large and in the game, beside the
  console's: the strokes were fitted to its pixels one by one, so the
  traced letters measure further from them in the table (the Z 0.12 to
  0.27) where they follow the same design. The European fit moved with
  the traced letters, and the strokes' glyphs it places moved with it, by
  a quarter of a pixel at most (`Ù`, `Ú`, `Û` 0.11 to 0.17).
- **The digits and the accented letters** (2026-12-24), by Antigravity's
  Gemini too. The digits, `'`, `"`, the comma and the period are one sheet,
  the 9 and the 7 from a second, larger one. The accented letters came right
  only with each beside its plain letter on the sheet, the stroke's thickness
  given in pixels and the marks' sizes in the console's; the small ones only
  with that plain letter this font's own, already sharp, for the drawing to
  copy its body (from the console's alone, the `ñ` came with square feet and
  the `ç` with ends cut straight, unlike the `n` and the `c`). `ç` and `Ç`
  are a last sheet, their cedilla asked for as short as the console's. The
  other capitals come from sheets of the console's alone. Sized after the
  tracing, the shapes as drawn: each digit's top on the console's (the
  capitals' line; the 4, the 5 and the 7 a little under it), the period as
  wide as the colon's dots, and the small accented letters as wide as their
  plain letters. The accented capitals but the `Ç` keep the drawing's width:
  at the plain letter's the `À` measured worse (0.28 to 0.39). The digits, the
  period and most small accented letters measure further from the console's
  European message page than the strokes did (the ë 0.12 to 0.23, the 3 0.09 to
  0.13), as the plain letters do; the O, the U, the ß and the Œ measure nearer
  (the Œ 0.23 to 0.11). Picked by eye, large, beside the console's.
- **The last signs** (2026-12-25): `@`, the braces, `–`, `¡` and `ª`, from
  two sheets by Gemini 3 Pro Image, each sign beside characters of this font
  already finished; a second request closed the `@`'s ring at the lower right.
  The drawings came up to a third too heavy, so each sign is brought to the
  width, the height and the place of the console's, its shape as drawn; the
  `¡` keeps the drawing's width, as heavy as this font's `!`. The gap between
  its dot and its stem is the console's, smoothed (1.5 pixels), a little wider
  than the strokes' was. `ª`, `º` and `–` are placed by rules of their own
  (`make_table.py`'s `LIFTED` and `PLACED_WIDE`), and with them the new `ª`
  and `–` pass the gate in every text font. The `@`, the braces and the `¡`
  measure further from the console's than the strokes by more than 0.03 in one
  or two of the four, 0.06 at most (the `}` 0.15 to 0.21): picked by eye, large, for the
  strokes' cut ends and the joint of the `@`. The `º` keeps its strokes.
- **The fit held.** The four text fonts keep the fit their letters were
  judged with (`make_table.HELD`): fitted again after new digits, the
  European message font came out 2.5% wider and a step thinner.

After a change to the file, build the font (`build_font.py`) and the whole
table again.

### The names' font: Rogue Letters Names

The console's names font (`name`: the speaker's name over the dialogue
box, the names over heads) is another design, not the message font made
smaller: heavier and narrower, with a two-storey a, a 4 closed at the top,
a 9 whose stem curves round, a J with a bar on top, an M with upright legs.
It gets a typeface of its own, Rogue Letters Names
(`thirdparty/fonts/rogue-letters/RogueLettersNames-Regular.ttf`), drawn the
same way with `--font name` on every tool (`profiles.py` lists the fonts):
its skeletons in `skeletons_name.py` (its 16x18 cell; `dump_cells.py CHARS
--font name`), its fit in `strokes_name.json`, Andika's fit to it in
`andika_fit_name.json`, its files in `build/typeface/strokes/name`. Its
comma, apostrophe and quotes are the message font's drawn "9".

Its skeletons' module holds more than the message font's:
- `MIRROR`: a glyph drawn as another's mirror image, not fitted on its own
  (`]` from `[`, `)`, `}`, `>`): the other's fitted nodes reflected across
  their console ink's centres of mass, the same pen. Fit the other first;
  a fit of every glyph does.
- `PULL_FOR` may give one weight a stroke: the a's stem and foot held to
  their drawing, its bowl free.
- `ACCEPT`: a check of `check_glyphs.py` a glyph is let off where the user
  chose a drawing the console's does not have (the @'s ring left open).
- Where the user wanted a glyph unlike the console's (the t's and a's ends
  turned up, the ±'s plus on its bars' middle, the l's shorter foot), its
  nodes are held (`PULL_FOR`), or the fit draws it back to the console's.

A round of work: fit, assemble, check, look at every glyph big, then the
review page for the user; the font and the table once it is approved.

```
build/venv/Scripts/python -I tools/typeface/strokes/stroke_fit.py --font name --chars "a9"
build/venv/Scripts/python -I tools/typeface/strokes/stroke_fit.py --font name --assemble
build/venv/Scripts/python -I tools/typeface/strokes/check_glyphs.py --font name
build/venv/Scripts/python -I tools/typeface/strokes/review_page.py --font name
build/venv/Scripts/python -I tools/typeface/strokes/build_font.py --font name
build/venv/Scripts/python -I tools/typeface/make_table.py name=... (the command above)
```

Since 2026-12-26 none of its characters is the strokes' any more: all 157
are traced from Gemini's drawings, as the message font's are (above), and
`build_font.py --font name` puts them in from `strokes/letters_names.json`
(`--strokes-only` leaves them out: the font a new tracing starts from;
`traced_glyphs.py --font name` writes the file).

- **The drawings**: four sheets of words from the English page (the
  capitals, the small letters, the digits, the signs), then the European
  page's marks and signs on sheets where every plain letter was this font's
  own, already finished, so only the marks were left to draw. The first
  sheets of `à á â ä`, `è é ê ë` and `ì í î ï` (and the capitals') came with
  steeper accents, cut level, than those of `ò ó ô ö`; asked again with the
  finished `ò ó ô ö` at the start of each line, they came the same.
- **The e's bar is slanted**: it rises to the right, on both pages (about
  10 and 13 degrees by the cells' rows). The first request said it was
  level, and it came level; `e è é ê ë œ` were drawn again on a sheet where
  everything else was finished. Read the console's cells before describing
  a letter in a request. In the table only those six letters' rows are new:
  the others keep the places they had. A whole new table moves some of them
  by up to a quarter of a console pixel, with the same outlines: the fit
  draws hinted, which depends on the whole font, and the game does not.
- **The tracing** finds the outline between the drawing's pixels and keeps
  its corners sharp and its straight runs straight; the shapes are the
  drawing's. A letter with a flat foot or top is brought to its line, and
  the `Ç`, which the console draws lower than its C to make room for the
  cedilla, is brought to the console's height whole, a quarter pixel under
  its place there, where it measures nearest.
- **Against the console's**, in the table's own fit, the European page is
  nearer than the strokes were (a mean error of 0.170 to 0.147) and the
  English page farther (0.079 to 0.103: the strokes were fitted to those
  very pixels; the farthest are the colon, the `※` and the full stop). Picked by eye, large and in the game, for the square dots, the
  straight stems and the cut ends.

### The title's letters: Rogue Letters Title

The title screen's choices (NEW GAME, CONTINUE, OPTIONS, INSECTRON) are
wide capitals, as square as round, a picture and not a font of the game.
They get a typeface of their own, Rogue Letters Title
(`thirdparty/fonts/rogue-letters/RogueLettersTitle-Regular.otf`, a family
of `family_font.py`), whose 19 capitals serve the five languages: traced
from one drawing Gemini made of the console's letters (2026-12-30), all at
one height but the round ones, which go a little past it, in place of the
pen strokes of before (the user: their S, G and O had uneven corners).
Every word is at one size, but NOUVELLE PARTIE, which the console squeezes.

A font built again can number its glyphs otherwise, and the table holds
those numbers: make the table again after it, or the game draws the wrong
letters.

### Fonts made from another's letters: Digits, Press, Column, the families, the battle's

These small fonts are another typeface with some glyphs changed to what
the console draws, each by a script that builds the same file from the same
source and renames it:

- `digits_font.py`: Rogue Letters Digits, from Michroma Regular
  (`thirdparty/fonts/michroma`): the upright strokes wider (the table
  draws these digits squeezed across), and the P a small capital (the P
  after the Battle Recorder's points, the only letter drawn from the
  digits' rows). Its ten digits are drawn by `draw_digits.py`, one pen for
  all along paths set by the save files' digits, the largest the menus
  draw (2026-12-22; Michroma's 2 was not the console's, and the digits
  traced from Gemini's drawings came out rectangular or too round); its
  slash is traced from a drawing Gemini 3 Pro Image (Nano Banana Pro) made
  of one of the Insectron's. Both are kept in `letters_digits.json` and put
  in place by `traced_glyphs.apply`. The table draws each set bolder or
  thinner than it fits, some taller, and all wider (`DIGITS_GROW`,
  `DIGITS_TALL`, `DIGITS_WIDEN`, above), the clock's P, X and colon,
  Michroma's, beside them included.
- `press_font.py`: Rogue Letters Press, from TeX Gyre Heros Condensed Bold:
  the P, r, e and s of the briefing screen's "Press" moved toward the
  console's pixels (`letters_press.json`, made by `adapt_word.py`), the e
  and the r with points put by hand after them.
- `column_font.py`: Rogue Letters Column, from TeX Gyre Heros Bold, no
  longer drawn by the game (its last word, the Factory's plate "Complete",
  went to Rogue Letters on 2026-12-19, the letters of the screen's text;
  its `build` still makes the families' fonts, `family_font.py`): the 21
  letters drawn for the Battle Recorder's list words ("Hunter", "Name", "Points",
  "Monster", "Target", "List", "Total", "Rank", "Hunted"). No typeface
  measured is the console's there (letter by letter another came nearest,
  and its g has two bowls), so the outlines in `column_letters.json` are
  the typeface's moved to the console's pixels, every word modelled whole
  and a letter one shape in all its words; the g, R, r, M and m are simple
  shapes drawn for it. The file is the source: the script builds the font
  from it, each letter's side room from the words' letter places (needs
  numpy and skia-pathops).
- `family_font.py`: one font for every word the console writes in one
  design, each letter drawn once (the user, 2026-12-11: not "uma letra
  diferente para cada palavra"). Rogue Letters Labels is the first: 24
  list and column titles of the menus, which had five fonts between them,
  the shop's titles "Shop", "(Buy)" and "(Sell)" (their h and l no taller
  than the capitals: the glyphs `h.Low` and `l.Low` at its end, `LOWERED`;
  the l's top there cut level, `LEVELLED`),
  the battle's "SKIP:", "CAMERA: HIGH", "CAMERA: LOW" and "AUTO
  Lock-On", the Insectron's nine titles and its "Resistance", and the Frog
  Log's "Combine List", with the battle's in French, German, Spanish and
  Italian ("CAMÉRA:", "Autom. Anvisieren", "BAJA"...) and "ÉTAT". Those
  words name three more second drawings at its end: `colon.Low` (the same dots,
  higher, `colon.High`, in the English "CAMERA:"), the capitals
  drawn small of "Alta" and "Bassa" (`a.sc`...), and `e.Slant`, an e with a
  leaning bar, from Gemini's drawing of "Touche L3". Rogue Letters Battle is the second: the battle's slanted
  "Hits!", "Miss!", "Damage", "No Damage", "PUSH!!" and "PERFECT!", which
  had a font each, and the small "Miss", its letters upright and leant by
  each word's `set=`; and those words in French, German, Spanish and Italian
  ("Verfehlt!", "¡PERFECTO!"...). The European words for a miss take a second
  drawing of the a, e, é and o, as the console does: the glyphs `a.Miss`...
  at its end, `alternates` in its JSON, named by the word's `a=a.Miss`; the
  large words a "!" of their own and it turned over as the ¡
  (`exclam.Straight`, `uni00A1.Straight`), and "¡Pulsa!" the "!" of "Hits!"
  turned over (`uni00A1.Turned`).
  "Golpes" has an o, p, e and s of its own too (`o.Hit`...).
  Rogue Letters Main Menu is the
  third: the 41 words of the main menu, the transporter, the slots, the
  Factory's menu and its materials, the Battle Recorder's titles and the
  shop's "Buy", "Sell", "Sold-out" and "Hunter's License", which had five
  fonts between them, and on Windows the system's Arial Black in 27; the
  Galaxy Map's title and eight planets; the Insectron's "Load", "Save" and
  "Battle Start!!", its banners ("BATTLE START", "YOU WIN!", the TURN
  words...) and the Factory's "Success!" and "Failure...", leant by their
  rows' `set=`; "SEVENTH" and "MYSTERY"; the insect sheet's "HP" and "EXP",
  and the "HP" of the Vs. menu's insect panel; the "1P" and "2P" of the
  Vs. menus' load panel and the Factory's "ERROR"; the battle's end's "Lv UP!",
  its "!" an even bar, ATTACK!'s, and its P Player Bonus!'s, squarer
  (`family_font.py`'s `BORROWED`); the place names shown on entering an area
  and the Insectron's match captions, whose page the game draws letter by
  letter: each character of it, in the five languages, is a word of one
  letter (`pieces.caption_words`), in relief, the 0 and 3 to 9 and the signs
  this font lacks from others (`CAPTION_STYLES`, 2027-01-01);
  and the 72 words of the English name cards and the 257 of the French,
  German, Spanish and Italian ones,
  wider than the menus' (the rows' `set=`, one size for the names and one
  for the epithets). The three's letters were traced from drawings Gemini
  made of the console's words, cleaned and levelled; the main menu's from
  the name cards, which have them largest, and the few no card has from the
  menus'; its Y and full stop from a later drawing, and its "!" is Rogue
  Letters Battle's, wider (2026-12-26); its letters with an accent from
  drawings of the European cards' words, letter and mark together
  (2026-12-31).
  Rogue Letters Insect is the fourth: the ten words of the Insectron's
  insect sheet ("Condition:", "Satiety", "Str", "Def", "Knockback",
  "Confusion", "Cut", "Explosion", "Throw", "Poison"), lighter and
  rounder than the main menu's, which drew eight of them before; its
  letters were traced from one drawing Gemini 3 Pro Image (Nano Banana Pro)
  made of the ten words together, so that every letter has one stroke, and
  a few widened or narrowed across to the console's widths
  (`family_font.py`'s docstring says which).
  Rogue Letters Party and Rogue Letters Hooded are the last two: the
  members' names in the menus, capitals and small capitals already leaning
  as the console's (their rows' `set=` leans them no more). "Hooded Man" has
  a font of its own, its letters narrower on the console. The small capitals
  are the fonts' lower-case letters.
  `letters_labels.json`, `letters_battle.json`, `letters_mainmenu.json`,
  `letters_insect.json`, `letters_party.json`, `letters_hooded.json` and
  `letters_turn.json` (below) are the sources. The glyphs' order is fixed, with a slot at its
  end for each accent of the European texts, empty until its letter is drawn,
  so that drawing them later moves no glyph's number in the table.
- `place_letters.py`: the places of those letters in each word, on the
  console's own (the words of `letters_labels.json` and the others, the rows'
  `pens=`), leant where the row's `set=` leans them; `letters_menu.json` holds
  places alone, for "Team Command" and the shop's "(In Development)" and
  "(Coming Soon)" in the game text's Rogue Letters Menu, and `letters_message.json` for the Allies'
  "Power" in the message font, Rogue Letters. The console spaced
  its words by hand, and the places count for more than the drawing: with
  the font's own spacing the new letters were no nearer the console than
  the old fonts. The main menu's letters, heavy and squeezed, keep half a
  texel between them (`CLEAR`), or "co" would run into one shape; the
  members' names keep one and a half, their letters drawn
  narrower for it (`set=`); the insect sheet's a whole texel, but for the a and c of Knockback, which the
  console draws touching (`PAIR_CLEAR`). Run it
  after a letter changes or a word joins the family, with `--word` for each
  word that changed (the others' places were judged in the game), then
  `remake_words.py labels`.
- `battle_font.py`: Rogue Letters Warning and Attack, the battle's
  "WARNING!!" and "ATTACK!", from Rogue Letters Main Menu, each word's
  letters traced from two drawings (`letters_warning.json`,
  `letters_attack.json`, `trace_word.py`'s: the exclamation marks from the
  second, the user's picks, 2026-12-16 and 2026-12-17; WARNING!!'s
  letters from Gemini 3 Pro Image, Nano Banana Pro, the rest from Gemini).
  The exclamation marks, from the other drawing, and WARNING!!'s G, drawn
  past the others' top and foot, are scaled to the others' height, by
  their outlines: the game colours each row of a word's letters as the
  console's letters in that row (`pieceColours`), the rows past them as the
  nearest, so the G's overshoot came out dark (2026-12-17). ATTACK!'s
  letters stand where its file has them (`pens=` in `pieces.WORDS`);
  WARNING!!'s are centred on the console's, at the size that puts them on
  its rows (`set=`: the tracing had fitted the G's overshoot to the
  console's height).
  Their files, and `letters_challenge.json`, hold after the word's letters
  those the word needs in French, German, Spanish and Italian (2026-12-28),
  traced from one Gemini drawing a face, at the width that brings the
  letters the drawing shares with the font to the font's; the "¡" is the "!"
  turned over (`TURNED`). Each of those words has a size of its own, as on
  the console. ATTACK!'s four and HERAUSFORDERUNG!, whose console letters
  touch, stand where the file's "words" have them (`pens=`), measured letter
  by letter on the console's pixels; the others are centred on the console's.
  The files of Abilities, Down and Shop hold the European words'
  letters the same way (2026-12-28), and their "words" each word's size and
  places. A letter drawn for a wide word comes out thin in a narrow one:
  "Fähigkeiten" and the others of its row take a second, heavier drawing
  (`i.Narrow`..., `alternates` in the file, named by the word), and "KO..."
  wider stops (`period.Wide`). The leaning e of that row (`e`, `e.Narrow` and
  the é's, which keeps its accent) is that of "Touche L3" too (the user's
  pick, 2026-12-29). So is that of "Suggestions", whose S and s are Rogue
  Letters Menu's. "Vorschläge", "Sugerencias" and "Consigli" are Rogue Letters Menu,
  and "ESTADO" is Rogue Letters Main Menu, which were nearer the console's
  than letters drawn for them.
  The European words of the battle's end (2026-12-29) use the English ones'
  fonts: "Objets acquis", "Leistung" and the other greys Rogue Letters
  Acquired, "Bonus joueur !" and the others Rogue Letters Bonus, "+1 NIVEAU !"
  and the others Rogue Letters Main Menu (its "¡" is its "!" turned over, and
  its larger "+", `plus.Tall`, TeX Gyre Heros Bold's). The letters the first
  two lacked are lent between them, EndExp and Skills; the g, O, G, C, L, b,
  j, f and the accented ones are traced from two drawings Gemini made of the
  console's words.
  The European words of the main menu, the transporter and the Load and Save
  lists (2026-12-29) use the English ones' fonts too: Rogue Letters Main Menu,
  whose j, á, ä, è, é, ó and ü, which no English word has, are traced from two
  more of Gemini's drawings, each at its plain letter's size (the j at the
  i's); the text font for "NEW DATA", the red "not enough free space" and
  "Lv"; TeX Gyre Heros for "FILE" and the short ones ("PV", "ESP").
  The European words of the members' screen, the items and the shop
  (2026-12-29) use the English ones' fonts as well, with the letters those
  lacked traced from Gemini's drawings of the words: Rogue Letters Labels'
  à, ä, ó, ü and x, eleven of Rogue Letters Framed's ("Joueur", "Spieler",
  "Jugador", "Giocatore") and twelve of Rogue Letters Hooded's ("La Capuche",
  "Kapuzenm.", "Encapuch.", "Incapucc."). "Armes de", "Waffen von", "Armas
  de" and "Armi di" are lighter on the console than "'s Weapons", so they
  have a font of their own, Rogue Letters Weapons Of.
  The European words of the Battle Recorder and the Galaxy Map (2026-12-30)
  use the English ones' fonts, with two letters more, traced from Gemini's
  drawings of the words: the Z of Rogue Letters Labels ("Ziel") and the ô of
  Rogue Letters Main Menu ("Vaisseau fantôme").
  Those of the Factory (2026-12-30) too, their missing letters traced from
  Gemini's drawings of the words: the q of Rogue Letters Main Menu
  ("Alquimia"), seven capitals of Rogue Letters Operating ("EN COURS", "IN
  BETRIEB", "FUNCIONANDO", "FUNZIONANTE") and the button's letters in Rogue
  Letters Press ("Appuyez sur", "drücken", "Pulsa", "Premi"). "¡Lo has
  conseguido!" takes a lower ¡ (`uni00A1.Under`). The title
  ("Usine", "Fabrik", "Fábrica", "Officina") has a font of its own, Rogue
  Letters Factory Title, whose F, a, c and r are Rogue Letters Factory's.
  Those of the Insectron (2026-12-30) too, their missing letters traced from
  Gemini's drawings of the words: seventeen of Rogue Letters Insect
  ("Rückstoß", "Sättigung", "Satiété"...), the ñ and ö of Rogue Letters
  Labels and the É and À of Rogue Letters Main Menu, each accented letter at
  its plain letter's size. The Spanish and Italian turn notices ("TURNO DEL
  JUGADOR", "TURNO GIOCATORE") are in capitals and small capitals as thick
  as they, which no other word here is: a font of its own, Rogue Letters
  Turn, whose lower case is the small capitals.
  The last of the menus' (2026-12-30) needed no new letter: the settings'
  values in Rogue Letters, "Désactiver suggestions" and "Flux de
  révélations" in Rogue Letters Labels (which has the accents that the
  English title's font, Flow, has not), "Le Septième mystère" in Main Menu
  and "Appuyez sur" in Press.
  And Rogue Letters Big Digits, the battle's large digits: TeX Gyre Heros
  Bold's with the 2 redrawn after the console's (`MOVED`), held at Heros
  Bold's fit (`HELD_SETS` in `make_table.py`). And Rogue Letters Game Over,
  the defeat's "GAME OVER", Rogue Letters Suggestions, the battle's balloon
  "Suggestions", and Rogue Letters Status, the "STATUS" over the battle
  menu's status balloon: TeX Gyre Heros Regular, Condensed Bold and Bold
  with the word's letters traced from a drawing (`letters_gameover.json`,
  `letters_suggestions.json`, `letters_status.json`, made by
  `trace_word.py`), taken as they are. So are the words alone in their
  design elsewhere (the user's picks from sheets of Gemini's drawings,
  2026-12-17): Rogue Letters Level, the battle's end "LEVEL UP !" (TeX Gyre
  Heros Regular); Rogue Letters Story, the briefing screen's "Story" (TeX
  Gyre Termes Regular, slanted as drawn); Rogue Letters Pause and
  Operating, the pause screen's "PAUSE" and the Factory's "OPERATING" (TeX
  Gyre Heros Condensed Bold); and the shop's infinity sign, Rogue Letters
  Infinity. And, picked the same way, the weapons screen's "'s Weapons" and
  its tabs M, S and W (one face, Tabs), the main menu's "?", the battle's
  "L3" and "Abilities", the Factory's "? ? ?", and the battle's end
  "Player Bonus!", "Acquired Items", "Skills" and "Exp"; and the battle's
  "CHALLENGE!" (2026-12-18; its "!" since 2026-12-28 from Gemini's drawing
  of SFIDA!, as TeX Gyre Heros Condensed Bold's narrows more than the
  console's). In seven of them ("'s Weapons", "L3", "Abilities", "Player
  Bonus!", "Acquired Items", "Skills" and "Exp") the stems and bars the
  drawing left leaning a few degrees were then set upright or level, each
  where it measured nearer the console's ("'s Weapons" only its level ones:
  the word is slanted), and L3's L given square ends, as the console's (the
  user, 2026-12-17, by eye); the letters files hold them so. A face's rows
  hold the letters file's em (`set=`); with `pens=` where the drawing's
  places came nearer the console's than each letter centred on it ("'s
  Weapons", L3, "? ? ?"), without it elsewhere. And the title screen's
  "Press the START button" (Rogue Letters PressStart, with `pens=`; only the
  trade show demo shows it, this game never does) and the
  Revelation screen's "Revelation Flow" (Rogue Letters Flow), over TeX Gyre
  Heros Bold (the user, 2026-12-27): each drawn by Gemini in two or three
  lines, for larger letters, the lines then set on one baseline by their
  flat-footed letters (not the round ones, which go below it) where the
  console's words stand, and traced at the drawing's own size (`--texel`,
  22.75 and 21.125). Flow's letters stand where the table centres each on
  the console's, but for the first v, 0.375 texels to the right: the centred
  one touched the e before it (the user, 2026-12-27), its columns cut
  wrong where the console's letters touch; it is where the console's
  pixels and the drawing put it. So its file's `pens` are not the trace's.
  And four more, each from one drawing by Gemini on its website, traced at
  the drawing's own size (the user, 2026-12-27): the framed "Player" (Rogue
  Letters Framed) and the shop's small "Sell" (Sell; its S the Skills
  font's, sized to the console's, in place of Gemini's square one), both with
  `pens=`; the battle's damage digits and their "/" (Damage; drawn in two
  lines, their `pens` set on one; the game draws them with a dark edge two
  texels wide right and down, as the console's); and the Insectron battle's "VS" (Versus), drawn from
  its letters' lit faces alone, so fitted freely, a step heavier.
- `trace_word.py`: a word's letters traced from a sharp drawing of the
  console's word, white on black, in place of moving a typeface's
  (`adapt_word.py`). The drawings are Gemini's (Google's Antigravity, its
  image generator, or Gemini 3 Pro Image through OpenRouter), each made
  from the console's word enlarged and kept
  out of the repository; the user found them closer to the console than
  the letters moved (2026-12-09, the battle's words: in the game, 0.88 to
  0.96 of the console's fill against 0.64 to 0.85). The script vectorizes
  the drawing (potrace, the `potracer` package), keeps its proportions at
  the console word's height (or its own size, with `--texel`, the drawing's
  pixels to one of the console's), makes straight runs lines, and writes the
  letters' file that `adapt_word.py` writes, with a `source`: the table
  places those letters as the console's (`pens=`), already slanted (`set=`
  with a slant of 0). WARNING!!'s and ATTACK!'s first drawings measured
  worse than the letters moved, which stayed (2026-12-09); later ones were
  picked over them (2026-12-16 and 17). Where its
  letters stand elsewhere than the console's (the GAME OVER's GAME two or
  three texels tighter), the row leaves `pens=` out and the table centres
  each letter on the console's.

`bar_i.py` gives the menu font (`build_font.py --font menu`) a plain I
beside its own, `I.Bar` under the feature `cv01`, for a word whose I the
console drew without serifs (the shop's "(In Development)": `I=I.Bar` in
`pieces.WORDS`; the Factory's "Incomplete" takes the message font's own,
traced from a drawing). `tilde.py` gives it a "~": the
console's menu font has one and its message font, which the strokes were
fitted to, has none, so it is a wave of one pen drawn to the menu font's
cell. It holds its own copy of the menu font's em and baseline
(`make_table.HELD["menu"]`): change both together.

Make the table again after building one.

**The menus' font from the message font** (2026-12-26). The console's menu
font is its message font narrowed, with heavier stems: of 46 typefaces fitted
to its cells, Rogue Letters is the nearest. So `build_font.py --font menu`
takes each letter of the message font as built and moves its edges outward,
across only, by 0.2 of a menu cell's pixel a side (`menu_letters.py`); the em
in `make_table.HELD` narrows them. A letter corrected in the message font
goes to the menus by building the menu font and the table again. The `t`,
`l`, `m` and `w`, which the console draws otherwise in its menus, are traced
from a drawing Gemini made of the menu font's small letters
(`letters_rogue_menu.json`). Mean difference from the console's cells, the
strokes' before and these after: small letters 0.19 to 0.15, capitals 0.24 to
0.20. "Hunter Points", whose `t` has the message font's tail, is drawn with
the message font, and so is "Team Command", too narrow for the menus' `m`.
`HELD["menu"]`, `menu_letters.py` and `tilde.py` hold the
same em: change the three together.

### The Factory's letters: Rogue Letters Factory, from TeX Gyre Heros

The Factory's title is Helvetica Bold: TeX Gyre Heros Bold's letters (a
free Helvetica, `thirdparty/fonts/tex-gyre`), placed on the console's with
one scale across and one down for all seven, fit them about as well as
each with its own. So Rogue Letters Factory is not pen strokes but those
letters, cut out of the word the same way (`word_letters.py`, a 20x19
cell) and changed only where the console's differ: `adapt_font.py` moves
each letter's outline points toward the console's pixels, held to the
design (a point moves with its neighbours and little, upright and level
lines stay so, smooth joins stay smooth, every bend stays as it was; freer,
the c's counter came out wavy), into `letters_factory.json`; `build_font.py
--font factory` makes the font from them, with its letters spaced as the
title's, renamed as the GUST Font License asks, what changed and where the
original is in its names, and the licence beside it.

```
build/venv/Scripts/python -I tools/typeface/strokes/stroke_fit.py --font factory --base
build/venv/Scripts/python -I tools/typeface/strokes/adapt_font.py
build/venv/Scripts/python -I tools/typeface/strokes/build_font.py --font factory
build/venv/Scripts/python -I tools/typeface/make_table.py ... words_factory=... (the command above)
```

## The pages of text printed on the scenes

Five texts of the story are pictures on a flat model of their scene, not
letters the game writes, so they have no rows in the table: each is a page
drawn here once, 4 pixels a texel, kept in `src/scene_pages/` and put in the
picture's place by `src/scene_pages.cpp`.

`scene_pages.py` draws four from our fonts, each letter where the console's
is: chapter 9's opening, chapter 10's letter, the epilogue (Rogue Letters;
chapter 9's second and third lines are another typeface, Rogue Letters
Names) and THE END (TeX Gyre Heros, with the D of Rogue Letters Title). The
dialogue's I, l and straight quotes come from Heros there, as the console's
are plain bars in these pages. Congratulations!! is a picture, as its gold is
shaded: Gemini drew it from the console's word, and `congratulations.py`
brings its drawing (not kept here) onto the console's place and takes out the
grey behind it.

The European text has each page in its language: the same fonts, but for
chapter 9's, all in Rogue Letters, and Fin, Ende and Fine, from Michroma, the
e at a size of its own. The Spanish Fin is the French picture. Félicitations !, Glückwunsch!!,
¡Enhorabuena! and Complimenti!!! are Gemini's too.

Both read the sizes and places from the player's extracted disc, with the
European text installed (`Install-European.bat`), and put none
of its pixels in the pages; `--sheet DIR` writes the console's page beside
ours, which has them and never goes into git.

```
python -I tools/typeface/scene_pages.py
python -I tools/typeface/congratulations.py DRAWING [--lang fr]
```

### The signs in the scenes' art

`scene_signs.py` draws the signs that are part of a picture, which are
English in every language: EMERGENCY, SYSTEM DELETED, the newscast's words
and the fan club's two cards. Gemini drew the words from the console's, and
`--trace` takes their outlines into `strokes/letters_signs.json`, each letter
at its place in the console's picture, with the few colours and sizes measured
there (the newscast's white edge; the cards' bevel: its shine, its shade and
how soft they are).

The newscast's red frame and its blue plate (a box, a curve, a slit and the
colours across it, measured on SPACE-REPORT's picture, where it is twice as
large) are drawn here too. Its stars and its globe stay the disc's.

The newscast and the cards are art with words in it, and the art cannot be
kept here: such a page is twice as high, its lower half telling where the page
goes over the disc's picture (white). The game puts the two together. In the
cards the page covers the words' boxes with the plain metal around them; the
rest of the card is the disc's.

```
python -I tools/typeface/scene_signs.py
python -I tools/typeface/scene_signs.py --trace DRAWINGS
```
