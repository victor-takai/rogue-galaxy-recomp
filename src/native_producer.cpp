#include "native_producer.h"

#if defined(RG_HAS_SDLGPU)

#include <algorithm>
#include <array>
#include <deque>
#include <atomic>
#include <chrono>
#include <map>
#include <set>
#include <string>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "gfx/native/native_pipeline.h"
#include "runtime/gs/ps2_gs_psmct32.h"
#include "runtime/gs/ps2_gs_psmt8.h"
#include "runtime/gs/gs_types.h"
#include "native_effect.h"
#include "draw_state_mirror.h"
#include "flip_pacing.h"
#include "native_regions.h"
#include "native_wholes.h"
#include "vu1_native.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <smmintrin.h>

namespace rg::nativeproducer
{
namespace
{
namespace native = dq8::gfx::native;

constexpr uint32_t kCT32 = 0x00u, kCT16 = 0x02u, kCT16S = 0x0Au, kT8 = 0x13u, kT4 = 0x14u;

struct Counts
{
    uint64_t levels = 0, texturesNew = 0, texturesKnown = 0, texturesResent = 0;
    uint64_t refusedFormat = 0, refusedBytes = 0, refusedLayout = 0;
    uint64_t palettesNew = 0, palettesKnown = 0, palettesRefused = 0;
    uint64_t targetsNew = 0, targetsAuto = 0, targetsGrown = 0, texturesOverTargets = 0;
    uint64_t bytesHashed = 0;
    uint64_t withheldTextures = 0, withheldPalettes = 0, withheldBytes = 0;
    uint64_t passedNotProduced = 0, split = 0, continuedInPacket = 0;
    // Step 4a: VU1 meshes made mesh draws.
    uint64_t meshes = 0, meshesNoState = 0, meshesSplit = 0, meshesOwnModel = 0, meshesNoCamera = 0,
             camerasNew = 0;
    uint64_t materialKnown = 0, textureMiss = 0, textureMissPsm = 0, textureMissTarget = 0, paletteMiss = 0, targetMiss = 0;
    uint64_t unknownBlend = 0, unknownClamp = 0, unknownWriteMask = 0, unknownOther = 0;
    uint64_t triangles = 0, trianglesSkipped = 0, trianglesClipped = 0;
    // Step 5a's survey.
    uint64_t effects[8] = {}; // by command (kSprites ... kComposite, the rest last)
    uint64_t effectOps = 0, opsIntoScene = 0, opsIntoDeclared = 0, opsIntoUndeclared = 0;
    uint64_t opsFromNothing = 0, opsFromTarget = 0, opsFromTexture = 0, opsFromUnknown = 0, opsFromLayer = 0;
    // Step 5b: 2D pieces and effects made window-space mesh draws, and why not.
    uint64_t pieces = 0, piecesMade = 0, piecesNoState = 0, piecesNoTarget = 0, piecesNoSource = 0;
    uint64_t piecesFogged = 0, piecesFromTarget = 0, piecesSubTarget = 0, piecesCt24 = 0;
    uint64_t effectsMade = 0, effectsRefused = 0, opsMade = 0, opsNoTarget = 0, opsNoSource = 0, opsLayer = 0;
    uint64_t opsGreenToAlpha = 0, opsFeedback = 0, opsDepth = 0;
    // Step 5c: object layers.
    uint64_t layersRouted = 0, drawsRouted = 0, tailsMade = 0, tailsBack = 0, tailsEmpty = 0;
    // Step 6: host uploads nobody took, kept as images (hostUpload).
    uint64_t hostUploads = 0, hostRefused = 0, hostBytes = 0, hostTexturesNew = 0, hostTexturesKnown = 0;
    uint64_t hostPalettes = 0, hostReadsRefused = 0;
    // Narrow views: a buffer drawn or read narrower than its target.
    uint64_t viewsNew = 0, viewWrites = 0, viewReads = 0;
    uint64_t targetsFromUpload = 0; // started from a picture uploaded over them (startFromUpload)
    // Stale records made again from what was sent (replaceUpload).
    uint64_t palettesReplaced = 0, texturesReplaced = 0;
    uint64_t palettesInside = 0; // reads of a 16-colour palette a 256-colour one covered (paletteInside)
    uint64_t copiesMirrored = 0, copiesOtherFormat = 0, copiesNoSource = 0, copiesNoDestination = 0;
    // RG_TEX_HOLES.
    HoleCounts holes;
    // Step B1 (RG_NATIVE_TEXTURE_REUSE): levels over 16 KiB, by how their
    // hash was had (Why), the bytes a full hash of each would read and those
    // read, changes seen, and verify's misses.
    uint64_t reuseWhy[10] = {};
    uint64_t reuseBytes = 0, reuseRead = 0, reuseChanged = 0, reuseMissed = 0;
};

struct State
{
    std::mutex mutex;
    // Content (hash and shape) to id, and back, for what the renderer holds.
    std::unordered_map<uint64_t, native::Id> textureIds, paletteIds;
    std::unordered_map<native::Id, uint64_t> textureKeys;
    native::Id nextTexture = 1u, nextPalette = 1u, nextTarget = kSceneTarget + 1u;
    // The game's addresses to ids (step 4's lookups).
    std::unordered_map<uint32_t, std::pair<uint32_t, native::Id>> textureAt; // tbp -> (psm, id)
    std::unordered_map<uint32_t, native::Id> paletteAt;                       // cbp -> id
    std::unordered_map<uint32_t, native::Id> targetAt;                        // base -> id
    std::map<uint32_t, native::Target> targets;                               // base -> as declared
    std::unordered_map<uint32_t, native::Id> depthAt;                         // ZBUF base -> id
    std::unordered_map<uint64_t, native::Id> cameraIds;                       // matrices' hash -> id
    native::Id nextCamera = 1u;
    native::Id lastCamera = 0u; // the newest 3D draw's, for 2D draws that test depth
    // Step 5c: while an object is routed, the draws into `routeBase` go to
    // the layer of its own (`layer`, one target reused: each object's tail
    // is drawn from it, in order, before the next is routed).
    bool routing = false;
    uint32_t routeBase = 0u;
    native::Id layer = 0u;
    uint16_t layerWidth = 0u, layerHeight = 0u;
    int32_t layerBox[4] = {}; // the routed object's, x1 and y1 exclusive
    // Its viewport's depth row (z' = v22 z + v32 w), for depth read back
    // (step 7b).
    float lastDepthScale = 0.0f, lastDepthOffset = 0.0f;
    uint64_t depthReads = 0u, depthAnswered = 0u, depthNoTarget = 0u;
    uint32_t sceneBase = 0u;
    bool sceneBaseKnown = false;
    // Uploads made into records, in the game's order, for takeProduced.
    struct Produced
    {
        uint32_t dbp, dbw, dpsm, width, height;
        bool palette;
        uint32_t key, psm; // the texture's TBP and format, or the palette's CBP
        native::Id id;
        uint64_t hash; // imageHash of the guest memory it was made from
        uint32_t bytes;
    };
    // What GS memory holds as the VIF1 thread sends it on, in the stream's
    // order (takeProduced): the game thread's tables above run a frame of
    // uploads ahead, and the game reuses its texture addresses within one.
    std::unordered_map<uint32_t, std::pair<uint32_t, native::Id>> residentTexture; // tbp -> (psm, id)
    std::unordered_map<uint32_t, native::Id> residentPalette;                       // cbp -> id
    // Those of 256 colours in CT32, which cover three blocks more than their
    // own, kept when a smaller one takes the first; and the 16-colour ones
    // read out of them (id and block -> id).
    struct WidePalette
    {
        native::Id id = 0u;
        uint64_t seq = 0u; // when it was sent, as in takenPaletteSeq
    };
    std::unordered_map<uint32_t, WidePalette> widePalette; // by cbp
    std::unordered_map<uint64_t, native::Id> insidePalettes;
    // When each address was last written, in the stream's order: uploaded
    // (a texture's TBP) or drawn into (a target's base).
    uint64_t sequence = 0u;
    std::unordered_map<uint32_t, uint64_t> uploadedSeq, drawnSeq;
    std::deque<Produced> produced;
    // When the VIF1 thread last took a produced texture (by TBP) or palette
    // (by CBP), against a host image's (step 6).
    std::unordered_map<uint32_t, uint64_t> takenSeq, takenPaletteSeq;
    // Step 6: what host uploads nobody took left in GS memory, one linear
    // image per base and format (the upload's pixels, rows of the buffer
    // width; a byte a texel for the 8- and 4-bit formats), read back by
    // draws of that format and buffer width: as the GS reads what it was
    // written with, no address swizzle is needed.
    struct HostImage
    {
        uint32_t dbw = 1u, psm = 0u, height = 0u;
        std::vector<uint8_t> pixels;
        uint64_t seq = 0u, version = 0u;
    };
    std::map<std::pair<uint32_t, uint32_t>, HostImage> hostImages; // (base, psm)
    // The record last made of an image, by its read (TBP, PSM, TW, TH; or
    // CBP, CPSM, entries), and the image's version then.
    struct HostRecord
    {
        uint64_t version = 0u;
        native::Id id = 0u;
    };
    std::unordered_map<uint64_t, HostRecord> hostTextures, hostPalettes;
    std::set<uint32_t> copiedTo; // local copies' destinations (logged reads)
    // A buffer the game also draws into at a narrower buffer width than its
    // target was declared at (an effect building a 64x64 texture in the
    // corner of a full-screen buffer, then sampling it at that width): a
    // target of its own, by base and width (viewKey), so the full-screen
    // draws do not cover it. Not modelled: a read at one width of what was
    // drawn at another, which the GS's pages fold.
    std::unordered_map<uint32_t, native::Target> views;          // viewKey -> as declared
    std::unordered_map<uint32_t, std::vector<uint32_t>> viewWidths; // base -> widths with a view
    // RG_NATIVE_TEXTURE_DUMP: the records' contents kept, to write out.
    struct Kept
    {
        std::shared_ptr<std::vector<uint8_t>> data;
        uint32_t width = 0u, height = 0u;
        bool indexed = false;
        native::Id palette = 0u; // the record's own, for one sent again
    };
    std::unordered_map<native::Id, Kept> keptTextures, keptPalettes;
    // Every live texture record's texels (a byte a texel, or RGBA8), for
    // local copies (mirrorCopy) and for a record the renderer evicted that
    // GS memory still holds (forgetEvicted sends it again); forgotten with
    // the renderer's other evictions.
    std::unordered_map<native::Id, Kept> texels;
    // Every palette record's colors, for the larger pictures of the art
    // drawn with it (src/native_regions.h).
    std::unordered_map<native::Id, std::shared_ptr<std::vector<uint8_t>>> paletteColors;
    std::set<uint64_t> dumped;
    Counts counts, reported;
    rg::nativeregions::Counts regionsReported;
    rg::nativewholes::Counts wholesReported;
    bool statsSet = false;
};
// RG_NATIVE_TEXTURE_DUMP=tbp,tbp (hex): the textures 2D pieces read there,
// written to build/run/texdump as PPM (colour, and alpha beside it).
const std::vector<uint32_t> &dumpBases()
{
    static const std::vector<uint32_t> bases = [] {
        std::vector<uint32_t> out;
        const char *v = std::getenv("RG_NATIVE_TEXTURE_DUMP");
        while (v && *v)
        {
            char *end = nullptr;
            out.push_back(static_cast<uint32_t>(std::strtoul(v, &end, 16)));
            v = (end && *end == ',') ? end + 1 : nullptr;
        }
        return out;
    }();
    return bases;
}
bool dumpingTextures()
{
    return !dumpBases().empty();
}
// The flip after `touch build/run/dump-now` (0: none yet), whose 2D pieces
// and meshes are logged; it also asks the renderer for its side of that
// frame (build/run/dump-gpu). Checked once a flip.
State &state();
std::string holdingAt(State &s, uint32_t base);
uint64_t triggeredDumpFlip()
{
    static uint64_t checked = 0u, triggered = 0u;
    const uint64_t flip = rg::graphics::guestFlips();
    if (flip != checked)
    {
        checked = flip;
        if (std::remove("build/run/dump-now") == 0)
        {
            triggered = flip + 1u;
            if (FILE *f = std::fopen("build/run/dump-gpu", "w"))
                std::fclose(f);
            std::fprintf(stderr, "[piece-dump] dumping flip %llu\n", (unsigned long long)triggered);
            for (const auto &[base, t] : state().targets)
                std::fprintf(stderr, "[target-map] base %04x -> target %u %ux%u role %d; holds:%s\n", base, t.id,
                             t.width, t.height, int(t.role), holdingAt(state(), base).c_str());
        }
    }
    return triggered;
}
std::atomic<bool> g_drawing{false}; // the game has sent something (prepareRegions)

State &state()
{
    static State instance;
    return instance;
}

// imageHash's mixing: four lanes, 32 bytes a step, then the end.
struct Lanes
{
    static constexpr uint64_t k = 0x9E3779B97F4A7C15ull;
    uint64_t lane[4] = {k, k ^ 1u, k ^ 2u, k ^ 3u};
    void step(const uint8_t *at)
    {
        for (int i = 0; i < 4; ++i)
        {
            uint64_t word;
            std::memcpy(&word, at + i * 8, 8);
            lane[i] = (lane[i] ^ word) * k;
            lane[i] ^= lane[i] >> 29;
        }
    }
    // `left` (0-31) bytes after the steps, as 8-byte words zero-padded.
    uint64_t finish(uint64_t seed, const uint64_t tail[4], size_t left) const
    {
        uint64_t h = seed;
        const auto fold = [&](uint64_t v) {
            h = (h ^ v) * k;
            h ^= h >> 31;
        };
        for (uint64_t v : {lane[0], lane[1], lane[2], lane[3], tail[0]})
            fold(v);
        // A single word held the tail once, and the copy ran past it: a
        // tail of 8 bytes or less hashes as it did.
        for (size_t i = 1u; i < 4u && left > i * 8u; ++i)
            fold(tail[i]);
        return h | 1u;
    }
};

// The identity of an image's bytes, never 0 (as the GS path's named
// textures hashed them; one pass of four lanes, 32 bytes a step).
uint64_t imageHash(const uint8_t *at, size_t size)
{
    Lanes lanes;
    size_t left = size;
    while (left >= 32u)
    {
        lanes.step(at);
        at += 32;
        left -= 32u;
    }
    uint64_t tail[4] = {0u, 0u, 0u, 0u};
    if (left)
        std::memcpy(tail, at, left);
    return lanes.finish(size, tail, left);
}

// Step B1, RG_NATIVE_TEXTURE_REUSE: a texture level over 16 KiB that the
// game uploads frame after frame is not hashed in full each time. Its last
// full hash is kept with the hashes of its 8 row slices (rows y with y mod 8
// the same), and a call reads one slice, in turn: when it matches, the kept
// hash stands. So an edit 8 rows or taller is seen at once and any lasting
// edit within 8 calls; a level checked in neither this flip nor the one
// before, a level a host writer wrote (touched), and every 31st call are
// hashed in full; after a change, the next 30 calls are full ones. The hash
// alone is kept: what follows it (the records, their keys) is as before.
//   1 (or unset) on; 0 off; verify: a level the slice passes is hashed in
//   full too, and that hash used (nothing changes; the misses counted).
enum class Reuse : uint8_t
{
    Off,
    On,
    Verify,
};
Reuse reuseMode()
{
    static const Reuse mode = [] {
        const char *value = std::getenv("RG_NATIVE_TEXTURE_REUSE");
        if (!value || !*value || std::strcmp(value, "1") == 0)
            return Reuse::On;
        if (std::strcmp(value, "verify") == 0)
            return Reuse::Verify;
        return Reuse::Off;
    }();
    return mode;
}

constexpr size_t kAlwaysHashed = 16u * 1024u; // up to this, hashed in full (the VIF1 check's limit)
constexpr uint32_t kSlices = 8u;
constexpr uint8_t kQuiet = 30u; // full hashes after a change before slices again
// Every 31st call of a level is a full hash: odd, so content that
// alternates at one place every 2, 4 or 8 calls meets one in each phase (a
// change hidden from the slices by such a rhythm is seen within about
// period + 1 of them: 62 calls for 2, about 155 for 4 or 8).
constexpr uint8_t kBackstop = 31u;

struct Remembered
{
    const uint8_t *at = nullptr; // null: a free slot
    uint32_t bytes = 0u, pitch = 0u;
    uint64_t hash = 0u; // imageHash, at the last full hash
    uint64_t slice[kSlices] = {};
    uint64_t flip = 0u; // the guest flip of its last check
    uint8_t turn = 0u, quiet = 0u, sinceFull = 0u;
    bool slices = false;  // slice[] is of the bytes `hash` is of
    bool touched = false; // a host writer wrote it since its last check
};
// Open addressing, cleared at three quarters full (a few hundred levels
// over 16 KiB in a session).
constexpr size_t kReuseSlots = 1024u;
struct ReuseTable
{
    std::array<Remembered, kReuseSlots> slot{};
    size_t used = 0u;
};
// The thread that runs the texture hook owns it (guest code runs on one
// thread); another caller hashes in full, and its touched() forgets all.
ReuseTable g_reuse;
std::atomic<bool> g_reuseClaimed{false}, g_touchAll{false};
thread_local int8_t t_reuseOwner = -1;
bool reuseOwner()
{
    if (t_reuseOwner < 0)
        t_reuseOwner = g_reuseClaimed.exchange(true) ? 0 : 1;
    return t_reuseOwner == 1;
}

void reuseClear()
{
    for (Remembered &e : g_reuse.slot)
        e.at = nullptr;
    g_reuse.used = 0u;
}

// How a level's hash was had, counted under the lock.
enum class Why : uint8_t
{
    Whole,       // not cached: hashed in full
    OtherThread, // not the owner's call
    First,       // new to the table
    Reused,      // the slice matched
    Slice,       // the slice differed: hashed in full
    Gap,         // not checked this flip or the one before
    Touched,     // a host writer wrote it
    Quiet,       // changed lately
    Backstop,    // the 31st call
    Recheck,     // its kept hash named no record (texture())
};
struct Seen
{
    Why why = Why::Whole;
    bool changed = false; // its bytes differ from its last full hash
    bool missed = false;  // verify: the slice matched, the bytes had changed
    uint32_t read = 0u;   // bytes read
};

uint64_t sliceSeed(size_t bytes, uint32_t r)
{
    return uint64_t(bytes) ^ (uint64_t(r + 1u) << 56);
}

void prefetchRow(const uint8_t *row, size_t pitch)
{
#if defined(__GNUC__) || defined(__clang__)
    for (size_t x = 0u; x < pitch; x += 64u)
        __builtin_prefetch(row + x);
#else
    (void)row;
    (void)pitch;
#endif
}

// Slice r of a level of `pitch`-byte rows (a multiple of 32): rows r, r + 8,
// r + 16, ... Its rows lie a page or more apart, past the hardware
// prefetcher's reach: the next two are asked for ahead.
uint64_t rowsHash(const uint8_t *at, size_t bytes, size_t pitch, uint32_t r)
{
    Lanes lanes;
    const size_t rows = bytes / pitch;
    const size_t stride = pitch * kSlices;
    if (r + kSlices < rows)
        prefetchRow(at + (r + kSlices) * pitch, pitch);
    for (size_t y = r; y < rows; y += kSlices)
    {
        const uint8_t *row = at + y * pitch;
        if (y + 2u * kSlices < rows)
            prefetchRow(row + 2u * stride, pitch);
        for (size_t x = 0u; x < pitch; x += 32u)
            lanes.step(row + x);
    }
    static constexpr uint64_t none[4] = {0u, 0u, 0u, 0u};
    return lanes.finish(sliceSeed(bytes, r), none, 0u);
}

// imageHash and the 8 slices in one pass.
uint64_t hashAndSlices(const uint8_t *at, size_t bytes, size_t pitch, uint64_t slice[kSlices])
{
    Lanes whole, part[kSlices];
    const size_t rows = bytes / pitch;
    for (size_t y = 0u; y < rows; ++y)
    {
        const uint8_t *row = at + y * pitch;
        Lanes &p = part[y % kSlices];
        for (size_t x = 0u; x < pitch; x += 32u)
        {
            whole.step(row + x);
            p.step(row + x);
        }
    }
    static constexpr uint64_t none[4] = {0u, 0u, 0u, 0u};
    for (uint32_t r = 0u; r < kSlices; ++r)
        slice[r] = part[r].finish(sliceSeed(bytes, r), none, 0u);
    return whole.finish(bytes, none, 0u);
}

Remembered &remembered(const uint8_t *at, uint32_t bytes, uint32_t pitch, bool &fresh)
{
    if (g_touchAll.load(std::memory_order_relaxed) && g_touchAll.exchange(false))
        for (Remembered &e : g_reuse.slot)
            e.touched = true;
    const uint64_t mixed = (uint64_t(reinterpret_cast<uintptr_t>(at)) ^ (uint64_t(bytes) << 32) ^ pitch) *
                           0x9E3779B97F4A7C15ull;
    const size_t start = size_t(mixed >> 54) & (kReuseSlots - 1u);
    size_t i = start;
    for (; g_reuse.slot[i].at; i = (i + 1u) & (kReuseSlots - 1u))
    {
        Remembered &e = g_reuse.slot[i];
        if (e.at == at && e.bytes == bytes && e.pitch == pitch)
        {
            fresh = false;
            return e;
        }
    }
    if (g_reuse.used >= kReuseSlots * 3u / 4u)
    {
        reuseClear();
        i = start;
    }
    Remembered &e = g_reuse.slot[i];
    e = Remembered{};
    e.at = at;
    e.bytes = bytes;
    e.pitch = pitch;
    ++g_reuse.used;
    fresh = true;
    return e;
}

// A remembered level hashed in full: a change starts its quiet calls, and
// its slices are made again in the same pass once it has been quiet.
uint64_t fullCheck(Remembered &e, Seen &seen)
{
    e.touched = false;
    e.sinceFull = 0u;
    uint64_t fresh[kSlices];
    const bool both = !e.slices && e.quiet <= 1u;
    const uint64_t h = both ? hashAndSlices(e.at, e.bytes, e.pitch, fresh) : imageHash(e.at, e.bytes);
    seen.read += e.bytes;
    if (h != e.hash)
    {
        seen.changed = true;
        e.hash = h;
        e.quiet = kQuiet;
        e.slices = false;
        return h;
    }
    if (seen.why == Why::Slice)
    {
        // A slice differed and the whole did not (a collision): its slices
        // are made again.
        e.slices = false;
        return h;
    }
    if (e.quiet > 0u)
        --e.quiet;
    if (both && e.quiet == 0u)
    {
        std::copy(fresh, fresh + kSlices, e.slice);
        e.slices = true;
    }
    return h;
}

[[gnu::noinline]] uint64_t verifyReused(Remembered &e, Seen &seen)
{
    const uint64_t h = imageHash(e.at, e.bytes);
    seen.read += e.bytes;
    if (h == e.hash)
        return h;
    seen.missed = true;
    seen.changed = true;
    static int logged = 0;
    if (logged < 16)
    {
        ++logged;
        unsigned differ = 0u;
        for (uint32_t r = 0u; r < kSlices; ++r)
            if (rowsHash(e.at, e.bytes, e.pitch, r) != e.slice[r])
                differ |= 1u << r;
        std::fprintf(stderr,
                     "[tex-reuse] reused but changed: %p, %u bytes in rows of %u, slices that differ %02x, %u calls "
                     "since its last full hash\n",
                     static_cast<const void *>(e.at), e.bytes, e.pitch, differ, unsigned(e.sinceFull));
    }
    e.hash = h;
    e.quiet = kQuiet;
    e.slices = false;
    return h;
}

// The hash of a texture level of `bytes` in rows of `pitch` (0: rows that do
// not split evenly), at guest flip `flip`: from the table when it can be.
uint64_t levelHash(const uint8_t *at, size_t bytes, size_t pitch, uint64_t flip, Seen &seen)
{
    seen = Seen{};
    if (reuseMode() == Reuse::Off || bytes <= kAlwaysHashed || bytes > 0x40000000u || pitch == 0u ||
        pitch % 32u != 0u || bytes % pitch != 0u || bytes / pitch < kSlices)
    {
        seen.read = static_cast<uint32_t>(std::min<size_t>(bytes, 0xFFFFFFFFu));
        return imageHash(at, bytes);
    }
    if (!reuseOwner())
    {
        seen.why = Why::OtherThread;
        seen.read = static_cast<uint32_t>(bytes);
        return imageHash(at, bytes);
    }
    bool fresh = false;
    Remembered &e = remembered(at, static_cast<uint32_t>(bytes), static_cast<uint32_t>(pitch), fresh);
    const bool gap = !fresh && flip - e.flip > 1u;
    e.flip = flip;
    if (fresh)
    {
        seen.why = Why::First;
        seen.read = static_cast<uint32_t>(bytes);
        e.hash = hashAndSlices(at, bytes, pitch, e.slice);
        e.slices = true;
        // Staggered, so the table's levels do not all go full in one frame.
        e.sinceFull = static_cast<uint8_t>((reinterpret_cast<uintptr_t>(at) >> 6) % (kBackstop - 1u));
        return e.hash;
    }
    if (!gap && !e.touched && e.quiet == 0u && e.slices && e.sinceFull + 1u < kBackstop)
    {
        const uint32_t r = e.turn;
        e.turn = static_cast<uint8_t>((r + 1u) % kSlices);
        ++e.sinceFull;
        seen.read = static_cast<uint32_t>(bytes / kSlices);
        if (rowsHash(at, bytes, pitch, r) == e.slice[r])
        {
            seen.why = Why::Reused;
            return reuseMode() == Reuse::Verify ? verifyReused(e, seen) : e.hash;
        }
        seen.why = Why::Slice;
    }
    else
    {
        seen.why = gap ? Why::Gap : e.touched ? Why::Touched : e.quiet != 0u ? Why::Quiet : Why::Backstop;
    }
    return fullCheck(e, seen);
}

// A reused level whose kept hash names no record (it was evicted and
// forgotten): hashed in full before a record is made, so none is ever made
// of bytes under a hash that is not theirs.
uint64_t levelRecheck(const uint8_t *at, size_t bytes, size_t pitch, Seen &seen)
{
    seen = Seen{};
    seen.why = Why::Recheck;
    bool fresh = false;
    Remembered &e = remembered(at, static_cast<uint32_t>(bytes), static_cast<uint32_t>(pitch), fresh);
    if (fresh)
    {
        seen.read = static_cast<uint32_t>(bytes);
        e.hash = hashAndSlices(at, bytes, pitch, e.slice);
        e.slices = true;
        return e.hash;
    }
    return fullCheck(e, seen);
}

uint64_t keyOf(uint64_t hash, uint32_t a, uint32_t b, uint32_t c)
{
    uint64_t k = hash ^ (uint64_t(a) * 0x9E3779B97F4A7C15ull);
    k ^= (uint64_t(b) << 21) * 0xC2B2AE3D27D4EB4Full;
    k ^= (uint64_t(c) << 42) * 0x165667B19E3779F9ull;
    return k ? k : 1u;
}

// B1's part of the stats line, when it kept any level. Must be 0: verify's
// "reused but changed".
std::string reuseText(const Counts &n, const Counts &r)
{
    uint64_t calls = 0u;
    for (size_t i = 0; i < std::size(n.reuseWhy); ++i)
        calls += n.reuseWhy[i] - r.reuseWhy[i];
    if (calls == 0u)
        return {};
    const auto d = [&](Why why) { return std::to_string(n.reuseWhy[size_t(why)] - r.reuseWhy[size_t(why)]); };
    std::string text = " | texture reuse: reused " + d(Why::Reused) + " of " + std::to_string(calls) +
                       " levels over 16 KiB (read " + std::to_string((n.reuseRead - r.reuseRead) >> 10) + " of " +
                       std::to_string((n.reuseBytes - r.reuseBytes) >> 10) + " KiB); in full: first " + d(Why::First) +
                       ", a slice differed " + d(Why::Slice) + ", a gap " + d(Why::Gap) + ", touched " +
                       d(Why::Touched) + ", quiet " + d(Why::Quiet) + ", every 31st " + d(Why::Backstop) +
                       ", record gone " + d(Why::Recheck) + ", another thread " + d(Why::OtherThread) +
                       "; changed " + std::to_string(n.reuseChanged - r.reuseChanged);
    if (reuseMode() == Reuse::Verify)
        text += " | verify: reused but changed " + std::to_string(n.reuseMissed - r.reuseMissed);
    return text;
}

void countSeen(Counts &c, const Seen &seen, size_t bytes)
{
    if (seen.why == Why::Whole)
        return;
    ++c.reuseWhy[size_t(seen.why)];
    c.reuseBytes += bytes;
    c.reuseRead += seen.read;
    c.reuseChanged += seen.changed ? 1u : 0u;
    c.reuseMissed += seen.missed ? 1u : 0u;
}

// The holes' part of the stats line (RG_TEX_HOLES), when there were any.
// Must be 0 in every log: filled (a hole read; the bytes came from RAM),
// checked uploads over a hole, as packets, never delivered.
std::string holesText(const HoleCounts &n, const HoleCounts &r)
{
    if (n.lists == r.lists && n.covered == r.covered)
        return {};
    const auto d = [](uint64_t a, uint64_t b) { return std::to_string(a - b); };
    const auto k = [](uint64_t a, uint64_t b) { return std::to_string((a - b) >> 10); };
    std::string text = " | holes: " + d(n.spans, r.spans) + " levels in " + d(n.lists, r.lists) + " lists (" +
                       k(n.bytes, r.bytes) + " KiB not copied; notes " + d(n.notes, r.notes) + "), withheld unread " +
                       k(n.covered, r.covered) + " KiB, filled " + d(n.fills, r.fills) + " (" + k(n.filled, r.filled) +
                       " KiB), checked uploads over a hole " + d(n.checked, r.checked) + " B, as packets " +
                       d(n.packets, r.packets) + " B, never delivered " + d(n.undelivered, r.undelivered) +
                       " B (lists that failed " + d(n.threw, r.threw) + " B)";
    if (n.differ != r.differ)
        text += ", differ from RAM " + d(n.differ, r.differ) + " B";
    if (n.poison != r.poison)
        text += ", poison seen " + d(n.poison, r.poison);
    return text;
}

// A mesh's vertices appended to its draw's: position and uv as they are, the
// color capped at the program's colorMax and cut to whole numbers, as the GS
// takes it, and no fog of its own (the default, 255). Each vertex is built
// whole and appended: a resize would first fill the storage, cold from two
// frames ago, with the defaults, then this would write it again.
void appendVertices(std::vector<native::Vertex> &to, const std::vector<GSNativeMesh::Vertex> &corners, __m128 colorMax)
{
    static_assert(offsetof(GSNativeMesh::Vertex, x) == 0 && offsetof(GSNativeMesh::Vertex, u) == 12 &&
                  offsetof(GSNativeMesh::Vertex, v) == 16 && offsetof(GSNativeMesh::Vertex, r) == 20 &&
                  offsetof(GSNativeMesh::Vertex, a) == 32);
    static_assert(offsetof(native::Vertex, position) == 0 && offsetof(native::Vertex, uv) == 12 &&
                  offsetof(native::Vertex, color) == 20 && offsetof(native::Vertex, fog) == 36 &&
                  sizeof(native::Vertex) == 40);
    for (const GSNativeMesh::Vertex &in : corners)
    {
        native::Vertex out;
        unsigned char *at = reinterpret_cast<unsigned char *>(&out);
        const unsigned char *from = reinterpret_cast<const unsigned char *>(&in);
        _mm_storeu_ps(reinterpret_cast<float *>(at), _mm_loadu_ps(reinterpret_cast<const float *>(from)));
        std::memcpy(at + 16, from + 16, sizeof(float));
        const __m128 color = _mm_min_ps(_mm_loadu_ps(reinterpret_cast<const float *>(from + 20)), colorMax);
        _mm_storeu_ps(reinterpret_cast<float *>(at + 20), _mm_round_ps(color, _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC));
        to.push_back(out);
    }
}

// RG_NATIVE_VERTEX_CHECK=1 and RG_SELFTEST=vertices: the record's vertex and
// the copy into it as they were before the vertex was written once (a
// normal, and the storage filled with the defaults first), frozen, to hold
// appendVertices to.
struct OldVertex
{
    float position[3] = {};
    float uv[2] = {};
    float color[4] = {};
    float normal[3] = {};
    float fog = 255.0f;
};

void oldTake(std::vector<OldVertex> &vertices, const std::vector<GSNativeMesh::Vertex> &corners, __m128 colorMax)
{
    const size_t first = vertices.size();
    vertices.resize(first + corners.size());
    OldVertex *out = vertices.data() + first;
    for (const GSNativeMesh::Vertex &in : corners)
    {
        unsigned char *to = reinterpret_cast<unsigned char *>(out++);
        const unsigned char *from = reinterpret_cast<const unsigned char *>(&in);
        _mm_storeu_ps(reinterpret_cast<float *>(to), _mm_loadu_ps(reinterpret_cast<const float *>(from)));
        std::memcpy(to + 16, from + 16, sizeof(float));
        const __m128 color = _mm_min_ps(_mm_loadu_ps(reinterpret_cast<const float *>(from + 20)), colorMax);
        _mm_storeu_ps(reinterpret_cast<float *>(to + 20), _mm_round_ps(color, _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC));
    }
}

// The first vertex whose bits differ in what the GPU takes (position, uv,
// color, fog); past the shorter list's end when none does.
size_t firstDifference(const std::vector<native::Vertex> &now, const std::vector<OldVertex> &old)
{
    const size_t n = std::min(now.size(), old.size());
    for (size_t k = 0; k < n; ++k)
    {
        const native::Vertex &a = now[k];
        const OldVertex &b = old[k];
        if (std::memcmp(a.position, b.position, sizeof(a.position)) != 0 ||
            std::memcmp(a.uv, b.uv, sizeof(a.uv)) != 0 || std::memcmp(a.color, b.color, sizeof(a.color)) != 0 ||
            std::memcmp(&a.fog, &b.fog, sizeof(a.fog)) != 0)
            return k;
    }
    return n;
}

bool vertexCheck()
{
    static const bool on = [] {
        const char *v = std::getenv("RG_NATIVE_VERTEX_CHECK");
        return v && std::strcmp(v, "0") != 0;
    }();
    return on;
}

std::atomic<uint64_t> g_vertexChecked{0}, g_trianglesChecked{0}, g_vertexDiffers{0};
uint64_t g_vertexCheckedReported = 0, g_trianglesCheckedReported = 0;
uint64_t g_vertexDiffersReported = 0; // all three under the state's lock

// RG_NATIVE_VERTEX_CHECK: a mesh draw's vertices against the frozen copy.
void checkVertices(const std::vector<native::Vertex> &now, const std::vector<GSNativeMesh::Vertex> &mesh,
                   const std::vector<GSNativeMesh::Vertex> &cut, __m128 colorMax)
{
    thread_local std::vector<OldVertex> old;
    old.clear();
    oldTake(old, mesh, colorMax);
    oldTake(old, cut, colorMax);
    const size_t at = firstDifference(now, old);
    g_vertexChecked.fetch_add(old.size(), std::memory_order_relaxed);
    if (at == old.size() && now.size() == old.size())
        return;
    if (g_vertexDiffers.fetch_add(1u, std::memory_order_relaxed) < 8u)
        std::fprintf(stderr, "[vertex-check] a draw's vertices differ from the old copy at %zu of %zu (%zu now)\n",
                     at, old.size(), now.size());
}

// The check's part of the stats line, when it is on. Must be 0: draws that
// differ.
std::string vertexCheckText()
{
    if (!vertexCheck())
        return {};
    const uint64_t checked = g_vertexChecked.load(std::memory_order_relaxed);
    const uint64_t triangles = g_trianglesChecked.load(std::memory_order_relaxed);
    const uint64_t differ = g_vertexDiffers.load(std::memory_order_relaxed);
    std::string text = " | vertex check: " + std::to_string(checked - g_vertexCheckedReported) +
                       " vertices, " + std::to_string(triangles - g_trianglesCheckedReported) +
                       " triangles, draws that differ " + std::to_string(differ - g_vertexDiffersReported);
    g_vertexCheckedReported = checked;
    g_trianglesCheckedReported = triangles;
    g_vertexDiffersReported = differ;
    return text;
}

std::string statsLine()
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    const Counts &n = s.counts, &r = s.reported;
    const rg::nativeregions::Counts regions = rg::nativeregions::counts();
    const rg::nativewholes::Counts wholes = rg::nativewholes::counts();
    const auto d = [](uint64_t a, uint64_t b) { return std::to_string(a - b); };
    std::string line = "[native-producer] texture levels " + d(n.levels, r.levels) + ": new " +
                       d(n.texturesNew, r.texturesNew) + ", known " + d(n.texturesKnown, r.texturesKnown) +
                       ", resent " + d(n.texturesResent, r.texturesResent) + ", refused: format " + d(n.refusedFormat, r.refusedFormat) + ", bytes " +
                       d(n.refusedBytes, r.refusedBytes) + ", layout " + d(n.refusedLayout, r.refusedLayout) +
                       " | palettes new " + d(n.palettesNew, r.palettesNew) + ", known " +
                       d(n.palettesKnown, r.palettesKnown) + ", refused " + d(n.palettesRefused, r.palettesRefused) +
                       " | targets new " + d(n.targetsNew, r.targetsNew) + " (undeclared, from their draws " +
                       d(n.targetsAuto, r.targetsAuto) + "; grown to their draws " +
                       d(n.targetsGrown, r.targetsGrown) + ") | hashed " +
                       std::to_string((n.bytesHashed - r.bytesHashed) >> 10) + " KiB" +
                       " | meshes " + d(n.meshes, r.meshes) + ": no draw state " +
                       d(n.meshesNoState, r.meshesNoState) + ", camera and model " + d(n.meshesSplit, r.meshesSplit) +
                       ", a model made from the matrix " + d(n.meshesOwnModel, r.meshesOwnModel) + ", no camera " +
                       d(n.meshesNoCamera, r.meshesNoCamera) + ", cameras new " +
                       d(n.camerasNew, r.camerasNew) + ", material known " + d(n.materialKnown, r.materialKnown) +
                       " (misses: texture " + d(n.textureMiss, r.textureMiss) + " [another format there " +
                       d(n.textureMissPsm, r.textureMissPsm) + ", a render target there " +
                       d(n.textureMissTarget, r.textureMissTarget) + "], palette " +
                       d(n.paletteMiss, r.paletteMiss) + ", target " + d(n.targetMiss, r.targetMiss) +
                       "; unknown: blend " + d(n.unknownBlend, r.unknownBlend) + ", clamp " +
                       d(n.unknownClamp, r.unknownClamp) + ", write mask " + d(n.unknownWriteMask, r.unknownWriteMask) +
                       ", other " + d(n.unknownOther, r.unknownOther) + "), triangles " +
                       d(n.triangles, r.triangles) + " (skipped " + d(n.trianglesSkipped, r.trianglesSkipped) +
                       ", cut " + d(n.trianglesClipped, r.trianglesClipped) + ")" +
                       " | to the GS: effects " + d(n.effects[0], r.effects[0]) + " sprites, " +
                       d(n.effects[1], r.effects[1]) + " route, " + d(n.effects[2], r.effects[2]) + " route end, " +
                       d(n.effects[3], r.effects[3]) + " object tail, " + d(n.effects[4], r.effects[4]) +
                       " composite, " + d(n.effects[7], r.effects[7]) + " other; ops " + d(n.effectOps, r.effectOps) +
                       " into scene " + d(n.opsIntoScene, r.opsIntoScene) + " / declared " +
                       d(n.opsIntoDeclared, r.opsIntoDeclared) + " / undeclared " +
                       d(n.opsIntoUndeclared, r.opsIntoUndeclared) + ", from nothing " +
                       d(n.opsFromNothing, r.opsFromNothing) + " / a target " + d(n.opsFromTarget, r.opsFromTarget) +
                       " / a texture " + d(n.opsFromTexture, r.opsFromTexture) + " / a layer " +
                       d(n.opsFromLayer, r.opsFromLayer) + " / unknown " + d(n.opsFromUnknown, r.opsFromUnknown) +
                       " | sampled a texture uploaded over a target " +
                       d(n.texturesOverTargets, r.texturesOverTargets) + " | 2D pieces " + d(n.pieces, r.pieces) + ": made " + d(n.piecesMade, r.piecesMade) +
                       " (from a target " + d(n.piecesFromTarget, r.piecesFromTarget) + ", as CT24 " +
                       d(n.piecesCt24, r.piecesCt24) + ", fogged " +
                       d(n.piecesFogged, r.piecesFogged) + "), to the GS: no state " +
                       d(n.piecesNoState, r.piecesNoState) + ", target not declared " +
                       d(n.piecesNoTarget, r.piecesNoTarget) + ", source unknown " +
                       d(n.piecesNoSource, r.piecesNoSource) + " (inside a target " +
                       d(n.piecesSubTarget, r.piecesSubTarget) + ") | effects made " +
                       d(n.effectsMade, r.effectsMade) + " (" + d(n.opsMade, r.opsMade) + " ops, " +
                       d(n.opsDepth, r.opsDepth) + " depth tested), to the GS " +
                       d(n.effectsRefused, r.effectsRefused) + ": an op into an undeclared buffer " +
                       d(n.opsNoTarget, r.opsNoTarget) + ", from an unknown one " + d(n.opsNoSource, r.opsNoSource) +
                       ", from an object layer " + d(n.opsLayer, r.opsLayer) + "; made green to alpha " +
                       d(n.opsGreenToAlpha, r.opsGreenToAlpha) + ", made reading their own target " +
                       d(n.opsFeedback, r.opsFeedback) +
                       " | withheld from the GS: textures " + d(n.withheldTextures, r.withheldTextures) +
                       ", palettes " + d(n.withheldPalettes, r.withheldPalettes) + " (" +
                       std::to_string((n.withheldBytes - r.withheldBytes) >> 10) + " KiB); uploads sent on (no record) " +
                       d(n.passedNotProduced, r.passedNotProduced) + "; A+D blocks split (other registers kept) " +
                       d(n.split, r.split) + "; image continued in a packet " +
                       d(n.continuedInPacket, r.continuedInPacket) + " | object layers: routed " +
                       d(n.layersRouted, r.layersRouted) + " (" + d(n.drawsRouted, r.drawsRouted) +
                       " draws), tails made " + d(n.tailsMade, r.tailsMade) + ", put back for packets " +
                       d(n.tailsBack, r.tailsBack) + ", empty " + d(n.tailsEmpty, r.tailsEmpty) +
                       " | host uploads nobody took " + d(n.hostUploads, r.hostUploads) + " (" +
                       std::to_string((n.hostBytes - r.hostBytes) >> 10) + " KiB, refused " +
                       d(n.hostRefused, r.hostRefused) + "): textures made " +
                       d(n.hostTexturesNew, r.hostTexturesNew) + ", known " +
                       d(n.hostTexturesKnown, r.hostTexturesKnown) + ", palettes " +
                       d(n.hostPalettes, r.hostPalettes) + ", reads refused " +
                       d(n.hostReadsRefused, r.hostReadsRefused) +
                       " | targets started from an upload " + d(n.targetsFromUpload, r.targetsFromUpload) +
                       " | stale records made again: palettes " + d(n.palettesReplaced, r.palettesReplaced) +
                       ", textures " + d(n.texturesReplaced, r.texturesReplaced) +
                       " | palettes read inside a larger " + d(n.palettesInside, r.palettesInside) +
                       " | local copies mirrored " +
                       d(n.copiesMirrored, r.copiesMirrored) + ", other format " + d(n.copiesOtherFormat, r.copiesOtherFormat) +
                       ", no source " + d(n.copiesNoSource, r.copiesNoSource) + ", no destination " +
                       d(n.copiesNoDestination, r.copiesNoDestination) + " | larger pictures made " + d(regions.made, s.regionsReported.made) +
                       ", sprites drawn from them " + d(regions.drawn, s.regionsReported.drawn) +
                       " | a pack's whole textures made " + d(wholes.made, s.wholesReported.made) +
                       ", draws from them " + d(wholes.drawn, s.wholesReported.drawn) +
                       " | narrow views new " + d(n.viewsNew, r.viewsNew) + ", draws into them " +
                       d(n.viewWrites, r.viewWrites) + ", reads of them " + d(n.viewReads, r.viewReads) +
                       holesText(n.holes, r.holes) + reuseText(n, r) + vertexCheckText() +
                       " | depth reads (all so far) " +
                       std::to_string(s.depthReads) + ": answered " + std::to_string(s.depthAnswered) +
                       ", no depth target there " + std::to_string(s.depthNoTarget);
    s.reported = s.counts;
    s.regionsReported = regions;
    s.wholesReported = wholes;
    return line;
}

// Locked. An upload made into a record (or known as one), for takeProduced.
void noteProduced(State &s, uint32_t dbp, uint32_t dbw, uint32_t dpsm, uint32_t width, uint32_t height, bool palette,
                  uint32_t key, uint32_t psm, native::Id id, uint64_t hash, uint32_t bytes)
{
    // Never sent ones age out; a bound in case the VIF1 thread takes none.
    if (s.produced.size() >= 8192u)
        s.produced.pop_front();
    s.produced.push_back(
        {dbp & 0x3FFFu, std::max(dbw, 1u), dpsm & 0x3Fu, width, height, palette, key, psm, id, hash, bytes});
}

// Locked. Whether a texture record is what GS memory holds at some address,
// for the game thread (textureAt) or the VIF1 thread (residentTexture).
bool textureNamed(const State &s, native::Id id)
{
    for (const auto &[tbp, at] : s.textureAt)
        if (at.second == id)
            return true;
    for (const auto &[tbp, at] : s.residentTexture)
        if (at.second == id)
            return true;
    return false;
}

// Locked. The renderer's evictions (the oldest records past its budget). One
// that GS memory still holds is sent again under the same id, since draws
// keep naming it and its upload may never come again (text, the HUD, an
// area's textures uploaded once); what GS memory holds is bounded by its
// 4 MiB. The rest are forgotten here, so they are made again when uploaded.
void forgetEvicted(State &s)
{
    for (const native::Id id : native::takeEvicted())
    {
        if (rg::nativeregions::forget(id) || rg::nativewholes::forget(id))
            continue; // asked for again at its next draw
        const auto key = s.textureKeys.find(id);
        if (key == s.textureKeys.end())
            continue;
        const auto kept = s.texels.find(id);
        if (kept != s.texels.end() && kept->second.data && textureNamed(s, id))
        {
            native::Texture record;
            record.id = id;
            record.width = static_cast<uint16_t>(kept->second.width);
            record.height = static_cast<uint16_t>(kept->second.height);
            record.format = kept->second.indexed ? native::PixelFormat::Index8 : native::PixelFormat::Rgba8;
            record.palette = kept->second.palette;
            record.texels = kept->second.data;
            native::push(std::move(record));
            ++s.counts.texturesResent;
            continue;
        }
        s.textureIds.erase(key->second);
        s.textureKeys.erase(key);
        if (kept != s.texels.end())
            s.texels.erase(kept);
    }
    if (!s.statsSet)
    {
        native::setProducerStats(&statsLine);
        s.statsSet = true;
    }
}

uint8_t expand5(uint32_t v)
{
    return static_cast<uint8_t>((v & 31u) << 3);
}

// A CT16 texel as RGBA8 with the game's alpha: A set reads as 0x80. (The GS
// takes TEXA's TA1 and TA0 for set and clear; the game's are 0x80 and 0 where
// it uses CT16, not yet read from its TEXA.)
void ct16(uint16_t v, uint8_t *out)
{
    out[0] = expand5(v);
    out[1] = expand5(v >> 5);
    out[2] = expand5(v >> 10);
    out[3] = (v & 0x8000u) ? 0x80u : 0u;
}

// The byte of a pre-swizzled upload each T8 texel is, as the GS's memory
// lays a CT32 rectangle and reads it back as T8 (relative to the base; a
// page is a page in both). Empty: not that layout.
const std::vector<uint32_t> &unswizzle(const TextureLevel &l)
{
    const std::array<uint32_t, 6> shape = {l.transferWidth, l.transferHeight, std::max(l.transferBufferWidth, 1u),
                                           l.width, l.height, std::max(l.bufferWidth, 1u)};
    static std::map<std::array<uint32_t, 6>, std::vector<uint32_t>> maps; // game thread
    auto known = maps.find(shape);
    if (known != maps.end())
        return known->second;
    if (maps.size() >= 256u)
        maps.clear();
    std::vector<uint32_t> &byteOf = maps[shape];
    uint32_t maxWord = 0u;
    for (uint32_t y = 0u; y < shape[1]; ++y)
        for (uint32_t x = 0u; x < shape[0]; ++x)
            maxWord = std::max(maxWord, GSPSMCT32::addrPSMCT32(0u, shape[2], x, y) >> 2u);
    std::vector<uint32_t> pixelOfWord(size_t(maxWord) + 1u, ~0u);
    for (uint32_t y = 0u; y < shape[1]; ++y)
        for (uint32_t x = 0u; x < shape[0]; ++x)
            pixelOfWord[GSPSMCT32::addrPSMCT32(0u, shape[2], x, y) >> 2u] = y * shape[0] + x;
    byteOf.resize(size_t(shape[3]) * shape[4]);
    for (uint32_t y = 0u; y < shape[4]; ++y)
        for (uint32_t x = 0u; x < shape[3]; ++x)
        {
            const uint32_t address = GSPSMT8::addrPSMT8(0u, shape[5], x, y);
            const uint32_t word = address >> 2u;
            if (word >= pixelOfWord.size() || pixelOfWord[word] == ~0u)
            {
                byteOf.clear();
                return byteOf;
            }
            byteOf[size_t(y) * shape[3] + x] = pixelOfWord[word] * 4u + (address & 3u);
        }
    return byteOf;
}
} // namespace

