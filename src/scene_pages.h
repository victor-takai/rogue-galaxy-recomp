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
// languages.
//
// Each is a page of text on a flat model of the scene's own (a *_en.chr,
// *_fr.chr... beside the scene's others), so the renderer asks for it as it does for a PCSX2
// pack's whole textures (RegionRequest::whole), by PCSX2's hashes. The pages
// are src/scene_pages/*.png, 4 times the size, made by
// tools/typeface/scene_pages.py and congratulations.py. A texture pack's
// picture of one goes before ours.
namespace rg::scenepages
{

// After loadELF(): a page is read as its scene asks for its file, seconds
// before it shows.
void install(PS2Runtime &runtime);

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
