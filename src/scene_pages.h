#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class PS2Runtime;
namespace dq8::gfx
{
struct RegionRequest;
}

// The texts printed on the scenes, drawn sharp with HD text on, above 1x:
// chapter 9's opening lines, chapter 10's letter, the epilogue, THE END and
// chapter 14's Congratulations!!, in English and in the European text's four
// languages; and the signs in the scenes' art, which are English in all of
// them: chapter 4's EMERGENCY, the fan club's two cards, chapter 5's newscast
// and chapter 15's SYSTEM DELETED.
//
// Each is a page of text on a flat model of the scene's own (a *_en.chr,
// *_fr.chr... beside the scene's others), so the renderer asks for it as it does for a PCSX2
// pack's whole textures (RegionRequest::whole), by PCSX2's hashes; a fan club
// card is a sprite, named as its region. The pages
// are src/scene_pages/*.png, 4 times the size, made by
// tools/typeface/scene_pages.py, congratulations.py and scene_signs.py. The
// cards and the newscast are the disc's own art with words in it: only the
// words, and the newscast's frame and blue plate, are ours, put over the texture's picture (RegionRequest::rgba). A
// texture pack's picture of one goes before ours.
namespace rg::scenepages
{

// After loadELF(): a page is read as its scene asks for its file, seconds
// before it shows.
void install(PS2Runtime &runtime);
// After texturePack::install().
void installRenderer();

// Whether a sprite's palette (as a region's is hashed) is a page's.
bool spritePalette(uint64_t clut);

// Each frame, from the window's thread: the internal resolution in use.
void setScale(uint32_t scale);

// Whether textures of a page's size are to be named and looked up: from the
// first scene with a page of ours on; before it, none are.
bool wanted();
bool sized(uint32_t width, uint32_t height);

// A count that changes when the answers do (the option, the resolution).
uint64_t generation();

// Answers as RegionLookup does.
int lookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba);

} // namespace rg::scenepages
