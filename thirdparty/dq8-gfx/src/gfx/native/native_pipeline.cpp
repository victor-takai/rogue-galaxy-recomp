#include "gfx/native/native_pipeline.h"

#include "native_view.frag.spv.h"
#include "native_view.vert.spv.h"

#include <algorithm>
#include <filesystem>
#include <tuple>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <unordered_map>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <span>
#include <type_traits>
#include <utility>

namespace dq8::gfx::native
{
namespace
{
std::atomic<bool (*)()> g_outer{nullptr};
std::atomic<bool> g_movedAsked{false};
std::atomic<uint32_t> g_renderScale{1u};
std::atomic<uint32_t> g_sampledFormats{0u};

SDL_GPUTextureFormat gpuFormat(PixelFormat format)
{
    switch (format)
    {
    case PixelFormat::Rgba8: return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    case PixelFormat::Index8: return SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    case PixelFormat::Bc1: return SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM;
    case PixelFormat::Bc2: return SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM;
    case PixelFormat::Bc3: return SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
    case PixelFormat::Bc7: return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM;
    case PixelFormat::Depth32: break;
    }
    return SDL_GPU_TEXTUREFORMAT_INVALID;
}

// Kept storage goes by size class: capacities of 64, 128, ... 8192
// elements. A draw takes from its count's class, and new storage is
// allocated at the class's size, so a kept vector always fits the draw
// that takes it and is never more than twice what it holds.
constexpr int kSizeClasses = 8;
constexpr size_t classSize(int c)
{
    return size_t(64) << c;
}
// The class of a draw of `n` elements: the smallest that holds it, or -1.
int classFor(size_t n)
{
    for (int c = 0; c < kSizeClasses; ++c)
        if (n <= classSize(c))
            return c;
    return -1;
}
// The class a vector of `capacity` serves: the largest it holds whole, or -1.
int classOf(size_t capacity)
{
    for (int c = kSizeClasses - 1; c >= 0; --c)
        if (capacity >= classSize(c))
            return c;
    return -1;
}

// Drawn frames' storage of one kind, empty, by size class, for the
// producers' next draws (takeStorage), with its capacity in bytes and its
// number of vectors. Each kind has its own limits: vertices never crowd
// out indices.
template <typename T> struct Spare
{
    std::vector<std::vector<T>> pool[kSizeClasses];
    size_t bytes = 0u, count = 0u;
};

// The smallest and the largest alpha of RGBA8 texels: whether a blend by
// them can weigh past 1.0 (native_meshes.cpp's Over), or does nothing.
std::pair<uint8_t, uint8_t> texelAlphas(const std::vector<uint8_t> &texels, size_t bytes)
{
    uint8_t smallest = 255u, largest = 0u;
    for (size_t i = 3u; i < bytes; i += 4u)
    {
        smallest = std::min(smallest, texels[i]);
        largest = std::max(largest, texels[i]);
    }
    return {smallest, largest};
}

// The same of BC3 blocks, from each one's two alphas (those between lie
// between them) and the 0 and 255 its indices may name.
std::pair<uint8_t, uint8_t> blockAlphas(const std::vector<uint8_t> &blocks, size_t bytes)
{
    uint8_t smallest = 255u, largest = 0u;
    for (size_t i = 0u; i + 16u <= bytes; i += 16u)
    {
        uint64_t block;
        std::memcpy(&block, blocks.data() + i, sizeof(block));
        const uint8_t a = static_cast<uint8_t>(block), b = static_cast<uint8_t>(block >> 8);
        smallest = std::min({smallest, a, b});
        largest = std::max({largest, a, b});
        if (a > b)
            continue;
        const uint64_t indices = block >> 16; // 16 of 3 bits: 6 is 0, 7 is 255
        constexpr uint64_t kLow = 0x249249249249ull;
        const uint64_t named = (indices >> 1) & (indices >> 2) & kLow;
        if (named & ~indices)
            smallest = 0u;
        if (named & indices)
            largest = 255u;
    }
    return {smallest, largest};
}

struct Queue
{
    std::mutex mutex;
    std::vector<Record> records;
    std::vector<Id> evicted;
    // Whether `evicted` holds any, read without the lock: producers ask for
    // every draw, and the renderer evicts rarely.
    std::atomic<bool> anyEvicted{false};
    std::function<std::string()> producerStats;
    // The last drawn frame's vertex and index storage (Renderer::giveStorage).
    Spare<Vertex> spareVertices;
    Spare<uint32_t> spareIndices;
    // Since the last stats line: the vectors a draw took from a drawn frame
    // and those allocated anew (under the lock), and those the renderer
    // freed instead of keeping.
    uint64_t reused = 0u, fresh = 0u;
    std::atomic<uint64_t> dropped{0u};
};

Queue &queue()
{
    // Never destroyed: a thread still pushing at exit finds it whole.
    static Queue *instance = new Queue;
    return *instance;
}

// The storage kept from one frame for the next, of each kind: past these,
// a draw's vectors are freed as before. Only a vector of a class's size is
// kept (takeOne's), so none is more than twice what the draw that takes it
// can hold (a culled mesh may hold less).
constexpr size_t kSpareVectorBytes = 32u << 10;
constexpr size_t kSpareBytes = 32u << 20;
constexpr size_t kSpareCount = 8192u;
template <typename T> bool worthKeeping(const std::vector<T> &v)
{
    const size_t capacity = v.capacity();
    const int c = classOf(capacity);
    return c >= 0 && capacity == classSize(c) && capacity * sizeof(T) <= kSpareVectorBytes;
}

// The storage this thread's next draws take (takeStorage), one vector a
// class, refilled from the queue's at each push.
struct NextStorage
{
    std::vector<Vertex> vertices[kSizeClasses];
    std::vector<uint32_t> indices[kSizeClasses];
    // Since this thread's last push: vectors taken from kept storage and
    // new ones, added to the queue's in push, under the lock it holds.
    uint64_t reused = 0u, fresh = 0u;
};
thread_local NextStorage t_next;

// `into` (empty, without storage) given storage for `want` elements: this
// thread's kept vector of that class, or a new one of the class's size.
// 1 when kept storage was taken, 0 when the storage is new (allocated
// here, or by the draw's own reserve when too big to keep), -1 when none
// is needed.
template <typename T> int takeOne(std::vector<T> &into, std::vector<T> (&slots)[kSizeClasses], size_t want)
{
    if (into.capacity() != 0u || want == 0u)
        return -1;
    const int c = classFor(want);
    if (c < 0 || classSize(c) * sizeof(T) > kSpareVectorBytes)
        return 0;
    if (slots[c].capacity() != 0u)
    {
        into.swap(slots[c]);
        return 1;
    }
    into.reserve(classSize(c));
    return 0;
}

// `v`, a draw's that was never pushed, back into this thread's empty slot
// of its class, when it is one to keep.
template <typename T> void putBack(std::vector<T> &v, std::vector<T> (&slots)[kSizeClasses])
{
    if (!worthKeeping(v))
        return;
    std::vector<T> &slot = slots[classOf(v.capacity())];
    if (slot.capacity() == 0u)
    {
        v.clear();
        slot.swap(v);
    }
}

template <typename T> void refill(std::vector<T> (&slots)[kSizeClasses], Spare<T> &spare)
{
    for (int c = 0; c < kSizeClasses; ++c)
        if (slots[c].capacity() == 0u && !spare.pool[c].empty())
        {
            slots[c].swap(spare.pool[c].back());
            spare.pool[c].pop_back();
            spare.bytes -= slots[c].capacity() * sizeof(T);
            --spare.count;
        }
}

// `from`'s vectors into `into`'s classes, up to the limits; the number
// past them (left in `from`). Each class gets room for twice its vectors,
// so that keepLeftovers adds to it without allocating under the lock.
template <typename T> uint64_t sortInto(std::vector<std::vector<T>> &from, Spare<T> &into)
{
    size_t counts[kSizeClasses] = {};
    for (const std::vector<T> &v : from)
    {
        const int c = classOf(v.capacity());
        if (c >= 0)
            ++counts[c];
    }
    for (int c = 0; c < kSizeClasses; ++c)
        into.pool[c].reserve(2u * counts[c]);
    uint64_t past = 0u;
    for (std::vector<T> &v : from)
    {
        const size_t b = v.capacity() * sizeof(T);
        const int c = classOf(v.capacity());
        if (c < 0 || into.count >= kSpareCount || into.bytes + b > kSpareBytes)
        {
            ++past;
            continue;
        }
        into.bytes += b;
        ++into.count;
        into.pool[c].push_back(std::move(v));
    }
    return past;
}

// From `left` (the storage the producers left untaken since the last
// frame's was given) into `into` (this frame's), at most as many of a
// class as this frame gave back of it, within the limits and the room
// sortInto made: what the producers did not take is more than they use,
// and pools that only grew filled to their limits with the busiest
// frames' storage and turned away what is drawn now. The rest stays in
// `left`. Under the queue's lock: moves only.
template <typename T> void keepLeftovers(Spare<T> &left, Spare<T> &into)
{
    for (int c = 0; c < kSizeClasses; ++c)
    {
        std::vector<std::vector<T>> &from = left.pool[c], &to = into.pool[c];
        const size_t most = std::min(to.size(), to.capacity() - to.size());
        for (size_t n = 0; n < most && !from.empty(); ++n)
        {
            const size_t b = from.back().capacity() * sizeof(T);
            if (into.count >= kSpareCount || into.bytes + b > kSpareBytes)
                return;
            to.push_back(std::move(from.back()));
            from.pop_back();
            into.bytes += b;
            ++into.count;
            left.bytes -= b;
            --left.count;
        }
    }
}

// The scene target until a producer declares one (the game's frame size).
constexpr uint32_t kDefaultWidth = 640u;
constexpr uint32_t kDefaultHeight = 448u;
// The textures held, past which the oldest are let go (and their producers
// told, takeEvicted), but for those drawn in the last kImageKept frames or
// about to be: a draw whose texture is gone is lost, and what it drew
// blinked for a frame.
constexpr uint64_t kImageBudget[2] = {256ull << 20, kLargerBudget};
constexpr uint64_t kImageKept = 60u;
// The frames after which a larger picture the GPU refused is asked for
// again.
constexpr uint64_t kAskedAgain = 600u;
// The debug view's grid.
constexpr uint32_t kViewColumns = 8u;
constexpr uint32_t kViewRows = 6u;

constexpr const char *kRecordNames[] = {"texture", "palette", "target",     "camera",   "mesh",      "sprite",
                                        "effect",  "frame",   "present",    "readback", "depth-query"};
static_assert(std::size(kRecordNames) == std::variant_size_v<Record>, "a name per record kind");

// Step 7b's depth reads: what was asked since the renderer last took them,
// and the last answer for each place in that order.
struct DepthMailbox
{
    std::mutex mutex;
    std::vector<DepthBlock> wanted;
    uint32_t asked = 0; // reads since the renderer last took them
    struct Answer
    {
        DepthBlock block;
        std::vector<float> values;
        bool valid = false;
    };
    Answer answers[kMaxDepthReads];
};
DepthMailbox &depthMailbox()
{
    static DepthMailbox instance;
    return instance;
}

std::vector<DepthBlock> takeDepthReads()
{
    DepthMailbox &m = depthMailbox();
    std::lock_guard lock(m.mutex);
    m.asked = 0u;
    std::vector<DepthBlock> out;
    out.swap(m.wanted);
    return out;
}

void publishDepth(uint32_t index, const DepthBlock &block, std::vector<float> &&values)
{
    if (index >= kMaxDepthReads)
        return;
    DepthMailbox &m = depthMailbox();
    std::lock_guard lock(m.mutex);
    m.answers[index].block = block;
    m.answers[index].values = std::move(values);
    m.answers[index].valid = true;
}
// Step 7c's colour reads, by id.
struct ColorMailbox
{
    std::mutex mutex;
    std::condition_variable done;
    uint32_t next = 1;
    struct Entry
    {
        ColorRead read;
        bool finished = false, ok = false;
        std::vector<uint8_t> rgba;
    };
    std::unordered_map<uint32_t, Entry> entries;
};
ColorMailbox &colorMailbox()
{
    static ColorMailbox instance;
    return instance;
}
} // namespace

uint32_t beginColorRead(const ColorRead &read)
{
    ColorMailbox &m = colorMailbox();
    std::lock_guard lock(m.mutex);
    uint32_t id = m.next++;
    if (id == 0u) // wrapped: 0 is none
        id = m.next++;
    m.entries[id].read = read;
    return id;
}

bool colorReadsWaiting()
{
    ColorMailbox &m = colorMailbox();
    std::lock_guard lock(m.mutex);
    for (const auto &entry : m.entries)
        if (!entry.second.finished)
            return true;
    return false;
}

bool waitColorRead(uint32_t id, std::vector<uint8_t> &rgba, uint32_t timeoutMs)
{
    ColorMailbox &m = colorMailbox();
    std::unique_lock lock(m.mutex);
    const bool finished = m.done.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
        const auto e = m.entries.find(id);
        return e == m.entries.end() || e->second.finished;
    });
    const auto e = m.entries.find(id);
    if (e == m.entries.end())
        return false;
    const bool ok = finished && e->second.finished && e->second.ok;
    if (ok)
        rgba = std::move(e->second.rgba);
    m.entries.erase(e); // a late answer finds nothing to fill
    return ok;
}

