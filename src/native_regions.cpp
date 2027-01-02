#include "native_regions.h"

#include "picture_cache.h"
#include "scene_pages.h"
#include "texture_pack.h"

#include "gfx/backends/sdlgpu/sdlgpu_region_hash.h"
#include "gfx/native/native_pipeline.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rg::nativeregions
{
namespace
{
namespace native = dq8::gfx::native;
using dq8::gfx::kRegionBorderMargin;

constexpr uint32_t kT4 = 0x14u, kT4hl = 0x24u, kT4hh = 0x2Cu;

struct Rect
{
    uint32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint32_t width() const { return x1 - x0; }
    uint32_t height() const { return y1 - y0; }
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    bool operator==(const Rect &) const = default;
};

// A picture the renderer has.
struct Made
{
    native::Id id = 0;
    uint32_t factor = 0; // of its texels to the game's
    bool nearest = false;
    bool sheet = false;  // a pack's, which only the packs' switches change
    bool always = false; // the renderer keeps it until it is told
};

// One sprite or triangle of a draw.
struct Primitive
{
    size_t first = 0, count = 0; // its vertices
    bool sprite = false;
    native::Vertex a, b; // a sprite's two corners as the game gave them
};

// Where a primitive is drawn from.
struct Part
{
    Primitive p;
    bool dropped = false; // a border copy its picture stands for, or its picture is awaited
    bool larger = false;
    Made made;
    Rect region;
    bool margin = false; // a border or shadow version, with its margin
    bool sheet = false;  // from a sheet, only the texels it samples
    Rect sampled;        // those
};

// A region of a texture as the draw reads it.
struct Named
{
    native::Id texture = 0;
    uint32_t width = 0, height = 0, psm = 0;
    Rect region;
    bool operator==(const Named &) const = default;
};
struct NamedHash
{
    size_t operator()(const Named &n) const
    {
        uint64_t h = dq8::gfx::regionhash::kSeed;
        for (const uint64_t value : {uint64_t(n.texture), uint64_t(n.width) << 32 | uint64_t(n.height) << 8 | n.psm,
                                     uint64_t(n.region.x0) << 32 | n.region.y0, uint64_t(n.region.x1) << 32 | n.region.y1})
            h = (h ^ value) * 1099511628211ull;
        return static_cast<size_t>(h ^ (h >> 32));
    }
};

struct State
{
    uint64_t generation = 0, packs = 0;
    // The regions' hashes, asked for at every draw of them: a texture's
    // texels never change under its id, and no id is used again.
    std::unordered_map<Named, uint64_t, NamedHash> texels;
    std::unordered_map<uint64_t, Made> made;
    // Those made before the makers' answers changed: drawn until the new
    // answer comes.
    std::unordered_map<uint64_t, Made> before;
    std::unordered_set<uint64_t> missing;
    std::unordered_map<uint64_t, uint64_t> clutHash; // by palette record, CPSM and CSM
    std::unordered_map<uint64_t, bool> wanted;       // by that hash
    std::unordered_map<uint64_t, Rect> sheets;       // by that hash too: a pack's sheet, or empty
    std::unordered_set<uint64_t> past;               // those with a picture drawn past the texture
    // A glyph's border copies, marked: how many have come since the last
    // other primitive, the first one's texels, whether a picture stands for
    // them, and their marks (SdlGpuBackend's border* members).
    uint32_t borderIndex = 0;
    Rect borderGlyph, borderShown;
    bool borderRounded = false;
    int borderBefore = 0, borderMarks = 0;
    std::vector<uint8_t> shown, full, pixels;
    // The pictures being made: since when each is awaited and when a draw last
    // asked for it, and whether the last one asked for is.
    struct Wait
    {
        std::chrono::steady_clock::time_point first, last;
    };
    std::unordered_map<uint64_t, Wait> awaited;
    // The waits on the spot (drawnOnce): when the last ended, and how long
    // those of the same screen took together.
    std::chrono::steady_clock::time_point stopped;
    std::chrono::steady_clock::duration stoppedFor{};
    bool waiting = false;
    // The pictures of the runs before, asked for ahead (askAhead).
    std::vector<std::shared_ptr<const rg::pictureCache::Asked>> ahead;
    std::deque<std::shared_ptr<const rg::pictureCache::Asked>> aheadMade; // being made
    size_t aheadNext = 0;
    std::vector<std::shared_ptr<const rg::pictureCache::Asked>> aheadMissed; // no maker knew them yet
    int aheadPasses = 0;
    std::chrono::steady_clock::time_point aheadPassed;
    uint32_t aheadScale = 0;
    std::chrono::steady_clock::time_point aheadAsked;
    // The packs' sheets to make ahead (sheetsAhead), for a packsGeneration().
    std::vector<uint64_t> sheetsLeft; // by palette
    uint64_t sheetsBytes = 0;
    uint64_t sheetsOf = ~uint64_t(0);
    bool sheetsDone = false;
    Counts counts;
};

State &state()
{
    static State s;
    return s;
}

// A draw's primitives: six vertices as native_2d.cpp lays a sprite out
// (a, b's x with a's y, b; a, b, a's x with b's y), or three.
Primitive primitiveAt(const std::vector<native::Vertex> &v, size_t first)
{
    const auto same = [](const native::Vertex &p, const native::Vertex &q) {
        return p.position[0] == q.position[0] && p.position[1] == q.position[1] && p.uv[0] == q.uv[0] &&
               p.uv[1] == q.uv[1];
    };
    Primitive p;
    p.first = first;
    if (first + 6u <= v.size())
    {
        const native::Vertex &a = v[first], &c1 = v[first + 1u], &b = v[first + 2u], &c2 = v[first + 5u];
        if (same(a, v[first + 3u]) && same(b, v[first + 4u]) && c1.position[0] == b.position[0] &&
            c1.position[1] == a.position[1] && c2.position[0] == a.position[0] && c2.position[1] == b.position[1] &&
            c1.uv[0] == b.uv[0] && c1.uv[1] == a.uv[1] && c2.uv[0] == a.uv[0] && c2.uv[1] == b.uv[1])
        {
            p.count = 6u;
            p.sprite = true;
            p.a = a;
            p.b = b;
            return p;
        }
    }
    p.count = std::min<size_t>(3u, v.size() - first);
    return p;
}

// How many sixteenths of a pixel above the whole pixel a sprite is, when its
// two corners agree on 1, 2 or 3: a copy the host marked.
int marksOf(const Primitive &p, float offsetY)
{
    if (!p.sprite)
        return 0;
    const auto marks = [&](const native::Vertex &v) {
        return (16 - (static_cast<int>(std::lround((v.position[1] + offsetY) * 16.0f)) & 15)) & 15;
    };
    const int m = marks(p.a);
    return m >= 1 && m <= 3 && marks(p.b) == m ? m : 0;
}

void lower(std::vector<native::Vertex> &v, Primitive &p, int marks)
{
    const float down = float(marks) / 16.0f;
    for (size_t k = p.first; k < p.first + p.count; ++k)
        v[k].position[1] += down;
    p.a.position[1] += down;
    p.b.position[1] += down;
}

// The texture rectangle a primitive takes its art from (spriteTexelRect in
// sdlgpu_backend.cpp).
bool texelRect(const std::vector<native::Vertex> &v, const Primitive &p, const Source &t, Rect &region)
{
    float u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f;
    for (size_t k = p.first; k < p.first + p.count; ++k)
    {
        u0 = std::min(u0, v[k].uv[0]);
        u1 = std::max(u1, v[k].uv[0]);
        v0 = std::min(v0, v[k].uv[1]);
        v1 = std::max(v1, v[k].uv[1]);
    }
    if (u0 < 0.0f || v0 < 0.0f)
        return false;
    region = {static_cast<uint32_t>(u0), static_cast<uint32_t>(v0), static_cast<uint32_t>(std::ceil(u1)),
              static_cast<uint32_t>(std::ceil(v1))};
    if (region.x1 == t.width + 1u || (p.sprite && t.clampU && region.x0 < t.width && region.x1 > t.width))
        region.x1 = t.width;
    if (region.y1 == t.height + 1u || (p.sprite && t.clampV && region.y0 < t.height && region.y1 > t.height))
        region.y1 = t.height;
    return !region.empty() && region.x1 <= t.width && region.y1 <= t.height;
}

// The texels the GS samples along a sprite's side from p0 to p1, t0 to t1 of
// the texture, at the pixels it covers.
bool sampledAlong(double p0, double p1, double t0, double t1, uint32_t &first, uint32_t &end)
{
    if (p0 == p1)
        return false;
    const double start = std::ceil(std::min(p0, p1)), last = std::ceil(std::max(p0, p1)) - 1.0;
    if (start > last)
        return false;
    const auto texel = [&](double pixel) {
        return std::floor(t0 + (t1 - t0) * (pixel - p0) / (p1 - p0) + 1.0 / 256.0);
    };
    const double lo = std::min(texel(start), texel(last)), hi = std::max(texel(start), texel(last));
    if (lo < 0.0)
        return false;
    first = static_cast<uint32_t>(lo);
    end = static_cast<uint32_t>(hi) + 1u;
    return true;
}

// The texels the GS samples for a sprite at the pixels it covers, whatever
// the scissor (spriteSampledTexels in sdlgpu_backend.cpp).
bool sampledTexels(const Primitive &p, Rect &sampled)
{
    return sampledAlong(p.a.position[0], p.b.position[0], p.a.uv[0], p.b.uv[0], sampled.x0, sampled.x1) &&
           sampledAlong(p.a.position[1], p.b.position[1], p.a.uv[1], p.b.uv[1], sampled.y0, sampled.y1);
}

// The columns narrowed() noted, by the sprite's size and texture coordinates:
// wherever a menu then moves it. What is on the screen is noted again every
// frame; when kMostNarrowed are held they become the ones before, still looked
// in, so none is lost between its note and its draw.
struct Columns
{
    uint32_t first = 0, end = 0;
};
constexpr size_t kMostNarrowed = 4096u;
std::mutex g_narrowedMutex;
std::unordered_map<uint64_t, Columns> g_narrowed, g_narrowedBefore;

uint64_t narrowedKey(const Narrowed &n)
{
    namespace hash = dq8::gfx::regionhash;
    uint64_t h = hash::kSeed;
    for (const int32_t value : {n.width, n.height, n.u0, n.u1, n.v0, n.v1})
        h = hash::step(h, static_cast<uint32_t>(value));
    return h;
}

bool columnsOf(const Primitive &p, Columns &columns)
{
    const auto fixed = [](float value) { return static_cast<int32_t>(std::lround(value * 16.0f)); };
    Narrowed n;
    n.width = fixed(p.b.position[0]) - fixed(p.a.position[0]);
    n.height = fixed(p.b.position[1]) - fixed(p.a.position[1]);
    n.u0 = fixed(p.a.uv[0]);
    n.u1 = fixed(p.b.uv[0]);
    n.v0 = fixed(p.a.uv[1]);
    n.v1 = fixed(p.b.uv[1]);
    const uint64_t key = narrowedKey(n);
    std::lock_guard lock(g_narrowedMutex);
    for (const auto *notes : {&g_narrowed, &g_narrowedBefore})
        if (const auto known = notes->find(key); known != notes->end())
        {
            columns = known->second;
            return true;
        }
    return false;
}

// The palette as the GS backend hashes it (GsTextureCache::hashClutWindow):
// each entry's word in its order, a 16-bit one's as stored.
uint64_t clutHashOf(State &s, const Source &t)
{
    const uint64_t key = (uint64_t(t.palette) << 8) | (t.cpsm << 1) | (t.csm & 1u);
    if (const auto known = s.clutHash.find(key); known != s.clutHash.end())
        return known->second;
    namespace hash = dq8::gfx::regionhash;
    uint64_t h = hash::step(hash::step(hash::kSeed, t.cpsm), t.csm);
    for (uint32_t i = 0; i < t.entries; ++i)
    {
        const uint8_t *c = t.colors + i * 4u;
        const uint32_t word = t.cpsm == 0u ? c[0] | (c[1] << 8) | (c[2] << 16) | (uint32_t(c[3]) << 24)
                                           : (c[0] >> 3) | ((c[1] >> 3) << 5) | ((c[2] >> 3) << 10) |
                                                 (c[3] >= 0x80u ? 0x8000u : 0u);
        h = hash::step(h, word);
    }
    s.clutHash[key] = h;
    return h;
}

// The whole of a picture a pack has as a sheet, or empty: a sprite that shows
// part of it is drawn from the one picture, made once, whatever the part (a
// help card slides in from past the screen's edge).
Rect sheetOf(State &s, const Source &t)
{
    const uint64_t clut = clutHashOf(s, t);
    auto known = s.sheets.find(clut);
    if (known == s.sheets.end())
    {
        Rect sheet;
        if (!rg::texturePack::sheetSize(clut, sheet.x1, sheet.y1))
            sheet = {};
        known = s.sheets.emplace(clut, sheet).first;
    }
    return known->second;
}

// A region's texels as the GS backend hashes them (GsTextureCache::expand).
uint64_t readTexelHash(const Source &t, const Rect &region)
{
    namespace hash = dq8::gfx::regionhash;
    uint64_t h = hash::step(hash::step(hash::step(hash::kSeed, t.width), t.height), t.psm);
    const bool four = t.psm == kT4 || t.psm == kT4hl || t.psm == kT4hh;
    static thread_local std::vector<uint8_t> row;
    for (uint32_t y = region.y0; y < region.y1; ++y)
    {
        const uint8_t *in = t.indices + size_t(y) * t.heldWidth + region.x0;
        if (!four)
        {
            h = hash::bytes(h, in, region.width());
            continue;
        }
        // Two to a byte, the first low.
        row.clear();
        for (uint32_t x = 0; x < region.width(); x += 2u)
            row.push_back(static_cast<uint8_t>((in[x] & 15u) |
                                               ((x + 1u < region.width() ? in[x + 1u] & 15u : 0u) << 4)));
        h = hash::bytes(h, row.data(), row.size());
    }
    return h;
}

uint64_t texelHash(State &s, const Source &t, const Rect &region)
{
    const Named name{t.texture, t.width, t.height, t.psm, region};
    if (const auto known = s.texels.find(name); known != s.texels.end())
        return known->second;
    if (s.texels.size() >= 16384u)
        s.texels.clear(); // those of textures long gone too
    return s.texels[name] = readTexelHash(t, region);
}

// RG_OLD_ART_TRACE=1: a line for each picture that was not ready when it was
// first drawn: for how long it was awaited, and in how many draws.
bool tracing()
{
    static const bool on = [] {
        const char *value = std::getenv("RG_OLD_ART_TRACE");
        return value && *value && *value != '0';
    }();
    return on;
}

struct Awaited
{
    std::chrono::steady_clock::time_point first;
    uint32_t draws = 0;
};
std::unordered_map<uint64_t, Awaited> g_awaited; // the renderer's thread

void traceWait(uint64_t id, bool ready, uint64_t texels, uint64_t clut, uint32_t width, uint32_t height)
{
    if (!tracing())
        return;
    const auto now = std::chrono::steady_clock::now();
    if (!ready)
    {
        ++g_awaited.try_emplace(id, Awaited{now, 0u}).first->second.draws;
        return;
    }
    const auto found = g_awaited.find(id);
    if (found == g_awaited.end())
        return;
    const auto since = [&](auto from) { return std::chrono::duration<double, std::milli>(now - from).count(); };
    std::fprintf(stderr, "[old-art] %.3f %016llX_%016llX_%ux%u awaited %.1f ms, %u draws\n",
                 std::chrono::duration<double>(found->second.first.time_since_epoch()).count(),
                 static_cast<unsigned long long>(texels), static_cast<unsigned long long>(clut), width, height,
                 since(found->second.first), found->second.draws);
    g_awaited.erase(found);
}

// The picture drawn while `id`'s new one was awaited, needed no more. One the
// renderer keeps is let go only when told.
void dropBefore(State &s, uint64_t id)
{
    const auto before = s.before.find(id);
    if (before == s.before.end())
        return;
    if (before->second.always)
    {
        native::Texture gone; // of no size: let go
        gone.id = before->second.id;
        native::push(std::move(gone));
    }
    s.before.erase(before);
}

// The picture in s.pixels, given to the renderer and kept by `id`.
Made keep(State &s, uint64_t id, uint32_t width, uint32_t height, uint32_t factor, int reply, native::Id &nextTexture,
          bool sheet = false, bool always = false)
{
    Made out;
    out.id = nextTexture++;
    out.factor = factor;
    out.nearest = (reply & dq8::gfx::kRegionNearest) != 0;
    out.sheet = sheet;
    out.always = always;
    s.made[id] = out;
    dropBefore(s, id);
    ++s.counts.made;
    native::Texture record;
    record.id = out.id;
    record.width = static_cast<uint16_t>(width);
    record.height = static_cast<uint16_t>(height);
    record.format = native::PixelFormat::Rgba8;
    record.kept = always;
    record.texels = std::make_shared<std::vector<uint8_t>>(std::move(s.pixels));
    s.pixels.clear();
    native::push(std::move(record));
    return out;
}

// While a picture is made the game's own art is not drawn in its place: it
// would show for a moment and change (the player saw every card, word and
// frame do so). Past this long it is, as the maker may never answer.
// The wait starts over for one no draw asked for in a while (a card passed by
// and come back to).
constexpr auto kLongestWait = std::chrono::seconds(2);
constexpr auto kNotAsked = std::chrono::milliseconds(250);
bool waitFor(State &s, uint64_t id)
{
    static const bool own = [] {
        const char *value = std::getenv("RG_OLD_ART");
        return value && *value && *value != '0';
    }();
    const auto now = std::chrono::steady_clock::now();
    auto &wait = s.awaited.try_emplace(id, State::Wait{now, now}).first->second;
    if (now - wait.last > kNotAsked)
        wait.first = now;
    wait.last = now;
    return !own && now - wait.first < kLongestWait;
}

// The pieces of the pause screens of a scene and a movie (the game's lists at
// 0x451CD0, and the European ones, src/text_language.cpp): drawn once, for as
// long as the pause lasts, so their pictures are waited for on the spot.
bool drawnOnce(const Rect &r)
{
    static constexpr Rect kPieces[] = {
        {188, 236, 256, 256}, {144, 158, 220, 176}, {144, 142, 220, 160}, {122, 76, 256, 96}, {122, 96, 256, 116},
        {108, 44, 130, 66},   {130, 44, 152, 66},   {196, 20, 256, 40},   {196, 0, 228, 26},  {134, 136, 220, 156}};
    return std::find(std::begin(kPieces), std::end(kPieces), r) != std::end(kPieces);
}
constexpr auto kLongestStop = std::chrono::milliseconds(150); // of a screen's pieces together
constexpr auto kNextStop = std::chrono::seconds(1);           // after which it is another screen

std::atomic<bool> g_askAgain{false};

// The picture to draw while `id`'s new one is awaited, if it had one.
bool drawnBefore(State &s, uint64_t id, Made &out)
{
    const auto before = s.before.find(id);
    if (before == s.before.end())
        return false;
    out = before->second;
    s.waiting = false;
    return true;
}

// The versions of a request, as `version` in rg::pictureCache::Asked.
constexpr uint32_t kBold = 1u, kBorder = 2u, kShadow = 4u, kOverBlack = 8u;

// The pictures of the runs before that this build has not drawn, asked of the
// makers a few at a time, so that what shows meanwhile is not kept waiting
// behind them; many before the game draws (`boot`), when nothing does.
void askAhead(State &s, uint32_t scale, bool boot)
{
    const size_t atOnce = boot ? 256u : 4u;
    constexpr int kPasses = 400;
    constexpr auto kRetry = std::chrono::milliseconds(250), kRetryBoot = std::chrono::milliseconds(30);
    // At most a thirtieth of the thread's time once the game draws.
    const auto kEvery = std::chrono::milliseconds(boot ? 4 : 16);
    const auto kLongest = std::chrono::microseconds(boot ? 1000 : 500);
    const auto start = std::chrono::steady_clock::now();
    if (start - s.aheadAsked < kEvery)
        return;
    s.aheadAsked = start;
    if (s.aheadScale != scale)
    {
        if (!rg::pictureCache::remembered(scale, s.ahead))
            return;
        s.aheadScale = scale;
        s.aheadNext = 0;
        s.aheadMade.clear();
        s.aheadMissed.clear();
        s.aheadPasses = 0;
    }
    // A maker knows a font's glyphs only once the game has loaded the font:
    // those nobody knew are asked for again for a while, after the rest.
    if (!s.aheadMissed.empty() && start - s.aheadPassed >= (boot ? kRetryBoot : kRetry) && s.aheadPasses < kPasses)
    {
        ++s.aheadPasses;
        s.aheadPassed = start;
        s.ahead.erase(s.ahead.begin(), s.ahead.begin() + std::ptrdiff_t(s.aheadNext));
        s.ahead.insert(s.ahead.end(), s.aheadMissed.begin(), s.aheadMissed.end());
        s.aheadMissed.clear();
        s.aheadNext = 0;
    }
    if (s.aheadNext >= s.ahead.size() && s.aheadMade.empty())
        return;
    std::vector<uint8_t> shown, pixels;
    // The makers' answer.
    const auto ask = [&](const rg::pictureCache::Asked &asked) {
        if (!rg::texturePack::wantsPalette(asked.clut))
            return dq8::gfx::kRegionNone;
        shown = asked.full;
        for (uint32_t y = 0; y < asked.height; ++y)
            for (uint32_t x = 0; x < asked.width; ++x)
                if (const uint32_t u = x + asked.x, v = y + asked.y;
                    u < asked.shown[0] || u >= asked.shown[2] || v < asked.shown[1] || v >= asked.shown[3])
                    shown[(size_t(y) * asked.width + x) * 4u + 3u] = 0u;
        dq8::gfx::RegionRequest request;
        request.texels = asked.texels;
        request.clut = asked.clut;
        request.width = asked.width;
        request.height = asked.height;
        request.x = asked.x;
        request.y = asked.y;
        request.rgba = shown.data();
        request.full = asked.full.data();
        request.scale = asked.scale;
        request.bold = (asked.version & kBold) != 0u;
        request.border = (asked.version & kBorder) != 0u;
        request.shadow = (asked.version & kShadow) != 0u;
        request.overBlack = (asked.version & kOverBlack) != 0u;
        request.ahead = true;
        uint32_t width = 0, height = 0;
        return rg::texturePack::lookupRegion(request, width, height, pixels) &
               ~(dq8::gfx::kRegionNearest | dq8::gfx::kRegionUnmasked);
    };
    const auto inTime = [&] { return std::chrono::steady_clock::now() - start < kLongest; };
    while (!s.aheadMade.empty() && inTime() && ask(*s.aheadMade.front()) != dq8::gfx::kRegionPending)
        s.aheadMade.pop_front();
    while (s.aheadNext < s.ahead.size() && s.aheadMade.size() < atOnce && inTime())
    {
        const auto asked = s.ahead[s.aheadNext++];
        const int answer = ask(*asked);
        if (answer == dq8::gfx::kRegionPending)
            s.aheadMade.push_back(asked);
        else if (answer == dq8::gfx::kRegionNone)
            s.aheadMissed.push_back(asked);
    }
}

// The makers' answers changed: the old pictures are drawn until the new ones
// come (and go with the renderer's budget), and the ones of the runs before
// are asked for again.
void follow(State &s)
{
    if (g_askAgain.exchange(false, std::memory_order_relaxed))
        s.aheadScale = 0;
    const uint64_t now = rg::texturePack::generation();
    if (now == s.generation)
        return;
    s.generation = now;
    const uint64_t packs = rg::texturePack::packsGeneration();
    std::unordered_map<uint64_t, Made> sheets;
    for (const auto &[id, made] : s.made)
    {
        if (made.sheet && packs == s.packs)
            sheets[id] = made;
        else
        {
            dropBefore(s, id);
            s.before[id] = made;
        }
    }
    s.made = std::move(sheets);
    s.packs = packs;
    s.missing.clear();
    s.wanted.clear();
    s.sheets.clear();
    s.awaited.clear();
    s.aheadScale = 0;
}

// The picture of a region, or its border or shadow version: kept, or asked
// of the makers (GsTextureCache::replacement).
bool picture(State &s, const Source &t, const Rect &region, const Rect &sampled, uint32_t scale, bool border,
             bool shadow, bool bold, bool overBlack, native::Id &nextTexture, Made &out)
{
    s.waiting = false;
    if (region.x1 > t.heldWidth || region.y1 > t.heldHeight)
        return false; // rows of other data, which the producer does not have with it
    const uint64_t clut = clutHashOf(s, t);
    if (const auto w = s.wanted.find(clut); w != s.wanted.end())
    {
        if (!w->second)
            return false;
    }
    else if (!(s.wanted[clut] = rg::texturePack::wantsPalette(clut)))
        return false;
    const uint64_t texels = texelHash(s, t, region);
    uint64_t id = dq8::gfx::regionhash::kSeed;
    for (const uint64_t value :
         {texels, clut, uint64_t(region.width()) << 32 | region.height(),
          uint64_t(scale) << 4 | (overBlack ? 8u : 0u) | (shadow ? 4u : 0u) | (border ? 2u : 0u) | (bold ? 1u : 0u),
          uint64_t(sampled.x0) << 48 | uint64_t(sampled.y0) << 32 | uint64_t(sampled.x1) << 16 | sampled.y1})
    {
        id ^= value;
        id *= 1099511628211ull;
    }
    if (const auto made = s.made.find(id); made != s.made.end())
    {
        out = made->second;
        return true;
    }
    if (s.missing.contains(id))
        return false;
    const uint32_t w = region.width(), h = region.height();
    s.full.resize(size_t(w) * h * 4u);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
        {
            const uint8_t index = t.indices[size_t(y + region.y0) * t.heldWidth + x + region.x0];
            std::copy_n(t.colors + std::min<uint32_t>(index, t.entries - 1u) * 4u, 4u,
                        s.full.data() + (size_t(y) * w + x) * 4u);
        }
    const auto isShown = [&](uint32_t x, uint32_t y) {
        return x >= sampled.x0 && x < sampled.x1 && y >= sampled.y0 && y < sampled.y1;
    };
    s.shown = s.full;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
            if (!isShown(x + region.x0, y + region.y0))
                s.shown[(size_t(y) * w + x) * 4u + 3u] = 0u;
    dq8::gfx::RegionRequest request;
    request.texels = texels;
    request.clut = clut;
    request.width = w;
    request.height = h;
    request.x = region.x0;
    request.y = region.y0;
    request.rgba = s.shown.data();
    request.full = s.full.data();
    request.scale = scale;
    request.border = border;
    request.shadow = shadow;
    request.bold = bold;
    request.overBlack = overBlack;
    uint32_t width = 0, height = 0;
    const auto ask = [&] { return rg::texturePack::lookupRegion(request, width, height, s.pixels); };
    int reply = ask();
    bool once = false;
    if (reply == dq8::gfx::kRegionPending)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto waited = s.awaited.find(id);
        // The letters' own picture comes before a pack's: remembered if it is
        // theirs that is awaited (an asking ahead leaves the packs out).
        if (waited == s.awaited.end())
        {
            dq8::gfx::RegionRequest makers = request;
            makers.ahead = true;
            uint32_t none = 0;
            if (!rg::texturePack::hasPicture(request) ||
                rg::texturePack::lookupRegion(makers, none, none, s.pixels) != dq8::gfx::kRegionNone)
                rg::pictureCache::remember({id, texels, clut, region.x0, region.y0, w, h,
                                            {sampled.x0, sampled.y0, sampled.x1, sampled.y1}, scale,
                                            (bold ? kBold : 0u) | (border ? kBorder : 0u) | (shadow ? kShadow : 0u) |
                                                (overBlack ? kOverBlack : 0u),
                                            s.full});
        }
        // (One asked for a moment ago is drawn every frame: another screen's.)
        once = drawnOnce(region) && (waited == s.awaited.end() || start - waited->second.last > kNotAsked);
        if (once)
        {
            if (start - s.stopped > kNextStop)
                s.stoppedFor = {};
            auto now = start;
            while (reply == dq8::gfx::kRegionPending && s.stoppedFor + (now - start) < kLongestStop)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                reply = ask();
                now = std::chrono::steady_clock::now();
            }
            s.stopped = now;
            s.stoppedFor += now - start;
        }
    }
    const int answer = reply & ~(dq8::gfx::kRegionNearest | dq8::gfx::kRegionUnmasked);
    traceWait(id, answer != dq8::gfx::kRegionPending, texels, clut, w, h);
    if (answer == dq8::gfx::kRegionPending)
    {
        // One drawn once and still not made: the game's own, not the one
        // before, which may show the other device's buttons.
        s.waiting = waitFor(s, id) && !once;
        return !once && drawnBefore(s, id, out);
    }
    s.awaited.erase(id);
    const uint32_t margin = border || shadow ? 2u * kRegionBorderMargin : 0u;
    const uint32_t baseWidth = w + margin, baseHeight = h + margin, factor = width / baseWidth;
    if (answer != dq8::gfx::kRegionReady || factor < 2u || factor > 8u || width != baseWidth * factor ||
        height != baseHeight * factor || s.pixels.size() != size_t(width) * height * 4u)
    {
        s.missing.insert(id);
        dropBefore(s, id);
        return false;
    }
    // What this draw never shows is clear in the picture too, and so is the
    // last column or row, shown again across a sprite's run past its
    // texture's edge, where the console's is clear.
    if (margin == 0u && (reply & dq8::gfx::kRegionUnmasked) == 0)
    {
        for (uint32_t y = 0; y < height; ++y)
            for (uint32_t x = 0; x < width; ++x)
                if (!isShown(region.x0 + x / factor, region.y0 + y / factor))
                    s.pixels[(size_t(y) * width + x) * 4u + 3u] = 0u;
        const auto clearLast = [&](bool column) {
            for (uint32_t i = 0; i < (column ? h : w); ++i)
                if (s.shown[(size_t(column ? i : h - 1u) * w + (column ? w - 1u : i)) * 4u + 3u] != 0u)
                    return;
            for (uint32_t y = column ? 0u : height - factor; y < height; ++y)
                for (uint32_t x = column ? width - factor : 0u; x < width; ++x)
                    s.pixels[(size_t(y) * width + x) * 4u + 3u] = 0u;
        };
        if (sampled.x1 > region.x1)
            clearLast(true);
        if (sampled.y1 > region.y1)
            clearLast(false);
    }
    out = keep(s, id, width, height, factor, reply, nextTexture);
    return true;
}

