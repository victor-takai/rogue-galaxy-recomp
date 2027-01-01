#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// The pictures Sharp menu frames and Typeface letters drew, kept in a file
// between runs. A picture is drawn on a thread after it is first asked for,
// and until then nothing shows in its place (the game's own art with "Native
// renderer" off): with nothing kept, every run would show that again.
//
// The file is drawn-<stamp>.cache, beside settings.ini. The stamp is of the
// sources and the fonts the pictures are drawn from (cmake/drawings_stamp.cmake),
// so a build that draws otherwise starts a file of its own. Made from the
// disc's art: it stays on the player's machine.
//
// RG_PICTURE_CACHE=0 keeps nothing and reads nothing.
namespace rg::pictureCache
{

enum class Maker : uint8_t
{
    Frames,
    Letters,
};

struct Picture
{
    uint32_t width = 0u, height = 0u;
    bool coverage = false;      // a byte a texel, else RGBA
    std::vector<uint8_t> bytes; // none: the maker leaves this one to the game
};

// Reads the file, on a thread of its own. Before the game runs.
void start();

// Any thread. A key is the maker's own, and holds all its picture depends on.
bool has(Maker maker, uint64_t key);
bool find(Maker maker, uint64_t key, Picture &out);
void keep(Maker maker, uint64_t key, uint32_t scale, const Picture &picture);

// Each picture of a maker at a scale, once the file is read (waits for it).
void each(Maker maker, uint32_t scale, const std::function<void(uint64_t key, Picture &&)> &take);

// What was asked of the makers, kept in a file of its own (asked.cache,
// beside the drawings') whatever the build: a build that draws otherwise
// starts with no drawing, and makes these ahead instead of when they show.
struct Asked
{
    uint64_t id = 0u; // the renderer's, of all below
    uint64_t texels = 0u, clut = 0u;
    uint32_t x = 0u, y = 0u, width = 0u, height = 0u;
    uint32_t shown[4] = {}; // the texels the draw shows: left, top, right, bottom
    uint32_t scale = 0u, version = 0u; // the renderer's flags
    std::vector<uint8_t> full; // the region, RGBA
};
void remember(const Asked &asked);
// Those of a scale, in the order they were first asked; false until both files
// are read.
bool remembered(uint32_t scale, std::vector<std::shared_ptr<const Asked>> &out);

// A number the pictures depend on that the game only gives once a menu opens
// (the frames' stretch), kept with the list: the last one noted.
void note(uint32_t name, int value);
// Waits for the file; false when none was noted.
bool noted(uint32_t name, int &value);

// The game's font pages, as it loaded them (fonts.cache): known from the
// start, its letters are made ahead too. The whole list, each time.
struct FontPage
{
    std::string name;                // the game's file
    std::vector<uint8_t> characters; // of each code, as the game's table has them
    std::vector<uint8_t> picture;    // the TIM2
};
std::vector<FontPage> fontPages();
void keepFontPages(const std::vector<FontPage> &pages);

} // namespace rg::pictureCache
