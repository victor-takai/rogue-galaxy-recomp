#pragma once

#include "ps2_runtime.h"

// The Factory (game mode 16, FACTORY.BIN) in the 60 fps mode ("factory" in
// RG_STEP_FIXES).
//
// Everything there counts frames: the floor's step, its menus, its camera.
// They run on the logic frames (rg::timing::logicFrame), the console's 30 a
// second, so every count is the console's. What moves is then drawn between
// two of those steps on the frames in between: the camera, the cursor, the
// part held or dropped, a working machine's pulse, the materials on the
// belts, the menus' widgets. The step always reads the values it left, never
// the ones shown.
namespace rg::factory
{

// After rg::steps::install().
void install(PS2Runtime &runtime);

} // namespace rg::factory
