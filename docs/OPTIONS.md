# Options

<p align="center"><img src="images/menu-game.jpg" width="80%" alt="The F1 menu"></p>

**F1**, the Guide button or Back + Start opens the menu over the game, which
pauses meanwhile. Nine pages along the top hold the options, and the panel
beside them says what the selected option does and its default. In a narrow
window the panel goes under the options.

| | Controller | Keyboard and mouse |
|---|---|---|
| Turn the page | L1 and R1 | Q and E, or click it |
| Move along the options | D-pad or left stick | The arrows, or point |
| Change the option | Left and right | Left and right, or drag its bar |
| Turn it on or off, or list its values | A (✕) | Enter, or click |
| Back to its default | Y (△) | R, or the right click |
| Back to the game | B (○) | Esc or F1 |
| The list of every shortcut | Press the left stick | H |

The menu names the buttons as the controller does, and the bottom of the
window says which ones work on the selected option. The last line of each page,
Restore this page, puts all of its options back to their defaults; it asks
first.

An option that does nothing as things stand stays on its page, greyed out,
and the panel says what would make it work: Mouse sensitivity until Mouse
camera is on, Widescreen while the picture is shown at 4:3, the undub and
the Director's Cut options until `Install-Undub.bat` has read your Japanese
disc, Text language until `Install-European.bat` has run (and a language it
did not make), Borders while the picture fills the window, a texture pack of
2D art alone at 1x. One that waits for the next start says so in its row.

Keys that work without the menu:

| Key | |
|---|---|
| F2 | Pause |
| F3 | Frame-rate counter |
| F4 | Fast-forward (the key can be changed in Controls) |
| F6 | Free camera |
| F11 or Alt+Enter | Fullscreen |
| F12 | Take screenshot |
| Shift+F12 | Screenshot with the menu |

A binding of F6 made in Controls before it became a key here
stays, and the key does nothing else until that binding is cleared. F7,
F9 and F10 cannot be bound in Controls: they are kept for diagnostics
([DEVELOPMENT.md](DEVELOPMENT.md)).

## Display

| Option | |
|---|---|
| Window mode | Windowed or fullscreen. |
| Vertical sync | Fast by default, where the system offers it: no tearing, with less delay than On. Off shows each frame at once and can tear. |
| 60 frames per second | On by default; off, the game's own 30. The movies stay at 30. From the next start. |
| Show the frame rate (F3) | Off by default. Frames the game draws each second, in the corner Frame rate corner picks. |
| Widescreen | Off by default. A wider view, from 4:3 to 32:9; with Aspect ratio on Auto (the default) it fills the window. With the picture shown at 4:3 (Aspect ratio on 4:3 or Native, or a window no wider than 4:3) it does nothing, and the menu greys it out. |
| Aspect ratio | Auto (the default) follows Widescreen: the window's shape with it on, 4:3 without. Or 4:3, 16:9, Native (square pixels) and Stretch. |
| Scaling filter | Sharp by default; Smooth; Nearest; or FSR 1, AMD's upscaler, which acts only when the picture is enlarged on both sides. FSR sharpness is its own, 70% by default. |
| Integer scaling | Off by default. Whole multiples of the picture's height, with borders. |
| Borders | What fills the sides of a 4:3 picture: black (the default), the picture blurred, or your own image from the `borders` folder. |

## Graphics

