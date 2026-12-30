#pragma once

#include <cstdint>
#include <vector>

// The menus' frames drawn sharp above 1x: pieces of the game's 2D art that
// are plain geometry (bands of one colour along a curve or a line) drawn from
// measures at the internal scale, instead of enlarged as blocks. A piece is
// known by its texels; what is not geometry in it, the wood's grain, comes
// from those same texels as the game hands them over. A texture pack's
// picture of a piece goes before its drawing.
//
// So far: the main menu's ring, the round ends of its buttons, the small gold
// and silver frames, which other menus share, the wooden edge with its corner
// and the save menu's in silver, the hole in it, the two cursor arrows, the
// panels, boxes, tabs and small signs of the other screens, the Factory's edge,
// the menus' round icons, the Revelation Flow's board, the battle's panels and
// the battle's end.
//
// RG_MENU_FRAMES=0/1 over the menu; RG_MENU_FRAMES_TRACE=1 logs the pieces as
// they are drawn. The drawings touch nothing of the game's; while they show,
// src/ui_fit.cpp puts some pieces of its menus in place by a pixel or two.
namespace rg::menuframes
{

// Before the game runs, after rg::texturePack::install().
void installRenderer();

// The menu's "Sharp menu frames".
void setEnabled(bool on);
bool enabled();

// The internal scale in use, each frame; and whether the drawings show: the
// option on, above 1x.
void setScale(uint32_t scale);
uint32_t scale();
bool showing();

// The frame about "Press" and its button, with its arrows, drawn over `picture`: the
// piece `texels`, `width` by `height`, enlarged `scale` times. For the makers
// of the buttons' pictures; nothing where the piece has no such frame. Whether
// the drawings show is the caller's to ask. Any thread.
void drawPressFrame(const uint8_t *texels, uint32_t width, uint32_t height, uint32_t scale,
                    std::vector<uint8_t> &picture);

// The wooden corner's width on the screen over the edge's below it, texel for
// texel: a wide screen's menus put each piece on whole pixels
// (src/ui_fit.cpp), the corner a little wider than the edge, and their gold
// lines missed each other. The corner is drawn that much narrower. `shadow`:
// the shadow's, which the game draws apart, from the same picture.
void setCornerStretch(bool shadow, float stretch);

// The texel at which the frame's line down leaves the Revelation Flow's round
// medal, 14 where nothing is narrowed: whole pixels again (src/ui_fit.cpp).
void setMedalColumn(float column);

// Whether the Revelation Flow's grounds have their drawings, which come with a
// column of texels left out (src/ui_fit.cpp): not in the European sheets, which
// are other texels, nor over a pack's own picture of the whole ground.
bool drawsGrounds();

} // namespace rg::menuframes
