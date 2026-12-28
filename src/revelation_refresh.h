#pragma once

class PS2Runtime;

// The main menu's pause as it opens.
//
// The menu's list (MenuTopSelectState) marks Revelation when an item in the
// bag can go on a board, so as it appears, once the boards' data is in, the
// game works every character's board out again (RevelationBoardRefreshMaybe,
// 0x3EAEC0) and looks for such an item (SkillFlowHasLearnableMaybe,
// 0x3E9580). Each cell walks the character's abilities or the whole bag: a
// few milliseconds of the host's time, but some nine vblanks of EE cycles
// (scene_timing.cpp, frameBudget), which the scheduler slept through with the
// picture held for about 150 ms, as on the console.
//
// Both are charged next to nothing while they run. They work the same out;
// only the wait goes. RG_EE_BUDGET=0 charges them whole.
namespace rg::revelation
{

// After loadELF().
void install(PS2Runtime &runtime);

} // namespace rg::revelation
