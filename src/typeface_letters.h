#pragma once

#include <cstdint>
#include <vector>

#include "ps2_runtime.h"

namespace dq8::gfx
{
class SdlGpuBackend;
}

// The game's Latin letters drawn from a typeface above 1x, instead of its
// glyphs enlarged: each glyph the renderer is about to draw from the font
// sheet is redrawn from a free typeface made to look like the console's
// (thirdparty/fonts: Rogue Letters for the dialogue and menus and Rogue
// Letters Names for the names, drawn after the console's own glyphs, the European
// text's accents with them, and Rogue Letters Digits for the numbers, made
// from Michroma, SIL Open Font License; TeX Gyre Heros for words of the menus' pictures, and Rogue
// Letters Column, Factory, Level, Press, Recorder, Story and Title, made from it and from TeX
// Gyre Termes,
// GUST Font License), at the internal
// resolution, in the glyph's own cell, so the game's layout, widths and
// borders stay. A digit of the menus' pictures is drawn as wide as the
// console's ink less half a pixel (before its strokes' growth), so the gaps
// are even; a Rogue Letters glyph keeps its own width. The "+" of every font is as wide as it
// is tall on the screen, a Widescreen picture's included (setPixelShape).
// The glyphs
// are told apart by their pixels, which the font pages hold when the game
// opens them (ArchiveFindEntryByName); which glyph of the typeface, its
// size and its place come from typeface_table.inc,
// which tools/typeface/make_table.py writes. The menus' own font and the
// digits and words of their pictures are redrawn the same way, known by
// the hashes of their texels the table holds; of the game's symbols, the
// plus-minus, times, middle dot and reference mark, found by their code; and
// the registered mark, a special character drawn from the buttons' picture,
// known as the digits are.
// With the European text the European pages' fonts, the European menu font
// and the digits of each language's pictures are redrawn the same way,
// accents included (the pages' glyphs found by their codes); the words of
// the pictures stay the console's. Glyphs the table leaves out (kana, kanji,
// the arrows and the other symbols) stay the console's.
// RG_TYPEFACE_LETTERS=0/1 over the menu; RG_TYPEFACE_TRACE=1 logs the pages
// read and the glyphs made; RG_TYPEFACE_SHEET=DIR writes every glyph beside
// the console's (docs/DEVELOPMENT.md).
namespace rg::typeface
{

// After loadELF(): reads the font pages as the game opens them.
void install(PS2Runtime &runtime);

// Before the game runs, after rg::texturePack::install(): the glyphs are
// asked for before the packs.
void installRenderer(dq8::gfx::SdlGpuBackend &backend);

void setEnabled(bool on);
bool enabled();
// RG_TYPEFACE_LETTERS holds the letters on or off, whatever the menu says.
bool forced();

// The shape a frame pixel is shown at, width over height (the picture's
// shape over the frame's 512x448), for the "+", whose arms are drawn to come
// out equal on the screen. Each frame, from the window's thread; a new shape
// is taken once it has held for a few frames (a window's edge dragged).
void setPixelShape(double widthOverHeight);

// dq8-gfx's hash of a 256-colour CT32 palette kept in the GS's CSM1 order
// (as a TIM2 and the game's memory hold it).
uint64_t paletteHash256(const uint8_t *clut);

// A picture's palette changed by our own code (button_glyphs redraws the
// loading screen's button in colours of its own): its pieces drawn with
// `changed` are known as those of `original`, the palette the table has.
void notePaletteAlias(uint64_t changed, uint64_t original);

// Art a picture's piece keeps beside its word (the loading screen's button
// beside "Press"), drawn by another maker: `under` holds the piece enlarged
// `scale` times as the game shows it (each texel a block, alpha 0x80
// opaque), `x`, `y` are its place in its picture, `clut` its palette and
// `texels` the piece as the renderer has it (width x height, RGBA); the
// drawer paints what it knows over `under`. Added before the game runs, two at
// most; called on the typeface's own thread.
using KeptArtDrawer = void (*)(uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                               uint32_t scale, const uint8_t *texels, std::vector<uint8_t> &under);
// `state`: what the drawer would paint over a palette's piece now, 0 when
// nothing, or kArtNotKept when more than the option decides it (the controller
// in use): such a piece is drawn anew in each run (picture_cache.h).
constexpr int kArtNotKept = -1;
using KeptArtState = int (*)(uint64_t clut);
void addKeptArtDrawer(KeptArtDrawer drawer, KeptArtState state);
// What a drawer paints has changed: the pieces are drawn again.
void keptArtChanged();

// A piece of a menu's picture another maker draws whole in place of its
// word (the battle's "L3" when a key is shown there): asked for every piece
// of the menus' pictures, on the renderer's thread; true and Typeface
// letters leaves the piece. Set once before the game runs.
// `ahead`: no draw shows the piece yet (dq8::gfx::RegionRequest::ahead).
using PieceClaim = bool (*)(uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height, bool ahead);
void setPieceClaim(PieceClaim claim);

// Every picture made so far is forgotten: what the kept-art drawer paints
// has changed (the controller's buttons). The caller has the renderer ask
// again (rg::texturePack::refresh).
void forgetDrawn();

} // namespace rg::typeface
