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
// (The menus' pictures' list goes on past them with the battle's analog
// stick, src/button_glyphs.cpp's kStickUp: drawStick's, never draw()'s.)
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
    // A key narrower than a plate's cell at the cell's right end, a texel in,
    // where the plate's own end is: where the game draws the whole cell (the
    // text's is as wide as its key, keyCellWidth), what follows it then sits
    // as near as the console's. Centred otherwise.
    bool keyToRight = false;
};

// The cell's size in texels: 22x22 for a face button, 32x20 for a plate.
int cellWidth(int ps);
int cellHeight(int ps);

// Draws `icon` into `rgba` (cellWidth x cellHeight times `scale`, 1 to 8,
// row by row, straight alpha 0 to 255; the clear background transparent).
// False if the typeface cannot be read, or `icon.ps` is no cell's.
bool draw(const Icon &icon, uint32_t scale, std::vector<uint8_t> &rgba, const Look &look = {});

// A face button as the pictures outside the text have it (the loading
// screen's beside "Press", the menus'): kLoadingCross texels square, the
// button's cell (icon.ps, a face button's) less its first row and column
// (the console's circle there is that cell's, a texel nearer the corner), a
// key drawn in the square. False for a plate's cell.
bool drawLoading(const Icon &icon, uint32_t scale, std::vector<uint8_t> &rgba, const Look &look = {});

// The battle's analog stick (beside "SKIP: L3 button"), up or pressed, in
// the console's drawing: kStickWidth x kStickHeight texels times `scale` (1
// to 8), as draw()'s. Its shapes and tones are measured on the console's
// picture (tools/buttons/fit_stick.py).
constexpr int kStickWidth = 36;
constexpr int kStickHeight = 30;
bool drawStick(bool pressed, uint32_t scale, std::vector<uint8_t> &rgba);

// The Burning Strike's own buttons (chn/common.pac), `side` texels square:
// a face button as the text's, larger (its row's, 34 texels), or with
// `sign` what flies across the screen (64 texels): a controller's letter or
// a key alone. False for the console's own sign, which stays the game's.
bool drawBurning(const Icon &icon, int side, bool sign, uint32_t scale, std::vector<uint8_t> &rgba);
// A keyboard's key (`icon.label`) in the middle of a box `width` by `height`
// texels, as draw()'s; made smaller if the box is smaller than a key.
bool drawKeyIn(const Icon &icon, int width, int height, uint32_t scale, std::vector<uint8_t> &rgba);

// How wide, in texels, a plate's cell showing the key `icon.label` is in the
// text: the key and kKeyRoom at each side, the room it has in a round
// button's cell; a plate's width at most, and that if the keys' font cannot
// be read.
int keyCellWidth(const Icon &icon);

} // namespace rg::buttons::drawn
