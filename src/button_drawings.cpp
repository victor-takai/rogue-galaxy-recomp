#include "button_drawings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>

#include "button_art.h"

// imgui's copy of stb_truetype, compiled here on its own (as
// src/typeface_letters.cpp does).
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../thirdparty/imgui/imstb_truetype.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// TeX Gyre Heros Bold, inside the executable (cmake/embed_file.cmake), for
// the letters.
extern const unsigned char rg_typeface_tex_gyre_heros_bold[];
// Kenney's Input Prompts, the keyboard and mouse font, the same way.
extern const unsigned char rg_typeface_kenney_input_keyboard_mouse[];

namespace rg::buttons::drawn
{
namespace
{

using art::Rgb;

struct Vec
{
    float x, y;
};

Vec operator+(Vec a, Vec b)
{
    return {a.x + b.x, a.y + b.y};
}
Vec operator-(Vec a, Vec b)
{
    return {a.x - b.x, a.y - b.y};
}
Vec operator*(Vec a, float s)
{
    return {a.x * s, a.y * s};
}
float dot(Vec a, Vec b)
{
    return a.x * b.x + a.y * b.y;
}
float cross(Vec a, Vec b)
{
    return a.x * b.y - a.y * b.x;
}
float length(Vec a)
{
    return std::sqrt(dot(a, a));
}

float smoothstep(float from, float to, float v)
{
    const float t = std::clamp((v - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// The console's colours (gaiji2.img): the buttons' dark outline and body,
// the symbols' dark edge and colours, the plates' face.
constexpr Rgb kOutline{10, 10, 10};
constexpr Rgb kBody{73, 73, 73};
constexpr Rgb kSymbolEdge{46, 46, 47};
constexpr Rgb kCircleRed{215, 78, 80};
constexpr Rgb kTriangleGreen{60, 155, 103};
constexpr Rgb kSquarePink{205, 121, 194};
constexpr Rgb kCrossBlue{118, 150, 220};
constexpr Rgb kPlateFace{90, 90, 90};
// The round button's rim's light: from above, a little from the left.
const Vec kLight{-0.45f, -0.893f};

enum Ps
{
    kCross,
    kCircle,
    kSquare,
    kTriangle,
    kL1,
    kR1,
    kL2,
    kR2,
};

bool isFace(int ps)
{
    return ps >= kCross && ps <= kTriangle;
}

// Premultiplied RGBA, `scale` host pixels a texel; shapes are signed
// distances in texels (negative inside), covered over a host pixel's width.
struct Canvas
{
    int width, height;
    float scale;
    std::vector<float> rgba;

    Canvas(int w, int h, float s) : width(w), height(h), scale(s), rgba(size_t(w) * size_t(h) * 4u, 0.0f) {}

    // Fills `inside` (a distance, less `grow` texels) with `paint` (a
    // colour at a point), over what is there; within [lo, hi] texels only.
    template <typename Distance, typename Paint>
    void fill(Distance inside, Paint paint, float grow = 0.0f, Vec lo = {-1e9f, -1e9f}, Vec hi = {1e9f, 1e9f})
    {
        const auto clampTo = [](float v, int most) { return int(std::clamp(v, 0.0f, float(most))); };
        const int x0 = clampTo(std::floor((lo.x - grow - 1.0f) * scale), width);
        const int y0 = clampTo(std::floor((lo.y - grow - 1.0f) * scale), height);
        const int x1 = clampTo(std::ceil((hi.x + grow + 1.0f) * scale), width);
        const int y1 = clampTo(std::ceil((hi.y + grow + 1.0f) * scale), height);
        for (int y = y0; y < y1; ++y)
        {
            for (int x = x0; x < x1; ++x)
            {
                const Vec p{(float(x) + 0.5f) / scale, (float(y) + 0.5f) / scale};
                const float cover = std::clamp(0.5f - (inside(p) - grow) * scale, 0.0f, 1.0f);
                if (cover <= 0.0f)
                {
                    continue;
                }
                const Rgb c = paint(p);
                float *to = &rgba[(size_t(y) * size_t(width) + size_t(x)) * 4u];
                const float keep = 1.0f - cover;
                to[0] = float(c.r) * cover + to[0] * keep;
                to[1] = float(c.g) * cover + to[1] * keep;
                to[2] = float(c.b) * cover + to[2] * keep;
                to[3] = cover + to[3] * keep;
            }
        }
    }

    void write(std::vector<uint8_t> &out) const
    {
        out.assign(size_t(width) * size_t(height) * 4u, 0u);
        for (size_t i = 0; i < size_t(width) * size_t(height); ++i)
        {
            const float a = rgba[i * 4u + 3u];
            if (a <= 0.0f)
            {
                continue;
            }
            for (int c = 0; c < 3; ++c)
            {
                out[i * 4u + size_t(c)] = uint8_t(std::clamp(rgba[i * 4u + size_t(c)] / a + 0.5f, 0.0f, 255.0f));
            }
            out[i * 4u + 3u] = uint8_t(std::clamp(a * 255.0f + 0.5f, 0.0f, 255.0f));
        }
    }
};

auto flat(Rgb c)
{
    return [c](Vec) { return c; };
}

float disc(Vec p, Vec centre, float radius)
{
    return length(p - centre) - radius;
}

// A box `half` from its centre each way, its corners rounded by `radius`.
float box(Vec p, Vec centre, Vec half, float radius)
{
    const Vec q{std::fabs(p.x - centre.x) - half.x + radius, std::fabs(p.y - centre.y) - half.y + radius};
    const Vec out{std::max(q.x, 0.0f), std::max(q.y, 0.0f)};
    return length(out) + std::min(std::max(q.x, q.y), 0.0f) - radius;
}

// A bar from `a` to `b`, `half` wide each side, its ends cut square.
float bar(Vec p, Vec a, Vec b, float half)
{
    const Vec middle = (a + b) * 0.5f;
    const float along = length(b - a) * 0.5f;
    const Vec u = (b - a) * (1.0f / (2.0f * along));
    const Vec d = p - middle;
    const Vec local{dot(d, u), cross(u, d)};
    return box(local, {0.0f, 0.0f}, {along, half}, 0.0f);
}

// A polygon's signed distance (its points in order), by the even-odd rule.
template <size_t N>
float polygon(Vec p, const std::array<Vec, N> &v)
{
    float d = dot(p - v[0], p - v[0]);
    float sign = 1.0f;
    for (size_t i = 0, j = N - 1; i < N; j = i, ++i)
    {
        const Vec e = v[j] - v[i], w = p - v[i];
        const Vec b = w - e * std::clamp(dot(w, e) / dot(e, e), 0.0f, 1.0f);
        d = std::min(d, dot(b, b));
        const bool c1 = p.y >= v[i].y, c2 = p.y < v[j].y, c3 = e.x * w.y > e.y * w.x;
        if ((c1 && c2 && c3) || (!c1 && !c2 && !c3))
        {
            sign = -sign;
        }
    }
    return sign * std::sqrt(d);
}

// The band `width` wide just inside a shape's edge.
float inner(float distance, float width)
{
    return std::fabs(distance + width * 0.5f) - width * 0.5f;
}

// A letter's outline as straight pieces, in texels, and its extent.
struct Outline
{
    std::vector<std::array<Vec, 2>> pieces;
    Vec lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};

    float distance(Vec p) const
    {
        float best = 1e9f;
        int winding = 0;
        for (const auto &[a, b] : pieces)
        {
            const Vec e = b - a, w = p - a;
            const Vec n = w - e * std::clamp(dot(w, e) / std::max(dot(e, e), 1e-12f), 0.0f, 1.0f);
            best = std::min(best, dot(n, n));
            if (a.y <= p.y)
            {
                if (b.y > p.y && cross(e, w) > 0.0f)
                {
                    ++winding;
                }
            }
            else if (b.y <= p.y && cross(e, w) < 0.0f)
            {
                --winding;
            }
        }
        const float d = std::sqrt(best);
        return winding != 0 ? -d : d;
    }

    void move(Vec by)
    {
        for (auto &piece : pieces)
        {
            piece[0] = piece[0] + by;
            piece[1] = piece[1] + by;
        }
        lo = lo + by;
        hi = hi + by;
    }
};

const stbtt_fontinfo *font()
{
    static stbtt_fontinfo info;
    static bool ok = false;
    static std::once_flag once;
    std::call_once(once, [] {
        const int offset = stbtt_GetFontOffsetForIndex(rg_typeface_tex_gyre_heros_bold, 0);
        ok = offset >= 0 && stbtt_InitFont(&info, rg_typeface_tex_gyre_heros_bold, offset) != 0;
    });
    return ok ? &info : nullptr;
}

// The font's capital height in its units ('H').
float capHeight(const stbtt_fontinfo &info)
{
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1);
    return float(std::max(1, y1 - y0));
}

// `c` as capitals `cap` texels high, slanted by `slant` (texels right a
// texel up), its ink's top-left at the origin.
Outline letter(const stbtt_fontinfo &info, int c, float cap, float slant)
{
    Outline out;
    stbtt_vertex *v = nullptr;
    const int count = stbtt_GetCodepointShape(&info, c, &v);
    const float k = cap / capHeight(info);
    const auto at = [&](float x, float y) { return Vec{x * k + slant * y * k, -y * k}; };
    Vec pen{0.0f, 0.0f};
    for (int i = 0; i < count; ++i)
    {
        const Vec to = at(v[i].x, v[i].y);
        switch (v[i].type)
        {
        case STBTT_vmove:
            break;
        case STBTT_vline:
            out.pieces.push_back({pen, to});
            break;
        case STBTT_vcurve:
        {
            const Vec c1 = at(v[i].cx, v[i].cy);
            Vec last = pen;
            for (int s = 1; s <= 10; ++s)
            {
                const float t = float(s) / 10.0f, u = 1.0f - t;
                const Vec q = pen * (u * u) + c1 * (2.0f * u * t) + to * (t * t);
                out.pieces.push_back({last, q});
                last = q;
            }
            break;
        }
        case STBTT_vcubic:
        {
            const Vec c1 = at(v[i].cx, v[i].cy), c2 = at(v[i].cx1, v[i].cy1);
            Vec last = pen;
            for (int s = 1; s <= 14; ++s)
            {
                const float t = float(s) / 14.0f, u = 1.0f - t;
                const Vec q = pen * (u * u * u) + c1 * (3.0f * u * u * t) + c2 * (3.0f * u * t * t) + to * (t * t * t);
                out.pieces.push_back({last, q});
                last = q;
            }
            break;
        }
        default:
            break;
        }
        pen = to;
    }
    stbtt_FreeShape(&info, v);
    for (const auto &piece : out.pieces)
    {
        for (const Vec &p : piece)
        {
            out.lo = {std::min(out.lo.x, p.x), std::min(out.lo.y, p.y)};
            out.hi = {std::max(out.hi.x, p.x), std::max(out.hi.y, p.y)};
        }
    }
    out.move(Vec{0.0f, 0.0f} - out.lo);
    return out;
}

// Letters drawn in `colour` in a dark `edge` texels wide; `weight` over 1
// makes their strokes fuller.
void letters(Canvas &canvas, const std::vector<Outline> &outlines, Rgb colour, Rgb edgeColour, const Look &look)
{
    const float fuller = (look.weight - 1.0f) * 0.6f;
    for (const Outline &o : outlines)
    {
        if (look.edge > 0.0f)
        {
            canvas.fill([&](Vec p) { return o.distance(p); }, flat(edgeColour), fuller + look.edge, o.lo, o.hi);
        }
    }
    for (const Outline &o : outlines)
    {
        canvas.fill([&](Vec p) { return o.distance(p); }, flat(colour), fuller, o.lo, o.hi);
    }
}

// The rim's grey on the round button by how it faces the light (the dot of
// its outward direction and kLight), read from the console's cells: 139 at
// the top left, 125 at the top, about 105 at the left, 46 at the right, 35
// at the bottom, 27 at the bottom right.
float rimGrey(float t)
{
    static constexpr std::array<std::array<float, 2>, 8> kSteps{{{-0.95f, 27.0f}, {-0.89f, 35.0f}, {-0.45f, 46.0f},
                                                                 {-0.31f, 62.0f}, {0.31f, 100.0f},  {0.45f, 105.0f},
                                                                 {0.89f, 125.0f}, {0.95f, 139.0f}}};
    if (t <= kSteps.front()[0])
    {
        return kSteps.front()[1];
    }
    for (size_t i = 1; i < kSteps.size(); ++i)
    {
        if (t <= kSteps[i][0])
        {
            const float f = (t - kSteps[i - 1][0]) / (kSteps[i][0] - kSteps[i - 1][0]);
            return kSteps[i - 1][1] + (kSteps[i][1] - kSteps[i - 1][1]) * f;
        }
    }
    return kSteps.back()[1];
}

constexpr float kFaceRadius = 10.0f;

// The round button: a dark outline, the body, and the console's rim, a
// texel wide just inside the outline, lit from the top left.
void faceButton(Canvas &canvas, const Look &look)
{
    const Vec centre{11.0f, 11.0f};
    canvas.fill([&](Vec p) { return disc(p, centre, kFaceRadius); }, flat(kOutline));
    canvas.fill([&](Vec p) { return disc(p, centre, kFaceRadius - 1.0f); },
                [&](Vec p) {
                    if (!look.bevel)
                    {
                        return kBody;
                    }
                    const Vec d = p - centre;
                    const float r = length(d);
                    const float rim = smoothstep(kFaceRadius - 2.25f, kFaceRadius - 1.75f, r);
                    const float t = r > 0.0f ? dot(d * (1.0f / r), kLight) : 0.0f;
                    const float grey = float(kBody.r) + (rimGrey(t) - float(kBody.r)) * rim;
                    const int g = int(grey + 0.5f);
                    return Rgb{g, g, g};
                });
}

// A PlayStation symbol's shape, as the console draws it (its sizes measured
// from gaiji2.img's cells); `weight` scales its strokes.
float symbol(int ps, Vec p, float weight)
{
    const Vec centre{11.0f, 11.0f};
    switch (ps)
    {
    case kCircle:
        return std::fabs(length(p - centre) - 6.0f) - 1.15f * weight;
    case kTriangle:
    {
        const std::array<Vec, 3> outer{Vec{11.0f, 3.9f}, Vec{17.2f, 15.0f}, Vec{4.8f, 15.0f}};
        return inner(polygon(p, outer), 1.95f * weight);
    }
    case kSquare:
        return inner(box(p, centre, {6.0f, 6.0f}, 0.0f), 2.0f * weight);
    default:
    {
        // Two diagonals about a texel and a half across each way, cut by
        // the square the console keeps them in (rows and columns 6 to 15).
        const float half = 1.05f * weight;
        const float bars = std::min(bar(p, {2.0f, 2.0f}, {20.0f, 20.0f}, half), bar(p, {20.0f, 2.0f}, {2.0f, 20.0f}, half));
        return std::max(bars, box(p, centre, {5.0f, 5.0f}, 0.0f));
    }
    }
}

Rgb symbolColour(int ps)
{
    switch (ps)
    {
    case kCircle:
        return kCircleRed;
    case kTriangle:
        return kTriangleGreen;
    case kSquare:
        return kSquarePink;
    default:
        return kCrossBlue;
    }
}

constexpr float kPlateCorner = 3.6f;

// The plate, as the console draws it: a dark outline with small corners,
// and inside it two flat bands a texel wide each round the face, light at
// the top and the left, dark at the right and the bottom, mitred at the
// corners (the console's greys).
void plate(Canvas &canvas, const Look &look)
{
    const Vec centre{16.0f, 10.0f};
    canvas.fill([&](Vec p) { return box(p, centre, {15.0f, 9.0f}, kPlateCorner); }, flat(kOutline));
    if (!look.bevel)
    {
        canvas.fill([&](Vec p) { return box(p, centre, {14.0f, 8.0f}, 1.5f); }, flat(kPlateFace));
        return;
    }
    // Top, left, right, bottom.
    static constexpr int kOuter[4] = {155, 116, 24, 24};
    static constexpr int kInner[4] = {129, 110, 65, 51};
    const auto side = [](Vec p) {
        const float d[4] = {p.y - 2.0f, p.x - 2.0f, 30.0f - p.x, 18.0f - p.y};
        int best = 0;
        for (int i = 1; i < 4; ++i)
        {
            if (d[i] < d[best])
            {
                best = i;
            }
        }
        return best;
    };
    canvas.fill([&](Vec p) { return box(p, centre, {14.0f, 8.0f}, 1.5f); }, [&](Vec p) {
        const int g = kOuter[side(p)];
        return Rgb{g, g, g};
    });
    canvas.fill([&](Vec p) { return box(p, centre, {13.0f, 7.0f}, 0.5f); }, [&](Vec p) {
        const int g = kInner[side(p)];
        return Rgb{g, g, g};
    });
    canvas.fill([&](Vec p) { return box(p, centre, {12.0f, 6.0f}, 0.0f); }, flat(kPlateFace));
}

// The slant of the console's L1, R1, L2 and R2 (texels right a texel up).
constexpr float kPlateSlant = 0.15f;

// Two letters on a plate, their inks centred on `first` and `second` (x),
// `cap` texels high about y 10.
void plateLetters(Canvas &canvas, const stbtt_fontinfo &info, char a, char b, float first, float second, float cap,
                  float slant, Rgb colour, Rgb edge, const Look &look)
{
    std::vector<Outline> outlines{letter(info, a, cap, slant), letter(info, b, cap, slant)};
    const float centres[2] = {first, second};
    for (size_t i = 0; i < 2; ++i)
    {
        Outline &o = outlines[i];
        o.move({centres[i] - (o.hi.x - o.lo.x) * 0.5f, 10.0f - (o.hi.y - o.lo.y) * 0.5f});
    }
    letters(canvas, outlines, colour, edge, look);
}

// Kenney's Input Prompts, the keyboard and mouse font (CC0;
// thirdparty/fonts/kenney-input), inside the executable: a glyph a key, the
// key's body with its letters cut out of it, 1024 units across.
const stbtt_fontinfo *keyFont()
{
    static stbtt_fontinfo info;
    static bool ok = false;
    static std::once_flag once;
    std::call_once(once, [] {
        const int offset = stbtt_GetFontOffsetForIndex(rg_typeface_kenney_input_keyboard_mouse, 0);
        ok = offset >= 0 && stbtt_InitFont(&info, rg_typeface_kenney_input_keyboard_mouse, offset) != 0;
    });
    return ok ? &info : nullptr;
}

// A key's glyph in the cell: each of its contours (in texels, y down), in
// the font's units, and all of them as one shape.
struct KeyGlyph
{
    struct Contour
    {
        Outline outline;
        // In the font's units: its extent and the area it encloses.
        Vec lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
        float area = 0.0f;
    };
    std::vector<Contour> contours;
    Outline whole;
    // The contour that encloses the most: a key's body.
    const Contour *largest = nullptr;
};

// The glyph of `codepoint`, `scale` texels a font unit, its ink centred on
// `centre`. Empty if the font has no such glyph.
KeyGlyph keyGlyph(const stbtt_fontinfo &info, int codepoint, float scale, Vec centre)
{
    KeyGlyph out;
    if (stbtt_FindGlyphIndex(&info, codepoint) == 0)
    {
        return out;
    }
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (stbtt_GetCodepointBox(&info, codepoint, &x0, &y0, &x1, &y1) == 0)
    {
        return out;
    }
    const Vec middle{float(x0 + x1) * 0.5f, float(y0 + y1) * 0.5f};
    const auto at = [&](float x, float y) {
        return Vec{centre.x + (x - middle.x) * scale, centre.y - (y - middle.y) * scale};
    };
    stbtt_vertex *v = nullptr;
    const int count = stbtt_GetCodepointShape(&info, codepoint, &v);
    Vec pen{0.0f, 0.0f}, penUnits{0.0f, 0.0f};
    const auto piece = [&](Vec from, Vec to, Vec fromUnits, Vec toUnits) {
        KeyGlyph::Contour &c = out.contours.back();
        c.outline.pieces.push_back({from, to});
        c.area += cross(fromUnits, toUnits) * 0.5f;
        c.lo = {std::min(c.lo.x, toUnits.x), std::min(c.lo.y, toUnits.y)};
        c.hi = {std::max(c.hi.x, toUnits.x), std::max(c.hi.y, toUnits.y)};
    };
    for (int i = 0; i < count; ++i)
    {
        const Vec toUnits{float(v[i].x), float(v[i].y)};
        const Vec to = at(toUnits.x, toUnits.y);
        if (v[i].type == STBTT_vmove)
        {
            out.contours.emplace_back();
        }
        else if (out.contours.empty())
        {
            continue;
        }
        else if (v[i].type == STBTT_vline)
        {
            piece(pen, to, penUnits, toUnits);
        }
        else if (v[i].type == STBTT_vcurve)
        {
            const Vec cUnits{float(v[i].cx), float(v[i].cy)};
            Vec last = pen, lastUnits = penUnits;
            for (int step = 1; step <= 10; ++step)
            {
                const float t = float(step) / 10.0f, u = 1.0f - t;
                const Vec qUnits = penUnits * (u * u) + cUnits * (2.0f * u * t) + toUnits * (t * t);
                const Vec q = at(qUnits.x, qUnits.y);
                piece(last, q, lastUnits, qUnits);
                last = q;
                lastUnits = qUnits;
            }
        }
        pen = to;
        penUnits = toUnits;
    }
    stbtt_FreeShape(&info, v);
    for (KeyGlyph::Contour &c : out.contours)
    {
        for (const auto &p : c.outline.pieces)
        {
            for (const Vec &q : p)
            {
                c.outline.lo = {std::min(c.outline.lo.x, q.x), std::min(c.outline.lo.y, q.y)};
                c.outline.hi = {std::max(c.outline.hi.x, q.x), std::max(c.outline.hi.y, q.y)};
            }
            out.whole.pieces.push_back(p);
        }
        out.whole.lo = {std::min(out.whole.lo.x, c.outline.lo.x), std::min(out.whole.lo.y, c.outline.lo.y)};
        out.whole.hi = {std::max(out.whole.hi.x, c.outline.hi.x), std::max(out.whole.hi.y, c.outline.hi.y)};
    }
    for (const KeyGlyph::Contour &c : out.contours)
    {
        if (out.largest == nullptr || std::fabs(c.area) > std::fabs(out.largest->area))
        {
            out.largest = &c;
        }
    }
    return out;
}

// The keys' dark outline, in texels, and a key's side over a plate's
// height.
constexpr float kKeyEdge = 0.6f;
constexpr float kKeySide = 0.84f;
// A square key's side in the font's units.
constexpr float kKeyUnits = 984.0f;
// The clear texels at each side of a key in a cell of its own width: a
// square key's in a round button's cell (22 less 16.8 and its edges, by 2).
constexpr float kKeyRoom = 2.0f;

// The glyph of a key's name, as src/graphics.cpp labels keys (0 if none).
int keyCodepoint(const KeyLabel &label)
{
    switch (label.icon)
    {
    case KeyIcon::MouseLeft:
        return 0xE0EB;
    case KeyIcon::MouseRight:
        return 0xE0EF;
    case KeyIcon::MouseMiddle:
        return 0xE0F1;
    case KeyIcon::Space:
        return 0xE0CB;
    case KeyIcon::Up:
        return 0xE023;
    case KeyIcon::Down:
        return 0xE01D;
    case KeyIcon::Left:
        return 0xE01F;
    case KeyIcon::Right:
        return 0xE021;
    case KeyIcon::None:
        break;
    }
    struct Named
    {
        const char *text;
        int codepoint;
    };
    static constexpr Named kNamed[] = {
        {"A", 0xE015},   {"B", 0xE036},   {"C", 0xE046},   {"D", 0xE056},   {"E", 0xE05A},   {"F", 0xE066},
        {"G", 0xE082},   {"H", 0xE084},   {"I", 0xE088},   {"J", 0xE08C},   {"K", 0xE08E},   {"L", 0xE090},
        {"M", 0xE092},   {"N", 0xE096},   {"O", 0xE09E},   {"P", 0xE0A3},   {"Q", 0xE0B3},   {"R", 0xE0B9},
        {"S", 0xE0BD},   {"T", 0xE0CF},   {"U", 0xE0D9},   {"V", 0xE0DD},   {"W", 0xE0DF},   {"X", 0xE0E3},
        {"Y", 0xE0E5},   {"Z", 0xE0E7},   {"0", 0xE001},   {"1", 0xE003},   {"2", 0xE005},   {"3", 0xE007},
        {"4", 0xE009},   {"5", 0xE00B},   {"6", 0xE00D},   {"7", 0xE00F},   {"8", 0xE011},   {"9", 0xE013},
        {"TAB", 0xE0D1}, {"ESC", 0xE062}, {"ENT", 0xE05E}, {"BSP", 0xE038}, {"SHF", 0xE0C3}, {"CTL", 0xE054},
        {"ALT", 0xE017}, {"CAP", 0xE048}, {"F1", 0xE067},  {"F2", 0xE06F},  {"F3", 0xE071},  {"F4", 0xE073},
        {"F5", 0xE075},  {"F6", 0xE077},  {"F7", 0xE079},  {"F8", 0xE07B},  {"F9", 0xE07D},  {"F10", 0xE068},
        {"F11", 0xE06A}, {"F12", 0xE06C},
    };
    for (const Named &named : kNamed)
    {
        if (std::strncmp(label.text, named.text, sizeof(label.text)) == 0)
        {
            return named.codepoint;
        }
    }
    return 0;
}

// A mouse from the font: its body, two buttons and wheel are four pieces
// with gaps between them. The gaps are closed for the silhouette (a band
// across under the buttons, one down between them, one round the wheel) and
// left white as the
// mouse's lines; the pressed button, or the wheel, is red.
void mouse(Canvas &canvas, const KeyGlyph &glyph, KeyIcon icon, float scale, Vec centre)
{
    // The glyph's box in the font's units is 20..717 by 0..901.
    const auto units = [&](float x, float y) {
        return Vec{centre.x + (x - 368.5f) * scale, centre.y - (y - 450.5f) * scale};
    };
    const Vec acrossLo = units(20.0f, 620.0f), acrossHi = units(717.0f, 510.0f);
    const Vec downLo = units(310.0f, 901.0f), downHi = units(428.0f, 510.0f);
    const Vec wheelLo = units(250.0f, 835.0f), wheelHi = units(487.0f, 435.0f);
    const auto band = [](Vec p, Vec lo, Vec hi) {
        return box(p, (lo + hi) * 0.5f, (hi - lo) * 0.5f, 0.0f);
    };
    const auto silhouette = [&](Vec p) {
        return std::min({glyph.whole.distance(p), band(p, acrossLo, acrossHi), band(p, downLo, downHi),
                         box(p, (wheelLo + wheelHi) * 0.5f, (wheelHi - wheelLo) * 0.5f, 110.0f * scale)});
    };
    const Vec lo = glyph.whole.lo, hi = glyph.whole.hi;
    canvas.fill(silhouette, flat(kOutline), kKeyEdge, lo, hi);
    canvas.fill(silhouette, flat(art::kPlateWhite), 0.0f, lo, hi);
    for (const KeyGlyph::Contour &c : glyph.contours)
    {
        const bool top = c.lo.y >= 560.0f;
        const bool wheel = c.lo.x >= 290.0f && c.hi.x <= 450.0f;
        const bool left = top && !wheel && c.hi.x <= 340.0f, right = top && !wheel && c.lo.x >= 400.0f;
        const bool pressed = (icon == KeyIcon::MouseLeft && left) || (icon == KeyIcon::MouseRight && right) ||
                             (icon == KeyIcon::MouseMiddle && wheel);
        canvas.fill([&](Vec p) { return c.outline.distance(p); }, flat(pressed ? kCircleRed : kPlateFace), 0.0f,
                    c.outline.lo, c.outline.hi);
    }
}

// A key's letters (up to three), `cap` texels high, at most `room` wide,
// centred on `at`, in `colour`.
void keyLetters(Canvas &canvas, const stbtt_fontinfo &info, const char *text, float cap, float room, Vec at,
                Rgb colour)
{
    std::vector<Outline> outlines;
    float width = 0.0f;
    const float gap = cap * 0.16f;
    for (size_t i = 0; i < 3u && text[i] != 0; ++i)
    {
        outlines.push_back(letter(info, text[i], cap, 0.0f));
        width += (outlines.back().hi.x - outlines.back().lo.x) + (i > 0u ? gap : 0.0f);
    }
    if (outlines.empty())
    {
        outlines.push_back(letter(info, '?', cap, 0.0f));
        width = outlines.back().hi.x - outlines.back().lo.x;
    }
    // Too wide: all of it narrower, about its centre.
    const float squeeze = width > room ? room / width : 1.0f;
    float x = at.x - width * squeeze * 0.5f;
    for (Outline &o : outlines)
    {
        for (auto &piece : o.pieces)
        {
            piece[0].x *= squeeze;
            piece[1].x *= squeeze;
        }
        o.hi.x *= squeeze;
        o.move({x, at.y - (o.hi.y - o.lo.y) * 0.5f});
        x = o.hi.x + gap * squeeze;
    }
    for (const Outline &o : outlines)
    {
        canvas.fill([&](Vec p) { return o.distance(p); }, flat(colour), 0.0f, o.lo, o.hi);
    }
}

// A keyboard's key or a mouse button in the cell: Kenney's shapes in the
// colours of the game's plates, a grey body in a dark outline, its letters
// white. A key the font has no glyph for is its blank key with the name in
// the buttons' own letters. False if the keys' font cannot be read.
bool key(Canvas &canvas, const stbtt_fontinfo &info, const Icon &icon, int width, int height, bool toRight = false)
{
    const stbtt_fontinfo *keys = keyFont();
    if (keys == nullptr)
    {
        return false;
    }
    const KeyLabel &label = icon.label;
    Vec centre{float(width) * 0.5f, float(height) * 0.5f};
    // The same size in a plate's cell and in a round button's.
    float side = float(art::kPlateHeight) * kKeySide;
    float scale = side / kKeyUnits;
    const int codepoint = keyCodepoint(label);
    const bool isMouse = label.icon == KeyIcon::MouseLeft || label.icon == KeyIcon::MouseRight ||
                         label.icon == KeyIcon::MouseMiddle;
    // No glyph: the Q's key, its body alone.
    KeyGlyph glyph = keyGlyph(*keys, codepoint != 0 ? codepoint : 0xE0B3, scale, centre);
    if (glyph.largest == nullptr)
    {
        return false;
    }
    // A box smaller than the key with its edge (a word's, where a key takes
    // its place): the key made to fit.
    {
        const Outline &whole = glyph.whole;
        const float fit = std::min((float(width) - 2.0f * kKeyEdge) / std::max(whole.hi.x - whole.lo.x, 1e-3f),
                                   (float(height) - 2.0f * kKeyEdge) / std::max(whole.hi.y - whole.lo.y, 1e-3f));
        if (fit < 1.0f)
        {
            side *= fit;
            scale *= fit;
            glyph = keyGlyph(*keys, codepoint != 0 ? codepoint : 0xE0B3, scale, centre);
            if (glyph.largest == nullptr)
            {
                return false;
            }
        }
    }
    if (toRight)
    {
        const float room = float(width) - 1.0f - (glyph.whole.hi.x + kKeyEdge);
        if (room > 0.0f)
        {
            centre.x += room;
            glyph = keyGlyph(*keys, codepoint != 0 ? codepoint : 0xE0B3, scale, centre);
            if (glyph.largest == nullptr)
            {
                return false;
            }
        }
    }
    if (isMouse)
    {
        mouse(canvas, glyph, label.icon, scale, centre);
        return true;
    }
    const Outline &body = glyph.largest->outline;
    const auto inBody = [&](Vec p) { return body.distance(p); };
    canvas.fill(inBody, flat(kOutline), kKeyEdge, body.lo, body.hi);
    canvas.fill(inBody, flat(kPlateFace), 0.0f, body.lo, body.hi);
    if (codepoint != 0)
    {
        // The letters: inside the body, outside the glyph's ink.
        canvas.fill([&](Vec p) { return std::max(body.distance(p), -glyph.whole.distance(p)); },
                    flat(art::kPlateWhite), 0.0f, body.lo, body.hi);
        return true;
    }
    const size_t length = std::max<size_t>(1u, strnlen(label.text, 3u));
    keyLetters(canvas, info, label.text, side * (length > 1u ? 0.3f : 0.42f), side - 4.0f, centre,
               art::kPlateWhite);
    return true;
}

} // namespace

int cellWidth(int ps)
{
    return isFace(ps) ? art::kFaceSize : art::kPlateWidth;
}

int cellHeight(int ps)
{
    return isFace(ps) ? art::kFaceSize : art::kPlateHeight;
}

namespace
{

// A button's cell (the text's: cellWidth by cellHeight texels) on a canvas.
bool paintCell(Canvas &canvas, const stbtt_fontinfo *info, const Icon &icon, const Look &look)
{
    const int ps = icon.ps;
    if (icon.glyph == Glyph::Key)
    {
        if (!key(canvas, *info, icon, cellWidth(ps), cellHeight(ps), look.keyToRight && !isFace(ps)))
        {
            return false;
        }
    }
    else if (isFace(ps))
    {
        faceButton(canvas, look);
        const Glyph g = icon.glyph;
        if (g == Glyph::A || g == Glyph::B || g == Glyph::X || g == Glyph::Y)
        {
            const char c = g == Glyph::A ? 'A' : g == Glyph::B ? 'B' : g == Glyph::X ? 'X' : 'Y';
            Outline o = letter(*info, c, 8.6f, 0.0f);
            o.move({11.0f - (o.hi.x - o.lo.x) * 0.5f, 11.0f - (o.hi.y - o.lo.y) * 0.5f});
            letters(canvas, {o}, art::faceColour(g), art::kLetterEdge, look);
        }
        else
        {
            const auto shape = [&](Vec p) { return symbol(ps, p, look.weight); };
            if (look.edge > 0.0f)
            {
                canvas.fill(shape, flat(kSymbolEdge), look.edge);
            }
            canvas.fill(shape, flat(symbolColour(ps)));
        }
    }
    else
    {
        plate(canvas, look);
        const Glyph g = icon.glyph;
        if (g == Glyph::LB || g == Glyph::RB || g == Glyph::LT || g == Glyph::RT)
        {
            const char a = g == Glyph::LB || g == Glyph::LT ? 'L' : 'R';
            const char b = g == Glyph::LB || g == Glyph::RB ? 'B' : 'T';
            plateLetters(canvas, *info, a, b, 11.2f, 20.8f, 9.6f, 0.0f, art::kPlateWhite, art::kPlateEdge, look);
        }
        else
        {
            // The game's plate of this cell, or the one a Steam Deck's
            // glyph names.
            const bool named = g == Glyph::L1 || g == Glyph::R1 || g == Glyph::L2 || g == Glyph::R2;
            const bool left = named ? g == Glyph::L1 || g == Glyph::L2 : ps == kL1 || ps == kL2;
            const bool first = named ? g == Glyph::L1 || g == Glyph::R1 : ps == kL1 || ps == kR1;
            // The buttons' typeface slanted as the console's letters are (its own
            // letters, drawn clean from its pixels, read badly: the R as an A).
            plateLetters(canvas, *info, left ? 'L' : 'R', first ? '1' : '2', 11.2f, 20.8f, 9.6f, kPlateSlant,
                         art::kPlateWhite, art::kPlateEdge, look);
        }
    }
    return true;
}

} // namespace

bool draw(const Icon &icon, uint32_t scale, std::vector<uint8_t> &rgba, const Look &look)
{
    const stbtt_fontinfo *info = font();
    if (info == nullptr || scale < 1u || scale > 8u)
    {
        return false;
    }
    if (icon.ps < 0 || icon.ps >= int(kButtons))
    {
        return false;
    }
    const int ps = icon.ps;
    Canvas canvas(cellWidth(ps) * int(scale), cellHeight(ps) * int(scale), float(scale));
    if (!paintCell(canvas, info, icon, look))
    {
        return false;
    }
    canvas.write(rgba);
    return true;
}

bool drawBurning(const Icon &icon, int side, bool sign, uint32_t scale, std::vector<uint8_t> &rgba)
{
    const stbtt_fontinfo *info = font();
    if (info == nullptr || scale < 1u || scale > 8u || side < 1 || icon.ps < 0 || icon.ps > 3)
    {
        return false;
    }
    // A face button's cell, its texels as large as the box asks.
    const int px = side * int(scale);
    Canvas canvas(px, px, float(px) / float(art::kFaceSize));
    const Look look{};
    if (!sign)
    {
        if (!paintCell(canvas, info, icon, look))
        {
            return false;
        }
    }
    else if (icon.glyph == Glyph::Key)
    {
        if (!key(canvas, *info, icon, art::kFaceSize, art::kFaceSize))
        {
            return false;
        }
    }
    else if (const Glyph g = icon.glyph; g == Glyph::A || g == Glyph::B || g == Glyph::X || g == Glyph::Y)
    {
        const char c = g == Glyph::A ? 'A' : g == Glyph::B ? 'B' : g == Glyph::X ? 'X' : 'Y';
        Outline o = letter(*info, c, 15.0f, 0.0f);
        o.move({11.0f - (o.hi.x - o.lo.x) * 0.5f, 11.0f - (o.hi.y - o.lo.y) * 0.5f});
        letters(canvas, {o}, art::faceColour(g), art::kLetterEdge, look);
    }
    else
    {
        return false;
    }
    canvas.write(rgba);
    return true;
}

bool drawLoading(const Icon &icon, uint32_t scale, std::vector<uint8_t> &rgba, const Look &look)
{
    const stbtt_fontinfo *info = font();
    if (info == nullptr || scale < 1u || scale > 8u)
    {
        return false;
    }
    const int side = kLoadingCross * int(scale);
    if (icon.glyph == Glyph::Key)
    {
        Canvas canvas(side, side, float(scale));
        if (!key(canvas, *info, icon, kLoadingCross, kLoadingCross))
        {
            return false;
        }
        canvas.write(rgba);
        return true;
    }
    std::vector<uint8_t> cell;
    if (icon.ps < 0 || icon.ps > 3 || !draw(icon, scale, cell, look))
    {
        return false;
    }
    const size_t cellSide = size_t(cellWidth(0)) * scale;
    rgba.resize(size_t(side) * size_t(side) * 4u);
    for (size_t y = 0; y < size_t(side); ++y)
    {
        std::memcpy(&rgba[y * size_t(side) * 4u], &cell[((y + scale) * cellSide + scale) * 4u], size_t(side) * 4u);
    }
    return true;
}

int keyCellWidth(const Icon &icon)
{
    const stbtt_fontinfo *keys = keyFont();
    if (keys == nullptr)
    {
        return art::kPlateWidth;
    }
    const int codepoint = keyCodepoint(icon.label);
    const KeyGlyph glyph = keyGlyph(*keys, codepoint != 0 ? codepoint : 0xE0B3,
                                    float(art::kPlateHeight) * kKeySide / kKeyUnits, Vec{0.0f, 0.0f});
    if (glyph.largest == nullptr)
    {
        return art::kPlateWidth;
    }
    const float width = glyph.whole.hi.x - glyph.whole.lo.x + 2.0f * (kKeyEdge + kKeyRoom);
    return std::clamp(int(std::lround(width)), 1, art::kPlateWidth);
}

bool drawKeyIn(const Icon &icon, int width, int height, uint32_t scale, std::vector<uint8_t> &rgba)
{
    const stbtt_fontinfo *info = font();
    if (info == nullptr || scale < 1u || scale > 8u || width < 1 || height < 1)
    {
        return false;
    }
    Canvas canvas(width * int(scale), height * int(scale), float(scale));
    if (!key(canvas, *info, icon, width, height))
    {
        return false;
    }
    canvas.write(rgba);
    return true;
}

namespace
{

#include "button_stick.inc"
static_assert(kStickWidth == kStickFitWidth && kStickHeight == kStickFitHeight);

float stickEllipse(float x, float y, const float (&e)[4], float drop)
{
    return std::hypot((x - e[0]) / e[2], (y - e[1] - drop) / e[3]);
}

// The base's outline: an ellipse squarer above its centre than below.
float stickBase(float x, float y, const float (&b)[7])
{
    const bool up = y < b[1];
    const float ry = up ? b[3] : b[5], p = up ? b[4] : b[6];
    return std::pow(std::pow(std::abs((x - b[0]) / b[2]), p) + std::pow(std::abs((y - b[1]) / ry), p), 1.0f / p);
}

// 1, y, y2, y3, x, xy... : fit_stick.py's poly().
float stickPoly(const float *tone, float x, float y, int degree)
{
    float sum = 0.0f, xi = 1.0f;
    for (int i = 0; i <= degree; ++i, xi *= x)
    {
        float yj = 1.0f;
        for (int j = 0; j <= degree - i; ++j, yj *= y)
        {
            sum += *tone++ * xi * yj;
        }
    }
    return sum;
}

} // namespace

bool drawStick(bool pressed, uint32_t scale, std::vector<uint8_t> &rgba)
{
    if (scale < 1u || scale > 8u)
    {
        return false;
    }
    const float drop = pressed ? kStickDrop : 0.0f;
    const float (&base)[7] = kStickBase[pressed ? 1 : 0];
    const auto inCap = [&](float x, float y) { return stickEllipse(x, y, kStickCap, drop) < 1.0f; };
    const auto inBase = [&](float x, float y) { return stickBase(x, y, base) < 1.0f; };
    // The dark edge: within kStickEdge of the shape's outside, looking down
    // and sideways only (the console's has none above), or all round.
    float turnX[kStickTurns], turnY[kStickTurns];
    for (int k = 0; k < kStickTurns; ++k)
    {
        const float a = 6.2831853f * float(k) / float(kStickTurns);
        turnX[k] = std::cos(a) * kStickEdge;
        turnY[k] = std::sin(a) * kStickEdge;
    }
    const auto atEdge = [&](const auto &inside, float x, float y, bool allRound) {
        for (int k = 0; k < kStickTurns; ++k)
        {
            if ((allRound || turnY[k] >= kStickBelow * kStickEdge) && !inside(x + turnX[k], y + turnY[k]))
            {
                return true;
            }
        }
        return false;
    };
    const float capInner = std::min(kStickCap[2], kStickCap[3]);
    const float baseInner = std::min({base[2], base[3], base[5]});
    const int n = int(scale) * kStickSamples;
    const int width = kStickWidth * int(scale), height = kStickHeight * int(scale);
    rgba.assign(size_t(width) * size_t(height) * 4u, 0u);
    for (int py = 0; py < height; ++py)
    {
        for (int px = 0; px < width; ++px)
        {
            float total = 0.0f;
            int count = 0;
            for (int sy = 0; sy < kStickSamples; ++sy)
            {
                for (int sx = 0; sx < kStickSamples; ++sx)
                {
                    const float x = (float(px * kStickSamples + sx) + 0.5f) / float(n);
                    const float y = (float(py * kStickSamples + sy) + 0.5f) / float(n);
                    const float capRadius = stickEllipse(x, y, kStickCap, drop);
                    const bool cap = capRadius < 1.0f;
                    const float baseRadius = cap ? 0.0f : stickBase(x, y, base);
                    if (!cap && baseRadius >= 1.0f)
                    {
                        continue;
                    }
                    ++count;
                    float tone;
                    // A sample this far inside its (convex) shape is farther
                    // than the edge's width from its outside: not looked at.
                    const bool near = cap ? (1.0f - capRadius) * capInner <= kStickEdge
                                          : (1.0f - baseRadius) * baseInner <= kStickEdge;
                    if (near && (cap ? atEdge(inCap, x, y, false) : atEdge(inBase, x, y, pressed)))
                    {
                        tone = kStickOutline;
                    }
                    else if (cap)
                    {
                        const float rim = stickEllipse(x, y, kStickFace, drop);
                        if (rim < 1.0f)
                        {
                            tone = stickPoly(kStickFaceTone, (x - kStickFace[0]) / kStickFace[2],
                                             (y - kStickFace[1] - drop) / kStickFace[3], 3);
                        }
                        else
                        {
                            // The cap's side: across it (0 at the top's rim, 1
                            // at the cap's) and round it.
                            const float u = std::max(1.0f - stickEllipse(x, y, kStickCap, drop), 0.0f);
                            const float v = rim - 1.0f;
                            const float t = v / std::max(v + u, 1e-6f);
                            const float a = std::atan2((y - kStickCap[1] - drop) / kStickCap[3],
                                                       (x - kStickCap[0]) / kStickCap[2]);
                            const float turn[7] = {1.0f,
                                                   std::cos(a),
                                                   std::sin(a),
                                                   std::cos(2.0f * a),
                                                   std::sin(2.0f * a),
                                                   std::cos(3.0f * a),
                                                   std::sin(3.0f * a)};
                            tone = 0.0f;
                            float power = 1.0f;
                            for (int r = 0; r < 3; ++r, power *= t)
                            {
                                for (int q = 0; q < 7; ++q)
                                {
                                    tone += kStickSideTone[r * 7 + q] * power * turn[q];
                                }
                            }
                        }
                        tone = std::clamp(tone, kStickDarkest, kStickLightest);
                    }
                    else
                    {
                        const float bx = (x - base[0]) / base[2], by = (y - base[1]) / kStickBaseDown;
                        tone = stickEllipse(x, y, kStickShadow, drop) < 1.0f
                                   ? stickPoly(kStickShadowTone[pressed ? 1 : 0], bx, by, 1)
                                   : stickPoly(kStickBaseTone[pressed ? 1 : 0], bx, by, 3);
                        tone = std::clamp(tone, kStickDarkest, kStickLightest);
                    }
                    total += tone;
                }
            }
            if (count == 0)
            {
                continue;
            }
            uint8_t *to = &rgba[(size_t(py) * size_t(width) + size_t(px)) * 4u];
            const uint8_t grey = uint8_t(std::lround(total / float(count)));
            to[0] = to[1] = to[2] = grey;
            to[3] = uint8_t(count * 255 / (kStickSamples * kStickSamples));
        }
    }
    return true;
}

} // namespace rg::buttons::drawn