bool readDepth(const DepthBlock &block, std::vector<float> &out)
{
    if (!enabled() || block.target == 0u || block.width == 0u || block.height == 0u ||
        block.width > kMaxDepthSide || block.height > kMaxDepthSide)
        return false;
    DepthMailbox &m = depthMailbox();
    std::lock_guard lock(m.mutex);
    const uint32_t index = m.asked++;
    if (m.wanted.size() < kMaxDepthReads)
        m.wanted.push_back(block);
    if (index >= kMaxDepthReads)
        return false;
    const DepthMailbox::Answer &a = m.answers[index];
    if (!a.valid || a.block.target != block.target || a.block.width != block.width ||
        a.block.height != block.height)
        return false;
    out = a.values;
    return true;
}

std::atomic<bool> g_movedReady{false}; // set by the renderer (native_meshes.cpp)

void setOuterSwitch(bool (*outer)())
{
    g_outer.store(outer, std::memory_order_release);
}

void askMoved()
{
    g_movedAsked.store(true, std::memory_order_release);
}

bool movedAsked()
{
    return g_movedAsked.load(std::memory_order_acquire);
}

bool movedReady()
{
    return g_movedReady.load(std::memory_order_acquire);
}

bool enabled()
{
    if (!g_outer.load(std::memory_order_acquire))
        return false; // not decided yet
    static const bool on = [] {
        bool (*outer)() = g_outer.load(std::memory_order_acquire);
        const char *v = std::getenv("RG_NATIVE_PIPELINE");
        const bool set = v && *v, off = set && *v == '0';
        const bool result = !off && outer();
        if (set && !off && !result)
            std::fprintf(stderr, "[native-pipeline] RG_NATIVE_PIPELINE ignored: the native renderer is off\n");
        else if (result)
            std::fprintf(stderr, "[native-pipeline] on\n");
        return result;
    }();
    return on;
}

void push(Record &&record)
{
    if (!enabled())
        return;
    Queue &q = queue();
    std::lock_guard lock(q.mutex);
    q.records.push_back(std::move(record));
}

void push(MeshDraw &&draw)
{
    if (!enabled())
        return;
    Queue &q = queue();
    std::lock_guard lock(q.mutex);
    q.records.emplace_back(std::in_place_type<MeshDraw>, std::move(draw));
    q.reused += t_next.reused;
    q.fresh += t_next.fresh;
    t_next.reused = t_next.fresh = 0u;
    // Storage for this thread's next draws, while the lock is held.
    refill(t_next.vertices, q.spareVertices);
    refill(t_next.indices, q.spareIndices);
}

