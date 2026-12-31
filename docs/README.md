# The docs

What each page here is for, by who it is for. New to the project? Start with
[HOW-IT-WORKS.md](HOW-IT-WORKS.md).

## Playing

- [The main README](../README.md): what the project is, the install on
  Windows and on Linux and the Steam Deck, and the controls.
- [INSTALL.md](INSTALL.md): installing and updating on Windows, the undub,
  the European texts, saves from PCSX2 and uninstalling.
- [OPTIONS.md](OPTIONS.md): the F1 menu and every game option, with where to
  find each one.
- [DIRECTORS-CUT.md](DIRECTORS-CUT.md): what the Japanese Director's Cut
  changed in battles, which three options bring to the US release.
- [DISC.md](DISC.md): which disc images work, and how they are checked and
  extracted.
- [TEXTURE_PACKS.md](TEXTURE_PACKS.md): putting texture packs in, and making
  them.
- [CHANGELOG.md](../CHANGELOG.md): what each release brings, and its known
  issues.

## Understanding the project

- [HOW-IT-WORKS.md](HOW-IT-WORKS.md): how the project works, in plain words,
  with a glossary.
- [STATUS.md](STATUS.md): the work log, from the first build to now, and what
  the game needs.

## Building and changing the game

- [CONTRIBUTING.md](../CONTRIBUTING.md): the rules for issues and pull
  requests.
- [BUILDING.md](BUILDING.md): building by hand, on Windows or Linux, and the
  project's layout.
- [patches/README.md](../patches/README.md): the changes to the PS2Recomp
  framework, carried as patches, and how to change one.
- [DEVELOPMENT.md](DEVELOPMENT.md): the debug launchers, profiling, and the
  environment variables.
- [HOOKS.md](HOOKS.md): writing hooks, the way changes to the game's
  behaviour go in.
- [ADDING-OPTIONS.md](ADDING-OPTIONS.md): adding an option to the F1 menu
  and the game's Settings screen, with a checklist.
- [FINDING-THINGS.md](FINDING-THINGS.md): finding the code and data behind
  something in the game.
- [MAPS.md](MAPS.md): the function maps the recompiler reads, and how they
  are checked.
- [tools/typeface/README.md](../tools/typeface/README.md): how the Typeface
  letters table is made from the fonts.

## How the game works

- [sixty-fps-logic.md](sixty-fps-logic.md): what the game counts in frames,
  and how the 60 fps mode keeps its speed.
- [dialogue.md](dialogue.md): how the game picks and loads a line of
  dialogue, the base of the undub and the European texts.
- [GAME-FILES.md](GAME-FILES.md): how the game finds and opens a file,
  when it reads one again, and the trace and window that show what it
  opens, for people who change its files.

## The renderer

Start with [NATIVE-RENDERER.md](NATIVE-RENDERER.md): it says where things
stand and what each of the others is for.

- [VU1-NATIVE.md](VU1-NATIVE.md): the VU1's 3D programs run as native code.
- [tools/vu1/oracle/README.md](../tools/vu1/oracle/README.md): the VU1
  oracle the native programs are checked against.
- [NATIVE-PIPELINE.md](NATIVE-PIPELINE.md): the whole frame drawn with no
  GS (what the menu's Native renderer turns on).
- [VU1-RECON.md](VU1-RECON.md): groundwork for temporal upscaling (object
  identity, jitter, cameras).
- [GS-AUDIT.md](GS-AUDIT.md): where a frame's GPU time goes, and what was
  cut.
- [GS-PASS-GRAPH.md](GS-PASS-GRAPH.md): one frame of Salgin, pass by pass.
- [GS-PERFORMANCE.md](GS-PERFORMANCE.md): the GS side's measurements and
  ideas, with what came of each.
- [The GPU backend's README](../thirdparty/dq8-gfx/README.md): the SDL3 GPU
  backend and the in-game menu, from DQ8-Recompiled, with the Rogue Galaxy
  changes.
