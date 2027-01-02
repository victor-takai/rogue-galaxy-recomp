# Building by hand

For developers and other systems: these are the steps
[`Install.bat`](INSTALL.md#install-windows) runs on Windows.

## Setup

Requirements: Git, Python 3.11+, CMake 3.24+ with Ninja, clang with
C++20, and your own dump of the game ([`DISC.md`](DISC.md) lists
the one that works). The versions tested are the ones `Install.bat`
downloads, pinned in [`tools/install/install.ps1`](../tools/install/install.ps1):
llvm-mingw 20260616 (LLVM 22.1.8), CMake 3.31.12, Ninja 1.13.2, Python 3.12.
With that llvm-mingw and CMake, SDL3's configure checks come answered from
`thirdparty/dq8-gfx/cmake/sdl3-preseed.cmake` (a minute less); after
changing either, SDL3's release or its patches, regenerate it with
`python tools/install/sdl3_preseed.py` (its help says how).

```bash
git clone --recurse-submodules <this repo>
cd rogue-galaxy-recomp

# Read-only check of the dump (add --full to compare the whole image with Redump)
python setup.py verify --iso "/path/to/Rogue Galaxy (USA).iso"

# Unpack both DVD layers into disc/ (about 6.2 GiB), hashing every file
python setup.py extract --iso "/path/to/Rogue Galaxy (USA).iso"

# SYSTEM.CNF and the MWo3 overlay table, cross-checked against the ELF
python setup.py info

# Check the function maps and recompiler configs against your disc
python setup.py check
```

## Build

From the repository root. The generated code is built with clang (the flags
are GNU-style; on Windows an LLVM MinGW clang works). Configuring the game
downloads raylib (the 5.5 tag's archive), SDL3 (a clone), glslang (the
15.4.0 tag's archive, for the GPU backend's shaders) when no GLSL compiler
is installed, and, on Windows, a prebuilt LGPL FFmpeg whose hash the
framework pins; configuring the recompiler downloads its libraries as their
tags' archives (patch 0042; sse2neon, fetched on ARM only, is still a
clone). `-DRG_GS_SDLGPU=OFF`
at configure leaves out the GPU backend, and with it the menu: the game
draws with the software GS. `-DRG_MEMORY_FAST_PATH=OFF` compiles the
recompiled code's loads and stores with the full address check on every
access, as before patch 0049, to compare the two; it rebuilds the generated
code, and so does `-DRG_MEMORY_FAST_PATH=ON` to go back (the option stays in
the build folder's cache). `-DRG_CALL_FAST_PATH=OFF` compiles the recompiled
code's calls to its own functions as before patch 0050, with every call in
the dispatch history that the freeze reports print; it rebuilds the runtime
and its compiled VU code, not the generated code (the option stays in the
cache too). `-DRG_EE_SAFE_POINT_CHECK=ON` builds a slow game that checks
every safe point's short path (patch 0051) against the whole checkpoint and
logs `[ckpt]` lines where they differ (the first 50), for a change to the
scheduler or the EE timers; it rebuilds everything.

```bash
# 1. The recompiler: applies patches/ps2recomp to the pinned framework, then
#    builds ps2_recomp and ps2_analyzer in build/tools (Ninja, clang)
python setup.py tools

# 2. Recompile your disc's code to C++ in build/generated/<image>/ (about a
#    minute): runs `check`, wraps the overlays, runs ps2_recomp on all six images
python setup.py recompile

# 3. Build the game against the framework runtime in build/game
python setup.py build

# 4. Run it on your extracted disc (on Windows, double-click "Rogue Galaxy.exe")
build/game/src/roguegalaxy disc/SCUS_974.90
```

`python setup.py install --iso "/path/to/Rogue Galaxy (USA).iso"` does it
all in one go: verify, extract (skipped once `disc/` holds the game), tools,
recompile and build. The patches must be in before the recompiler is built:
some change the code it generates, and `tools` applies them first.

Run `setup.py recompile` again after changing a map or config, then rebuild.

**VU1 programs.** 3D scenes need the game's VU1 microprograms compiled ahead
of time to run at full speed. `setup.py recompile` rebuilds them from
[`config/SCUS_974.90/vu1-programs.txt`](../config/SCUS_974.90/vu1-programs.txt)
(where each one sits in the game's files, plus a checksum: no game data) and
your disc into `build/vu1-manifest`, which CMake compiles into the runtime.
Programs the manifest lacks run on the interpreter; record them with
`PS2_VU_PROGRAM_PROFILE=build/vu1-profile` (CMake compiles that folder too),
then configure and build again (maintainers: `python setup.py vu1-manifest`
folds a recording into the manifest). The VU0 micro programs, which run on
the game thread, are compiled as blocks instead, the same way:
`setup.py recompile` rebuilds them from
[`config/SCUS_974.90/vu-blocks.txt`](../config/SCUS_974.90/vu-blocks.txt) and
your disc into `build/vu-blocks-manifest`. A run with
`PS2_VU_AOT_PROFILE=build/vu-blocks/NAME.txt` records the blocks the
interpreter executes (both units; keep the lines starting with `0` for
VU0 alone), and CMake compiles every `build/vu-blocks/*.txt` it finds too
(a shard for each distinct block, at least 128, counted at configure, or
`-DRG_VU_AOT_SHARDS=N`; several at a time as memory and the processor
allow: a four-word block takes up to about 0.5 GB and 18 s to compile);
maintainers:
`python setup.py vu-blocks-manifest` folds the recordings into the manifest.

## Rebuilding after a change

Every step keeps what it already made, so a change is rebuilt from the step
it touches on down. From the repository root:

| What changed | Run |
|---|---|
| `src/`, `CMakeLists.txt`, `thirdparty/dq8-gfx`, `thirdparty/imgui`, `thirdparty/fonts` | `cmake --build build/game` |
| `textures/rogue-galaxy.ico`, an icon of your own for both executables (Windows) | `cmake --build build/game` |
| `config/SCUS_974.90/` (function maps, recompiler configs, `vu1-programs.txt`, `vu-blocks.txt`), `tools/mwo3/`, `tools/funcmap/` | `python setup.py recompile`, then `python setup.py build` |
| `patches/ps2recomp/`, or the commit `thirdparty/PS2Recomp` is pinned to | `python setup.py tools`, then `recompile`, then `build` |
| A new version of a git checkout (`git pull`), or in doubt | `python setup.py install` (on Windows, `Install.bat`) |
| A new release, in a folder `Install.bat` built | `Update.bat` ([`tools/install/update.ps1`](../tools/install/update.ps1): downloads the zip, writes only the files whose bytes differ, deletes from the code folders what the new version no longer has, then runs the installer) |
| A new release's zip extracted over a folder `Install.bat` built (how QuiverLauncher updates) | `Install.bat`, which `Rogue Galaxy.exe` offers while `REVISION` is not the one in `build\installed-revision` ([`tools/install/install.ps1`](../tools/install/install.ps1), `Update-Unpacked`: once for each archive, deletes from the code folders what its `FILES` does not list and gives every file in it today's date, since an unzip gives them the zip's, older than the build; then the whole game is built again) |

What each step keeps:

- `tools` applies only the patches not yet applied (the ones applied are
  listed in `thirdparty/PS2Recomp/.rg-patches-applied`; a checkout that lost
  them is noticed and patched again) and rebuilds the recompiler
  incrementally.
- `recompile` runs the recompiler on all six images (about a minute) into
  a staging folder and copies into `build/generated/` only the files whose
  bytes changed; the VU manifests (`build/vu1-manifest`,
  `build/vu-blocks-manifest`) are rewritten only when they changed too,
  since CMake recompiles every VU shard after a newer one. So the next
  build compiles just what changed: with nothing changed, `recompile`
  takes 35 s and the build 1 s. A change to what the recompiler generates
  (a patch in `patches/ps2recomp/` that changes its output) touches most
  of the generated files, and that build takes about as long as the first.
- `build` configures `build/game` the first time only (CMake reconfigures by
  itself when a `CMakeLists.txt` changes or a patch is added or removed;
  after changing a patch, run `cmake -S . -B build/game` once) and lets
  Ninja rebuild what depends on the changed files.
- A game folder moved or copied after it was built: the build folders name
  the old place, so `tools` and `build` delete `build/tools` and
  `build/game` (but for the game itself, until the new one is built) and
  build them from the start. One built through a short name
  (below) is configured again instead, and most of it is compiled again.
- `install` skips the disc once `disc/manifest.json` and the ELF are there
  (delete the manifest to extract again), then runs `tools`, `recompile` and
  `build` as above. `Install.bat` also keeps the toolchain it downloaded
  while its hash matches the version pinned in `tools/install/install.ps1`.
  In a folder with a long path, or with spaces, symbols or letters other
  than A-Z, it builds through a short name (`build/short-name.txt`, a
  junction in `C:\RogueGalaxyBuild` that it removes at the end), and the
  build's caches name that path: build such a folder again with
  `Install.bat -Updating`, which makes the junction again, not with
  `cmake --build` or `setup.py`.

`python setup.py portable --out DIR [--saves]` copies the built Windows
game, its DLLs, `disc/` and the borders into a folder of its own, to take
to another machine (about 6.8 GB; `--saves` adds your memory cards, which
then go their own way) and the HD pictures, when they are there. Your own
texture packs are not copied. On a Steam Deck,
build the game there instead ([Linux and Steam Deck](#linux-and-steam-deck)).

## Linux and Steam Deck

`./install.sh [--iso FILE] [--container | --native]` does what `Install.bat`
does: it builds on the machine when the tools are there, otherwise (SteamOS,
whose root is read-only and has no compiler) in a distrobox container named
`rg-build`, an Ubuntu 24.04 that it creates. `./rogue-galaxy.sh` is the
launcher (the counterpart of `Rogue Galaxy.exe`): it starts the game, keeps
the log in `build/last-run.log` and allows a single instance. The game it
builds needs only the system's Vulkan, SDL's own dependencies (X11 or
Wayland, ALSA or PulseAudio) and glibc 2.38 or later; the container is only
for building.

To update a clone, `git pull --recurse-submodules` and run `./install.sh`
again: it keeps the extracted disc and rebuilds what changed (`Update.bat`
is Windows only). A release folder updates by unpacking the newer archive
over it (below). The game checks for a new release at start through `curl`.

Started without a terminal, with a display and with no arguments (a launcher
such as QuiverLauncher, whose Play runs the first script it finds,
`install.sh`; a file manager; Steam), `install.sh` starts the game when it
is built, and otherwise opens a terminal (the first that starts of Konsole,
GNOME Terminal, Ptyxis, GNOME Console, Xfce Terminal, `xdg-terminal-exec`,
Alacritty, kitty, foot, `x-terminal-emulator` and xterm), asks for the disc
image through kdialog or zenity when there is one, builds, then starts the
game.
`rogue-galaxy.sh` hands over to `install.sh --play` the same way when the
game is not built.

A release archive carries `REVISION`; `install.sh` copies it to
`build/installed-revision` once the build is done, and a newer archive
unpacked over the folder (how QuiverLauncher updates) is built again on the
next start, as is a build made by hand with `setup.py` in a release folder.
Ark's Extract here does not unpack over a folder that is there: beside
`RogueGalaxy` it makes `RogueGalaxy (1)` and puts the archive's
`RogueGalaxy/` in it. While a folder named so beside the game holds a newer
release (another `REVISION`, and a `FILES` dated later: an unpack keeps the
archive's date, and no install touches `FILES`), `rogue-galaxy.sh` says so
in a dialog before the game starts, and `install.sh` in a note, with the
step: copy its files over the game's folder, replacing them (or `unzip -o`
the archive in the folder that holds `RogueGalaxy`).
Once for each archive unpacked, `install.sh` first removes from the code
folders what the archive's `FILES` does not list, as `Update.bat` does (a
dropped patch would otherwise still be applied), and gives every file
today's date, since unzip gives them the archive's, older than the build: an
update is a full build. The files the framework's patches create stay; the
configure removes them itself when the framework is back unpatched, as an
unpack leaves it, before it applies the patches again. One install or update
runs at a time in a folder (`build/install.lock`, through `flock`; its build
in the container holds `build/container.lock`), and `rogue-galaxy.sh` does
not start the game while one runs.

By hand, the steps above work as they are, with these needs:

- curl (the update check), clang with lld, CMake 3.24+, Ninja, Python 3.11+, git, GNU make, nasm,
  xz, pkg-config and `glslc` (or let the build fetch glslang), plus the
  development packages of Vulkan, X11 (Xext, Xrandr, Xinerama, Xcursor, Xi,
  Xfixes, Xss), xkbcommon, Wayland, libdecor, udev, GL/EGL, ALSA, PulseAudio
  and D-Bus.
- `CC=clang CXX=clang++` in the environment if clang is not your default
  compiler (`setup.py` passes them on to CMake).
- FFmpeg is built from source inside the game (a minimal static build with
  the MPEG-2 decoder and swscale: `PS2X_FFMPEG_BUNDLE`, ON by default on
  Linux, patch 0022), so no FFmpeg package is needed. `-DPS2X_FFMPEG_BUNDLE=OFF`
  uses the system's through pkg-config instead. Its configure, make and
  install write to log files, not to the build's window (patch 0043):
  `build/game/ThirdParty/ffmpeg-prefix/src/ffmpeg_external-stamp/ffmpeg_external-*.log`,
  printed whole when a step fails.
- The GNU linker reads each archive once; the game links the generated
  libraries as a rescanned group (`src/CMakeLists.txt`).
- Some diagnosis tools are Windows only: the profiler (`RG_PROFILE`), the
  hardware watch (`RG_HWWATCH`) and the host stacks in the stall report.

On a Steam Deck play in game mode, with `rogue-galaxy.sh` added to Steam as
a non-Steam game: a game started from desktop mode gets Steam's desktop
layout, where the controller acts as a mouse and keyboard. In game mode or
desktop mode, the game starts in fullscreen there (`RG_WINDOWED=1` keeps
the saved window), its first run at 1x internal resolution, and Back +
Start opens the menu; `aspect = auto` follows the window's shape. In
desktop mode the CPU can drop to 400 MHz during battles (amd-pstate,
governor `powersave`); `echo performance | sudo tee
/sys/devices/system/cpu/cpu*/cpufreq/energy_performance_preference` avoids
it until the next reboot.

Steam starts what it runs with its overlay in `LD_PRELOAD`, the 32-bit and
the 64-bit library, and every 64-bit program then prints `ERROR: ld.so:
object ... wrong ELF class: ELFCLASS32): ignored`. Both scripts set it
aside in `RG_LD_PRELOAD` first and start again without it (a shell with the
overlay loaded prints `skipping destruction (fork without exec?)` as each
of its subshells ends), so the build (in the container too) runs without
it, and `rogue-galaxy.sh` gives it back to the game without its 32-bit
files: the overlay still loads in the game, and neither the game nor what
it runs prints the line.
The overlay opens only over an X11 window, and SDL puts the game's on
Wayland when there is one (KDE in the Deck's desktop mode). With the
overlay loaded and an X display there (Xwayland), outside game mode
(gamescope), `rogue-galaxy.sh` sets `SDL_VIDEO_DRIVER=x11,wayland`: X11
first, Wayland if X11 does not start. A driver set already stays, so
`SDL_VIDEO_DRIVER=wayland %command%` in the game's launch options in Steam
keeps Wayland, without the overlay.

## Layout

| Path | What |
|---|---|
| `Install.bat`, `tools/install/` | The Windows installer: build tools into `toolchain\`, then `setup.py install` |
| `Update.bat`, `tools/install/update.ps1` | Brings a folder `Install.bat` built to the newest release and rebuilds what changed (a git checkout uses `git pull` instead) |
| `Install-Undub.bat`, `tools/install/install-undub.ps1` | The Japanese voices from your own Japanese disc, into `disc/JA` (`setup.py extract-japanese`), and its battle balance into `disc/JA/balance` (`setup.py director-cut-balance`) |
| `Install-European.bat`, `tools/install/install-european.ps1` | The French, German, Spanish and Italian texts from your own European disc, built into `disc/EU` (`setup.py extract-european`, `tools/disc/european.py`) |
| `install.sh`, `rogue-galaxy.sh` | Linux and the Steam Deck: the installer (in a distrobox container where there is no compiler) and the launcher ([Linux and Steam Deck](#linux-and-steam-deck)) |
| `CHANGELOG.md` | What each release brings, and its known issues |
| `setup.py` | `verify`, `extract`, `extract-japanese`, `extract-european`, `director-cut-balance`, `info`, `overlays`, `check`, `recompile`, `tools`, `build`, `install`, `hd-art`, `portable` (and `make-hashes`, `maps`, `vu1-manifest`, `vu-blocks-manifest` for maintainers) |
| `CMakeLists.txt`, `src/` | The game executable: `main.cpp`, the hooks, one file per feature ([HOOKS.md](HOOKS.md)), the overlay manager (`src/overlay/`), the diagnosis tools (`src/debug/`: traces, watches, profiler, stall watch, GS census, self-test) and the Windows launcher, `Rogue Galaxy.exe` (`src/launcher/`) |
| `cmake/framework_patches.cmake` | Applies `patches/ps2recomp/` to the framework, at configure and from `setup.py tools` |
| `debug/` | Launchers for diagnosis: `RogueGalaxy.bat` (the game in a terminal), `-profile`, `-hitches`, `-capture` and `-collect` ([DEVELOPMENT.md](DEVELOPMENT.md)) |
| `borders/` | An image you put here fills the window beside the 4:3 picture (`borders/README.txt`) |
| `config/SCUS_974.90/` | `hashes.json` (known-good dump), `japanese.json` and `european.json` (which Japanese and European discs the undub and the European texts come from), `overlays.toml` (MWo3 table, loader hook), `funcmap.toml` (map sources and corrections), `functions_<image>.csv` (function maps), `recomp/<image>.toml` (ps2_recomp configs, SDK bindings), `vu1-programs.txt` and `vu-blocks.txt` (VU1 and VU0 microcode locations) |
| `tools/disc/iso9660.py` | Read-only ISO9660 reader for dual-layer PS2 DVDs |
| `tools/disc/archive.py`, `cfgbin.py`, `balance.py` | The game's archives (`.HD6` index, `.pac`), its compiled tables (`.cfg.bin`), and the Director's Cut balance's tables and enemy files built from them |
| `tools/mwo3/mwo3.py` | MWo3 overlay header parser, ELF cross-check, overlay-to-ELF wrapper |
| `tools/funcmap/` | Function-map builder and the checks behind `setup.py check` |
| `tools/bench/` | `walk.sh NAME [SCALE] [FPS]`: the scripted Salgin walk on the pad clock, for speed (3x, 60 fps mode, the `[gfx]` intervals before the logged frame) and for regressions (1x, 30 fps mode, `cmpvram.py` against a reference frame made with the same save); `PROFILE=1` samples the threads as well. It needs the maintainer's input scripts in `build/run/` and saves in `disc/mc0`, which are not in the repository |
| `tools/mipsdis.py` | Disassembler for the main program, with the map's names ([FINDING-THINGS.md](FINDING-THINGS.md)) |
| `tools/hang/` | A frozen game's memory dumped (`dumpmem.ps1`), a thread's call chain read from it (`stackwalk.py`), an AI script decoded (`aiscript.py`) |
| `tools/profile/report.py` | Reads the profiles `RG_PROFILE` writes: the samples by function, the cost per game frame (`--cost`), two builds compared (`--a`, `--b`) ([DEVELOPMENT.md](DEVELOPMENT.md)) |
| `tools/vu1/` | Study of the VU1 programs: disassembler, census, captures, and the oracle the native ones are checked against ([VU1-NATIVE.md](VU1-NATIVE.md)) |
| `tools/native-check.sh` | The native pipeline's pass criteria, read from a run's log ([NATIVE-PIPELINE.md](NATIVE-PIPELINE.md)) |
| `tools/assets/` | `hd6.py`: lists and extracts the files of a `DATA*.DAT` archive through its `.HD6` index; `scan_mds.py` and `scan_nodes.py`: scans of the archives' MDS data |
| `tools/buttons/` | `find_places.py` finds the buttons in the menus' pictures on the disc and writes `src/button_places.inc` (palettes and places, no art; it needs numpy, and `disc/EU` for the European languages' pictures); run it again only if the list must change. `fit_stick.py` measures the battle's analog stick on the disc's picture and writes `src/button_stick.inc` (shapes and tones as numbers, no art) |
| `tools/typeface/` | Fits the typefaces to the console's glyphs and writes `src/typeface_table.inc`, and draws the scenes' pages of text, `src/scene_pages/` ([its README](../tools/typeface/README.md)) |
| `tools/texture_pack/` | Making the larger 2D art from what `debug\RogueGalaxy-collect.bat` collected (`make-pack.bat`), and checks of the game's zip and DDS readers ([TEXTURE_PACKS.md](TEXTURE_PACKS.md)) |
| `tools/release/` | `source_zip.py`: the release's source archive, with the submodules; `release_notes.py VERSION`: the release page's text, from that version's section of the CHANGELOG |
| `thirdparty/PS2Recomp` | Framework submodule; `patches/ps2recomp/` holds our changes to it, applied on configure ([`patches/README.md`](../patches/README.md)) |
| `thirdparty/dq8-gfx` | SDL3 GPU GS backend and in-game menu from DQ8-Recompiled (GPL-3.0), see its README |
| `thirdparty/imgui` | Dear ImGui submodule (MIT), which the menu draws with |
| `thirdparty/fonts` | The typefaces of HD interface's Text, each with its licence beside it: Rogue Letters and the fonts made from Michroma (SIL Open Font License) and TeX Gyre Heros and the fonts made from TeX Gyre (GUST Font License) are built into the game, and so is the keyboard and mouse font of Kenney's Input Prompts (CC0), for the button icons; Andika is kept as the source Rogue Letters was drawn from |
| `docs/` | Every page, by who it is for: [`docs/README.md`](README.md) |
| `disc/` | Your extracted disc (gitignored) |
