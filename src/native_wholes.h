#pragma once

#include <cstddef>
#include <cstdint>

#include "gfx/native/native_records.h"

// A texture pack's whole textures (a pack made for PCSX2,
// docs/TEXTURE_PACKS.md) on the native pipeline's 3D: the scenery and the
// characters. What GsTextureCache::wholeReplacement does on the GS path,
// from what the producer holds: a texture's indices, row by row, and its
// palette's colors.
//
// A picture stands for a texture under one palette, so it is kept by both.
// Every function is called under the producer's lock, and costs a check
// while no pack has such a picture.
namespace rg::nativewholes
{
struct Source
{
    dq8::gfx::native::Id texture = 0, palette = 0; // the records
    uint32_t psm = 0;                              // the format the draw reads it in
    uint32_t width = 0, height = 0;                // the size the draw declares (TEX0's)
    const uint8_t *indices = nullptr;              // a byte a texel, rows of heldWidth
    uint32_t heldWidth = 0, heldHeight = 0;
    const uint8_t *colors = nullptr; // RGBA8, in index order
    uint32_t entries = 0;
};

struct Picture
{
    dq8::gfx::native::Id id = 0; // its texture record
    bool nearest = false;        // drawn from its own texels, not filtered
    uint64_t bytes = 0;          // its texels'
};

// Whether a pack that is on has any whole texture.
bool wanted();

// The picture of `source`, its record sent when it is new (numbered by
// `nextTexture`). False: none, or not read yet (the original is drawn).
bool picture(const Source &source, dq8::gfx::native::Id &nextTexture, Picture &out);

// Whether RG_TEXTURE_DUMP_WHOLE=DIR is set, and the texture written there
// the first time it is drawn (as the GS path does when it builds one).
bool dumping();
void dump(const Source &source);

// The renderer let a texture go; true when it was a picture from here.
bool forget(dq8::gfx::native::Id id);

struct Counts
{
    uint64_t drawn = 0, made = 0; // draws from a picture, and pictures sent
};
Counts counts();

// RG_SELFTEST=gs: the names made here against the GS backend's way of
// making them (the blocks read back from the GS's memory).
bool selfTest();

} // namespace rg::nativewholes
