#pragma once

class PS2Runtime;

// The title's menu over its movie (TITLE.BIN) in the 60 fps mode ("title" in
// RG_STEP_FIXES).
//
// The menu and its movie (title02) go a step a frame at the game's 30: a
// movie frame, the menu's fades, the cursor's slide, the count to the next
// movie. The steps stay the console's; each is shown over two frames, the
// menu half way to where the step put it on the first and there on the
// second, which draws the same movie frame again. The pads are read once a
// step, as on the console, so no press falls between two. A step whose first
// frame took two vblanks, or that drew something else, has no second.
//
// The other movies of the title (the opening, the promo) have nothing over
// them and keep two vblanks a frame. The title's Load and Options screens
// turn the game's own 60 Hz on.
namespace rg::titlesixty
{

// After overlay::install(), timing::install() and factory::install().
void install(PS2Runtime &runtime);

// The frame being made is one of the two a step is shown over: its flip
// waits one vblank though a movie plays.
bool halfFrame();

} // namespace rg::titlesixty
