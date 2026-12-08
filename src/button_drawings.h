#pragma once

#include <cstdint>
#include <vector>

#include "button_glyphs.h"

// The button icons of the game's text drawn at the internal resolution:
// the cells of the buttons' picture (gaiji2.img; src/button_glyphs.cpp),
// a 22x22 face button or a 32x20 plate, drawn from shapes and letters at
// `scale` host pixels a texel instead of enlarged, in the console's design:
// a dark round button or plate with a dark outline, its rim lit from above,
// and the symbol or letters in their colours in a dark edge. Nothing here
// touches the game's memory.
namespace rg::buttons::drawn
{

// A cell's button: the PlayStation's (Cross, Circle, Square, Triangle, L1,
// R1, L2, R2, in Glyphs' order) as `ps`, or what `glyph` shows in its place.
struct Icon
{
    int ps = 0;
    Glyph glyph = Glyph::PlayStation;
    KeyLabel label{};
};

// How it is drawn. The defaults are the console's own: its bevel, its
// stroke widths and its dark edge (thinner strokes and a smooth bevel were
// tried and looked weak beside the game's text).
struct Look
{
    // The rim lit from above (the console's bevel), or flat.
    bool bevel = true;
    // The symbols' and letters' stroke widths, times the console's.
    float weight = 1.0f;
    // The dark edge around symbols and letters, in texels (the console's 1).
    float edge = 1.0f;
};

// The cell's size in texels: 22x22 for a face button, 32x20 for a plate.
int cellWidth(int ps);
int cellHeight(int ps);

// Draws `icon` into `rgba` (cellWidth x cellHeight times `scale`, 1 to 8,
// row by row, straight alpha 0 to 255; the clear background transparent).
// False if the typeface cannot be read.
bool draw(const Icon &icon, uint32_t scale, std::vector<uint8_t> &rgba, const Look &look = {});

// A face button as the pictures outside the text have it (the loading
// screen's beside "Press", the menus'): kLoadingCross texels square, the
// button's cell (icon.ps, a face button's) less its first row and column
// (the console's circle there is that cell's, a texel nearer the corner), a
// key drawn in the square. False for a plate's cell.
bool drawLoading(const Icon &icon, uint32_t scale, std::vector<uint8_t> &rgba, const Look &look = {});

} // namespace rg::buttons::drawn