uint32_t texture(const TextureLevel &l)
{
    if (!native::enabled())
        return 0u;
    const uint32_t psm = l.psm & 0x3Fu;
    const size_t texels = size_t(l.width) * l.height;
    // What it occupies in EE memory, as sent, and its rows' pitch there.
    size_t bytes = 0u, pitch = 0u;
    bool format = true;
    if (l.preSwizzled)
        bytes = size_t(l.transferWidth) * l.transferHeight * 4u, pitch = size_t(l.transferWidth) * 4u;
    else if (psm == kCT32)
        bytes = texels * 4u, pitch = size_t(l.width) * 4u;
    else if (psm == kCT16 || psm == kCT16S)
        bytes = texels * 2u, pitch = size_t(l.width) * 2u;
    else if (psm == kT8)
        bytes = texels, pitch = l.width;
    else if (psm == kT4)
        bytes = (texels + 1u) / 2u, pitch = (l.width & 1u) ? 0u : l.width / 2u;
    else
        format = false;
    const bool fits =
        texels != 0u && bytes != 0u && l.ram && l.ramBytes >= bytes && l.width <= 4096u && l.height <= 4096u;
    // E1: the hash reads guest memory alone, outside the lock the VIF1
    // thread takes for every mesh.
    Seen seen;
    uint64_t hash = 0u;
    if (format && fits)
        hash = levelHash(l.ram, bytes, pitch, rg::graphics::guestFlips(), seen);
    State &s = state();
    std::lock_guard lock(s.mutex);
    forgetEvicted(s);
    ++s.counts.levels;
    if (!format)
    {
        ++s.counts.refusedFormat;
        return 0u;
    }
    if (!fits)
    {
        ++s.counts.refusedBytes;
        return 0u;
    }
    s.counts.bytesHashed += seen.read;
    countSeen(s.counts, seen, bytes);
    const uint32_t kind = psm | (l.preSwizzled ? 0x100u : 0u);
    uint64_t key = keyOf(hash, kind, l.width, l.height);
    auto known = s.textureIds.find(key);
    if (known == s.textureIds.end() && seen.why == Why::Reused)
    {
        hash = levelRecheck(l.ram, bytes, pitch, seen);
        s.counts.bytesHashed += seen.read;
        countSeen(s.counts, seen, bytes);
        key = keyOf(hash, kind, l.width, l.height);
        known = s.textureIds.find(key);
    }
    if (known != s.textureIds.end())
    {
        ++s.counts.texturesKnown;
        s.textureAt[l.tbp] = {psm, known->second};
        noteProduced(s, l.tbp, l.transferBufferWidth, l.transferPsm, l.transferWidth, l.transferHeight, false, l.tbp,
                     psm, known->second, hash, static_cast<uint32_t>(bytes));
        return static_cast<uint32_t>(bytes);
    }
    const native::Id palette = (psm == kT8 || psm == kT4) ? (s.paletteAt.count(l.cbp) ? s.paletteAt[l.cbp] : 0u) : 0u;
    auto out = std::make_shared<std::vector<uint8_t>>();
    native::Texture record;
    record.width = static_cast<uint16_t>(l.width);
    record.height = static_cast<uint16_t>(l.height);
    record.palette = palette;
    if (psm == kCT32 && !l.preSwizzled)
    {
        record.format = native::PixelFormat::Rgba8;
        out->assign(l.ram, l.ram + bytes);
    }
    else if (psm == kCT16 || psm == kCT16S)
    {
        record.format = native::PixelFormat::Rgba8;
        out->resize(texels * 4u);
        for (size_t i = 0; i < texels; ++i)
            ct16(uint16_t(l.ram[i * 2u] | (l.ram[i * 2u + 1u] << 8)), out->data() + i * 4u);
    }
    else if (l.preSwizzled)
    {
        const std::vector<uint32_t> &byteOf = unswizzle(l);
        if (byteOf.empty())
        {
            ++s.counts.refusedLayout;
            return 0u;
        }
        record.format = native::PixelFormat::Index8;
        out->resize(texels);
        for (size_t i = 0; i < texels; ++i)
            (*out)[i] = byteOf[i] < bytes ? l.ram[byteOf[i]] : 0u;
    }
    else if (psm == kT8)
    {
        record.format = native::PixelFormat::Index8;
        out->assign(l.ram, l.ram + bytes);
    }
    else // T4: the low nibble first, widened to a byte each
    {
        record.format = native::PixelFormat::Index8;
        out->resize(texels);
        for (size_t i = 0; i < texels; ++i)
            (*out)[i] = (l.ram[i / 2u] >> ((i & 1u) * 4u)) & 0x0Fu;
    }
    record.id = s.nextTexture++;
    if (dumpingTextures())
        s.keptTextures[record.id] = {out, record.width, record.height,
                                     record.format == native::PixelFormat::Index8};
    s.texels[record.id] = {out, record.width, record.height, record.format == native::PixelFormat::Index8,
                           record.palette};
    record.texels = std::move(out);
    s.textureIds[key] = record.id;
    s.textureKeys[record.id] = key;
    s.textureAt[l.tbp] = {psm, record.id};
    noteProduced(s, l.tbp, l.transferBufferWidth, l.transferPsm, l.transferWidth, l.transferHeight, false, l.tbp, psm,
                 record.id, hash, static_cast<uint32_t>(bytes));
    ++s.counts.texturesNew;
    native::push(std::move(record));
    return static_cast<uint32_t>(bytes);
}

