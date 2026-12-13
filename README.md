# Rogue Galaxy Recompiled

**Rogue Galaxy** (Level-5 / SCE, PlayStation 2) as a native game for Windows
and Linux: a static recompilation of the USA release (SCUS-97490), built on
[PS2Recomp](https://github.com/ran-j/PS2Recomp)
([how it works](docs/HOW-IT-WORKS.md)). You build it from your own disc
image; nothing of the game is distributed.

<p align="center">
  <img src="docs/images/salgin-plaza.jpg" width="49%" alt="Salgin in widescreen">
  <img src="docs/images/battle.jpg" width="49%" alt="A battle in Salgin">
</p>

- 60 fps
- Widescreen
- Up to 8x internal resolution
- In-game menu (F1)
- [New game settings](docs/OPTIONS.md)
- Japanese voices and movies (undub)
- [The Japanese Director's Cut's](docs/DIRECTORS-CUT.md) battle balance,
  enemy behavior and party AI, as options
- Text in French, German, Spanish or Italian (experimental)
- [Texture packs](docs/TEXTURE_PACKS.md), PCSX2's included

## What to expect

This is an early pre-release (0.4.0). The whole game plays, but:

- **It has not been played from start to finish.** Most testing covers the
  early game; from chapter 8, only the scene after Mother's first form has
  been seen, from a player's save.
- **Expect bugs**: graphics glitches, slowdowns, maybe a freeze. Save often,
  in more than one slot, and back up `disc\mc0` now and then.
- **Only the USA disc** (SCUS-97490) works.

Known issues are in the [CHANGELOG](CHANGELOG.md); what is being worked on
is in [docs/STATUS.md](docs/STATUS.md).

**Found a problem?** Open an [issue](../../issues/new/choose): its form asks
what you were doing, the version (F1 > Rogue Galaxy > About) and
`build\last-run.log` (for the install, `install.log` on Windows, the
terminal's output on Linux). The log of the run before is
`build\last-run.prev.log`. Rules for issues and pull requests:
[CONTRIBUTING.md](CONTRIBUTING.md).

## Install (Windows)

You need Windows 10 or 11 (64-bit), about 16 GB free, an internet
connection and your own uncompressed `.iso` of Rogue Galaxy USA
(SCUS-97490).

1. Download `RogueGalaxy-<version>.zip` from the [releases](../../releases)
   page (not "Source code").
2. Extract it to a folder on this PC, outside OneDrive, such as `C:\`.
3. Double-click `Install.bat` and choose your disc image.
4. Wait about 20 minutes on a fast PC, up to an hour on a slower one.
5. Play with `Rogue Galaxy.exe`.

To update later, double-click `Update.bat`.

The full guide, with the undub, the European texts, updating, saves from
PCSX2 and uninstalling, is in [docs/INSTALL.md](docs/INSTALL.md).

## Install (Linux and Steam Deck)

Experimental. You need about 20 GB free, an internet connection, your own
disc image (as above) and, for a plain Linux PC, a GPU with Vulkan and
either the build tools (clang, CMake, Ninja, Python 3.11 or later and the
rest listed in [BUILDING.md](docs/BUILDING.md#linux-and-steam-deck)) or
distrobox, which the installer then builds in. The Steam Deck needs nothing
else: SteamOS has no compiler, so the installer builds in a container
(distrobox) it sets up itself.

1. Download `RogueGalaxy-<version>.zip` from the [releases](../../releases)
   page (not "Source code") and unpack it in a folder of your home
   (`unzip RogueGalaxy-<version>.zip`). You get a `RogueGalaxy` folder.
2. In that folder, run `./install.sh` (or `sh install.sh`). Give it your
   disc image with `--iso FILE`, or it offers the first `.iso` it finds in
   the folder, your home, `Downloads` or `Games`, and otherwise asks for
   one. It takes 10 to 30 minutes.
3. Play with `./rogue-galaxy.sh`, or from the application menu.

To update, unpack a newer release's archive over the folder, replacing its
files (`unzip -o RogueGalaxy-<version>.zip` in the folder that holds
`RogueGalaxy`), then start the game: it builds the new version first and
keeps the disc and the saves. Ark's Extract here does not replace them: it
unpacks into `RogueGalaxy (1)/RogueGalaxy`, and the game says so when it
starts; copy what is in that folder over `RogueGalaxy`.

A clone (`git clone --recurse-submodules`) works too. It updates with
`git pull --recurse-submodules`, then `./install.sh`.

The undub, the Director's Cut options and the European texts have no
script of their own on Linux. In the game's folder, run
`python3 setup.py extract-japanese --iso FILE` for your Japanese disc, or
`python3 setup.py extract-european --iso FILE` for your European disc. On
a Steam Deck, run them in the build container:
`distrobox enter rg-build -- python3 setup.py ...`. The options are then
turned on in F1, as on Windows
([docs/INSTALL.md](docs/INSTALL.md#undub-optional)). These commands have
not been tried on Linux yet.

Started without a terminal (a launcher's Play button, such as
QuiverLauncher's, or a file manager), `install.sh` opens one to build in,
asks for the disc image in a window, then starts the game; once the game is
built, it just starts it.

On a Steam Deck, play in game mode: in desktop mode add
`rogue-galaxy.sh` to Steam as a non-Steam game (Games > Add a Non-Steam
Game), then switch to game mode. Back + Start opens the game's menu (F1).
The log is `build/last-run.log`. More in
[`docs/BUILDING.md`](docs/BUILDING.md#linux-and-steam-deck).

## Controls

A gamepad, or the keyboard and mouse: the sword on the left click, the
guard on E or the right click, jump on Space, the gun on F, the menus on
Tab or Esc. In the game's menus the right click and Esc go back and the
wheel moves up and down. All of it can be changed in F1 > Settings > Controls.

| Pad | Keyboard and mouse |
|---|---|
| Left stick | W A S D (hold Left Ctrl to walk) |
| Right stick | The mouse, or I J K L |
| D-pad | Arrow keys; the wheel is left and right |
| ✕ / ○ / ▢ / △ | Left click / Space / F / Tab or Esc |
| L1 / R1 / L2 / R2 | Q / E or right click / 1 / 2 |
| L3 / R3 | C / V |
| Start / Select | Enter / M |

F11 or Alt+Enter toggles fullscreen. F12 takes a screenshot.

### The F1 menu

**F1** opens the menu's top bar, and its Settings window (the Guide button
or Back + Start opens it at once) has the pages: display, sound, controls,
the game options, Language (the text's language, the undub), Textures and
Interface. Most game options are also on the game's own Settings screen
(System > Settings). Every option and where it is:
[docs/OPTIONS.md](docs/OPTIONS.md).

With a controller: ✕ opens a page, ○ goes back, △ reaches the top bar,
L1 and R1 turn the pages.

<p align="center"><img src="docs/images/menu-game.jpg" width="70%" alt="The F1 menu's Game page"></p>

## More

Every page, by who it is for: [docs/README.md](docs/README.md). The main
ones:

- [docs/INSTALL.md](docs/INSTALL.md): installing, the undub, the European
  texts, updating
- [CHANGELOG.md](CHANGELOG.md): each release, and its known issues
- [docs/OPTIONS.md](docs/OPTIONS.md): every option
- [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md): the project in plain words
- [docs/STATUS.md](docs/STATUS.md): where things stand, and the work log
- [docs/BUILDING.md](docs/BUILDING.md): building by hand
- [docs/HOOKS.md](docs/HOOKS.md): changing the game's behaviour

## Legal

You must own the game. No game data, BIOS or disc-derived files are part of
this repository: `disc/` and disc images are gitignored and must never be
committed.

## Credits

- [PS2Recomp](https://github.com/ran-j/PS2Recomp) by ran-j, and the
  [fork](https://github.com/Sinan-Karakaya/PS2Recomp) by Sinan Karakaya.
- [DQ8-Recompiled](https://github.com/Sinan-Karakaya/DQ8-Recompiled) by Sinan
  Karakaya, the reference for MWo3 overlays on PS2Recomp, and the source of
  the SDL3 GPU GS backend and the in-game menu in `thirdparty/dq8-gfx`.
- [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut (MIT), which
  the menu is drawn with, and its Roboto Medium font (Apache 2.0).
- [AMD FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR)
  (MIT), whose EASU and RCAS passes the FSR 1 scaling filter ports
  (`present_fsr.frag` in `thirdparty/dq8-gfx`).
- [Lucide](https://lucide.dev) (ISC; its check from Feather, MIT), whose
  gamepad-2, keyboard, rotate-ccw and check icons the menu's controller,
  keyboard, undo and check follow (`thirdparty/dq8-gfx/LICENSE-lucide.txt`).
- [Andika](https://software.sil.org/andika/) by SIL International (SIL Open
  Font License 1.1): the dialogue's, the menus', the names' and the title
  screen's own typefaces, Rogue Letters, Rogue Letters Menu, Rogue Letters
  Names and Rogue Letters Title, which the Typeface letters option draws
  the game's letters from, are made from it, under the same licence
  (`thirdparty/fonts/rogue-letters`; `thirdparty/fonts/andika` is what the
  tools build them from, and is not inside the executable).
- [Archivo Black](https://github.com/Omnibus-Type/ArchivoBlack) by
  Omnibus-Type (SIL Open Font License 1.1): the members' names in the
  menus, Rogue Letters Party, are made from it
  (`thirdparty/fonts/archivo-black`, `thirdparty/fonts/rogue-letters`).
- [TeX Gyre Heros and Termes](https://www.gust.org.pl/projects/e-foundry/tex-gyre)
  by B. Jackowski and J. M. Nowacki (GUST Font License), a free Helvetica
  and a free Times: words of the menus' pictures are drawn from Heros, and
  Rogue Letters Column, Factory, Labels, Level, Press, Recorder and Story are made from
  their letters
  (`thirdparty/fonts/tex-gyre`, `thirdparty/fonts/rogue-letters`).
- [Input Prompts](https://kenney.nl/assets/input-prompts) by Kenney
  (Creative Commons Zero): the keyboard's and mouse's button icons are
  drawn from its keyboard and mouse font (`thirdparty/fonts/kenney-input`).
- [Michroma](https://github.com/googlefonts/Michroma-font) by the Michroma
  Project Authors (SIL Open Font License 1.1): the menus' and the battle's
  digits, Rogue Letters Digits, are made from it
  (`thirdparty/fonts/michroma`, `thirdparty/fonts/rogue-letters`).
- [RGDecomp](https://github.com/Dorgengoa/RGDecomp) (CC0), the function maps
  and names for this build (`config/SCUS_974.90/functions_*.csv` derive from
  it).
- [Redump](http://redump.org/disc/6567/) and [PCSX2](https://github.com/PCSX2/pcsx2)
  (GameDB, patches) for disc and hardware notes.

## License

GPL-3.0, the same as PS2Recomp, which the built executable links. See
[`LICENSE`](LICENSE).
