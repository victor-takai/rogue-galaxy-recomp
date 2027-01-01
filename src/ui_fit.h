#pragma once

#include <cstdint>

class PS2Runtime;

// The game's 2D drawn in its 4:3 shape on a wide screen.
//
// The widescreen option widens the scene, and the frame, 512 wide, is shown
// stretched to the window's shape: what the game draws flat over it, laid
// out for a 4:3 screen, comes out as wide. Its drawing goes in groups, each
// opened by DrawListBeginPrim and closed by DrawListEndPrim, and its
// vertices through a few setters (GsPktSetXYZ*, after GsPktSetUV/ST); the
// group's owner, the function that opened it (or the one that asked
// FontDrawText for a text), tells what it is. When a group closes, still in
// guest memory, its vertices are narrowed by 4:3 over the shape shown:
//
// - a menu's frame and a battle's panels about the edge of the frame they were
//   made for, the left or the right one (kPlaced in ui_fit.cpp), a frame's
//   strip along the top continued to the other;
// - the rest of the menus, message windows, captions and screens of their own
//   about the frame's centre, each sprite first cut to the 4:3 frame (with
//   its texture coordinates), so what lay past the frame's edges stays out of
//   the sides, and the scissors they set narrowed with them;
// - what marks a point of the scene (names over heads, each damage number)
//   about its own centre, where it is;
// - the compass's letters each about its own.
//
// The scene, its effects and what the game's own wide mode already narrows
// (gauges, target slots, the minimap, the doors' triangle, status icons) are left as they are. A menu's
// background reaches the sides (see backgroundGroup in ui_fit.cpp); a frame
// without the map (a menu over nothing) has its clear made black, which
// what is left of its sides shows; the transporter menu's map and compass
// come in with its panel, the insects' 3D models with their menus' windows.
//
// The field's minimap and compass sizes hook the same functions on their own
// (hud_size.h); in the transporter menu they stand aside.
//
// The menu's game option `menus`, or RG_UI_FIT=1 (Fitted) and 2 (4:3). With
// the picture no wider than 4:3, nothing is touched.
// RG_UI_FIT_TRACE=1 logs, every two seconds, each owner's groups and where
// their vertices fell; RG_UI_FIT_DUMP=FILE lists the next groups one by one
// once FILE.trigger appears.
namespace rg::uifit
{

// After loadELF() and rg::widescreen::install().
void install(PS2Runtime &runtime);

// The game's menus on a wide screen: fitted to it, in their own shape, their
// frames at its edges; or, a menu that covers the screen, in a 4:3 picture
// (Display > Borders beside it), what is drawn over the scene fitted.
enum class Menus : int
{
    Fitted,
    FourThree,
};
void setMenus(Menus menus);

// A menu shown in a 4:3 picture was drawn in the last frame:
// rg::widescreen::wide() is then false, as in the title.
bool menuInFourThree();

// The shape a frame drawn now is for, as sdlGpuDisplayAspect takes it: 1 wide,
// 0 the 4:3 of Widescreen off or of the opening, 2 a menu or a screen before the
// game kept at 4:3 by the option, whatever Aspect ratio.
int shapeNow();

// The same of the frame the last flip showed, -1 before the first: what the
// presenter asks for each picture (flip_pacing.h, flipShape), since shapeNow()
// already answers for the next to be drawn.
int frameShape();

// The option is on 4:3.
bool menusInFourThree();

// The screens before the game (the title and its load menu, the loading
// screen's story) are fitted too, so rg::widescreen::wide() is true in them;
// false with the menus in 4:3, and in the title overlay's other movies.
bool wideBeforeGame();

// The picture is wide and the transporter menu is up: its map is drawn for
// 4:3, without the game's wide narrowing, and narrowed with the panel.
bool mapForFourThree();

// Where x, of a widget (of the list `list`, its number `id`, its left side at
// `left`), is in the picture: moved as its group is on a wide screen, else x.
// In the frame's pixels, 0 to 512; the game thread, as the next.
float shownX(float x, float left, uint32_t list, uint32_t id);

// The other way, for what is narrowed about the centre.
float frameX(float x);

// The movie on screen is the title's own, the menu's backdrop (title02).
bool titleMovieShown();

} // namespace rg::uifit