void palette(const uint8_t *ram, uint32_t ramBytes, uint32_t cbp, uint32_t cpsm, uint32_t entries)
{
    if (!native::enabled())
        return;
    cpsm &= 0x3Fu;
    const bool is16 = cpsm == kCT16 || cpsm == kCT16S;
    const uint32_t bytes = entries * (is16 ? 2u : 4u);
    const bool fits = ram && (entries == 16u || entries == 256u) && (cpsm == kCT32 || is16) && ramBytes >= bytes;
    // E1: hashed outside the lock.
    const uint64_t hash = fits ? imageHash(ram, bytes) : 0u;
    State &s = state();
    std::lock_guard lock(s.mutex);
    forgetEvicted(s);
    if (!fits)
    {
        ++s.counts.palettesRefused;
        return;
    }
    s.counts.bytesHashed += bytes;
    const uint64_t key = keyOf(hash, cpsm, entries, 0u);
    if (const auto known = s.paletteIds.find(key); known != s.paletteIds.end())
    {
        ++s.counts.palettesKnown;
        s.paletteAt[cbp] = known->second;
        noteProduced(s, cbp, 1u, cpsm, entries == 256u ? 16u : 8u, entries == 256u ? 16u : 2u, true, cbp, cpsm,
                     known->second, hash, bytes);
        return;
    }
    auto colors = std::make_shared<std::vector<uint8_t>>(entries * 4u);
    for (uint32_t i = 0; i < entries; ++i)
    {
        // CSM1: a 256-entry palette's entries 8-15 and 16-23 of each 32 are
        // stored swapped.
        const uint32_t at = entries == 256u ? ((i & 0xE7u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1)) : i;
        if (is16)
            ct16(uint16_t(ram[at * 2u] | (ram[at * 2u + 1u] << 8)), colors->data() + i * 4u);
        else
            std::copy_n(ram + at * 4u, 4u, colors->data() + i * 4u);
    }
    native::Palette record;
    record.id = s.nextPalette++;
    record.entries = static_cast<uint16_t>(entries);
    if (dumpingTextures())
        s.keptPalettes[record.id] = {colors, record.entries, 1u, false};
    s.paletteColors[record.id] = colors;
    record.colors = std::move(colors);
    s.paletteIds[key] = record.id;
    s.paletteAt[cbp] = record.id;
    noteProduced(s, cbp, 1u, cpsm, entries == 256u ? 16u : 8u, entries == 256u ? 16u : 2u, true, cbp, cpsm,
                 record.id, hash, bytes);
    ++s.counts.palettesNew;
    native::push(std::move(record));
}

void touched(const uint8_t *at, size_t bytes)
{
    if (reuseMode() == Reuse::Off)
        return;
    if (t_reuseOwner != 1)
    {
        // Not the table's thread (or before its first level): every level
        // is hashed in full at its next call.
        g_touchAll.store(true, std::memory_order_relaxed);
        return;
    }
    if (g_reuse.used == 0u)
        return;
    const uintptr_t from = reinterpret_cast<uintptr_t>(at);
    const uintptr_t to = bytes > UINTPTR_MAX - from ? UINTPTR_MAX : from + bytes;
    for (Remembered &e : g_reuse.slot)
    {
        const uintptr_t start = reinterpret_cast<uintptr_t>(e.at);
        if (e.at && start < to && from < start + e.bytes)
            e.touched = true;
    }
}

bool selfTestTextureReuse()
{
    if (reuseMode() == Reuse::Off || !reuseOwner())
    {
        std::fprintf(stderr, "[selftest] texture reuse: off (RG_NATIVE_TEXTURE_REUSE=0), nothing checked\n");
        return false;
    }
    uint64_t rng = 0x243F6A8885A308D3ull;
    const auto next = [&] {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        return rng;
    };
    bool ok = true;
    const auto fail = [&](const char *what, size_t a, size_t b) {
        if (ok)
            std::fprintf(stderr, "[selftest] texture reuse: %s (%zu, %zu)\n", what, a, b);
        ok = false;
    };
    // imageHash against its code before the tail was split into words: the
    // same for every tail of 8 bytes or less.
    std::vector<uint8_t> buffer(1u << 20);
    for (uint8_t &b : buffer)
        b = static_cast<uint8_t>(next());
    const auto before = [](const uint8_t *at, size_t size) {
        constexpr uint64_t k = 0x9E3779B97F4A7C15ull;
        uint64_t lane[4] = {k, k ^ 1u, k ^ 2u, k ^ 3u};
        size_t left = size;
        for (; left >= 32u; at += 32, left -= 32u)
            for (int i = 0; i < 4; ++i)
            {
                uint64_t word;
                std::memcpy(&word, at + i * 8, 8);
                lane[i] = (lane[i] ^ word) * k;
                lane[i] ^= lane[i] >> 29;
            }
        uint64_t tail = 0u;
        std::memcpy(&tail, at, std::min<size_t>(left, 8u));
        uint64_t h = size;
        for (uint64_t v : {lane[0], lane[1], lane[2], lane[3], tail})
        {
            h = (h ^ v) * k;
            h ^= h >> 31;
        }
        return h | 1u;
    };
    for (size_t size = 0u; size < 4096u && ok; ++size)
    {
        const uint8_t *at = buffer.data() + next() % 1024u;
        if (size % 32u <= 8u && imageHash(at, size) != before(at, size))
            fail("imageHash differs from before", size, 0u);
        if (size % 32u > 8u)
        {
            // Every byte of a longer tail counts.
            std::vector<uint8_t> copy(at, at + size);
            const uint64_t h = imageHash(copy.data(), size);
            copy[size - 1u] ^= 0x40u;
            if (imageHash(copy.data(), size) == h)
                fail("a tail byte is not hashed", size, 0u);
        }
    }
    // One pass and the slices against imageHash and rowsHash.
    for (int round = 0; round < 200 && ok; ++round)
    {
        const size_t pitch = 32u * (1u + next() % 64u);
        const size_t rows = 8u + next() % 300u;
        const uint8_t *at = buffer.data() + 32u * (next() % 1024u);
        uint64_t slice[kSlices];
        if (hashAndSlices(at, pitch * rows, pitch, slice) != imageHash(at, pitch * rows))
            fail("one pass differs from imageHash", pitch, rows);
        for (uint32_t r = 0u; r < kSlices; ++r)
            if (slice[r] != rowsHash(at, pitch * rows, pitch, r))
                fail("a slice of the one pass differs from rowsHash", pitch, r);
    }
    // Edits: primed, then edited, a level's hash must come right within 8
    // calls, at once for 8 rows or more, and be right on every call before.
    uint64_t flip = 1000u;
    for (int round = 0; round < 3000 && ok; ++round)
    {
        reuseClear();
        const size_t pitch = 32u * (1u + next() % 64u);
        const size_t rows = std::max<size_t>(8u, (kAlwaysHashed + pitch) / pitch + next() % 200u);
        const size_t bytes = pitch * rows;
        if (bytes > buffer.size())
            continue;
        uint8_t *at = buffer.data() + 32u * (next() % ((buffer.size() - bytes) / 32u + 1u));
        Seen seen;
        // Primed, then a few calls so the turn is anywhere.
        const int calls = static_cast<int>(next() % 12u);
        for (int i = 0; i <= calls; ++i)
            if (levelHash(at, bytes, pitch, ++flip, seen) != imageHash(at, bytes))
                fail("an unedited level's hash is wrong", pitch, rows);
        const size_t height = 1u + next() % 20u;
        const size_t top = next() % (rows - std::min(rows, height) + 1u);
        for (size_t y = top; y < std::min(rows, top + height); ++y)
            at[y * pitch + next() % pitch] ^= static_cast<uint8_t>(1u + next() % 255u);
        const uint64_t truth = imageHash(at, bytes);
        int took = 0;
        while (took < 64 && levelHash(at, bytes, pitch, ++flip, seen) != truth)
            ++took;
        if (took >= (height >= kSlices ? 1 : static_cast<int>(kSlices)))
            fail("an edit was seen late", height, static_cast<size_t>(took));
    }
    // A gap of a flip: hashed in full, its slices kept; touched: in full.
    {
        reuseClear();
        uint8_t *at = buffer.data();
        const size_t pitch = 256u, bytes = 256u * 128u;
        Seen seen;
        levelHash(at, bytes, pitch, ++flip, seen);
        flip += 2u;
        levelHash(at, bytes, pitch, flip, seen);
        if (seen.why != Why::Gap)
            fail("a gap was not hashed in full", 0u, size_t(seen.why));
        levelHash(at, bytes, pitch, ++flip, seen);
        if (seen.why != Why::Reused)
            fail("a gap lost the slices", 0u, size_t(seen.why));
        touched(at + 1000u, 4u);
        levelHash(at, bytes, pitch, ++flip, seen);
        if (seen.why != Why::Touched)
            fail("a touched level was not hashed in full", 0u, size_t(seen.why));
        // Two shapes at one place: each keeps its own entry.
        levelHash(at, bytes / 2u, pitch, ++flip, seen);
        for (int i = 0; i < 4; ++i)
        {
            levelHash(at, bytes, pitch, ++flip, seen);
            const Why a = seen.why;
            levelHash(at, bytes / 2u, pitch, flip, seen);
            if (a == Why::First || seen.why == Why::First)
                fail("two shapes at one place are hashed in full", size_t(a), size_t(seen.why));
        }
        // Rows that are not a multiple of 32 bytes: never kept.
        levelHash(at, 200u * 100u, 200u, ++flip, seen);
        if (seen.why != Why::Whole)
            fail("a pitch not a multiple of 32 was kept", 200u, size_t(seen.why));
        // A record gone: the recheck hashes in full, the true hash.
        levelHash(at, bytes, pitch, ++flip, seen);
        at[3u * pitch] ^= 1u;
        if (levelRecheck(at, bytes, pitch, seen) != imageHash(at, bytes))
            fail("the recheck is not the true hash", 0u, 0u);
        at[3u * pitch] ^= 1u;
    }
    // Two images alternating at one place, differing in one row, every
    // call, or 2 or 4 calls each: the full hashes see it, in any phase.
    for (int round = 0; round < 192 && ok; ++round)
    {
        reuseClear();
        uint8_t *at = buffer.data() + 64u * round;
        const size_t pitch = 512u, bytes = 512u * 64u;
        const size_t row = next() % 64u;
        const int half = 1 << (round % 3); // calls of each image
        const int bound = (half == 1 ? 2 : 5) * kBackstop + 2 * static_cast<int>(kSlices);
        Seen seen;
        levelHash(at, bytes, pitch, ++flip, seen);
        int calls = 0;
        bool seenB = false;
        for (; calls < 400 && !seenB; ++calls)
        {
            const bool b = (calls / half) % 2 == 1;
            at[row * pitch] ^= b ? 0x80u : 0u;
            const uint64_t h = levelHash(at, bytes, pitch, flip += (calls % 2 == 0), seen);
            seenB = b && h == imageHash(at, bytes);
            at[row * pitch] ^= b ? 0x80u : 0u;
        }
        if (!seenB || calls > bound)
            fail("an alternation was not seen", static_cast<size_t>(half), static_cast<size_t>(calls));
    }
    reuseClear();
    if (ok)
        std::printf("[selftest] texture reuse: hashes, slices, edits, gaps, touches, shapes and alternations hold\n");
    return ok;
}

bool selfTestVertices()
{
    // Random lists, a mesh's and what slot E cut, of values the VU1 can hand
    // over and some it should not (NaN, infinities, signed zeros, tiny and
    // huge numbers, colors just under and over a whole number), under caps
    // of each kind, against the frozen copy (oldTake) bit for bit.
    uint64_t seed = 0x9E3779B97F4A7C15ull;
    const auto next = [&seed] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    const auto bits = [](uint32_t b) {
        float f;
        std::memcpy(&f, &b, sizeof(f));
        return f;
    };
    const float odd[] = {0.0f,       -0.0f,      1.0f,       -1.0f,      127.5f,     128.0f,  254.99998f,
                         255.0f,     255.00002f, 256.0f,     0.49999997f, 0.5f,       1e-40f, -1e-40f,
                         3.4e38f,    -3.4e38f,   bits(0x7F800000u), bits(0xFF800000u), bits(0x7FC00000u),
                         bits(0xFFC00001u), bits(0x7F800001u)};
    const auto value = [&]() -> float {
        switch (next() % 4u)
        {
        case 0:
            return odd[next() % std::size(odd)];
        case 1:
            return bits(static_cast<uint32_t>(next())); // any bits
        case 2:
            return static_cast<float>(static_cast<int64_t>(next() % 600001u) - 100000) / 256.0f;
        default:
            return static_cast<float>(next() % 4096u) / 8.0f - 64.0f;
        }
    };
    const auto corners = [&](std::vector<GSNativeMesh::Vertex> &list, uint32_t most) {
        list.resize(next() % (most + 1u));
        for (GSNativeMesh::Vertex &v : list)
            for (float *f : {&v.x, &v.y, &v.z, &v.u, &v.v, &v.r, &v.g, &v.b, &v.a, &v.depth})
                *f = value();
    };
    std::vector<GSNativeMesh::Vertex> mesh, cut;
    std::vector<native::Vertex> now;
    std::vector<OldVertex> old;
    uint64_t vertices = 0u;
    for (int round = 0; round < 20000; ++round)
    {
        corners(mesh, 80u);
        corners(cut, 12u);
        float caps[4];
        for (float &c : caps)
            c = next() % 3u == 0u ? value() : next() % 2u ? 255.0f : 128.0f;
        const __m128 colorMax = _mm_loadu_ps(caps);
        now.clear();
        now.reserve(mesh.size() + cut.size());
        appendVertices(now, mesh, colorMax);
        appendVertices(now, cut, colorMax);
        old.clear();
        oldTake(old, mesh, colorMax);
        oldTake(old, cut, colorMax);
        const size_t at = firstDifference(now, old);
        if (now.size() != old.size() || at != old.size())
        {
            std::fprintf(stderr, "[selftest] vertices: round %d differs at %zu of %zu (%zu now)\n", round, at,
                         old.size(), now.size());
            return false;
        }
        vertices += now.size();
    }
    std::printf("[selftest] vertices: %llu vertices in 20000 draws match the old copy bit for bit\n",
                static_cast<unsigned long long>(vertices));
    return true;
}

namespace
{
// Locked. target()'s declaration; the id.
native::Id declare(State &s, uint32_t base, uint32_t width, uint32_t height, uint32_t psm, int kind)
{
    native::Target record;
    record.role = kind == 1 ? native::TargetRole::SceneColor
                  : kind == 2 ? native::TargetRole::Display
                              : native::TargetRole::Offscreen;
    // The scene is one buffer: the first the game names as its frame.
    // Another named so (CBlur's 02a40 is) is a buffer of its own; sharing
    // the scene's id, a copy into it overwrote the scene.
    if (record.role == native::TargetRole::SceneColor)
    {
        if (!s.sceneBaseKnown)
        {
            s.sceneBase = base;
            s.sceneBaseKnown = true;
        }
        else if (base != s.sceneBase)
            record.role = native::TargetRole::Offscreen;
    }
    // The scene's own buffer, named some other way (a full-screen effect takes
    // the frame it draws into from a descriptor), is still the scene. It got a
    // new id at each such name and the next frame named it back: a new GPU
    // target every frame, never released, and the effect's draws in it lost.
    if (record.role != native::TargetRole::SceneColor && s.sceneBaseKnown && base == s.sceneBase)
        return kSceneTarget;
    record.width = static_cast<uint16_t>(std::min<uint32_t>(width, 4096u));
    record.height = static_cast<uint16_t>(std::min<uint32_t>(height, 4096u));
    record.format = (psm & 0x30u) == 0x30u ? native::PixelFormat::Depth32 : native::PixelFormat::Rgba8;
    auto at = s.targetAt.find(base);
    // A buffer other than the scene is used past the size it is named with
    // (draws below a layer's height): it keeps the largest it was named or
    // drawn at, so it never shrinks.
    if (const auto before = s.targets.find(base);
        before != s.targets.end() && record.role != native::TargetRole::SceneColor &&
        before->second.role != native::TargetRole::SceneColor)
    {
        record.width = std::max(record.width, before->second.width);
        record.height = std::max(record.height, before->second.height);
    }
    if (record.role == native::TargetRole::SceneColor)
        record.id = kSceneTarget;
    else if (at != s.targetAt.end() && at->second != kSceneTarget)
        record.id = at->second;
    else
        record.id = s.nextTarget++;
    const auto before = s.targets.find(base);
    const bool same = before != s.targets.end() && before->second.id == record.id &&
                      before->second.role == record.role && before->second.width == record.width &&
                      before->second.height == record.height && before->second.format == record.format;
    s.targetAt[base] = record.id;
    if (same)
        return record.id;
    s.targets[base] = record;
    ++s.counts.targetsNew;
    native::push(native::Target(record));
    return record.id;
}

// Locked. The target at `base`; one the game never named is declared from
// what draws into it (counted), and one drawn past its size grows to it.
native::Id targetForUnrouted(State &s, uint32_t base, uint32_t width, uint32_t height, uint32_t psm);

// Locked. The layer target, declared at least as large as the routed buffer.
native::Id layerTarget(State &s, uint32_t width, uint32_t height)
{
    if (s.layer == 0u)
        s.layer = s.nextTarget++;
    if (width > s.layerWidth || height > s.layerHeight)
    {
        s.layerWidth = static_cast<uint16_t>(std::min<uint32_t>(std::max<uint32_t>(width, s.layerWidth), 4096u));
        s.layerHeight = static_cast<uint16_t>(std::min<uint32_t>(std::max<uint32_t>(height, s.layerHeight), 4096u));
        native::Target record;
        record.id = s.layer;
        record.role = native::TargetRole::Offscreen;
        record.width = s.layerWidth;
        record.height = s.layerHeight;
        native::push(native::Target(record));
        ++s.counts.targetsNew;
    }
    return s.layer;
}

// Locked. A draw into the buffer at `base`: its target, or the object's
// layer while one is routed there.
native::Id targetFor(State &s, uint32_t base, uint32_t width, uint32_t height, uint32_t psm)
{
    const native::Id id = targetForUnrouted(s, base, width, height, psm);
    if (!s.routing || base != s.routeBase || id == 0u)
        return id;
    ++s.counts.drawsRouted;
    const auto declared = s.targets.find(base);
    return layerTarget(s, declared != s.targets.end() ? declared->second.width : width,
                       declared != s.targets.end() ? declared->second.height : height);
}

native::Id targetForUnrouted(State &s, uint32_t base, uint32_t width, uint32_t height, uint32_t psm)
{
    if (const auto at = s.targetAt.find(base); at != s.targetAt.end())
    {
        const auto declared = s.targets.find(base);
        if (declared != s.targets.end() && declared->second.role != native::TargetRole::SceneColor &&
            (width > declared->second.width || height > declared->second.height))
        {
            ++s.counts.targetsGrown;
            const int kind = declared->second.role == native::TargetRole::Display ? 2 : 0;
            return declare(s, base, std::max<uint32_t>(width, declared->second.width),
                           std::max<uint32_t>(height, declared->second.height), psm, kind);
        }
        return at->second;
    }
    if (width == 0u || height == 0u)
        return 0u;
    ++s.counts.targetsAuto;
    return declare(s, base, width, height, psm, 0);
}
uint32_t viewKey(uint32_t base, uint32_t fbw)
{
    return 0x80000000u | (std::min(std::max(fbw, 1u), 63u) << 16) | (base & 0xFFFFu);
}

// Locked. A draw or read at `base` with buffer width `fbw` (64-pixel
// units) narrower than the base's target: one for a view (State::views).
bool narrow(State &s, uint32_t base, uint32_t fbw)
{
    const auto t = s.targets.find(base);
    return t != s.targets.end() && t->second.role != native::TargetRole::SceneColor &&
           std::max(fbw, 1u) * 64u < t->second.width;
}

// Locked. The view at (base, fbw), declared, or grown to `width` x `height`.
native::Id viewTarget(State &s, uint32_t base, uint32_t fbw, uint32_t width, uint32_t height)
{
    fbw = std::max(fbw, 1u);
    width = std::min(std::min(width, fbw * 64u), 4096u);
    height = std::min(std::max(height, 1u), 4096u);
    native::Target &v = s.views[viewKey(base, fbw)];
    if (v.id != 0u && width <= v.width && height <= v.height)
        return v.id;
    if (v.id == 0u)
    {
        v.id = s.nextTarget++;
        s.viewWidths[base].push_back(fbw);
        ++s.counts.viewsNew;
    }
    v.role = native::TargetRole::Offscreen;
    v.format = native::PixelFormat::Rgba8;
    v.width = static_cast<uint16_t>(std::max<uint32_t>(width, v.width));
    v.height = static_cast<uint16_t>(std::max<uint32_t>(height, v.height));
    native::push(native::Target(v));
    return v.id;
}

// Locked. A window-space rectangle into `target` (x1, y1 exclusive): a clear
// to transparent black, or, with `source` or `texture`, that target's or that
// texture's same pixels copied.
native::MeshDraw rectDraw(native::Id target, const int32_t box[4], native::Id source, native::Id texture = 0u)
{
    native::MeshDraw draw;
    native::takeStorage(draw.vertices, draw.indices, 4u, 6u);
    draw.target = target;
    native::Material &m = draw.material;
    const bool copies = source != 0u || texture != 0u;
    if (copies)
    {
        m.sourceTarget = source;
        m.texture = texture;
        m.textureWidth = m.textureHeight = 1u; // texel UVs
        m.function = native::TextureFunction::Decal;
        m.textureAlpha = true;
    }
    m.colorWrite = 0xFu;
    m.known = true;
    const float x0 = float(box[0]), y0 = float(box[1]), x1 = float(box[2]), y1 = float(box[3]);
    const float corners[4][2] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
    draw.vertices.resize(4);
    for (int v = 0; v < 4; ++v)
    {
        native::Vertex &out = draw.vertices[v];
        out.position[0] = out.uv[0] = corners[v][0];
        out.position[1] = out.uv[1] = corners[v][1];
        for (float &c : out.color)
            c = copies ? 128.0f : 0.0f;
    }
    draw.indices = {0u, 1u, 2u, 1u, 3u, 2u};
    draw.scissor = {box[0], box[1], box[2], box[3]};
    draw.fog[0] = draw.fog[1] = 255.0f;
    return draw;
}

// Locked. Before a draw into the buffer at `base` (its target, or its view of
// width `fbw`, by `key`): the picture the game uploaded there since it last
// drew into it, which is what the GS's memory holds. An explosion's flash is
// made so: its picture sent over the last frame's, then more added to it;
// without this the passes added to their own sum, frame after frame, to
// white. Only a 32-bit picture as wide as the buffer, laid out as it is.
void startFromUpload(State &s, uint32_t base, uint32_t key, uint32_t fbw, native::Id target)
{
    if (target == kSceneTarget || (target == s.layer && s.layer != 0u))
        return;
    const auto uploaded = s.uploadedSeq.find(base);
    if (uploaded == s.uploadedSeq.end())
        return;
    const auto drawn = s.drawnSeq.find(key);
    if (drawn != s.drawnSeq.end() && drawn->second > uploaded->second)
        return;
    const auto taken = s.takenSeq.find(base);
    const auto resident = s.residentTexture.find(base);
    if (taken == s.takenSeq.end() || taken->second != uploaded->second || resident == s.residentTexture.end() ||
        resident->second.first != kCT32)
        return; // the last upload was no such picture
    const auto kept = s.texels.find(resident->second.second);
    if (kept == s.texels.end() || kept->second.indexed || kept->second.width != std::max(fbw, 1u) * 64u)
        return;
    const int32_t box[4] = {0, 0, int32_t(kept->second.width), int32_t(kept->second.height)};
    native::MeshDraw draw = rectDraw(target, box, 0u, resident->second.second);
    native::push(std::move(draw));
    ++s.counts.targetsFromUpload;
}

} // namespace

void target(uint32_t base, uint32_t bufferWidth, uint32_t width, uint32_t height, uint32_t psm, int kind)
{
    if (!native::enabled() || width == 0u || height == 0u)
        return;
    State &s = state();
    std::lock_guard lock(s.mutex);
    (void)bufferWidth;
    declare(s, base, width, height, psm, kind);
}

namespace
{
// Locked. A palette sent on to GS memory, in the stream's order.
void holdPalette(State &s, uint32_t cbp, native::Id id, uint32_t psm, uint32_t entries)
{
    s.residentPalette[cbp] = id;
    s.takenPaletteSeq[cbp] = ++s.sequence;
    if (entries != 256u)
        return; // over the first block alone: the others keep what they held
    if (psm == kCT32)
        s.widePalette[cbp] = {id, s.sequence};
    else
        s.widePalette.erase(cbp);
}
} // namespace

