# Texture packs

The game can draw its art from larger versions kept on the player's
machine. Region packs redraw the 2D art (icons, window pieces, menu
pictures, pictures of text); packs made for PCSX2 redraw the 3D (the
scenery, the characters). No picture is part of this repository. The game's
own HD pictures (the help and factory cards, the faces, the insects, the item
and menu icons, the main menu's background) are one file, fetched when the
game is installed or updated ("The HD pictures", below). A pack made by
someone else is theirs to share.

## For players

- Put each pack in `textures\packs`, in the game's folder, as a folder or a
  zip. Make the folder `textures\packs` if it is not there.
- A pack's pictures must be at the top of its folder (or of its zip, or of
  the one folder inside the zip). Pictures in subfolders are not read: a
  PCSX2 pack sorted into folders needs its files moved up.
- The game looks for packs when it starts: a pack added while it runs shows
  after a restart.
- F1 > Graphics has a switch for each of these packs
  ([OPTIONS.md](OPTIONS.md)). A switch takes effect at once.
- Region packs are drawn above 1x (an internal scale of 2x or more). A
  PCSX2 pack works at 1x too.

## The HD pictures

- `textures\hd-art.zip`, one region pack, fetched once the game is installed
  or updated (`tools/hd_art.py`; `config/hd-art.json` says which file goes
  with a version, by its SHA-256). When it cannot be fetched, the game draws
  the disc's pictures; running `Install.bat`, `Update.bat` or `install.sh`
  again tries again. After a build by hand: `python setup.py hd-art`.
- It is read first of all, so the player's packs win over it, and nothing in
  `textures\packs` is ever changed.
- Its switch is F1 > Graphics > Pictures, under HD interface; it shows
  from an internal scale of 2x.
- The cards are in English: with a European text, the disc's own are drawn.
- To do without it, make an empty file named `no-hd-art.txt` in `textures`:
  no install or update fetches it then. Delete `hd-art.zip` if it is there.

## Where packs go

