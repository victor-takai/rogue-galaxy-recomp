#pragma once

// The F1 menu's "Native renderer" switch (settings.ini's native_renderer,
// off unless set; RG_NATIVE_RENDERER=0 or 1 for a run). On, the game is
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
// otherwise the menu's setting at the first call.
bool enabled();

} // namespace rg::nativerenderer