bool takeProduced(uint32_t dbp, uint32_t dbw, uint32_t dpsm, uint32_t width, uint32_t height, bool &palette,
                  uint64_t &hash, uint32_t &bytes)
{
    if (!native::enabled())
        return false;
    State &s = state();
    std::lock_guard lock(s.mutex);
    constexpr size_t kLookahead = 64u;
    const size_t limit = std::min(s.produced.size(), kLookahead);
    for (size_t i = 0; i < limit; ++i)
    {
        const State::Produced &p = s.produced[i];
        if (p.dbp == (dbp & 0x3FFFu) && p.dbw == std::max(dbw, 1u) && p.dpsm == (dpsm & 0x3Fu) && p.width == width &&
            p.height == height)
        {
            palette = p.palette;
            hash = p.hash;
            bytes = p.bytes;
            if (p.palette)
            {
                holdPalette(s, p.key, p.id, p.dpsm, p.width * p.height);
            }
            else
            {
                s.residentTexture[p.key] = {p.psm, p.id};
                s.uploadedSeq[p.key] = s.takenSeq[p.key] = ++s.sequence;
            }
            // The ones before it were never sent (docs/NATIVE-PIPELINE.md
            // step 6, "produced levels never taken"): the first few, by shape.
            static uint32_t told = 0u;
            for (size_t j = 0; j < i && told < 8u; ++j, ++told)
            {
                const State::Produced &q = s.produced[j];
                std::fprintf(stderr,
                             "[native-producer] produced, never taken: DBP %04x DBW %u DPSM %02x %ux%u%s; the next "
                             "taken: DBP %04x DBW %u DPSM %02x %ux%u\n",
                             q.dbp, q.dbw, q.dpsm, q.width, q.height, q.palette ? " (palette)" : "", p.dbp, p.dbw,
                             p.dpsm, p.width, p.height);
            }
            s.produced.erase(s.produced.begin(), s.produced.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            return true;
        }
    }
    return false;
}

void replaceUpload(bool palette, uint32_t dbp, uint32_t dpsm, uint32_t width, uint32_t height, const uint8_t *data,
                   uint32_t bytes)
{
    if (!native::enabled() || !data)
        return;
    State &s = state();
    std::lock_guard lock(s.mutex);
    forgetEvicted(s);
    dpsm &= 0x3Fu;
    const uint64_t hash = imageHash(data, bytes);
    if (palette)
    {
        const uint32_t entries = width * height;
        const bool is16 = dpsm == kCT16 || dpsm == kCT16S;
        if ((entries != 16u && entries != 256u) || (dpsm != kCT32 && !is16) || bytes < entries * (is16 ? 2u : 4u))
            return;
        const uint64_t key = keyOf(hash, dpsm, entries, 0u);
        native::Id id = 0u;
        if (const auto known = s.paletteIds.find(key); known != s.paletteIds.end())
            id = known->second;
        else
        {
            auto colors = std::make_shared<std::vector<uint8_t>>(entries * 4u);
            for (uint32_t i = 0; i < entries; ++i)
            {
                const uint32_t at = entries == 256u ? ((i & 0xE7u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1)) : i;
                if (is16)
                    ct16(uint16_t(data[at * 2u] | (data[at * 2u + 1u] << 8)), colors->data() + i * 4u);
                else
                    std::copy_n(data + at * 4u, 4u, colors->data() + i * 4u);
            }
            native::Palette record;
            record.id = id = s.nextPalette++;
            record.entries = static_cast<uint16_t>(entries);
            if (dumpingTextures())
                s.keptPalettes[record.id] = {colors, record.entries, 1u, false};
            s.paletteColors[record.id] = colors;
            record.colors = std::move(colors);
            s.paletteIds[key] = record.id;
            native::push(std::move(record));
        }
        holdPalette(s, dbp, id, dpsm, entries);
        ++s.counts.palettesReplaced;
        return;
    }
    // A texture: only one sent as the format it is read in (not pre-swizzled).
    const auto resident = s.residentTexture.find(dbp);
    if (resident == s.residentTexture.end() || resident->second.first != dpsm)
        return;
    const size_t texels = size_t(width) * height;
    native::Texture record;
    auto out = std::make_shared<std::vector<uint8_t>>();
    if (dpsm == kCT32 && bytes >= texels * 4u)
    {
        record.format = native::PixelFormat::Rgba8;
        out->assign(data, data + texels * 4u);
    }
    else if ((dpsm == kCT16 || dpsm == kCT16S) && bytes >= texels * 2u)
    {
        record.format = native::PixelFormat::Rgba8;
        out->resize(texels * 4u);
        for (size_t i = 0; i < texels; ++i)
            ct16(uint16_t(data[i * 2u] | (data[i * 2u + 1u] << 8)), out->data() + i * 4u);
    }
    else if (dpsm == kT8 && bytes >= texels)
    {
        record.format = native::PixelFormat::Index8;
        out->assign(data, data + texels);
    }
    else if (dpsm == kT4 && bytes >= (texels + 1u) / 2u)
    {
        record.format = native::PixelFormat::Index8;
        out->resize(texels);
        for (size_t i = 0; i < texels; ++i)
            (*out)[i] = (data[i / 2u] >> ((i & 1u) * 4u)) & 0x0Fu;
    }
    else
        return;
    const uint64_t key = keyOf(hash, dpsm, width, height);
    native::Id id = 0u;
    if (const auto known = s.textureIds.find(key); known != s.textureIds.end())
        id = known->second;
    else
    {
        record.width = static_cast<uint16_t>(width);
        record.height = static_cast<uint16_t>(height);
        record.id = id = s.nextTexture++;
        if (dumpingTextures())
            s.keptTextures[record.id] = {out, record.width, record.height,
                                         record.format == native::PixelFormat::Index8};
        s.texels[record.id] = {out, record.width, record.height, record.format == native::PixelFormat::Index8};
        record.texels = std::move(out);
        s.textureIds[key] = record.id;
        s.textureKeys[record.id] = key;
        native::push(std::move(record));
    }
    resident->second.second = id;
    s.uploadedSeq[dbp] = s.takenSeq[dbp] = ++s.sequence;
    ++s.counts.texturesReplaced;
}

void noteWithheld(bool palette, uint32_t imageBytes)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    ++(palette ? s.counts.withheldPalettes : s.counts.withheldTextures);
    s.counts.withheldBytes += imageBytes;
}

void notePassed(Passed why)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    (void)why;
    ++s.counts.passedNotProduced;
}

void noteSplit()
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    ++s.counts.split;
}

void noteContinuedInPacket()
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    ++s.counts.continuedInPacket;
}

void noteHoles(const HoleCounts &c)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    HoleCounts &h = s.counts.holes;
    h.lists += c.lists;
    h.notes += c.notes;
    h.spans += c.spans;
    h.bytes += c.bytes;
    h.covered += c.covered;
    h.filled += c.filled;
    h.fills += c.fills;
    h.checked += c.checked;
    h.packets += c.packets;
    h.undelivered += c.undelivered;
    h.threw += c.threw;
    h.differ += c.differ;
    h.poison += c.poison;
}

namespace
{
// A 4x4 of row vectors from VU1 data memory, quads `first` to `first + 3`.
void quadsMatrix(const uint8_t *vu1, uint32_t first, float out[16])
{
    std::memcpy(out, vu1 + first * 16u, 16u * sizeof(float));
}

void multiply(const float a[16], const float b[16], float out[16])
{
    float r[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r[i * 4 + j] = a[i * 4 + 0] * b[0 * 4 + j] + a[i * 4 + 1] * b[1 * 4 + j] + a[i * 4 + 2] * b[2 * 4 + j] +
                           a[i * 4 + 3] * b[3 * 4 + j];
    std::memcpy(out, r, sizeof(r));
}

// Gauss-Jordan with partial pivoting; false when `m` is singular.
bool invert(const float m[16], float out[16])
{
    double a[4][8];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 8; ++j)
            a[i][j] = j < 4 ? m[i * 4 + j] : (j - 4 == i ? 1.0 : 0.0);
    for (int c = 0; c < 4; ++c)
    {
        int pivot = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::fabs(a[r][c]) > std::fabs(a[pivot][c]))
                pivot = r;
        if (std::fabs(a[pivot][c]) < 1e-12)
            return false;
        if (pivot != c)
            for (int j = 0; j < 8; ++j)
                std::swap(a[c][j], a[pivot][j]);
        const double d = a[c][c];
        for (int j = 0; j < 8; ++j)
            a[c][j] /= d;
        for (int r = 0; r < 4; ++r)
            if (r != c && a[r][c] != 0.0)
            {
                const double f = a[r][c];
                for (int j = 0; j < 8; ++j)
                    a[r][j] -= f * a[c][j];
            }
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            out[i * 4 + j] = static_cast<float>(a[i][j + 4]);
    return true;
}

// `m` followed by the window's offset: x - ofx and y - ofy after the divide.
void foldOffset(float m[16], float ofx, float ofy)
{
    for (int i = 0; i < 4; ++i)
    {
        m[i * 4 + 0] -= m[i * 4 + 3] * ofx;
        m[i * 4 + 1] -= m[i * 4 + 3] * ofy;
    }
}

// Whether model x view x window is the program's own matrix (68-71), column
// by column within 2e-3 of the column's largest entry, or of what the sums
// round: an area lies tens of thousands of units from the origin, so a piece
// whose own origin falls on the camera's plane leaves a w near 0 out of terms
// that large. Judged by the entries alone, such a piece went missing for the
// frames its origin crossed the plane.
bool sameMatrix(const float model[16], const float view[16], const float window[16], const float (&b)[4][4])
{
    float scene[16], a[16], terms[16] = {};
    multiply(model, view, scene);
    multiply(scene, window, a);
    const auto within = [&](float rounding) {
        for (int j = 0; j < 4; ++j)
        {
            float scale = 0.0f;
            for (int i = 0; i < 4; ++i)
                scale = std::max(scale, std::fabs(b[i][j]));
            for (int i = 0; i < 4; ++i)
                if (!(std::fabs(a[i * 4 + j] - b[i][j]) <= 2e-3f * scale + rounding * terms[i * 4 + j] + 1e-6f))
                    return false;
        }
        return true;
    };
    if (within(0.0f))
        return true;
    float sizes[3][16]; // the sums' terms, all added
    for (int i = 0; i < 16; ++i)
    {
        sizes[0][i] = std::fabs(model[i]);
        sizes[1][i] = std::fabs(view[i]);
        sizes[2][i] = std::fabs(window[i]);
    }
    multiply(sizes[0], sizes[1], terms);
    multiply(terms, sizes[2], terms);
    return within(2.5e-7f);
}

// The model that view x window makes into the program's matrix; false when
// those two have no inverse.
bool modelOf(const float (&whole)[4][4], const float view[16], const float window[16], float model[16])
{
    float scene[16], back[16];
    multiply(view, window, scene);
    if (!invert(scene, back))
        return false;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += double(whole[i][k]) * back[k * 4 + j];
            model[i * 4 + j] = static_cast<float>(sum);
        }
    return true;
}

native::Compare alphaCompare(uint32_t atst)
{
    static constexpr native::Compare table[8] = {
        native::Compare::Never,        native::Compare::Always,  native::Compare::Less,
        native::Compare::LessEqual,    native::Compare::Equal,   native::Compare::GreaterEqual,
        native::Compare::Greater,      native::Compare::NotEqual};
    return table[atst & 7u];
}

bool indexedPsm(uint32_t psm)
{
    return psm == kT8 || psm == kT4 || psm == 0x1Bu || psm == 0x24u || psm == 0x2Cu;
}

// The blend ALPHA means, (A - B) * C + D; A, B, D: 0 Cs, 1 Cd, 2 zero; C:
// 0 As, 1 Ad, 2 FIX. Every such equation is Cs * Fs + Cd * Fd, each factor
// 0, 1, C, 1 - C or -C: a GPU blend, a negative factor its op's subtract.
// False for C 3 (reserved) and a factor of 1 + C (A and D both Cs or Cd),
// which a GPU blend has no factor for.
bool blendOf(uint64_t alpha, native::Material &m)
{
    const uint32_t a = alpha & 3u, b = (alpha >> 2) & 3u, c = (alpha >> 4) & 3u, d = (alpha >> 6) & 3u;
    m.blending = true;
    m.blendFactor = static_cast<uint8_t>((alpha >> 32) & 0xFFu);
    // The coefficient of a color (0 Cs, 1 Cd): k1 * C + k0.
    const auto coefficient = [&](uint32_t color, int &k1, int &k0) {
        k1 = (a == color ? 1 : 0) - (b == color ? 1 : 0);
        k0 = d == color ? 1 : 0;
    };
    const native::BlendFactor withC = c == 0u ? native::BlendFactor::SrcAlpha
                                      : c == 1u ? native::BlendFactor::DstAlpha
                                                : native::BlendFactor::Fixed;
    const native::BlendFactor withoutC = c == 0u ? native::BlendFactor::InvSrcAlpha
                                         : c == 1u ? native::BlendFactor::InvDstAlpha
                                                   : native::BlendFactor::InvFixed;
    bool known = c != 3u;
    bool negative[2] = {};
    native::BlendFactor factors[2];
    for (uint32_t color = 0; color < 2u; ++color)
    {
        int k1, k0;
        coefficient(color, k1, k0);
        native::BlendFactor &f = factors[color];
        if (k1 == 0)
            f = k0 ? native::BlendFactor::One : native::BlendFactor::Zero;
        else if (k1 == 1 && k0 == 0)
            f = withC;
        else if (k1 == -1 && k0 == 1)
            f = withoutC;
        else if (k1 == -1 && k0 == 0)
        {
            f = withC;
            negative[color] = true;
        }
        else
        {
            f = native::BlendFactor::One; // 1 + C
            known = false;
        }
    }
    m.srcFactor = factors[0];
    m.dstFactor = factors[1];
    m.blendOp = negative[0] ? native::BlendOp::ReverseSubtract
                : negative[1] ? native::BlendOp::Subtract
                              : native::BlendOp::Add;
    return known;
}

// The alpha, destination alpha and depth tests TEST means, with ZBUF's mask.
bool testOf(uint64_t test, bool zmask, native::Material &m)
{
    if (test & 1u)
    {
        m.alphaTest = alphaCompare(static_cast<uint32_t>(test >> 1));
        m.alphaRef = static_cast<uint8_t>((test >> 4) & 0xFFu);
        static constexpr native::AlphaFail fails[4] = {native::AlphaFail::Nothing, native::AlphaFail::ColorOnly,
                                                      native::AlphaFail::DepthOnly, native::AlphaFail::RgbOnly};
        m.alphaFail = fails[(test >> 12) & 3u];
    }
    const bool zte = ((test >> 16) & 1u) != 0u;
    static constexpr native::Compare depths[4] = {native::Compare::Never, native::Compare::Always,
                                                  native::Compare::GreaterEqual, native::Compare::Greater};
    m.depthTest = zte ? depths[(test >> 17) & 3u] : native::Compare::Always;
    m.depthWrite = !zmask && m.depthTest != native::Compare::Never;
    // DATE, by DATM: the pixels whose alpha bit 7 is DATM's.
    m.destinationAlphaTest = ((test >> 14) & 1u) ? static_cast<int8_t>((test >> 15) & 1u) : int8_t(-1);
    return true;
}

// Locked. The material the draw state means; false where some part of it
// has no exact meaning here (counted by reason).
} // namespace
bool sourceOf(State &s, const GSTex0Reg &t, native::Material &m);
namespace
{
// Locked. A 3D draw's texture as a pack made for PCSX2 redraws it, when one
// does (src/native_wholes.h). Sprites, the game's 2D, stay as they are, as on
// the GS path.
void drawWhole(State &s, const GSTex0Reg &t, native::Material &m)
{
    const bool wanted = rg::nativewholes::wanted();
    if ((!wanted && !rg::nativewholes::dumping()) || m.texture == 0u || m.palette == 0u)
        return;
    const auto held = s.texels.find(m.texture);
    const auto colors = s.paletteColors.find(m.palette);
    if (held == s.texels.end() || !held->second.indexed || !held->second.data || colors == s.paletteColors.end())
        return;
    rg::nativewholes::Source source;
    source.texture = m.texture;
    source.palette = m.palette;
    source.psm = t.psm;
    source.width = 1u << std::min<uint32_t>(t.tw, 10u);
    source.height = 1u << std::min<uint32_t>(t.th, 10u);
    source.indices = held->second.data->data();
    source.heldWidth = held->second.width;
    source.heldHeight = held->second.height;
    source.colors = colors->second->data();
    source.entries = static_cast<uint32_t>(colors->second->size() / 4u);
    if (rg::nativewholes::dumping())
        rg::nativewholes::dump(source);
    rg::nativewholes::Picture picture;
    if (!wanted || !rg::nativewholes::picture(source, s.nextTexture, picture))
        return;
    m.larger = picture.id;
    m.largerNearest = picture.nearest;
}

bool materialOf(State &s, const GSDrawState &state, native::Material &m)
{
    const GSContext &c = state.context;
    bool known = true;
    if (state.prim.tme)
    {
        const GSTex0Reg &t = c.tex0;
        // As a 2D piece's: a target drawn there, a produced texture, or a
        // host upload's image, whichever was written last (sourceOf).
        if (!sourceOf(s, t, m))
        {
            ++s.counts.textureMiss;
            const auto at = s.residentTexture.find(t.tbp0);
            if (at != s.residentTexture.end() && at->second.first != (t.psm & 0x3Fu))
            {
                ++s.counts.textureMissPsm;
                static uint64_t seen[64] = {};
                const uint32_t pair = at->second.first & 0x3Fu;
                if (std::getenv("RG_NATIVE_MESH_DUMP") && !(seen[pair] & (1ull << (t.psm & 0x3Fu))))
                {
                    seen[pair] |= 1ull << (t.psm & 0x3Fu);
                    std::fprintf(stderr, "[mesh-miss] tbp %x recorded psm %x, sampled psm %x tw %u th %u\n", t.tbp0,
                                 pair, t.psm, t.tw, t.th);
                }
            }
            else if (indexedPsm(t.psm) && at != s.residentTexture.end())
                ++s.counts.paletteMiss;
            known = false;
        }
        else if ((t.psm & 0x3Fu) == 0x01u)
        {
            // CT24, a target or a CT32 texture: alpha from TEXA (as piece()).
            m.fixedTextureAlpha = state.texa.ta0;
            m.alphaZeroOnBlack = state.texa.aem;
        }
        else if (m.sourceTarget && (t.psm & 0x3Fu) != 0x00u)
            known = false; // a target read in another format: not modelled
        m.textureWidth = static_cast<uint16_t>(1u << std::min<uint32_t>(t.tw, 10u));
        m.textureHeight = static_cast<uint16_t>(1u << std::min<uint32_t>(t.th, 10u));
        m.linear = state.linearFilter;
        const uint32_t wms = static_cast<uint32_t>(c.clamp & 3u), wmt = static_cast<uint32_t>((c.clamp >> 2) & 3u);
        m.clampU = wms != 0u;
        m.clampV = wmt != 0u;
        // Region clamp and repeat (a tile of a sheet): the renderer's.
        m.wrapU = static_cast<uint8_t>(wms);
        m.wrapV = static_cast<uint8_t>(wmt);
        m.regionU[0] = static_cast<uint16_t>((c.clamp >> 4) & 0x3FFu);
        m.regionU[1] = static_cast<uint16_t>((c.clamp >> 14) & 0x3FFu);
        m.regionV[0] = static_cast<uint16_t>((c.clamp >> 24) & 0x3FFu);
        m.regionV[1] = static_cast<uint16_t>((c.clamp >> 34) & 0x3FFu);
        if ((wms > 1u || wmt > 1u) && m.sourceTarget)
        {
            ++s.counts.unknownClamp; // a target's region: not fetched so
            known = false;
        }
        static constexpr native::TextureFunction functions[4] = {
            native::TextureFunction::Modulate, native::TextureFunction::Decal, native::TextureFunction::Highlight,
            native::TextureFunction::Highlight2};
        m.function = functions[t.tfx & 3u];
        m.textureAlpha = t.tcc != 0u;
        drawWhole(s, t, m);
    }

    if (state.prim.abe && !blendOf(c.alpha, m))
    {
        ++s.counts.unknownBlend;
        known = false;
    }

    m.alphaTopBit = (c.fba & 1u) != 0u;
    if (!testOf(c.test, c.zbuf.zmask, m))
    {
        ++s.counts.unknownOther;
        known = false;
    }

    // FBMSK: a channel is written when none of its bits are masked.
    const uint32_t mask = c.frame.fbmsk;
    m.colorWrite = 0u;
    bool partial = false;
    for (uint32_t ch = 0; ch < 4u; ++ch)
    {
        const uint32_t bits = (mask >> (ch * 8u)) & 0xFFu;
        if (bits == 0u)
            m.colorWrite |= static_cast<uint8_t>(1u << ch);
        else if (bits != 0xFFu)
            partial = true;
    }
    if (partial)
    {
        ++s.counts.unknownWriteMask;
        known = false;
    }
    m.fog = state.prim.fge;
    m.cullBack = false; // the producer's indices already leave out what the program culls
    return known;
}

// Locked. The id of the depth buffer at `base`, declared like the color
// target it is drawn with.
native::Id depthTarget(State &s, uint32_t base, uint32_t colorBase, native::Id color)
{
    const auto at = s.depthAt.find(base);
    if (at != s.depthAt.end())
        return at->second;
    native::Target record;
    record.id = s.nextTarget++;
    record.role = color == kSceneTarget ? native::TargetRole::SceneDepth : native::TargetRole::Offscreen;
    record.format = native::PixelFormat::Depth32;
    record.width = 640u;
    record.height = 448u;
    if (const auto declared = s.targets.find(colorBase); declared != s.targets.end())
    {
        record.width = declared->second.width;
        record.height = declared->second.height;
    }
    s.depthAt.emplace(base, record.id);
    ++s.counts.targetsNew;
    native::push(native::Target(record));
    return record.id;
}

// Locked. The camera's id, a record sent when it is new.
native::Id cameraOf(State &s, const float view[16], const float projection[16], const float viewport[16])
{
    uint64_t hash = 1469598103934665603ull;
    const auto mix = [&](const float *m) {
        for (int i = 0; i < 16; ++i)
        {
            uint32_t bits;
            std::memcpy(&bits, &m[i], 4u);
            hash = (hash ^ bits) * 1099511628211ull;
        }
    };
    mix(view);
    mix(projection);
    mix(viewport);
    const auto at = s.cameraIds.find(hash);
    if (at != s.cameraIds.end())
        return at->second;
    if (s.cameraIds.size() >= native::kCameraWindow) // the renderer keeps no more (native_records.h)
        s.cameraIds.clear();
    native::Camera record;
    record.id = s.nextCamera++;
    std::memcpy(record.view, view, sizeof(record.view));
    std::memcpy(record.projection, projection, sizeof(record.projection));
    std::memcpy(record.viewport, viewport, sizeof(record.viewport));
    s.cameraIds.emplace(hash, record.id);
    ++s.counts.camerasNew;
    native::push(native::Camera(record));
    return record.id;
}
} // namespace

namespace
{
// The clipping the program does itself, in its slot E (VU1 code 6e420ef8,
// docs/VU1-NATIVE.md), for the triangles that cross a plane of its clip
// space: each new corner gets the color and the texture coordinates that far
// along the edge, and only then are colors stepped along the screen. Left to
// the GPU, a wall beside the camera was stepped from its corner behind the
// eye, up to a fifth off in brightness, and some were judged to face away.
struct ClipCorner
{
    GSNativeMesh::Vertex v;
    float clip[4];
};

// The six planes by bit: +x, -x, +y, -y, +z, -z past |w| (the VU's CLIP).
uint32_t clipCodes(__m128 c)
{
    const __m128 sign = _mm_set1_ps(-0.0f);
    const __m128 w = _mm_andnot_ps(sign, _mm_shuffle_ps(c, c, _MM_SHUFFLE(3, 3, 3, 3)));
    const int above = _mm_movemask_ps(_mm_cmpgt_ps(c, w)) & 7;
    const int below = _mm_movemask_ps(_mm_cmplt_ps(c, _mm_or_ps(w, sign))) & 7;
    static constexpr uint8_t kSpread[8] = {0u, 1u, 4u, 5u, 16u, 17u, 20u, 21u}; // x, y, z to bits 0, 2, 4
    return uint32_t(kSpread[above]) | uint32_t(kSpread[below]) << 1;
}

constexpr uint32_t kPastFar = 16u;

// The edge's point on the plane, from the corner inside to the one outside,
// so two triangles that share the edge get the same point.
ClipCorner onPlane(const ClipCorner &in, const ClipCorner &out, uint32_t axis, float sign)
{
    const float from = in.clip[3] - sign * in.clip[axis];
    const float k = from / (from - (out.clip[3] - sign * out.clip[axis]));
    const auto mix = [k](float a, float b) { return a + (b - a) * k; };
    ClipCorner c;
    c.v.x = mix(in.v.x, out.v.x);
    c.v.y = mix(in.v.y, out.v.y);
    c.v.z = mix(in.v.z, out.v.z);
    c.v.u = mix(in.v.u, out.v.u);
    c.v.v = mix(in.v.v, out.v.v);
    c.v.r = mix(in.v.r, out.v.r);
    c.v.g = mix(in.v.g, out.v.g);
    c.v.b = mix(in.v.b, out.v.b);
    c.v.a = mix(in.v.a, out.v.a);
    for (int i = 0; i < 4; ++i)
        c.clip[i] = mix(in.clip[i], out.clip[i]);
    return c;
}

// The triangle cut by every plane, in the program's order (far, near, then
// the sides): its corners, in the order of the fan the program draws. None
// when nothing is left.
void clipTriangle(std::vector<ClipCorner> &corners, std::vector<ClipCorner> &spare)
{
    for (const uint32_t plane : {4u, 5u, 0u, 1u, 2u, 3u})
    {
        const uint32_t bit = 1u << plane, axis = plane / 2u;
        const float sign = (plane & 1u) ? -1.0f : 1.0f;
        spare.clear();
        for (size_t i = 0; i < corners.size(); ++i)
        {
            const ClipCorner &a = corners[i], &b = corners[(i + 1u) % corners.size()];
            const bool aOut = (clipCodes(_mm_loadu_ps(a.clip)) & bit) != 0u;
            const bool bOut = (clipCodes(_mm_loadu_ps(b.clip)) & bit) != 0u;
            if (!aOut)
                spare.push_back(a);
            if (aOut != bOut)
                spare.push_back(aOut ? onPlane(b, a, axis, sign) : onPlane(a, b, axis, sign));
        }
        corners.swap(spare);
        if (corners.size() < 3u)
        {
            corners.clear();
            return;
        }
    }
}

// A mesh draw's triangles: what the program culls left out, and what its
// slot E cuts (clipTriangle) as new corners past the mesh's own.
struct MeshTriangles
{
    std::vector<uint32_t> indices;
    std::vector<GSNativeMesh::Vertex> cut;
    uint64_t skipped = 0u, clipped = 0u;
};

// Slot E's clip space: quads 72-75, x and y times 0.999 (quad 105).
struct ClipSpace
{
    __m128 x, y, z, w;

