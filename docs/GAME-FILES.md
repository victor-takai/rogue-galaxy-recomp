# The game's files, for people who change them

How the game finds and opens a file, where this project's own files go in
front of the disc's, when the game reads a file again, and the two tools
that show all of it as the game runs. For the archives' layout and which
files hold text, fonts and voices, see [dialogue.md](dialogue.md), sections
1 and 2. Addresses are in the US executable (SCUS-97490).

## Seeing what the game opens

**F1 > System > File log** lists every file the game opens, newest first:
the seconds since the game started, the name as the game asked for it, the
size in bytes, the file it came from and the sector it starts at in that
file, who asked, and how many times the game has opened that name so far. A
file the game looked for and did not find is in red; one that came from a
file of ours (a European text file, a Director's Cut file) is in blue. The
window stays on screen with the menu closed and works the same while
playing: the mouse wheel scrolls it and a click copies a row, and neither
reaches the game. While the mouse turns the camera, F1 lets it go.

- **Filter** keeps the rows whose name, source or "how" contains the text.
- **By name** shows one row a name, its last open: the Times column is then
  how often the game has read it, which says whether a change to it would
  be read again.
- **Size checks** shows the size queries too. The game usually asks for a
  file's size just before it reads it, so they are hidden by default, and
  not counted in Times.
- **Copy** puts the rows shown on the clipboard, tab-separated, ready for a
  spreadsheet; a click on a row copies that row alone. **Clear** empties the
  list and the counts (the log keeps its lines).

It keeps the last 4096 opens. With `RG_FILE_TRACE=1`, each open is also a
line in the log (`build/last-run.log` when started by a launcher):

```
[rg] file: 44.23 read cddat:chara/spt/c001.stb 68688 bytes, DATA0_0.DAT sector 110020
[rg] file: 73.59 queue cddat:menu/rc/battle_menu_ES.pac 67600 bytes, EU/ES.DAT sector 24984
[rg] file: 75.04 stream cddat:wav/EN/LiveTalk/0009-1-00010.mwv 30896 bytes, DATA0_1.DAT sector 450963
[rg] file: 1.69 read host0:dc3_boot.cfg missing
```

The seconds since the start, who asked, the device and name, then the size,
the file it came from and where it starts in that file, in 2048-byte
sectors (times 2048, its byte offset in the `.DAT`; for a file of ours, the
sector in its `.idx`, 24984 above). Or `missing`. Who asked:

| How | Function | What it is |
|---|---|---|
| `read` | FileReadByPath 0x181F80 | A whole file read at once, the game waiting for it (boot, loading a save) |
| `size` | FileGetSizeByPath 0x181EE0 | The size alone, usually just before a read of the same file |
| `queue` | FileReqSubmit 0x1827A0 | The background loader: battle files, field characters, map pieces |
| `stream` | SoundStreamProcessCmds 0x1C05F0 | Music, voices and movies, read a piece at a time |

The sources: `DATA<layer>_<n>.DAT` (the disc's archives: the game has two
open at a time, `_0` with most of the game and `_1` with the voices, music
and some sounds, and `DATA1_` in place of `DATA0_` on the second layer;
`JA/DATA<layer>_1.DAT` with Japanese voices),
`disc` (a file of the disc's own file system, such as a movie), `host` (the
PC's folder), or the name of a file of ours (`EU/ES.DAT`,
`JA/balance/files.dat`).

What it does not show: what the game takes out of a pack once it is read
(below), and the overlays (`BIN/*.BIN`), which are loaded another way.

## How the game finds a file

1. **The name.** The game writes `?` for the text language and `!` for the
   voice language in many names; `PathLocalize` (0x1C28C0) puts the language
   in their place (`rc/param/PARAM_2_?.pac` becomes `PARAM_2_EN.pac` on the
   US disc). The trace shows the names after that.
2. **The device.** `FileMakeDevicePath` (0x181980) puts `cddat:` before most
   names: a name in the archives' indexes. Movies are asked for as files of
   the disc (`cdrom0:/MOVIE/00/TITLE01.MVI;1`), and at boot the game looks for
   a file on the PC (`host0:dc3_boot.cfg`), which is never there.
3. **The open.** `FileSlotOpen` (0x180710) takes one of twelve file slots
   (0x49B100, 0x7C bytes each) and calls `FileSlotOpenPath` (0x1810A0),
   which by device:
   - `cddat`: asks each archive's index in turn, `DirTableFindFile`
     (0x182F70), for the part after the colon; the first that has it wins.
     The game asks with `/` and capitals (`snd2/MAP_index.txt`); the indexes
     hold the names in lower case with `\`, and the lookup matches them. The
     index entry it fills gives the first sector (+0x4) and the size in bytes
     (+0x8). The open archives are at 0x495FB0, 12 bytes each: +0 the sector
     the `.DAT` starts at, +4 its index in memory; their count is at
     0x4811CC.
   - `cdrom`: the name in capitals, `/` turned into `\`, then
     `sceCdSearchFile` (0x129AE0). Here that is the runtime's own, which
     finds the file in `disc/` whatever its case and gives it sectors of its
     own, from 0x100000 up.
   - `host`: the PC's file, by `sceOpen`.

   It returns -1 when the file is not found. The slot keeps the first
   sector, the size and the position, never the name.
4. **The read.** The slot's sectors are read with `sceCdRead`, one read at a
   time. A file's last sector is read whole, so up to 2047 bytes past its size
   are written to the buffer.

**Packs.** A `.pac` or `.pak` is read whole, then the game looks inside it
in memory: `ArchiveFindEntryByName` (0x181E20) finds an entry by the part
of its name after the last `/`, whatever the case, and
`ArchiveFindByExt` (0x181BE0) walks the entries by extension, with no name.
An entry's data is at its address plus the word at +0x40, its size at +0x44.
The trace shows the pack, not the entries taken from it.

**Sizes.** Most read buffers are as big as the index says the file is (the
shop, Factory and Think menus read into a fixed 985,088 bytes), but what
reads the data often has fixed room: the tables' arenas (`DataTableRunCfg`, 0x3683E0), the
menus' stacks, the glyph tables. A file of the same size is safe; more
records than the disc's can overrun them. The European `menu_static_res`
needed bigger menu stacks, which `src/text_language.cpp` gives at boot.

## Where this project's files go in front of the disc's

Two options serve files of their own in place of the disc's, by answering
`DirTableFindFile` for the names they have; any other name goes on to the
game's lookup. The European text is asked first, then the Director's Cut,
then the disc's indexes. No name is in both. A third, the Japanese voices
(Undub), changes whole archives instead: the game opens `JA/DATA<layer>_1`
(`disc/JA/DATA0_1.HD6` and `.DAT`, the player's Japanese ones) in place of
`DATA<layer>_1`, and plays a movie from `disc/JA/MOVIE` when it is there
(`src/voice_language.cpp`).

| Files | Made by | Served when |
|---|---|---|
| `disc/EU/<LANG>.DAT` and `.idx` | `Install-European.bat` (`tools/disc/european.py`) | Text in a European language (`src/text_language.cpp`) |
| `disc/JA/balance/files.dat` and `files.idx` | `Install-Undub.bat` (`tools/disc/balance.py`) | Director's Cut enemy behavior or party AI on (`src/dc_balance.cpp`) |

Their indexes are text: a `#` line, then one line a file, the name, its first
sector in the `.DAT` and its size in bytes, separated by tabs:

```
# ES: archive path, first sector in ES.DAT, size (setup.py extract-european)
chn\common.pac	0	822400
rc\param\param_2_es.pac	29737	1480560
```

The names are as the game asks for them, in lower case with `\` and without
the device. Each file starts on a sector of its own (2048 bytes).

When a European language has no file of a name, its language part is
changed to English in the game's own buffer, and the disc's English file is
read: the trace shows `as` and the name read.

A hook that serves a file this way can say so to the trace: after it fills
the entry, `rg::filetrace::served(entry, "its name", firstSector)`
(`src/file_trace.h`), `firstSector` being where its file starts as the game
reads it, and the trace and the window show that name as the source and the
sector inside it.

## When the game reads a file again

Measured with the trace, Spanish text, loading the bench's save, walking,
three battles. A change to a file takes effect the next time the game reads
it.

| When | What it reads |
|---|---|
| At boot only | `rc/param/PARAM_2_?.pac` (item and enemy names, the tables the Director's Cut balance changes), `rc/param/initial_status5.cfg.bin`, `menu/MC_ICO.pac`, the title menu |
| Each start of play (Continue too) | `menu_static_res_?`, `meswin/fontset_main_?`, `menu/cmd_static3_?`, `menu_static_img_?`, `static_obj`, `static_effect`, the loading screen, the sound banks (`snd2`) |
| Loading a save | The party: `chara/pc/c00N_base1` and `_skin1`, their weapons (`item/wep`), their AI (`chara/spt/c00N.stb`), sounds and effects; the planet's `rc/param/planet` packs; the map, its `rc/param/zone` and `mapgrp` packs |
| Walking | The map's pieces (`.ipk`, `.mpk`, `.map`) and the field characters (`chara/npc`), in the background |
| Each battle's start | The party's battle models (`chara/pc/c00N_bt*.chr`), the enemies (`chara/mob/eNNN.chr`) and their AI (`chara/spt/e*.stb`, not always the same number: e103 came with e136.stb), their sounds (`snd2/mon`), `menu/rc/battle_menu_?` |
| During and after a battle | The map's pieces around it; at its end `battle_endinfo_menu_rc_?` and `menu/icon_all2.img`, then the field characters again |
| Any time | Voices (`wav/!/LiveTalk`), music and movies, by stream |

`PARAM_2` is read only by `WorldDataLoadParamPac` (0x1FE5A0), which
`GameSessionInit` (0x1F5D80) skips for Continue; the cache of resident
files at 0x49A500 is never filled, so every read goes to the disc. So a
change to an enemy's file shows at the next battle, to the party's AI at the
next load of a save, and to `PARAM_2` only after a restart. That is also why
the European text and the Director's Cut options take effect at the next
start: they are read once, at boot, and the text language and the menus'
stack sizes with them.

Not measured yet: a New Game, loading a second time from the title, and
walking into another area.
