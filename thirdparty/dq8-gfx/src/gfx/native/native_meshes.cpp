// The native pipeline's mesh draws (Rogue Galaxy: added; the game's
// docs/NATIVE-PIPELINE.md steps 4b and 5a): the frame's MeshDraw records,
// in order, into the targets they name. Depth targets are float, reversed
// (cleared to 0 at their first use in a frame, nearer is greater, as the
// game compares). Nothing of the GS here.

#include "gfx/native/native_pipeline.h"

#include "native_mesh.frag.spv.h"
#include "native_mesh.frag.reads0.spv.h"
#include "native_mesh.frag.reads3.spv.h"
#include "native_mesh.frag.solid.spv.h"
#include "native_mesh.frag.solid.reads0.spv.h"
#include "native_mesh.frag.solid.reads3.spv.h"
#include "native_mesh.frag.dual.spv.h"
#include "native_mesh.frag.dual.reads0.spv.h"
#include "native_mesh.frag.dual.reads3.spv.h"
#include "native_mesh.frag.dual.solid.spv.h"
#include "native_mesh.frag.dual.solid.reads0.spv.h"
#include "native_mesh.frag.dual.solid.reads3.spv.h"
#include "native_mesh.vert.spv.h"
#include "native_mesh.vert.bones.spv.h"
#include "native_mesh.vert.sphere.spv.h"
#include "native_mesh.vert.bones.sphere.spv.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

namespace dq8::gfx::native
{
extern std::atomic<bool> g_movedReady; // native_pipeline.cpp
namespace
{
// A vertex as the mesh shader takes it: the record's own, copied whole.
using GpuVertex = Vertex;
static_assert(offsetof(GpuVertex, position) == 0u && offsetof(GpuVertex, uv) == 12u &&
                  offsetof(GpuVertex, color) == 20u && offsetof(GpuVertex, fog) == 36u && sizeof(GpuVertex) == 40u,
              "tightly packed");
static_assert(std::is_trivially_copyable_v<GpuVertex>);

struct DrawUniforms
{
    float clip[16];
    float viewport[16];
    float target[4];
    float fog[4];
    float depthRow[4];   // reversed depth (w - z) / 2 straight from the position
    float depthLimit[4]; // x: the program's depthMax as this depth (times w); y: 1 when it applies
    float bones[4];      // x: the first row of the draw's palette (the bones' shader alone reads it)
    float color[4];      // of every vertex moved by the GPU
    float sphere[2][4];  // u and v from the normal
};

struct MaterialUniforms
{
    uint32_t mode[4];
    uint32_t test[4];
    float size[4];
    float blend[4];
    float fogColor[4];
    float texa[4];
    uint32_t region[4]; // min u, max u, min v, max v (the GS's CLAMP)
    uint32_t wrap[4];   // u, v: 0 repeat, 1 clamp, 2 region clamp, 3 region repeat
    float alpha[4];     // x: what the source target's alpha is a fraction of, y: what the one written is, z: FBA
};
static_assert(sizeof(DrawUniforms) == 64u * 4u && sizeof(MaterialUniforms) == 36u * 4u,
              "no padding: two calls' uniforms are compared byte for byte");

// One indexed draw call and the state drawMeshes sends with it. Two calls in
// a row with the same state, the second's indices right after the first's,
// draw the same triangles in the same order as one call: drawMeshes sends
// them as one (RG_NATIVE_JOIN_DRAWS).
struct DrawCall
{
    SDL_GPUBuffer *vertexBuffer = nullptr;
    SDL_GPUGraphicsPipeline *pipeline = nullptr;
    bool bones = false, sphere = false;
    bool blendConstant = false; // sets the blend constants to blendFactor (a FIX blend)
    float blendFactor = 0.0f;
    DrawUniforms du{};
    SDL_GPUTextureSamplerBinding bindings[3]{};
    SDL_Rect scissor{};
    MaterialUniforms mu{};
    uint32_t firstIndex = 0, count = 0;
};

bool sameState(const DrawCall &a, const DrawCall &b)
{
    if (a.vertexBuffer != b.vertexBuffer || a.pipeline != b.pipeline || a.blendConstant != b.blendConstant ||
        (a.blendConstant && std::memcmp(&a.blendFactor, &b.blendFactor, sizeof(float)) != 0))
        return false;
    for (int i = 0; i < 3; ++i)
        if (a.bindings[i].texture != b.bindings[i].texture || a.bindings[i].sampler != b.bindings[i].sampler)
            return false;
    return a.scissor.x == b.scissor.x && a.scissor.y == b.scissor.y && a.scissor.w == b.scissor.w &&
           a.scissor.h == b.scissor.h && std::memcmp(&a.du, &b.du, sizeof(a.du)) == 0 &&
           std::memcmp(&a.mu, &b.mu, sizeof(a.mu)) == 0;
}

// RG_NATIVE_JOIN_DRAWS=0: every call sent apart, as before.
bool joinDraws()
{
    static const bool on = [] {
        const char *v = std::getenv("RG_NATIVE_JOIN_DRAWS");
        return !(v && std::strcmp(v, "0") == 0);
    }();
    return on;
}

// a x b x c in double, rounded once: the clip matrix of a model under a
// camera, and the reversed-depth row taken from it before rounding.
// (w - z) / 2 computed in the shader from a float matrix loses most of its
// bits to cancellation (w and z are nearly equal over most of the scene),
// and two meshes on one surface (a wall and the light laid on it, terrain
// layers) then got different depths and fought.
//
// The program's depthScale S multiplies the window depth Z = V22 z/w + V32
// (V the camera's viewport). With d = (1 - z/w) / 2 that is
// d' = S d + (1 - S)(1 + V32 / V22) / 2, the constant times w folded into
// the row. Without it a decal (S = 1.01) tied the surface it lies on and
// lost about half its pixels each frame where the GS has it hundreds of
// units in front.
void clipAndDepth(const float a[16], const float b[16], const float c[16], float clip[16], float depthRow[4],
                  double depthScale, double depthConstant)
{
    double ab[16], abc[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += double(a[i * 4 + k]) * double(b[k * 4 + j]);
            ab[i * 4 + j] = sum;
        }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += ab[i * 4 + k] * double(c[k * 4 + j]);
            abc[i * 4 + j] = sum;
        }
    for (int i = 0; i < 16; ++i)
        clip[i] = float(abc[i]);
    // Row vectors: clip_j = sum_i p_i M[i][j]; w is column 3, z column 2.
    for (int i = 0; i < 4; ++i)
        depthRow[i] = float(depthScale * 0.5 * (abc[i * 4 + 3] - abc[i * 4 + 2]) + depthConstant * abc[i * 4 + 3]);
}

// The pipeline's state as one key: depth compare (3 bits), depth write (1),
// depth used at all (1), color write mask (4), a depth target attached to
// the pass (1), blending (1), its source and destination factors (3 each)
// and op (2), the source alpha from the shader's second output (1), the
// shader with no discard (1), what it reads (2: a texture, nothing, a target).
uint32_t pipelineKey(const Material &m, bool attached, bool dualSource = false, bool solid = false,
                     uint32_t reads = 0u)
{
    const bool depth = m.depthTest != Compare::Always || m.depthWrite;
    uint32_t key = static_cast<uint32_t>(m.depthTest) | (m.depthWrite ? 1u << 3 : 0u) | (depth ? 1u << 4 : 0u) |
                   (static_cast<uint32_t>(m.colorWrite & 0xFu) << 5) | (attached ? 1u << 9 : 0u) |
                   (solid ? 1u << 20 : 0u) | (reads << 21);
    if (m.blending)
        key |= (1u << 10) | (static_cast<uint32_t>(m.srcFactor) << 11) | (static_cast<uint32_t>(m.dstFactor) << 14) |
               (static_cast<uint32_t>(m.blendOp) << 17) | (dualSource ? 1u << 19 : 0u);
    return key;
}

// A vertex's alpha as the shader takes it.
uint8_t vertexAlpha(float a)
{
    return static_cast<uint8_t>(std::clamp(a + 1.0f / 256.0f, 0.0f, 255.0f));
}

// A window-space draw's triangles in runs, in order, for the steps of Over:
// those whose alpha can pass 0x80 (by their vertices', `passes`; or `all`)
// apart from those it cannot, and the former cut where one lies over another
// of its run (a letter over the one before), since a run is drawn whole, one
// step after the other.
struct OverRun
{
    uint32_t first = 0, count = 0; // indices
    bool over = false;
};

template <typename Passes>
const std::vector<OverRun> &overRuns(const MeshDraw &d, bool all, const Passes &passes)
{
    struct Box
    {
        float x0, y0, x1, y1;
        bool operator==(const Box &) const = default;
    };
    static thread_local std::vector<OverRun> runs;
    static thread_local std::vector<Box> boxes; // the open run's, a sprite's two triangles as one
    runs.clear();
    boxes.clear();
    uint32_t sameBox = 0u;
    const std::vector<Vertex> &list = d.vertexList();
    for (uint32_t k = 0; k + 3u <= d.indices.size(); k += 3u)
    {
        const Vertex &a = list[d.indices[k]], &b = list[d.indices[k + 1u]], &c = list[d.indices[k + 2u]];
        const bool over = all || passes(vertexAlpha(std::max({a.color[3], b.color[3], c.color[3]})));
        const Box box{std::min({a.position[0], b.position[0], c.position[0]}),
                      std::min({a.position[1], b.position[1], c.position[1]}),
                      std::max({a.position[0], b.position[0], c.position[0]}),
                      std::max({a.position[1], b.position[1], c.position[1]})};
        bool open = !runs.empty() && runs.back().over == over;
        if (over && open)
        {
            if (sameBox == 1u && boxes.back() == box)
                sameBox = 2u; // the sprite's other half
            else
            {
                sameBox = 1u;
                for (const Box &o : boxes)
                    if (box.x0 < o.x1 && o.x0 < box.x1 && box.y0 < o.y1 && o.y0 < box.y1)
                        open = false;
                if (!open)
                    boxes.clear();
                boxes.push_back(box);
            }
        }
        else if (over)
        {
            boxes.assign(1u, box);
            sameBox = 1u;
        }
        if (open)
            runs.back().count += 3u;
        else
            runs.push_back({k, 3u, over});
    }
    return runs;
}

// Whether a window-space draw with texel UVs takes about one texel a pixel,
// upright, in each of its triangles.
bool texelForPixel(const MeshDraw &d)
{
    const auto near = [](float value, float wanted) { return std::abs(value - wanted) < 0.05f; };
    const std::vector<Vertex> &list = d.vertexList();
    for (size_t k = 0; k + 3u <= d.indices.size(); k += 3u)
    {
        const Vertex &a = list[d.indices[k]], &b = list[d.indices[k + 1u]], &c = list[d.indices[k + 2u]];
        const float x1 = b.position[0] - a.position[0], y1 = b.position[1] - a.position[1];
        const float x2 = c.position[0] - a.position[0], y2 = c.position[1] - a.position[1];
        const float det = x1 * y2 - x2 * y1;
        if (det == 0.0f)
            continue; // covers nothing
        const float u1 = b.uv[0] - a.uv[0], v1 = b.uv[1] - a.uv[1], u2 = c.uv[0] - a.uv[0], v2 = c.uv[1] - a.uv[1];
        if (!near((u1 * y2 - u2 * y1) / det, 1.0f) || !near((u2 * x1 - u1 * x2) / det, 0.0f) ||
            !near((v1 * y2 - v2 * y1) / det, 0.0f) || !near((v2 * x1 - v1 * x2) / det, 1.0f))
            return false;
    }
    return true;
}

SDL_GPUBlendFactor blendFactor(BlendFactor f, bool dualSource)
{
    switch (f)
    {
    case BlendFactor::Zero: return SDL_GPU_BLENDFACTOR_ZERO;
    case BlendFactor::One: return SDL_GPU_BLENDFACTOR_ONE;
    case BlendFactor::SrcAlpha:
        return dualSource ? SDL_GPU_BLENDFACTOR_SRC1_ALPHA : SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    case BlendFactor::InvSrcAlpha:
        return dualSource ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC1_ALPHA : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    case BlendFactor::DstAlpha: return SDL_GPU_BLENDFACTOR_DST_ALPHA;
    case BlendFactor::InvDstAlpha: return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
    case BlendFactor::Fixed: return SDL_GPU_BLENDFACTOR_CONSTANT_COLOR;
    case BlendFactor::InvFixed: return SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR;
    }
    return SDL_GPU_BLENDFACTOR_ONE;
}

SDL_GPUCompareOp compareOp(Compare c)
{
    switch (c)
    {
    case Compare::Always: return SDL_GPU_COMPAREOP_ALWAYS;
    case Compare::Never: return SDL_GPU_COMPAREOP_NEVER;
    case Compare::Less: return SDL_GPU_COMPAREOP_LESS;
    case Compare::LessEqual: return SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    case Compare::Equal: return SDL_GPU_COMPAREOP_EQUAL;
    case Compare::GreaterEqual: return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    case Compare::Greater: return SDL_GPU_COMPAREOP_GREATER;
    case Compare::NotEqual: return SDL_GPU_COMPAREOP_NOT_EQUAL;
    }
    return SDL_GPU_COMPAREOP_ALWAYS;
}

// The largest source alpha a draw can have, by its vertices' largest and its
// texture's, as the shader combines them; by their smallest, the smallest.
uint32_t boundAlpha(const Material &m, bool textured, uint32_t vertex, uint32_t texel)
{
    if (!textured || !m.textureAlpha)
        return vertex;
    switch (m.function)
    {
    case TextureFunction::Modulate: return std::min(vertex * texel / 128u, 255u);
    case TextureFunction::Highlight: return std::min(vertex + texel, 255u);
    default: return texel;
    }
}

// Whether no alpha from `least` to `most` fails the test.
bool alwaysPasses(Compare test, uint32_t ref, uint32_t least, uint32_t most)
{
    switch (test)
    {
    case Compare::Always: return true;
    case Compare::Never: return false;
    case Compare::Less: return most < ref;
    case Compare::LessEqual: return most <= ref;
    case Compare::Equal: return least == ref && most == ref;
    case Compare::GreaterEqual: return least >= ref;
    case Compare::Greater: return least > ref;
    case Compare::NotEqual: return least > ref || most < ref;
    }
    return false;
}

// A window-space rectangle over all of a target's first `width` by `height`
// pixels (the last can be cut, toLastPixel in src/native_producer.cpp).
bool covers(const MeshDraw &d, float width, float height)
{
    if (d.hasModel || d.vertices.size() != 4u || d.indices.size() != 6u || d.material.alphaTest != Compare::Always ||
        d.material.depthTest != Compare::Always || d.material.destinationAlphaTest >= 0 || d.scissor.x0 > 0 ||
        d.scissor.y0 > 0 || float(d.scissor.x1) < width || float(d.scissor.y1) < height)
        return false;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const Vertex &v : d.vertices)
    {
        x0 = std::min(x0, v.position[0]);
        y0 = std::min(y0, v.position[1]);
        x1 = std::max(x1, v.position[0]);
        y1 = std::max(y1, v.position[1]);
    }
    return x0 <= 0.0f && y0 <= 0.0f && x1 >= width - 1.0f && y1 >= height - 1.0f;
}