    explicit ClipSpace(const uint8_t *vu1Data)
    {
        float m[16];
        quadsMatrix(vu1Data, 72u, m);
        x = _mm_loadu_ps(m);
        y = _mm_loadu_ps(m + 4);
        z = _mm_loadu_ps(m + 8);
        w = _mm_loadu_ps(m + 12);
    }

    __m128 at(const GSNativeMesh::Vertex &v) const
    {
        const __m128 xy = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(v.x), x), _mm_mul_ps(_mm_set1_ps(v.y), y));
        const __m128 xyz = _mm_add_ps(xy, _mm_mul_ps(_mm_set1_ps(v.z), z));
        return _mm_mul_ps(_mm_add_ps(xyz, w), _mm_setr_ps(0.999f, 0.999f, 1.0f, 1.0f));
    }
};

// Four vertices' positions, a lane each; past the last vertex, the last again.
struct FourPositions
{
    __m128 x, y, z;

    FourPositions(const GSNativeMesh::Vertex *v, uint32_t k, uint32_t last)
    {
        static_assert(offsetof(GSNativeMesh::Vertex, x) == 0 && sizeof(GSNativeMesh::Vertex) >= 16);
        x = _mm_loadu_ps(&v[k].x);
        y = _mm_loadu_ps(&v[std::min(k + 1u, last)].x);
        z = _mm_loadu_ps(&v[std::min(k + 2u, last)].x);
        __m128 u = _mm_loadu_ps(&v[std::min(k + 3u, last)].x);
        _MM_TRANSPOSE4_PS(x, y, z, u);
    }

    // x * a + y * b + z * c + d, in the VU1's order.
    __m128 through(const __m128 (&m)[4]) const
    {
        const __m128 xy = _mm_add_ps(_mm_mul_ps(x, m[0]), _mm_mul_ps(y, m[1]));
        return _mm_add_ps(_mm_add_ps(xy, _mm_mul_ps(z, m[2])), m[3]);
    }
};

// The lanes one vertex back: the last of `before`, the first three of `now`.
__m128 oneBack(__m128 now, __m128 before)
{
    return _mm_castsi128_ps(_mm_alignr_epi8(_mm_castps_si128(now), _mm_castps_si128(before), 12));
}

// gsNativeMeshSkips for the triangle ending at each vertex from the third
// on, four at a time by the same operations as gsNativeMeshPoint and it: a
// bit a vertex, four a byte. The first two vertices' and those past the
// last are nobody's.
void meshSkips(const GSNativeMesh::Header &h, const GSNativeMesh::Vertex *v, uint32_t count, uint8_t *skips)
{
#if defined(__clang__)
#pragma clang fp contract(off) // rounded as the VU1's separate multiply and add
#endif
    __m128 column[4][4]; // clip x, y, z and w
    for (int i = 0; i < 4; ++i)
        for (int row = 0; row < 4; ++row)
            column[i][row] = _mm_set1_ps(h.matrix[row][i]);
    __m128 scale[3], offset[3];
    for (int i = 0; i < 3; ++i)
    {
        scale[i] = _mm_set1_ps(h.bandScale[i]);
        offset[i] = _mm_set1_ps(h.bandOffset[i] * h.bandScale[i]);
    }
    // The sign flips from a strip's triangle to the next, the second
    // vertex's the header's; a list judged by facing keeps the third's.
    const float odd = h.triangleList ? -h.winding : h.winding;
    const __m128 winding = _mm_setr_ps(-h.winding, odd, -h.winding, odd);
    const __m128 zero = _mm_setzero_ps(), one = _mm_set1_ps(1.0f), sign = _mm_set1_ps(-0.0f);
    const __m128 most = _mm_set1_ps(std::numeric_limits<float>::max());
    __m128 xBefore = zero, yBefore = zero, dxBefore = zero, dyBefore = zero, outsideBefore = zero;
    for (uint32_t k = 0; k < count; k += 4u)
    {
        const FourPositions at(v, k, count - 1u);
        const __m128 w = at.through(column[3]);
        // gsNativeReciprocal: at 0 the most float, with its sign.
        const __m128 q = _mm_blendv_ps(_mm_div_ps(one, w), _mm_or_ps(most, _mm_and_ps(w, sign)),
                                       _mm_cmpeq_ps(w, zero));
        const __m128 x = _mm_mul_ps(at.through(column[0]), q), y = _mm_mul_ps(at.through(column[1]), q);
        __m128 skip = zero;
        if (h.guardBand)
        {
            const __m128 projected[3] = {x, y, _mm_mul_ps(at.through(column[2]), q)};
            __m128 outside = zero;
            for (int i = 0; i < 3; ++i)
            {
                const __m128 g = _mm_add_ps(_mm_mul_ps(projected[i], scale[i]), offset[i]);
                outside = _mm_or_ps(outside, _mm_or_ps(_mm_cmpgt_ps(g, one), _mm_cmplt_ps(g, _mm_set1_ps(-1.0f))));
            }
            const __m128i now = _mm_castps_si128(outside), before = _mm_castps_si128(outsideBefore);
            skip = _mm_or_ps(outside, _mm_castsi128_ps(_mm_or_si128(_mm_alignr_epi8(now, before, 12),
                                                                    _mm_alignr_epi8(now, before, 8))));
            outsideBefore = outside;
        }
        if (h.backface)
        {
            const __m128 dx = _mm_sub_ps(x, oneBack(x, xBefore)), dy = _mm_sub_ps(y, oneBack(y, yBefore));
            const __m128 cross = _mm_sub_ps(_mm_mul_ps(dx, oneBack(dy, dyBefore)),
                                            _mm_mul_ps(oneBack(dx, dxBefore), dy));
            skip = _mm_or_ps(skip, _mm_cmplt_ps(_mm_mul_ps(cross, winding), zero));
            xBefore = x;
            yBefore = y;
            dxBefore = dx;
            dyBefore = dy;
        }
        *skips++ = static_cast<uint8_t>(_mm_movemask_ps(skip));
    }
}

// clipCodes of each vertex in slot E's clip space, four at a time (up to
// three past the last written); the planes some corner is past.
uint32_t meshClipCodes(const ClipSpace &space, const GSNativeMesh::Vertex *v, uint32_t count, uint8_t *codes)
{
    float rows[4][4];
    _mm_storeu_ps(rows[0], space.x);
    _mm_storeu_ps(rows[1], space.y);
    _mm_storeu_ps(rows[2], space.z);
    _mm_storeu_ps(rows[3], space.w);
    __m128 column[4][4];
    for (int i = 0; i < 4; ++i)
        for (int row = 0; row < 4; ++row)
            column[i][row] = _mm_set1_ps(rows[row][i]);
    const __m128 sign = _mm_set1_ps(-0.0f), narrowed = _mm_set1_ps(0.999f);
    __m128i crossed = _mm_setzero_si128();
    for (uint32_t k = 0; k < count; k += 4u)
    {
        const FourPositions at(v, k, count - 1u);
        const __m128 c[3] = {_mm_mul_ps(at.through(column[0]), narrowed),
                             _mm_mul_ps(at.through(column[1]), narrowed), at.through(column[2])};
        const __m128 w = _mm_andnot_ps(sign, at.through(column[3])), minusW = _mm_or_ps(w, sign);
        __m128i code = _mm_setzero_si128();
        for (int i = 0; i < 3; ++i)
        {
            const __m128i above = _mm_castps_si128(_mm_cmpgt_ps(c[i], w));
            const __m128i below = _mm_castps_si128(_mm_cmplt_ps(c[i], minusW));
            code = _mm_or_si128(code, _mm_and_si128(above, _mm_set1_epi32(1 << (2 * i))));
            code = _mm_or_si128(code, _mm_and_si128(below, _mm_set1_epi32(2 << (2 * i))));
        }
        crossed = _mm_or_si128(crossed, code);
        const __m128i words = _mm_packs_epi32(code, code);
        const int bytes = _mm_cvtsi128_si32(_mm_packus_epi16(words, words));
        std::memcpy(codes + k, &bytes, sizeof(bytes));
    }
    alignas(16) uint32_t planes[4];
    _mm_store_si128(reinterpret_cast<__m128i *>(planes), crossed);
    return planes[0] | planes[1] | planes[2] | planes[3];
}

// The triangle ending at vertex k, which crosses a plane of slot E, cut:
// its corners to `cut` and their fan to `cutIndices`; false when nothing of
// it is left or, with cutBackface, what is left faces away.
bool cutTriangle(const GSNativeMesh::Header &h, const ClipSpace &space, bool cutBackface,
                 const std::vector<GSNativeMesh::Vertex> &vertices, uint32_t k, std::vector<GSNativeMesh::Vertex> &cut,
                 std::vector<uint32_t> &cutIndices)
{
    thread_local std::vector<ClipCorner> corners, spare;
    corners.clear();
    for (uint32_t i = k - 2u; i <= k; ++i)
    {
        ClipCorner &corner = corners.emplace_back();
        corner.v = vertices[i];
        corner.v.r = std::fmin(corner.v.r, h.colorMax[0]);
        corner.v.g = std::fmin(corner.v.g, h.colorMax[1]);
        corner.v.b = std::fmin(corner.v.b, h.colorMax[2]);
        corner.v.a = std::fmin(corner.v.a, h.colorMax[3]);
        _mm_storeu_ps(corner.clip, space.at(vertices[i]));
    }
    clipTriangle(corners, spare);
    if (corners.empty())
        return false;
    if (cutBackface)
    {
        // Its facing is the cut polygon's, by its first corners; a strip's
        // alternates from its first triangle.
        const float winding = h.triangleList != 0u || k % 2u == 0u ? -h.winding : h.winding;
        GSNativeMeshPoint first[3];
        for (int i = 0; i < 3; ++i)
            first[i] = gsNativeMeshPoint(h, corners[i].v);
        GSNativeMesh::Header facing = h;
        facing.guardBand = 0u;
        facing.backface = 1u;
        if (gsNativeMeshSkips(facing, first, 2u, winding))
            return false;
    }
    const uint32_t base = static_cast<uint32_t>(vertices.size() + cut.size());
    for (const ClipCorner &corner : corners)
        cut.push_back(corner.v);
    for (uint32_t i = 2u; i < corners.size(); ++i)
        for (const uint32_t at : {0u, i - 1u, i})
            cutIndices.push_back(base + at);
    return true;
}

// The triangles the program draws: a strip's every vertex from the third
// on, a list's every third, less those the program culls (the GS front
// end's rule for this mesh, gsNativeMeshSkips). With `clips`, those that
// cross a plane of slot E's are cut.
void meshTriangles(const GSNativeMesh::Header &h, bool clips, const std::vector<GSNativeMesh::Vertex> &vertices,
                   const uint8_t *vu1Data, MeshTriangles &out)
{
    out.indices.clear();
    out.cut.clear();
    out.skipped = out.clipped = 0u;
    const uint32_t count = static_cast<uint32_t>(vertices.size());
    if (count < 3u)
        return;
    const bool lists = h.triangleList != 0u;
    const uint32_t step = lists ? 3u : 1u;
    thread_local std::vector<uint8_t> skips, codes;
    skips.resize(count / 4u + 1u);
    if (h.guardBand || h.backface)
        meshSkips(h, vertices.data(), count, skips.data());
    else
        std::fill(skips.begin(), skips.end(), uint8_t(0));

    // Kept triangles, written past the kept ones and passed only if kept;
    // a store writes one index too many.
    thread_local std::vector<uint32_t> kept;
    if (kept.size() < size_t(count) * 3u + 4u)
        kept.resize(size_t(count) * 3u + 4u);
    uint32_t *to = kept.data();
    const auto keep = [&to](uint32_t k, uint32_t skip) {
        const __m128i at = _mm_add_epi32(_mm_set1_epi32(static_cast<int>(k)), _mm_setr_epi32(-2, -1, 0, 0));
        _mm_storeu_si128(reinterpret_cast<__m128i *>(to), at);
        to += skip ? 0 : 3;
    };
    const auto culled = [](uint32_t k) { return (uint32_t(skips[k / 4u]) >> (k % 4u)) & 1u; };

    uint32_t crossed = 0u; // the planes some corner is past: with none, no triangle is cut
    if (clips)
    {
        const ClipSpace space(vu1Data);
        codes.resize(size_t(count) + 3u);
        crossed = meshClipCodes(space, vertices.data(), count, codes.data());
        if (crossed != 0u)
        {
            // Slot E has a backface test of its own for what it cuts.
            uint32_t flags;
            std::memcpy(&flags, vu1Data + 87u * 16u + 4u, sizeof(flags));
            for (uint32_t k = 2u; k < count; k += step)
            {
                const uint32_t a = codes[k - 2u], b = codes[k - 1u], c = codes[k];
                uint32_t skip = culled(k);
                if ((a & b & c) != 0u || (h.clips == rg::vu1native::kClipsNotFar && ((a | b | c) & kPastFar) != 0u))
                    skip = 1u;
                else if ((a | b | c) != 0u)
                {
                    skip = 1u; // as it is; drawn cut, if it is drawn
                    if (cutTriangle(h, space, (flags & 0x40u) != 0u, vertices, k, out.cut, out.indices))
                    {
                        ++out.clipped;
                        --out.skipped; // counted below with the rest
                    }
                }
                keep(k, skip);
            }
        }
    }
    if (crossed == 0u)
    {
        if (lists)
            for (uint32_t k = 2u; k < count; k += 3u)
                keep(k, culled(k));
        else
        {
            keep(2u, culled(2u));
            if (count > 3u)
                keep(3u, culled(3u));
            uint32_t k = 4u;
            for (; k + 4u <= count; k += 4u)
            {
                const uint32_t skip = skips[k / 4u];
                if (skip == 0xFu)
                    continue;
                if (skip != 0u)
                {
                    keep(k, skip & 1u);
                    keep(k + 1u, skip & 2u);
                    keep(k + 2u, skip & 4u);
                    keep(k + 3u, skip & 8u);
                    continue;
                }
                const __m128i at = _mm_set1_epi32(static_cast<int>(k));
                __m128i *four = reinterpret_cast<__m128i *>(to);
                _mm_storeu_si128(four, _mm_add_epi32(at, _mm_setr_epi32(-2, -1, 0, -1)));
                _mm_storeu_si128(four + 1, _mm_add_epi32(at, _mm_setr_epi32(0, 1, 0, 1)));
                _mm_storeu_si128(four + 2, _mm_add_epi32(at, _mm_setr_epi32(2, 1, 2, 3)));
                to += 12;
            }
            for (; k < count; ++k)
                keep(k, culled(k));
        }
    }
    const uint32_t drawn = lists ? count / 3u : count - 2u;
    out.skipped += drawn - static_cast<uint64_t>(to - kept.data()) / 3u;
    // The program runs slot E first: what it cut is drawn before the rest.
    out.indices.insert(out.indices.end(), kept.data(), to);
}

// RG_NATIVE_VERTEX_CHECK=1 and RG_SELFTEST=triangles: the triangles as they
// were chosen one at a time, frozen, to hold meshTriangles to.
void oldTriangles(const GSNativeMesh::Header &h, bool clips, const std::vector<GSNativeMesh::Vertex> &vertices,
                  const uint8_t *vu1Data, MeshTriangles &out)
{
    std::vector<uint32_t> &indices = out.indices;
    std::vector<GSNativeMesh::Vertex> &cut = out.cut;
    uint64_t &skipped = out.skipped, &clipped = out.clipped;
    const uint32_t count = static_cast<uint32_t>(vertices.size());
    // The triangles the program draws: a strip's every vertex from the
    // third on, a list's every third, less those the program culls (the
    // GS front end's rule for this mesh, gsNativeMeshSkips).
    const bool culls = h.guardBand || h.backface;
    thread_local std::vector<GSNativeMeshPoint> points;
    if (culls)
    {
        // Only what the skip rule reads (px, py, outside), by the same
        // operations as gsNativeMeshPoint, so the same bits.
        points.resize(count);
        const auto &m = h.matrix;
        for (uint32_t k = 0; k < count; ++k)
        {
#if defined(__clang__)
#pragma clang fp contract(off) // rounded as the VU1's separate multiply and add
#endif
            const GSNativeMesh::Vertex &v = vertices[k];
            float clip[4];
            for (int i = 0; i < 4; ++i)
                clip[i] = v.x * m[0][i] + v.y * m[1][i] + v.z * m[2][i] + m[3][i];
            GSNativeMeshPoint &p = points[k];
            p.q = gsNativeReciprocal(clip[3]);
            p.px = clip[0] * p.q;
            p.py = clip[1] * p.q;
            p.outside = false;
            if (h.guardBand)
            {
                const float projected[3] = {p.px, p.py, clip[2] * p.q};
                for (int i = 0; i < 3; ++i)
                {
                    const float g = projected[i] * h.bandScale[i] + h.bandOffset[i] * h.bandScale[i];
                    p.outside = p.outside || g > 1.0f || g < -1.0f;
                }
            }
        }
    }
    // Slot E's clip space: quads 72-75, x and y times 0.999 (quad 105). It
    // has a backface test of its own for what it cuts (quad 87.y & 0x40).
    thread_local std::vector<std::array<float, 4>> clipAt;
    thread_local std::vector<uint8_t> codes;
    thread_local std::vector<uint32_t> cutIndices;
    cut.clear();
    cutIndices.clear();
    bool cutBackface = false;
    uint32_t crossed = 0u; // the planes some corner is past: with none, no triangle is cut
    if (clips)
    {
        float m[16];
        quadsMatrix(vu1Data, 72u, m);
        uint32_t flags;
        std::memcpy(&flags, vu1Data + 87u * 16u + 4u, sizeof(flags));
        cutBackface = (flags & 0x40u) != 0u;
        clipAt.resize(count);
        codes.resize(count);
        const __m128 mx = _mm_loadu_ps(m), my = _mm_loadu_ps(m + 4), mz = _mm_loadu_ps(m + 8);
        const __m128 mw = _mm_loadu_ps(m + 12), narrowed = _mm_setr_ps(0.999f, 0.999f, 1.0f, 1.0f);
        const GSNativeMesh::Vertex *from = vertices.data();
        std::array<float, 4> *to = clipAt.data();
        uint8_t *code = codes.data();
        for (uint32_t k = 0; k < count; ++k)
        {
            const GSNativeMesh::Vertex &v = from[k];
            const __m128 xy = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(v.x), mx), _mm_mul_ps(_mm_set1_ps(v.y), my));
            const __m128 xyz = _mm_add_ps(xy, _mm_mul_ps(_mm_set1_ps(v.z), mz));
            const __m128 at = _mm_mul_ps(_mm_add_ps(xyz, mw), narrowed);
            _mm_storeu_ps(to[k].data(), at);
            code[k] = static_cast<uint8_t>(clipCodes(at));
            crossed |= code[k];
        }
    }
    const bool lists = h.triangleList != 0u;
    const bool listCull = lists && h.backface;
    float winding = listCull ? -h.winding : h.winding;
    skipped = clipped = 0u;
    indices.clear();
    for (uint32_t k = 1; k < count; ++k)
    {
        const bool judged = !listCull || k % 3u == 2u;
        bool skip = culls && judged && gsNativeMeshSkips(h, points.data(), k, winding);
        const bool drawn = k >= 2u && (lists ? k % 3u == 2u : true);
        bool drawnCut = false;
        if (crossed != 0u && drawn)
        {
            const uint32_t a = codes[k - 2u], b = codes[k - 1u], c = codes[k];
            if ((a & b & c) != 0u || (h.clips == rg::vu1native::kClipsNotFar && ((a | b | c) & kPastFar) != 0u))
                skip = true;
            else if ((a | b | c) != 0u)
            {
                skip = true; // as it is; drawn cut below, if it is drawn
                thread_local std::vector<ClipCorner> corners, spare;
                corners.clear();
                for (uint32_t i = k - 2u; i <= k; ++i)
                {
                    ClipCorner &corner = corners.emplace_back();
                    corner.v = vertices[i];
                    corner.v.r = std::fmin(corner.v.r, h.colorMax[0]);
                    corner.v.g = std::fmin(corner.v.g, h.colorMax[1]);
                    corner.v.b = std::fmin(corner.v.b, h.colorMax[2]);
                    corner.v.a = std::fmin(corner.v.a, h.colorMax[3]);
                    std::copy(clipAt[i].begin(), clipAt[i].end(), corner.clip);
                }
                clipTriangle(corners, spare);
                bool away = corners.empty();
                if (!away && cutBackface)
                {
                    // Its facing is the cut polygon's, by its first corners;
                    // a strip's alternates from its first triangle.
                    const float cutWinding = lists || k % 2u == 0u ? -h.winding : h.winding;
                    GSNativeMeshPoint first[3];
                    for (int i = 0; i < 3; ++i)
                        first[i] = gsNativeMeshPoint(h, corners[i].v);
                    GSNativeMesh::Header facing = h;
                    facing.guardBand = 0u;
                    facing.backface = 1u;
                    away = gsNativeMeshSkips(facing, first, 2u, cutWinding);
                }
                if (!away)
                {
                    const uint32_t base = count + static_cast<uint32_t>(cut.size());
                    for (const ClipCorner &corner : corners)
                        cut.push_back(corner.v);
                    for (uint32_t i = 2u; i < corners.size(); ++i)
                        for (const uint32_t at : {0u, i - 1u, i})
                            cutIndices.push_back(base + at);
                    drawnCut = true;
                }
            }
        }
        if (culls && !listCull)
            winding = -winding;
        if (!drawn)
            continue;
        if (skip)
        {
            ++(drawnCut ? clipped : skipped);
            continue;
        }
        indices.push_back(k - 2u);
        indices.push_back(k - 1u);
        indices.push_back(k);
    }

    // The program runs slot E first: what it cut is drawn before the rest.
    indices.insert(indices.begin(), cutIndices.begin(), cutIndices.end());
}

// Whether two choices of a draw's triangles are the same: the indices, the
// counts and the cut corners bit for bit (a NaN for any NaN: which of two an
// operation returns follows the compiler's order of its operands).
bool sameTriangles(const MeshTriangles &a, const MeshTriangles &b)
{
    if (a.indices != b.indices || a.skipped != b.skipped || a.clipped != b.clipped || a.cut.size() != b.cut.size())
        return false;
    constexpr size_t kFloats = sizeof(GSNativeMesh::Vertex) / sizeof(float);
    for (size_t k = 0; k < a.cut.size(); ++k)
    {
        float x[kFloats], y[kFloats];
        std::memcpy(x, &a.cut[k], sizeof(x));
        std::memcpy(y, &b.cut[k], sizeof(y));
        for (size_t i = 0; i < kFloats; ++i)
            if (std::memcmp(&x[i], &y[i], sizeof(float)) != 0 && !(std::isnan(x[i]) && std::isnan(y[i])))
                return false;
    }
    return true;
}

// RG_NATIVE_VERTEX_CHECK: a mesh draw's triangles against the frozen copy.
void checkTriangles(const GSNativeMesh::Header &h, bool clips, const std::vector<GSNativeMesh::Vertex> &vertices,
                    const uint8_t *vu1Data, const MeshTriangles &now)
{
    thread_local MeshTriangles old;
    oldTriangles(h, clips, vertices, vu1Data, old);
    g_trianglesChecked.fetch_add(old.indices.size() / 3u + old.skipped, std::memory_order_relaxed);
    if (sameTriangles(now, old))
        return;
    if (g_vertexDiffers.fetch_add(1u, std::memory_order_relaxed) < 8u)
        std::fprintf(stderr,
                     "[vertex-check] a draw's triangles differ from the old copy: %zu indices and %zu cut corners, "
                     "%zu and %zu now\n",
                     old.indices.size(), old.cut.size(), now.indices.size(), now.cut.size());
}
} // namespace

bool selfTestTriangles()
{
    // Random strips and lists through random matrices, near enough to the
    // screen that some triangles are kept, culled, past a plane and cut,
    // with some values of any bits, under every mix of the header's flags.
    uint64_t seed = 0x9E3779B97F4A7C15ull;
    const auto next = [&seed] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    const auto within = [&next](float most) {
        return (static_cast<float>(next() % 2000001u) / 1000000.0f - 1.0f) * most;
    };
    const auto any = [&next] {
        const uint32_t odd[] = {0u, 0x80000000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x00000001u, 0x7F7FFFFFu,
                                static_cast<uint32_t>(next())};
        float f;
        std::memcpy(&f, &odd[next() % std::size(odd)], sizeof(f));
        return f;
    };
    std::vector<uint8_t> vu1(16384u);
    std::vector<GSNativeMesh::Vertex> vertices;
    MeshTriangles now, old;
    uint64_t kept = 0u, skipped = 0u, clipped = 0u, edges = 0u;
    for (int round = 0; round < 200000; ++round)
    {
        const bool strange = next() % 8u == 0u; // values of any bits among the rest
        const auto value = [&](float most) { return strange && next() % 16u == 0u ? any() : within(most); };
        GSNativeMesh::Header h;
        float clip[16];
        for (int row = 0; row < 4; ++row)
            for (int i = 0; i < 4; ++i)
            {
                h.matrix[row][i] = value(row == 3 ? 4.0f : 1.0f);
                clip[row * 4 + i] = value(1.0f);
            }
        if (next() % 4u != 0u) // mostly in front of the eye
        {
            h.matrix[3][3] = 4.0f + within(2.0f);
            clip[15] = 1.5f + within(1.0f);
        }
        if (next() % 16u == 0u) // w 0 at every vertex, of either sign
            for (int row = 0; row < 4; ++row)
                h.matrix[row][3] = next() % 2u ? 0.0f : -0.0f;
        std::memcpy(vu1.data() + 72u * 16u, clip, sizeof(clip));
        const uint32_t flags = next() % 2u ? 0x40u : 0u;
        std::memcpy(vu1.data() + 87u * 16u + 4u, &flags, sizeof(flags));
        for (int i = 0; i < 4; ++i)
        {
            h.bandScale[i] = value(1.5f);
            h.bandOffset[i] = value(1.0f);
            h.colorMax[i] = next() % 2u ? 255.0f : 128.0f;
        }
        h.winding = next() % 16u == 0u ? value(1.0f) : next() % 2u ? 1.0f : -1.0f;
        h.guardBand = next() % 2u;
        h.backface = next() % 2u;
        h.triangleList = next() % 4u == 0u;
        h.clips = static_cast<uint32_t>(next() % 3u);
        const bool clips = h.clips != 0u && next() % 8u != 0u;
        const uint32_t count = static_cast<uint32_t>(next() % 84u);
        vertices.resize(count);
        const float spread = next() % 2u ? 1.0f : 0.25f;
        for (GSNativeMesh::Vertex &v : vertices)
        {
            for (float *f : {&v.x, &v.y, &v.z})
                *f = value(spread);
            for (float *f : {&v.u, &v.v})
                *f = value(2.0f);
            for (float *f : {&v.r, &v.g, &v.b, &v.a})
                *f = value(300.0f);
            // Doubled corners, as strips are joined: no facing at all.
            if (&v != vertices.data() && next() % 16u == 0u)
                std::memcpy(&v, &v - 1, sizeof(v));
        }
        meshTriangles(h, clips, vertices, vu1.data(), now);
        oldTriangles(h, clips, vertices, vu1.data(), old);
        if (!sameTriangles(now, old))
        {
            std::fprintf(stderr,
                         "[selftest] triangles: round %d (%u vertices, list %u, guard band %u, backface %u, clips %u) "
                         "differs: %zu indices, %zu cut corners, %llu skipped, %llu cut; %zu, %zu, %llu, %llu now\n",
                         round, count, h.triangleList, h.guardBand, h.backface, clips ? h.clips : 0u,
                         old.indices.size(), old.cut.size(), static_cast<unsigned long long>(old.skipped),
                         static_cast<unsigned long long>(old.clipped), now.indices.size(), now.cut.size(),
                         static_cast<unsigned long long>(now.skipped), static_cast<unsigned long long>(now.clipped));
            return false;
        }
        const uint64_t drawn = count < 3u ? 0u : h.triangleList ? count / 3u : count - 2u;
        kept += drawn - old.skipped - old.clipped;
        skipped += old.skipped;
        clipped += old.clipped;
        edges += count % 4u != 0u;
    }
    if (kept == 0u || skipped == 0u || clipped == 0u || edges == 0u)
    {
        std::fprintf(stderr, "[selftest] triangles: a kind of triangle never came up\n");
        return false;
    }
    std::printf("[selftest] triangles: %llu kept, %llu skipped and %llu cut in 200000 draws, as the old copy's\n",
                static_cast<unsigned long long>(kept), static_cast<unsigned long long>(skipped),
                static_cast<unsigned long long>(clipped));
    return true;
}

