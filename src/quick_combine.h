#pragma once

class PS2Runtime;

// Toady from a weapon's own commands. In the item menu, a weapon's list of
// commands (five rows) gets a sixth, "Combine", with the words of the first
// command of Toady's own list. It opens the weapon fusion, which is a state of
// the same menu, with that weapon given to Toady as the first of the two. With
// the menu's game option `quick_combine`, or RG_QUICK_COMBINE=1.
//
// Nothing of the fusion is done here. The sixth row passes for the first of
// Toady's list as it is chosen (MenuSetSelItem's call in
// MenuItemCommandSelectState, 0x2B04E0), so the game loads, checks and opens
// what it does for Toady. Once the fusion waits for its first weapon, its
// update (MenuWeaponCombineUpdate, 0x362920) is told "Feed" was chosen on the
// weapon under the cursor, which is held still until then: a weapon Toady
// refuses is refused in the game's own words. The row is there only with
// Toady in the bag, and dimmed where Toady's own is, or on the weapons it
// never takes. In a battle it is answered as Toady's is: not now.
namespace rg::quickcombine
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

} // namespace rg::quickcombine