void takeStorage(std::vector<Vertex> &vertices, std::vector<uint32_t> &indices, size_t vertexCount,
                 size_t indexCount)
{
    const int v = takeOne(vertices, t_next.vertices, vertexCount);
    const int i = takeOne(indices, t_next.indices, indexCount);
    t_next.reused += (v == 1) + (i == 1);
    t_next.fresh += (v == 0) + (i == 0);
}

void giveBack(std::vector<Vertex> &vertices, std::vector<uint32_t> &indices)
{
    putBack(vertices, t_next.vertices);
    putBack(indices, t_next.indices);
}

void Renderer::keepStorage(std::vector<MeshDraw> &draws)
{
    uint64_t dropped = 0u;
    for (MeshDraw &draw : draws)
    {
        if (worthKeeping(draw.vertices) && m_spareVertices.size() < kSpareCount)
        {
            draw.vertices.clear();
            m_spareVertices.push_back(std::move(draw.vertices));
        }
        else
            dropped += draw.vertices.capacity() != 0u;
        if (worthKeeping(draw.indices) && m_spareIndices.size() < kSpareCount)
        {
            draw.indices.clear();
            m_spareIndices.push_back(std::move(draw.indices));
        }
        else
            dropped += draw.indices.capacity() != 0u;
    }
    if (dropped)
        queue().dropped.fetch_add(dropped, std::memory_order_relaxed);
}

void Renderer::giveStorage()
{
    if (m_spareVertices.empty() && m_spareIndices.empty())
        return;
    // This frame's storage, sorted here, takes the place of the last
    // frame's, with some of what the producers left of it (keepLeftovers);
    // the rest is freed below, outside the lock.
    Spare<Vertex> vertices;
    Spare<uint32_t> indices;
    uint64_t freed = sortInto(m_spareVertices, vertices) + sortInto(m_spareIndices, indices);
    Queue &q = queue();
    {
        std::lock_guard lock(q.mutex);
        keepLeftovers(q.spareVertices, vertices);
        keepLeftovers(q.spareIndices, indices);
        std::swap(q.spareVertices, vertices);
        std::swap(q.spareIndices, indices);
    }
    freed += vertices.count + indices.count;
    if (freed)
        q.dropped.fetch_add(freed, std::memory_order_relaxed);
    m_spareVertices.clear();
    m_spareIndices.clear();
}

uint32_t renderScale()
{
    return g_renderScale.load(std::memory_order_relaxed);
}

uint32_t sampledFormats()
{
    return g_sampledFormats.load(std::memory_order_relaxed);
}

std::vector<Id> takeEvicted()
{
    Queue &q = queue();
    std::vector<Id> out;
    if (!q.anyEvicted.load(std::memory_order_acquire))
        return out;
    std::lock_guard lock(q.mutex);
    out.swap(q.evicted);
    q.anyEvicted.store(false, std::memory_order_relaxed);
    return out;
}

void setProducerStats(std::function<std::string()> line)
{
    Queue &q = queue();
    std::lock_guard lock(q.mutex);
    q.producerStats = std::move(line);
}

void Renderer::count(const MeshDraw &draw)
{
    Readiness &r = m_readiness;
    ++r.meshDraws;
    if (draw.camera != 0u && draw.hasModel && m_cameras.count(draw.camera))
        ++r.cameraAndModel;
    if (draw.object != 0u)
        ++r.objectIdentity;
    if (const auto t = m_targets.find(draw.target);
        t != m_targets.end() && t->second.role == TargetRole::SceneColor && draw.floatDepth)
        ++r.sceneFloatDepth;
    if (draw.material.known)
        ++r.materialKnown;
    if (draw.hasNormals)
        ++r.normals;
}

SDL_GPUTexture *Renderer::createTexture(SDL_GPUDevice *device, SDL_GPUTextureFormat format, uint32_t width,
                                        uint32_t height, std::string &error)
{
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(device, &info);
    if (!texture)
        error = std::string("SDL_CreateGPUTexture(native texture): ") + SDL_GetError();
    return texture;
}

void Renderer::apply(SDL_GPUDevice *device, Record &record, std::string &error)
{
    ++m_records[record.index()];
    std::visit(
        [&](auto &r) {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, Target>)
            {
                m_targets[r.id] = r;
                if (r.role == TargetRole::SceneColor)
                    m_sceneTarget = r.id;
            }
            else if constexpr (std::is_same_v<T, Camera>)
            {
                m_cameras[r.id] = r;
                // A moving camera is a new one every frame: keep the window
                // the producer can still name, not the whole session.
                m_newestCamera = std::max(m_newestCamera, r.id);
                if (m_cameras.size() > 4u * kCameraWindow && m_newestCamera > 2u * kCameraWindow)
                    std::erase_if(m_cameras, [&](const auto &c) { return c.first < m_newestCamera - 2u * kCameraWindow; });
            }
            else if constexpr (std::is_same_v<T, MeshDraw>)
            {
                count(r);
                // Any target (step 5a); one not declared is counted when drawn.
                m_meshes.push_back(std::move(r));
            }
            else if constexpr (std::is_same_v<T, Present>)
            {
                // The draws since the last one are a frame; a frame not yet
                // drawn when the next closes is dropped (the newest shows).
                m_frameMeshes.swap(m_meshes);
                keepStorage(m_meshes);
                m_meshes.clear();
                m_frameReady = true;
                m_frameNumber = r.frame;
                ++m_meshCounts.frames;
            }
            else if constexpr (std::is_same_v<T, Texture>)
            {
                if (r.width == 0u && r.height == 0u)
                {
                    m_letGo.push_back(r.id);
                    return;
                }
                const uint64_t bytes = textureBytes(r.format, r.width, r.height);
                if (r.id == 0u || bytes == 0u || !r.texels || r.texels->size() < bytes || r.scale == 0u)
                {
                    ++m_refused;
                    return;
                }
                SDL_GPUTexture *texture = createTexture(device, gpuFormat(r.format), r.width, r.height, error);
                if (!texture)
                {
                    if (r.scale > 1u)
                        m_again.emplace_back(r.id, m_meshCounts.frames);
                    return;
                }
                if (const auto old = m_images.find(r.id); old != m_images.end())
                    letGo(device, old);
                const auto [least, most] =
                    r.format == PixelFormat::Rgba8 ? texelAlphas(*r.texels, bytes)
                    : r.format == PixelFormat::Bc3 ? blockAlphas(*r.texels, bytes)
                                                   : std::pair<uint8_t, uint8_t>(uint8_t(0), uint8_t(255));
                const Image &image = m_images[r.id] =
                    Image{texture, r.format, r.width, r.height, r.palette, bytes, most, least, 0u, r.scale,
                          r.kept};
                heldOf(image).order.push_back(r.id);
                heldOf(image).bytes += bytes;
                m_uploads.push_back({texture, r.width, r.height, r.texels, r.scale > 1u ? r.id : 0u});
                m_recent.push_front(r.id);
                if (m_recent.size() > kViewColumns * kViewRows)
                    m_recent.pop_back();
            }
            else if constexpr (std::is_same_v<T, Palette>)
            {
                if (r.id == 0u || (r.entries != 16u && r.entries != 256u) || !r.colors ||
                    r.colors->size() < r.entries * 4u)
                {
                    ++m_refused;
                    return;
                }
                SDL_GPUTexture *texture =
                    createTexture(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, r.entries, 1u, error);
                if (!texture)
                    return;
                if (const auto old = m_palettes.find(r.id); old != m_palettes.end())
                    SDL_ReleaseGPUTexture(device, old->second.texture);
                const auto [least, most] = texelAlphas(*r.colors, r.entries * 4u);
                m_palettes[r.id] =
                    Image{texture, PixelFormat::Rgba8, r.entries, 1u, 0u, r.entries * 4u, most, least};
                m_uploads.push_back({texture, r.entries, 1u, r.colors});
            }
            // The rest is drawn from step 4 on; counted above.
        },
        record);
}

