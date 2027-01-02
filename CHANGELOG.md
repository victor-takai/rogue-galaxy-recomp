# Changelog

## Unreleased

- The open game shows its icon on the window and the taskbar.
- The game comes with HD pictures, on by default from a resolution of 2x: the
  help and factory cards (in English), the characters' faces, the insects, the
  item and menu icons and the main menu's background. The install downloads
  them (about 330 MB).
- The wood of the menus' frames and the blue of their panels have a fine grain
  instead of the PS2's pixels.
- The left border of the main menu, the save point, the shop and the Factory is
  even: its points line up, its lines keep one tone and its plates are sharp.
- HD interface in F1 > Graphics turns its three parts, Text, Menus and
  Pictures, on or off together.
- The messages in the corner (a screenshot saved, a controller connected) are
  smaller and shorter, and no longer cover the F1 menu's explanations.
- The F1 menu has a new look: it fills the window, with nine pages along the
  top and the options grouped by subject. A panel beside them says what the
  selected option does. Left and right change an option, and Y, R or the
  right click puts it back to its default; Restore this page does it for the
  whole page. Controls draws your controller (Xbox, PlayStation 4 or 5; the
  PlayStation 2's for the keyboard) and lights the buttons you press.
- F1 > System > File log lists the files the game opens as it runs, and
  where each came from, for people who change the game's files
  ([#9](https://github.com/victor-takai/rogue-galaxy-recomp/issues/9)).
- The Revelation Flow scrolls smoothly: the board and the cursor move and stop
  together, where the board jolted at each cell and pulled the cursor back.
- What makes the picture better is together in F1 > Graphics. Sharper picture
  is now PS2 blur, the other way round: off, the picture is the sharper one.
- Undub in the F1 menu is now Japanese voices.
- On the keyboard, Esc is now Start (it pauses, and still goes back in the
  menus), and Tab alone opens the game's menu. Enter is free. Keys you changed
  yourself stay.
- Fast-forward can be put on another key, or on a button of the controller, in
  F1 > Controls.
- The F1 menu no longer has Renderer statistics, and F8 no longer turns
  the sharp letters on and off.
- The frame rate shows as the number alone, without its box and graph.
- With Widescreen, the game's menus are no longer stretched: they are fitted
  to the wide screen, the title, load and story screens too, or shown in 4:3
  with Display > Borders beside them (Menu aspect ratio in F1 > HUD).
- The game's own Settings screen shows L1 and R1 with the page's number, so you
  can tell it has more pages.
- With the keyboard and mouse, the game's menus have a pointer that moves
  freely: point to select, click to choose, in the Insectron's battles and
  the insect cages too. Its size is Menu pointer size in F1 > HUD.
- Native renderer in F1 > Graphics, on by default: the game drawn with
  the PC's renderer instead of imitating the PS2's graphics chip, faster in
  heavy scenes
  ([#10](https://github.com/victor-takai/rogue-galaxy-recomp/issues/10)).
- With "Native renderer" on, Salgin's plaza and some battles now hold 60 frames
  per second, where they dropped to about 50 even on a fast machine.
- With "Native renderer" on, Zerard holds 60 frames per second on the Steam
  Deck: the game's models are translated with 6 to 12% less work per frame
  there, and about 10% less on a PC, with the same picture.
- With "Native renderer" on, the Steam Deck at 3x holds 60 frames per second
  in Zerard and at the boss gate, where it showed about 40 and 47.
- On Windows, the game keeps its frame rate when other programs keep the
  processor busy: it runs ahead of them while its window has the focus.
- A texture pack can replace a whole picture that slides in, such as a help
  card, with one file (`any_CLUT_WxH.png` in
  [docs/TEXTURE_PACKS.md](docs/TEXTURE_PACKS.md)).
- With a keyboard, its keys sit closer to the words around them in the game's
  messages, and the battle's "SKIP:" shows the key alone.
- With a controller, the battle's "SKIP: L3 button" reads "SKIP: L3", in the
  five languages.
- The title's menu and the loading screen move at 60 frames per second.
- The picture in the main menu's circle no longer has a blue tone.
- In Allies and where an item is used, the faces no longer cover the top of
  "EXP".
- The main menu no longer freezes for a moment as it opens, and with Menu
  aspect ratio on Widescreen no dark circle shows at the right edge meanwhile.
- With Menu aspect ratio on Widescreen, the background at the sides no longer
  changes at once as the main menu opens, nor does the view behind it jump when
  Field of view is not the game's own.
- A texture pack can continue the main menu's background past the game's own
  pictures, for wide screens
  ([docs/TEXTURE_PACKS.md](docs/TEXTURE_PACKS.md)).
- "WARNING!!" and the battle's panels no longer disappear from the fades into
  and out of a battle above 1x.
- With the European texts, the small words for a miss and for no damage in
  battle are no longer cut.
- What stands behind a transporter's beam no longer disappears.
- Walls, stairs and floors no longer go missing now and then after a load.
- The glow the game gives to a transporter's painting and to the flash of a
  blow shows again.
- The game's main thread does about 5% less work per frame on the Steam
  Deck, and 6 to 10% less on a PC, with the same picture.
- The game's main thread does about a third less work per frame (29 to 35% on
  the Steam Deck, 19 to 40% on a PC), with the same picture.
- On Windows, the game's main thread does 12 to 16% less work per frame, with
  the same picture.
- The game's main thread does about 4% less work per frame on a PC, with the
  same sound and picture.
- On Windows, the loading screen's story no longer keeps a processor core
  busy while it waits for the X button.
- On Windows with "Native renderer" off, the thread that draws the picture
  no longer spins while it waits for work.
- With "Native renderer" on, the game does 2 to 9% less work per frame on the
  Steam Deck, with the same picture.
- With "Native renderer" on, the game does about 3% less work per frame in the
  field, with the same picture.
- With "Native renderer" on, Zerard takes about 7% less work per frame on the
  Steam Deck and about 3% less on a PC, with the same picture.
- With "Native renderer" on, the graphics card moves the characters: the
  processor does 2 to 7% less work per frame on the Steam Deck and 4 to 6%
  less on a PC, with almost the same picture.
- Above 1x, the button icons in the game's text and in its menus (the
  battle's suggestions and Burning Strike, the pause screens) are drawn
  sharp instead of enlarged as blocks: the PlayStation's and the Xbox's in
  the console's
  design, the keyboard's and mouse's from Kenney's Input Prompts. A Steam
  Deck shows L1, R1, L2 and R2. With a keyboard, the battle's "L3 button"
  and the pause screens' "START button" show their keys.
- The options' descriptions in the F1 menu are shorter and in
  larger letters, and run across the menu's width; the details are in
  docs/OPTIONS.md. Buttons in the game's text is now Button icons.
- Camera sensitivity X and Y in F1 > Camera replace Faster camera
  rotation: how fast the stick turns the camera left and right, and up and
  down, from 0.5x to 3.0x. Who had the switch on starts at 2.0x in both.
- Text, under HD interface in F1 > Graphics, on by default: above 1x, the
  game's letters drawn sharp from free typefaces made to look like them,
  instead of enlarged blocks; the battle's team command panels too. They go over a
  texture pack's letters: turn Text off to see the pack's.
- Menus, under HD interface in F1 > Graphics, on by default: above 1x, the
  menus' frames, boxes, arrows and round icons, the battle's panels and
  command boxes, and the Insectron's frames and icons, are drawn sharp instead
  of enlarged as blocks.
- With "Native renderer" on, the menus, the letters and the help cards no
  longer show the game's own art for a moment before the sharp one: it is
  made ahead. The first time after an install, or after a change of the
  internal scale, a piece may take a moment to appear.
- The Insectron opponent's panel, shown before a ranking fight, is wider in
  German
  ([#3](https://github.com/victor-takai/rogue-galaxy-recomp/issues/3)).
- The place names shown on entering an area, and the Insectron's match
  caption, no longer stop at their first accent or mark in French, German,
  Spanish and Italian; run `Install-European.bat` again (on Linux,
  `python3 setup.py extract-european --iso FILE`)
  ([#3](https://github.com/victor-takai/rogue-galaxy-recomp/issues/3)).
- With the European texts, a scene's dialogue of three lines stays on the black
  band, its lines as close as the European game's.
- With the European texts, the Galaxy Map's names and question fit their black
  boxes, which are as wide as the European game's.
- With the European texts, a shop's Sell screen shows its own word beside
  "Shop" ("(Vendre)") instead of the end of the one for buying
  ([#3](https://github.com/victor-takai/rogue-galaxy-recomp/issues/3)).
- With the European texts, a shop's windows no longer keep English words
  ("On Hand", "Price", "Quantity", "Total Cost"); run `Install-European.bat`
  again (on Linux, `python3 setup.py extract-european --iso FILE`)
  ([#3](https://github.com/victor-takai/rogue-galaxy-recomp/issues/3)).
- With the European texts, the symbols in the game's texts are the right ones:
  the Help list's small dot was a large white ball.
- With "Seventh bag page" on, a shop's Sell screen, and the one where an event
  asks for an item, open the seventh tab, and no "0" is left beside the tabs.
- With Widescreen on, the Burning Strike's "Damage" no longer covers its number.
- With 60 frames per second on, the Factory moves at 60 instead of 30, at the
  same speed.
- The game no longer stops after about 70 minutes on the title screen, or
  after many movies in one session.
- Quick combine in F1 > Gameplay: a weapon's commands in the item menu
  get Combine, which opens Toady with that weapon already chosen.
- A game folder moved to another place after the install updates again,
  instead of stopping and blaming the antivirus
  ([#114](https://github.com/victor-takai/rogue-galaxy-recomp/issues/114)).

## 0.4.1 (pre-release)

0.4.0 with a new `Update.bat`; the game itself is the same. No game data is
included.

**Requires:** Windows 10/11 (64-bit) with about 16 GB free, or Linux or a
Steam Deck with about 20 GB free; and your own image of Rogue Galaxy (USA,
SCUS-97490).

### Install

1. Download **RogueGalaxy-0.4.1.zip** (not "Source code").
2. Extract it outside OneDrive, such as to `C:\`. It holds a `RogueGalaxy`
   folder.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

On Linux and the Steam Deck, run `./install.sh` in the `RogueGalaxy` folder
instead, then play with `./rogue-galaxy.sh`
([README](README.md#install-linux-and-steam-deck)).

### Update from 0.4.0

Run `Update.bat` in your game folder; it takes a few minutes. If your
antivirus removed it, extract the new zip over the folder and run
`Install.bat`, which builds the whole game again. Your saves (`disc\mc0`),
settings, textures, the undub and the European texts stay
([INSTALL.md](docs/INSTALL.md#update)).

### Changed

- `Update.bat` no longer runs a copy of itself from the temp folder; seven
  antivirus engines on VirusTotal flagged the old one
  ([#114](https://github.com/victor-takai/rogue-galaxy-recomp/issues/114)).

### Known issues

- The same as in [0.4.0](CHANGELOG.md#040-pre-release).

## 0.4.0 (pre-release)

Linux and the Steam Deck (experimental), an FSR 1 filter, new battle
options, a faster install, and fixes. No game data is included.

**Requires:** Windows 10/11 (64-bit) with about 16 GB free, or Linux or a
Steam Deck with about 20 GB free; and your own image of Rogue Galaxy (USA,
SCUS-97490).

### Install

1. Download **RogueGalaxy-0.4.0.zip** (not "Source code").
2. Extract it outside OneDrive, such as to `C:\`. It holds a `RogueGalaxy`
   folder.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

On Linux and the Steam Deck, run `./install.sh` in the `RogueGalaxy` folder
instead, then play with `./rogue-galaxy.sh`
([README](README.md#install-linux-and-steam-deck)).

### Update from 0.3.0

Run `Update.bat` in your game folder. It takes about as long as the first
install. Your saves (`disc\mc0`), settings, textures, the undub and the
European texts stay ([INSTALL.md](docs/INSTALL.md#update)). After an update
in a launcher such as QuiverLauncher, run `Install.bat` once.

### New

- Linux and the Steam Deck (experimental): `install.sh` builds the game
  from your disc image and `rogue-galaxy.sh` starts it. In a launcher such
  as QuiverLauncher, Play builds it the first time
  ([#100](https://github.com/victor-takai/rogue-galaxy-recomp/issues/100)).
- An FSR 1 scaling filter (AMD's upscaler) in F1 > Settings > Display,
  with its own sharpness setting. By notavolleyball-dev.
- In F1 > Settings > Game, Battles and rewards: Challenge chance (up to
  10.0x), Challenges at any level (they keep coming when the party's level
  is above the area's) and Insects never escape (every insect that comes
  to a trap is caught)
  ([#84](https://github.com/victor-takai/rogue-galaxy-recomp/issues/84)).

### Changed

- `Install.bat` works in a folder with a long path, spaces or letters of
  any language, instead of offering a copy at `C:\RogueGalaxy`.
- Options are now kept when your Windows user name has accents.
- In a launcher such as QuiverLauncher, Play installs the game the first
  time, in its own window.
- After an update in the launcher, Play offers to build the new version,
  and `Install.bat` removes the files that version no longer has. From
  0.3.0, run `Install.bat` once after that first update.
- `Rogue Galaxy.exe` offers to run `Install.bat` if the game is not built
  yet, so an install that stopped halfway can finish.
- When `Install.bat` starts the game at the end, its window closes when
  the game does.
- F1 > Rogue Galaxy > About shows the new version after `Update.bat`.
- A first install is several minutes faster.
- Frames reach the screen at an even pace.
- In busy spots, such as on the Steam Deck at 2x, the screen shows the
  frames the game makes instead of every other one. By azlekayn.
- The Revelation menu's "Player" and "Party" labels no longer have pink
  dots at their corners; a texture pack's picture of them needs collecting
  again ([TEXTURE_PACKS.md](docs/TEXTURE_PACKS.md)).
- European texts in the Insectron: the battle's Yes and No, levels and a
  few labels are translated, long words no longer overflow the Vs. menus
  or the Vs. battle statistics, and the help list is wider in Spanish and
  French
  ([#3](https://github.com/victor-takai/rogue-galaxy-recomp/issues/3)).
- With 60 frames per second on, the Factory runs at the console's 30 fps
  instead of twice as fast, and fades to and from black, as on a load, no
  longer take half the time.
- With 60 frames per second on, the cursor over a target and the frame that
  closes on a locked enemy no longer move twice as fast.
- The game no longer freezes after a while, as it did on the Steam Deck's
  title screen.
- In Battles and rewards, every option except Weapon growth moves in
  0.25x steps (a value set before moves to the nearest, never to 0.0x),
  Encounter rate, Shop prices and Action gauge speed go up to 5.0x, and
  Shop prices starts at 0.25x
  ([#84](https://github.com/victor-takai/rogue-galaxy-recomp/issues/84)).
- The game no longer freezes in the scene after Mother's first form
  ([#103](https://github.com/victor-takai/rogue-galaxy-recomp/issues/103)).

### Known issues

- Only the USA version is supported; the Japanese and European discs only
  add to it (voices, texts, the Director's Cut's battles).
- Not played from start to finish; most testing covers the early game.
- From chapter 8, testing has seen only the scene after Mother's first
  form, from a player's save.
- The heaviest scenes can dip below 60 fps, more so at high internal
  resolutions and on the Steam Deck.
- A black screen after the boss at the end of Juraika was reported once
  and not seen again
  ([#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17));
  if it happens to you, the log (`build\last-run.log`) helps.
- The European texts are experimental: a few lines stay English, and most
  of the story has not been seen in them.
- The Director's Cut options have been played only in the early game.
- In widescreen, menus and text are stretched.
- Linux and the Steam Deck are experimental; most testing was on the
  Steam Deck.
- An antivirus may block the compiler during the install: restore it and
  run `Install.bat` again.

## 0.3.0 (pre-release)

What the Japanese Director's Cut changed in battles, as options; the
European texts (experimental); the mouse camera and new keyboard and mouse
controls; and fixes. No game data is included.

**Requires:** Windows 10/11 (64-bit), about 16 GB free, and your own image
of Rogue Galaxy (USA, SCUS-97490).

### Install

1. Download **RogueGalaxy-0.3.0.zip** (not "Source code").
2. Extract it to a short path, such as `C:\`: it holds the folder
   `RogueGalaxy`.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

### Update from 0.2.0

Run `Update.bat` in your game folder. This version changes how the game's
code is translated, so the update takes about as long as the first
install. Your saves (`disc\mc0`), settings, textures and the undub stay
([INSTALL.md](docs/INSTALL.md#update); from 0.1.0,
[by hand](docs/INSTALL.md#from-010)).

### New

- Director's Cut balance, enemy behavior and party AI (Game, off by
  default): what the Japanese Director's Cut changed in battles, which the
  US release did not get, read from your own Japanese disc by
  `Install-Undub.bat` ([DIRECTORS-CUT.md](docs/DIRECTORS-CUT.md)). With the
  undub from 0.2.0, the update reads it from the same image; if the image
  has moved, run `Install-Undub.bat` again.
- European texts (experimental): French, German, Spanish or Italian, from
  your own European disc. Run `Install-European.bat`, then pick the
  language in F1 > Settings > Language > Text
  ([#3](https://github.com/victor-takai/rogue-galaxy-recomp/issues/3)).
- Mouse camera (Game, on by default): the mouse turns and tilts the
  camera, exploring, in battle and in the first-person view, with its own
  sensitivity and an option to invert the vertical. Once you press a key
  of the game's or click, the mouse stays in the game's window; F1, the
  pause, Alt+Tab or a few seconds on the controller alone let it go.
- Keyboard and mouse: new default keys made for them (the sword on the
  left click, the guard on E or the right click, jump on Space, the gun on
  F, the menus on Tab or Esc; the table is in the README), mouse buttons and the
  wheel in F1 > Settings > Controls, and Walk (hold), Left Ctrl, since
  keys always push the stick all the way. In the game's menus the right
  click and Esc go back and the wheel moves up and down. The game's text shows
  the keys and mouse buttons instead of the PlayStation's while you play
  with them. If you never changed a key, the new keys replace the old
  ones; if you changed any, all of yours stay.

### Changed

- The options set against the game's own (encounter rate, experience,
  money, item drops, weapon growth, shop prices, action gauge, camera and
  draw distance, minimap and compass size) show as multipliers, 1.0x for
  the game's, instead of percentages. What you set stays as it was.
- On the game's Settings screen, the numbers' buttons read - and +
  instead of Low and High.
- Fast Revelation Flow is gone: the Revelation Flow plays at the
  console's pace again.
- An option that does nothing as things stand is greyed out in the F1
  menu, with a line under it saying what would make it work: Mouse
  sensitivity and Invert mouse up and down without Mouse camera, Widescreen
  while the picture is shown at 4:3, Borders while the picture fills the
  window, the Director's Cut options and the undub before
  `Install-Undub.bat`, Text before `Install-European.bat` (and a language
  it did not install), the volume
  while muted, the frame-rate counter's position while it is off, and a
  texture pack of 2D art alone at 1x. Widescreen and Borders are no longer
  on the game's own Settings screen, which has no room for that line.
- The frame-rate counter (F3) and the fast-forward badge stay in the
  window's corners with the picture at 4:3 too, as the notifications do;
  they sat in the picture's corners, inside the bars.
- The F1 menu's icons sit level with their text: in the notifications,
  the windows' titles and the pause banner they sat a few pixels high. The
  controller, the gear, the keyboard, the undo arrow and the check are
  drawn anew, the controller and the gear as they look.
- Some of the F1 menu's names say better what they are: Controller's
  buttons is now Buttons in the game's text, under Convenience; Show the
  loading recap at once is Quick loading recap, as on the game's Settings
  screen; Keyboard shortcuts is Shortcuts, and that window now lists F6.
  Texts that had gone wrong were corrected, among them setting a key,
  which now names the keys kept for shortcuts, the empty Textures page and
  the free camera, which Start also turns off. F7, F9 and F10, which write
  diagnostics to the log, can no longer be bound in Controls.
- Much of the menu text that came out dull grey (the load screen, the
  Settings rows, the item descriptions) is bright, as on the PS2.
- Water, a sword on a character's back and other things no longer show
  through the ground and through bodies after a visit to the Revelation
  screens
  ([#53](https://github.com/victor-takai/rogue-galaxy-recomp/issues/53)).
- Two copies of the game in different folders can be open at the same
  time: `Rogue Galaxy.exe` now refuses only a second start from its own
  folder. Both copies still share the settings in
  `%APPDATA%\RogueGalaxy\Recompiled`: each saves all of its settings
  whenever one of them changes (moving its window too), over the other's.
- Zerard's central plaza, where you land after the boss at the end of
  Juraika, runs faster at high internal resolutions: from about 40 to
  about 51 fps at 4x on the PC it was measured on, with the same picture
  ([#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17)).
- From chapter 8, where the game moves to the disc's second layer, it no
  longer hangs: it could not open the parts of its code it loads from
  there (the field and battles, the Insectron, the Factory, the title
  screen).
- Native renderer (Game > Native renderer, off by default, for
  development) is no longer empty: with it on, most of the work the PS2's
  vector unit did on the models is done on the PC and its graphics card.
  The models are still drawn through the emulation of the PS2's graphics
  chip. By notavolleyball-dev, with fixes by azlekayn.

### Known issues

- Only the USA version is supported: the Japanese and European discs add
  to it (voices, texts, the Director's Cut's battles), never replace it.
- It has not been played from start to finish; most of the testing covers
  the early game.
- From chapter 8 the game no longer hangs (above), but no testing has
  reached chapter 8: the fix has not been seen in play.
- The heaviest scenes can dip below 60 fps, more so at high internal
  resolutions: Zerard's central plaza runs at about 51 fps at 4x (above).
- A black screen after the boss at the end of Juraika was reported once
  ([#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17)) and
  has not been seen again. If it happens to you, the log
  (`build\last-run.log`) helps.
- The European texts are experimental: a few lines stay English, and most
  of the story has not been seen in them.
- The Director's Cut options have been played only in the early game.
- In widescreen, menus and text are stretched.
- The Steam Deck, through Proton, is prepared but untested.
- An antivirus may block the compiler during the install: restore it and
  run `Install.bat` again.

## 0.2.0 (pre-release)

`Update.bat`, the Japanese voices (undub), texture packs, the F1 menu with
only a controller, and new game options. No game data is included.

**Requires:** Windows 10/11 (64-bit), about 16 GB free, and your own image
of Rogue Galaxy (USA, SCUS-97490).

### Install

1. Download **RogueGalaxy-0.2.0.zip** (not "Source code").
2. Extract it to a short folder, such as `C:\RogueGalaxy`.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

### Update from 0.1.0

0.1.0 has no `Update.bat`, so this once by hand: extract the zip where your
game folder is, so that its `RogueGalaxy` folder merges into yours (let
Windows replace the files), then run `Install.bat` again. It does not ask
for the disc image, and your saves (`disc\mc0`) and settings stay. From
0.2.0 on, `Update.bat` does it
([INSTALL.md](docs/INSTALL.md#update)).

### New

- `Update.bat`: brings an installed folder to the newest release and rebuilds
  only what changed, a few minutes in most cases. A rebuild also no longer
  redoes the compiled 3D programs when nothing changed (every rebuild used
  to spend ten minutes on them).
- Undub: the Japanese voices and movies from your own Japanese Director's Cut disc
  (F1 > Settings > Language, from the next start). Run `Install-Undub.bat` first
  and pick the disc image. The text stays English.
- With an Xbox controller, the game's text shows its buttons (A, B, X, Y,
  LB, RB, LT, RT) instead of the PlayStation's (Game > Controller's
  buttons, on by default).
- The game says when a newer version is out, and the menu's About window
  links to it (Game > Check for new versions, on by default).
- A 3D program the game uses later in Salgin is compiled: it ran on the
  slow path every frame, and the walk there was choppy.
- The field's minimap and compass can be made smaller (Game > Minimap
  size, Compass size, 50% to 100%).
- Weapons can grow faster in battle (Game > Weapon growth, up to 1000%).
- The loading screen's "Press X" shows the Xbox controller's A too.
- Texture packs: above 1x, the 2D art (icons, window pieces, menu
  pictures) can be drawn from larger versions in packs under
  `textures\packs` (folders or zips of PNG or DDS files), each with a switch
  in the menu (F1 > Settings > Textures). The game ships none; the format is
  in [docs/TEXTURE_PACKS.md](docs/TEXTURE_PACKS.md), and
  `debug\RogueGalaxy-collect.bat` collects what a pack can replace from your
  own play.
  A pack made for PCSX2 (`TEX0HASH-CLUTHASH-BITS.dds`) works too, at 1x as
  well, and replaces scenery and character textures; the menus, portraits
  and icons stay as the game draws them. Its pictures stay compressed on the
  GPU, a quarter of the memory.
- The free camera no longer lets a button pressed to move it reach a scene
  waiting for one, and gives the controller back at once when turned off.
- Full bag to storage: an item found when the bag is full goes to the
  transporter's item storage instead of the overflow, or of being lost
  (Game > Full bag to storage).
- Item limit 99: every item that stacks can be carried up to 99 in the bag
  (Game > Item limit 99).
- A seventh bag page: 280 items instead of 240 (Game > Seventh bag page,
  from the next start). Saves made with it still load without it.
- The free camera no longer leaves the game stuck at the battle's "escape?"
  question (a hit can push the leader out of the battle's area while the
  camera flies): the question turns it off, and it can be answered.
- Faster at high internal resolutions: blended draws take one pass instead
  of two where the graphics card allows it, and blurs and draws from
  upscaled pictures cost the graphics card less.
- A Native renderer switch (Game > Native renderer, off by default): the
  work on drawing the game with the PC's renderer goes behind it. It
  changes nothing yet.
- The F1 menu works with only a controller: A (✕) goes into a page and B
  (○) comes back, one level at a time and at last to the game; Y (△)
  reaches the menu bar, L1 and R1 turn the pages, the right stick scrolls.
  A strip along the bottom names the buttons for where the cursor is.
  "Quit game", at the end of the page list, asks first. On Controls, X (▢)
  clears a binding, and holding B cancels one being set.
- F1 sometimes paused the game without showing the menu.
- When the sound driver stops (the black screen of
  [#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17)),
  the log says where and why, and no longer fills with the same line.

### Known issues

- Only the USA version is supported.
- It has not been played from start to finish; most of the testing covers
  the early game.
- The heaviest scenes can dip to 50 fps. After the boss at the end of
  Juraika, the frame rate halves at high internal resolutions (about 30 fps
  at 4x).
- A black screen after that boss was reported once
  ([#17](https://github.com/victor-takai/rogue-galaxy-recomp/issues/17)) and
  has not been seen again. If it happens to you, the log
  (`build\last-run.log`) helps.
- In widescreen, menus and text are stretched.
- The Steam Deck, through Proton, is prepared but untested.
- An antivirus may block the compiler during the install: restore it and
  run `Install.bat` again.

## 0.1.0 (pre-release)

First release: the source plus an installer that builds the game on your PC
from your own disc image. No game data is included.

**Requires:** Windows 10/11 (64-bit), about 16 GB free, and your own image
of Rogue Galaxy (USA, SCUS-97490).

### Install

1. Download **RogueGalaxy-0.1.0.zip** (not "Source code").
2. Extract it to a short folder, such as `C:\RogueGalaxy`.
3. Run `Install.bat` and pick your disc image.
4. Wait about 20 minutes on a fast PC (up to an hour on a slower one), then
   play with `Rogue Galaxy.exe`.

### Highlights

- 60 fps, or the original 30
- Widescreen, up to 32:9
- Up to 8x internal resolution
- In-game menu (F1): graphics, sound, controls
- Game options: camera, field of view, draw distance, instant text,
  encounter rate, experience, money, item drops, shop prices and more

### Known issues

- Only the USA version is supported.
- The heaviest scenes can dip to 50 fps.
- In widescreen, menus and text are stretched.
- An antivirus may block the compiler during the install: restore it and
  run `Install.bat` again.