namespace
{
// RG_NATIVE_GUARD_CLIPPED=1: the triangles slot E would cut are skipped (for
// comparing).
bool guardClipped()
{
    static const bool on = [] {
        const char *v = std::getenv("RG_NATIVE_GUARD_CLIPPED");
        return v && std::strcmp(v, "0") != 0;
    }();
    return on;
}

// A mesh draw with its triangles made, under its state and camera: the rest
// of `mesh`.
bool finishMesh(native::MeshDraw &draw, const GSNativeMesh::Header &h, const GSDrawState *drawState,
                const uint8_t *vu1Data, uint64_t skipped, uint64_t clipped)
{
    std::memcpy(draw.fog, h.fog, sizeof(draw.fog));

    // The camera and the model, as the game keeps them in VU1 data memory.
    float model[16], view[16], projection[16], viewport[16];
    quadsMatrix(vu1Data, 60u, model);
    quadsMatrix(vu1Data, 24u, view);
    quadsMatrix(vu1Data, 8u, projection);
    quadsMatrix(vu1Data, 4u, viewport);
    // Quads 4-7 are the projection all the way to the window (8-11 times
    // the screen's scale and offset), not a viewport after 8-11: the
    // program's matrix is model x view x (4-7). The camera keeps 8-11 as
    // its clip space and the rest, inverse(8-11) x (4-7), as its viewport.
    float toWindow[16], inverse[16];
    std::memcpy(toWindow, viewport, sizeof(toWindow));
    // A program's matrix that is not their product draws by the model that
    // makes it.
    const bool same = sameMatrix(model, view, toWindow, h.matrix);
    const bool split = (same || modelOf(h.matrix, view, toWindow, model)) && invert(projection, inverse);
    if (split)
        multiply(inverse, toWindow, viewport);

    State &s = state();
    std::lock_guard lock(s.mutex);
    forgetEvicted(s);
    ++s.counts.meshes;
    s.counts.triangles += draw.indices.size() / 3u;
    s.counts.trianglesSkipped += skipped;
    s.counts.trianglesClipped += clipped;
    if (!drawState)
    {
        ++s.counts.meshesNoState;
        native::giveBack(draw.vertices, draw.indices);
        return false;
    }
    const GSContext &c = drawState->context;
    const float ofx = static_cast<float>(c.xyoffset.ofx) / 16.0f;
    const float ofy = static_cast<float>(c.xyoffset.ofy) / 16.0f;
    if (!split) // no camera to draw it by
    {
        ++s.counts.meshesNoCamera;
        native::giveBack(draw.vertices, draw.indices);
        return false;
    }
    foldOffset(viewport, ofx, ofy);
    draw.camera = cameraOf(s, view, projection, viewport);
    s.lastCamera = draw.camera;
    s.lastDepthScale = viewport[10];
    s.lastDepthOffset = viewport[14];
    draw.hasModel = true;
    std::memcpy(draw.model, model, sizeof(draw.model));
    draw.floatDepth = true;
    ++(same ? s.counts.meshesSplit : s.counts.meshesOwnModel);

    bool known = materialOf(s, *drawState, draw.material);
    const uint32_t frameBase = c.frame.fbp * 32u;
    uint32_t seqKey = frameBase; // the buffer's, or its narrow view's
    if (narrow(s, frameBase, c.frame.fbw))
    {
        seqKey = viewKey(frameBase, c.frame.fbw);
        draw.target = viewTarget(s, frameBase, c.frame.fbw, c.scissor.x1 + 1u, c.scissor.y1 + 1u);
        draw.material.depthTest = native::Compare::Always; // a view has no depth of its own
        draw.material.depthWrite = false;
        ++s.counts.viewWrites;
    }
    else
        draw.target = s.targetAt.count(frameBase)
                          ? targetFor(s, frameBase, c.scissor.x1 + 1u, c.scissor.y1 + 1u, c.frame.psm)
                          : 0u;
    if (draw.target == 0u)
    {
        // A buffer the game never named: the renderer has nowhere to draw
        // it, so the GS keeps it (review of #41).
        ++s.counts.targetMiss;
        native::giveBack(draw.vertices, draw.indices);
        return false;
    }
    if (draw.material.depthTest != native::Compare::Always || draw.material.depthWrite)
        draw.depthTarget = depthTarget(s, c.zbuf.zbp * 32u, frameBase, draw.target);
    draw.scissor = {c.scissor.x0, c.scissor.y0, c.scissor.x1 + 1, c.scissor.y1 + 1};
    draw.fogColor[0] = drawState->fogR;
    draw.fogColor[1] = drawState->fogG;
    draw.fogColor[2] = drawState->fogB;
    draw.material.known = known;
    if (known)
        ++s.counts.materialKnown;
    startFromUpload(s, frameBase, seqKey, c.frame.fbw, draw.target);
    if (draw.target != s.layer || s.layer == 0u) // a routed draw leaves the buffer as it was
        s.drawnSeq[seqKey] = ++s.sequence;
    if (const uint64_t dumpFlip = triggeredDumpFlip(); dumpFlip != 0u && rg::graphics::guestFlips() == dumpFlip)
    {
        const GSContext &c = drawState->context;
        const native::Material &m = draw.material;
        uint32_t declaredW = 0u, declaredH = 0u;
        if (m.sourceTarget)
            for (const auto &[base, t] : s.targets)
                if (t.id == m.sourceTarget)
                {
                    declaredW = t.width;
                    declaredH = t.height;
                }
        std::fprintf(stderr,
                     "[mesh-dump] source declared %ux%u | fbp %04x -> target %u depth %u cam %u | tme %d tbp %05x tbw %u psm %02x %ux%u cbp "
                     "%05x csa %u tfx %u tcc %u -> %s %u palette %u | alpha %llx test %llx clamp %llx | %zu vertices%s\n",
                     declaredW, declaredH, c.frame.fbp * 32u, draw.target, draw.depthTarget, draw.camera,
                     int(drawState->prim.tme),
                     c.tex0.tbp0, c.tex0.tbw, c.tex0.psm & 0x3Fu, 1u << c.tex0.tw, 1u << c.tex0.th, c.tex0.cbp,
                     c.tex0.csa, c.tex0.tfx, c.tex0.tcc, m.sourceTarget ? "target" : "texture",
                     m.sourceTarget ? m.sourceTarget : m.texture, m.palette, (unsigned long long)c.alpha,
                     (unsigned long long)c.test, (unsigned long long)c.clamp, draw.vertices.size(),
                     m.known ? "" : " (unknown)");
    }
    native::push(std::move(draw));
    return true;
}
} // namespace

bool mesh(const GSNativeMesh &mesh, const GSDrawState *drawState, const uint8_t *vu1Data, uint32_t source)
{
    if (!native::enabled() || !vu1Data)
        return false;
    // A chunk the program clips (h.clips, its slot E) keeps the triangles
    // crossing the guard band, cut here as the program cuts them
    // (clipTriangle). Skipping them left holes in floors near the camera.
    GSNativeMesh::Header h = mesh.header;
    if (h.clips && !guardClipped())
        h.guardBand = 0u;
    const uint32_t count = static_cast<uint32_t>(mesh.vertices.size());

    // At most a triangle a vertex from the third on (a list's every third).
    const size_t mostIndices = h.triangleList ? count / 3u * 3u : count >= 2u ? (count - 2u) * 3u : 0u;
    native::MeshDraw draw;
    native::takeStorage(draw.vertices, draw.indices, count, mostIndices);
    draw.source = source;
    // The program scales its window depth and caps it (VU quad 87.z, quad
    // 1.y): decals at 1.01 and 1.02 sit in front of their surfaces.
    draw.depthScale = mesh.header.depthScale;
    draw.depthMax = mesh.header.depthMax;

    const bool clips = h.clips != 0u && !guardClipped();
    thread_local MeshTriangles triangles;
    meshTriangles(h, clips, mesh.vertices, vu1Data, triangles);
    if (vertexCheck())
        checkTriangles(h, clips, mesh.vertices, vu1Data, triangles);
    const std::vector<GSNativeMesh::Vertex> &cut = triangles.cut;
    draw.indices.reserve(std::max(mostIndices, triangles.indices.size()));
    draw.indices.insert(draw.indices.end(), triangles.indices.begin(), triangles.indices.end());

    // Each vertex its color whole, as the program hands it to the GS
    // (appendVertices), in the GPU's layout: the renderer copies the list
    // as it is.
    const __m128 colorMax = _mm_loadu_ps(h.colorMax);
    draw.vertices.reserve(count + cut.size());
    appendVertices(draw.vertices, mesh.vertices, colorMax);
    appendVertices(draw.vertices, cut, colorMax);
    if (vertexCheck())
        checkVertices(draw.vertices, mesh.vertices, cut, colorMax);
    return finishMesh(draw, h, drawState, vu1Data, triangles.skipped, triangles.clipped);
}

std::shared_ptr<const native::KeptVertices> keepVertices(const std::vector<std::vector<GSNativeMesh::Vertex>> &pieces,
                                                         const float colorMax[4],
                                                         const std::vector<std::vector<native::VertexBones>> &bones)
{
    static std::atomic<uint64_t> next{1u};
    auto kept = std::make_shared<native::KeptVertices>();
    kept->id = next.fetch_add(1u, std::memory_order_relaxed);
    for (const auto &piece : pieces)
    {
        native::KeptVertices::Piece &own = kept->pieces.emplace_back();
        own.first = static_cast<uint32_t>(kept->vertices.size());
        appendVertices(kept->vertices, piece, _mm_loadu_ps(colorMax));
        for (size_t v = own.first; v < kept->vertices.size(); ++v)
        {
            own.maxAlpha = std::max(own.maxAlpha, kept->vertices[v].color[3]);
            own.minAlpha = std::min(own.minAlpha, kept->vertices[v].color[3]);
        }
    }
    for (const auto &piece : bones)
        kept->bones.insert(kept->bones.end(), piece.begin(), piece.end());
    return kept;
}

bool insideClip(const uint8_t *vu1Data, const std::vector<GSNativeMesh::Vertex> &points)
{
    thread_local std::vector<uint8_t> codes;
    codes.resize(points.size() + 3u);
    return meshClipCodes(ClipSpace(vu1Data), points.data(), static_cast<uint32_t>(points.size()), codes.data()) == 0u;
}

size_t keptTogether(const native::KeptVertices &kept, size_t first)
{
    const auto &pieces = kept.pieces;
    size_t last = first + 1u;
    while (last < pieces.size() &&
           std::memcmp(&pieces[first].minAlpha, &pieces[last].minAlpha, sizeof(float)) == 0 &&
           std::memcmp(&pieces[first].maxAlpha, &pieces[last].maxAlpha, sizeof(float)) == 0)
        ++last;
    return last - first;
}

namespace
{
// `count` pieces of a kept run from `first` on, as one draw's lists: the
// triangles `mesh` would make of each, in order, from the kept vertices. With corners slot E cuts, which belong to this draw
// alone, the pieces' vertices are copied before them.
void keptTriangles(native::MeshDraw &draw, const GSNativeMesh::Header &h, bool clips,
                   const std::vector<std::vector<GSNativeMesh::Vertex>> &pieces, size_t first, size_t count,
                   const std::shared_ptr<const native::KeptVertices> &kept, const uint8_t *vu1Data,
                   uint64_t &skipped, uint64_t &clipped)
{
    const uint32_t firstVertex = kept->pieces[first].first;
    draw.keptMinAlpha = kept->pieces[first].minAlpha;
    draw.keptMaxAlpha = kept->pieces[first].maxAlpha;
    uint32_t vertices = 0u;
    for (size_t p = first; p < first + count; ++p)
        vertices += static_cast<uint32_t>(pieces[p].size());
    draw.indices.reserve(size_t(vertices) * 3u);
    thread_local MeshTriangles triangles;
    thread_local std::vector<GSNativeMesh::Vertex> cut; // the corners slot E makes, all pieces'
    cut.clear();
    uint32_t base = firstVertex;
    for (size_t p = first; p < first + count; ++p)
    {
        const uint32_t own = static_cast<uint32_t>(pieces[p].size());
        meshTriangles(h, clips, pieces[p], vu1Data, triangles);
        // A piece's indices past its own vertices name its cut corners.
        const uint32_t past = firstVertex + vertices + static_cast<uint32_t>(cut.size()) - own;
        const size_t at = draw.indices.size(), n = triangles.indices.size();
        draw.indices.insert(draw.indices.end(), triangles.indices.begin(), triangles.indices.end());
        uint32_t *to = draw.indices.data() + at;
        if (triangles.cut.empty())
            for (size_t i = 0u; i < n; ++i)
                to[i] += base;
        else
            for (size_t i = 0u; i < n; ++i)
                to[i] += to[i] < own ? base : past;
        cut.insert(cut.end(), triangles.cut.begin(), triangles.cut.end());
        skipped += triangles.skipped;
        clipped += triangles.clipped;
        base += own;
    }
    if (cut.empty())
    {
        draw.kept = kept;
        return;
    }
    for (uint32_t &index : draw.indices)
        index -= firstVertex;
    draw.vertices.reserve(vertices + cut.size());
    const auto from = kept->vertices.begin() + firstVertex;
    draw.vertices.insert(draw.vertices.end(), from, from + vertices);
    appendVertices(draw.vertices, cut, _mm_loadu_ps(h.colorMax));
}

// Whether a draw under this state may see what the one before it left in
// its target, so that pieces drawn as one would read less than each did: the
// target's alpha tested or blended by, or a target as the texture.
bool readsTarget(const GSDrawState &state)
{
    const GSContext &c = state.context;
    return ((c.test >> 14) & 1u) != 0u || (state.prim.abe && ((c.alpha >> 4) & 3u) == 1u) ||
           (state.prim.tme && targetAt(c.tex0.tbp0) != 0u);
}

// A kept draw against what `mesh` makes of its pieces one by one: the
// triangles, corner by corner, and the range of alpha its passes are
// chosen by.
bool keptAsEach(const GSNativeMesh::Header &h, bool clips, const std::vector<std::vector<GSNativeMesh::Vertex>> &pieces,
                size_t first, size_t count, const std::shared_ptr<const native::KeptVertices> &kept,
                const uint8_t *vu1Data)
{
    native::MeshDraw draw;
    uint64_t skipped = 0u, clipped = 0u, eachSkipped = 0u, eachClipped = 0u;
    keptTriangles(draw, h, clips, pieces, first, count, kept, vu1Data, skipped, clipped);
    const std::vector<native::Vertex> &vertices = draw.vertexList();
    MeshTriangles each;
    std::vector<native::Vertex> own;
    size_t at = 0u;
    for (size_t p = first; p < first + count; ++p)
    {
        meshTriangles(h, clips, pieces[p], vu1Data, each);
        own.clear();
        appendVertices(own, pieces[p], _mm_loadu_ps(h.colorMax));
        float least = 255.0f, most = 0.0f;
        for (const native::Vertex &v : own)
        {
            most = std::max(most, v.color[3]);
            least = std::min(least, v.color[3]);
        }
        if (std::memcmp(&least, &draw.keptMinAlpha, sizeof(least)) != 0 ||
            std::memcmp(&most, &draw.keptMaxAlpha, sizeof(most)) != 0)
            return false;
        appendVertices(own, each.cut, _mm_loadu_ps(h.colorMax));
        if (at + each.indices.size() > draw.indices.size())
            return false;
        for (const uint32_t index : each.indices)
        {
            const uint32_t now = draw.indices[at++];
            if (now >= vertices.size() || std::memcmp(&vertices[now], &own[index], sizeof(native::Vertex)) != 0)
                return false;
        }
        eachSkipped += each.skipped;
        eachClipped += each.clipped;
    }
    return at == draw.indices.size() && skipped == eachSkipped && clipped == eachClipped;
}
} // namespace

bool keptMesh(const GSNativeMesh::Header &header, const std::vector<std::vector<GSNativeMesh::Vertex>> &pieces,
              size_t first, size_t count, const std::shared_ptr<const native::KeptVertices> &kept,
              const GSDrawState *drawState, const uint8_t *vu1Data,
              const KeptMove &move)
{
    if (!native::enabled() || !vu1Data || !drawState)
        return false;
    GSNativeMesh::Header h = header;
    bool clips = h.clips != 0u && !guardClipped();
    if (clips)
        h.guardBand = 0u;
    if (move.any())
        clips = false; // its caller saw it inside
    const size_t together = count > 1u && readsTarget(*drawState) ? 1u : count;
    bool made = true;
    for (const size_t end = first + count; first < end; first += together)
    {
        native::MeshDraw draw;
        size_t vertices = 0u;
        for (size_t p = first; p < first + together; ++p)
            vertices += pieces[p].size();
        native::takeStorage(draw.vertices, draw.indices, 0u, vertices * 3u);
        draw.depthScale = header.depthScale;
        draw.depthMax = header.depthMax;
        draw.palette = move.palette;
        draw.sphere = move.sphere;
        std::memcpy(draw.sphereRows, move.rows, sizeof(draw.sphereRows));
        std::memcpy(draw.color, move.color, sizeof(draw.color));
        uint64_t skipped = 0u, clipped = 0u;
        keptTriangles(draw, h, clips, pieces, first, together, kept, vu1Data, skipped, clipped);
        if (move.any())
            draw.keptMinAlpha = draw.keptMaxAlpha = move.color[3];
        made = finishMesh(draw, h, drawState, vu1Data, skipped, clipped) && made;
    }
    return made;
}

bool checkKept(const GSNativeMesh::Header &header, const std::vector<std::vector<GSNativeMesh::Vertex>> &pieces,
               size_t first, size_t count, const std::shared_ptr<const native::KeptVertices> &kept,
               const uint8_t *vu1Data)
{
    GSNativeMesh::Header h = header;
    const bool clips = h.clips != 0u && !guardClipped();
    if (clips)
        h.guardBand = 0u;
    return keptAsEach(h, clips, pieces, first, count, kept, vu1Data);
}

namespace
{
// Bits a host upload sends a pixel of, by DPSM; 0: not one kept.
uint32_t hostBits(uint32_t psm)
{
    switch (psm)
    {
    case kCT32: return 32u;
    case kCT16: case kCT16S: return 16u;
    case kT8: case 0x1Bu: return 8u;               // T8, T8H
    case kT4: case 0x24u: case 0x2Cu: return 4u;   // T4, T4HL, T4HH
    default: return 0u;
    }
}

// The bits of each 32-bit word a format in a 32-bit word holds; the others
// (CT16, T8, T4) lay memory out their own way: all of it.
uint32_t wordBits(uint32_t psm)
{
    switch (psm)
    {
    case kCT32: return 0xFFFFFFFFu;
    case 0x1Bu: return 0xFF000000u;
    case 0x24u: return 0x0F000000u;
    case 0x2Cu: return 0xF0000000u;
    default: return 0u;
    }
}

// A host image's bytes a texel: an index takes one.
uint32_t hostBytes(uint32_t psm)
{
    const uint32_t bits = hostBits(psm);
    return bits >= 16u ? bits / 8u : 1u;
}

// The bytes of GS memory an image covers, roughly (rows of whole pages
// aside), from its base.
uint64_t hostSpan(uint32_t psm, uint32_t dbw, uint32_t height)
{
    const uint64_t texels = uint64_t(dbw) * 64u * height;
    if (wordBits(psm))
        return texels * 4u;
    return texels * hostBits(psm) / 8u;
}

// Locked. The host image a texturing read names: its format, at its base,
// at the buffer width it was written with (a palette's: any). Null when
// none.
State::HostImage *hostImageFor(State &s, uint32_t base, uint32_t psm, uint32_t bufferWidth, bool anyWidth = false)
{
    const auto at = s.hostImages.find({base, psm});
    if (at == s.hostImages.end())
        return nullptr;
    if (!anyWidth && at->second.dbw != std::max(bufferWidth, 1u))
    {
        ++s.counts.hostReadsRefused;
        return nullptr;
    }
    return &at->second;
}

// Locked. A record of a host image as a texture of the read's size (texels
// past what was written are 0): the one made before while unchanged.
native::Id hostTexture(State &s, const State::HostImage &image, const GSTex0Reg &t)
{
    const uint32_t psm = t.psm & 0x3Fu;
    const uint32_t width = 1u << std::min<uint32_t>(t.tw, 10u), height = 1u << std::min<uint32_t>(t.th, 10u);
    const uint64_t read = (uint64_t(t.tbp0) << 24) | (uint64_t(psm) << 8) | (uint64_t(t.tw & 15u) << 4) | (t.th & 15u);
    State::HostRecord &made = s.hostTextures[read];
    if (made.id != 0u && made.version == image.version && s.textureKeys.count(made.id))
        return made.id;
    const uint32_t stride = image.dbw * 64u;
    const uint32_t bytesPer = psm == kCT32 ? 4u : (psm == kCT16 || psm == kCT16S) ? 2u : 1u;
    const bool rgba = bytesPer > 1u;
    auto out = std::make_shared<std::vector<uint8_t>>(size_t(width) * height * (rgba ? 4u : 1u), uint8_t(0));
    for (uint32_t y = 0; y < height && y < image.height; ++y)
    {
        const uint8_t *row = image.pixels.data() + size_t(y) * stride * bytesPer;
        uint8_t *dst = out->data() + size_t(y) * width * (rgba ? 4u : 1u);
        const uint32_t n = std::min(width, stride);
        if (bytesPer == 2u)
            for (uint32_t x = 0; x < n; ++x)
                ct16(uint16_t(row[x * 2u] | (row[x * 2u + 1u] << 8)), dst + x * 4u);
        else
            std::memcpy(dst, row, size_t(n) * bytesPer);
    }
    const uint64_t hash = imageHash(out->data(), out->size());
    s.counts.bytesHashed += out->size();
    made.version = image.version;
    const uint64_t key = keyOf(hash, psm | 0x200u, width, height);
    if (const auto known = s.textureIds.find(key); known != s.textureIds.end())
    {
        ++s.counts.hostTexturesKnown;
        made.id = known->second;
        return made.id;
    }
    native::Texture record;
    record.width = static_cast<uint16_t>(width);
    record.height = static_cast<uint16_t>(height);
    record.format = rgba ? native::PixelFormat::Rgba8 : native::PixelFormat::Index8;
    record.id = s.nextTexture++;
    if (dumpingTextures())
        s.keptTextures[record.id] = {out, record.width, record.height,
                                     record.format == native::PixelFormat::Index8};
    s.texels[record.id] = {out, record.width, record.height, record.format == native::PixelFormat::Index8};
    record.texels = std::move(out);
    s.textureIds[key] = record.id;
    s.textureKeys[record.id] = key;
    made.id = record.id;
    ++s.counts.hostTexturesNew;
    native::push(std::move(record));
    return made.id;
}

// Locked. The record of these colours, RGBA8 in order, made once.
native::Id paletteRecord(State &s, std::shared_ptr<std::vector<uint8_t>> colors, uint32_t psm, uint32_t entries)
{
    const uint64_t key = keyOf(imageHash(colors->data(), colors->size()), psm | 0x200u, entries, 0u);
    if (const auto known = s.paletteIds.find(key); known != s.paletteIds.end())
        return known->second;
    native::Palette record;
    const native::Id id = record.id = s.nextPalette++;
    record.entries = static_cast<uint16_t>(entries);
    if (dumpingTextures())
        s.keptPalettes[id] = {colors, record.entries, 1u, false};
    s.paletteColors[id] = colors;
    record.colors = std::move(colors);
    s.paletteIds[key] = id;
    ++s.counts.hostPalettes;
    native::push(std::move(record));
    return id;
}

// Locked. A host image read as a palette (CSM1, CSA 0): 16 entries from
// an 8x2 rectangle, 256 from 16x16 (entries 8-15 and 16-23 of each 32
// swapped). 0 when it holds less.
native::Id hostPalette(State &s, const State::HostImage &image, uint32_t cbp, uint32_t entries)
{
    const uint32_t columns = entries == 256u ? 16u : 8u, rows = entries == 256u ? 16u : 2u;
    const uint32_t stride = image.dbw * 64u;
    const bool is16 = image.psm != kCT32;
    if (image.height < rows || stride < columns)
        return 0u;
    const uint64_t read = (uint64_t(cbp) << 24) | (uint64_t(image.psm) << 12) | entries;
    State::HostRecord &made = s.hostPalettes[read];
    if (made.id != 0u && made.version == image.version)
        return made.id;
    auto colors = std::make_shared<std::vector<uint8_t>>(entries * 4u);
    for (uint32_t i = 0; i < entries; ++i)
    {
        const uint32_t at = entries == 256u ? ((i & 0xE7u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1)) : i;
        const size_t texel = size_t(at / columns) * stride + at % columns;
        const uint8_t *src = image.pixels.data() + texel * (is16 ? 2u : 4u);
        if (is16)
            ct16(uint16_t(src[0] | (src[1] << 8)), colors->data() + i * 4u);
        else
            std::copy_n(src, 4u, colors->data() + i * 4u);
    }
    made.version = image.version;
    made.id = paletteRecord(s, std::move(colors), image.psm, entries);
    return made.id;
}

// Locked. The 16-colour palette at `cbp` as a 256-colour one sent after
// `seq` left it: it covers four blocks of GS memory, 16 by 16 pixels, and a
// 16-colour one kept in its second to fourth reads that block's first 8 by 2
// of it. In the order of the colours (CSM1) those are 16 in a row. 0 when
// none was sent over it since.
native::Id paletteInside(State &s, uint32_t cbp, uint64_t seq)
{
    static constexpr uint32_t kFirst[4] = {0u, 16u, 128u, 144u};
    uint32_t block = 0u;
    native::Id wide = 0u;
    for (uint32_t k = 1u; k < 4u && k <= cbp; ++k)
    {
        const auto w = s.widePalette.find(cbp - k);
        if (w == s.widePalette.end() || w->second.seq <= seq)
            continue;
        seq = w->second.seq;
        wide = w->second.id;
        block = k;
    }
    if (wide == 0u)
        return 0u;
    ++s.counts.palettesInside;
    native::Id &made = s.insidePalettes[(uint64_t(wide) << 2) | block];
    if (made == 0u)
    {
        const auto colors = s.paletteColors.find(wide);
        if (colors == s.paletteColors.end() || colors->second->size() < 256u * 4u)
            return 0u;
        const auto first = colors->second->begin() + std::ptrdiff_t(kFirst[block] * 4u);
        made = paletteRecord(s, std::make_shared<std::vector<uint8_t>>(first, first + 16 * 4), kCT32, 16u);
    }
    return made;
}

} // namespace

