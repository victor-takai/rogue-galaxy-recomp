#pragma once

// The battle's team command panels drawn sharp above 1x, with Typeface
// letters: the four 64x22 panels at the top of the screen in battle (Pick
// Same Target, Fight Separately, Go All-Out, Step Back; battle_menu_fix_b's
// picture) drawn from shapes instead of enlarged as blocks. The shapes are
// fitted to the console's texels, its colours kept
// (tools/typeface/team_command.py writes them to team_command.inc). The
// game draws a panel's 22 texel rows at 27.5 PS2 rows: the shapes are drawn
// squeezed by as much, so they come out as the console shows them. A panel
// is known by its texels, wherever it sits in its picture; the English
// picture's palette only (the European pictures' panels stay the console's).
// Nothing here touches the game's memory.
namespace rg::teamCommand
{

// Before the game runs, after rg::typeface::installRenderer(): the panels
// are asked for after the letters, and a texture pack's picture of one goes
// before the drawing.
void installRenderer();

} // namespace rg::teamCommand