uint64_t sheetId(uint64_t clut)
{
    return dq8::gfx::regionhash::step(dq8::gfx::regionhash::step(dq8::gfx::regionhash::kSeed, clut),
                                      0x73686565u); // no region's: "shee"
}

// The sheets of the packs with few of them, one at a time from the start: the
// first menu with portraits or items does not open without them. The renderer
// keeps them (the oldest pictures, they would be the first it lets go).
constexpr uint64_t kSheetsKept = 256u << 20;
void sheetsAhead(State &s, native::Id &nextTexture)
{
    if (s.sheetsOf != s.packs)
    {
        s.sheetsOf = s.packs;
        s.sheetsLeft = rg::texturePack::sheetsToMakeAhead();
        std::reverse(s.sheetsLeft.begin(), s.sheetsLeft.end());
        s.sheetsBytes = 0;
        s.sheetsDone = false;
    }
    if (s.sheetsLeft.empty())
    {
        if (!std::exchange(s.sheetsDone, true))
        {
            // Those of the packs before with nothing in their place.
            std::vector<uint64_t> old;
            for (const auto &[id, made] : s.before)
                if (made.always)
                    old.push_back(id);
            for (const uint64_t id : old)
                dropBefore(s, id);
        }
        return;
    }
    const uint64_t clut = s.sheetsLeft.back(), id = sheetId(clut);
    uint32_t across = 0, down = 0, width = 0, height = 0;
    if (!s.made.contains(id) && rg::texturePack::sheetSize(clut, across, down))
    {
        const int reply = rg::texturePack::sheetPicture(clut, width, height, s.pixels);
        if (reply == dq8::gfx::kRegionPending)
            return;
        s.awaited.erase(id);
        if ((reply & ~dq8::gfx::kRegionNearest) == dq8::gfx::kRegionReady)
        {
            s.sheetsBytes += s.pixels.size();
            if (s.sheetsBytes > kSheetsKept)
            {
                s.sheetsLeft.clear(); // the rest, as large or larger, when they are drawn
                return;
            }
            keep(s, id, width, height, width / across, reply, nextTexture, true, true);
        }
    }
    s.sheetsLeft.pop_back();
}

