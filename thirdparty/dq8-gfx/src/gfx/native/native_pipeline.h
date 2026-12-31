#pragma once

// The native pipeline (Rogue Galaxy: added; the game's docs/NATIVE-PIPELINE.md).
//
// Producers push records (native_records.h) from any thread, in the order
// the game built them; the renderer drains them on the thread that owns the
// GPU device. So far (step 3a of the plan) the renderer keeps the targets,
// cameras, textures and palettes it is sent, counts how ready the draws are
// for the features (R1-R5), and presents its scene target with the mesh
// draws of the last frame a Present record closed (step 4b). Nothing of the
// GS here.

#include "gfx/native/native_records.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dq8::gfx::native
{
// The switch: the game's native renderer flag, which the game provides as
// `outer`; RG_NATIVE_PIPELINE=0 keeps the pipeline off under it. Decided
// once, at the first enabled() call after setOuterSwitch (the game's
// settings read by then); false until then.
void setOuterSwitch(bool (*outer)());
bool enabled();

// Vertices moved by the GPU (MeshDraw::palette, sphere): asked for before the
// renderer has its device, and ready once it has made what they take, a
// pipeline of each kind included. Never ready on a GPU that refuses one: the
// producer moves them itself. Any thread.
void askMoved();
bool movedAsked();
bool movedReady();

// Any thread. Dropped when the pipeline is off.
void push(Record &&record);
// A mesh draw, moved straight into the queue. Under the same lock the
// pushing thread takes storage for its next draw (takeStorage), if the
// renderer has handed any back.
void push(MeshDraw &&draw);
// A new MeshDraw's vertex and index storage, empty, for the counts it will
// hold: from a draw the renderer is done with when this thread has one of
// the size, else allocated. Allocated on the producer's thread and freed on
// the renderer's, each draw's two vectors cost both threads (most on the
// Steam Deck, whose allocator locks the producer's arena for the free).
// Leaves a vector that already has storage as it is. Any thread.
void takeStorage(std::vector<Vertex> &vertices, std::vector<uint32_t> &indices, size_t vertexCount,
                 size_t indexCount);
// A draw's storage from takeStorage, for a draw that is not pushed after
// all: kept for this thread's next draws, as push would have. Any thread.
void giveBack(std::vector<Vertex> &vertices, std::vector<uint32_t> &indices);

// The host pixels a game pixel of the last frame drawn, 1 before any: for a
// producer whose art depends on it. Any thread.
uint32_t renderScale();

// The formats the GPU samples, a bit each (1 << PixelFormat); 0 until the
// renderer has its device. Any thread.
uint32_t sampledFormats();

// Textures the renderer let go of (its memory budget): a producer that sends
// a texture once and names it by id afterwards drains these and sends them
// again when next used. Any thread.
std::vector<Id> takeEvicted();

// The larger pictures' budget (Texture::scale), the GS backend's. Those drawn
// in the last second are kept past it, so a producer holds new ones back
// from kLargerMost on: their draws have the game's textures.
constexpr uint64_t kLargerBudget = 512ull << 20;
constexpr uint64_t kLargerMost = 640ull << 20;

// Step 7b: depth reads (the game's lens flare tests the sun against the
// scene's depth), answered a frame or two late, without waiting for the GPU.
// The caller asks and takes the last answer for a read in its place: reads
// are told apart by their order since the renderer last took them, and an
// answer is used only for a block of the same target and size. The
// renderer, at each frame it draws, publishes the blocks it copied out of
// its depth for the reads before, and copies out what was asked since.
struct DepthBlock
{
    Id target = 0; // a depth target
    int32_t x = 0, y = 0;
    uint32_t width = 0, height = 0; // in the game's pixels
};
constexpr uint32_t kMaxDepthReads = 4u; // a frame's
constexpr uint32_t kMaxDepthSide = 64u;
// Any thread: the block's depth, reversed (1 nearest, 0 the clear), one
// value a game pixel (the nearest of the pixels it covers), rows in order.
// False when there is no answer for it yet.
bool readDepth(const DepthBlock &block, std::vector<float> &out);

// Step 7c: the game's colour reads (the fade's and the menu's frame
// captures), from what the renderer drew last, or the game has drawn so far
// (`open`), each game pixel the mean of the pixels it covers. The caller opens a read and waits; the renderer's
// owner's presenting thread, which runs beside the game's (step 7d), sees
// colorReadsWaiting and calls Renderer::serveColorReads.
struct ColorRead
{
    Id target = 0;
    Rect rect; // in the target's game pixels
    // With the draws of the frame still open, all pushed before the read:
    // the menu's picture is the scene before the map and the HUD.
    bool open = false;
};
uint32_t beginColorRead(const ColorRead &read);
// Any thread: a read was opened and not answered yet.
bool colorReadsWaiting();
// RGBA8, rows in order, alpha as the game's (0x80 is 1.0). False when the
// renderer could not serve it, or did not within `timeoutMs`.
bool waitColorRead(uint32_t id, std::vector<uint8_t> &rgba, uint32_t timeoutMs);

// A line of the producers' own counts, printed with the renderer's.
void setProducerStats(std::function<std::string()> line);

// The readiness counters, docs/NATIVE-PIPELINE.md's R1-R5, over the mesh
// draws drained.
struct Readiness
{
    uint64_t meshDraws = 0;
    uint64_t cameraAndModel = 0; // R1
    uint64_t objectIdentity = 0; // R2
    uint64_t sceneFloatDepth = 0; // R3
    uint64_t materialKnown = 0;  // R4
    uint64_t normals = 0;        // R5
};

class Renderer
{
public:
    // Whether this device can run the pipeline, asked once before the game
    // starts, while the GS can still be chosen: makes the shaders and a
    // pipeline of each kind every scene needs, and keeps them for the first
    // frame. False with `error` set, nothing kept, when the GPU refuses one.
    // DQ8_GFX_NO_NATIVE_PIPELINE=1 answers false, to try that path.
    bool usable(SDL_GPUDevice *device, std::string &error);
    // Step 7c: answers every colour read waiting, from the targets as the
    // last frame drawn left them, or as the open frame's draws do
    // (ColorRead::open); waits for the GPU. Anything the owner has
    // pending must be submitted first.
    void serveColorReads(SDL_GPUDevice *device);
    // The triggered dump's colour targets, as PPM in build/run/targets
    // (colour, and alpha beside it), the frame after drawFrame asked.
    void dumpTargets(SDL_GPUDevice *device);
    bool dumpPending() const { return m_dumpTargets; }

    // What the presenter shows: the scene target, recorded into `commands`.
    // False with `error` set when the GPU refused.
    struct Frame
    {
        SDL_GPUTexture *texture = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t number = 0; // its Present's
    };
    bool render(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, Frame &out,
                std::string &error);

    // The window since the last call: records by kind, textures held, and R1-R5.
    std::string statsLine();

    void release(SDL_GPUDevice *device);

private:
    struct Image
    {
        SDL_GPUTexture *texture = nullptr;
        PixelFormat format = PixelFormat::Rgba8;
        uint32_t width = 0;
        uint32_t height = 0;
        Id palette = 0;
        uint64_t bytes = 0;
        uint8_t maxAlpha = 255u; // the largest of its texels' (an Index8's are its palette's)
        uint8_t minAlpha = 0u;   // and the smallest
        uint64_t lastDrawn = 0u; // the frame (MeshCounts::frames) that last drew it
        uint32_t scale = 1u;     // Texture::scale
        bool kept = false;       // Texture::kept
    };
    struct PendingUpload
    {
        SDL_GPUTexture *texture = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        Bytes bytes;
        Id larger = 0; // of a larger picture, its id: the draws do without it if it cannot be sent
    };

    // Every record pushed so far.
    void takeRecords(SDL_GPUDevice *device);
    void apply(SDL_GPUDevice *device, Record &record, std::string &error);
    // The draws since the last Present, when some go into one of `targets`:
    // returns the scene as it was, for the caller to put back and release.
    SDL_GPUTexture *drawOpenFrame(SDL_GPUDevice *device, const std::vector<Id> &targets);
    void copyScene(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *from, SDL_GPUTexture *to);
    void count(const MeshDraw &draw);
    // The storage of a frame's draws the renderer is done with, kept for the
    // producers (keepStorage), and handed to them once a render (giveStorage).
    void keepStorage(std::vector<MeshDraw> &draws);
    void giveStorage();
    SDL_GPUTexture *createTexture(SDL_GPUDevice *device, SDL_GPUTextureFormat format, uint32_t width,
                                  uint32_t height, std::string &error);
    bool upload(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error);
    bool send(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const PendingUpload *uploads, size_t count,
              std::string &error);
    bool ensureView(SDL_GPUDevice *device, std::string &error);
    void drawView(SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass);
    void evict(SDL_GPUDevice *device);
    void letGo(SDL_GPUDevice *device, std::unordered_map<Id, Image>::iterator image);

    // Step 4b's mesh draws (native_meshes.cpp): the frame's draws into the
    // scene target, with a depth target of its own.
    bool ensureMeshes(SDL_GPUDevice *device, std::string &error);
    SDL_GPUGraphicsPipeline *meshPipeline(SDL_GPUDevice *device, uint32_t key);
    SDL_GPUSampler *meshSampler(SDL_GPUDevice *device, uint32_t key);
    bool uploadMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error);
    // The frame's draws in order, a render pass per run of draws into one
    // target (step 5a).
    bool drawFrame(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, std::string &error);
    void drawMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass, size_t first,
                    size_t last, Id target, bool depthAttached, float targetW, float targetH, uint32_t scale,
                    SDL_GPUTexture *copy, uint32_t copyW, uint32_t copyH);
    // m_gpuTargets' key for the copy a draw reading its own target reads.
    static constexpr Id kFeedbackCopy = 0xFFFFFFFFu;
    // A target's GPU texture (color, or depth), at least `minW` by `minH`
    // pixels: kept across frames, grown (and so cleared) when too small.
    SDL_GPUTexture *targetTexture(SDL_GPUDevice *device, Id id, bool depth, uint32_t minW, uint32_t minH,
                                  bool &fresh, std::string &error);
    void releaseMeshes(SDL_GPUDevice *device);
    // Step 7b: publishes the depth blocks the GPU copied out, and copies out
    // the ones asked since (from the last frame drawn, before this one's
    // draws), in a command buffer of its own.
    void serveDepth(SDL_GPUDevice *device);
    void releaseDepth(SDL_GPUDevice *device);
    struct MeshCounts
    {
        uint64_t drawn = 0, offscreen = 0, noTarget = 0, depthAsColor = 0, depthMismatch = 0, passes = 0;
        uint64_t noCamera = 0, noTexture = 0, noPipeline = 0, frames = 0;
        uint64_t window = 0, fromTarget = 0, sourceNotDrawn = 0, feedback = 0, copies = 0, destinationAlpha = 0;
        uint64_t overOne = 0, overOneClamped = 0; // blends weighted past 0x80: exact, and clamped
        uint64_t solid = 0, opaque = 0; // drawn with no discard; blends by an alpha of 0x80 all over, not made
        uint64_t alphaMixed = 0; // alphas that should have been stored, or read by a blend, whole (m_wholeAlpha)
        uint64_t calls = 0, joined = 0; // draw calls sent, and those drawn by the call before (RG_NATIVE_JOIN_DRAWS)
    };
    struct GpuTarget
    {
        SDL_GPUTexture *texture = nullptr;
        uint32_t width = 0, height = 0; // allocated, in host pixels
        uint32_t scale = 0;
    };

    std::vector<Record> m_drained;
    std::unordered_map<Id, Target> m_targets;
    std::unordered_map<Id, Camera> m_cameras; // the newest 2 * kCameraWindow ids at most
    Id m_newestCamera = 0;
    std::unordered_map<Id, Image> m_images;   // textures
    std::unordered_map<Id, Image> m_palettes; // as 16x1 or 256x1 RGBA
    // The textures held against a budget: the game's, and apart from them the
    // larger pictures of a pack (Texture::scale), which left to the one budget
    // would push out the textures they stand for, sent again each time.
    struct Held
    {
        std::deque<Id> order; // oldest first, those in use put back last
        uint64_t bytes = 0;
    };
    Held m_held[3]; // the last: those kept, against no budget
    Held &heldOf(const Image &image) { return m_held[image.kept ? 2 : image.scale > 1u ? 1 : 0]; }
    std::vector<Id> m_letGo; // asked to go (a Texture of no size), gone once no draw waits for them
    std::vector<std::pair<Id, uint64_t>> m_again; // larger pictures refused, and the frame
    std::vector<PendingUpload> m_uploads;
    std::deque<Id> m_recent; // the newest textures, for the view
    Id m_sceneTarget = 0;
    uint64_t m_records[std::variant_size_v<Record>] = {};
    uint64_t m_reported[std::variant_size_v<Record>] = {};
    uint64_t m_evicted = 0, m_evictedReported = 0;
    uint64_t m_refused = 0, m_refusedReported = 0;
    Readiness m_readiness;
    Readiness m_readinessReported;
    SDL_GPUTexture *m_scene = nullptr;
    uint32_t m_sceneWidth = 0;
    uint32_t m_sceneHeight = 0;
    SDL_GPUGraphicsPipeline *m_viewPipeline = nullptr;
    SDL_GPUSampler *m_viewSampler = nullptr;
    bool m_viewFailed = false;
    bool m_textureGrid = false; // RG_NATIVE_TEXTURE_GRID=1: step 3a's view over the scene

    std::vector<MeshDraw> m_meshes;      // drawn since the last Present record, any target
    std::vector<MeshDraw> m_frameMeshes; // the frame a Present record closed
    uint64_t m_frameNumber = 0;          // and that record's number
    std::vector<std::vector<Vertex>> m_spareVertices; // keepStorage's, until giveStorage
    std::vector<std::vector<uint32_t>> m_spareIndices;
    bool m_frameReady = false;
    bool m_dumpTargets = false; // the triggered dump: write the targets out
    SDL_GPUShader *m_meshVertex = nullptr;
    bool makeMoved(SDL_GPUDevice *device);
    bool m_moved = false; // movedReady, this renderer's
    SDL_GPUShader *m_movedVertex[4] = {}; // by bones (1) and sphere (2); [0] unused
    // By what a draw needs: [the blend's factor in a second output][no
    // discard][reads a texture, nothing, a target].
    SDL_GPUShader *m_meshFragments[2][2][3]{};
    bool m_dualSource = false;                   // pipelines using it can be made
    bool m_meshFailed = false;
    SDL_GPUTextureFormat m_depthFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::unordered_map<Id, GpuTarget> m_gpuTargets; // offscreen colors, and every depth (by its id)
    // Targets store alpha whole, as A / 0xFF, with dual-source blending.
    // Without it one output is both the alpha stored and the blend's factor,
    // A / 0x80, which stops at 1: only these targets store it whole, those
    // that hold a mask, whose values pass 0x80 (drawMeshes). With the mask's
    // size, in game pixels.
    std::unordered_map<Id, std::array<float, 2>> m_wholeAlpha;
    bool storesWholeAlpha(Id target) const { return m_dualSource || m_wholeAlpha.contains(target); }
    SDL_GPUTexture *m_white = nullptr;
    std::unordered_map<uint32_t, SDL_GPUGraphicsPipeline *> m_meshPipelines;
    SDL_GPUSampler *m_meshSamplers[8] = {};
    SDL_GPUBuffer *m_vertexBuffer = nullptr;
    SDL_GPUBuffer *m_indexBuffer = nullptr;
    uint32_t m_vertexCapacity = 0, m_indexCapacity = 0;
    // The kept vertices (KeptVertices): filled from the start on, by id, and
    // started over when full.
    SDL_GPUBuffer *m_keptBuffer = nullptr;
    uint32_t m_keptCapacity = 0, m_keptUsed = 0; // in vertices
    std::unordered_map<uint64_t, uint32_t> m_keptAt;
    SDL_GPUBuffer *m_keptBones = nullptr; // beside m_keptBuffer, vertex by vertex
    uint32_t m_keptBonesCapacity = 0;     // in bytes
    SDL_GPUBuffer *m_paletteBuffer = nullptr;
    uint32_t m_paletteCapacity = 0;
    std::vector<uint32_t> m_paletteAt; // per frame mesh: its palette's first row
    std::vector<uint32_t> m_keptBase; // per frame mesh: its first kept vertex
    std::vector<const KeptVertices *> m_keptNew; // this frame's, to upload
    SDL_GPUTransferBuffer *m_meshTransfer = nullptr;
    uint32_t m_transferCapacity = 0;
    std::vector<uint32_t> m_firstIndex; // per frame mesh, into the index buffer (indices into the whole vertex buffer)
    std::vector<uint8_t> m_maxAlpha, m_minAlpha; // per frame mesh: its vertices' largest and smallest alpha
    MeshCounts m_meshCounts, m_meshReported;
    // Step 7b's depth reads in flight (one copy at a time).
    SDL_GPUTransferBuffer *m_depthDownload = nullptr;
    uint32_t m_depthDownloadBytes = 0;
    SDL_GPUFence *m_depthFence = nullptr;
    std::vector<std::pair<uint32_t, DepthBlock>> m_depthCopied; // the read's index, its block
    uint32_t m_depthCopyScale = 1;
    uint32_t m_frameScale = 0; // the scale the last frame was drawn at; 0 none yet
    bool m_depthFailed = false;
    struct DepthCounts
    {
        uint64_t asked = 0, copied = 0, published = 0, noTarget = 0, waiting = 0, unserved = 0;
    };
    DepthCounts m_depthCounts, m_depthReported;
    uint64_t m_colorReads = 0, m_colorReadsFailed = 0, m_colorReadsReported = 0, m_colorFailedReported = 0;
};
} // namespace dq8::gfx::native
