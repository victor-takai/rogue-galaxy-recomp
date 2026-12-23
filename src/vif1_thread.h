#pragma once

#include <cstdint>
#include <string>

class PS2Runtime;

// Runs the game's VIF1 DMA lists -- the VU1 microprograms and the GS packets
// they kick -- on a thread of their own, beside the game, as the PS2 runs VU1
// beside the EE.
//
// Rogue Galaxy builds a frame's display list, starts it on VIF1 at the end of
// GfxEndFrame and only waits for it at the start of the next GfxEndFrame, so
// on the console VU1 and the GS draw one frame while the EE computes the
// next. The runtime instead runs the whole list inside sceDmaSend, on the
// game's thread; in heavy scenes that is two thirds of the thread's time.
//
// Here sceDmaSend to VIF1 copies the DMA chain and hands it over. The list's
// closing VIFcode interrupt still reaches the game's own handler, which
// timestamps it (its frame-time measure) and signals the semaphore the next
// GfxEndFrame waits on. Everything else that reaches the GS or VIF1 from the
// game's thread first waits for the lists in flight: the GS functions bound
// to runtime stubs, DMA started through sceDmaSend, and DMA started through
// the registers (via a framework patch, see patches/README.md).
//
// The GS packets the lists make run on one more thread, the GIF stage, in
// order; waiting for the lists in flight waits for them too.
//
// RG_VIF1_THREAD=0 runs the lists on the game's thread, as before;
// RG_GIF_THREAD=0 keeps their GS packets on the VIF1 thread.
namespace rg::vif1
{

// After loadELF(): hooks the game's libdma and libgraph entry points.
void install(PS2Runtime &runtime);

// After PS2Runtime::run() returns, before the runtime goes: runs the lists
// still queued and ends the thread.
void shutdown();

// Waits for the lists in flight, from the game's thread. For tools that
// cut the GS stream at a frame boundary (RG_GS_FRAMELOG): the list GfxEndFrame
// started is otherwise still running at the flip, and where it is cut would
// depend on thread timing. A no-op on the VIF1 thread or without it.
void drainForSnapshot();
// "vif1 busy=NN% gif busy=NN% of wall" over the time since the previous
// call: the share the VIF1 thread spent processing lists (the rest it waited
// for them), and the GIF stage running their GS packets.
// For the stats line, so an F9 mark says which thread was saturated.
std::string busyReport();

// Lists handed over and not yet finished (the stall watch).
bool busy();

// The native pipeline's texture hook, on the game's thread: the producer
// made (or found) a record of `bytes` of a texture level at physical address
// `phys`, which the game's REF upload builder sends. Under RG_TEX_HOLES the
// next list leaves those pixels out (the VIF1 thread withholds them unread).
void noteLevel(uint32_t phys, uint32_t bytes);

// Whether the pieces of models built at load are kept decoded
// (src/static_pieces.h): under the native pipeline, where every mesh goes to
// the producer and none to the GS. Fixed at the first call.
bool keepingPieces();

} // namespace rg::vif1