// What an upload takes of a transfer buffer: a multiple of 16 bytes, which a
// copy of blocks starts at.
size_t uploadRoom(size_t bytes)
{
    return (bytes + 15u) & ~size_t(15u);
}

// The game's textures and palettes first, in one transfer buffer, then the
// larger pictures, some at a time: one the GPU has no memory for costs the
// pictures sent with it, whose draws take the game's textures.
bool Renderer::upload(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error)
{
    if (m_uploads.empty())
        return true;
    constexpr size_t kTogether = 32u << 20;
    const auto larger = std::stable_partition(m_uploads.begin(), m_uploads.end(),
                                              [](const PendingUpload &u) { return u.larger == 0u; });
    const size_t games = static_cast<size_t>(larger - m_uploads.begin());
    const bool sent = games == 0u || send(device, commands, m_uploads.data(), games, error);
    for (auto first = larger; first != m_uploads.end();)
    {
        auto last = first;
        for (size_t bytes = 0u; last != m_uploads.end(); ++last)
            if ((bytes += uploadRoom(last->bytes->size())) > kTogether && last != first)
                break;
        std::string refused;
        if (!send(device, commands, &*first, static_cast<size_t>(last - first), refused))
        {
            static bool told = false;
            if (!told)
                std::fprintf(stderr, "[native-pipeline] larger pictures refused: %s\n", refused.c_str());
            told = true;
            for (auto u = first; u != last; ++u)
                if (const auto image = m_images.find(u->larger); image != m_images.end())
                {
                    letGo(device, image);
                    m_again.emplace_back(u->larger, m_meshCounts.frames);
                    ++m_refused;
                }
        }
        first = last;
    }
    m_uploads.clear();
    return sent;
}

bool Renderer::send(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const PendingUpload *uploads,
                    size_t count, std::string &error)
{
    const std::span<const PendingUpload> sent(uploads, count);
    uint64_t total = 0u;
    for (const PendingUpload &u : sent)
        total += uploadRoom(u.bytes->size());
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = static_cast<uint32_t>(total);
    SDL_GPUTransferBuffer *buffer = SDL_CreateGPUTransferBuffer(device, &info);
    if (!buffer)
    {
        error = std::string("SDL_CreateGPUTransferBuffer(native textures): ") + SDL_GetError();
        return false;
    }
    auto *mapped = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(device, buffer, false));
    if (!mapped)
    {
        error = std::string("SDL_MapGPUTransferBuffer(native textures): ") + SDL_GetError();
        SDL_ReleaseGPUTransferBuffer(device, buffer);
        return false;
    }
    uint32_t offset = 0u;
    for (const PendingUpload &u : sent)
    {
        std::memcpy(mapped + offset, u.bytes->data(), u.bytes->size());
        offset += static_cast<uint32_t>(uploadRoom(u.bytes->size()));
    }
    SDL_UnmapGPUTransferBuffer(device, buffer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
    offset = 0u;
    for (const PendingUpload &u : sent)
    {
        SDL_GPUTextureTransferInfo source{};
        source.transfer_buffer = buffer;
        source.offset = offset;
        source.pixels_per_row = u.width;
        source.rows_per_layer = u.height;
        SDL_GPUTextureRegion destination{};
        destination.texture = u.texture;
        destination.w = u.width;
        destination.h = u.height;
        destination.d = 1u;
        SDL_UploadToGPUTexture(copy, &source, &destination, false);
        offset += static_cast<uint32_t>(uploadRoom(u.bytes->size()));
    }
    SDL_EndGPUCopyPass(copy);
    // Freed once the GPU is done with it.
    SDL_ReleaseGPUTransferBuffer(device, buffer);
    return true;
}

void Renderer::letGo(SDL_GPUDevice *device, std::unordered_map<Id, Image>::iterator image)
{
    const Id id = image->first;
    Held &held = heldOf(image->second);
    held.bytes -= image->second.bytes;
    if (const auto at = std::find(held.order.begin(), held.order.end(), id); at != held.order.end())
        held.order.erase(at);
    m_recent.erase(std::remove(m_recent.begin(), m_recent.end(), id), m_recent.end());
    SDL_ReleaseGPUTexture(device, image->second.texture);
    m_images.erase(image);
}

void Renderer::evict(SDL_GPUDevice *device)
{
    if (m_letGo.empty() && m_again.empty() && m_held[0].bytes <= kImageBudget[0] && m_held[1].bytes <= kImageBudget[1])
        return;
    const uint64_t frame = m_meshCounts.frames;
    for (const std::vector<MeshDraw> *draws : {&m_frameMeshes, &m_meshes})
        for (const MeshDraw &d : *draws)
            for (const Id id : {d.material.texture, d.material.larger})
                if (id != 0u)
                    if (const auto it = m_images.find(id); it != m_images.end())
                        it->second.lastDrawn = frame;
    std::erase_if(m_letGo, [&](Id id) {
        const auto it = m_images.find(id);
        if (it == m_images.end())
            return true;
        if (it->second.lastDrawn == frame)
            return false;
        letGo(device, it);
        return true;
    });
    std::vector<Id> gone;
    std::erase_if(m_again, [&](const std::pair<Id, uint64_t> &refused) {
        if (refused.second + kAskedAgain > frame)
            return false;
        gone.push_back(refused.first);
        return true;
    });
    for (int pool = 0; pool < 2; ++pool)
    {
        Held &held = m_held[pool];
        for (size_t left = held.order.size(); left != 0u && held.bytes > kImageBudget[pool]; --left)
        {
            const Id id = held.order.front();
            held.order.pop_front();
            const auto it = m_images.find(id);
            if (it == m_images.end())
                continue;
            if (it->second.lastDrawn != 0u && it->second.lastDrawn + kImageKept > frame)
            {
                held.order.push_back(id);
                continue;
            }
            letGo(device, it);
            gone.push_back(id);
            ++m_evicted;
        }
    }
    if (gone.empty())
        return;
    Queue &q = queue();
    std::lock_guard lock(q.mutex);
    q.evicted.insert(q.evicted.end(), gone.begin(), gone.end());
    q.anyEvicted.store(true, std::memory_order_release);
}

bool Renderer::ensureView(SDL_GPUDevice *device, std::string &error)
{
    if (m_viewPipeline)
        return true;
    if (m_viewFailed)
        return false;
    m_viewFailed = true; // until it is made
    // SPIR-V only so far (no MSL build of these shaders): no view elsewhere.
    if (!(SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_SPIRV))
        return false;
    SDL_GPUSamplerCreateInfo samplerInfo{};
    samplerInfo.min_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mag_filter = SDL_GPU_FILTER_NEAREST;
    samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    m_viewSampler = SDL_CreateGPUSampler(device, &samplerInfo);
    if (!m_viewSampler)
    {
        error = std::string("SDL_CreateGPUSampler(native view): ") + SDL_GetError();
        return false;
    }
    SDL_GPUShaderCreateInfo vertexInfo{};
    vertexInfo.code = reinterpret_cast<const uint8_t *>(kNativeViewVertSpirv);
    vertexInfo.code_size = sizeof(kNativeViewVertSpirv);
    vertexInfo.entrypoint = "main";
    vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    vertexInfo.num_uniform_buffers = 1u;
    SDL_GPUShaderCreateInfo fragmentInfo{};
    fragmentInfo.code = reinterpret_cast<const uint8_t *>(kNativeViewFragSpirv);
    fragmentInfo.code_size = sizeof(kNativeViewFragSpirv);
    fragmentInfo.entrypoint = "main";
    fragmentInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    fragmentInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    fragmentInfo.num_samplers = 2u;
    fragmentInfo.num_uniform_buffers = 1u;
    SDL_GPUShader *vertex = SDL_CreateGPUShader(device, &vertexInfo);
    SDL_GPUShader *fragment = vertex ? SDL_CreateGPUShader(device, &fragmentInfo) : nullptr;
    if (!vertex || !fragment)
    {
        error = std::string("SDL_CreateGPUShader(native view): ") + SDL_GetError();
        if (vertex)
            SDL_ReleaseGPUShader(device, vertex);
        return false;
    }
    SDL_GPUColorTargetDescription colorTarget{};
    colorTarget.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
    info.target_info.color_target_descriptions = &colorTarget;
    info.target_info.num_color_targets = 1u;
    m_viewPipeline = SDL_CreateGPUGraphicsPipeline(device, &info);
    SDL_ReleaseGPUShader(device, vertex);
    SDL_ReleaseGPUShader(device, fragment);
    if (!m_viewPipeline)
    {
        error = std::string("SDL_CreateGPUGraphicsPipeline(native view): ") + SDL_GetError();
        return false;
    }
    m_viewFailed = false;
    return true;
}

