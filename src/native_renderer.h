#pragma once

// The F1 menu's "Native renderer" switch (settings.ini's native_renderer,
// on unless turned off; RG_NATIVE_RENDERER=0 or 1 for a run). On, the game is
// drawn by the native pipeline, with no GS emulation
// (docs/NATIVE-PIPELINE.md; RG_NATIVE_PIPELINE=0 keeps the GS): the VU1
// programs are computed natively and drawn as GPU meshes
// (RG_VU1_NATIVE=gpu, src/vu1_native.h) and the VU0's matrix program is
// native (RG_VU0_NATIVE, src/vu0_native.cpp), which their variables still
// override; RG_VU1_CLIP_ON_GPU=1 (src/vif1_thread.cpp) works only with it
// on. Off, everything goes through the GS emulation.
//
// graphics.cpp hands the menu's setting over when the menu applies its
// settings, before the game starts. The first read of enabled() keeps it for
// the run, so a change takes effect at the next start, and code that sets
// itself up once (hooks, threads) sees the same answer as code that asks
// every frame.
namespace rg::nativerenderer
{

// The menu's setting (any thread); only reads after it count.
void setPreferred(bool on);

// Whether this run uses the native renderer: RG_NATIVE_RENDERER when set,
// otherwise off when a variable that records the GS emulation or the VU1
// interpreter is set (RG_GS_FRAMELOG, RG_GS_CAPTURE, RG_GS_CENSUS,
// RG_GS_SKIP, RG_VU1_REPLAY, RG_VU1_CAPTURE; logged), otherwise the menu's
// setting at the first call; never after refuse().
bool enabled();

// What enabled() would answer now, without keeping it for the run.
bool wanted();

// The GPU cannot run it (graphics.cpp asks it before the first enabled()):
// this run goes through the GS emulation, whatever was asked for. The saved
// setting stays.
void refuse();
bool refused(); // any thread; the menu says so

} // namespace rg::nativerenderer