// The shader's `wrap.z`: how a blend whose factor C (As, or FIX) passes 1.0
// is made. The GS's factors go to 255 / 128; a GPU's stop at 1, and what is
// blended into an 8-bit target is clamped before the blend too.
enum class Over : uint32_t
{
    None,
    // Cs * C in the shader, with Cd whole or gone: exact.
    Weighted,
    // (Cs - Cd) * C + Cd, the usual blend, is Cs * C - Cd * (C - 1) for a C
    // over 1: subtracted in two steps that each stay within 0 and 1, so the
    // GS's clamp comes out of the two. With S = Cs * C:
    Within, // the pixels where C is at most 1, as any draw's
    First,  // the others: Cd = max(0, Cd * (C - 1) - max(0, S - 1))
    Second, // and then Cd = min(1, S) - Cd
    // Added or taken away by an As of at most 1: weighed in the shader too,
    // so one output does. The blend's factor in a second one halves what the
    // GPU draws.
    Added,
};

// DQ8_GFX_GPU_TIMES=1 (the GS backend's, docs/DEVELOPMENT.md): what follows
// in `commands` is timed on the GPU under `what`.
bool gpuTimes()
{
    static const bool on = [] {
        const char *v = std::getenv("DQ8_GFX_GPU_TIMES");
        return v && *v && *v != '0';
    }();
    return on;
}
void timeLabel(SDL_GPUCommandBuffer *commands, const std::string &what)
{
    if (gpuTimes())
        SDL_InsertGPUDebugLabel(commands, what.c_str());
}

bool growBuffer(SDL_GPUDevice *device, SDL_GPUBuffer *&buffer, uint32_t &capacity, uint32_t needed,
                SDL_GPUBufferUsageFlags usage, std::string &error)
{
    if (buffer && capacity >= needed)
        return true;
    if (buffer)
        SDL_ReleaseGPUBuffer(device, buffer);
    uint32_t size = std::max<uint32_t>(capacity, 1u << 20);
    while (size < needed)
        size *= 2u;
    SDL_GPUBufferCreateInfo info{};
    info.usage = usage;
    info.size = size;
    buffer = SDL_CreateGPUBuffer(device, &info);
    capacity = buffer ? size : 0u;
    if (!buffer)
        error = std::string("SDL_CreateGPUBuffer(native meshes): ") + SDL_GetError();
    return buffer != nullptr;
}

// The kept vertices' buffer when first made (10 MiB): a street in view
// is some 80,000.
constexpr uint32_t kKeptVertices = 262144u;

// DQ8_GFX_NO_DUAL_SOURCE=1: as on a device without dual-source blending.
bool noDualSource()
{
    const char *value = std::getenv("DQ8_GFX_NO_DUAL_SOURCE");
    return value && *value && *value != '0';
}
} // namespace