// The newest textures, newest first, each fitted into a cell of the grid.
void Renderer::drawView(SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass)
{
    SDL_BindGPUGraphicsPipeline(pass, m_viewPipeline);
    const float cellW = 2.0f / kViewColumns, cellH = 2.0f / kViewRows;
    const float aspect = float(m_sceneWidth) / float(std::max(m_sceneHeight, 1u));
    uint32_t cell = 0u;
    for (const Id id : m_recent)
    {
        const auto it = m_images.find(id);
        if (it == m_images.end())
            continue;
        const Image &image = it->second;
        uint32_t mode[4] = {0u, 0u, 0u, 0u};
        SDL_GPUTexture *palette = image.texture;
        if (image.format == PixelFormat::Index8)
        {
            const auto p = m_palettes.find(image.palette);
            if (p != m_palettes.end())
            {
                mode[0] = 1u;
                mode[1] = p->second.width;
                palette = p->second.texture;
            }
            else
                mode[0] = 2u;
        }
        // The cell, less a margin, then the texture's shape inside it (in
        // clip space, whose x and y units differ by the scene's aspect).
        const float x0 = -1.0f + (cell % kViewColumns) * cellW, top = 1.0f - (cell / kViewColumns) * cellH;
        const float margin = 0.08f;
        float w = cellW * (1.0f - margin), h = cellH * (1.0f - margin);
        const float shape = float(image.width) / float(std::max(image.height, 1u)); // width over height
        if (shape * h / aspect > w)
            h = w * aspect / shape;
        else
            w = shape * h / aspect;
        const float cx = x0 + cellW * 0.5f, cy = top - cellH * 0.5f;
        const float rect[4] = {cx - w * 0.5f, cy + h * 0.5f, cx + w * 0.5f, cy - h * 0.5f};
        SDL_PushGPUVertexUniformData(commands, 0, rect, sizeof(rect));
        SDL_PushGPUFragmentUniformData(commands, 0, mode, sizeof(mode));
        const SDL_GPUTextureSamplerBinding bindings[2] = {{image.texture, m_viewSampler}, {palette, m_viewSampler}};
        SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
        SDL_DrawGPUPrimitives(pass, 4, 1, 0, 0);
        if (++cell == kViewColumns * kViewRows)
            break;
    }
}

void Renderer::takeRecords(SDL_GPUDevice *device)
{
    if (g_sampledFormats.load(std::memory_order_relaxed) == 0u)
    {
        uint32_t formats = 1u << uint32_t(PixelFormat::Rgba8) | 1u << uint32_t(PixelFormat::Index8);
        for (const PixelFormat f : {PixelFormat::Bc1, PixelFormat::Bc2, PixelFormat::Bc3, PixelFormat::Bc7})
            if (SDL_GPUTextureSupportsFormat(device, gpuFormat(f), SDL_GPU_TEXTURETYPE_2D,
                                             SDL_GPU_TEXTUREUSAGE_SAMPLER))
                formats |= 1u << uint32_t(f);
        g_sampledFormats.store(formats, std::memory_order_relaxed);
    }
    {
        Queue &q = queue();
        std::lock_guard lock(q.mutex);
        m_drained.swap(q.records);
    }
    // A texture the GPU refuses is counted and left out, not the frame lost.
    static bool told = false;
    for (Record &record : m_drained)
    {
        std::string refused;
        apply(device, record, refused);
        if (!refused.empty())
        {
            ++m_refused;
            if (!told)
                std::fprintf(stderr, "[native-pipeline] refused: %s\n", refused.c_str());
            told = true;
        }
    }
    m_drained.clear();
    giveStorage();
}

bool Renderer::render(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, Frame &out,
                      std::string &error)
{
    takeRecords(device);
    std::string meshError;
    const bool meshes = ensureMeshes(device, meshError);
    static bool toldMeshes = false;
    if (!meshes && !toldMeshes)
    {
        std::fprintf(stderr, "[native-pipeline] no mesh draws: %s\n", meshError.c_str());
        toldMeshes = true;
    }
    if (std::string failed; !upload(device, commands, failed))
    {
        std::fprintf(stderr, "[native-pipeline] uploads lost: %s\n", failed.c_str());
        m_uploads.clear();
    }
    evict(device);
    // The depth reads, from the last frame drawn (submitted ahead of this
    // one's draws).
    serveDepth(device);

    uint32_t width = kDefaultWidth, height = kDefaultHeight;
    if (const auto t = m_targets.find(m_sceneTarget); t != m_targets.end() && t->second.width && t->second.height)
    {
        width = t->second.width;
        height = t->second.height;
    }
    scale = scale ? scale : 1u;
    g_renderScale.store(scale, std::memory_order_relaxed);
    width *= scale;
    height *= scale;
    bool fresh = false; // the scene target holds nothing yet
    if (!m_scene || m_sceneWidth != width || m_sceneHeight != height)
    {
        fresh = true;
        if (m_scene)
            SDL_ReleaseGPUTexture(device, m_scene);
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_scene = SDL_CreateGPUTexture(device, &info);
        if (!m_scene)
        {
            error = std::string("SDL_CreateGPUTexture(native scene): ") + SDL_GetError();
            return false;
        }
        m_sceneWidth = width;
        m_sceneHeight = height;
    }

    // The scene: the meshes of the last frame a Present record closed, over
    // black, with a reversed depth target of its own. Kept as it is until
    // the next frame closes (the host presents more often than the game).
    static const bool grid = [] {
        const char *v = std::getenv("RG_NATIVE_TEXTURE_GRID");
        return v && *v && *v != '0';
    }();
    const bool draw = meshes && m_frameReady;
    if (!draw && !fresh && !grid)
    {
        out.texture = m_scene;
        out.width = m_sceneWidth;
        out.number = m_frameNumber;
        out.height = m_sceneHeight;
        return true;
    }
    bool drawn = false;
    if (draw)
    {
        std::string failed;
        drawn = drawFrame(device, commands, scale, failed);
        if (drawn)
            m_frameScale = scale;
        if (!drawn)
            std::fprintf(stderr, "[native-pipeline] frame lost: %s\n", failed.c_str());
    }
    m_frameReady = false;
    std::string viewError;
    const bool view = grid && ensureView(device, viewError);
    if (!viewError.empty())
        std::fprintf(stderr, "[native-pipeline] no texture view: %s\n", viewError.c_str());
    if (!drawn || view)
    {
        // A new scene target with no frame for it yet is cleared; the grid
        // goes over whatever the scene holds.
        SDL_GPUColorTargetInfo target{};
        target.texture = m_scene;
        target.load_op = drawn ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
        target.store_op = SDL_GPU_STOREOP_STORE;
        target.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
        SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
        if (!pass)
        {
            error = std::string("SDL_BeginGPURenderPass(native scene): ") + SDL_GetError();
            return false;
        }
        if (view)
            drawView(commands, pass);
        SDL_EndGPURenderPass(pass);
    }

    out.texture = m_scene;
    out.width = m_sceneWidth;
    out.number = m_frameNumber;
    out.height = m_sceneHeight;
    return true;
}

