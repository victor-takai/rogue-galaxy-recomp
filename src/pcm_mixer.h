#pragma once

#include "ps2_runtime.h"

// PCMPLAY.IRX (it calls itself pcm_mixer) mixes the game's PCM streams on the
// emulated IOP: each call of its server (sid 0x00123456, function 0x8090)
// adds 2,048 samples, 256 left then 256 right at a time, each scaled by a
// volume and clamped to 16 bits, into a buffer. The game waits for every
// call. On the interpreter the loop takes 19 instructions a sample, about
// 155 us a call on the game's thread, 42 to 60 calls a second: 4 to 5% of
// that thread on a PC (the walk and the battle, 30 fps mode).
//
// This has the loop done in C++ (ps2x::iop::NativeLoop, patch 0058), with
// the samples, registers and instruction count the interpreter would leave,
// only where the module's code is the bytes it stands for.
// PS2X_IOP_NATIVE=0 leaves it to the interpreter; PS2X_IOP_NATIVE_CHECK=1
// runs it both ways and logs what differs.
namespace rg::pcm_mixer
{

// Before the game starts, beside ps2_native_iop::setModules.
void install(PS2Runtime &runtime);

} // namespace rg::pcm_mixer
