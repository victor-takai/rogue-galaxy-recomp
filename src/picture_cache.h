#pragma once

#include <cstdint>
#include <functional>
#include <vector>

// The pictures Sharp menu frames and Typeface letters drew, kept in a file
// between runs. A picture is drawn on a thread after it is first asked for,
// and the game's own shows until then: with nothing kept, every run showed
// each menu's own art for a moment, again.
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

} // namespace rg::pictureCache