std::string Renderer::statsLine()
{
    std::string line = "[native-pipeline] records:";
    for (size_t i = 0; i < std::size(kRecordNames); ++i)
    {
        line += std::string(" ") + kRecordNames[i] + " " + std::to_string(m_records[i] - m_reported[i]);
        m_reported[i] = m_records[i];
    }
    const auto d = [](uint64_t a, uint64_t b) { return std::to_string(a - b); };
    line += " | held: textures " + std::to_string(m_images.size()) + " (" + std::to_string(m_held[0].bytes >> 20) +
            " MiB, larger pictures " + std::to_string(m_held[1].bytes >> 20) +
            ", kept " + std::to_string(m_held[2].bytes >> 20) + "), palettes " + std::to_string(m_palettes.size()) + ", evicted " + d(m_evicted, m_evictedReported) +
            ", refused " + d(m_refused, m_refusedReported);
    {
        Queue &q = queue();
        size_t spare = 0u;
        uint64_t reused = 0u, fresh = 0u;
        {
            std::lock_guard lock(q.mutex);
            spare = q.spareVertices.bytes + q.spareIndices.bytes;
            reused = std::exchange(q.reused, 0u);
            fresh = std::exchange(q.fresh, 0u);
        }
        line += ", draw vectors reused " + std::to_string(reused) + " new " + std::to_string(fresh) + " given up " +
                std::to_string(q.dropped.exchange(0u, std::memory_order_relaxed)) + " (kept " +
                std::to_string(spare >> 20) + " MiB)";
    }
    m_evictedReported = m_evicted;
    m_refusedReported = m_refused;
    const Readiness &now = m_readiness, &was = m_readinessReported;
    line += " | readiness of " + d(now.meshDraws, was.meshDraws) + " mesh draws: R1 camera+model " +
            d(now.cameraAndModel, was.cameraAndModel) + ", R2 object " + d(now.objectIdentity, was.objectIdentity) +
            ", R3 scene float depth " + d(now.sceneFloatDepth, was.sceneFloatDepth) + ", R4 material " +
            d(now.materialKnown, was.materialKnown) + ", R5 normals " + d(now.normals, was.normals);
    const MeshCounts &mc = m_meshCounts, &mr = m_meshReported;
    line += " | meshes drawn " + d(mc.drawn, mr.drawn) + " (offscreen " + d(mc.offscreen, mr.offscreen) + ") over " +
            d(mc.frames, mr.frames) + " frames in " + d(mc.passes, mr.passes) + " passes, " +
            d(mc.calls, mr.calls) + " draw calls (" + d(mc.joined, mr.joined) + " more joined into them)" +
            "; not drawn: target not declared " + d(mc.noTarget, mr.noTarget) + ", a depth buffer as color " +
            d(mc.depthAsColor, mr.depthAsColor) + ", no camera " + d(mc.noCamera, mr.noCamera) +
            ", texture not held " + d(mc.noTexture, mr.noTexture) + ", no pipeline " +
            d(mc.noPipeline, mr.noPipeline) + ", source target never drawn " +
            d(mc.sourceNotDrawn, mr.sourceNotDrawn) + ", reading its own target uncopied " + d(mc.feedback, mr.feedback) + ", copies for those that do " +
            d(mc.copies, mr.copies) + " (destination alpha tests " + d(mc.destinationAlpha, mr.destinationAlpha) + ")" +
            "; window space " + d(mc.window, mr.window) + ", from a target " + d(mc.fromTarget, mr.fromTarget) +
            "; a second depth target in a pass " +
            d(mc.depthMismatch, mr.depthMismatch) + "; blends past 1.0: exact " + d(mc.overOne, mr.overOne) +
            ", clamped " + d(mc.overOneClamped, mr.overOneClamped) + "; no discard " + d(mc.solid, mr.solid) +
            ", opaque " + d(mc.opaque, mr.opaque) + "; alphas cut at 0x80 " +
            d(mc.alphaMixed, mr.alphaMixed) + "\n";
    const DepthCounts &dc = m_depthCounts, &dr = m_depthReported;
    if (dc.asked != dr.asked)
        line += "  [native-pipeline] depth reads: asked " + d(dc.asked, dr.asked) + ", copied " + d(dc.copied, dr.copied) +
                ", published " + d(dc.published, dr.published) + ", no such depth target (the clear's) " +
                d(dc.noTarget, dr.noTarget) + ", left for a copy in flight " + d(dc.waiting, dr.waiting) +
                ", unserved " + d(dc.unserved, dr.unserved) + "\n";
    m_depthReported = m_depthCounts;
    if (m_colorReads != m_colorReadsReported || m_colorReadsFailed != m_colorFailedReported)
        line += "  [native-pipeline] colour reads: served " + d(m_colorReads, m_colorReadsReported) + ", failed " +
                d(m_colorReadsFailed, m_colorFailedReported) + "\n";
    m_colorReadsReported = m_colorReads;
    m_colorFailedReported = m_colorReadsFailed;
    m_meshReported = m_meshCounts;
    m_readinessReported = m_readiness;
    std::function<std::string()> producer;
    {
        Queue &q = queue();
        std::lock_guard lock(q.mutex);
        producer = q.producerStats;
    }
    if (producer)
        line += "  " + producer() + "\n";
    return line;
}

void Renderer::serveDepth(SDL_GPUDevice *device)
{
    // The copy the GPU has finished: each block brought to the game's
    // pixels (the nearest of the pixels each covers) and published.
    if (m_depthFence)
    {
        // Waited for, not left for the next frame (Rogue Galaxy: changed):
        // with two frames in flight (DQ8_GFX_FRAMES_IN_FLIGHT) the presenter
        // no longer waits for the frame this copy was submitted ahead of, so
        // the copy may still be on the GPU here, behind the compose of the
        // frame before (whose drawing was waited for): a short wait. Leaving
        // it would answer the game's reads a frame later than with one in
        // flight, where it is always done by now.
        if (!SDL_QueryGPUFence(device, m_depthFence) && !SDL_WaitForGPUFences(device, true, &m_depthFence, 1u))
        {
            m_depthCounts.waiting += takeDepthReads().size(); // asked again next frame
            return;
        }
        SDL_ReleaseGPUFence(device, m_depthFence);
        m_depthFence = nullptr;
        const auto *mapped = static_cast<const float *>(SDL_MapGPUTransferBuffer(device, m_depthDownload, false));
        if (mapped)
        {
            const uint32_t s = m_depthCopyScale;
            size_t offset = 0u;
            for (const auto &[index, block] : m_depthCopied)
            {
                const uint32_t w = block.width * s, h = block.height * s;
                std::vector<float> values(size_t(block.width) * block.height, 0.0f);
                for (uint32_t y = 0; y < h; ++y)
                    for (uint32_t x = 0; x < w; ++x)
                    {
                        float &v = values[size_t(y / s) * block.width + x / s];
                        v = std::max(v, mapped[offset + size_t(y) * w + x]);
                    }
                offset += size_t(w) * h;
                publishDepth(index, block, std::move(values));
                ++m_depthCounts.published;
            }
            SDL_UnmapGPUTransferBuffer(device, m_depthDownload);
        }
        m_depthCopied.clear();
    }

    const std::vector<DepthBlock> wanted = takeDepthReads();
    if (wanted.empty())
        return;
    m_depthCounts.asked += wanted.size();
    // Only a float depth is copied out as it is.
    if (m_depthFailed || m_depthFormat != SDL_GPU_TEXTUREFORMAT_D32_FLOAT || m_frameScale == 0u)
    {
        m_depthCounts.unserved += wanted.size();
        return;
    }
    const uint32_t s = m_frameScale;
    std::vector<std::pair<uint32_t, DepthBlock>> copies;
    size_t floats = 0u;
    for (uint32_t index = 0; index < wanted.size(); ++index)
    {
        const DepthBlock &b = wanted[index];
        const auto t = m_gpuTargets.find(b.target);
        if (t == m_gpuTargets.end() || !t->second.texture || b.x < 0 || b.y < 0 ||
            (uint32_t(b.x) + b.width) * s > t->second.width || (uint32_t(b.y) + b.height) * s > t->second.height)
        {
            // Never drawn here: the clear's depth, as the GS's memory held.
            publishDepth(index, b, std::vector<float>(size_t(b.width) * b.height, 0.0f));
            ++m_depthCounts.noTarget;
            continue;
        }
        copies.emplace_back(index, b);
        floats += size_t(b.width) * s * b.height * s;
    }
    if (copies.empty())
        return;
    const auto fail = [&](const char *what) {
        std::fprintf(stderr, "[native-pipeline] depth reads off: %s: %s\n", what, SDL_GetError());
        m_depthFailed = true;
        m_depthCounts.unserved += copies.size();
    };
    const uint32_t bytes = uint32_t(floats * sizeof(float));
    if (m_depthDownloadBytes < bytes)
    {
        if (m_depthDownload)
            SDL_ReleaseGPUTransferBuffer(device, m_depthDownload);
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        info.size = bytes;
        m_depthDownload = SDL_CreateGPUTransferBuffer(device, &info);
        m_depthDownloadBytes = m_depthDownload ? bytes : 0u;
        if (!m_depthDownload)
            return fail("SDL_CreateGPUTransferBuffer");
    }
    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(device);
    if (!commands)
        return fail("SDL_AcquireGPUCommandBuffer");
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(commands);
    if (!pass)
    {
        SDL_CancelGPUCommandBuffer(commands);
        return fail("SDL_BeginGPUCopyPass");
    }
    uint32_t offset = 0u;
    for (const auto &[index, b] : copies)
    {
        SDL_GPUTextureRegion region{};
        region.texture = m_gpuTargets[b.target].texture;
        region.x = uint32_t(b.x) * s;
        region.y = uint32_t(b.y) * s;
        region.w = b.width * s;
        region.h = b.height * s;
        region.d = 1u;
        SDL_GPUTextureTransferInfo destination{};
        destination.transfer_buffer = m_depthDownload;
        destination.offset = offset;
        destination.pixels_per_row = region.w;
        destination.rows_per_layer = region.h;
        SDL_DownloadFromGPUTexture(pass, &region, &destination);
        offset += region.w * region.h * uint32_t(sizeof(float));
    }
    SDL_EndGPUCopyPass(pass);
    m_depthFence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
    if (!m_depthFence)
        return fail("SDL_SubmitGPUCommandBufferAndAcquireFence");
    m_depthCopied = std::move(copies);
    m_depthCopyScale = s;
    m_depthCounts.copied += m_depthCopied.size();
}