bool Renderer::ensureMeshes(SDL_GPUDevice *device, std::string &error)
{
    if (m_meshFailed)
        return false;
    if (m_meshVertex && m_meshFragments[0][0][0])
        return true;
    m_meshFailed = true; // until made
    if (!(SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_SPIRV))
    {
        error = "no SPIR-V: the native mesh shaders have no other build yet";
        return false;
    }
    SDL_GPUShaderCreateInfo vertexInfo{};
    vertexInfo.code = reinterpret_cast<const uint8_t *>(kNativeMeshVertSpirv);
    vertexInfo.code_size = sizeof(kNativeMeshVertSpirv);
    vertexInfo.entrypoint = "main";
    vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    vertexInfo.num_uniform_buffers = 1u;
    m_meshVertex = SDL_CreateGPUShader(device, &vertexInfo);
    static const struct
    {
        const void *code;
        size_t size;
    } kFragments[2][2][3] = {
        {{{kNativeMeshFragSpirv, sizeof(kNativeMeshFragSpirv)},
          {kNativeMeshReads0FragSpirv, sizeof(kNativeMeshReads0FragSpirv)},
          {kNativeMeshReads3FragSpirv, sizeof(kNativeMeshReads3FragSpirv)}},
         {{kNativeMeshSolidFragSpirv, sizeof(kNativeMeshSolidFragSpirv)},
          {kNativeMeshSolidReads0FragSpirv, sizeof(kNativeMeshSolidReads0FragSpirv)},
          {kNativeMeshSolidReads3FragSpirv, sizeof(kNativeMeshSolidReads3FragSpirv)}}},
        {{{kNativeMeshDualFragSpirv, sizeof(kNativeMeshDualFragSpirv)},
          {kNativeMeshDualReads0FragSpirv, sizeof(kNativeMeshDualReads0FragSpirv)},
          {kNativeMeshDualReads3FragSpirv, sizeof(kNativeMeshDualReads3FragSpirv)}},
         {{kNativeMeshDualSolidFragSpirv, sizeof(kNativeMeshDualSolidFragSpirv)},
          {kNativeMeshDualSolidReads0FragSpirv, sizeof(kNativeMeshDualSolidReads0FragSpirv)},
          {kNativeMeshDualSolidReads3FragSpirv, sizeof(kNativeMeshDualSolidReads3FragSpirv)}}}};
    const auto makeFragments = [&](bool dual) {
        for (int solid = 0; solid < 2; ++solid)
            for (int reads = 0; reads < 3; ++reads)
            {
                SDL_GPUShaderCreateInfo info{};
                info.code = static_cast<const uint8_t *>(kFragments[dual][solid][reads].code);
                info.code_size = kFragments[dual][solid][reads].size;
                info.entrypoint = "main";
                info.format = SDL_GPU_SHADERFORMAT_SPIRV;
                info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
                info.num_samplers = 3u;
                info.num_uniform_buffers = 1u;
                if (!(m_meshFragments[dual][solid][reads] = SDL_CreateGPUShader(device, &info)))
                    return false;
            }
        return true;
    };
    if (!m_meshVertex || !makeFragments(false))
    {
        error = std::string("SDL_CreateGPUShader(native mesh): ") + SDL_GetError();
        return false;
    }
    m_depthFormat = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D,
                                                 SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
                        ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
                        : SDL_GPU_TEXTUREFORMAT_D24_UNORM;
    // A white texel for untextured draws: the shader ignores it, but a
    // sampler binding must be made.
    m_white = createTexture(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1u, 1u, error);
    if (!m_white)
        return false;
    static const Bytes white = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{255, 255, 255, 255});
    m_uploads.push_back({m_white, 1u, 1u, white});
    // Dual-source blending, where a pipeline using it can be made (the
    // device's dualSrcBlend), as the GS backend has it.
    if (!noDualSource())
    {
        Material probe;
        probe.blending = true;
        probe.srcFactor = BlendFactor::SrcAlpha;
        probe.dstFactor = BlendFactor::InvSrcAlpha;
        m_dualSource = makeFragments(true) && meshPipeline(device, pipelineKey(probe, false, true));
        if (!m_dualSource)
            std::fprintf(stderr, "[native-pipeline] no dual-source blending: targets cut alpha at 0x80\n");
    }
    m_moved = movedAsked() && makeMoved(device);
    g_movedReady.store(m_moved, std::memory_order_release);
    m_meshFailed = false;
    return true;
}

bool Renderer::makeMoved(SDL_GPUDevice *device)
{
    static const struct
    {
        const void *code;
        size_t size;
    } kVertex[4] = {{nullptr, 0u},
                    {kNativeMeshBONESVertSpirv, sizeof(kNativeMeshBONESVertSpirv)},
                    {kNativeMeshSPHEREVertSpirv, sizeof(kNativeMeshSPHEREVertSpirv)},
                    {kNativeMeshBONESSPHEREVertSpirv, sizeof(kNativeMeshBONESSPHEREVertSpirv)}};
    Material scenery, blended;
    scenery.depthTest = Compare::GreaterEqual;
    scenery.depthWrite = true;
    blended.depthTest = Compare::GreaterEqual;
    blended.blending = true;
    blended.srcFactor = BlendFactor::SrcAlpha;
    blended.dstFactor = BlendFactor::InvSrcAlpha;
    for (uint32_t which = 1u; which < 4u; ++which)
    {
        SDL_GPUShaderCreateInfo info{};
        info.code = static_cast<const uint8_t *>(kVertex[which].code);
        info.code_size = kVertex[which].size;
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        info.num_uniform_buffers = 1u;
        info.num_storage_buffers = which & 1u;
        if (!(m_movedVertex[which] = SDL_CreateGPUShader(device, &info)) ||
            !meshPipeline(device, pipelineKey(scenery, true, false) | which << 24) ||
            !meshPipeline(device, pipelineKey(blended, true, m_dualSource) | which << 24))
        {
            std::fprintf(stderr, "[native-pipeline] vertices are moved on the CPU: %s\n", SDL_GetError());
            return false;
        }
    }
    return true;
}

