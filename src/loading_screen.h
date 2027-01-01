#pragma once

class PS2Runtime;

// The loading screen of a game being started or loaded: the story so far,
// its lines fading in one by one, then "Press X".
//
// A guest thread of its own draws it (LoadingScreenThread, 0x343510:
// LoadingScreenFrame, then GfxEndFrame's flip) while the main thread loads,
// between LoadingScreenStart and LoadingScreenStop (from GameSessionInit).
// Its fades, its bar and its timer count frames, so in the 60 fps mode, where
// every flip waits one vblank, each frame keeps its share of what it moved
// them, half at full rate, and the pad is read every two vblanks
// ("loading" in RG_STEP_FIXES; without it the flip waits two vblanks while
// the screen is up, as for the movies: rg::timing::beforeFlip).
//
// The instant recap (the menu's game option `instant_loading_recap`, or
// RG_INSTANT_RECAP=1) shows every line at once: "Press X" comes as soon as
// the game has loaded.
namespace rg::loading
{

// After loadELF().
void install(PS2Runtime &runtime);

// The loading screen is up.
bool active();
// It takes half steps, a frame a vblank.
bool halfSteps();

void setInstantRecap(bool on);

} // namespace rg::loading