void Renderer::dumpTargets(SDL_GPUDevice *device)
{
    m_dumpTargets = false;
    std::vector<std::tuple<Id, SDL_GPUTexture *, uint32_t, uint32_t>> all;
    all.emplace_back(m_sceneTarget, m_scene, m_sceneWidth, m_sceneHeight);
    for (const auto &[id, t] : m_gpuTargets)
    {
        const auto declared = m_targets.find(id);
        if (!t.texture || declared == m_targets.end() || declared->second.format == PixelFormat::Depth32 ||
            id == m_sceneTarget)
            continue;
        all.emplace_back(id, t.texture, t.width, t.height);
    }
    std::error_code ec;
    std::filesystem::create_directories("build/run/targets", ec);
    for (const auto &[id, texture, w, h] : all)
    {
        if (!texture || w == 0u || h == 0u)
            continue;
        const uint32_t bytes = w * h * 4u;
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        info.size = bytes;
        SDL_GPUTransferBuffer *download = SDL_CreateGPUTransferBuffer(device, &info);
        SDL_GPUCommandBuffer *commands = download ? SDL_AcquireGPUCommandBuffer(device) : nullptr;
        SDL_GPUCopyPass *pass = commands ? SDL_BeginGPUCopyPass(commands) : nullptr;
        SDL_GPUFence *fence = nullptr;
        if (pass)
        {
            SDL_GPUTextureRegion region{};
            region.texture = texture;
            region.w = w;
            region.h = h;
            region.d = 1u;
            SDL_GPUTextureTransferInfo destination{};
            destination.transfer_buffer = download;
            destination.pixels_per_row = w;
            destination.rows_per_layer = h;
            SDL_DownloadFromGPUTexture(pass, &region, &destination);
            SDL_EndGPUCopyPass(pass);
            fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
        }
        else if (commands)
            SDL_CancelGPUCommandBuffer(commands);
        if (fence)
        {
            SDL_WaitForGPUFences(device, true, &fence, 1u);
            SDL_ReleaseGPUFence(device, fence);
            if (const auto *p = static_cast<const uint8_t *>(SDL_MapGPUTransferBuffer(device, download, false)))
            {
                char name[96];
                std::snprintf(name, sizeof(name), "build/run/targets/target%u_%ux%u.ppm", id, w, h);
                if (FILE *f = std::fopen(name, "wb"))
                {
                    std::fprintf(f, "P6\n%u %u\n255\n", w * 2u, h);
                    std::vector<uint8_t> row(size_t(w) * 6u);
                    for (uint32_t y = 0; y < h; ++y)
                    {
                        for (uint32_t x = 0; x < w; ++x)
                        {
                            const uint8_t *px = p + (size_t(y) * w + x) * 4u;
                            std::memcpy(row.data() + x * 3u, px, 3u);
                            row[(w + x) * 3u] = row[(w + x) * 3u + 1u] = row[(w + x) * 3u + 2u] = px[3];
                        }
                        std::fwrite(row.data(), 1, row.size(), f);
                    }
                    std::fclose(f);
                    std::fprintf(stderr, "[target-dump] %s\n", name);
                }
                SDL_UnmapGPUTransferBuffer(device, download);
            }
        }
        if (download)
            SDL_ReleaseGPUTransferBuffer(device, download);
    }
}

SDL_GPUTexture *Renderer::drawOpenFrame(SDL_GPUDevice *device, const std::vector<Id> &targets)
{
    std::string error;
    if (!m_scene || m_frameScale == 0u || !ensureMeshes(device, error))
        return nullptr;
    takeRecords(device);
    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(device);
    if (!commands)
        return nullptr;
    const auto lost = [&](const char *what) {
        std::fprintf(stderr, "[native-pipeline] before a colour read, %s lost: %s\n", what, error.c_str());
    };
    if (!upload(device, commands, error))
    {
        lost("uploads");
        m_uploads.clear();
    }
    if (m_frameReady)
    {
        // Closed, and not shown yet: it comes before this one.
        if (!drawFrame(device, commands, m_frameScale, error))
            lost("a frame");
        m_frameReady = false;
    }
    SDL_GPUTexture *shown = nullptr;
    // With nothing drawn there yet, the target holds the last frame's, as
    // the game's does.
    if (std::any_of(m_meshes.begin(), m_meshes.end(), [&](const MeshDraw &d) {
            return std::find(targets.begin(), targets.end(), d.target) != targets.end();
        }))
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = m_sceneWidth;
        info.height = m_sceneHeight;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        shown = SDL_CreateGPUTexture(device, &info);
        if (shown)
        {
            copyScene(commands, m_scene, shown);
            // Drawn again whole once it closes.
            m_frameMeshes.swap(m_meshes);
            if (!drawFrame(device, commands, m_frameScale, error))
                lost("the open frame");
            m_frameMeshes.swap(m_meshes);
        }
    }
    SDL_SubmitGPUCommandBuffer(commands);
    return shown;
}

void Renderer::copyScene(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *from, SDL_GPUTexture *to)
{
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureLocation source{}, destination{};
    source.texture = from;
    destination.texture = to;
    SDL_CopyGPUTextureToTexture(pass, &source, &destination, m_sceneWidth, m_sceneHeight, 1, false);
    SDL_EndGPUCopyPass(pass);
}