// Locked. The source a texturing draw state names: a target (whose base
// TBP0 is), a texture the VIF1 thread last sent there (and its palette), or
// what a host upload nobody took left there (step 6). False when none.
bool sourceOf(State &s, const GSTex0Reg &t, native::Material &m)
{
    const uint32_t psm = t.psm & 0x3Fu;
    // The game uploads textures into the same memory some of its buffers
    // use (02a00, 02a40): whichever wrote there last, in the stream's
    // order, is what the GS would read.
    const auto tex = s.residentTexture.find(t.tbp0);
    // A CT24 read of a CT32 texture is the same texels, its alpha TEXA's
    // (the caller's): an effect's 64x64 upload read so.
    bool texture = tex != s.residentTexture.end() &&
                   (tex->second.first == psm || (psm == 0x01u && tex->second.first == kCT32));
    State::HostImage *host = hostImageFor(s, t.tbp0, psm, t.tbw);
    if (host && texture)
    {
        const auto taken = s.takenSeq.find(t.tbp0);
        if (taken != s.takenSeq.end() && taken->second > host->seq)
            host = nullptr;
        else
            texture = false;
    }
    // A narrow read of a buffer with narrow views: the view of its width,
    // else whichever of the views and the buffer was drawn last.
    if (const auto widths = s.viewWidths.find(t.tbp0); widths != s.viewWidths.end() && narrow(s, t.tbp0, t.tbw))
    {
        const auto seqOf = [&](uint32_t key) {
            const auto q = s.drawnSeq.find(key);
            return q == s.drawnSeq.end() ? uint64_t(0) : q->second;
        };
        native::Id id = 0u;
        uint64_t seq = 0u;
        for (const uint32_t w : widths->second)
        {
            const uint32_t key = viewKey(t.tbp0, w);
            const uint64_t q = seqOf(key);
            const auto v = s.views.find(key);
            if (v == s.views.end())
                continue;
            if (w == std::max<uint32_t>(t.tbw, 1u))
            {
                id = v->second.id;
                seq = q;
                break;
            }
            if (q > seq)
            {
                id = v->second.id;
                seq = q;
            }
        }
        const auto uploaded = s.uploadedSeq.find(t.tbp0);
        const bool uploadedLast = uploaded != s.uploadedSeq.end() && uploaded->second > seq;
        const auto own = s.views.find(viewKey(t.tbp0, t.tbw));
        const bool ownWidth = own != s.views.end() && own->second.id == id;
        if (id != 0u && (seq >= seqOf(t.tbp0) || ownWidth) &&
            !((texture || host) && uploadedLast))
        {
            m.sourceTarget = id;
            ++s.counts.viewReads;
            return true;
        }
    }
    const auto at = s.targetAt.find(t.tbp0);
    if (at != s.targetAt.end())
    {
        const auto drawn = s.drawnSeq.find(t.tbp0), uploaded = s.uploadedSeq.find(t.tbp0);
        const bool uploadedLast = uploaded != s.uploadedSeq.end() &&
                                  (drawn == s.drawnSeq.end() || uploaded->second > drawn->second);
        if (!(texture || host) || !uploadedLast)
        {
            m.sourceTarget = at->second;
            return true;
        }
        ++s.counts.texturesOverTargets;
    }
    if (host)
    {
        if (psm == 0x01u) // CT24: its alpha is TEXA's, not kept here
            return false;
        m.texture = hostTexture(s, *host, t);
    }
    else if (texture)
        m.texture = tex->second.second;
    else
        return false;
    if (indexedPsm(psm))
    {
        if (t.csa != 0u)
            return false;
        const uint32_t entries = (psm == kT8 || psm == 0x1Bu) ? 256u : 16u;
        const auto p = s.residentPalette.find(t.cbp);
        State::HostImage *hostClut = hostImageFor(s, t.cbp, t.cpsm & 0x3Fu, 0u, true);
        if (hostClut && p != s.residentPalette.end())
        {
            const auto taken = s.takenPaletteSeq.find(t.cbp);
            if (taken != s.takenPaletteSeq.end() && taken->second > hostClut->seq)
                hostClut = nullptr;
        }
        if (hostClut)
            m.palette = hostPalette(s, *hostClut, t.cbp, entries);
        else if (p != s.residentPalette.end())
            m.palette = p->second;
        if (entries == 16u && (t.cpsm & 0x3Fu) == kCT32)
        {
            const auto taken = s.takenPaletteSeq.find(t.cbp);
            const uint64_t seq = hostClut ? hostClut->seq : taken != s.takenPaletteSeq.end() ? taken->second : 0u;
            if (const native::Id inside = paletteInside(s, t.cbp, seq); inside != 0u)
                m.palette = inside;
        }
        if (m.palette == 0u)
            return false;
    }
    return m.texture != 0u;
}

namespace
{
// Locked. What the producer holds at a GS address, for the logs.
std::string holdingAt(State &s, uint32_t base)
{
    std::string out;
    char buf[96];
    if (const auto t = s.residentTexture.find(base); t != s.residentTexture.end())
    {
        std::snprintf(buf, sizeof(buf), " texture psm %02x id %u (taken seq %llu)", t->second.first, t->second.second,
                      (unsigned long long)(s.takenSeq.count(base) ? s.takenSeq[base] : 0u));
        out += buf;
    }
    if (const auto t = s.targetAt.find(base); t != s.targetAt.end())
    {
        std::snprintf(buf, sizeof(buf), " target %u (drawn seq %llu)", t->second,
                      (unsigned long long)(s.drawnSeq.count(base) ? s.drawnSeq[base] : 0u));
        out += buf;
    }
    for (const auto &[key, image] : s.hostImages)
        if (key.first == base)
        {
            std::snprintf(buf, sizeof(buf), " host image psm %02x dbw %u h %u", key.second, image.dbw, image.height);
            out += buf;
        }
    if (const auto t = s.textureAt.find(base); t != s.textureAt.end())
    {
        std::snprintf(buf, sizeof(buf), " (game thread: texture psm %02x id %u)", t->second.first, t->second.second);
        out += buf;
    }
    return out.empty() ? " nothing" : out;
}

// Locked. Texels of GS memory at a base as one format, in buffer rows:
// the host image there or the resident texture, whichever was written
// last (as sourceOf). Bytes a texel as the record keeps them (RGBA8 for
// the 16-bit formats' textures, raw for their host images).
struct Plane
{
    std::vector<uint8_t> *pixels = nullptr; // host image: written in place
    const State::Kept *kept = nullptr;      // texture record: remade
    State::HostImage *host = nullptr;
    uint32_t stride = 0u, height = 0u, bytesPer = 0u;
};
Plane planeAt(State &s, uint32_t base, uint32_t psm, uint32_t bufferWidth)
{
    Plane p;
    State::HostImage *host = nullptr;
    if (const auto at = s.hostImages.find({base, psm});
        at != s.hostImages.end() && at->second.dbw == std::max(bufferWidth, 1u))
        host = &at->second;
    const auto resident = s.residentTexture.find(base);
    const State::Kept *kept = nullptr;
    if (resident != s.residentTexture.end() && resident->second.first == psm)
        if (const auto k = s.texels.find(resident->second.second); k != s.texels.end() && k->second.data)
            kept = &k->second;
    if (host && kept)
    {
        const auto taken = s.takenSeq.find(base);
        if (taken != s.takenSeq.end() && taken->second > host->seq)
            host = nullptr;
    }
    if (host)
    {
        p.host = host;
        p.pixels = &host->pixels;
        p.stride = host->dbw * 64u;
        p.height = host->height;
        p.bytesPer = psm == kCT32 ? 4u : (psm == kCT16 || psm == kCT16S) ? 2u : 1u;
    }
    else if (kept)
    {
        p.kept = kept;
        p.stride = kept->width;
        p.height = kept->height;
        p.bytesPer = kept->indexed ? 1u : 4u;
    }
    return p;
}

// Locked. The host image at a base, in a format and buffer width, made or
// grown to hold `height` rows. What writing it overwrites is gone: an image
// of another format whose memory and bits it shares (T4HL and T4HH share a
// word, not its bits).
State::HostImage &hostImageAt(State &s, uint32_t base, uint32_t dbw, uint32_t psm, uint32_t height)
{
    const uint64_t from = uint64_t(base) * 256u, to = from + hostSpan(psm, dbw, height);
    for (auto it = s.hostImages.begin(); it != s.hostImages.end();)
    {
        const State::HostImage &other = it->second;
        const uint64_t otherFrom = uint64_t(it->first.first) * 256u;
        const uint64_t otherTo = otherFrom + hostSpan(other.psm, other.dbw, other.height);
        const uint32_t a = wordBits(psm), b = wordBits(other.psm);
        const bool shares = otherFrom < to && from < otherTo && (a == 0u || b == 0u || (a & b) != 0u);
        if (shares && !(it->first.first == base && other.psm == psm))
            it = s.hostImages.erase(it);
        else
            ++it;
    }
    State::HostImage &image = s.hostImages[{base, psm}];
    if (image.dbw != dbw || image.psm != psm)
    {
        image = {};
        image.dbw = dbw;
        image.psm = psm;
    }
    if (height > image.height)
    {
        image.height = height;
        image.pixels.resize(size_t(dbw) * 64u * height * hostBytes(psm), 0u);
    }
    return image;
}

// Locked. A local copy (TRXDIR 2) done on what the producer holds: between
// the same format, or two of indices, from a host image or texture into
// one, the destination's texture made again with the rectangle written
// (clipped to both). Indices go as they are, their low 4 bits into a 4-bit
// format (the glow a monster arrives in: an 8-bit texture scrolled into a
// 4-bit one). Other copies between formats are counted, not done
// (docs/NATIVE-PIPELINE.md step 6).
void mirrorCopy(State &s, uint32_t sbp, uint32_t sbw, uint32_t spsm, uint32_t sx, uint32_t sy, uint32_t dbp,
                uint32_t dbw, uint32_t dpsm, uint32_t dx, uint32_t dy, uint32_t width, uint32_t height)
{
    spsm &= 0x3Fu;
    dpsm &= 0x3Fu;
    const bool lowBits = indexedPsm(dpsm) && dpsm != 0x13u && dpsm != 0x1Bu && (spsm == 0x13u || spsm == 0x1Bu);
    if (spsm != dpsm && !(indexedPsm(spsm) && indexedPsm(dpsm)))
    {
        ++s.counts.copiesOtherFormat;
        return;
    }
    const Plane from = planeAt(s, sbp, spsm, sbw);
    if (!from.pixels && !from.kept)
    {
        ++s.counts.copiesNoSource;
        return;
    }
    dbw = std::max(dbw, 1u);
    Plane to = planeAt(s, dbp, dpsm, dbw);
    // A copy between formats goes into a host image, never into a texture's
    // record: the one resident there can be another texture group's (they
    // share their bases), of another size. One as wide as the copy's buffer
    // is what the rest of the image holds.
    const State::Kept *under = nullptr;
    if (spsm != dpsm && to.kept)
    {
        if (to.stride == dbw * 64u)
            under = to.kept;
        to = {};
    }
    // Memory only copies write (that glow's texture): an image of its own,
    // made once the source is read, since making it may drop the source.
    const bool made = !to.pixels && !to.kept && hostBits(dpsm) != 0u;
    if (made)
    {
        to.stride = dbw * 64u;
        to.height = 2048u;
        to.bytesPer = hostBytes(dpsm);
    }
    if ((!to.pixels && !to.kept && !made) || to.bytesPer != from.bytesPer)
    {
        ++s.counts.copiesNoDestination;
        return;
    }
    const uint8_t *src = from.pixels ? from.pixels->data() : from.kept->data->data();
    const size_t srcSize = from.pixels ? from.pixels->size() : from.kept->data->size();
    // A copy of the source's rows first: source and destination may be one.
    const uint32_t w = std::min({width, sx < from.stride ? from.stride - sx : 0u, dx < to.stride ? to.stride - dx : 0u});
    const uint32_t h = std::min({height, sy < from.height ? from.height - sy : 0u,
                                 dy < (to.pixels ? 2048u : to.height) ? (to.pixels ? 2048u : to.height) - dy : 0u});
    if (w == 0u || h == 0u)
    {
        ++s.counts.copiesNoSource;
        return;
    }
    const uint32_t bpp = from.bytesPer;
    std::vector<uint8_t> rect(size_t(w) * h * bpp);
    for (uint32_t y = 0; y < h; ++y)
    {
        const size_t at = (size_t(sy + y) * from.stride + sx) * bpp;
        if (at + size_t(w) * bpp <= srcSize)
            std::memcpy(rect.data() + size_t(y) * w * bpp, src + at, size_t(w) * bpp);
    }
    if (lowBits)
        for (uint8_t &index : rect)
            index &= 0x0Fu;
    if (made)
    {
        to.host = &hostImageAt(s, dbp, dbw, dpsm, std::max(dy + h, under ? uint32_t(under->height) : 0u));
        to.pixels = &to.host->pixels;
        if (under)
            std::copy_n(under->data->begin(), std::min(under->data->size(), to.pixels->size()), to.pixels->begin());
    }
    if (to.pixels)
    {
        State::HostImage &image = *to.host;
        if (dy + h > image.height)
        {
            image.height = dy + h;
            image.pixels.resize(size_t(image.height) * to.stride * bpp, uint8_t(0));
        }
        for (uint32_t y = 0; y < h; ++y)
            std::memcpy(image.pixels.data() + (size_t(dy + y) * to.stride + dx) * bpp,
                        rect.data() + size_t(y) * w * bpp, size_t(w) * bpp);
        ++image.version;
        image.seq = s.uploadedSeq[dbp] = ++s.sequence;
        ++s.counts.copiesMirrored;
        return;
    }
    auto out = std::make_shared<std::vector<uint8_t>>(*to.kept->data);
    for (uint32_t y = 0; y < h; ++y)
    {
        const size_t at = (size_t(dy + y) * to.stride + dx) * bpp;
        if (at + size_t(w) * bpp <= out->size())
            std::memcpy(out->data() + at, rect.data() + size_t(y) * w * bpp, size_t(w) * bpp);
    }
    const uint32_t texW = to.kept->width, texH = to.kept->height;
    const bool indexed = to.kept->indexed;
    auto resident = s.residentTexture.find(dbp);
    const uint64_t hash = imageHash(out->data(), out->size());
    const uint64_t key = keyOf(hash, dpsm | 0x400u, texW, texH);
    native::Id id = 0u;
    if (const auto known = s.textureIds.find(key); known != s.textureIds.end())
        id = known->second;
    else
    {
        native::Texture record;
        record.width = static_cast<uint16_t>(texW);
        record.height = static_cast<uint16_t>(texH);
        record.format = indexed ? native::PixelFormat::Index8 : native::PixelFormat::Rgba8;
        record.id = id = s.nextTexture++;
        if (dumpingTextures())
            s.keptTextures[record.id] = {out, record.width, record.height, indexed};
        s.texels[record.id] = {out, record.width, record.height, indexed};
        record.texels = std::move(out);
        s.textureIds[key] = record.id;
        s.textureKeys[record.id] = key;
        native::push(std::move(record));
    }
    resident->second.second = id;
    s.uploadedSeq[dbp] = s.takenSeq[dbp] = ++s.sequence;
    ++s.counts.copiesMirrored;
}
} // namespace

void noteLocalCopy(uint32_t sbp, uint32_t sbw, uint32_t spsm, uint32_t sx, uint32_t sy, uint32_t dbp, uint32_t dbw,
                   uint32_t dpsm, uint32_t dx, uint32_t dy, uint32_t width, uint32_t height)
{
    if (!native::enabled())
        return;
    State &s = state();
    std::lock_guard lock(s.mutex);
    static uint32_t told = 0u;
    if (told < 8u)
    {
        ++told;
        std::fprintf(stderr,
                 "[native-copy] SBP %04x SBW %u SPSM %02x (%u,%u) -> DBP %04x DBW %u DPSM %02x (%u,%u) %ux%u, seq "
                 "%llu\n  source:%s\n  destination:%s\n",
                 sbp, sbw, spsm, sx, sy, dbp, dbw, dpsm, dx, dy, width, height, (unsigned long long)s.sequence,
                 holdingAt(s, sbp).c_str(), holdingAt(s, dbp).c_str());
    }
    s.copiedTo.insert(dbp);
    mirrorCopy(s, sbp, sbw, spsm, sx, sy, dbp, dbw, dpsm, dx, dy, width, height);
}

