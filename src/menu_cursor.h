#pragma once

#include <cstdint>

class PS2Runtime;
struct SDL_Cursor;
struct SDL_Window;

// The mouse's pointer in the game's menus.
//
// Those menus are grids run by one function, MenuGridCursorInput: it reads
// the pad, moves the selection a cell, sounds it, tells the menu, and has a
// callback of the menu's move an arrow to the cell. While the mouse is what
// moved last, a pointer of ours (the system's cursor, so it goes at the
// player's own speed and never waits for a frame) takes the arrow's place,
// the arrow is kept off the screen, and the cell under the pointer is
// selected as it moves: the grid is left one cell short of it and handed the
// direction that takes the last step, so the sound and the menu's own work
// are the game's. The left click is Cross already (its default key); away from
// the cells it does nothing. The wheel scrolls a list longer than its window
// and does nothing else. A click on a tab, or on a member's portrait where that
// changes whose screen it is, opens it; passing over it does nothing. On the
// Revelation Flow's board, which the left stick moves a free cursor over, the
// pointer is that cursor, and the board scrolls with it near the edges.
// A box that asks how many (the Factory's, a shop's, the Item Storage's) takes
// clicks on its two arrows and the wheel. On the Factory's floor the mouse moves
// the place a part goes to. A direction from the keys or a controller gives the
// arrow back.
//
// The Insectron's battle has a cursor of its own (InsectCursorSetInput), given
// the same treatment: its lists by the arrow they place, its board by the
// scene's camera, the directions turned as the camera is. So have the insect
// cages, where the insects themselves are pointed at, and the screen that names
// an insect: its keys, the letters of the name, Switch, and its question.
//
// `menu_pointer_size` (F1 > Settings > Game; RG_MENU_POINTER_SIZE for a run),
// 50 to 150: the pointer's size, in hundredths of a fifteenth of the picture's
// height.
//
// RG_MENU_CURSOR=0 leaves the arrow to the game.
// RG_MENU_CURSOR_TEST="X,Y,READ[,w|c|b];..." puts the pointer at X, Y of the
// game's 512x448 picture from that read of pad 1 on (w: a notch of the wheel
// down there; c: a click, as the tabs see it, without its Cross; b: a right
// click, as the screens in parts do), for a run without a mouse.
// RG_MENU_CURSOR_TRACE=1 logs what it does.
namespace rg::menucursor
{

// After loadELF() and rg::inventory::install().
void install(PS2Runtime &runtime);

// Any thread; the pointer changes at once.
void setSize(int percent);

// The window thread. Whether a menu the pointer works in is up.
bool inMenu(const uint8_t *rdram);
// Whether the wheel is that menu's: no while a page of it reads the pad itself.
bool takesWheel();
// Once a frame, with the pointer in that menu (else `over` false): its place
// in the picture, 0 to 1, whether the mouse is what the player uses, the
// wheel's notches since the last call (down positive) and whether the left and
// the right button went down; `held`: the left one is.
void point(bool over, float x, float y, bool mouseUsed, int wheel, bool click, bool held, bool back);
// The mouse moved outside the menus.
void usedMouse();
// The pointer's picture for a game's picture `height` window pixels high, or
// null while the game's arrow is shown.
SDL_Cursor *cursor(int height);

} // namespace rg::menucursor