void Renderer::serveColorReads(SDL_GPUDevice *device)
{
    if (m_dumpTargets)
        dumpTargets(device);
    std::vector<std::pair<uint32_t, ColorRead>> waiting;
    ColorMailbox &m = colorMailbox();
    {
        std::lock_guard lock(m.mutex);
        for (const auto &[id, e] : m.entries)
            if (!e.finished)
                waiting.emplace_back(id, e.read);
    }
    if (waiting.empty())
        return;
    const auto finish = [&](uint32_t id, std::vector<uint8_t> &&rgba, bool ok) {
        ++(ok ? m_colorReads : m_colorReadsFailed);
        std::lock_guard lock(m.mutex);
        const auto e = m.entries.find(id);
        if (e == m.entries.end())
            return;
        e->second.finished = true;
        e->second.ok = ok;
        e->second.rgba = std::move(rgba);
    };
    const uint32_t s = std::max<uint32_t>(m_frameScale, 1u);
    std::vector<Id> open;
    for (const auto &[id, read] : waiting)
        if (read.open)
            open.push_back(read.target);
    // The scene as it is shown, while the open frame is drawn over it.
    SDL_GPUTexture *shown = open.empty() ? nullptr : drawOpenFrame(device, open);
    for (const auto &[id, read] : waiting)
    {
        // The scene, or an offscreen target, as last drawn.
        const bool wholeAlpha = storesWholeAlpha(read.target == 0u ? m_sceneTarget : read.target);
        SDL_GPUTexture *texture = nullptr;
        uint32_t texW = 0, texH = 0;
        if (read.target == m_sceneTarget || read.target == 0u)
        {
            texture = m_scene;
            texW = m_sceneWidth;
            texH = m_sceneHeight;
        }
        else if (const auto t = m_gpuTargets.find(read.target); t != m_gpuTargets.end())
        {
            texture = t->second.texture;
            texW = t->second.width;
            texH = t->second.height;
        }
        const Rect &r = read.rect;
        const uint32_t w = uint32_t(std::max(r.x1 - r.x0, 0)), h = uint32_t(std::max(r.y1 - r.y0, 0));
        if (!texture || m_frameScale == 0u || w == 0u || h == 0u || r.x0 < 0 || r.y0 < 0 ||
            uint32_t(r.x1) * s > texW || uint32_t(r.y1) * s > texH)
        {
            finish(id, {}, false);
            continue;
        }
        // Halved on the GPU while the scale is even (a bilinear blit at
        // half size is the mean of each 2 x 2), so a read at 4x downloads
        // the game's size, not 16 times it; an odd factor left (3x, 6x's 3)
        // is averaged below. The EE waits on this read.
        SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(device);
        std::vector<SDL_GPUTexture *> halves;
        SDL_GPUTexture *from = texture;
        uint32_t fromX = uint32_t(r.x0) * s, fromY = uint32_t(r.y0) * s;
        uint32_t left = s;
        while (commands && left % 2u == 0u)
        {
            const uint32_t halfW = w * left / 2u, halfH = h * left / 2u;
            SDL_GPUTextureCreateInfo halfInfo{};
            halfInfo.type = SDL_GPU_TEXTURETYPE_2D;
            halfInfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            halfInfo.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            halfInfo.width = halfW;
            halfInfo.height = halfH;
            halfInfo.layer_count_or_depth = 1;
            halfInfo.num_levels = 1;
            SDL_GPUTexture *half = SDL_CreateGPUTexture(device, &halfInfo);
            if (!half)
                break;
            halves.push_back(half);
            SDL_GPUBlitInfo blit{};
            blit.source.texture = from;
            blit.source.x = fromX;
            blit.source.y = fromY;
            blit.source.w = w * left;
            blit.source.h = h * left;
            blit.destination.texture = half;
            blit.destination.w = halfW;
            blit.destination.h = halfH;
            blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
            blit.filter = SDL_GPU_FILTER_LINEAR;
            SDL_BlitGPUTexture(commands, &blit);
            from = half;
            fromX = fromY = 0u;
            left /= 2u;
        }
        const uint32_t hostW = w * left, hostH = h * left, bytes = hostW * hostH * 4u;
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        info.size = bytes;
        SDL_GPUTransferBuffer *download = commands ? SDL_CreateGPUTransferBuffer(device, &info) : nullptr;
        SDL_GPUCopyPass *pass = download ? SDL_BeginGPUCopyPass(commands) : nullptr;
        SDL_GPUFence *fence = nullptr;
        if (pass)
        {
            SDL_GPUTextureRegion region{};
            region.texture = from;
            region.x = fromX;
            region.y = fromY;
            region.w = hostW;
            region.h = hostH;
            region.d = 1u;
            SDL_GPUTextureTransferInfo destination{};
            destination.transfer_buffer = download;
            destination.pixels_per_row = hostW;
            destination.rows_per_layer = hostH;
            SDL_DownloadFromGPUTexture(pass, &region, &destination);
            SDL_EndGPUCopyPass(pass);
            fence = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
        }
        else if (commands)
            SDL_CancelGPUCommandBuffer(commands);
        std::vector<uint8_t> rgba;
        bool ok = false;
        if (fence)
        {
            SDL_WaitForGPUFences(device, true, &fence, 1u);
            SDL_ReleaseGPUFence(device, fence);
            if (const auto *p = static_cast<const uint8_t *>(SDL_MapGPUTransferBuffer(device, download, false)))
            {
                // Each game pixel the mean of the left x left it covers;
                // alpha from the stored A / 0x80 back to the game's (one
                // kept whole is the game's already).
                rgba.resize(size_t(w) * h * 4u);
                for (uint32_t y = 0; y < h; ++y)
                    for (uint32_t x = 0; x < w; ++x)
                        for (uint32_t c = 0; c < 4u; ++c)
                        {
                            uint32_t sum = 0;
                            for (uint32_t dy = 0; dy < left; ++dy)
                                for (uint32_t dx = 0; dx < left; ++dx)
                                    sum += p[(size_t(y * left + dy) * hostW + x * left + dx) * 4u + c];
                            float v = float(sum) / float(left * left);
                            if (c == 3u && !wholeAlpha)
                                v = v * 128.0f / 255.0f;
                            rgba[(size_t(y) * w + x) * 4u + c] = uint8_t(std::min(v + 0.5f, 255.0f));
                        }
                SDL_UnmapGPUTransferBuffer(device, download);
                ok = true;
            }
        }
        for (SDL_GPUTexture *half : halves)
            SDL_ReleaseGPUTexture(device, half);
        if (download)
            SDL_ReleaseGPUTransferBuffer(device, download);
        if (!ok)
            std::fprintf(stderr, "[native-pipeline] colour read %u failed: %s\n", id, SDL_GetError());
        finish(id, std::move(rgba), ok);
    }
    m.done.notify_all();
    if (!shown)
        return;
    if (SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(device))
    {
        copyScene(commands, shown, m_scene);
        SDL_SubmitGPUCommandBuffer(commands);
    }
    SDL_ReleaseGPUTexture(device, shown);
}

void Renderer::releaseDepth(SDL_GPUDevice *device)
{
    if (m_depthFence)
    {
        SDL_WaitForGPUFences(device, true, &m_depthFence, 1u);
        SDL_ReleaseGPUFence(device, m_depthFence);
    }
    if (m_depthDownload)
        SDL_ReleaseGPUTransferBuffer(device, m_depthDownload);
    m_depthFence = nullptr;
    m_depthDownload = nullptr;
    m_depthDownloadBytes = 0u;
    m_depthCopied.clear();
}

void Renderer::release(SDL_GPUDevice *device)
{
    if (!device)
        return;
    releaseMeshes(device);
    releaseDepth(device);
    m_meshes.clear();
    m_frameMeshes.clear();
    if (m_scene)
        SDL_ReleaseGPUTexture(device, m_scene);
    for (auto &[id, image] : m_images)
        SDL_ReleaseGPUTexture(device, image.texture);
    for (auto &[id, image] : m_palettes)
        SDL_ReleaseGPUTexture(device, image.texture);
    if (m_viewPipeline)
        SDL_ReleaseGPUGraphicsPipeline(device, m_viewPipeline);
    if (m_viewSampler)
        SDL_ReleaseGPUSampler(device, m_viewSampler);
    m_images.clear();
    m_palettes.clear();
    for (Held &held : m_held)
        held = {};
    m_letGo.clear();
    m_recent.clear();
    m_scene = nullptr;
    m_viewPipeline = nullptr;
    m_viewSampler = nullptr;
    m_sceneWidth = m_sceneHeight = 0;
}
} // namespace dq8::gfx::native