- `textures\packs\NAME\`: one folder a pack, or `textures\packs\NAME.zip`, a
  zip of one (its files at the top, or all inside a single folder, as zipping
  a folder makes it). They are read by name, and a later one wins over an
  earlier one for the same picture.
- `textures\hd\`: what `tools\texture_pack\make-pack.bat` writes; read
  right after the HD pictures, so any pack in `textures\packs` wins over it.
- `RG_TEXTURE_PACK=DIR` reads that one folder, or zip, alone.

## Collecting what a pack can replace

`debug\RogueGalaxy-collect.bat` plays the game while writing each region
that appears on the screen once into `textures\collected`. On Linux,
`RG_TEXTURE_DUMP=textures/collected ./rogue-galaxy.sh` does the same. A
region is the rectangle a sprite draws from a texture (a window piece, an
icon, a label), named by its content: `TEXELS_CLUT_WxH.png`, the texels'
hash, the palette's hash (both 16 hex digits) and the size in texels. The
font's glyphs are regions too, one a glyph. The PNG's alpha is doubled (the
console's 0x80 is opaque, written as 255). A picture the game fixes as it
loads is collected fixed, under a new name: the Revelation menu's "Player"
and "Party" labels without the disc's pink dots (`src/art_fixes.h`), so a
picture of them collected before that fix needs collecting again (or an
alias). With Text on, under HD interface, the Latin letters it covers (the three fonts' glyphs, and the menus' grey
letters, numbers and the words of their pictures) are drawn from the
typeface, over a pack's pictures of them. Above 1x the button icons of the
game's text are drawn sharp by the game; a pack's picture of one goes
before that drawing, and before the typeface's letters among those icons (the
framed M and S of a weapon and the framed ?, the signs after a weapon's name). A pack's picture of a menu's frame, arrow or
round icon goes before the drawing of Menus, under HD interface.

## A pack's files

A picture is a PNG, a QOI or a DDS named for the region it replaces, a whole 2 to 8
times larger in each direction (`TEXELS_CLUT_WxH.png` of 24x24 texels is 48x48
up to 192x192, at most 8192 a side). One file a region. A DDS is read as BC1,
BC2, BC3 or BC7 (DXT1, DXT3, DXT5, or the DX10 header's formats) or as 8-bit
RGBA, its first level only; it is decoded when read, so it saves disk, not
memory (a PCSX2 pack's are kept compressed: see below). In the file name CLUT may be `any`: the picture answers for the
content with every palette (a file for the exact palette wins over it).

TEXELS may be `any` instead (`any_CLUT_WxH.png`): one picture for a whole
image the game draws with a palette of its own, WxH being the image's size,
whatever part of it is on the screen. The help cards are such images: a card
slides in from past the screen's edge, and each width shown on the way is a
region of its own, which would want a file each. The game shows the part it
needs of the one picture. A file of the same pack named for a region, or its
`ignore`, wins over it there. It must not be used for a palette that other
images share: each would be drawn with this picture.

The main menu's background is a chart in four such images, and on a wide
screen some pages show past them, where the game has nothing: the sides are
filled with the image mirrored. A picture of one of the four may hold the
chart going on there instead: name it 512 wide (`any_CLUT_512xH.png`), with
the game's own W columns first, then the chart past the right side, then the
chart past the left side, half of the remaining 512 - W columns each. It is
used from an internal resolution of 2x.

| Image | CLUT | W x H | Each side |
| --- | --- | --- | --- |
| Middle | `A7D9EEEFEAA25C37` | 288x256 | 112 |
| Right | `BED462927414A57F` | 256x256 | 128 |
| Top | `C049F7F6951D2D9B` | 288x192 | 112 |
| Bottom | `C162C5AEB45C441D` | 288x224 | 112 |

An optional `pack.json` beside them:

```json
{
  "format": 1,
  "name": "My pack",
  "alpha": "png",
  "filter": "linear",
  "enabled": true,
  "aliases": { "0123456789ABCDEF_FEDCBA9876543210_24x24": "icons/sword.png" },
  "ignore": ["0123456789ABCDEF_any_24x24"]
}
```

- `format`: the version of this format, 1. A pack with a newer one is left
  out, with a line in the log.
- `name`: how the log names it (the folder's name otherwise).
- `alpha`: `"png"` (the default) for an ordinary PNG, 255 opaque; `"ps2"`
  when the files already hold the console's alpha, 0x80 opaque.
- `enabled`: `false` starts the pack switched off (its switch in the menu
  turns it on).
- `aliases`: a region's name for any PNG inside the pack's folder (no `..`,
  no absolute path), instead of naming the file after the region.
- `game_files`: for a whole image's picture, the game's file it stands for
  (`"game_files": { "hb0110.img": "any_CLUT_WxH" }`, the file's name without
  its folder). The picture is then read as soon as the game asks for that
  file, and the next file of the list, by name, with it: a card's next page.
- `filter`: `"linear"` (the default) draws the pack's pictures filtered
  across their own texels; `"nearest"` draws them as they are, for pixel art
  made at a whole multiple of the original (a 4x nearest copy of a region then
  looks exactly as the game draws it, only finer).
- `ignore`: regions left as the game draws them, whatever the packs before
  this one gave; `any_CLUT_WxH` takes away their picture of a whole image.

A picture is read on a thread of its own the first time its region shows.
With "Native renderer" on, nothing is drawn in its place until it is ready,
or the original when that takes over two seconds; with it off, the original
is drawn meanwhile. A large picture shows sooner as a `.qoi`
([qoiformat.org](https://qoiformat.org), without loss as PNG is), which is
read in about a third of the time. When both a `.qoi` and another file are
there for a region, the other file is used.

## Packs made for PCSX2

A folder of PCSX2's replacement files, `TEX0HASH-CLUTHASH-BITS.dds` (or
`.png`, the hashes in hex as PCSX2 writes them, without leading zeros), works
as it is, its files at the top of the folder: put it in `textures\packs`, or
point `RG_TEXTURE_PACK` at it. Such a picture replaces a whole texture, not a
region, and so reaches what the region pictures do not: the scenery, the
characters' skin and the 3D art in general. It is drawn on the 3D alone, at
1x too. The menus, the save's portraits, the icons, the
compass and the minimap are sprites, and stay as the game draws them (or as a
region pack redraws them), whatever pictures of them the pack has. The story
screen's starry background is drawn as 3D, and is replaced.

The game names a texture as PCSX2 does, by an XXH3-64 hash: of the GS blocks it
covers for an 8-bit or 4-bit texture, of its indices a byte each, row by row,
for one smaller than a block or with its indices in a 32-bit word's high bits
(8H, 4HL, 4HH). It draws the pack's picture, which is 2 to 8 times larger, in
its place. Textures of direct colour (32, 24 and 16 bits, named
`TEX0HASH-BITS`) are not replaced: in the packs seen they are mostly captures
of the screen, which change every frame. The
palette's hash in the name is the hash PCSX2 makes of the palette's 16 or 256
entries as 32-bit words: the picture of the palette's own hash is drawn, else
any one of the texels' pictures. The alpha is read as the console's
(0x80 opaque), as a PCSX2 pack keeps it.

Its BC1, BC2, BC3 and BC7 pictures whose sides are multiples of 4 go to the
GPU as they are and stay compressed there: a BC3 (DXT5) picture takes a
quarter of the memory it would decoded. Walking through Salgin's town at 3x,
a US pack's pictures took 28 MB instead of 114. A format the GPU does not
sample is decoded as before, and `RG_TEXTURE_PACK_DECODE=1` decodes them all,
to compare. The 2D art's pictures are always decoded: their alpha is halved
and the texels a draw does not show are cleared, which blocks do not allow.

`RG_TEXTURE_DUMP_WHOLE=DIR` writes each such texture the game builds, whole
and in colour, as `TEX0HASH-CLUTHASH-BITS.pam` (RGBA, alpha as the GS's),
to make a pack for the textures the game really uses. The two textures that
differ only by palette get a file each. With "Native renderer" on, as it is by
default, it writes the 3D's only: turn it off for the sprites' too. The disc does not give the list
beforehand: the game builds most of its 8-bit textures in memory from several
pieces, so only what the game draws names them.

xxHash (`xxhash.h`, in `thirdparty/dq8-gfx`) is Yann Collet's, BSD 2-Clause.

## Not yet

Changing the order of the packs from the menu. Movies and render targets are never collected.

## Checking the readers

`tools\texture_pack\check_dds.py` decodes random BC7 blocks of every mode, and
BC1, BC2, BC3 and RGBA files, with the game's reader and with Pillow's, and
compares them; `check_zip.py` does the same for the zip reader against
Python's zipfile. Each wants its checker built first (the command is at the
top of `check_dds.cpp` and `check_zip.cpp`). BC7's partition tables
(`src/bc7_tables.h`) are read out of Pillow's decoder by `bc7_tables.py`.
