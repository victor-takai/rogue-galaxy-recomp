# Options

<p align="center"><img src="images/menu-game.jpg" width="70%" alt="The F1 menu's Game page"></p>

**F1** opens the top bar, along the top of the window: Rogue Galaxy
(About, Shortcuts, Quit), Game (pause, fast-forward, mute, screenshots),
Settings, View (fullscreen, the frame-rate counter, the File log of the
files the game opens: [GAME-FILES.md](GAME-FILES.md)) and
Help. The Guide button, or Back + Start, opens the
Settings window at once; L1 and R1 turn its pages.

With only a controller (the menu names its buttons as the controller does:
A and ✕ are the same button, B and ○, X and ▢, Y and △):

- In the page list, A or Right goes into the page; moving along the list
  shows each page.
- B comes back one level at a time: out of a slider, a list or the top
  bar, then from the page to the page list, and from the page list to the
  game.
- Y reaches the top bar. L1 and R1 turn the pages, the left stick moves
  like the D-pad and the right stick scrolls.
- A strip along the bottom of the window names the buttons for where the
  cursor is.
- "Quit game", at the end of the page list, asks first, as does Quit in
  the top bar.
- On Controls, X clears a binding. While one is being set, a tap of B binds
  B and holding it cancels.

Settings has seven pages, written here as F1 > Settings > Game and so on:

- **Display**: window or fullscreen, vertical sync, internal resolution
  (2x by default), aspect ratio, scaling filter (Sharp by default; **FSR
  1**, AMD's upscaler, acts only when the picture is enlarged on both sides,
  and has its own sharpness, 70% by default), **Borders**, what fills
  the sides of a 4:3 picture (black, the picture blurred, or your own image
  from the `borders` folder), integer scaling, and **Sharper picture**,
  which drops the PS2's line blending (it only blurs on a monitor).
- **Sound**: volume and muting.
- **Controls**: controller and keyboard remapping (a key, a mouse button
  or the wheel), dead zones, and **Walk (hold)**, which makes the keys,
  which always push the stick all the way, walk instead of run. In the
  game's menus, talks and scenes the right click and Esc are Circle (back)
  and the wheel the D-pad's up and down, whatever they are bound to.
- **Game**: the game options below.
- **Language**: the text's language and the undub, [below](#language).
- **Textures**: a switch for each texture pack found
  ([TEXTURE_PACKS.md](TEXTURE_PACKS.md)).
- **Interface**: the menu's size, notifications, hiding the idle mouse
  cursor, whether Back + Start opens the menu (not on a Steam Deck), pause
  and fast-forward, the frame-rate counter.

An option that does nothing as things stand stays on its page, greyed
out, with a line under it saying what would make it work: Mouse
sensitivity and Invert mouse up and down until Mouse camera is on,
Widescreen while the picture is shown at 4:3, the undub and the Director's
Cut options until `Install-Undub.bat` has read your Japanese disc, Text
until `Install-European.bat` has run (and a language it did not make),
Borders while the picture fills the window, FSR sharpness while FSR 1
cannot act, Master volume and Mute in the background while Mute is on, the
frame rate's Position while it is off, and a texture pack of 2D art alone
at 1x.

| Key | |
|---|---|
| F2 | Pause |
| F3 | Frame-rate counter |
| F4 | Fast-forward |
| F6 | Free camera |
| F8 | Typeface letters |
| F11 or Alt+Enter | Fullscreen |
| F12 | Take screenshot |
| Shift+F12 | Screenshot with the menu |

A binding of F6 or F8 made in Controls before they became keys here
stays, and the key does nothing else until that binding is cleared. F7,
F9 and F10 cannot be bound in Controls: they are kept for diagnostics
([DEVELOPMENT.md](DEVELOPMENT.md)).

## Game options

F1 > Settings > Game, in these sections:

**Camera and view**

