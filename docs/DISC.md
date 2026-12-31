# Disc

## Supported dump

Only the NTSC-U release is supported for now. The Japanese Director's Cut
can add its voices, movies and battle changes to it
([below](#the-japanese-disc-undub)), and the European release its texts
([below](#the-european-disc-texts)).

| | |
|---|---|
| Title | Rogue Galaxy (USA) |
| Serial | SCUS-97490, disc version 1.01, EXE date 2006-11-14 |
| Media | 1 × DVD9 (dual layer), 6,967,721,984 bytes, 3,402,208 sectors |
| Redump | <http://redump.org/disc/6567/> |
| CRC32 / MD5 / SHA-1 | `044f1164` / `86170ff39c8e02c82bc043c9fe42baaf` / `87377e721be58e8b6a5a7501721563500d237df7` |
| Boot ELF | `SCUS_974.90`, SHA-1 `87e9eff1d795c894fc09047270baab70d6a8d2c8` (same build as [RGDecomp](https://github.com/Dorgengoa/RGDecomp)) |

Per-file sizes and SHA-256 for all 124 files are in
[`config/SCUS_974.90/hashes.json`](../config/SCUS_974.90/hashes.json).
`python setup.py verify --iso <image> --full` checks a dump against them and
against Redump without writing anything.

`Install.bat` takes the image as an uncompressed `.iso` of exactly that
size. A compressed one (`.chd`, `.cso`) must be turned back into an `.iso`
first.

## The Japanese disc (undub)

The undub takes the voices and movies of the Japanese Director's Cut
(SCPS-17013) from your own image of it. `Install-Undub.bat` (or
`python setup.py extract-japanese --iso <image>`) copies them, about 3 GB,
into `disc/JA`; a movie the US disc has the same bytes of is not copied. It
checks the image's two voice indexes against
[`config/SCUS_974.90/japanese.json`](../config/SCUS_974.90/japanese.json)
and refuses another Japanese release: only the Director's Cut has voices
that line up with the US game.

The same run then writes the Director's Cut's battle balance into
`disc/JA/balance` (`python setup.py director-cut-balance --iso <image>`
alone): four tables of the Japanese param pack (`rc\param\param_2_ja.pac`
in `DATA0_0`, checked against the same file's `balance_pack`) with the
Japanese numbers and the US strings, and `tables.txt`, which names the US
table each replaces; and the 76 enemy files (`chara\mob\*.chr`) and 98 AI
scripts (`chara\spt\*.stb`) that release changed, as they are, checked
against `balance_files` and packed into `files.dat` (about 20 MiB) with
their list, `files.idx` (what each part changes:
[DIRECTORS-CUT.md](DIRECTORS-CUT.md); `src/dc_balance.h`). Run again, it
copies only the voices and movies not already there. `setup.py install`
(so `Update.bat` too) makes the balance's files for an undub installed
without them, from the image `disc/JA/manifest.json` names, when it is
still there.

A European text in `disc/EU` has tables of its own (the US numbers with its
names), so the same step also writes, for each language there, the Japanese
numbers with that language's names (`monster_param_FR.cfg.bin` and so on,
listed in `tables.txt` too). It keeps the four Japanese tables in
`disc/JA/balance/ja` (their sizes and CRCs in `ja.txt`), so `extract-european`
and `setup.py install` make the tables of a language added or built again
later, or of one whose files are gone, without the Japanese image. When those
are missing or damaged they read the image `disc/JA/manifest.json` names, if
it is still there; otherwise that text keeps the US numbers until
`Install-Undub.bat` runs again. A text whose tables could not be made is noted
in `not_made.txt` and tried again once it is built again.

## The European disc (texts)

The European release (SCES-54552) has the game's text in English, French,
German, Spanish and Italian, but in a revised build: its scene scripts are
compiled for a newer script engine, its menu packs hold other entries and
its game tables carry the Director's Cut balance, so the US executable
cannot read its files as they are. `Install-European.bat` (or
`python setup.py extract-european --iso <image>`) builds, for each of the
four languages, the files the US executable asks for in that language, each
from the US file with the European words put in: the lines of scenes and
menus by their labels, the strings of the game's tables (names,
descriptions) record by record, the pictures with words and, where those
moved in their atlas, the layouts' rectangles for them, the room the
layouts give a line of text (the European words are longer), the words
the US layouts write themselves (the shop's "On Hand" and "Price"), the
message font, and the font of the place names shown on entering an area
(the European code draws an accented letter as the letter and the mark;
each one the names use gets a cell of its own, as drawn there). The
European executable breaks a line too long for its
window itself, and the US one draws it past the screen's edges, so lines
wider than the US English ever writes in that window (scene subtitles,
talk windows, menu messages) get breaks, measured with the US font's
letter widths; a talk window's page holds three lines at most, as in the
US texts. A line the European disc has no words for stays English (in
French, one line of one scene, and one scene of chapter 17). The result, about 80 MB a language, goes into
`disc/EU/<LANG>.DAT` and `<LANG>.idx`, and takes about a minute
([`tools/disc/european.py`](../tools/disc/european.py) says how). It checks
the image's two text indexes against
[`config/SCUS_974.90/european.json`](../config/SCUS_974.90/european.json)
and refuses another release.

## Layers

The image holds two ISO9660 volumes:

| Layer | Volume starts at sector | Volume size (sectors) |
|---|---|---|
| 0 | 0 | 1,646,704 (= Redump layer break) |
| 1 | **1,646,688** | 1,755,520 |

Layer 1's descriptor sits *at* the layer break, so its volume starts 16
sectors before it (`1646688 + 1755520` = end of image). Directory records on
layer 1 are relative to that start. PCSX2 notes that this game "has arbitrary
layer sizes"; `tools/disc/iso9660.py` looks for the descriptor around the break
rather than assuming `break + 16`.

The game picks a layer per file (`sceCdLayerSearchFile`, `sceCdReadDvdDualInfo`).
35 files are on both layers and are byte-identical (BIN/, MOVIE/00/,
RGSYS.DAT, RGDMY.DAT), so one merged tree describes the disc.

## Contents

| What | Files | Size | Notes |
|---|---|---|---|
| `DATA{0,1}_{0,1}.DAT` + `.HD6` | 4 + 4 | 4.3 GiB | Level-5 archives; `DATA0_*` on layer 0, `DATA1_*` on layer 1. HD6 is the index (same format as DQ8). |
| `MOVIE/**.MVI` | 89 | 1.9 GiB | Sony PSS (libmpeg/IPU) with an XOR layer, as in DQ8 |
| `SCUS_974.90` | 1 | 3.5 MiB | Main ELF, stripped, MW MIPS C Compiler 2.4.1.01, SCE libraries 3.0.0 |
| `BIN/*.BIN` | 7 | 0.7 MiB | MWo3 code overlays, see [`overlays.toml`](../config/SCUS_974.90/overlays.toml) |
| `MODULES/` | 16 | 0.6 MiB | `IOPRP300.IMG` + 15 IRX: CDVDSTM, LIBSD, MCMAN, MCSERV, PADMAN, SIO2MAN, SDRDRV, PCMPLAY, MODHSYN, MODMIDI, MODMSIN, SKHSYNTH, SKMIDI, SKMSIN, SKSOUND |
| `RGSYS.DAT`, `RGDMY.DAT` | 2 | 16 MiB | 1 KiB system file; 16 MiB filler |

## Extracted tree

`python setup.py extract --iso <image>` writes every file once into `disc/`
(gitignored), hashing as it copies. The runtime boots `disc/SCUS_974.90` and
serves `cdrom0:` and `cdrom1:` from that folder: from chapter 8 the game
loads its code overlays from the second layer as `cdrom1:`.

`disc/manifest.json` records, for every file, its SHA-256 and the absolute and
layer-relative start sector of each copy. Those are the values the real
`sceCdSearchFile` / `sceCdLayerSearchFile` would return, should the game ever
compute raw sector reads from them.

Nothing from the disc is committed. You need your own copy of the game.