void prepareRegions()
{
    std::thread([] {
        const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(2);
        while (!g_drawing.load(std::memory_order_relaxed) && std::chrono::steady_clock::now() < until)
        {
            if (native::enabled())
            {
                State &s = state();
                std::lock_guard lock(s.mutex);
                rg::nativeregions::tick(native::renderScale(), s.nextTexture, true);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }).detach();
}

void hostUpload(uint32_t dbp, uint32_t dbw, uint32_t dpsm, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                const uint8_t *data, uint32_t bytes)
{
    if (!native::enabled())
        return;
    State &s = state();
    std::lock_guard lock(s.mutex);
    rg::nativeregions::tick(native::renderScale(), s.nextTexture);
    g_drawing.store(true, std::memory_order_relaxed);
    const uint32_t psm = dpsm & 0x3Fu, bits = hostBits(psm);
    dbw = std::max(dbw, 1u);
    const uint32_t stride = dbw * 64u;
    const uint64_t need = (uint64_t(width) * height * bits + 7u) / 8u;
    ++s.counts.hostUploads;
    if (bits == 0u || width == 0u || height == 0u || x + width > stride || y + height > 2048u || !data ||
        bytes < need)
    {
        ++s.counts.hostRefused;
        return;
    }
    s.counts.hostBytes += need;
    State::HostImage &image = hostImageAt(s, dbp, dbw, psm, y + height);
    const uint32_t bytesPer = hostBytes(psm);
    for (uint32_t row = 0; row < height; ++row)
    {
        uint8_t *dst = image.pixels.data() + (size_t(y + row) * stride + x) * bytesPer;
        if (bits >= 8u)
            std::memcpy(dst, data + size_t(row) * width * bytesPer, size_t(width) * bytesPer);
        else
            for (uint32_t col = 0; col < width; ++col)
            {
                const size_t i = size_t(row) * width + col; // low nibble first
                dst[col] = (data[i / 2u] >> ((i & 1u) * 4u)) & 0x0Fu;
            }
    }
    ++image.version;
    image.seq = s.uploadedSeq[dbp] = ++s.sequence;
}

namespace
{
// Locked. A 2D draw from an indexed texture, its sprites from the larger
// pictures of their art where there are any; false when it is still to push.
bool drawLarger(State &s, native::MeshDraw &draw, const GSContext &c, bool texels)
{
    const native::Material &m = draw.material;
    rg::nativeregions::Source source;
    const auto held = s.texels.find(m.texture);
    const auto colors = s.paletteColors.find(m.palette);
    if (!texels || m.texture == 0u || m.palette == 0u || held == s.texels.end() || !held->second.indexed ||
        !held->second.data || colors == s.paletteColors.end() || !rg::nativeregions::available())
    {
        rg::nativeregions::other();
        return false;
    }
    source.texture = m.texture;
    source.palette = m.palette;
    source.width = 1u << std::min<uint32_t>(c.tex0.tw, 10u);
    source.height = 1u << std::min<uint32_t>(c.tex0.th, 10u);
    source.psm = c.tex0.psm;
    source.cpsm = c.tex0.cpsm;
    source.csm = c.tex0.csm;
    source.clampU = m.wrapU == 1u;
    source.clampV = m.wrapV == 1u;
    source.indices = held->second.data->data();
    source.heldWidth = held->second.width;
    source.heldHeight = held->second.height;
    source.colors = colors->second->data();
    source.entries = static_cast<uint32_t>(colors->second->size() / 4u);
    const auto into = s.targets.find(c.frame.fbp * 32u);
    const bool frame = draw.target == kSceneTarget || (into != s.targets.end() && into->second.id == draw.target &&
                                                       into->second.role == native::TargetRole::Display);
    return rg::nativeregions::draw(draw, source, native::renderScale(), frame,
                                   static_cast<float>(c.xyoffset.ofy) / 16.0f, s.nextTexture);
}
} // namespace

bool piece(const GSNativeMesh &mesh, const GSDrawState *drawState, bool texels, bool sprites)
{
    if (!native::enabled())
        return false;
    State &s = state();
    std::lock_guard lock(s.mutex);
    forgetEvicted(s);
    rg::nativeregions::tick(native::renderScale(), s.nextTexture);
    g_drawing.store(true, std::memory_order_relaxed);
    ++s.counts.pieces;
    if (!drawState)
    {
        ++s.counts.piecesNoState;
        return false;
    }
    const GSContext &c = drawState->context;
    const GSNativeMesh::Header &h = mesh.header;
    native::MeshDraw draw;
    const uint32_t frameBase = c.frame.fbp * 32u;
    uint32_t seqKey = frameBase; // the buffer's, or its narrow view's
    const bool view = narrow(s, frameBase, c.frame.fbw);
    if (view)
    {
        seqKey = viewKey(frameBase, c.frame.fbw);
        draw.target = viewTarget(s, frameBase, c.frame.fbw, c.scissor.x1 + 1u, c.scissor.y1 + 1u);
        ++s.counts.viewWrites;
    }
    else
        draw.target = s.targetAt.count(frameBase)
                          ? targetFor(s, frameBase, c.scissor.x1 + 1u, c.scissor.y1 + 1u, c.frame.psm)
                          : targetFor(s, frameBase, std::max(c.frame.fbw, 1u) * 64u, c.scissor.y1 + 1u, c.frame.psm);
    if (draw.target == 0u)
    {
        ++s.counts.piecesNoTarget;
        return false;
    }
    // A CT16 copy of a 32-bit buffer onto itself (shifted 8 pixels: on the
    // GS's memory a pixel's RG half lands on its BA half): green into alpha,
    // as the colour filter's kGreenToAlpha op. The shadow map's blur ends so
    // (2a00 at FBW 1): the decal that projects it reads that alpha.
    if (drawState->prim.tme && (c.tex0.psm & 0x3Fu) == kCT16 && (c.frame.psm & 0x3Fu) == kCT16 &&
        c.tex0.tbp0 == frameBase && c.tex0.tbw == c.frame.fbw)
    {
        native::Material &g = draw.material;
        g.sourceTarget = draw.target;
        g.textureWidth = g.textureHeight = 1u;
        g.function = native::TextureFunction::Decal;
        g.textureAlpha = true;
        g.shuffle = native::ChannelShuffle::GreenToAlpha;
        g.colorWrite = 0x8u;
        g.known = true;
        const float x1 = float(std::min<uint32_t>(std::max(c.frame.fbw, 1u) * 64u, c.scissor.x1 + 1u));
        const float y1 = float((c.scissor.y1 + 1u) / 2u); // the CT16 view is twice the 32-bit rows
        const float corners[4][2] = {{0.0f, 0.0f}, {x1, 0.0f}, {0.0f, y1}, {x1, y1}};
        native::takeStorage(draw.vertices, draw.indices, 4u, 6u);
        draw.vertices.resize(4);
        for (int v = 0; v < 4; ++v)
        {
            native::Vertex &out = draw.vertices[v];
            out.position[0] = out.uv[0] = corners[v][0];
            out.position[1] = out.uv[1] = corners[v][1];
            for (int ch = 0; ch < 4; ++ch)
                out.color[ch] = 128.0f;
        }
        draw.indices = {0u, 1u, 2u, 1u, 3u, 2u};
        draw.scissor = {0, 0, int32_t(x1), int32_t(y1)};
        draw.fog[0] = draw.fog[1] = 255.0f;
        ++s.counts.piecesMade;
        ++s.counts.opsGreenToAlpha;
        startFromUpload(s, frameBase, seqKey, c.frame.fbw, draw.target);
        s.drawnSeq[seqKey] = ++s.sequence;
        native::push(std::move(draw));
        return true;
    }
    native::Material &m = draw.material;
    bool known = true;
    uint32_t why = 0u; // RG_NATIVE_UNKNOWN_LOG: 1 source psm, 2 clamp, 4 blend, 16 write mask
    if (drawState->prim.tme)
    {
        if (!sourceOf(s, c.tex0, m))
        {
            ++s.counts.piecesNoSource;
            if (s.targetAt.count(c.tex0.tbp0 & ~31u))
                ++s.counts.piecesSubTarget;
            // The first few, by what they read (docs/NATIVE-PIPELINE.md step 6).
            static std::vector<uint64_t> told;
            const uint64_t what = (uint64_t(c.tex0.tbp0) << 32) | (uint64_t(c.tex0.psm & 0x3Fu) << 24) | c.tex0.cbp;
            if (told.size() < 12u && std::find(told.begin(), told.end(), what) == told.end())
            {
                told.push_back(what);
                const bool texture = s.residentTexture.count(c.tex0.tbp0) != 0u;
                std::fprintf(stderr,
                             "[native-producer] a 2D piece's source is unknown: TBP0 %05x PSM %02x CBP %05x CSA %u "
                             "%ux%u, %s, %zu vertices\n",
                             c.tex0.tbp0, c.tex0.psm & 0x3Fu, c.tex0.cbp, c.tex0.csa, 1u << c.tex0.tw,
                             1u << c.tex0.th,
                             texture ? "a texture of another format or no palette there" : "nothing uploaded there",
                             mesh.vertices.size());
            }
            return false;
        }
        if (m.sourceTarget)
            ++s.counts.piecesFromTarget;
        // A buffer read as CT24 (the character layers are, by the scene):
        // the GS takes its alpha from TEXA, not the buffer, 0 for black
        // texels with AEM. A 16-bit view of a 32-bit buffer has no meaning
        // here yet.
        if ((m.sourceTarget || m.texture) && (c.tex0.psm & 0x3Fu) == 0x01u)
        {
            m.fixedTextureAlpha = drawState->texa.ta0;
            m.alphaZeroOnBlack = drawState->texa.aem;
            ++s.counts.piecesCt24;
        }
        else if (m.sourceTarget && (c.tex0.psm & 0x3Fu) != 0x00u)
        {
            known = false;
            why |= 1u;
        }
        m.textureWidth = texels ? 1u : static_cast<uint16_t>(1u << std::min<uint32_t>(c.tex0.tw, 10u));
        m.textureHeight = texels ? 1u : static_cast<uint16_t>(1u << std::min<uint32_t>(c.tex0.th, 10u));
        m.linear = drawState->linearFilter;
        const uint32_t wms = static_cast<uint32_t>(c.clamp & 3u), wmt = static_cast<uint32_t>((c.clamp >> 2) & 3u);
        m.clampU = wms != 0u;
        m.clampV = wmt != 0u;
        // Region clamp and repeat (a tile of a sheet): the renderer's.
        m.wrapU = static_cast<uint8_t>(wms);
        m.wrapV = static_cast<uint8_t>(wmt);
        m.regionU[0] = static_cast<uint16_t>((c.clamp >> 4) & 0x3FFu);
        m.regionU[1] = static_cast<uint16_t>((c.clamp >> 14) & 0x3FFu);
        m.regionV[0] = static_cast<uint16_t>((c.clamp >> 24) & 0x3FFu);
        m.regionV[1] = static_cast<uint16_t>((c.clamp >> 34) & 0x3FFu);
        if ((wms > 1u || wmt > 1u) && m.sourceTarget)
        {
            known = false; // a target's region: not fetched so
            why |= 2u;
        }
        static constexpr native::TextureFunction functions[4] = {
            native::TextureFunction::Modulate, native::TextureFunction::Decal, native::TextureFunction::Highlight,
            native::TextureFunction::Highlight2};
        m.function = functions[c.tex0.tfx & 3u];
        m.textureAlpha = c.tex0.tcc != 0u;
    }
    if (drawState->prim.abe)
        if (!blendOf(c.alpha, m))
        {
            known = false;
            why |= 4u;
        }
    testOf(c.test, c.zbuf.zmask, m);
    m.alphaTopBit = (c.fba & 1u) != 0u;
    const uint32_t mask = c.frame.fbmsk;
    m.colorWrite = 0u;
    for (uint32_t ch = 0; ch < 4u; ++ch)
    {
        const uint32_t bits = (mask >> (ch * 8u)) & 0xFFu;
        if (bits == 0u)
            m.colorWrite |= static_cast<uint8_t>(1u << ch);
        else if (bits != 0xFFu)
        {
            known = false;
            why |= 16u;
        }
    }
    if (view)
    {
        m.depthTest = native::Compare::Always; // a view has no depth of its own
        m.depthWrite = false;
    }
    if (m.depthTest != native::Compare::Always || m.depthWrite)
    {
        draw.depthTarget = depthTarget(s, c.zbuf.zbp * 32u, frameBase, draw.target);
        draw.camera = s.lastCamera;
    }

    // build2D's encoding: a fogged piece has w = 1 + F / 255 with x, y (and
    // texel UVs) multiplied by it; positions keep XYOFFSET; the Z is `depth`.
    const bool fogged = h.matrix[2][3] == 1.0f && h.matrix[3][3] == 0.0f;
    if (fogged)
    {
        ++s.counts.piecesFogged; // its F per vertex (Vertex::fog)
    }
    const float ofx = static_cast<float>(c.xyoffset.ofx) / 16.0f;
    const float ofy = static_cast<float>(c.xyoffset.ofy) / 16.0f;
    // Past every refusal: storage from a drawn frame, each vertex written
    // once.
    native::takeStorage(draw.vertices, draw.indices, mesh.vertices.size(), mesh.vertices.size() / 3u * 3u);
    draw.vertices.reserve(mesh.vertices.size());
    for (size_t k = 0; k < mesh.vertices.size(); ++k)
    {
        const GSNativeMesh::Vertex &in = mesh.vertices[k];
        native::Vertex &out = draw.vertices.emplace_back();
        const float w = fogged && in.z != 0.0f ? in.z : 1.0f;
        // Divided back, a whole coordinate can come out a hair off it:
        // rounded to the packet's sixteenths.
        const auto sixteenths = [&](float scaled) {
            return fogged ? std::round(scaled / w * 16.0f) / 16.0f : scaled;
        };
        out.position[0] = sixteenths(in.x) - ofx;
        out.position[1] = sixteenths(in.y) - ofy;
        out.position[2] = in.depth >= 0.0f ? in.depth : 0.0f;
        out.uv[0] = texels ? sixteenths(in.u) : in.u;
        out.uv[1] = texels ? sixteenths(in.v) : in.v;
        out.color[0] = in.r;
        out.color[1] = in.g;
        out.color[2] = in.b;
        out.color[3] = in.a;
        // build2D's fogged form: w = 1 + (F + 0.25) / 255.
        if (fogged)
            out.fog = std::clamp((w - 1.0f) * 255.0f - 0.25f, 0.0f, 255.0f);
    }
    const uint32_t count = static_cast<uint32_t>(draw.vertices.size()) / 3u * 3u;
    draw.indices.reserve(count);
    for (uint32_t k = 0; k < count; ++k)
        draw.indices.push_back(k);
    draw.scissor = {c.scissor.x0, c.scissor.y0, c.scissor.x1 + 1, c.scissor.y1 + 1};
    draw.fog[0] = draw.fog[1] = 255.0f; // a model's F: none (the vertices carry theirs)
    m.fog = fogged;
    draw.fogColor[0] = drawState->fogR;
    draw.fogColor[1] = drawState->fogG;
    draw.fogColor[2] = drawState->fogB;
    m.known = known;
    if (why && std::getenv("RG_NATIVE_UNKNOWN_LOG"))
    {
        static uint64_t seen = 0u;
        if (!(seen & (1ull << why)))
        {
            seen |= 1ull << why;
            std::fprintf(stderr,
                         "[unknown] why %x: frame fbp %x psm %x fbmsk %08x fba %llx tex0 tbp %x psm %x tfx %u tcc %u "
                         "clamp %llx alpha %llx test %llx texa %u/%d\n",
                         why, c.frame.fbp, c.frame.psm, c.frame.fbmsk, (unsigned long long)c.fba, c.tex0.tbp0,
                         c.tex0.psm, c.tex0.tfx, c.tex0.tcc, (unsigned long long)c.clamp,
                         (unsigned long long)c.alpha, (unsigned long long)c.test, drawState->texa.ta0,
                         int(drawState->texa.aem));
        }
    }
    ++s.counts.piecesMade;
    startFromUpload(s, frameBase, seqKey, c.frame.fbw, draw.target);
    if (draw.target != s.layer || s.layer == 0u) // a routed draw leaves the buffer as it was
        s.drawnSeq[seqKey] = ++s.sequence;
    if (!drawLarger(s, draw, c, texels))
    {
        if (drawState->prim.tme && !sprites)
            drawWhole(s, c.tex0, m);
        native::push(std::move(draw));
    }
    return true;
}

void noteEffect(const GSNativeEffect &e)
{
    if (!native::enabled())
        return;
    State &s = state();
    std::lock_guard lock(s.mutex);
    ++s.counts.effects[e.command < 5u ? e.command : 7u];
    if (e.command != GSNativeEffect::kSprites && e.command != GSNativeEffect::kObjectTail)
        return;
    const auto bufferIs = [&](uint32_t index, bool &scene, bool &declared) {
        scene = declared = false;
        if (index >= e.bufferCount)
            return;
        const auto at = s.targetAt.find(e.buffers[index].base);
        declared = at != s.targetAt.end();
        scene = declared && at->second == kSceneTarget;
    };
    for (uint32_t k = 0; k < e.opCount && k < GSNativeEffect::kMaxOps; ++k)
    {
        const GSNativeEffect::Op &op = e.ops[k];
        ++s.counts.effectOps;
        bool scene, declared;
        bufferIs(op.target, scene, declared);
        ++(scene ? s.counts.opsIntoScene : declared ? s.counts.opsIntoDeclared : s.counts.opsIntoUndeclared);
        if (op.source < 0)
        {
            ++s.counts.opsFromNothing;
            continue;
        }
        const uint32_t source = static_cast<uint32_t>(op.source);
        if (source < e.bufferCount && e.buffers[source].layer)
        {
            ++s.counts.opsFromLayer;
            continue;
        }
        bufferIs(source, scene, declared);
        if (declared)
            ++s.counts.opsFromTarget;
        else if (source < e.bufferCount && s.residentTexture.count(e.buffers[source].base))
            ++s.counts.opsFromTexture;
        else
            ++s.counts.opsFromUnknown;
    }
}

namespace
{
// Locked. Step 5c: the object layer commands (gs_types.h's kRouteLayer ...):
// an object's draws into the buffer go to the layer, cleared over its box
// when it is routed; its tail's sprites read the layer (effect() below).
// Tails are drawn in order, so kComposite has nothing left to do.
bool layerCommand(State &s, const GSNativeEffect &e)
{
    switch (e.command)
    {
    case GSNativeEffect::kRouteLayer:
    {
        if (e.bufferCount == 0u)
            return true;
        const uint32_t base = e.buffers[0].base;
        const uint32_t width = std::max(e.buffers[0].fbw, 1u) * 64u;
        const auto declared = s.targets.find(base);
        const uint32_t height = declared != s.targets.end() ? declared->second.height : 448u;
        s.routing = false; // the buffer itself, for its size
        targetForUnrouted(s, base, width, height, 0u);
        const native::Id layer = layerTarget(s, declared != s.targets.end() ? declared->second.width : width, height);
        s.layerBox[0] = std::max<int32_t>(e.box[0], 0);
        s.layerBox[1] = std::max<int32_t>(e.box[1], 0);
        s.layerBox[2] = std::min<int32_t>(e.box[2], s.layerWidth);
        s.layerBox[3] = std::min<int32_t>(e.box[3], s.layerHeight);
        if (s.layerBox[2] > s.layerBox[0] && s.layerBox[3] > s.layerBox[1])
            native::push(rectDraw(layer, s.layerBox, 0u));
        s.routing = true;
        s.routeBase = base;
        ++s.counts.layersRouted;
        return true;
    }
    case GSNativeEffect::kRouteEnd:
        s.routing = false;
        return true;
    case GSNativeEffect::kComposite:
        return true;
    case GSNativeEffect::kObjectTail:
        // Without sprites: an object with nothing to lay over, or one whose
        // tail stays packets, which read the buffer: the layer goes back
        // into it first.
        if (e.bufferCount != 0u && s.layer != 0u && s.layerBox[2] > s.layerBox[0] && s.layerBox[3] > s.layerBox[1])
        {
            const uint32_t base = e.buffers[0].base;
            const native::Id into = targetForUnrouted(s, base, s.layerWidth, s.layerHeight, 0u);
            if (into == 0u)
                return false;
            native::push(rectDraw(into, s.layerBox, s.layer));
            s.drawnSeq[base] = ++s.sequence;
            ++s.counts.tailsBack;
        }
        else
            ++s.counts.tailsEmpty;
        return true;
    default:
        return false;
    }
}
// An edge that ends inside the scissor's last pixel (`last`) goes on to that
// pixel's end, its texel with it: the GS draws a pixel whole, and the host
// pixels whose centres lie past the edge kept what they held. The shadow mask's blur
// (a sprite to 191.2 in a buffer of 192) adds to itself, so a strip there
// grew white frame after frame and darkened the screen's right and bottom.
void toLastPixel(float from, float &to, float texelFrom, float &texelTo, float last)
{
    if (from > last || to <= last || to >= last + 1.0f || to <= from)
        return;
    texelTo += (last + 1.0f - to) * (texelTo - texelFrom) / (to - from);
    to = last + 1.0f;
}
} // namespace

bool effect(const GSNativeEffect &e)
{
    if (!native::enabled())
        return false;
    const bool tail = e.command == GSNativeEffect::kObjectTail && e.opCount != 0u;
    if (e.command != GSNativeEffect::kSprites && !tail)
    {
        if (e.command < GSNativeEffect::kRouteLayer || e.command > GSNativeEffect::kComposite)
            return false;
        State &s = state();
        std::lock_guard lock(s.mutex);
        return layerCommand(s, e);
    }
    // A CT24 read whose TEXA the effect's packets did not set (kTexaFromGs)
    // takes the draw-state mirror's, the GS's at this point; read before
    // this file's lock.
    uint32_t gsTexa = 0u;
    for (uint32_t k = 0; k < std::min<uint32_t>(e.opCount, GSNativeEffect::kMaxOps); ++k)
        if (e.ops[k].flags & GSNativeEffect::kTexaFromGs)
        {
            const GSDrawState mirror = rg::drawstate::current();
            gsTexa = mirror.texa.ta0 | (mirror.texa.aem ? 0x8000u : 0u);
            break;
        }
    State &s = state();
    std::lock_guard lock(s.mutex);
    forgetEvicted(s);
    const auto refuse = [&](uint64_t &why) {
        ++why;
        ++s.counts.effectsRefused;
        return false;
    };
    // Everything is resolved before anything is sent: an effect is the
    // renderer's or the GS's, never split between them.
    const uint32_t ops = std::min<uint32_t>(e.opCount, GSNativeEffect::kMaxOps);
    thread_local std::vector<native::MeshDraw> made;
    thread_local std::vector<uint32_t> bases;
    made.clear();
    bases.clear();
    for (uint32_t k = 0; k < ops; ++k)
    {
        const GSNativeEffect::Op &op = e.ops[k];
        if (op.target >= e.bufferCount)
            return refuse(s.counts.opsNoTarget);
        const GSNativeEffect::Buffer &into = e.buffers[op.target];
        const native::Id target = targetFor(s, into.base, into.width ? into.width : std::max(into.fbw, 1u) * 64u,
                                            into.height, into.psm);
        if (target == 0u)
            return refuse(s.counts.opsNoTarget);
        const bool greenToAlpha = (op.flags & GSNativeEffect::kGreenToAlpha) != 0u;
        native::MeshDraw draw;
        native::takeStorage(draw.vertices, draw.indices, 4u, 6u);
        draw.target = target;
        native::Material &m = draw.material;
        bool known = true;
        if (greenToAlpha)
        {
            // The target's own pixels (the renderer reads a copy), alpha's
            // bits 2-7 from green's, only alpha written.
            ++s.counts.opsGreenToAlpha;
            ++s.counts.opsFeedback;
            m.sourceTarget = target;
            m.textureWidth = m.textureHeight = 1u;
            m.function = native::TextureFunction::Decal;
            m.textureAlpha = true;
            m.shuffle = native::ChannelShuffle::GreenToAlpha;
        }
        else if (op.source >= 0)
        {
            const uint32_t source = static_cast<uint32_t>(op.source);
            if (source >= e.bufferCount)
                return refuse(s.counts.opsNoSource);
            // A tail's sprite from the object's layer (step 5c).
            const bool fromLayer = e.buffers[source].layer != 0u;
            if (fromLayer && (!tail || s.layer == 0u))
                return refuse(s.counts.opsLayer);
            const auto from = fromLayer ? s.targetAt.end() : s.targetAt.find(e.buffers[source].base);
            if (fromLayer)
                m.sourceTarget = s.layer;
            else if (from == s.targetAt.end())
                return refuse(s.counts.opsNoSource);
            if (!fromLayer)
            {
                if (from->second == draw.target)
                    ++s.counts.opsFeedback; // the renderer reads a copy
                m.sourceTarget = from->second;
            }
            m.textureWidth = m.textureHeight = 1u; // the op's UVs are texels
            m.linear = (op.flags & GSNativeEffect::kLinear) != 0u;
            m.function = (op.flags & GSNativeEffect::kDecal)        ? native::TextureFunction::Decal
                         : (op.flags & GSNativeEffect::kHighlight)  ? native::TextureFunction::Highlight
                         : (op.flags & GSNativeEffect::kHighlight2) ? native::TextureFunction::Highlight2
                                                                    : native::TextureFunction::Modulate;
            m.textureAlpha = (op.flags & GSNativeEffect::kTextureAlpha) != 0u;
            if (op.flags & GSNativeEffect::kCt24)
            {
                const uint32_t texa = (op.flags & GSNativeEffect::kTexaFromGs) ? gsTexa : op.texa;
                m.fixedTextureAlpha = static_cast<int16_t>(texa & 0xFFu);
                m.alphaZeroOnBlack = (texa & 0x8000u) != 0u;
            }
        }
        if (op.flags & GSNativeEffect::kBlend)
            known = blendOf(op.alpha, m) && known;
        const bool zmask = true; // the op's depth buffer is never written
        known = testOf(op.test, zmask, m) && known;
        m.colorWrite = (op.flags & GSNativeEffect::kKeepAlpha)   ? 0x7u
                       : (op.flags & GSNativeEffect::kKeepColor) ? 0x8u
                                                                 : 0xFu;
        if (greenToAlpha)
            m.colorWrite = 0x8u;
        if (m.depthTest != native::Compare::Always)
        {
            ++s.counts.opsDepth;
            const uint32_t zbp = static_cast<uint32_t>(op.zbuf & 0x1FFu) * 32u;
            draw.depthTarget = depthTarget(s, zbp, e.buffers[op.target].base, draw.target);
            draw.camera = s.lastCamera;
        }
        const float x0 = op.rect[0], y0 = op.rect[1];
        float x1 = op.rect[2], y1 = op.rect[3];
        const float z0 = static_cast<float>(op.z[0]), z1 = static_cast<float>(op.z[1]);
        // A green-to-alpha op reads each pixel of its own rect (the colour
        // filter's carries no UVs).
        const float u0 = greenToAlpha ? x0 : op.uv[0], v0 = greenToAlpha ? y0 : op.uv[1];
        float u1 = greenToAlpha ? x1 : op.uv[2], v1 = greenToAlpha ? y1 : op.uv[3];
        toLastPixel(x0, x1, u0, u1, op.scissor[2]);
        toLastPixel(y0, y1, v0, v1, op.scissor[3]);
        const float corners[4][5] = {{x0, y0, z0, u0, v0},
                                     {x1, y0, z1, u1, v0},
                                     {x0, y1, z0, u0, v1},
                                     {x1, y1, z1, u1, v1}};
        draw.vertices.resize(4);
        for (int v = 0; v < 4; ++v)
        {
            native::Vertex &out = draw.vertices[v];
            out.position[0] = corners[v][0];
            out.position[1] = corners[v][1];
            out.position[2] = corners[v][2];
            out.uv[0] = corners[v][3];
            out.uv[1] = corners[v][4];
            for (int ch = 0; ch < 4; ++ch)
                out.color[ch] = op.rgba[ch];
        }
        draw.indices = {0u, 1u, 2u, 1u, 3u, 2u};
        draw.scissor = {static_cast<int32_t>(op.scissor[0]), static_cast<int32_t>(op.scissor[1]),
                        static_cast<int32_t>(op.scissor[2]) + 1, static_cast<int32_t>(op.scissor[3]) + 1};
        draw.fog[0] = draw.fog[1] = 255.0f;
        m.known = known;
        made.push_back(std::move(draw));
        bases.push_back(into.base);
    }
    for (size_t k = 0; k < made.size(); ++k)
    {
        if (made[k].target != s.layer || s.layer == 0u)
            s.drawnSeq[bases[k]] = ++s.sequence;
        native::push(std::move(made[k]));
    }
    ++s.counts.effectsMade;
    if (tail)
        ++s.counts.tailsMade;
    s.counts.opsMade += made.size();
    return true;
}

uint64_t uploadHash(const uint8_t *data, size_t size)
{
    return imageHash(data, size);
}

bool pipelineOn()
{
    return native::enabled();
}

uint32_t textureAt(uint32_t tbp, uint32_t psm)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    const auto it = s.textureAt.find(tbp);
    return it != s.textureAt.end() && it->second.first == (psm & 0x3Fu) ? it->second.second : 0u;
}

uint32_t paletteAt(uint32_t cbp)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    const auto it = s.paletteAt.find(cbp);
    return it != s.paletteAt.end() ? it->second : 0u;
}

uint32_t targetAt(uint32_t base)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    const auto it = s.targetAt.find(base);
    return it != s.targetAt.end() ? it->second : 0u;
}

uint32_t captureTarget(uint32_t base, bool &open)
{
    State &s = state();
    std::lock_guard lock(s.mutex);
    const auto at = s.targetAt.find(base);
    const auto declared = s.targets.find(base);
    // The display buffer is the frame shown: natively, the scene as last drawn.
    if (at == s.targetAt.end() ||
        (declared != s.targets.end() && declared->second.role == native::TargetRole::Display))
    {
        open = false;
        return kSceneTarget;
    }
    open = true;
    return at->second;
}

bool readDepth(uint32_t base, uint32_t psm, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
               std::vector<uint8_t> &out)
{
    if (!native::enabled())
        return false;
    psm &= 0x3Fu;
    const uint32_t bytesPerPixel = psm == 0x30u ? 4u : psm == 0x31u ? 3u : (psm == 0x32u || psm == 0x3Au) ? 2u : 0u;
    if (bytesPerPixel == 0u || width == 0u || height == 0u || width > native::kMaxDepthSide ||
        height > native::kMaxDepthSide)
        return false;
    native::DepthBlock block;
    float scale = 0.0f, offset = 0.0f;
    {
        State &s = state();
        std::lock_guard lock(s.mutex);
        ++s.depthReads;
        const auto at = s.depthAt.find(base);
        if (at != s.depthAt.end())
            block.target = at->second;
        else
            ++s.depthNoTarget;
        scale = s.lastDepthScale;
        offset = s.lastDepthOffset;
    }
    block.x = static_cast<int32_t>(x);
    block.y = static_cast<int32_t>(y);
    block.width = width;
    block.height = height;
    // Until there is an answer (or with no depth drawn there): the clear's
    // 0, as the GS's memory would hold.
    thread_local std::vector<float> depth;
    depth.assign(size_t(width) * height, 0.0f);
    if (block.target != 0u && native::readDepth(block, depth))
    {
        State &s = state();
        std::lock_guard lock(s.mutex);
        ++s.depthAnswered;
    }
    const double maximum = bytesPerPixel == 4u ? 4294967295.0 : bytesPerPixel == 3u ? 16777215.0 : 65535.0;
    out.resize(size_t(width) * height * bytesPerPixel);
    for (size_t i = 0; i < depth.size(); ++i)
    {
        // Reversed depth d is (1 - z/w) / 2 of the projection's z; the GS's
        // Z is v22 z/w + v32 through the camera's viewport.
        const float d = depth[i];
        double z = d > 0.0f ? double(scale) * (1.0 - 2.0 * double(d)) + double(offset) : 0.0;
        z = std::clamp(z, 0.0, maximum);
        const uint32_t value = static_cast<uint32_t>(z);
        for (uint32_t b = 0; b < bytesPerPixel; ++b)
            out[i * bytesPerPixel + b] = static_cast<uint8_t>(value >> (8u * b));
    }
    return true;
}
} // namespace rg::nativeproducer

#else

namespace rg::nativeproducer
{
uint32_t texture(const TextureLevel &) { return 0u; }
void palette(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {}
void prepareRegions() {}
void target(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, int) {}
void noteWithheld(bool, uint32_t) {}
void notePassed(Passed) {}
void noteSplit() {}
bool takeProduced(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, bool &, uint64_t &, uint32_t &) { return false; }
void noteContinuedInPacket() {}
void noteHoles(const HoleCounts &) {}
void touched(const uint8_t *, size_t) {}
bool selfTestTextureReuse() { return true; }
bool selfTestVertices() { return true; }
bool selfTestTriangles() { return true; }
bool mesh(const GSNativeMesh &, const GSDrawState *, const uint8_t *, uint32_t) { return false; }
std::shared_ptr<const dq8::gfx::native::KeptVertices> keepVertices(const std::vector<std::vector<GSNativeMesh::Vertex>> &, const float[4], const std::vector<std::vector<dq8::gfx::native::VertexBones>> &) { return {}; }
bool insideClip(const uint8_t *, const std::vector<GSNativeMesh::Vertex> &) { return false; }
size_t keptTogether(const dq8::gfx::native::KeptVertices &, size_t) { return 1u; }
bool keptMesh(const GSNativeMesh::Header &, const std::vector<std::vector<GSNativeMesh::Vertex>> &, size_t, size_t, const std::shared_ptr<const dq8::gfx::native::KeptVertices> &, const GSDrawState *, const uint8_t *, const KeptMove &) { return false; }
bool checkKept(const GSNativeMesh::Header &, const std::vector<std::vector<GSNativeMesh::Vertex>> &, size_t, size_t, const std::shared_ptr<const dq8::gfx::native::KeptVertices> &, const uint8_t *) { return true; }
bool pipelineOn() { return false; }
uint64_t uploadHash(const uint8_t *, size_t) { return 0u; }
uint32_t captureTarget(uint32_t, bool &) { return 0u; }
bool readDepth(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, std::vector<uint8_t> &) { return false; }
void replaceUpload(bool, uint32_t, uint32_t, uint32_t, uint32_t, const uint8_t *, uint32_t) {}
void hostUpload(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, const uint8_t *, uint32_t) {}
void noteEffect(const GSNativeEffect &) {}
bool piece(const GSNativeMesh &, const GSDrawState *, bool, bool) { return false; }
bool effect(const GSNativeEffect &) { return false; }
void noteLocalCopy(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                   uint32_t, uint32_t) {}
uint32_t textureAt(uint32_t, uint32_t) { return 0u; }
uint32_t paletteAt(uint32_t) { return 0u; }
uint32_t targetAt(uint32_t) { return 0u; }
} // namespace rg::nativeproducer

#endif