// A sheet's picture, made once for whatever part of it is drawn.
bool sheetPicture(State &s, const Source &t, const Rect &sheet, native::Id &nextTexture, Made &out)
{
    s.waiting = false;
    const uint64_t clut = clutHashOf(s, t);
    const uint64_t id = sheetId(clut);
    if (const auto made = s.made.find(id); made != s.made.end())
    {
        out = made->second;
        return true;
    }
    uint32_t width = 0, height = 0;
    const int reply = rg::texturePack::sheetPicture(clut, width, height, s.pixels);
    traceWait(id, reply != dq8::gfx::kRegionPending, 0u, clut, sheet.x1, sheet.y1);
    if (reply == dq8::gfx::kRegionPending)
    {
        s.waiting = waitFor(s, id);
        return drawnBefore(s, id, out);
    }
    s.awaited.erase(id);
    if ((reply & ~dq8::gfx::kRegionNearest) != dq8::gfx::kRegionReady)
    {
        dropBefore(s, id);
        return false; // not a picture for it (its reader says so)
    }
    out = keep(s, id, width, height, width / sheet.x1, reply, nextTexture, true);
    return true;
}

void emit(native::MeshDraw &draw, const std::vector<native::Vertex> &vertices, const std::vector<Part> &parts)
{
    native::MeshDraw like = std::move(draw); // all but the storage, which is `vertices`
    like.vertices.clear();
    like.indices.clear();
    const auto start = [&](size_t count) {
        native::MeshDraw d = like;
        native::takeStorage(d.vertices, d.indices, count, count);
        return d;
    };
    const auto push = [](native::MeshDraw &d) {
        for (uint32_t k = 0; k < d.vertices.size(); ++k)
            d.indices.push_back(k);
        native::push(std::move(d));
    };
    for (size_t i = 0; i < parts.size();)
    {
        const Part &part = parts[i];
        if (part.dropped)
        {
            ++i;
            continue;
        }
        if (!part.larger)
        {
            size_t end = i, count = 0;
            for (; end < parts.size() && !parts[end].larger && !parts[end].dropped; ++end)
                count += parts[end].p.count;
            native::MeshDraw d = start(count);
            for (; i < end; ++i)
                d.vertices.insert(d.vertices.end(), vertices.begin() + parts[i].p.first,
                                  vertices.begin() + parts[i].p.first + parts[i].p.count);
            push(d);
            continue;
        }
        native::MeshDraw d = start(part.p.count);
        const uint32_t margin = part.margin ? kRegionBorderMargin : 0u;
        const float w = float(part.region.width() + 2u * margin), h = float(part.region.height() + 2u * margin);
        const native::Vertex &a = part.p.a, &b = part.p.b;
        // A version with a margin is drawn on the sprite grown by it, at the
        // sprite's own pixels a texel (borderQuad).
        const float perU = margin ? (b.position[0] - a.position[0]) / (b.uv[0] - a.uv[0]) : 0.0f;
        const float perV = margin ? (b.position[1] - a.position[1]) / (b.uv[1] - a.uv[1]) : 0.0f;
        const float midU = 0.5f * (a.uv[0] + b.uv[0]), midV = 0.5f * (a.uv[1] + b.uv[1]);
        for (size_t k = part.p.first; k < part.p.first + part.p.count; ++k)
        {
            native::Vertex v = vertices[k];
            if (margin)
            {
                const float outU = v.uv[0] < midU ? -float(margin) : float(margin);
                const float outV = v.uv[1] < midV ? -float(margin) : float(margin);
                v.position[0] += outU * perU;
                v.position[1] += outV * perV;
                v.uv[0] += outU;
                v.uv[1] += outV;
            }
            // The picture holds the image's other parts too: the sprite ends
            // where the texels the GS samples do, not in the next part.
            else if (part.sheet)
            {
                const auto within = [](float &position, float &uv, float p0, float p1, float t0, float t1, float lo,
                                       float hi) {
                    const float to = std::clamp(uv, lo, hi);
                    if (to == uv || t0 == t1)
                        return;
                    position += (to - uv) * (p1 - p0) / (t1 - t0);
                    uv = to;
                };
                within(v.position[0], v.uv[0], a.position[0], b.position[0], a.uv[0], b.uv[0],
                       float(part.sampled.x0), float(part.sampled.x1));
                within(v.position[1], v.uv[1], a.position[1], b.position[1], a.uv[1], b.uv[1],
                       float(part.sampled.y0), float(part.sampled.y1));
            }
            v.uv[0] = (v.uv[0] - float(part.region.x0) + float(margin)) / w;
            v.uv[1] = (v.uv[1] - float(part.region.y0) + float(margin)) / h;
            d.vertices.push_back(v);
        }
        native::Material &m = d.material;
        m.texture = part.made.id;
        m.palette = 0u;
        m.textureWidth = m.textureHeight = 0u; // its own size
        m.linear = !part.made.nearest;
        m.clampU = m.clampV = true;
        m.wrapU = m.wrapV = 1u;
        push(d);
        ++i;
    }
}
} // namespace

