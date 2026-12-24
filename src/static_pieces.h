#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "native_producer.h"
#include "vu1_native.h"

class PS2Runtime;
class PS2Memory;

// The pieces a model's meshes are made of: the VIF UNPACKs and MSCNTs the
// game builds once, when the model loads, and names by REF in every frame's
// VIF1 list. Under the native pipeline they are decoded once and their
// vertices stay on the GPU (src/vif1_thread.cpp, drawKept); what the game
// rebuilds each frame goes on as before.
//
// RG_PIECES=0 turns it off; `check` draws every piece as before and compares
// it with the kept one.
namespace rg::pieces
{

enum class Keep : uint8_t { Off, On, Check };
Keep keeping();
// The pieces with bones, with a shine, or that keep their bounds are kept too,
// moved by the GPU (native_mesh.vert); RG_GPU_BONES=0 leaves them out.
bool gpuBones();

// A run's vertices, for one set of the constants they are decoded with.
struct Variant
{
    rg::vu1native::KeptKey key{};
    std::vector<std::vector<GSNativeMesh::Vertex>> pieces;
    std::shared_ptr<const dq8::gfx::native::KeptVertices> kept;
    std::vector<std::vector<dq8::gfx::native::VertexBones>> bones; // with bones the GPU moves
    std::vector<rg::vu1native::BoneBox> boxes;
    bool refused = false; // some piece is not drawn natively
    uint64_t lastUse = 0;
};

// One REF's pieces, as they were built.
struct Kept
{
    uint32_t phys = 0;
    std::vector<uint8_t> bytes;
    struct Piece
    {
        uint32_t header = 0; // its first quadword, in `bytes`
    };
    std::vector<Piece> pieces;
    // The run without the UNPACKs that later ones write over whole: it leaves
    // VU1 data memory and the VIF as the run does.
    std::vector<uint8_t> codes;
    uint32_t quads = 0;         // the most VU1 memory a piece fills, from TOP
    bool colors = false;        // every piece brings a color a vertex
    bool bones = false;         // every piece has its bones and weights (read only with gpuBones)
    bool normals = false;       // and its normals
    // Which side moves its bones, by lists (m_keptCounts.lists): the last one
    // the CPU and the GPU moved it in, the first the GPU may again, and for
    // how many the CPU keeps it after a list both had a part in.
    uint64_t cpuIn = ~0ull, gpuIn = ~0ull, gpuFrom = 0;
    uint32_t hold = 64;
    // The game's thread's: the list its bytes were last compared in.
    uint64_t comparedIn = 0;
    // The VIF1 thread's.
    std::vector<std::unique_ptr<Variant>> variants;
    rg::vu1native::KeptKey asked[4]{}; // wanted before, not kept yet
    uint32_t nextAsked = 0;
};

// The run read from its bytes: only NOP, STCYCL, UNPACK and MSCNT, each piece
// begun by its header and holding all its program reads. False for any other.
// `codes` holds where the pieces go to two buffers in turn, apart.
bool read(Kept &run);

// On the game's thread. `startList` before the finds of a list; `find`: the
// pieces built at load at this address, if the memory still holds them as
// they were built (compared in each list); null when none are there.
void startList(PS2Memory &memory);
std::shared_ptr<Kept> find(PS2Memory &memory, uint32_t address, uint32_t bytes);

// "N runs, M MB held; ..." for the stats line, from the game's thread.
struct Counts
{
    uint64_t runs = 0, bytes = 0, refused = 0, changed = 0;
};
Counts counts();

void install(PS2Runtime &runtime);

// RG_SELFTEST=pieces: runs read or refused, and kept draws against the same
// pieces drawn one by one, on random pieces.
bool selfTest();

} // namespace rg::pieces
