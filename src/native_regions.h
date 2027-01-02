#pragma once

#include "gfx/native/native_records.h"

#include <cstdint>

// The larger pictures of the game's 2D art (the buttons' icons, the Typeface
// letters, a texture pack's regions: src/texture_pack.h) under the native
// pipeline. What the GS backend does at SdlGpuBackend::setRegionReplacements
// for the sprites it draws, this does for the producer's window-space draws:
// each sprite's texture rectangle is identified by the same hashes
// (sdlgpu_region_hash.h), the same makers are asked for a picture of it, and
// one that has it is drawn from that picture alone. The marks the Typeface
// letters put on a glyph's border and shadow copies are read here too, with
// the same rules.
//
// A texture pack's whole textures (a pack made for PCSX2) are
// src/native_wholes.h's.
//
// Every call is the producer's, under its lock.
namespace rg::nativeregions
{

// What a draw samples: an indexed texture with its palette.
struct Source
{
    dq8::gfx::native::Id texture = 0, palette = 0;
    uint32_t width = 0, height = 0; // as the draw names it (TEX0's TW, TH)
    uint32_t psm = 0, cpsm = 0, csm = 0;
    bool clampU = false, clampV = false; // CLAMP's mode is CLAMP (1)
    // What the producer holds of them: an index a texel, RGBA8 a color.
    const uint8_t *indices = nullptr;
    uint32_t heldWidth = 0, heldHeight = 0;
    const uint8_t *colors = nullptr;
    uint32_t entries = 0;
};

// Whether any maker of pictures is there.
bool available();

// Whatever the game sends, from its start: a few of the pictures the runs
// before asked for, asked of the makers ahead of their first draw. `scale` as
// draw's; `boot`: the game draws nothing yet; `nextTexture` as draw's. The
// sheets of the packs with few of them are made here too.
void tick(uint32_t scale, dq8::gfx::native::Id &nextTexture, bool boot = false);

// The makers forgot what they made ahead (the buttons changed): asked of them
// again. Any thread.
void askAgain();

// `draw`: a window-space draw of triangles (its vertices in order, three
// each; a sprite is six) from `source` with texel UVs, in a target of
// `scale` host pixels a game pixel; `frame`: it is the frame itself, the only
// one the pictures go into; `offsetY`: the GS's OFY, in pixels. True when the
// draw was pushed here, in parts; otherwise it is the caller's to push, the
// marked copies put back on their own pixels. `nextTexture` numbers the
// records.
bool draw(dq8::gfx::native::MeshDraw &draw, const Source &source, uint32_t scale, bool frame, float offsetY,
          dq8::gfx::native::Id &nextTexture);

// A sprite made narrower for a wide screen (ui_fit.cpp), which the game drew
// from `left` to `right`; all in sixteenths, from its first corner to its
// second. From a sheet's picture it keeps the columns it showed: with fewer
// pixels than texels the GS would skip the last. Any thread.
struct Narrowed
{
    int32_t width = 0, height = 0; // as it is drawn now
    int32_t u0 = 0, u1 = 0, v0 = 0, v1 = 0;
};
void narrowed(int32_t left, int32_t right, const Narrowed &sprite);

// A 2D draw that draw() was not asked about came.
void other();

// The renderer let a texture go; true when it was a picture from here.
bool forget(dq8::gfx::native::Id id);

// Sprites and triangles drawn from a larger picture, and pictures made.
struct Counts
{
    uint64_t drawn = 0, made = 0;
};
Counts counts();

} // namespace rg::nativeregions