| Option | |
|---|---|
| Internal resolution | 1x (the PS2's) to 8x, 2x by default. |
| Native renderer | On by default. Draws the game with the PC's renderer instead of imitating the PS2's graphics chip, which is faster in heavy scenes. The picture is nearly the same: thin edges fall a little differently. With it on, the picture never has the PS2 blur. A graphics card that cannot run it gets the imitated chip, and the menu says so. Takes effect at the next start. |
| Draw distance | 1.0x to 4.0x the game's, from the next map loaded. |
| PS2 blur | On by default. The PS2's line blending, which steadied the picture on a television and only blurs it on a monitor. Always off with Native renderer. |
| HD interface | On by default. One switch over the three below (Text, Menus and Pictures), which keep what you chose while it is off. Above 1x they make the game's 2D sharp; off, it is the PS2's, enlarged. |
| HD interface: Text | Above 1x, the game's Latin letters drawn sharp from free typefaces made to look like them (the dialogue's, menus' and names' from Rogue Letters, Rogue Letters Menu and Rogue Letters Names, drawn for this project after the console's letters; the digits from Rogue Letters Digits, drawn after the console's; the members' names in the menus from Rogue Letters Party and Rogue Letters Hooded, drawn after the console's; words of the menus' pictures from TeX Gyre Heros and fonts made from it and from TeX Gyre Termes), in their own places and widths, instead of enlarged as blocks: the dialogue's, the menus' and the names', and the menus' grey letters with a dark edge, their numbers and the words of their pictures (Items, Save, the battle's results); the place names shown on entering an area; and the battle's team command panels (the tactic's picture at the top of the screen), drawn from shapes measured on the console's; and the pages of text printed on the scenes (chapter 9's opening, chapter 10's letter, the epilogue, THE END and Congratulations!!) and the signs in the scenes' art (chapter 4's EMERGENCY, the fan club's cards, chapter 5's newscast, chapter 15's SYSTEM DELETED). With the text in French, German, Spanish or Italian too, accents included. On by default. |
| HD interface: Menus | Above 1x, the plain shapes of the game's menus are drawn sharp instead of enlarged as blocks: the main menu's ring and list, the frames, panels, boxes, tabs, bars and arrows of its screens, the Factory's, the shop's, the Revelation Flow's board, the battle's panels, gauges and suggestions, the battle's end with its money bag, the menus' round icons, the Load and Save screens' clock and transporter, and the Insectron's frames, bands, bars, discs, signs and icons. A texture pack's picture of a piece goes before its drawing. On by default. |
| HD interface: Pictures | On by default. Above 1x, the help and factory cards (in English), the characters' faces, the insects, the item and menu icons and the main menu's background are drawn from new pictures, which the install downloads ([TEXTURE_PACKS.md](TEXTURE_PACKS.md#the-hd-pictures)); without them the option is not there. |
| Texture packs | A switch for each pack found, and their folder to put more in ([TEXTURE_PACKS.md](TEXTURE_PACKS.md)). |

## Camera

| Option | |
|---|---|
| Field of view | 40 to 90 degrees (the game's is 52). |
| Camera distance | 0.7x to 1.6x the game's. |
| Free camera (F6) | The party stands still and the controller moves the camera. Start or F6 to leave. |
| Camera sensitivity X | 0.5x to 3.0x the game's: how fast the stick turns the camera left and right, exploring, in battle and in the first-person view. With 60 frames per second off, the battle's cameras other than the free one stop at 2.0x. The mouse has its own, below. |
| Camera sensitivity Y | 0.5x to 3.0x the game's: how fast the stick moves the camera up and down, exploring, with the battle's free camera and in the first-person view. The other battle cameras do not turn up and down by the stick at a speed: they stay as the game has them. |
| Invert camera left and right, up and down | Off by default. For the right stick and the keys bound to it. |
| Mouse camera | On by default. The mouse turns and tilts the camera, exploring, in battle and in the first-person view: to the right looks right and up looks up, whatever the game's camera options. The tilt stays where the mouse leaves it; locked on a target in battle, the camera only turns, as with the stick. Once you press a key of the game's or click, the mouse stays in the window with the cursor hidden; F1, the pause (F2), Alt+Tab or five seconds on the controller alone let it go. Playing on a controller only, the cursor is never taken. |
| Mouse sensitivity | 0.25x to 4.0x; at 1.0x an inch at 1,600 dpi turns about 100 degrees. |
| Invert mouse up and down | Off by default. Moving the mouse up looks down. |

## HUD

| Option | |
|---|---|
| Button icons | The buttons in the game's text follow what you play with: an Xbox controller's A, B, X, Y, LB, RB, LT and RT (on a Steam Deck, L1, R1, L2 and R2), or on the keyboard and mouse the keys (a letter or digit, TAB, ESC and the like, the space bar) and mouse buttons, as bound in Controls. On by default. Above 1x every button icon, the PlayStation's too, is drawn sharp in the console's design instead of enlarged as blocks, and so are the buttons in the menus' own pictures (the battle's suggestions and Burning Strike, the pause screens, the help lines), which there follow what you play with too; the keys and the mouse are Kenney's Input Prompts in the plates' colours. |
| Menu pointer size | 0.5x to 1.5x, 0.7x by default: the size of the mouse's pointer in the game's menus. |
| Menu aspect ratio | What Widescreen does with the game's menus, messages and battle panels. Widescreen (the default): in their own shape, a menu's frame and bars and a battle's panels at the picture's edges, the rest in the middle; the title, load and story screens fill the picture too. 4:3: those screens and a menu that covers the screen are shown at 4:3, with Display > Borders beside them; what is drawn over the game, the insect cage and the Insectron are as with Widescreen. Without Widescreen, or with the picture shown at 4:3, it does nothing, and the menu greys it out. |
| Minimap size | 0.5x to 1.0x the game's, toward its corner. |
| Compass size | 0.5x to 1.0x the game's, toward its corner. |
| Chests on the map | Unopened chests show on the map in the parts explored. |

## Gameplay

| Option | |
|---|---|
| Fast-forward (F4) | Runs the game faster until it is turned off, at Fast-forward speed: 2x (the default), 3x, 4x or unlimited. |
| Skip the opening | Straight to the title screen. |
| Quick loading recap | The story so far appears whole, and you can go on as soon as it has loaded. |
| Instant text | Dialogue a page at a time instead of letter by letter. |
| Fast transporters | Transporter warps play up to twice as fast. |
| Full bag to storage | An item found when the bag has no room for it goes to the transporter's item storage, instead of the overflow you have to sort out (or losing it when that is full too). Shops and the Factory still need room in the bag. |
| Item limit 99 | Every item that stacks can be carried up to 99 in the bag; the game holds some (healing items, boosts) to 20, 30 or 50. |
| Seventh bag page | The bag holds 280 items instead of 240; the transporter's storage keeps its 320. A save made with it loads without it too, the seventh page's items kept out of sight until it is back on. From the next start. |
| Quick combine | A weapon's commands in the item menu get one more, Combine: Toady opens with that weapon already given to it, and asks for the second. Shown with Toady in the bag; what it refuses, and when, stays the game's. |

## Balance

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
| Action gauge speed | 0.25x to 5.0x. |
| Shop prices | 0.25x to 5.0x, never more than 32,767 an item. |
| Insects never escape | Off by default. Every insect that comes to a trap is caught, where in the game one can get away and leave the trap empty. For traps set while it is on. |
| Director's Cut balance | Off by default. Turns on the battle balance of the Japanese Director's Cut (SCPS-17013); what it changes: [DIRECTORS-CUT.md](DIRECTORS-CUT.md#balance). Needs your Japanese disc: run `Install-Undub.bat` (it serves all three Director's Cut options). Takes effect at the next start. |
| Director's Cut enemy behavior | Off by default. Turns on the enemies' attacks and AI of the same release ([DIRECTORS-CUT.md](DIRECTORS-CUT.md#enemy-behavior)), with or without the balance. Needs the same disc. Takes effect at the next start. |
| Director's Cut party AI | Off by default. Turns on the allies' AI of the same release ([DIRECTORS-CUT.md](DIRECTORS-CUT.md#party-ai)). Needs the same disc. Takes effect at the next start. |

## Controls

The controller and the keyboard, on or off; the sticks' dead zone and the
triggers' threshold; and the buttons: choose one to
press another for it (a key, a mouse button or the wheel, for the keyboard),
X (or Del) clears it and Y (or R) puts its default back. While one is being
set, a tap of B binds B and holding it cancels. The panel beside them draws
your controller (the last used of several), an Xbox, PlayStation 4 or
PlayStation 5 one, lit by what you
press and marking the buttons the selected line is bound to; for the
keyboard, or with no controller, the PlayStation 2's, lit by what the game
would read. **Walk (hold)** makes the
keys, which always push the stick all the way, walk instead of run. **Fast-forward** is F4, or the
key or button you give it. In the
game's menus, talks and scenes the right click is Circle (back) and
the wheel the D-pad's up and down, whatever they are bound to. Esc is Start:
it pauses the game and its scenes, and goes back in the menus and talks.

## Sound & language

| Option | |
|---|---|
| Master volume | 100% by default. |
| Mute | Off by default. |
| Mute in the background | Off by default. No sound while another window has the focus. |
| Text language | English (the game's), Français, Deutsch, Español or Italiano: the menus, scenes and battles in that language of the European release, from your own European disc (SCES-54552). Needs that disc's texts in `disc/EU`: double-click `Install-European.bat` (after `Install.bat`) and pick your European disc image, or drop it onto the file; on Linux, `python3 setup.py extract-european --iso "<your European disc>"` in the game's folder (on a Steam Deck, in the build container, as the [install guide](INSTALL.md#install-linux-and-steam-deck) says; not tried on Linux yet). A few lines the European disc has no words for stay English. Takes effect at the next start. |
| Japanese voices | The voices in scenes and the movies come from your own Japanese Director's Cut (SCPS-17013) instead of the English ones; the text stays as it is. Needs that disc's files in `disc/JA`: double-click `Install-Undub.bat` (after `Install.bat`) and pick your Japanese disc image, or drop it onto the file; on Linux, `python3 setup.py extract-japanese --iso "<your Japanese disc>"` in the game's folder (on a Steam Deck, in the build container, as the [install guide](INSTALL.md#install-linux-and-steam-deck) says; not tried on Linux yet). A few lines (63) have no Japanese voice and play silent. Takes effect at the next start. |

## System

| Option | |
|---|---|
| Pause (F2) | Also while the menu is open (on by default) and in the background (off by default). |
| Quit the game | Asks first. |
| Menu size | 75% to 200%: this menu and its messages. |
| Notifications | The messages in the corner. On by default. |
| Hide the idle mouse cursor | On by default. |
| Back + Start opens the menu | On by default; always on a Steam Deck. |
| Screenshots | Take one, with the menu or without, and open their folder. |
| Developer tools | What the developers left in the game. In the main menu: R3 shows every item (R1 + R3 as a list, Cross gives one). On the help pages and the info list, R1 + Select unlocks every entry; in the bestiary, Select fills it. R2 + Triangle on the Revelation Flow gives the items a cell needs. Triangle + R1 + R2, paused in a scene, skips it (this can break the story's order). |
| File log | The files the game opens, as it opens them ([GAME-FILES.md](GAME-FILES.md)). |
| Check for new versions | At each start, asks GitHub for this project's releases and says when a newer one is out (About, below, links to it). On by default. |
| About, Report a problem | The version, and the project's page of issues. |

<p align="center">
  <img src="images/salgin-above.jpg" width="49%" alt="Salgin from above">
  <img src="images/dev-items.jpg" width="49%" alt="Developer tools: the list of every item">
</p>

## In the game's own menu

Most of the same options are on the game's Settings screen (System >
Settings in the main menu): L1 and R1, shown above the panel with the page's
number, turn the page, and a number's - and + buttons lower and raise it. With the text in French, German, Spanish or
Italian, the options are named in that language there too. Widescreen,
Menu aspect ratio, Button icons, HD interface with its three parts, the mouse camera's three options, Menu pointer size, Check for new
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
  `screenshots` folder beside it (F1 > System > Open the screenshots folder).
- On a 144 Hz monitor 60 fps judders a little; 120 Hz or variable refresh
  looks smoother.
- Most game options also have an environment variable, for testing:
  [DEVELOPMENT.md](DEVELOPMENT.md).
