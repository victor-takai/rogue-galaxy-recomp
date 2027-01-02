#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "gfx/backends/sdlgpu/sdlgpu_regions.h"

namespace dq8::gfx
{
class SdlGpuBackend;
}

// The game's art at a higher resolution: replacement packs kept on the
// player's machine (made from their own disc or by others, never in the
// repository).
//
// Collecting (RG_TEXTURE_DUMP=DIR, debug\RogueGalaxy-collect.bat): every
// region a UV sprite draws from a texture -- a glyph of the font, a menu
// label drawn as a picture, an icon, a piece of a window -- is written once
// as DIR\TEXELS_CLUT_WxH.png, named by its content (from the
// lookup dq8-gfx asks for each new region, which this file answers), alpha doubled so the GS's 0x80 is opaque.
// The font goes glyph by glyph: its 512x512 texture covers rows of other
// data, whose changes would change a name taken from the whole texture.
//
// Reading (textures\hd, RG_TEXTURE_PACK=DIR): a PNG there by the same name,
// a whole 2 to 8 times larger (tools\texture_pack\make_pack.py writes them),
// is drawn in place of that region above 1x (SdlGpuBackend::
// setRegionReplacements). A pack made for PCSX2 (TEX0HASH-CLUTHASH-BITS.dds)
// replaces whole textures, the scenery's and the characters', through the
// same lookup (RegionRequest::whole); docs/TEXTURE_PACKS.md.
namespace rg::texturePack
{

// Before the game runs.
void install(dq8::gfx::SdlGpuBackend &backend);

// Another maker of region pictures, asked before the packs, after the ones
// added before it or, `ahead`, before them all (the typeface's letters,
// src/typeface_letters.cpp; the buttons' icons ahead of them and the loading
// screen's button after, src/button_glyphs.cpp): `lookup` answers
// kRegionNone for the regions it leaves to the others, `palettes` whether it
// wants the regions drawn with a palette. `yields`: a pack's picture of a
// region goes before this maker's (the buttons' icons). Added once, after
// install(), before the game runs.
void addFirstSource(dq8::gfx::RegionLookup lookup, dq8::gfx::RegionPalettes palettes, bool ahead = false,
                    bool yields = false);

// Whether a pack has a picture of the region, for a maker that yields some of
// its regions only (the typeface's letter icons). Not with a lock held that
// the pack's own lookup may wait for; the renderer's thread.
bool hasPicture(const dq8::gfx::RegionRequest &request);

// The packs found, in the order they are read (a later one over an earlier
// one): `key` names the pack's switch in the settings (texture_pack_KEY),
// `enabled` is where it starts; `ours` is textures/hd-art.zip, the pictures
// that come with the game.
struct PackInfo
{
    std::string key, name;
    size_t regions;
    bool enabled;
    // Of the regions, a PCSX2 pack's whole textures, drawn at any scale; the
    // rest is 2D art, drawn above 1x only.
    size_t wholes;
    bool ours;
};
std::vector<PackInfo> packs();

void setPackEnabled(const std::string &key, bool on);

// Whether the sheet with that palette is one the game draws again and again
// side by side: its picture is shown whole, or a gap is left between two.
bool repeated(uint64_t clut);

// The same makers and packs for the native pipeline, whose sprites the
// backend does not draw (src/native_regions.cpp): whether install() has run,
// whether any wants the regions drawn with a palette (its hash), and the
// answer to one request (RegionLookup). `generation` changes with every
// refresh(), after which the answers may be others.
bool installed();
bool wantsPalette(uint64_t clut);
// Whether a pack has a sheet for that palette (a picture named any_CLUT_WxH:
// a whole picture of the game's, whatever part of it is on the screen), and
// the size of the game's own.
bool sheetSize(uint64_t clut, uint32_t &width, uint32_t &height);
// Whether the sheet's picture has been read and may be drawn now, for who
// draws what only the picture has (the menus' chart past the game's own,
// ui_fit.cpp); asked for when it has not, and kept from then on.
bool sheetReady(uint64_t clut);
// Whether a region of that picture may be drawn from the sheet's as a whole:
// not when it has a file of its own or a pack ignores it, while collecting, or
// while a maker asked before the packs wants that palette (which may change
// without a refresh()). It is then asked about on its own.
bool sheetAnswers(uint64_t texels, uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height);
// The sheet's whole picture, answered as RegionLookup does.
int sheetPicture(uint64_t clut, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba);
// The palettes of the sheets of the packs with few of them (the icons', the
// portraits': shown by one menu or another all through the game, unlike the
// help cards), the smallest first, for the renderer to have before they show.
std::vector<uint64_t> sheetsToMakeAhead();
// The game asks for a file (its name, without the folders): the sheet a pack
// says stands for it (pack.json's "game_files") is read from here on, and the
// next file's with it, not from when it is first drawn. Any thread.
void gameFileRequested(const std::string &name);
// Whether a pack that is on has whole textures (RegionRequest::whole), and a
// count that changes when their answers may: a pack read or switched. The
// icons' and the letters' pictures, which refresh() is for too, are not
// among them.
bool anyWhole();
uint64_t packsGeneration();
int lookupRegion(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba);
uint64_t generation();

// What dq8-gfx kept of the answers goes, so the regions and textures are
// asked about again (a pack switched).
void refresh();

} // namespace rg::texturePack