bool Renderer::usable(SDL_GPUDevice *device, std::string &error)
{
    const auto refuse = [&](std::string why) {
        error = std::move(why);
        m_uploads.clear(); // the white texel's, released below
        releaseMeshes(device);
        return false;
    };
    const char *none = std::getenv("DQ8_GFX_NO_NATIVE_PIPELINE");
    if (none && *none && *none != '0')
        return refuse("DQ8_GFX_NO_NATIVE_PIPELINE");
    if (std::string why; !ensureMeshes(device, why))
        return refuse(std::move(why));
    if (!SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER))
        return refuse("no RGBA8 colour targets");
    if (!SDL_GPUTextureSupportsFormat(device, m_depthFormat, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
        return refuse("no D32_FLOAT or D24_UNORM depth targets");
    // Without it the game's glow is lost (docs/NATIVE-PIPELINE.md), which
    // the GS emulation keeps. Turned off by the variable, it goes on: that
    // is to see the picture so.
    if (!m_dualSource && !noDualSource())
        return refuse("no dual-source blending");
    // The scenery's, with depth, and the 2D's, blended and without it: by
    // each fragment shader, as the draws take them.
    Material scenery, blended;
    scenery.depthTest = Compare::GreaterEqual;
    scenery.depthWrite = true;
    blended.blending = true;
    blended.srcFactor = BlendFactor::SrcAlpha;
    blended.dstFactor = BlendFactor::InvSrcAlpha;
    for (const bool solid : {false, true})
        for (uint32_t reads = 0u; reads < 3u; ++reads)
            if (!meshPipeline(device, pipelineKey(scenery, true, false, solid, reads)) ||
                !meshPipeline(device, pipelineKey(blended, false, m_dualSource, solid, reads)))
                return refuse(std::string("SDL_CreateGPUGraphicsPipeline(native mesh): ") + SDL_GetError());
    return true;
}

SDL_GPUTexture *Renderer::targetTexture(SDL_GPUDevice *device, Id id, bool depth, uint32_t minW, uint32_t minH,
                                        bool &fresh, std::string &error)
{
    GpuTarget &t = m_gpuTargets[id];
    fresh = false;
    if (t.texture && t.width >= minW && t.height >= minH)
        return t.texture;
    const uint32_t width = std::max(t.width, minW), height = std::max(t.height, minH);
    if (t.texture)
        SDL_ReleaseGPUTexture(device, t.texture);
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = depth ? m_depthFormat : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = depth ? SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET
                       : (SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    t.texture = SDL_CreateGPUTexture(device, &info);
    t.width = t.texture ? width : 0u;
    t.height = t.texture ? height : 0u;
    if (!t.texture)
        error = std::string("SDL_CreateGPUTexture(native target): ") + SDL_GetError();
    fresh = t.texture != nullptr;
    m_wholeAlpha.erase(id);
    return t.texture;
}

SDL_GPUSampler *Renderer::meshSampler(SDL_GPUDevice *device, uint32_t key)
{
    SDL_GPUSampler *&sampler = m_meshSamplers[key & 7u];
    if (sampler)
        return sampler;
    SDL_GPUSamplerCreateInfo info{};
    const bool linear = key & 1u;
    info.min_filter = linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
    info.mag_filter = info.min_filter;
    info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    info.address_mode_u = (key & 2u) ? SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE : SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    info.address_mode_v = (key & 4u) ? SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE : SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler = SDL_CreateGPUSampler(device, &info);
    return sampler;
}

SDL_GPUGraphicsPipeline *Renderer::meshPipeline(SDL_GPUDevice *device, uint32_t key)
{
    if (const auto it = m_meshPipelines.find(key); it != m_meshPipelines.end())
        return it->second;
    const Compare depthTest = static_cast<Compare>(key & 7u);
    const bool depthWrite = (key >> 3) & 1u;
    const bool attached = (key >> 9) & 1u;
    const bool depth = ((key >> 4) & 1u) && attached;

    SDL_GPUColorTargetDescription color{};
    color.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUColorTargetBlendState &b = color.blend_state;
    b.enable_color_write_mask = true;
    b.color_write_mask = static_cast<SDL_GPUColorComponentFlags>((key >> 5) & 0xFu);
    b.enable_blend = (key >> 10) & 1u;
    const bool dualSource = (key >> 19) & 1u;
    b.src_color_blendfactor = blendFactor(static_cast<BlendFactor>((key >> 11) & 7u), dualSource);
    b.dst_color_blendfactor = blendFactor(static_cast<BlendFactor>((key >> 14) & 7u), dualSource);
    const BlendOp op = static_cast<BlendOp>((key >> 17) & 3u);
    b.color_blend_op = op == BlendOp::Subtract          ? SDL_GPU_BLENDOP_SUBTRACT
                       : op == BlendOp::ReverseSubtract ? SDL_GPU_BLENDOP_REVERSE_SUBTRACT
                                                        : SDL_GPU_BLENDOP_ADD;
    // The stored alpha is the source's, as the game's blend leaves it.
    b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

    const uint32_t moved = (key >> 24) & 3u; // by bones (1), uvs from the normal (2)
    SDL_GPUVertexBufferDescription buffers[2]{};
    buffers[0].slot = 0u;
    buffers[0].pitch = sizeof(GpuVertex);
    buffers[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    buffers[1] = buffers[0];
    buffers[1].slot = 1u;
    buffers[1].pitch = sizeof(VertexBones);
    SDL_GPUVertexAttribute attributes[7]{};
    uint32_t used = 4u;
    if (moved & 1u)
    {
        attributes[used++] = {4u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(VertexBones, at)};
        attributes[used++] = {5u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(VertexBones, weight)};
    }
    if (moved & 2u)
        attributes[used++] = {6u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(VertexBones, normal)};
    attributes[0] = {0u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GpuVertex, position)};
    attributes[1] = {1u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GpuVertex, uv)};
    attributes[2] = {2u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(GpuVertex, color)};
    attributes[3] = {3u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, offsetof(GpuVertex, fog)};

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = moved ? m_movedVertex[moved] : m_meshVertex;
    info.fragment_shader = m_meshFragments[dualSource][(key >> 20) & 1u][(key >> 21) & 3u];
    info.vertex_input_state.vertex_buffer_descriptions = buffers;
    info.vertex_input_state.num_vertex_buffers = moved ? 2u : 1u;
    info.vertex_input_state.vertex_attributes = attributes;
    info.vertex_input_state.num_vertex_attributes = used;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; // the producer's indices are already culled
    // Clamped, not clipped, at the far plane: the game's sky sits past it.
    info.rasterizer_state.enable_depth_clip = false;
    info.depth_stencil_state.enable_depth_test = depth;
    info.depth_stencil_state.enable_depth_write = depth && depthWrite;
    info.depth_stencil_state.compare_op = compareOp(depthTest);
    info.target_info.color_target_descriptions = &color;
    info.target_info.num_color_targets = 1u;
    info.target_info.has_depth_stencil_target = attached;
    info.target_info.depth_stencil_format = attached ? m_depthFormat : SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUGraphicsPipeline *pipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
    if (!pipeline)
        std::fprintf(stderr, "[native-pipeline] mesh pipeline %x refused: %s\n", key, SDL_GetError());
    m_meshPipelines.emplace(key, pipeline); // a refusal is kept too: not retried every draw
    return pipeline;
}

bool Renderer::uploadMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error)
{
    m_firstIndex.clear();
    m_maxAlpha.clear();
    m_minAlpha.clear();
    uint64_t vertices = 0u, indices = 0u;
    for (const MeshDraw &d : m_frameMeshes)
    {
        m_firstIndex.push_back(static_cast<uint32_t>(indices));
        vertices += d.vertices.size();
        indices += d.indices.size();
    }
    if (indices == 0u)
        return true;
    // Where the kept vertices are, or go: those not on the GPU yet after the
    // last ones; all of this frame's from the start again when they do not
    // fit, in a larger buffer when the frame's alone do not.
    uint32_t keptFirst = 0u;
    bool keptOver = false;
    for (;;)
    {
        m_keptBase.clear();
        m_keptNew.clear();
        keptFirst = m_keptUsed;
        uint64_t used = m_keptUsed;
        for (const MeshDraw &d : m_frameMeshes)
        {
            uint32_t at = 0u;
            if (d.kept)
            {
                const auto [it, added] = m_keptAt.try_emplace(d.kept->id, static_cast<uint32_t>(used));
                if (added)
                {
                    used += d.kept->vertices.size();
                    m_keptNew.push_back(d.kept.get());
                }
                at = it->second;
            }
            m_keptBase.push_back(at);
        }
        if (used <= m_keptCapacity)
        {
            m_keptUsed = static_cast<uint32_t>(used);
            break;
        }
        const bool alone = keptFirst == 0u;
        m_keptAt.clear();
        m_keptUsed = 0u;
        keptOver = true;
        if (alone)
        {
            const uint64_t needed = std::max<uint64_t>(used, kKeptVertices) * sizeof(GpuVertex);
            if (needed > (1ull << 30))
            {
                error = "native meshes: a frame over 1 GiB of kept vertices";
                return false;
            }
            uint32_t bytes = m_keptCapacity * uint32_t(sizeof(GpuVertex));
            m_keptCapacity = 0u;
            if (!growBuffer(device, m_keptBuffer, bytes, static_cast<uint32_t>(needed), SDL_GPU_BUFFERUSAGE_VERTEX,
                            error))
                return false;
            m_keptCapacity = bytes / uint32_t(sizeof(GpuVertex));
            if (m_moved && !growBuffer(device, m_keptBones, m_keptBonesCapacity, m_keptCapacity * uint32_t(sizeof(VertexBones)),
                            SDL_GPU_BUFFERUSAGE_VERTEX, error))
            {
                m_keptCapacity = 0u;
                return false;
            }
        }
    }
    // What is not uploaded after all is not on the GPU.
    const auto forgetKept = [&] {
        m_keptAt.clear();
        m_keptUsed = 0u;
        return false;
    };
    const uint64_t keptBytes = uint64_t(m_keptUsed - keptFirst) * sizeof(GpuVertex);
    const uint64_t bonesBytes = m_moved ? uint64_t(m_keptUsed - keptFirst) * sizeof(VertexBones) : 0u;
    // The palettes, one for the draws in a row that share it.
    m_paletteAt.clear();
    thread_local std::vector<const BonePalette *> palettes;
    palettes.clear();
    for (const MeshDraw &d : m_frameMeshes)
    {
        if (d.palette && (palettes.empty() || palettes.back() != d.palette.get()))
            palettes.push_back(d.palette.get());
        m_paletteAt.push_back(d.palette ? uint32_t(palettes.size() - 1u) * uint32_t(std::size(d.palette->rows)) : 0u);
    }
    const uint64_t paletteBytes = palettes.size() * sizeof(BonePalette);
    if (paletteBytes != 0u && !growBuffer(device, m_paletteBuffer, m_paletteCapacity, uint32_t(paletteBytes),
                                          SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, error))
        return forgetKept();
    const uint64_t vertexBytes = vertices * sizeof(GpuVertex), indexBytes = indices * sizeof(uint32_t);
    if (vertexBytes + indexBytes + keptBytes + bonesBytes + paletteBytes > (1ull << 31))
    {
        error = "native meshes: a frame over 2 GiB of vertices";
        return forgetKept();
    }
    if (!growBuffer(device, m_vertexBuffer, m_vertexCapacity, static_cast<uint32_t>(std::max<uint64_t>(vertexBytes, 1u)),
                    SDL_GPU_BUFFERUSAGE_VERTEX, error) ||
        !growBuffer(device, m_indexBuffer, m_indexCapacity, static_cast<uint32_t>(indexBytes),
                    SDL_GPU_BUFFERUSAGE_INDEX, error))
        return forgetKept();
    const uint32_t total = static_cast<uint32_t>(vertexBytes + indexBytes + keptBytes + bonesBytes + paletteBytes);
    if (!m_meshTransfer || m_transferCapacity < total)
    {
        if (m_meshTransfer)
            SDL_ReleaseGPUTransferBuffer(device, m_meshTransfer);
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = std::max(total, m_transferCapacity * 2u);
        m_meshTransfer = SDL_CreateGPUTransferBuffer(device, &info);
        m_transferCapacity = m_meshTransfer ? info.size : 0u;
        if (!m_meshTransfer)
        {
            error = std::string("SDL_CreateGPUTransferBuffer(native meshes): ") + SDL_GetError();
            return forgetKept();
        }
    }
    auto *mapped = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(device, m_meshTransfer, true));
    if (!mapped)
    {
        error = std::string("SDL_MapGPUTransferBuffer(native meshes): ") + SDL_GetError();
        return forgetKept();
    }
    auto *v = reinterpret_cast<GpuVertex *>(mapped);
    auto *ix = reinterpret_cast<uint32_t *>(mapped + vertexBytes);
    uint32_t base = 0u; // the draw's first vertex in the buffer
    size_t mesh = 0u;
    for (const MeshDraw &d : m_frameMeshes)
    {
        float maxAlpha = d.kept ? d.keptMaxAlpha : 0.0f, minAlpha = d.kept ? d.keptMinAlpha : 255.0f;
        for (const Vertex &in : d.vertices)
        {
            maxAlpha = std::max(maxAlpha, in.color[3]);
            minAlpha = std::min(minAlpha, in.color[3]);
        }
        // The draw's vertices in one copy, read back while still in the
        // cache; the mapped memory may be write-combined, best written in
        // long runs.
        if (!d.vertices.empty())
            std::memcpy(v, d.vertices.data(), d.vertices.size() * sizeof(GpuVertex));
        v += d.vertices.size();
        m_maxAlpha.push_back(vertexAlpha(maxAlpha));
        m_minAlpha.push_back(vertexAlpha(minAlpha));
        // Indices into the whole buffer, its first vertex added: every draw
        // is drawn from vertex 0, so draws in a row can be one call
        // (drawMeshes).
        const uint32_t *from = d.indices.data();
        const uint32_t first = d.kept ? m_keptBase[mesh] : base;
        ++mesh;
        for (size_t i = 0, n = d.indices.size(); i < n; ++i)
            ix[i] = from[i] + first;
        ix += d.indices.size();
        base += static_cast<uint32_t>(d.vertices.size());
    }
    uint8_t *k = mapped + vertexBytes + indexBytes;
    for (const KeptVertices *kept : m_keptNew)
    {
        std::memcpy(k, kept->vertices.data(), kept->vertices.size() * sizeof(GpuVertex));
        k += kept->vertices.size() * sizeof(GpuVertex);
    }
    for (const KeptVertices *kept : m_keptNew)
    {
        if (!m_moved)
            break;
        const size_t bytes = kept->vertices.size() * sizeof(VertexBones);
        if (kept->bones.size() == kept->vertices.size())
            std::memcpy(k, kept->bones.data(), bytes);
        else
            std::memset(k, 0, bytes);
        k += bytes;
    }
    for (const BonePalette *palette : palettes)
    {
        std::memcpy(k, palette, sizeof(BonePalette));
        k += sizeof(BonePalette);
    }
    SDL_UnmapGPUTransferBuffer(device, m_meshTransfer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTransferBufferLocation source{m_meshTransfer, 0u};
    SDL_GPUBufferRegion destination{m_vertexBuffer, 0u, static_cast<uint32_t>(vertexBytes)};
    if (vertexBytes != 0u)
        SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    source.offset = static_cast<uint32_t>(vertexBytes);
    destination = {m_indexBuffer, 0u, static_cast<uint32_t>(indexBytes)};
    SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    if (keptBytes != 0u)
    {
        // Past what earlier frames read, in the same buffer; started over,
        // another one behind it, which those frames do not read.
        source.offset = static_cast<uint32_t>(vertexBytes + indexBytes);
        destination = {m_keptBuffer, keptFirst * uint32_t(sizeof(GpuVertex)), static_cast<uint32_t>(keptBytes)};
        SDL_UploadToGPUBuffer(copy, &source, &destination, keptOver);
    }
    if (bonesBytes != 0u)
    {
        source.offset = static_cast<uint32_t>(vertexBytes + indexBytes + keptBytes);
        destination = {m_keptBones, keptFirst * uint32_t(sizeof(VertexBones)), static_cast<uint32_t>(bonesBytes)};
        SDL_UploadToGPUBuffer(copy, &source, &destination, keptOver);
    }
    if (paletteBytes != 0u)
    {
        source.offset = static_cast<uint32_t>(vertexBytes + indexBytes + keptBytes + bonesBytes);
        destination = {m_paletteBuffer, 0u, static_cast<uint32_t>(paletteBytes)};
        SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    }
    SDL_EndGPUCopyPass(copy);
    return true;
}

