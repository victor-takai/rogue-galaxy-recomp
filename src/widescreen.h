#pragma once

class PS2Runtime;

// The game drawn for a wide screen, of the window's shape.
//
// The game keeps a wide mode of its own that nothing in this release turns
// on: an aspect mode at 0x481638, set to 1 by the system config's "TVMODE
// WIDE". In it the scene camera takes 9/16 for 3/4 (SceneCameraApplyAspect)
// and the HUD drawn over the scene (gauges, target slots, minimap entries,
// the attack chain, the sprite helpers) narrows its sprites by 3/4, so they
// keep their shape once the picture is widened. Its two readers,
// GetAspectMode and IsWidescreen, answer 1 here while the option is on.
//
// The rest is nemesis2000's PCSX2 patch for SCUS-97490: the compass and the
// insect menus' model previews, which set 3/4 themselves, take 9/16 too; a movie
// made for 16:9, drawn between bars on 4:3, fills the frame from top to
// bottom. Its letterbox fix is not taken: events keep their bars, by which
// the game places their text. Beyond the patch, a 4:3 movie (512x448)
// narrows to keep its shape, with bars at its sides.
//
// The presenter shows the window's shape (4:3 to 32:9) when the menu's
// aspect ratio is Auto (the backend's game wide-screen query), and the
// camera, the compass and the movies take the shape shown (setAspect) for
// the 9/16 of the mode and the patch, so the picture fills the window. The
// HUD's 3/4 is the mode's own, right at 16:9. 2D menus and text are drawn
// for 4:3, and ui_fit.h narrows them; the screens before the game (the title
// overlay's: title, load menu, and the loading screen's recap) too, unless
// the option Menus is on 4:3: then, and in the opening, the picture stays
// 4:3 and the game draws for it.
//
// The menu's game option `widescreen`, or RG_WIDESCREEN=1.
namespace rg::widescreen
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool enable);
bool enabled();

// The option is on and the frame is drawn wide: not in the opening, nor, with
// the option Menus on 4:3, in the screens before the game or in a menu.
bool wide();

// The same, whatever menu is up.
bool wideOutsideMenus();

// The shape the picture is shown at with the option on, width over height
// (16:9 until told); clamped to 4:3..32:9.
void setAspect(float aspect);

// The shape last set.
float aspect();

// That shape is wider than 4:3. Not with Display > Aspect ratio on 4:3 or
// Native, nor in a window no wider than 4:3 under Auto or Stretch: there the
// option does nothing (the battle bench's frames came out the same with it
// on and off, 2026-11-07), and the menu greys it out. wide() does not ask:
// it would change with the window's shape in the middle of a frame (the
// presenting thread sets it), and the wide frame at 4:3 is the game's own.
bool shownWide();

} // namespace rg::widescreen
