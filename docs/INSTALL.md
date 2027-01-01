# Installing and updating

Everything about getting the game on a PC or a Steam Deck and keeping it
up to date. The short version is on the [README](../README.md#install-windows).

- [Install (Windows)](#install-windows)
- [Install (Linux and Steam Deck)](#install-linux-and-steam-deck)
- [Undub (optional)](#undub-optional)
- [European texts (optional)](#european-texts-optional)
- [Update](#update)
- [Saves from PCSX2](#saves-from-pcsx2)
- [Uninstall](#uninstall)

## Install (Windows)

You need:

- Windows 10 or 11 (64-bit), about 16 GB free and an internet connection
- Your own image of Rogue Galaxy USA (SCUS-97490). It must be an
  uncompressed `.iso`, as Redump's (6,967,721,984 bytes); turn a `.chd` or
  `.cso` back into an `.iso` first. Which images work: [DISC.md](DISC.md).

Then:

1. Download `RogueGalaxy-<version>.zip` from the
   [releases](https://github.com/victor-takai/rogue-galaxy-recomp/releases)
   page (not "Source code").
2. Extract it to a folder on this PC, outside OneDrive, such as `C:\`.
   You get `C:\RogueGalaxy`, your game folder.
3. Double-click `Install.bat` and choose your disc image.
4. Wait about 20 minutes on a fast PC, up to an hour on a slower one. It
   downloads the build tools (about 300 MB) into the folder, extracts the
   disc, builds the game and then downloads its HD pictures (about 330 MB;
   [how to do without them](TEXTURE_PACKS.md#the-hd-pictures)). Nothing is
   installed in Windows.
5. Play with `Rogue Galaxy.exe`. The install offers to start the game at
   the end; its window then closes when the game does.

If it stops, `install.log` says why; run `Install.bat` again to continue
where it stopped (`Rogue Galaxy.exe` offers it too). If an antivirus
removes the compiler, restore it and run `Install.bat` again.

A long path, or one with spaces or letters of any language (accents,
Cyrillic, Japanese; letters your Windows' language lacks need Windows 10
version 1903 or later), is fine: while it builds, the build tools see the
folder by a short name in `C:\RogueGalaxyBuild` (on the drive Windows is
on), which leads to the folder and is removed when the install ends; an
install closed before then leaves it until the next one.

In a launcher that installs into its own folder, such as QuiverLauncher,
Play installs the game the first time, in a window of its own, and starts
it from then on. If the install stops halfway, Play offers to go on with
it; if it stops in its first minutes, before `Rogue Galaxy.exe` is made,
Play may open a build tool instead: run `Install.bat` from the game's
folder then. After an update, Play offers to build the new version
([Update](#in-quiverlauncher-or-a-zip-extracted-over-the-folder)).

## Install (Linux and Steam Deck)

Experimental. You need about 20 GB free, an internet connection, your own
disc image (as above) and, for a plain Linux PC, a GPU with Vulkan and
either the build tools (clang, CMake, Ninja, Python 3.11 or later and the
rest listed in [BUILDING.md](BUILDING.md#linux-and-steam-deck)) or
distrobox, which the installer then builds in. The Steam Deck needs nothing
else: SteamOS has no compiler, so the installer builds in a container
(distrobox) it sets up itself.

1. Download `RogueGalaxy-<version>.zip` from the
   [releases](https://github.com/victor-takai/rogue-galaxy-recomp/releases)
   page (not "Source code") and unpack it in a folder of your home
   (`unzip RogueGalaxy-<version>.zip`). You get a `RogueGalaxy` folder.
2. In that folder, run `./install.sh` (or `sh install.sh`). Give it your
   disc image with `--iso FILE`, or it offers the first `.iso` it finds in
   the folder, your home, `Downloads` or `Games`, and otherwise asks for
   one. It takes 10 to 30 minutes.
3. Play with `./rogue-galaxy.sh`, or from the application menu.

Started without a terminal (a launcher's Play button, such as
QuiverLauncher's, or a file manager), `install.sh` opens one to build in,
asks for the disc image in a window, then starts the game; once the game is
built, it just starts it.

On a Steam Deck, play in game mode: in desktop mode add
`rogue-galaxy.sh` to Steam as a non-Steam game (Games > Add a Non-Steam
Game), then switch to game mode. Back + Start opens the game's menu (F1).
The log is `build/last-run.log`. More in
[BUILDING.md](BUILDING.md#linux-and-steam-deck).

To update, unpack a newer release's archive over the folder, replacing its
files (`unzip -o RogueGalaxy-<version>.zip` in the folder that holds
`RogueGalaxy`), then start the game: it builds the new version first and
keeps the disc and the saves. Ark's Extract here does not replace them: it
unpacks into `RogueGalaxy (1)/RogueGalaxy`, and the game says so when it
starts; copy what is in that folder over `RogueGalaxy`.

A clone (`git clone --recurse-submodules`) works too. It updates with
`git pull --recurse-submodules`, then `./install.sh`.

The undub, the Director's Cut options, the European texts and saves from
PCSX2 work as on Windows, with no script of their own: in the game's
folder, run `python3 setup.py extract-japanese --iso FILE` for your
Japanese disc, or `python3 setup.py extract-european --iso FILE` for your
European disc. On a Steam Deck, run them in the build container:
`distrobox enter rg-build -- python3 setup.py ...`. The options are then
turned on in F1, as on Windows. These commands have not been tried on Linux
yet.

## Undub (optional)

The Japanese voices and movies. You need your own image of the Japanese
Director's Cut (SCPS-17013).

1. After installing, double-click `Install-Undub.bat` and choose that image
   (or drop it onto the file). It copies about 3 GB of voices and movies
   into the folder.
2. Turn the undub on in
   [F1 > Sound & language](OPTIONS.md#sound--language).
3. Start the game again.

The text stays in its language: English, or one of the
[European texts](#european-texts-optional) with the Japanese voices.

`Install-Undub.bat` also reads what the Director's Cut changed in
battles, which the US release did not get. Three options in
F1 > Balance turn it on, each part on its own
([DIRECTORS-CUT.md](DIRECTORS-CUT.md)). The voices can stay English.

## European texts (optional)

The text in French, German, Spanish or Italian. You need your own image of
the European disc (SCES-54552).

1. After installing, double-click `Install-European.bat` and choose that
   image (or drop it onto the file). It builds the four languages' texts,
   about 320 MB, into the folder in a minute.
2. Pick the language in
   [F1 > Sound & language > Text language](OPTIONS.md#sound--language).
3. Start the game again.

The voices stay as they are (English, or Japanese with the undub).

It is experimental: played in Spanish and tested in all four languages up to
the first scenes, but the rest of the story has not been seen in them yet. If
something looks wrong (text, a menu, the picture), open an
[issue](https://github.com/victor-takai/rogue-galaxy-recomp/issues) with a
screenshot and the game's log. Picking English again brings the game back as
it was.

## Update

The game tells you at start when a new version is out, and F1 > System >
About links to it. Nothing updates by itself.

To update, double-click `Update.bat`. It downloads the newest release,
replaces only the files that changed and rebuilds what depends on them.
That takes a few minutes, or about as long as the first install when the
new version changes how the game's code is translated. The build tools
stay unless the new version needs newer ones. The first update from 0.3.0
or earlier builds the whole game again. New HD pictures, when the version
has them, are a download of about 330 MB.

What is kept: your disc, saves (`disc\mc0`), settings
(`%APPDATA%\RogueGalaxy\Recompiled`), textures, the undub's files
(`disc\JA`) and the European texts (`disc\EU`). `update.log` and
`install.log` say what happened.

A zip downloaded by hand from the
[releases](https://github.com/victor-takai/rogue-galaxy-recomp/releases)
page can be dropped onto `Update.bat` instead.

### In QuiverLauncher, or a zip extracted over the folder

A launcher such as QuiverLauncher updates by extracting the new zip over
the game's folder, which keeps the game built before. Play then asks
whether to build the new version: Yes runs `Install.bat` in a window of
its own, which removes the files the new version no longer has and builds
the whole game again (about as long as the first install); No starts the
game built before. A zip extracted over the folder by hand works the same
way, with `Install.bat`.

Over a folder of 0.3.0 or earlier, `Rogue Galaxy.exe` stays as it was (the
zip has none) and starts the old game without asking: run `Install.bat` or
`Update.bat` once after extracting.

QuiverLauncher backs up your saves after you play and before an update,
but it does not know where this game keeps them. On the game's Saves tab,
press Choose folder and pick `disc\mc0` in the game's folder; otherwise
its backups may hold other files instead of your saves.

### From 0.1.0

Version 0.1.0 has no `Update.bat`, so the first update from it is by hand:

1. Download the new `RogueGalaxy-<version>.zip`.
2. Extract it where your game folder is (for `C:\RogueGalaxy`, into `C:\`),
   so that the zip's `RogueGalaxy` folder merges into yours. Let Windows
   replace the files it asks about.
3. Double-click `Install.bat` again. It does not ask for the disc image.

From then on, `Update.bat` is in the folder.

### Into a new folder

This works too, but the tools are downloaded, the disc extracted and
everything built again, as the first time. Copy `disc\mc0` (and `disc\mc1`)
from the old folder to keep your saves, `disc\JA` to keep the undub and
`disc\EU` to keep the European texts.

## Saves from PCSX2

The memory card, `disc\mc0`, has the same layout as a PCSX2 folder memory
card, so saves copy over as they are.

1. In PCSX2's memory card settings, convert your card to a folder card
   (keep the original).
2. Back up `disc\mc0`: a save with the same folder name replaces the one in
   that slot.
3. Copy the card's `BASCUS-97490LV5RG_xx` folders, one per Rogue Galaxy
   save, into `disc\mc0`.

Only saves from the USA release work (their folders start with
`BASCUS-97490`).

## Uninstall

Delete the game folder (your saves are in `disc\mc0`), the desktop
shortcut if you made one, and `%APPDATA%\RogueGalaxy\Recompiled`, which
holds the settings and screenshots.

On Linux, delete the game folder, `~/.local/share/RogueGalaxy/Recompiled`
(the settings and screenshots), the menu entry
`~/.local/share/applications/rogue-galaxy.desktop` and its icon
`~/.local/share/icons/hicolor/256x256/apps/rogue-galaxy.png`. Where the
build ran in a container, also remove it with `distrobox rm rg-build`.