void Renderer::drawMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass,
                          size_t first, size_t last, Id target, bool depthAttached, float targetW, float targetH,
                          uint32_t scale, SDL_GPUTexture *copy, uint32_t copyW, uint32_t copyH)
{
    if (!m_vertexBuffer || !m_indexBuffer)
        return;
    SDL_GPUBuffer *vertexBuffer = nullptr; // the one bound
    const SDL_GPUBufferBinding indexBinding{m_indexBuffer, 0u};
    SDL_BindGPUIndexBuffer(pass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    bool bonesBound = false, paletteBound = false;
    SDL_GPUGraphicsPipeline *bound = nullptr;
    std::string timed; // the last label
    // A call is held back until the next one: one with the same state whose
    // indices come right after its own is drawn by it (sameState). With the
    // GPU timed, a label goes between calls: each is sent at once.
    const bool join = joinDraws() && !gpuTimes();
    DrawCall held;
    bool holding = false;
    const auto send = [&](const DrawCall &c) {
        if (c.vertexBuffer != vertexBuffer)
        {
            const SDL_GPUBufferBinding vertexBinding{vertexBuffer = c.vertexBuffer, 0u};
            SDL_BindGPUVertexBuffers(pass, 0, &vertexBinding, 1);
        }
        if (c.bones && !paletteBound)
        {
            SDL_BindGPUVertexStorageBuffers(pass, 0, &m_paletteBuffer, 1);
            paletteBound = true;
        }
        if ((c.bones || c.sphere) && !bonesBound)
        {
            const SDL_GPUBufferBinding bonesBinding{m_keptBones, 0u};
            SDL_BindGPUVertexBuffers(pass, 1, &bonesBinding, 1);
            bonesBound = true;
        }
        if (c.blendConstant)
            SDL_SetGPUBlendConstants(pass, SDL_FColor{c.blendFactor, c.blendFactor, c.blendFactor, c.blendFactor});
        SDL_PushGPUVertexUniformData(commands, 0, &c.du, sizeof(c.du));
        SDL_BindGPUFragmentSamplers(pass, 0, c.bindings, 3);
        SDL_SetGPUScissor(pass, &c.scissor);
        if (c.pipeline != bound)
        {
            SDL_BindGPUGraphicsPipeline(pass, c.pipeline);
            bound = c.pipeline;
        }
        SDL_PushGPUFragmentUniformData(commands, 0, &c.mu, sizeof(c.mu));
        SDL_DrawGPUIndexedPrimitives(pass, c.count, 1, c.firstIndex, 0, 0);
        ++m_meshCounts.calls;
    };
    const auto queueCall = [&](const DrawCall &c) {
        if (holding && held.firstIndex + held.count == c.firstIndex && sameState(held, c))
        {
            held.count += c.count;
            ++m_meshCounts.joined;
            return;
        }
        if (holding)
            send(held);
        held = c;
        holding = join;
        if (!join)
            send(held);
    };
    for (size_t n = first; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        if (d.indices.empty())
            continue;
        const Camera *camera = nullptr;
        if (const auto it = m_cameras.find(d.camera); d.camera != 0u && it != m_cameras.end())
            camera = &it->second;
        const Material &m = d.material;
        // A 3D draw needs its camera; a window-space one only to map its
        // depth when it tests it. One that only writes depth (test ALWAYS:
        // a clear or the menus' text, with no 3D drawn yet) does without.
        if (d.hasModel ? !camera : (m.depthTest != Compare::Always && !camera))
        {
            ++m_meshCounts.noCamera;
            continue;
        }
        MaterialUniforms mu{};
        mu.texa[0] = m.fixedTextureAlpha;
        mu.texa[1] = m.alphaZeroOnBlack ? 1.0f : 0.0f;
        SDL_GPUTexture *image = m_white, *palette = m_white, *destination = m_white;
        float ownW = 1.0f, ownH = 1.0f;
        uint32_t larger = 1u; // a larger picture's texels to each of the game's, a side
        bool linear = m.linear;
        uint32_t texelAlpha = 0x80u; // the largest the texture has, or a target that does not store it whole
        uint32_t texelLeast = 0u;    // and the smallest
        const bool sourceWhole = m.sourceTarget != 0u && storesWholeAlpha(m.sourceTarget);
        if (sourceWhole)
            texelAlpha = 0xFFu;
        mu.alpha[0] = sourceWhole ? 255.0f : 128.0f;
        if (m.sourceTarget != 0u)
        {
            // A target drawn earlier this frame (or kept from before), read
            // in game pixels: its texture may be larger and is upscaled.
            const float s = float(std::max(scale, 1u));
            if (m.sourceTarget == target)
            {
                // The copy drawFrame took just before (only the run's
                // first draw is given one).
                if (!copy || n != first)
                {
                    ++m_meshCounts.feedback;
                    continue;
                }
                image = palette = copy;
                ownW = float(copyW) / s;
                ownH = float(copyH) / s;
            }
            else if (m.sourceTarget == m_sceneTarget)
            {
                image = palette = m_scene;
                ownW = float(m_sceneWidth) / s;
                ownH = float(m_sceneHeight) / s;
            }
            else
            {
                const auto it = m_gpuTargets.find(m.sourceTarget);
                if (it == m_gpuTargets.end() || !it->second.texture)
                {
                    ++m_meshCounts.sourceNotDrawn;
                    continue;
                }
                image = palette = it->second.texture;
                ownW = float(it->second.width) / s;
                ownH = float(it->second.height) / s;
            }
            mu.mode[0] = 3u;
            mu.mode[1] = static_cast<uint32_t>(m.function);
            mu.mode[2] = m.textureAlpha ? 1u : 0u;
            ++m_meshCounts.fromTarget;
        }
        else if (m.texture != 0u)
        {
            auto it = m_images.find(m.texture);
            if (it != m_images.end())
                it->second.lastDrawn = m_meshCounts.frames;
            if (m.larger != 0u)
                if (const auto picture = m_images.find(m.larger); picture != m_images.end())
                {
                    it = picture;
                    it->second.lastDrawn = m_meshCounts.frames;
                    linear = !m.largerNearest;
                }
            if (it == m_images.end())
            {
                ++m_meshCounts.noTexture;
                continue;
            }
            const Image &img = it->second;
            image = palette = img.texture;
            larger = img.scale;
            ownW = float(img.width) / float(larger);
            ownH = float(img.height) / float(larger);
            texelAlpha = img.maxAlpha;
            texelLeast = img.minAlpha;
            mu.mode[0] = 1u;
            mu.mode[3] = larger > 1u ? larger : 0u;
            if (img.format == PixelFormat::Index8)
            {
                const auto p = m_palettes.find(m.palette ? m.palette : img.palette);
                if (p == m_palettes.end())
                {
                    ++m_meshCounts.noTexture;
                    continue;
                }
                palette = p->second.texture;
                texelAlpha = p->second.maxAlpha;
                texelLeast = p->second.minAlpha;
                mu.mode[0] = 2u;
                mu.mode[3] = p->second.width;
            }
            mu.mode[1] = static_cast<uint32_t>(m.function);
            mu.mode[2] = m.textureAlpha ? 1u : 0u;
        }
        if (m.fixedTextureAlpha >= 0)
        {
            texelAlpha = static_cast<uint32_t>(m.fixedTextureAlpha);
            texelLeast = m.alphaZeroOnBlack ? 0u : texelAlpha;
        }
        if (m.destinationAlphaTest >= 0)
        {
            // The target's alpha, from the copy, at the pixel.
            if (!copy || n != first)
            {
                ++m_meshCounts.feedback;
                continue;
            }
            destination = copy;
            mu.texa[2] = 1.0f + float(m.destinationAlphaTest);
            mu.texa[3] = storesWholeAlpha(target) ? 0.5f : 0.999f; // 0x80, between two of its steps
            ++m_meshCounts.destinationAlpha;
        }
        // The source alpha's bounds. Where no pixel can fail the alpha test,
        // the shader has no discard; where all have 0x80, the usual blend is
        // the source itself, and no blend is made.
        const bool textured = mu.mode[0] != 0u;
        const uint32_t mostAlpha = boundAlpha(m, textured, m_maxAlpha[n], texelAlpha);
        const bool ownAlpha = m.shuffle == ChannelShuffle::None; // not made of another channel
        const uint32_t leastAlpha = ownAlpha ? boundAlpha(m, textured, m_minAlpha[n], texelLeast) : 0u;
        const bool passesAll = m.destinationAlphaTest < 0 &&
                               (m.alphaFail != AlphaFail::Nothing ||
                                alwaysPasses(m.alphaTest, m.alphaRef, leastAlpha, ownAlpha ? mostAlpha : 255u));
        const bool opaque = m.blending && leastAlpha == 0x80u && mostAlpha == 0x80u &&
                            m.srcFactor == BlendFactor::SrcAlpha && m.dstFactor == BlendFactor::InvSrcAlpha &&
                            m.blendOp == BlendOp::Add;
        // A blend weighted past 1 (Over): its C, As or FIX, and how far.
        Over over = Over::None;
        bool split = false;
        if (m.blending)
        {
            const bool bySource = m.srcFactor == BlendFactor::SrcAlpha || m.srcFactor == BlendFactor::InvSrcAlpha ||
                                  m.dstFactor == BlendFactor::SrcAlpha || m.dstFactor == BlendFactor::InvSrcAlpha;
            const bool byFixed = m.srcFactor == BlendFactor::Fixed || m.srcFactor == BlendFactor::InvFixed ||
                                 m.dstFactor == BlendFactor::Fixed || m.dstFactor == BlendFactor::InvFixed;
            if ((bySource && mostAlpha > 0x80u) ||
                (byFixed && m.blendFactor > 0x80u))
            {
                const bool weighted = m.srcFactor == BlendFactor::SrcAlpha || m.srcFactor == BlendFactor::Fixed;
                const bool inverse = m.dstFactor == BlendFactor::InvSrcAlpha || m.dstFactor == BlendFactor::InvFixed;
                if (weighted && (m.dstFactor == BlendFactor::One || m.dstFactor == BlendFactor::Zero))
                    over = Over::Weighted;
                // A model's triangles can lie over each other, which the two
                // steps cannot tell apart: its factor stays clamped.
                else if (weighted && inverse && m.blendOp == BlendOp::Add && !d.hasModel)
                    split = true;
                ++(over != Over::None || split ? m_meshCounts.overOne : m_meshCounts.overOneClamped);
                mu.wrap[3] = byFixed ? 1u + m.blendFactor : 0u;
            }
            else if (m.srcFactor == BlendFactor::SrcAlpha &&
                     (m.dstFactor == BlendFactor::One || m.dstFactor == BlendFactor::Zero))
                over = Over::Added;
        }
        const auto blendsBy = [](const Material &b, BlendFactor f, BlendFactor inverse) {
            return b.blending &&
                   (b.srcFactor == f || b.srcFactor == inverse || b.dstFactor == f || b.dstFactor == inverse);
        };
        // A factor of the target's alpha, stored whole, is A / 0xFF where the
        // GS's is A / 0x80: Cs * Ad goes in twice. Asked before this draw may
        // end a mask below: it blends by the alpha the target still has.
        const bool byTarget =
            storesWholeAlpha(target) && blendsBy(m, BlendFactor::DstAlpha, BlendFactor::InvDstAlpha);
        const bool twice = byTarget && m.srcFactor == BlendFactor::DstAlpha && m.blendOp == BlendOp::Add &&
                           (m.dstFactor == BlendFactor::Zero || m.dstFactor == BlendFactor::One);
        if (byTarget && !twice)
            ++m_meshCounts.alphaMixed;
        // Without dual-source blending, how the target stores the alpha this
        // draw leaves: whole where a mask is made (green into alpha), or
        // passed on over all of the target, by a draw that does not blend by
        // it. The next draw over all of the mask decides again.
        if (!m_dualSource && (m.colorWrite & 0x8u) != 0u)
        {
            const bool factor =
                split || (over == Over::None && blendsBy(m, BlendFactor::SrcAlpha, BlendFactor::InvSrcAlpha));
            const bool shuffled = m.shuffle == ChannelShuffle::GreenToAlpha;
            const bool passed = sourceWhole && m.textureAlpha && m.fixedTextureAlpha < 0;
            auto mask = m_wholeAlpha.find(target);
            if (!factor && (shuffled || (passed && covers(d, targetW, targetH))))
            {
                // Its size: a buffer also drawn as CT16 is declared twice as high.
                if (mask == m_wholeAlpha.end())
                    mask = m_wholeAlpha.emplace(target, std::array<float, 2>{}).first;
                for (const Vertex &v : d.vertices)
                    for (int i = 0; i < 2; ++i)
                        mask->second[i] = std::max(mask->second[i], std::min(v.position[i], i ? targetH : targetW));
            }
            else if (mask != m_wholeAlpha.end() && !passed && covers(d, mask->second[0], mask->second[1]))
            {
                m_wholeAlpha.erase(mask);
                mask = m_wholeAlpha.end();
            }
            if (mask != m_wholeAlpha.end() ? factor : passed)
                ++m_meshCounts.alphaMixed;
        }
        const bool whole = storesWholeAlpha(target);
        mu.test[0] = static_cast<uint32_t>(m.alphaTest);
        mu.test[1] = m.alphaRef;
        mu.test[2] = m.alphaFail == AlphaFail::Nothing ? 1u : 0u;
        mu.test[3] = m.fog ? 1u : 0u;
        mu.size[0] = m.textureWidth ? float(m.textureWidth) : ownW;
        mu.size[1] = m.textureHeight ? float(m.textureHeight) : ownH;
        mu.size[2] = ownW;
        mu.size[3] = ownH;
        mu.blend[0] = m.shuffle == ChannelShuffle::GreenToAlpha ? 1.0f : 0.0f;
        mu.blend[1] = linear ? 1.0f : 0.0f;
        mu.blend[2] = m.clampU ? 1.0f : 0.0f;
        mu.blend[3] = m.clampV ? 1.0f : 0.0f;
        mu.wrap[0] = m.wrapU;
        mu.wrap[1] = m.wrapV;
        if (m.sourceTarget == 0u)
        {
            mu.region[0] = m.regionU[0];
            mu.region[1] = m.regionU[1];
            mu.region[2] = m.regionV[0];
            mu.region[3] = m.regionV[1];
        }
        else if (m.sourceTarget == target)
        {
            // Its own pixels of the copy, which other targets may have grown.
            mu.region[2] = std::max(scale, 1u);
            mu.region[0] = uint32_t(targetW) * mu.region[2];
            mu.region[1] = uint32_t(targetH) * mu.region[2];
        }
        for (int i = 0; i < 3; ++i)
            mu.fogColor[i] = float(d.fogColor[i]) / 255.0f;
        // Texel UVs, unfiltered: read on the game's own pixel grid. A target
        // only near its own size: larger or smaller, each host pixel reads
        // its own place, which keeps the target's detail.
        const bool onGrid = !d.hasModel && (m.texture != 0u || m.sourceTarget != 0u) && !linear && larger == 1u &&
                            m.textureWidth == 1u && (m.sourceTarget == 0u || texelForPixel(d));
        if (onGrid)
            mu.fogColor[3] = float(std::max(scale, 1u));

        DrawUniforms du{};
        if (d.hasModel)
        {
            // The program's depthScale and depthMax (see clipAndDepth). The
            // cap is per vertex, before interpolation, as the program's.
            const double v22 = camera->viewport[10], v32 = camera->viewport[14];
            const bool scaled = d.depthScale != 1.0f && v22 != 0.0;
            const double s = scaled ? double(d.depthScale) : 1.0;
            clipAndDepth(d.model, camera->view, camera->projection, du.clip, du.depthRow, s,
                         scaled ? (1.0 - s) * (1.0 + v32 / v22) * 0.5 : 0.0);
            if (v22 != 0.0 && d.depthMax < 3.0e38f)
            {
                du.depthLimit[0] = float((1.0 - (double(d.depthMax) - v32) / v22) * 0.5);
                du.depthLimit[1] = 1.0f;
            }
            std::memcpy(du.viewport, camera->viewport, sizeof(du.viewport));
        }
        else
        {
            // Window space: x and y are the target's pixels, w is 1. The
            // game's window depth is linear in the projection's z / w
            // (Zgs = V22 * z / w + V32, V the camera's viewport), so the
            // clip z the vertex shader turns into reversed depth is
            // (Zgs - V32) / V22. With no camera yet, the V22 and V32 all the
            // game's cameras have: the clear before the first model must
            // leave the farthest depth behind it.
            for (int i = 0; i < 4; ++i)
                du.clip[i * 5] = du.viewport[i * 5] = 1.0f;
            const bool mapped = camera && camera->viewport[10] != 0.0f;
            const double v22 = mapped ? camera->viewport[10] : -8.34999e6, v32 = mapped ? camera->viewport[14] : 8.35e6;
            du.clip[10] = float(1.0 / v22);
            du.clip[14] = float(-v32 / v22);
            // (w - z) / 2 with w = 1 and z = (Zgs - V32) / V22, in double.
            du.depthRow[2] = float(-0.5 / v22);
            du.depthRow[3] = float(0.5 * (1.0 + v32 / v22));
            ++m_meshCounts.window;
        }
        du.target[0] = targetW;
        du.target[1] = targetH;
        du.target[2] = d.hasModel ? 0.0f : 1.0f; // fog per vertex
        // Half a host pixel, to where the GS samples (native_mesh.frag).
        du.target[3] = 0.5f / float(std::max(scale, 1u));
        std::memcpy(du.fog, d.fog, sizeof(du.fog));
        if (d.palette || d.sphere)
        {
            du.bones[0] = float(m_paletteAt[n]);
            std::memcpy(du.color, d.color, sizeof(du.color));
            std::memcpy(du.sphere, d.sphereRows, sizeof(du.sphere));
        }

        // The state this draw's calls are sent with (send).
        DrawCall call;
        call.vertexBuffer = d.kept ? m_keptBuffer : m_vertexBuffer;
        call.bones = d.palette != nullptr;
        call.sphere = d.sphere;
        if (m.blending && (m.srcFactor == BlendFactor::Fixed || m.srcFactor == BlendFactor::InvFixed ||
                           m.dstFactor == BlendFactor::Fixed || m.dstFactor == BlendFactor::InvFixed))
        {
            call.blendConstant = true;
            call.blendFactor = std::min(float(m.blendFactor) / 128.0f, 1.0f);
        }
        call.du = du;
        const uint32_t samplerKey = (linear ? 1u : 0u) | (m.clampU ? 2u : 0u) | (m.clampV ? 4u : 0u);
        SDL_GPUSampler *sampler = meshSampler(device, samplerKey);
        call.bindings[0] = {image, sampler};
        call.bindings[1] = {palette, sampler};
        call.bindings[2] = {destination, sampler};

        const int32_t sx0 = std::clamp(d.scissor.x0, 0, int32_t(targetW));
        const int32_t sy0 = std::clamp(d.scissor.y0, 0, int32_t(targetH));
        const int32_t sx1 = std::clamp(d.scissor.x1, sx0, int32_t(targetW));
        const int32_t sy1 = std::clamp(d.scissor.y1, sy0, int32_t(targetH));
        const int32_t s = int32_t(std::max(scale, 1u));
        call.scissor = SDL_Rect{sx0 * s, sy0 * s, (sx1 - sx0) * s, (sy1 - sy0) * s};
        // `count` of the draw's indices from `from`, blended as `step` says.
        bool drawn = true;
        const auto draw = [&](uint32_t from, uint32_t count, Over step, int half = 0) {
            Material made = m;
            if (opaque)
                made.blending = false;
            if (half == 1)
                made.colorWrite &= 0x7u; // the second half reads the same alpha
            else if (half == 2)
                made.dstFactor = BlendFactor::One;
            if (step != Over::None && step != Over::Within)
                made.srcFactor = BlendFactor::One;
            if (step == Over::First)
            {
                made.dstFactor = BlendFactor::SrcAlpha; // C - 1
                made.blendOp = BlendOp::ReverseSubtract;
                made.colorWrite &= 0x7u;
                made.depthWrite = false; // the second step's test would meet it
            }
            else if (step == Over::Second)
            {
                made.dstFactor = BlendFactor::One;
                made.blendOp = BlendOp::Subtract;
            }
            // The alpha stored, apart from the blend's factor where both are needed.
            const bool factor = blendsBy(made, BlendFactor::SrcAlpha, BlendFactor::InvSrcAlpha);
            const bool dual = m_dualSource && factor && (made.colorWrite & 0x8u) != 0u;
            mu.alpha[1] = whole && (!factor || dual) ? 255.0f : 128.0f;
            // Where one alpha is both, the blend's factor keeps it.
            mu.alpha[2] = m.alphaTopBit && (!factor || dual) ? 1.0f : 0.0f;
            const bool solid = passesAll && (step == Over::None || step == Over::Weighted || step == Over::Added);
            const uint32_t reads = mu.mode[0] == 0u ? 1u : mu.mode[0] == 3u ? 2u : 0u;
            SDL_GPUGraphicsPipeline *pipeline =
                meshPipeline(device, pipelineKey(made, depthAttached, dual, solid, reads) |
                                         (d.palette ? 1u << 24 : 0u) | (d.sphere ? 2u << 24 : 0u));
            if (!pipeline)
            {
                drawn = false;
                return;
            }
            if (gpuTimes())
            {
                const std::string kind =
                    std::string("native ") + (target == m_sceneTarget ? "scene" : "t" + std::to_string(target)) +
                    (d.hasModel ? " 3d" : " 2d") +
                    (m.blending ? " blend" + std::to_string(int(m.srcFactor)) + "/" + std::to_string(int(m.dstFactor))
                                : std::string(" opaque")) +
                    (m.alphaTest != Compare::Always ? " test" : "") + (m.depthWrite ? " z" : "") +
                    (mu.mode[0] == 2u ? " index" : mu.mode[0] == 3u ? " target" : mu.mode[0] == 1u ? " rgba" : "");
                if (kind != timed)
                    timeLabel(commands, timed = kind);
            }
            mu.wrap[2] = static_cast<uint32_t>(step);
            call.pipeline = pipeline;
            call.mu = mu;
            call.firstIndex = m_firstIndex[n] + from;
            call.count = count;
            queueCall(call);
        };
        const uint32_t total = static_cast<uint32_t>(d.indices.size());
        if (twice)
        {
            draw(0u, total, over, 1);
            draw(0u, total, over, 2);
        }
        else if (!split)
            draw(0u, total, over);
        else
            for (const OverRun &run : overRuns(d, m.blendFactor > 0x80u && mu.wrap[3] != 0u, [&](uint32_t vertex) {
                     return boundAlpha(m, mu.mode[0] != 0u, vertex, texelAlpha) > 0x80u;
                 }))
            {
                draw(run.first, run.count, run.over ? Over::Within : Over::None);
                if (!run.over)
                    continue;
                draw(run.first, run.count, Over::First);
                draw(run.first, run.count, Over::Second);
            }
        ++(drawn ? m_meshCounts.drawn : m_meshCounts.noPipeline);
        m_meshCounts.solid += drawn && passesAll && !split;
        m_meshCounts.opaque += drawn && opaque;
    }
    if (holding)
        send(held);
}

bool Renderer::drawFrame(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, std::string &error)
{
    scale = std::max(scale, 1u);
    // The scene starts each frame cleared (the game's own clears are not
    // records yet); every other target keeps what it holds.
    {
        SDL_GPUColorTargetInfo clear{};
        clear.texture = m_scene;
        clear.load_op = SDL_GPU_LOADOP_CLEAR;
        clear.store_op = SDL_GPU_STOREOP_STORE;
        // An alpha of 0x80, as the target stores it.
        clear.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, m_dualSource ? 128.0f / 255.0f : 1.0f};
        SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &clear, 1, nullptr);
        if (!pass)
        {
            error = std::string("SDL_BeginGPURenderPass(native scene clear): ") + SDL_GetError();
            return false;
        }
        SDL_EndGPURenderPass(pass);
        m_wholeAlpha.erase(m_sceneTarget);
    }
    if (!uploadMeshes(device, commands, error))
        return false;
    // RG_NATIVE_FRAME_DUMP=N: the N-th frame's draws, one line each.
    static const uint64_t dumpFrame = [] {
        const char *v = std::getenv("RG_NATIVE_FRAME_DUMP");
        return v ? std::strtoull(v, nullptr, 10) : 0ull;
    }();
    // Or the frame after build/run/dump-gpu appears (the producer's trigger).
    const bool triggered = std::remove("build/run/dump-gpu") == 0;
    if (triggered)
    {
        std::fprintf(stderr, "[frame-dump] frame %llu (%zu draws)\n", (unsigned long long)m_meshCounts.frames,
                     m_frameMeshes.size());
    }
    if ((dumpFrame != 0u && m_meshCounts.frames == dumpFrame) || triggered)
    {
        m_dumpTargets = true;
        for (size_t n = 0; n < m_frameMeshes.size(); ++n)
        {
            const MeshDraw &d = m_frameMeshes[n];
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            // A model's box is of its corners in the window, in front of the
            // camera or behind it alike; its z the window depth there.
            float z0 = 1e9f, z1 = -1e9f;
            const auto seen = m_cameras.find(d.camera);
            float clip[16]{}, row[4]{};
            const float *vp = nullptr;
            if (d.hasModel && seen != m_cameras.end())
            {
                clipAndDepth(d.model, seen->second.view, seen->second.projection, clip, row, 1.0, 0.0);
                vp = seen->second.viewport;
            }
            for (const Vertex &v : d.vertexList())
            {
                float at[3] = {v.position[0], v.position[1], v.position[2]};
                if (vp)
                {
                    float c4[4];
                    for (int j = 0; j < 4; ++j)
                        c4[j] = at[0] * clip[j] + at[1] * clip[4 + j] + at[2] * clip[8 + j] + clip[12 + j];
                    for (int j = 0; j < 3; ++j)
                        at[j] = c4[j] / c4[3] * vp[j * 5] + vp[12 + j];
                }
                x0 = std::min(x0, at[0]);
                y0 = std::min(y0, at[1]);
                z0 = std::min(z0, at[2]);
                x1 = std::max(x1, at[0]);
                y1 = std::max(y1, at[1]);
                z1 = std::max(z1, at[2]);
            }
            const Material &m = d.material;
            const float *c = d.vertexList().empty() ? nullptr : d.vertexList()[0].color;
            std::fprintf(stderr,
                         "[frame-dump] %4zu target %u depth %u %s src %s%u fn %d tcc %d blend %d/%d/%d fix %u write %x%s "
                         "atest %d/%u ztest %d zw %d tris %zu box %.0f,%.0f-%.0f,%.0f rgba %.0f,%.0f,%.0f,%.0f z %.0f..%.0f fog %.0f cam %u%s\n",
                         n, d.target, d.depthTarget, d.hasModel ? "3d" : "2d", m.sourceTarget ? "target " : "tex ",
                         m.sourceTarget ? m.sourceTarget : m.texture, int(m.function), int(m.textureAlpha),
                         m.blending ? int(m.srcFactor) : -1, int(m.dstFactor), int(m.blendOp), m.blendFactor, m.colorWrite, m.alphaTopBit ? " fba" : "", int(m.alphaTest), m.alphaRef, int(m.depthTest),
                         int(m.depthWrite), d.indices.size() / 3, x0, y0, x1, y1, c ? c[0] : 0.f, c ? c[1] : 0.f,
                         c ? c[2] : 0.f, c ? c[3] : 0.f, z0, z1,
                         d.vertexList().empty() ? 0.f : d.vertexList()[0].fog, d.camera, m.known ? "" : " (unknown)");
        }
    }
    std::vector<Id> depthsCleared;
    const size_t count = m_frameMeshes.size();
    size_t i = 0;
    while (i < count)
    {
        const Id target = m_frameMeshes[i].target;
        size_t j = i;
        Id depthId = 0u;
        while (j < count && m_frameMeshes[j].target == target)
        {
            const Id d = m_frameMeshes[j].depthTarget;
            if (d != 0u && depthId == 0u)
                depthId = d;
            else if (d != 0u && d != depthId)
                ++m_meshCounts.depthMismatch;
            ++j;
        }
        const size_t first = i;
        i = j;
        const auto declared = m_targets.find(target);
        if (declared == m_targets.end() || declared->second.width == 0u || declared->second.height == 0u)
        {
            m_meshCounts.noTarget += j - first;
            continue;
        }
        if (declared->second.format == PixelFormat::Depth32)
        {
            m_meshCounts.depthAsColor += j - first;
            continue;
        }
        const uint32_t gameW = declared->second.width, gameH = declared->second.height;
        const bool scene = target == m_sceneTarget;
        if (!scene)
            m_meshCounts.offscreen += j - first;
        SDL_GPUTexture *color = m_scene;
        uint32_t colorW = m_sceneWidth, colorH = m_sceneHeight;
        bool fresh = false;
        if (!scene)
        {
            color = targetTexture(device, target, false, gameW * scale, gameH * scale, fresh, error);
            if (!color)
                return false;
            colorW = m_gpuTargets[target].width;
            colorH = m_gpuTargets[target].height;
        }
        SDL_GPUColorTargetInfo colorInfo{};
        colorInfo.texture = color;
        colorInfo.load_op = fresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        colorInfo.store_op = SDL_GPU_STOREOP_STORE;
        colorInfo.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 0.0f};
        SDL_GPUDepthStencilTargetInfo depthInfo{};
        if (depthId != 0u)
        {
            bool depthFresh = false;
            depthInfo.texture = targetTexture(device, depthId, true, colorW, colorH, depthFresh, error);
            if (!depthInfo.texture)
                return false;
            const bool firstUse = std::find(depthsCleared.begin(), depthsCleared.end(), depthId) == depthsCleared.end();
            if (firstUse)
                depthsCleared.push_back(depthId);
            depthInfo.load_op = firstUse || depthFresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
            depthInfo.store_op = SDL_GPU_STOREOP_STORE;
            depthInfo.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
            depthInfo.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            depthInfo.clear_depth = 0.0f;
        }
        // A draw that reads the target it draws into (its texels, or its
        // alpha for the destination alpha test) reads a copy taken just
        // before it: the pass ends there, and the next one loads.
        const auto readsTarget = [&](const MeshDraw &d) {
            return d.material.sourceTarget == target || d.material.destinationAlphaTest >= 0;
        };
        size_t a = first;
        while (a < j)
        {
            const bool reads = readsTarget(m_frameMeshes[a]);
            size_t b = a + 1;
            while (b < j && !readsTarget(m_frameMeshes[b]))
                ++b;
            SDL_GPUTexture *copy = nullptr;
            if (reads)
            {
                timeLabel(commands, "native copy");
                bool copyFresh = false;
                copy = targetTexture(device, kFeedbackCopy, false, colorW, colorH, copyFresh, error);
                if (!copy)
                    return false;
                SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(commands);
                SDL_GPUTextureLocation from{}, to{};
                from.texture = color;
                to.texture = copy;
                SDL_CopyGPUTextureToTexture(pass, &from, &to, colorW, colorH, 1, false);
                SDL_EndGPUCopyPass(pass);
                ++m_meshCounts.copies;
            }
            SDL_GPURenderPass *pass =
                SDL_BeginGPURenderPass(commands, &colorInfo, 1, depthId ? &depthInfo : nullptr);
            if (!pass)
            {
                error = std::string("SDL_BeginGPURenderPass(native target): ") + SDL_GetError();
                return false;
            }
            ++m_meshCounts.passes;
            const SDL_GPUViewport viewport{0.0f, 0.0f, float(gameW * scale), float(gameH * scale), 0.0f, 1.0f};
            SDL_SetGPUViewport(pass, &viewport);
            const GpuTarget &copied = m_gpuTargets[kFeedbackCopy]; // its texture may be the larger
            drawMeshes(device, commands, pass, a, b, target, depthId != 0u, float(gameW), float(gameH), scale,
                       copy, copied.width, copied.height);
            SDL_EndGPURenderPass(pass);
            colorInfo.load_op = SDL_GPU_LOADOP_LOAD;
            depthInfo.load_op = SDL_GPU_LOADOP_LOAD;
            a = b;
        }
    }
    timeLabel(commands, "other");
    return true;
}

