# Rogue Letters

The typefaces HD interface's Text draws the game's letters from,
made for this project after the console's (`tools/typeface/strokes`):

- `RogueLetters-Regular.ttf` (the dialogue and the menus' lists): pen
  strokes in a copy of Andika, its letters, digits, accented letters and
  most of its signs traced instead from drawings Gemini made of the console's
  glyphs, a sheet of words at a time (the signs and marks from four drawings
  by Gemini 3 Pro Image, the rest from Gemini's), with a plain I beside its
  own for one word (`I.Bar`, the feature `cv01`), the drawings not kept
  here (`traced_glyphs.py`, `letters_rogue.json`); the small spurs
  where the bars of A, B, D, F, H, P and R meet the stem, which the drawing
  had smoothed away, were added to it before tracing, along its own edges;
  SIL Open Font License, `OFL.txt`.
- `RogueLettersNames-Regular.ttf` (the names): every character traced from
  drawings Gemini made of the console's glyphs, a sheet of words at a time,
  in a copy of Andika, the drawings not kept here (`traced_glyphs.py`,
  `letters_names.json`); SIL Open Font License, `OFL.txt`.
- `RogueLettersMenu-Regular.ttf` (the menus' own font and the words drawn
  in the menus' pictures):
  pen strokes, in a copy of Andika (`strokes_menu.json`), with a plain I
  beside its own (`I.Bar`, the feature `cv01`; `bar_i.py`) and a tilde
  (`tilde.py`); SIL Open Font
  License, `OFL.txt`.
- `RogueLettersDigits-Regular.ttf` (the menus' and the battle's digits):
  Michroma Regular's printable ASCII, its P a small capital and its
  upright strokes wider, with the digits drawn after the console's
  (`draw_digits.py`) and the slash traced from a drawing Gemini made of the
  console's, the drawing not kept here
  (`digits_font.py`, `letters_digits.json`); SIL Open Font License, the
  original and its licence in `../michroma`.
- `RogueLettersRegistered-Regular.ttf` (the registered mark of the memory
  card's messages, in its two sizes): Rogue Letters Digits with its R inside
  the ring of Andika's mark (`registered_font.py`); SIL Open Font License,
  `OFL.txt`.
- `RogueLettersFactory-Regular.ttf` (the Factory's title): TeX Gyre Heros
  Bold's letters, moved a little toward the console's.
- `RogueLettersStory-Regular.otf` (the briefing screen's "Story"): TeX Gyre
  Termes Regular's printable ASCII with the word's letters traced from a
  drawing Gemini made of the console's word, the drawing not kept here
  (`trace_word.py`, `battle_font.py`, `letters_story.json`).
- `RogueLettersPress-Regular.otf` (the briefing screen's "Press"): TeX Gyre
  Heros Condensed Bold with the word's P, r, e and s moved toward the
  console's pixels (`press_font.py`), and the letters the Factory's button
  needs in French, German, Spanish and Italian ("Appuyez sur", "drücken",
  "Pulsa", "Premi") traced from Gemini's drawing of those words
  (`letters_press.json`).
- `RogueLettersLevel-Regular.otf` (the battle's "LEVEL UP !"): TeX Gyre
  Heros Regular's printable ASCII with the word's letters traced the same
  way (`battle_font.py`, `letters_level.json`).
- `RogueLettersMainMenu-Regular.otf` (the words of the main menu, the
  transporter, the slots, the Factory's menu and its materials: "Items",
  "Save", "Blueprints", "Metal"...; the Battle Recorder's "Quarries",
  "Hunting Record" and "Ranking"; the shop's "Buy", "Sell", "Sold-out" and
  "Hunter's License"; "MASTERED", "START" and "button"; the Galaxy Map's
  title and planets; the name cards of the bosses and the area masters): TeX
  Gyre Heros Condensed Bold's printable ASCII with 53 letters drawn after the
  console's, 52 of them (all but the apostrophe) traced from drawings that
  Gemini made of the console's words, the drawings not kept here
  (`family_font.py`, `letters_mainmenu.json`), and a second "!", an even bar
  (`exclam.Straight`, the feature cv01), Rogue Letters Attack's made wider,
  and a second P (`P.Square`), Rogue Letters Bonus's, both for the battle's
  end "Lv UP!", its "¡" (its "!" turned over) and a larger "+" (`plus.Tall`,
  TeX Gyre Heros Bold's) for the European "LEVEL UP !". The j, á, ä, è, é, ó,
  ô, ü, É and À, for the menus' words in French, German, Spanish and Italian,
  are traced from four later drawings of Gemini's. Also the "HP" of the Vs. menu's insect panel,
  the "1P" and "2P" of the Vs. menus' load panel and the Factory's "ERROR".
- `RogueLettersInsect-Regular.otf` (the Insectron's insect sheet:
  "Condition:", "Satiety", "Str", "Def", "Knockback", "Confusion",
  "Cut", "Explosion", "Throw" and "Poison"): TeX Gyre Heros Condensed
  Bold's printable ASCII with 28 letters traced from one drawing that
  Gemini 3 Pro Image (Nano Banana Pro) made of the console's ten words, and
  17 more, for the same words in French, German, Spanish and Italian, from
  two that Gemini made of those, the drawings not kept here
  (`family_font.py`, `letters_insect.json`).
- `RogueLettersTurn-Regular.otf` (the Insectron's turn notices in Spanish
  and Italian, "TURNO DEL JUGADOR", in capitals and small capitals): TeX
  Gyre Heros Condensed Bold's printable ASCII with 19 letters traced from a
  drawing Gemini made of four of the console's, the drawing not kept here,
  and Rogue Letters Main Menu's 1 and 2 (`family_font.py`,
  `letters_turn.json`).
- `RogueLettersTitle-Regular.otf` (the title screen's choices, in the five
  languages, and the P of the main weapon's icon in French, Spanish and
  Italian): TeX Gyre Heros Bold's printable ASCII with 19 capitals traced
  from one drawing Gemini made of the console's, the drawing not kept here
  (`family_font.py`, `letters_title.json`).
- `RogueLettersParty-Regular.otf` (the members' names in the menus, but
  Hooded Man): TeX Gyre Heros Condensed Bold's printable ASCII with 21
  letters (6 capitals and 15 small ones, drawn as small capitals) traced
  from drawings Gemini made of the console's names, the G from a later one
  of it alone, and the ó of the Spanish "Simón" with the lower i, m and n
  beside it, the drawings not kept here (`family_font.py`,
  `letters_party.json`).
- `RogueLettersHooded-Regular.otf` (the menus' "Hooded Man", narrower on the
  console than the other names) and the same name in French, German, Spanish
  and Italian: the same, with the English name's seven letters traced from
  two drawings of it and twelve more from a drawing of the other four
  (`family_font.py`, `letters_hooded.json`).
- `RogueLettersWarning-Regular.otf` (the battle's "WARNING!!", and the same
  warning in French, German, Spanish and Italian): Rogue
  Letters Main Menu with the word's letters traced from two drawings of the
  console's word, the letters from one by Gemini 3 Pro Image (Nano Banana
  Pro) and the exclamation marks from one by Gemini, the drawings not kept
  here (`trace_word.py`, `battle_font.py`, `letters_warning.json`). The
  letters the other languages add (C, D, E, H, O, T, U, Z) are traced from
  one drawing Gemini made of their words; the "¡" is the "!" turned over.
- `RogueLettersAttack-Regular.otf` (the battle's "ATTACK!", and the same
  word in the four languages): Rogue Letters
  Main Menu with the word's letters traced from two drawings Gemini made of
  the console's word, the exclamation mark from the second, the drawings not
  kept here (`trace_word.py`, `battle_font.py`, `letters_attack.json`).
  Its E, F, G, I, N, O, Q, R, U and "¡" were made as Warning's.
- `RogueLettersBigDigits-Regular.otf` (the battle's large digits: the
  suggestions' counter, the damage): TeX Gyre Heros Bold's printable ASCII
  with the 2 redrawn after the console's (`battle_font.py`).
- `RogueLettersBattle-Regular.otf` (the battle's slanted words, one font for
  them all: the Burning Strike's "Hits!", "Miss!", "Damage" and "PERFECT!",
  the battle's "No Damage", the attack chain's "PUSH!!", and the same words in
  French, German, Spanish and Italian): TeX Gyre Heros Condensed Bold's
  printable ASCII with 44 letters, five of them accented or a Spanish mark,
  traced from sharp drawings that Gemini (Google's Antigravity, and its
  website for the European words) made of the console's words, the drawings
  not kept here, and stood upright, the exclamation mark from a later drawing
  of "Hits!"; a second a, e, é and o (`a.Miss`..., the feature cv01) for
  "Raté !", "Mancato!", "¡Fallo!", "Verfehlt!" and the small "Raté", which
  the console draws in another design, and the "!" turned over as the ¡ of
  "¡Pulsa!" (`uni00A1.Turned`); another "!" Gemini drew of the console's, also
  turned over, for the large words (`exclam.Straight`, `uni00A1.Straight`),
  and an o, p, e and s for "Golpes" (`o.Hit`...; `family_font.py`,
  `letters_battle.json`).
- `RogueLettersGameOver-Regular.otf` (the defeat's "GAME OVER"): TeX Gyre
  Heros Regular with the word's letters traced from Gemini's drawing of the
  console's (`trace_word.py`, `battle_font.py`, `letters_gameover.json`).
- `RogueLettersSuggestions-Regular.otf` (the battle's balloon
  "Suggestions"): TeX Gyre Heros Condensed Bold with the word's letters
  traced the same way (`letters_suggestions.json`).
- `RogueLettersStatus-Regular.otf` (the "STATUS" over the battle menu's
  status balloon): TeX Gyre Heros Bold with the word's letters traced the
  same way (`letters_status.json`).
- `RogueLettersDown-Regular.otf` (the battle's red "Down..." over a fallen
  member's portrait): Rogue Letters Main Menu with the word's letters traced
  the same way (`letters_down.json`).
- `RogueLettersShop-Regular.otf` (the balloon "SHOP" over the shopkeeper):
  TeX Gyre Heros Condensed Bold with the word's letters traced the same way
  (`letters_shop.json`).
- `RogueLettersInfinity-Regular.otf` (the shop's infinity sign): TeX Gyre
  Heros Condensed Bold with its infinity sign traced from a drawing of the
  console's, two rings crossing (`letters_infinity.json`).
- `RogueLettersPause-Regular.otf` (the pause screen's "PAUSE") and
  `RogueLettersOperating-Regular.otf` (the Factory's "OPERATING"): TeX Gyre
  Heros Condensed Bold with the word's letters traced from one drawing of
  both words (`letters_pause.json`, `letters_operating.json`). Operating also
  holds the B, C, D, F, S, U and Z of the French, German, Spanish and Italian
  words, traced from Gemini's drawing of them.
- `RogueLettersWeapons-Regular.otf` (the weapons screen's "'s Weapons"),
  `RogueLettersTabs-Regular.otf` (its tabs M, S and W),
  `RogueLettersL3-Regular.otf` (the battle's "L3"),
  `RogueLettersQuestions-Regular.otf` (the Factory's "? ? ?"),
  `RogueLettersBonus-Regular.otf`, `RogueLettersAcquired-Regular.otf` and
  `RogueLettersSkills-Regular.otf` (the battle's end "Player Bonus!",
  "Acquired Items" and "Skills"): TeX Gyre Heros Bold's printable ASCII
  with the word's letters traced from a drawing of the console's;
  `RogueLettersQuestion-Regular.otf` (the main menu's "?"),
  `RogueLettersEndExp-Regular.otf` (the battle's end "Exp") and
  `RogueLettersAbilities-Regular.otf` (the battle's "Abilities"): TeX Gyre
  Heros Condensed Bold's so (`battle_font.py`, `letters_weapons.json` and
  the others by the same names). L3's drawing is Gemini 3 Pro Image's, the
  others Gemini's; in seven of these words the stems and bars the drawing
  left leaning a few degrees were set upright or level after tracing, and
  L3's L given square ends.
  Bonus and Acquired also hold the letters of the European words of the
  battle's end ("Bonus joueur !", "Erlangte Gegenstände"...): most lent by
  each other, EndExp and Skills, the g, O, G, C, L, b, j, f and the accented
  ones traced from two drawings of those words by Gemini.
- `RogueLettersWeaponsOf-Regular.otf` (the weapons screen's "Armes de",
  "Waffen von", "Armas de" and "Armi di", lighter on the console than "'s
  Weapons"): TeX Gyre Heros Bold's printable ASCII with their 13 letters
  traced from Gemini's drawing of the four, not kept here (`battle_font.py`,
  `letters_weaponsof.json`).
- `RogueLettersFactoryTitle-Regular.otf` (the Factory's title in the same
  languages, "Usine", "Fabrik", "Fábrica" and "Officina"): TeX Gyre Heros
  Bold's printable ASCII with Rogue Letters Factory's F, a, c and r, and the
  other letters traced from Gemini's drawing of the four words
  (`battle_font.py`, `letters_factorytitle.json`).
- `RogueLettersIcons-Regular.otf` (the framed M, S and ? beside a weapon's
  name),
  `RogueLettersSuffix-Regular.otf` (the signs a weapon's name can end with:
  +, S, X, Z, Σ and Ω) and `RogueLettersEx-Regular.otf` (its "EX", narrower):
  TeX Gyre Heros Bold with those letters traced from drawings of the
  console's: one of them all by Gemini 3 Pro Image, and one each for the M
  and the ? by Gemini on its website (`letters_icons.json`,
  `letters_suffix.json`, `letters_ex.json`).
- `RogueLettersPressStart-Regular.otf` (the title screen's "Press the START
  button") and `RogueLettersFlow-Regular.otf` (the Revelation screen's
  "Revelation Flow"): TeX Gyre Heros Bold with the word's letters traced from
  Gemini's drawing of the console's (`trace_word.py`, `battle_font.py`,
  `letters_pressstart.json`, `letters_flow.json`).
- `RogueLettersFramed-Regular.otf` (the framed "Player" of the menus, and
  the same word in French, German, Spanish and Italian) and
  `RogueLettersVersus-Regular.otf` (the Insectron battle's "VS"), over TeX
  Gyre Heros Bold, `RogueLettersSell-Regular.otf` (the shop's small "Sell")
  and `RogueLettersDamage-Regular.otf` (the battle's damage digits and their
  "/"), over TeX Gyre Heros Condensed Bold: those letters traced from
  Gemini's drawings of the console's, the drawings not kept here, but for
  the S of "Sell", `RogueLettersSkills`'s (`letters_framed.json`, `letters_versus.json`, `letters_sell.json`,
  `letters_damage.json`).
- `RogueLettersChallenge-Regular.otf` (the battle's "CHALLENGE!", and the
  same word in the four languages): TeX
  Gyre Heros Condensed Bold with the word's letters traced from a drawing
  of the console's (`letters_challenge.json`). Its D, F, I, O, R, S, U, É,
  Í, "!" and "¡" were made as Warning's.
- `RogueLettersMoney-Regular.otf` (the menus' money digits, 0 to 9): TeX
  Gyre Heros Condensed Bold with its ten digits traced from a drawing of
  the console's (`letters_money.json`).
- `RogueLettersLabels-Regular.otf` (the menus' list and column titles:
  "Settings", "Hunter", "Equipment", "Item List" and the others, 24 words,
  the shop's "Shop", "(Buy)" and "(Sell)", and the battle's "SKIP:",
  "CAMERA: HIGH", "CAMERA: LOW" and "AUTO Lock-On", and the Help list's tag
  "New", in the five languages): TeX Gyre Heros Bold's
  printable ASCII with 42 letters traced from drawings that Gemini made of
  the console's words, the drawings not kept here, the colon drawn after
  the console's, the G, the parentheses, the R, the S and the c traced from
  later drawings, sized to the other letters' height (the R a little wider than
  drawn) and to the parentheses' before, and the
  O and U reshaped to the other letters' height and weight (`family_font.py`,
  `letters_labels.json`).
  The Z, for the Battle Recorder's German "Ziel", and the ñ and ö, for the
  Insectron's Spanish and German rows, are traced from two later drawings of
  Gemini's. After them, an h and an l no taller than the
  capitals, the shop's.

Those from `RogueLettersFactory-Regular.ttf` on are under the GUST Font
License, `GUST-FONT-LICENSE.txt`, renamed as it asks; the originals are in
`../tex-gyre`.
