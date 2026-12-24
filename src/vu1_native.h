#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx/native/native_records.h"
#include "runtime/gs/gs_types.h"

// VU1 programs done natively: what a program would kick for a mesh chunk,
// computed from the same VU1 data memory, for docs/NATIVE-RENDERER.md's phase 1.
//
// The game's model programs are composed per draw from pieces in six code
// slots (A at pair 0x64, B 0x12C, C 0x21C, D 0x320, E 0x4C4, F 0x73A). A
// program is recognized by the FNV-1a hash of each piece's code, so no game
// code is kept here. Every piece was read from the code with
// tools/vu1/vudis.py over a recording's coverage and is checked against the
// VU1 with tools/vu1/oracle; see its README.
//
// Done: every program the recordings hold (docs/VU1-NATIVE.md, "Status"):
// the strip programs, composed from a piece per slot (A; B plain or skinned;
// C vertex colors, one color, lit, lit vertex colors, those with four point
// lights; D: none, guard band, guard band and backfaces, each with or
// without the scaled depth and bounds, and the beam's; F scroll, sphere map,
// wave, reflection map, ramp, the beam's), and the programs whose pieces
// draw by themselves (Kind): the outlines, the shadow volumes, the overlay
// sprites, the object setup, the particles and the projected texture. The
// pieces no recording holds (the ramp and swell Fs, the point-light Cs, the
// depth-only affine D, the float-skinning Bs, the untextured float-color D) are written from the code and checked against the interpreter
// only (docs/VU1-NATIVE.md, "Pieces written from the code alone"); their
// program names say "unverified". So are the triangle lists of the backface
// D pieces and of the projected texture, and the shadow skinning's four
// bones. Not done, so left to the VU1 chunk by chunk: clipping (slot E)
// where the GPU does not clip, 87.y & 0x100 in the vertex-color Cs, lists
// not of whole triangles, and the pieces nothing reached.
//
// The arithmetic per vertex is the runtime's (gsNativeMeshPoint in
// runtime/gs/gs_types.h), whichever way a chunk goes out.
namespace rg::vu1native
{

// GSNativeMesh::Header::clips of a program whose slot E draws nothing of a
// triangle with a corner past the far plane (the projected texture's,
// 860dd144), where the others cut it there (1).
constexpr uint32_t kClipsNotFar = 2u;

// How the D piece sets ADC on a strip's vertices.
enum class Cull : uint8_t
{
    None,
    GuardBand,
    GuardBandAndBackface,
};

// What the C piece gives each vertex.
enum class Color : uint8_t
{
    PerVertex, // the vertex's int16 color times the material color
    Material,  // the material color alone
    Lit,       // four directional lights on the normal, and an ambient
    LitVertex, // that, times the vertex's int16 color / 32768 * 256
    LitPointVertex, // LitPoint times the vertex's int16 color (e3bca52a; from the code only)
    LitPoint,  // Lit, and four point lights from quads 44-51 (127ca0b4; from the code only)
};

// What the F piece does to the UVs.
enum class Uv : uint8_t
{
    Plain,     // nothing, unless quad 88.xy scrolls them (declined)
    SphereMap, // replaced by the normal in view space, as (n.xy + 1) / 2
    Reflect,   // replaced by the view vector reflected in the normal, as (r.x + 1) / 2 and (r.z + 1) / 2 (ad209cd3)
    Swell,     // the positions pushed out along the normals, fading with depth (a04c11ce; from the code only)
    Beam,      // the UVs a projection of the position through quads 72-75 (b1d29245)
    Ramp,      // the UVs replaced by ((normal . quads 100-102.x) + 1) / 2, 0 (0594a063; from the code only)
    Wave,      // the UVs stay; each position turned in x and y about (0, quad 84.x) by an angle growing with y (9df36d6a)
};

// What the program draws: the A piece decides (it calls the others).
enum class Kind : uint8_t
{
    Strip,   // triangle strips and lists: A, B, C, D, F (E clips)
    Outline, // the toon outlines: A, B, then C draws the silhouette edges as lines
    Shadow,  // the shadow volumes: A, B, then C extrudes the lit triangles as fans
    Overlay, // the screen sprites over the last object's bounds: B's own entry, its MSCAL
    Base,    // the per-object setup at 0x000: the state packet, matrices and lights into VU1 memory
    Particles, // camera-facing quads, rotated and scaled: A, then D draws them
    Projector, // strips with a projected texture: A, B, F (UVs, color), C transforms and kicks
};

// How the B piece decodes a vertex's position.
enum class Decode : uint8_t
{
    Plain,   // int16 / 32768 times quad 77
    Skinned, // that, then summed over 1, 2 or 4 bones (A's entry into B, 76.z)
};

// A program: the behavior of each of its pieces. identify() composes it from
// the pieces present, so each combination is one Program, alive for good.
struct Program
{
    const char *name;
    Cull cull;
    Color color;
    // The projected z scaled by quad 87.z and capped by quad 1.y, and the
    // vertices' bounds kept in quads 98 (least) and 99 (most).
    bool depthBounds = false;
    Decode decode = Decode::Plain;
    // The most bones the B piece has an entry for (Skinned).
    uint8_t maxBones = 0;
    Kind kind = Kind::Strip;
    Uv uv = Uv::Plain;
    // With depthBounds: the D piece keeps the bounds in quads 98 and 99 (false: only the depth).
    bool bounds = true;
    // The D piece leaves ST as the UV and writes Q = 1 (2feaa9a1); the GPU mesh cannot say so.
    bool affine = false;
    // The color is (128, 128, 128) with the vertex's alpha (the beam's D, 1bd1b5c0).
    bool white = false;
    // B only skins floats the EE uploaded (positions, normals and UVs are not int16); normals too when skinNormals.
    bool rawFloats = false;
    bool skinNormals = true;
    // D reads the colors as floats from the colors section and writes no ST (312d076b).
    bool rawColor = false;
};

// Whether buildMesh can make the program's chunks a GSNativeMesh; if not,
// the GPU path sends buildChunk's packets.
inline bool hasMesh(const Program &program)
{
    return (program.kind == Kind::Strip && !program.affine && !program.rawColor) || program.kind == Kind::Projector;
}

// Whether the program draws in its MSCAL (the overlay sprites) rather than
// in the MSCNTs after it (every other: the MSCAL only ends). Its chunk is
// then the MSCAL's run.
inline bool drawsAtCall(const Program &program)
{
    return program.kind == Kind::Overlay || program.kind == Kind::Base;
}

// The program whose MSCAL enters at `startPC` (in bytes) with `code` (all of
// micro memory) in place, or null. Hashes about 6 KiB: callers cache it per
// code image.
const Program *identify(const uint8_t *code, uint32_t startPC);

// Why the chunk an MSCNT runs (its header at `top`, in quadwords) is left to
// the VU1, or null when it is done natively. `clips`: what draws it clips
// triangles itself (the GPU), so slot E's chunks are done too, for the
// programs with a mesh (hasMesh) only.
const char *declineChunk(const Program &program, const uint8_t *data, uint32_t top, bool clips = false);

// Which of the pieces this file knows the code at `startPC` has, slot by
// slot, for rg_vu1_oracle --inventory: "A F B:plain C:vertex colors D:guard
// band" when all of a program, "A F B:? C:one color D:?" when B and D are
// other pieces.
std::string describePieces(const uint8_t *code, uint32_t startPC);

// What the program leaves in VU1 data memory that a later run, or the EE,
// may read: the bounds in quads 98 and 99 for the programs with
// `depthBounds`. `apply` writes it where the VU1 did not run (skip, gpu);
// `matches` says whether the VU1 left the same (check), from the data
// memory before the run and after it. `decoded`: the chunk's mesh as
// buildMesh just made it from this memory, when it has one; the bounds then
// come from it instead of a second decode.
void applyMemoryEffects(const Program &program, uint8_t *data, uint32_t top,
                        const GSNativeMesh *decoded = nullptr);
bool memoryEffectsMatch(const Program &program, const uint8_t *before, uint32_t top, const uint8_t *after);

// The GS packets the program kicks for that chunk, in order.
void buildChunk(const Program &program, const uint8_t *data, uint32_t top,
                std::vector<std::vector<uint8_t>> &packets);

// The chunk as a mesh: the packets that set the GS state it draws under
// (FOGCOL, PRIM and PRMODE), to go first, and the strip itself, for
// GS::submitNativeMesh. Without `depth` the vertices' depth is left unset
// (-1): the native pipeline's mesh draw never reads it; setDepth fills it
// in later where one goes to the GS after all.
void buildMesh(const Program &program, const uint8_t *data, uint32_t top,
               std::vector<std::vector<uint8_t>> &packets, GSNativeMesh &mesh, bool depth = true);
void setDepth(GSNativeMesh &mesh);

// Pieces kept decoded (src/static_pieces.h). `keepable`: the program's
// vertices come from the piece and the few constants of a KeptKey alone.
// keptStart: the header and the state packets buildMesh would make of a
// piece with the header quad `first`, and the key of what its vertices would
// be made with; it writes the quad at `top`, as the UNPACK would have.
struct KeptKey
{
    uint64_t program;
    float position[4], uv[4], color[4], most[4], normal[4];
    uint32_t flags[4];
};
bool keepable(const Program &program);
// The pieces the GPU has a part in too (RG_GPU_BONES). onGpu: a strip it moves by its bones, gives its
// shine's uvs, or draws as it is with the bounds from its box.
bool onGpu(const Program &program);
bool shines(const Program &program); // its uvs from its normals
bool boned(const Program &program);  // a strip with bones
void shineRows(const uint8_t *data, float rows[2][4]);
constexpr uint32_t kBonesFrom = 768u; // the first quad of the memory the bones are in, to its end
// The piece's positions before its bones, and those, one a vertex; false when they cannot be the GPU's.
// Its normals too, for a shine.
bool readBones(const Program &program, const uint8_t *data, uint32_t top, std::vector<GSNativeMesh::Vertex> &vertices,
               std::vector<dq8::gfx::native::VertexBones> &bones);
// Where one bone's vertices are, before it.
constexpr uint8_t kNoBone = 255u;
struct BoneBox
{
    uint8_t at = 0; // kNoBone: they have none
    float least[3], most[3];
};
// The boxes' corners in object space; the bounds (quads 98 and 99) widened by them. False, and nothing
// written, when one is not in front of the eye.
bool boxCorners(const std::vector<BoneBox> &boxes, const uint8_t *data, std::vector<GSNativeMesh::Vertex> &corners);
bool widenByCorners(const Program &program, const GSNativeMesh::Header &header,
                    const std::vector<GSNativeMesh::Vertex> &corners, uint8_t *data);
// RG_PIECES=check: the vertices as the shader (native_mesh.vert) makes them of a kept piece, for comparison with the
// program's own; how far apart they are at most, relative for the position.
struct MovedApart
{
    float position = 0.0f, uv = 0.0f;
};
MovedApart movedApart(const uint8_t *data, const std::vector<GSNativeMesh::Vertex> &kept,
                      const std::vector<dq8::gfx::native::VertexBones> &bones, bool bySkin, const float (*rows)[4],
                      const std::vector<GSNativeMesh::Vertex> &made);
void keptStart(const Program &program, uint8_t *data, uint32_t top, const uint8_t first[16],
               std::vector<std::vector<uint8_t>> &packets, GSNativeMesh::Header &header, KeptKey &key);

// RG_SELFTEST=vu1simd: the strips' decoding, bounds and depths done four
// lanes at a time (with SSE 4.1) against the scalar copies they replaced, on
// random VU memory under random program shapes, and the four-lane fmin and
// fmax against the C library's. True when every one matches.
bool selfTestSimd();

// RG_VU1_NATIVE, in the game (src/vif1_thread.cpp), for the chunks done
// natively: `check` runs the VU1 as before and compares its packets with the
// native ones; `1` runs the VU1 (its state stays as it was) and sends the
// native packets instead of its own; `skip` sends the native packets without
// running the VU1; `gpu` sends the chunk as a mesh the renderer transforms,
// without running the VU1. Unset or 0: off.
enum class Mode : uint8_t
{
    Off,
    Check,
    Replace,
    Skip,
    Gpu,
};
Mode modeFromEnvironment();

// What the VIF1 thread did with each strip chunk, and in check mode how the
// VU1's packets compare with the native ones (within 1/16 pixel, 16 Z units,
// one color level and 1e-5 of STQ); a line every two seconds, and the first
// few differences in full.
class Monitor
{
public:
    explicit Monitor(Mode mode) : m_mode(mode) {}

    // Counted by the program, not its name: a string built and looked up
    // for every chunk showed in the VIF1 thread's profile.
    void native(const Program &program) { ++m_native[&program]; }
    void declined(const Program &program, const char *reason);
    // What differs (the first of: vertex count, ADC or a register, position,
    // Z, color, UV, STQ, fog), or null when nothing does beyond the tolerance.
    const char *check(const Program &program, const std::vector<std::vector<uint8_t>> &vu,
                      const std::vector<std::vector<uint8_t>> &native);
    // A difference found outside the packets (VU1 memory), counted as check's.
    void noteKind(const Program &program, const char *kind)
    {
        ++m_differ;
        ++m_kinds[std::string(program.name) + ": " + kind];
    }
    // Prints the line when it is due.
    void tick();

private:
    Mode m_mode;
    std::unordered_map<const Program *, uint64_t> m_native;
    uint32_t m_calls = 0u;
    std::map<std::string, uint64_t> m_declined;
    std::map<std::string, uint64_t> m_kinds;
    uint64_t m_checked = 0u;
    uint64_t m_differ = 0u;
    uint32_t m_shown = 0u;
    int64_t m_next = 0;
};

} // namespace rg::vu1native