| Option | |
|---|---|
| 60 frames per second | On by default; off, the game's own 30. The movies and the loading screen stay at 30. From the next start. |
| Widescreen | Off by default. A wider view, from 4:3 to 32:9; with Display > Aspect ratio on Auto (the default) it fills the window. With the picture shown at 4:3 (Aspect ratio on 4:3 or Native, or a window no wider than 4:3) it does nothing, and the menu greys it out. |
| Menus | What Widescreen does with the game's menus, messages and battle panels. Widescreen (the default): in their own shape, a menu's frame and bars and a battle's panels at the picture's edges, the rest in the middle; the title, load and story screens fill the picture too. 4:3: those screens and a menu that covers the screen are shown at 4:3, with Display > Borders beside them; what is drawn over the game, the insect cage and the Insectron are as with Widescreen. Without Widescreen, or with the picture shown at 4:3, it does nothing, and the menu greys it out. |
| Minimap size | 0.5x to 1.0x the game's, toward its corner. |
| Compass size | 0.5x to 1.0x the game's, toward its corner. |
| Field of view | 40 to 90 degrees (the game's is 52). |
| Camera distance | 0.7x to 1.6x the game's. |
| Camera sensitivity X | 0.5x to 3.0x the game's: how fast the stick turns the camera left and right, exploring, in battle and in the first-person view. With 60 frames per second off, the battle's cameras other than the free one stop at 2.0x. The mouse has its own, below. |
| Camera sensitivity Y | 0.5x to 3.0x the game's: how fast the stick moves the camera up and down, exploring, with the battle's free camera and in the first-person view. The other battle cameras do not turn up and down by the stick at a speed: they stay as the game has them. |
| Mouse camera | On by default. The mouse turns and tilts the camera, exploring, in battle and in the first-person view: to the right looks right and up looks up, whatever the game's camera options. The tilt stays where the mouse leaves it; locked on a target in battle, the camera only turns, as with the stick. Once you press a key of the game's or click, the mouse stays in the window with the cursor hidden; F1, the pause (F2), Alt+Tab or five seconds on the controller alone let it go. Playing on a controller only, the cursor is never taken. |
| Mouse sensitivity | 0.25x to 4.0x; at 1.0x an inch at 1,600 dpi turns about 100 degrees. |
| Invert mouse up and down | Off by default. Moving the mouse up looks down. |
| Menu pointer size | 0.5x to 1.5x, 0.7x by default: the size of the mouse's pointer in the game's menus. |
| Draw distance | 1.0x to 4.0x the game's, from the next map loaded. |
| Free camera (F6) | The party stands still and the controller moves the camera. Start or F6 to leave. |

**Convenience**

| Option | |
|---|---|
| Button icons | The buttons in the game's text follow what you play with: an Xbox controller's A, B, X, Y, LB, RB, LT and RT (on a Steam Deck, L1, R1, L2 and R2), or on the keyboard and mouse the keys (a letter or digit, TAB, ESC and the like, the space bar) and mouse buttons, as bound in Controls. On by default. Above 1x every button icon, the PlayStation's too, is drawn sharp in the console's design instead of enlarged as blocks, and so are the buttons in the menus' own pictures (the battle's suggestions and Burning Strike, the pause screens, the help lines), which there follow what you play with too; the keys and the mouse are Kenney's Input Prompts in the plates' colours. |
| Typeface letters (F8) | Above 1x, the game's Latin letters drawn sharp from free typefaces made to look like them (the dialogue's, menus', names' and title screen's from Rogue Letters, Rogue Letters Menu, Rogue Letters Names and Rogue Letters Title, drawn for this project after the console's letters; the digits from Rogue Letters Digits, drawn after the console's; the members' names in the menus from Rogue Letters Party and Rogue Letters Hooded, drawn after the console's; words of the menus' pictures from TeX Gyre Heros and fonts made from it and from TeX Gyre Termes), in their own places and widths, instead of enlarged as blocks: the dialogue's, the menus' and the names', and the menus' grey letters with a dark edge, their numbers and the words of their pictures (Items, Save, the battle's results); and the battle's team command panels (the tactic's picture at the top of the screen), drawn from shapes measured on the console's. With the text in French, German, Spanish or Italian too, accents included, except the words of the menus' pictures. Off by default; F8 turns them on or off. |
| Sharp menu frames | Above 1x, the plain shapes of the game's menus are drawn sharp instead of enlarged as blocks: the main menu's ring and list, the frames, panels, boxes, tabs, bars and arrows of its screens, the Factory's, the shop's, the Revelation Flow's board, the battle's panels, gauges and suggestions, the battle's end with its money bag, the menus' round icons, the Load and Save screens' clock and transporter, and the Insectron's frames, bands, bars, discs and signs. The backgrounds, the items and the faces stay as the game draws them, and a texture pack's picture of a piece goes before its drawing. Off by default. |
| Skip the opening | Straight to the title screen. |
| Quick loading recap | The story so far appears whole, and you can go on as soon as it has loaded. |
| Instant text | Dialogue a page at a time instead of letter by letter. |
| Chests on the map | Unopened chests show on the map in the parts explored. |
| Fast transporters | Transporter warps play up to twice as fast. |
| Check for new versions | At each start, asks GitHub for this project's releases and says when a newer one is out (Rogue Galaxy > About links to it). On by default. |
| Full bag to storage | An item found when the bag has no room for it goes to the transporter's item storage, instead of the overflow you have to sort out (or losing it when that is full too). Shops and the Factory still need room in the bag. |
| Item limit 99 | Every item that stacks can be carried up to 99 in the bag; the game holds some (healing items, boosts) to 20, 30 or 50. |
| Seventh bag page | The bag holds 280 items instead of 240; the transporter's storage keeps its 320. A save made with it loads without it too, the seventh page's items kept out of sight until it is back on. From the next start. |
| Quick combine | A weapon's commands in the item menu get one more, Combine: Toady opens with that weapon already given to it, and asks for the second. Shown with Toady in the bag; what it refuses, and when, stays the game's. |

**Battles and rewards**

The numbers are against the game's own, 1.0x, and move by 0.25x (Weapon
growth by 1.0x).

| Option | |
|---|---|
| Encounter rate | 0.0x (no random battles) to 5.0x. |
| Challenge chance | 0.0x (no Challenges) to 10.0x: how often a random battle comes with a Challenge. Each area has a chance of its own, from 0 to 100%; as in the game, none come before the story has shown them, nor while the party's level is above the area's (unless Challenges at any level is on). |
| Challenges at any level | Off by default. Random battles keep coming with Challenges once the party's level is above the area's, where the game stops them. |
| Experience from battles | 0.0x to 5.0x. |
| Money from battles | 0.0x to 5.0x. |
| Item drops | 0.0x to 10.0x. |
| Weapon growth | 1.0x to 10.0x: each battle fills a weapon's gauge (15 to full), then its attributes, by 1 point, or more. |
| Shop prices | 0.25x to 5.0x, never more than 32,767 an item. |
| Action gauge speed | 0.25x to 5.0x. |
| Insects never escape | Off by default. Every insect that comes to a trap is caught, where in the game one can get away and leave the trap empty. For traps set while it is on. |
| Director's Cut balance | Off by default. Turns on the battle balance of the Japanese Director's Cut (SCPS-17013); what it changes: [DIRECTORS-CUT.md](DIRECTORS-CUT.md#balance). Needs your Japanese disc: run `Install-Undub.bat` (it serves all three Director's Cut options). Takes effect at the next start. |
| Director's Cut enemy behavior | Off by default. Turns on the enemies' attacks and AI of the same release ([DIRECTORS-CUT.md](DIRECTORS-CUT.md#enemy-behavior)), with or without the balance. Needs the same disc. Takes effect at the next start. |
| Director's Cut party AI | Off by default. Turns on the allies' AI of the same release ([DIRECTORS-CUT.md](DIRECTORS-CUT.md#party-ai)). Needs the same disc. Takes effect at the next start. |

**Rendering**

| Option | |
|---|---|
| Native renderer | On by default. Draws the game with the PC's renderer instead of imitating the PS2's graphics chip, which is faster in heavy scenes. The picture is nearly the same: thin edges fall a little differently. With it on, Sharper picture is always on. A graphics card that cannot run it gets the imitated chip, and the menu says so. Takes effect at the next start. |

**Developers**

| Option | |
|---|---|
| Developer tools | What the developers left in the game. In the main menu: R3 shows every item (R1 + R3 as a list, Cross gives one). On the help pages and the info list, R1 + Select unlocks every entry; in the bestiary, Select fills it. R2 + Triangle on the Revelation Flow gives the items a cell needs. Triangle + R1 + R2, paused in a scene, skips it (this can break the story's order). |

<p align="center">
  <img src="images/salgin-above.jpg" width="49%" alt="Salgin from above">
  <img src="images/dev-items.jpg" width="49%" alt="Developer tools: the list of every item">
</p>

## Language

F1 > Settings > Language.

| Option | |
|---|---|
| Text | English (the game's), Français, Deutsch, Español or Italiano: the menus, scenes and battles in that language of the European release, from your own European disc (SCES-54552). Needs that disc's texts in `disc/EU`: double-click `Install-European.bat` (after `Install.bat`) and pick your European disc image, or drop it onto the file; on Linux, `python3 setup.py extract-european --iso "<your European disc>"` in the game's folder (on a Steam Deck, in the build container, as the [install guide](INSTALL.md#install-linux-and-steam-deck) says; not tried on Linux yet). A few lines the European disc has no words for stay English. Takes effect at the next start. |
| Undub (Japanese voices) | The voices in scenes and the movies come from your own Japanese Director's Cut (SCPS-17013) instead of the English ones; the text stays as it is. Needs that disc's files in `disc/JA`: double-click `Install-Undub.bat` (after `Install.bat`) and pick your Japanese disc image, or drop it onto the file; on Linux, `python3 setup.py extract-japanese --iso "<your Japanese disc>"` in the game's folder (on a Steam Deck, in the build container, as the [install guide](INSTALL.md#install-linux-and-steam-deck) says; not tried on Linux yet). A few lines (63) have no Japanese voice and play silent. Takes effect at the next start. |

## In the game's own menu

Most of the same options are on the game's Settings screen (System >
Settings in the main menu): L1 and R1 turn the page, and a number's - and
+ buttons lower and raise it. With the text in French, German, Spanish or
Italian, the options are named in that language there too. Widescreen,
Menus, Button icons, Typeface letters, Sharp menu frames, the mouse camera's three options, Menu pointer size, Check for new
versions, Quick combine, Challenge chance, the three Director's Cut options, Native renderer, the text's
language, the undub, the texture packs and Display > Borders are in F1
alone.

<p align="center">
  <img src="images/settings-switches.jpg" width="49%" alt="The game's Settings screen: the switches">
  <img src="images/settings-numbers.jpg" width="49%" alt="The game's Settings screen: the numbers">
</p>

## Good to know

- The window opens as you left it. Settings are saved in
  `%APPDATA%\RogueGalaxy\Recompiled\settings.ini` (on Linux
  `~/.local/share/RogueGalaxy/Recompiled/settings.ini`), screenshots in the
  `screenshots` folder beside it (F1 > Game > Open screenshots folder).
- On a 144 Hz monitor 60 fps judders a little; 120 Hz or variable refresh
  looks smoother.
- Most game options also have an environment variable, for testing:
  [DEVELOPMENT.md](DEVELOPMENT.md).