void Renderer::releaseMeshes(SDL_GPUDevice *device)
{
    for (auto &[key, pipeline] : m_meshPipelines)
        if (pipeline)
            SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
    m_meshPipelines.clear();
    for (SDL_GPUSampler *&sampler : m_meshSamplers)
    {
        if (sampler)
            SDL_ReleaseGPUSampler(device, sampler);
        sampler = nullptr;
    }
    if (m_meshVertex)
        SDL_ReleaseGPUShader(device, m_meshVertex);
    for (auto &dual : m_meshFragments)
        for (auto &solid : dual)
            for (SDL_GPUShader *&shader : solid)
            {
                if (shader)
                    SDL_ReleaseGPUShader(device, shader);
                shader = nullptr;
            }
    for (auto &[id, target] : m_gpuTargets)
        if (target.texture)
            SDL_ReleaseGPUTexture(device, target.texture);
    m_gpuTargets.clear();
    m_wholeAlpha.clear();
    if (m_white)
        SDL_ReleaseGPUTexture(device, m_white);
    if (m_vertexBuffer)
        SDL_ReleaseGPUBuffer(device, m_vertexBuffer);
    if (m_indexBuffer)
        SDL_ReleaseGPUBuffer(device, m_indexBuffer);
    if (m_keptBuffer)
        SDL_ReleaseGPUBuffer(device, m_keptBuffer);
    for (SDL_GPUBuffer **buffer : {&m_keptBones, &m_paletteBuffer})
    {
        if (*buffer)
            SDL_ReleaseGPUBuffer(device, *buffer);
        *buffer = nullptr;
    }
    m_keptBonesCapacity = m_paletteCapacity = 0u;
    m_moved = false;
    g_movedReady.store(false, std::memory_order_release);
    for (SDL_GPUShader *&shader : m_movedVertex)
    {
        if (shader)
            SDL_ReleaseGPUShader(device, shader);
        shader = nullptr;
    }
    m_keptBuffer = nullptr;
    m_keptCapacity = m_keptUsed = 0u;
    m_keptAt.clear();
    if (m_meshTransfer)
        SDL_ReleaseGPUTransferBuffer(device, m_meshTransfer);
    m_meshVertex = nullptr;
    m_dualSource = false;
    m_white = nullptr;
    m_vertexBuffer = m_indexBuffer = nullptr;
    m_meshTransfer = nullptr;
    m_vertexCapacity = m_indexCapacity = m_transferCapacity = 0u;
    m_meshFailed = false;
}
} // namespace dq8::gfx::native