bool available()
{
    return rg::texturePack::installed();
}

void narrowed(int32_t left, int32_t right, const Narrowed &n)
{
    Columns columns;
    if (!available() || std::abs(n.width) >= std::abs(n.u1 - n.u0) ||
        !sampledAlong(left / 16.0, right / 16.0, n.u0 / 16.0, n.u1 / 16.0, columns.first, columns.end))
        return;
    std::lock_guard lock(g_narrowedMutex);
    if (g_narrowed.size() >= kMostNarrowed)
    {
        g_narrowedBefore = std::move(g_narrowed);
        g_narrowed.clear();
    }
    g_narrowed[narrowedKey(n)] = columns;
}

void tick(uint32_t scale, native::Id &nextTexture, bool boot)
{
    if (scale < 2u || !available())
        return;
    State &s = state();
    follow(s);
    sheetsAhead(s, nextTexture);
    askAhead(s, scale, boot);
}

bool draw(native::MeshDraw &draw, const Source &source, uint32_t scale, bool frame, float offsetY,
          native::Id &nextTexture)
{
    State &s = state();
    follow(s);
    const bool larger = frame && scale > 1u && source.indices && source.colors && source.entries != 0u;
    static thread_local std::vector<Part> parts;
    parts.clear();
    bool any = false;
    std::vector<native::Vertex> &v = draw.vertices;

    // SdlGpuBackend's submitOne and largerRegion: the primitive as it is, or
    // from its region's picture.
    const auto one = [&](const Primitive &p) {
        Part part;
        part.p = p;
        if (larger && texelRect(v, p, source, part.region))
        {
            bool bold = false;
            for (size_t k = p.first; k < p.first + p.count; ++k)
                bold = bold || v[k].color[3] > 128.0f;
            Rect sampled;
            if (!p.sprite || !sampledTexels(p, sampled))
                sampled = part.region;
            if (part.region.y1 == source.heldHeight + 1u && rg::scenepages::spritePalette(clutHashOf(s, source)))
            {
                // The row the game never uploads under the fan club's card.
                part.region.y1 = source.heldHeight;
                sampled.y1 = std::min(sampled.y1, part.region.y1);
            }
            const bool overBlack = s.borderBefore == 1 && part.region == s.borderGlyph;
            const Rect sheet = p.sprite ? sheetOf(s, source) : Rect{};
            const Rect &r = part.region;
            Columns columns;
            // The menus' chart goes on in the sheet's picture past what the
            // game's texture holds (ui_fit.cpp): there are no texels to name
            // the region by there.
            const bool held = r.x1 <= source.heldWidth && r.y1 <= source.heldHeight;
            if (!held && !sheet.empty())
                sampled = r; // one drawn backwards samples a texel past it
            // One drawn smaller skips texels, the last ones too: with all the
            // game's width shown and the sheet's picture going on past it,
            // stopping at the last sampled left a gap before what goes on.
            else if (r.x0 == 0u && r.x1 == source.heldWidth && r.x1 < sheet.x1 && sampled.x1 <= r.x1)
            {
                sampled.x0 = r.x0;
                sampled.x1 = r.x1;
            }
            // One repeated side by side: as above, whatever its size.
            else if (!sheet.empty() && r.x1 <= sheet.x1 && r.y1 <= sheet.y1 && rg::texturePack::repeated(clutHashOf(s, source)))
                sampled = r;
            // An icon narrowed for a wide screen has fewer pixels than texels:
            // it ends where it did before, or its right edge was missing. Not
            // one that goes on past its texture.
            else if (!sheet.empty() && p.sprite && sampled.x1 <= r.x1 && columnsOf(p, columns) &&
                     columns.first >= r.x0 && columns.end <= r.x1)
            {
                sampled.x0 = columns.first;
                sampled.x1 = columns.end;
            }
            part.sheet = !sheet.empty() && (held || (r.x1 <= sheet.x1 && r.y1 <= sheet.y1)) &&
                         sampled.x0 >= r.x0 && sampled.y0 >= r.y0 && sampled.x1 <= std::min(r.x1, sheet.x1) &&
                         sampled.y1 <= std::min(r.y1, sheet.y1) &&
                         rg::texturePack::sheetAnswers(held ? texelHash(s, source, r) : 0u, clutHashOf(s, source), r.x0,
                                                       r.y0, r.width(), r.height());
            if (part.sheet)
            {
                part.region = sheet;
                part.sampled = sampled;
                part.larger = sheetPicture(s, source, sheet, nextTexture, part.made);
                if (!held)
                    s.past.insert(clutHashOf(s, source));
            }
            else
                part.larger = picture(s, source, part.region, sampled, scale, false, false, bold, overBlack,
                                      nextTexture, part.made);
            part.dropped = !part.larger && s.waiting;
        }
        // Built while the pack was on, drawn after it was switched off or the
        // scale put back to 1x.
        if (!part.larger && !s.past.empty() && frame && source.indices && source.colors &&
            texelRect(v, p, source, part.region) &&
            (part.region.x1 > source.heldWidth || part.region.y1 > source.heldHeight) &&
            s.past.contains(clutHashOf(s, source)))
            part.dropped = any = true;
        any = any || part.larger || part.dropped;
        parts.push_back(part);
    };
    // A glyph's border or shadow version in place of a marked copy, moved
    // `right` and `down` to the glyph's place.
    const auto version = [&](const Primitive &p, bool border, float right, float down) {
        Part part;
        part.p = p;
        const bool bold = !border && p.b.color[3] > 128.0f;
        if (!larger || p.a.uv[0] == p.b.uv[0] || p.a.uv[1] == p.b.uv[1] || !texelRect(v, p, source, part.region))
            return false;
        if (!picture(s, source, part.region, s.borderShown, scale, border, !border, bold, false, nextTexture,
                     part.made))
        {
            if (!s.waiting)
                return false;
            part.dropped = any = true;
            parts.push_back(part);
            return true;
        }
        for (size_t k = p.first; k < p.first + p.count; ++k)
        {
            v[k].position[0] += right;
            v[k].position[1] += down;
        }
        part.larger = part.margin = any = true;
        parts.push_back(part);
        return true;
    };
    const auto shownOf = [&](const Primitive &p, const Rect &region) {
        if (!sampledTexels(p, s.borderShown))
            s.borderShown = region;
    };

    for (size_t k = 0; k + 3u <= v.size();)
    {
        Primitive p = primitiveAt(v, k);
        k += p.count;
        // SdlGpuBackend::submit, with its rules for the marked copies.
        const int marks = marksOf(p, offsetY);
        const bool dark = p.b.color[0] <= 32.0f && p.b.color[1] <= 32.0f && p.b.color[2] <= 32.0f;
        Rect region;
        if (marks == 2)
        {
            s.borderIndex = 0u;
            lower(v, p, marks);
            if (texelRect(v, p, source, region))
                shownOf(p, region);
            if (!version(p, false, 0.0f, 0.0f))
                one(p);
            continue;
        }
        if (marks == 0 || !dark)
        {
            s.borderBefore = s.borderIndex > 0u ? s.borderMarks : 0;
            s.borderIndex = 0u;
            one(p);
            s.borderBefore = 0;
            continue;
        }
        s.borderMarks = marks;
        lower(v, p, marks);
        const bool has = texelRect(v, p, source, region);
        if (!has || region != s.borderGlyph)
            s.borderIndex = 0u;
        if (s.borderIndex++ == 0u)
        {
            s.borderGlyph = region;
            s.borderRounded = false;
            if (has)
                shownOf(p, region);
            s.borderRounded = version(p, true, marks == 3 ? 1.0f : 0.0f, 1.0f);
            if (s.borderRounded)
                continue;
        }
        else if (s.borderRounded)
        {
            Part part;
            part.p = p;
            part.dropped = any = true;
            parts.push_back(part);
            continue;
        }
        one(p);
    }
    if (!any)
        return false;
    for (const Part &part : parts)
        s.counts.drawn += part.larger;
    const std::vector<native::Vertex> vertices = std::move(v);
    emit(draw, vertices, parts);
    return true;
}

void askAgain()
{
    g_askAgain.store(true, std::memory_order_relaxed);
}

void other()
{
    State &s = state();
    s.borderIndex = 0u;
    s.borderBefore = 0;
}

bool forget(native::Id id)
{
    State &s = state();
    for (auto *pictures : {&s.made, &s.before})
        for (auto it = pictures->begin(); it != pictures->end(); ++it)
            if (it->second.id == id)
            {
                pictures->erase(it);
                return true;
            }
    return false;
}

Counts counts()
{
    return state().counts;
}

} // namespace rg::nativeregions
