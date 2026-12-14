#include "team_command.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "gfx/backends/sdlgpu/sdlgpu_regions.h"
#include "texture_pack.h"
#include "typeface_letters.h"

namespace rg::teamCommand
{
namespace
{

struct Point
{
    float x, y;
};

// A colour at `t` along a fill (a row for Rows, a fraction for Linear and
// Radial).
struct Stop
{
    float t, r, g, b;
};

enum class Kind : uint8_t
{
    None,
    Poly,
    Ellipse,
    Rect,
    RRect
};

// A polygon (kPoints[first..first+count)), an ellipse (a, b its centre, c, d
// its radii), a rectangle (a, b to c, d) or a rounded one (e its corners'
// radius).
struct Prim
{
    Kind kind = Kind::None;
    float a = 0, b = 0, c = 0, d = 0, e = 0;
    uint16_t first = 0, count = 0;
};

// A layer's shape alone, within its other shape, or less it.
enum class Op : uint8_t
{
    None,
    And,
    Minus
};

enum class FillKind : uint8_t
{
    Flat,
    Rows,
    Linear,
    Radial
};

// Linear: from (a, b), 0, to (c, d), 1. Radial: out from (a, b), 1 at the
// ellipse of radii c, d.
struct Fill
{
    FillKind kind = FillKind::Flat;
    float a = 0, b = 0, c = 0, d = 0;
    uint16_t first = 0, count = 0;
};

// Painted over what is below by its coverage; `clip`: inside the panel's
// fill only.
struct Layer
{
    Prim shape;
    Op op;
    Prim other;
    Fill fill;
    bool clip;
};

// A panel: the hash of its texels (opaque ones' RGB, row by row) and its
// layers, the frame's first.
struct Panel
{
    uint64_t hash;
    uint16_t first, count;
};

#include "team_command.inc"

// The panel in units (as the player sees it).
constexpr float kWidth = 64.0f, kHeight = 27.0f;
// The region the game draws a panel from: the panel and a texel round it.
constexpr uint32_t kRegionWidth = 66u, kRegionHeight = 24u;
constexpr uint32_t kPanelWidth = 64u, kPanelHeight = 22u;
// The game draws a texel row at 1.25 PS2 rows, the panel's top 0.375 of
// one above the first row it shows (measured in a battle at scale 4).
constexpr float kRowStretch = 1.25f, kRowShift = 0.375f;
// The English battle picture's palette (dq8-gfx's hash).
constexpr uint64_t kPalette = 0xB1A8978B7A105276ull;
// Samples a host pixel, each way.
constexpr int kSamples = 4;

bool insidePrim(const Prim &p, float x, float y)
{
    switch (p.kind)
    {
    case Kind::Poly: {
        bool in = false;
        const Point *v = kPoints + p.first;
        for (uint16_t i = 0, j = uint16_t(p.count - 1u); i < p.count; j = i++)
        {
            if ((v[i].y > y) != (v[j].y > y) && x < (v[j].x - v[i].x) * (y - v[i].y) / (v[j].y - v[i].y) + v[i].x)
            {
                in = !in;
            }
        }
        return in;
    }
    case Kind::Ellipse: {
        const float u = (x - p.a) / p.c, w = (y - p.b) / p.d;
        return u * u + w * w <= 1.0f;
    }
    case Kind::Rect:
        return x >= p.a && x < p.c && y >= p.b && y < p.d;
    case Kind::RRect: {
        if (x < p.a || x > p.c || y < p.b || y > p.d)
        {
            return false;
        }
        const float cx = std::clamp(x, p.a + p.e, p.c - p.e), cy = std::clamp(y, p.b + p.e, p.d - p.e);
        return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= p.e * p.e;
    }
    case Kind::None:
        break;
    }
    return false;
}

bool insideLayer(const Layer &l, float x, float y)
{
    if (!insidePrim(l.shape, x, y))
    {
        return false;
    }
    if (l.op == Op::And)
    {
        return insidePrim(l.other, x, y);
    }
    if (l.op == Op::Minus)
    {
        return !insidePrim(l.other, x, y);
    }
    return true;
}

// The colour at `t` between a fill's stops (the ends held past them).
std::array<float, 3> along(const Fill &f, float t)
{
    const Stop *s = kStops + f.first;
    if (f.count == 1u || t <= s[0].t)
    {
        return {s[0].r, s[0].g, s[0].b};
    }
    for (uint16_t i = 1; i < f.count; ++i)
    {
        if (t <= s[i].t)
        {
            const float k = (t - s[i - 1].t) / std::max(s[i].t - s[i - 1].t, 1e-6f);
            return {s[i - 1].r + (s[i].r - s[i - 1].r) * k, s[i - 1].g + (s[i].g - s[i - 1].g) * k,
                    s[i - 1].b + (s[i].b - s[i - 1].b) * k};
        }
    }
    const Stop &last = s[f.count - 1u];
    return {last.r, last.g, last.b};
}

std::array<float, 3> colourAt(const Fill &f, float x, float y)
{
    switch (f.kind)
    {
    case FillKind::Flat:
        return along(f, 0.0f);
    case FillKind::Rows:
        return along(f, y);
    case FillKind::Linear: {
        const float dx = f.c - f.a, dy = f.d - f.b;
        return along(f, ((x - f.a) * dx + (y - f.b) * dy) / std::max(dx * dx + dy * dy, 1e-6f));
    }
    case FillKind::Radial: {
        const float u = (x - f.a) / f.c, w = (y - f.b) / f.d;
        return along(f, std::sqrt(u * u + w * w));
    }
    }
    return {0.0f, 0.0f, 0.0f};
}

// A layer's box in units, to skip the samples outside it.
struct Box
{
    float x0, y0, x1, y1;
};

Box primBox(const Prim &p)
{
    switch (p.kind)
    {
    case Kind::Poly: {
        Box b{1e9f, 1e9f, -1e9f, -1e9f};
        for (uint16_t i = 0; i < p.count; ++i)
        {
            const Point &v = kPoints[p.first + i];
            b = {std::min(b.x0, v.x), std::min(b.y0, v.y), std::max(b.x1, v.x), std::max(b.y1, v.y)};
        }
        return b;
    }
    case Kind::Ellipse:
        return {p.a - p.c, p.b - p.d, p.a + p.c, p.b + p.d};
    case Kind::Rect:
    case Kind::RRect:
        return {p.a, p.b, p.c, p.d};
    case Kind::None:
        break;
    }
    return {0.0f, 0.0f, 0.0f, 0.0f};
}

// The fill's rounded rectangle, which a clipped layer stays inside (the
// generator's frame: two units in, corners of one).
constexpr Prim kFillArea{Kind::RRect, 2.0f, 2.0f, kWidth - 2.0f, kHeight - 2.0f, 1.0f, 0, 0};

// The panel `index` drawn for a region of kRegionWidth x kRegionHeight
// texels at `scale` host pixels a texel: RGBA, straight alpha in the GS's
// range (0x80 opaque).
std::vector<uint8_t> drawPanel(size_t index, uint32_t scale)
{
    const Panel &panel = kPanels[index];
    const uint32_t width = kRegionWidth * scale, height = kRegionHeight * scale;
    std::vector<uint8_t> rgba(size_t(width) * height * 4u, 0u);
    std::vector<Box> boxes;
    for (uint16_t i = 0; i < panel.count; ++i)
    {
        const Layer &l = kLayers[panel.first + i];
        Box b = primBox(l.shape);
        if (l.op == Op::And)
        {
            const Box o = primBox(l.other);
            b = {std::max(b.x0, o.x0), std::max(b.y0, o.y0), std::min(b.x1, o.x1), std::min(b.y1, o.y1)};
        }
        boxes.push_back(b);
    }
    const float step = 1.0f / float(scale * kSamples);
    for (uint32_t py = 0; py < height; ++py)
    {
        for (uint32_t px = 0; px < width; ++px)
        {
            float r = 0, g = 0, b = 0, cover = 0;
            for (int sy = 0; sy < kSamples; ++sy)
            {
                for (int sx = 0; sx < kSamples; ++sx)
                {
                    // The sample in the region's texels, then in units.
                    const float u = (float(px * kSamples + sx) + 0.5f) * step;
                    const float v = (float(py * kSamples + sy) + 0.5f) * step;
                    const float x = u - 1.0f, y = kRowStretch * (v - 1.0f) - kRowShift;
                    std::array<float, 3> c{0, 0, 0};
                    bool any = false;
                    for (uint16_t i = 0; i < panel.count; ++i)
                    {
                        const Box &bx = boxes[i];
                        if (x < bx.x0 || x > bx.x1 || y < bx.y0 || y > bx.y1)
                        {
                            continue;
                        }
                        const Layer &l = kLayers[panel.first + i];
                        if (!insideLayer(l, x, y) || (l.clip && !insidePrim(kFillArea, x, y)))
                        {
                            continue;
                        }
                        c = colourAt(l.fill, x, y);
                        any = true;
                    }
                    if (any)
                    {
                        r += c[0];
                        g += c[1];
                        b += c[2];
                        cover += 1.0f;
                    }
                }
            }
            if (cover <= 0.0f)
            {
                continue;
            }
            uint8_t *to = &rgba[(size_t(py) * width + px) * 4u];
            to[0] = uint8_t(std::lround(std::clamp(r / cover, 0.0f, 255.0f)));
            to[1] = uint8_t(std::lround(std::clamp(g / cover, 0.0f, 255.0f)));
            to[2] = uint8_t(std::lround(std::clamp(b / cover, 0.0f, 255.0f)));
            to[3] = uint8_t(std::lround(128.0f * cover / float(kSamples * kSamples)));
        }
    }
    return rgba;
}

// The panel whose texels `full` (kRegionWidth x kRegionHeight, RGBA) holds
// past its margin, or -1.
int panelOf(const uint8_t *full)
{
    uint64_t hash = 0xCBF29CE484222325ull;
    for (uint32_t y = 0; y < kPanelHeight; ++y)
    {
        for (uint32_t x = 0; x < kPanelWidth; ++x)
        {
            const uint8_t *t = full + (size_t(y + 1u) * kRegionWidth + x + 1u) * 4u;
            if (t[3] == 0u)
            {
                continue;
            }
            for (int c = 0; c < 3; ++c)
            {
                hash = (hash ^ t[c]) * 0x100000001B3ull;
            }
        }
    }
    for (size_t i = 0; i < std::size(kPanels); ++i)
    {
        if (kPanels[i].hash == hash)
        {
            return int(i);
        }
    }
    return -1;
}

// The drawings, made on a thread of their own (a panel at 8x takes a good
// part of a second): keyed by panel and scale.
std::mutex g_mutex;
std::condition_variable g_wake;
std::deque<uint32_t> g_queue;
std::unordered_set<uint32_t> g_asked;
std::unordered_map<uint32_t, std::vector<uint8_t>> g_ready;
bool g_trace = false;

uint32_t keyOf(size_t panel, uint32_t scale)
{
    return uint32_t(panel) << 8u | scale;
}

void drawer()
{
    for (;;)
    {
        uint32_t key;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait(lock, [] { return !g_queue.empty(); });
            key = g_queue.front();
            g_queue.pop_front();
        }
        std::vector<uint8_t> picture = drawPanel(key >> 8u, key & 0xFFu);
        if (g_trace)
        {
            std::fprintf(stderr, "[typeface] team command panel %u drawn at %ux\n", key >> 8u, key & 0xFFu);
        }
        std::lock_guard lock(g_mutex);
        g_ready[key] = std::move(picture);
    }
}

bool wantedPalette(uint64_t clut)
{
    return clut == kPalette;
}

int lookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    if (request.whole || request.border || request.shadow || !request.full || request.clut != kPalette ||
        request.width != kRegionWidth || request.height != kRegionHeight || request.scale < 2u ||
        request.scale > 8u || !rg::typeface::enabled())
    {
        return dq8::gfx::kRegionNone;
    }
    const int panel = panelOf(request.full);
    if (panel < 0)
    {
        if (g_trace)
        {
            std::fprintf(stderr, "[typeface] a %ux%u piece at %u,%u of the battle's picture: no team command panel\n",
                         request.width, request.height, request.x, request.y);
        }
        return dq8::gfx::kRegionNone;
    }
    const uint32_t key = keyOf(size_t(panel), request.scale);
    std::lock_guard lock(g_mutex);
    if (const auto ready = g_ready.find(key); ready != g_ready.end())
    {
        width = kRegionWidth * request.scale;
        height = kRegionHeight * request.scale;
        rgba = ready->second;
        return dq8::gfx::kRegionReady;
    }
    if (g_asked.insert(key).second)
    {
        // The other three at this scale too: the player changes the tactic
        // in a battle, and each would show as blocks until drawn.
        g_queue.push_back(key);
        for (size_t i = 0; i < std::size(kPanels); ++i)
        {
            if (const uint32_t other = keyOf(i, request.scale); g_asked.insert(other).second)
            {
                g_queue.push_back(other);
            }
        }
        g_wake.notify_one();
    }
    return dq8::gfx::kRegionPending;
}

} // namespace

void installRenderer()
{
    if (const char *trace = std::getenv("RG_TYPEFACE_TRACE"); trace && *trace && *trace != '0')
    {
        g_trace = true;
    }
    std::thread(drawer).detach();
    rg::texturePack::addFirstSource(&lookup, &wantedPalette, false, true);
}

} // namespace rg::teamCommand
