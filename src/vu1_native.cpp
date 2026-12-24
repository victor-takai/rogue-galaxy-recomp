#include "vu1_native.h"

#include <atomic>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <xmmintrin.h>
#endif
// The strips' decoding four lanes at a time (readChunk, widenBounds,
// fillDepth); without SSE 4.1, the scalar copies they replaced do the work.
#if defined(__SSE4_1__)
#include <smmintrin.h>
#define RG_VU1_SIMD 1
#else
#define RG_VU1_SIMD 0
#endif

#include "native_renderer.h"
#include "gif_events.h"

// The strip programs, piece by piece (byte addresses):
//   the MSCAL at 0x320 only ends; each mesh chunk is UNPACKed and then run by
//   an MSCNT from 0x328, through
//   A 0x328  the chunk header at TOP (PRIM, vertex count, vertex tag, the
//            sections' offsets), the GIF header of the output (template
//            quad 0, PRIM, PRMODE from quad 87.x, the vertex tag with quad
//            86), the guard band (quad 109 = 17 with xy times 16.xy, 110 = 18);
//   B 0x960  int16 positions, normals and UVs to floats: x / 32768 times the
//            mesh scales in quads 77, 78, 79 (the skinning B then sums the
//            position over the vertex's bones);
//   F 0x39d0 nothing unless quad 88.xy is set (scrolling UVs), or a
//            sphere map from the normals, or the wave (9df36d6a): the
//            positions turned in x and y about (0, quad 84.x), by an angle
//            growing with y, or a reflection map (ad209cd3);
//   C 0x10e0 the vertex colors: the int16 color / 32768 * 256 times
//            quad 82 * quad 42 + quad 83 * 128 (82.w scaled by 81.w), or
//            that color alone, or lights on the normal;
//   E 0x2620 with quad 81.x & 2 only: clipping, before D;
//   D 0x1900 per vertex: clip = position * quads 68-71 (the matrix lands in
//            screen space), Q = 1/w, XYZ in 12.4, F the fog clamp(40.x +
//            40.w * w, 40.y, 40.z) in XYZF2's w, ST = UV * Q, the color
//            clamped to quad 39; ADC as its Cull says; then FOGCOL (quad 41
//            behind tag quad 19, its low word zeroed with quad 87.y & 0x10)
//            is kicked, then the chunk.
// The other programs (Kind) are written out below, each by itself:
// buildOutline, buildShadow, runOverlay, runBase, buildParticles,
// buildProjector.
// The arithmetic runs in the VU's rounding (toward zero), set around each
// entry point (VuRounding): the compiler must not move float work across it.
#pragma STDC FENV_ACCESS ON

namespace rg::vu1native
{
namespace
{

constexpr uint32_t kEntry = 0x320u;
constexpr uint32_t kOverlayEntry = 0x960u;
constexpr uint32_t kBaseEntry = 0x000u;

// Round toward zero while it lives, as VU1Interpreter::run sets it for the
// VU1: the products, sums and the divide then come out as the VU1's, bit for
// bit, done in its order. (Round to nearest left Z a unit off at times, which
// a pass drawn at nearly the same depth turned into missing pixels.) And
// denormals as zero, in and out (DAZ, FTZ), as the VU has them: the overlay
// sprites add a denormal to -2^24, which must stay -2^24.
class VuRounding
{
public:
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    VuRounding() : m_saved(_mm_getcsr()) { _mm_setcsr((m_saved & ~0x6000u) | 0x6000u | 0x8040u); }
    ~VuRounding() { _mm_setcsr(m_saved); }

private:
    uint32_t m_saved;
#else
    VuRounding() : m_saved(std::fegetround()) { std::fesetround(FE_TOWARDZERO); }
    ~VuRounding() { std::fesetround(m_saved); }

private:
    int m_saved;
#endif
};

struct Piece
{
    uint32_t start;
    uint32_t end;
    uint64_t hash;
};

// Slots A and F, the same in every strip program met so far.
constexpr Piece kCommon[] = {
    {0x0320u, 0x05d8u, 0x07151c2597283286ull},
};
constexpr const char *kCommonNames[] = {"A"};

// The transporter beam's strips: its own A (c8143ab4: B, F, E, C and D in
// that order, and no guard band setup for clipping), E a stub that returns
// (2aa11602: nothing is clipped), F b1d29245 (the UV is a projection of the
// position) and D 1bd1b5c0 (below).
constexpr Piece kBeamA = {0x0320u, 0x0530u, 0xc8143ab4bcadef13ull};
constexpr Piece kBeamE = {0x2620u, 0x2630u, 0x2aa116029d0c7d60ull};

// The F pieces (A calls F after B, before C): d3f6f631 scrolls the UVs by
// quad 88.xy (declined when set), 150031ee replaces them by a sphere map,
// 9df36d6a bends the positions (below, the wave), ad209cd3 replaces the UVs
// by a reflection map.
struct UvPiece
{
    Piece f;
    Uv uv;
};
constexpr UvPiece kUvs[] = {
    {{0x39d0u, 0x3a68u, 0xd3f6f6312a13ff1cull}, Uv::Plain},
    {{0x39d0u, 0x3b70u, 0x150031ee1534d185ull}, Uv::SphereMap},
    {{0x39d0u, 0x3b98u, 0x9df36d6a55fdb496ull}, Uv::Wave},
    {{0x39d0u, 0x3d10u, 0xad209cd3feea3c5dull}, Uv::Reflect},
    // UNVERIFIED: no recording holds this piece; read from the executable's code only.
    {{0x39d0u, 0x3ab0u, 0x0594a06392e0fbb3ull}, Uv::Ramp},
    // The beam's: recorded (a780f947d3b7787a, 31 vertices).
    {{0x39d0u, 0x3c08u, 0xb1d2924548c74d41ull}, Uv::Beam},
    // UNVERIFIED (nothing in the game was seen to run it): the positions pushed out along the normals.
    {{0x39d0u, 0x3c48u, 0xa04c11ce76242bb6ull}, Uv::Swell},
};

// The B pieces. A calls B at 0x960, or with quad 76.z set at 0x960 plus
// the chunk's TOP+1.w pairs: af62ff64 has the one entry; 26a933a5 has four,
// 0 one bone, 2 two bones, 4 and 6 four (skin()).
// 542b235c (the outlines' and the shadow volumes') has the same four, its
// one-bone path positions only; its four-bone path (0x9b0, the skinned
// shadow volumes' 4 and 6) skins as 26a933a5's and only scales the normals.
struct DecodePiece
{
    Piece b;
    Decode decode;
    uint8_t maxBones;
    bool raw = false;         // the positions, normals and UVs arrive as floats and are only skinned
    bool skinNormals = true;  // false: the normals are left as they are
};
constexpr DecodePiece kDecodes[] = {
    {{0x0960u, 0x0a38u, 0xaf62ff64ac67b45full}, Decode::Plain, 0},
    {{0x0960u, 0x1020u, 0x26a933a58f99a9daull}, Decode::Skinned, 4},
    {{0x0960u, 0x0f30u, 0x542b235c4775a710ull}, Decode::Skinned, 4},
    // Positions only, one entry (a shadow volume B).
    {{0x0960u, 0x09e0u, 0xa293001f25f94532ull}, Decode::Plain, 0},
    // UNVERIFIED (nothing was seen to run them): skinning of positions (and
    // for 36d686cd the normals) the EE uploaded as floats, in place; the
    // entries as 26a933a5's (1, 2, 4 bones).
    {{0x0960u, 0x0e58u, 0x8912329060d1df1eull}, Decode::Skinned, 4, true, false},
    {{0x0960u, 0x0f98u, 0x36d686cd420c9469ull}, Decode::Skinned, 4, true, true},
};

// The outline program's A (header with PRIM 1, lines; calls B, then C) and
// C (3689bac9, which also fills slot D's space).
constexpr Piece kOutlineA = {0x0320u, 0x04e8u, 0x3f6df595be6e31b7ull};
constexpr Piece kOutlineC = {0x10e0u, 0x1e70u, 0x3689bac97cae3c73ull};

// The base piece: the setup each object's draw starts with (runBase()).
constexpr Piece kBase = {0x0000u, 0x02c0u, 0x12ad73d26e1badecull};

// The overlay sprites: B 6e42dac6 entered by an MSCAL at its start.
constexpr Piece kOverlayB = {0x0960u, 0x0b38u, 0x6e42dac662887054ull};

// The particle program's A (header with PRIM 4; calls D only) and D
// (8ecadb3a).
constexpr Piece kParticleA = {0x0320u, 0x04a8u, 0x0b1031aeb003ccb0ull};
constexpr Piece kParticleD = {0x1900u, 0x2890u, 0x8ecadb3a83d5e584ull};

// The projected texture program: A 4beba151 (calls B, F, E with 81.x & 2,
// then C), F 15be21a5 (the UVs and color) and C 3b890d00 (the rest).
constexpr Piece kProjectorA = {0x0320u, 0x05c0u, 0x4beba151fbf23f60ull};
constexpr Piece kProjectorF = {0x39d0u, 0x3af8u, 0x15be21a50caaa048ull};
constexpr Piece kProjectorC = {0x10e0u, 0x1b00u, 0x3b890d00703404b6ull};

// The shadow volume program's A (header with PRIM 5, fans; calls B, then C)
// and C (dc8dbfe4).
constexpr Piece kShadowA = {0x0320u, 0x0500u, 0x821b638f42fcaa6eull};
constexpr Piece kShadowC = {0x10e0u, 0x1938u, 0xdc8dbfe4905cb635ull};

// The C pieces: both build the material color, quad 82 * 42 + 83 * 128
// (82.w scaled by 81.w), or with 87.y & 0x200 82 * 43 and no ambient;
// 70362be4 multiplies it by each vertex's int16 color / 32768 * 256 (and
// has a loop of its own with 87.y & 0x100, not read yet), 780d503e gives
// it to every vertex as it is.
struct ColorPiece
{
    Piece c;
    Color color;
};
constexpr ColorPiece kColors[] = {
    {{0x10e0u, 0x1328u, 0x70362be426b17f94ull}, Color::PerVertex},
    {{0x10e0u, 0x11b0u, 0x780d503e649c9116ull}, Color::Material},
    {{0x10e0u, 0x1240u, 0x91f542d069307d6cull}, Color::Lit},
    // 91f542d0's lighting times the vertex colors (87.y & 0x100: a loop of
    // its own, not read).
    {{0x10e0u, 0x14a0u, 0x2460e5281034f152ull}, Color::LitVertex},
    // UNVERIFIED (no recording holds it; the oracle's synthetic check agrees
    // with the interpreter): 91f542d0 and four point lights.
    {{0x10e0u, 0x1720u, 0x127ca0b4834b2363ull}, Color::LitPoint},
    // UNVERIFIED likewise: that, with each vertex's int16 color c (/ 32768 *
    // 256): max(lit * c, -(lit + c * 128)), or with 87.y & 0x100 the signs
    // swapped: max(-(lit * c), lit + c * 128).
    {{0x10e0u, 0x1848u, 0xe3bca52a27b10195ull}, Color::LitPointVertex},
};

// The D pieces. (a786efabfa469ada is also the name of its compiled routine,
// the VIF1 thread's busiest in docs/STATUS.md.)
struct Finish
{
    Piece d;
    Cull cull;
    bool depthBounds;
    bool bounds = true; // false: the depth is scaled but 98 and 99 are left alone
    bool affine = false; // ST kept as it is, Q written as 1
    bool rawColor = false; // the colors are floats read from the C section, no ST written
    bool white = false;  // the color is (128, 128, 128) and the vertex's alpha
};
constexpr Finish kFinishes[] = {
    {{0x1900u, 0x20c8u, 0xa786efabfa469adaull}, Cull::GuardBandAndBackface, false},
    {{0x1900u, 0x1c38u, 0x126a58a39a8f944aull}, Cull::GuardBand, false},
    {{0x1900u, 0x1bc0u, 0x4b7b81f2fe1beeefull}, Cull::None, false},
    // No culling; z times 87.z, at most 1.y; the bounds into 98 and 99.
    {{0x1900u, 0x1b98u, 0xb8ea8ed53805b0c4ull}, Cull::None, true},
    // The guard band (its z before the scale), and that depth and bounds.
    {{0x1900u, 0x1cb8u, 0x634107b0f8a88c88ull}, Cull::GuardBand, true},
    // The guard band and backfaces, and that depth and bounds; triangle
    // lists have a path of their own (declined).
    {{0x1900u, 0x21e0u, 0x93cfd2f5a1056991ull}, Cull::GuardBandAndBackface, true},
    // UNVERIFIED (no recording holds it; read from the code only): the guard
    // band and the scaled depth as 634107b0, without the bounds, and ST not
    // multiplied by Q (the GS sees Q = 1: the texture is not perspective-correct).
    {{0x1900u, 0x1be0u, 0x2feaa9a15b81d8baull}, Cull::GuardBand, true, false, true},
    // UNVERIFIED: a786efab's guard band and backfaces, but the colors are floats
    // read from the colors section (103.w) and no ST is written (an untextured
    // draw); strips (lists are declined as they are there).
    {{0x1900u, 0x2250u, 0x312d076bfbf37fb2ull}, Cull::GuardBandAndBackface, false, true, false, true},
    // The beam's D, recorded: that, with the color (128, 128, 128) and the
    // vertex's alpha, clamped to quad 39.
    {{0x1900u, 0x1be0u, 0x1bd1b5c0cd88b246ull}, Cull::GuardBand, true, false, true, false, true},
};

// The program of these pieces, made once and kept: its name says what each
// piece does ("strip, guard band, one color").
const Program *intern(const Program &shape)
{
    static std::mutex mutex;
    static std::deque<Program> programs;
    static std::deque<std::string> names;
    const std::lock_guard<std::mutex> lock(mutex);
    for (const Program &program : programs)
    {
        if (program.cull == shape.cull && program.color == shape.color && program.depthBounds == shape.depthBounds && program.bounds == shape.bounds && program.affine == shape.affine && program.rawColor == shape.rawColor && program.white == shape.white && program.rawFloats == shape.rawFloats &&
            program.skinNormals == shape.skinNormals &&
            program.decode == shape.decode && program.maxBones == shape.maxBones && program.kind == shape.kind &&
            program.uv == shape.uv)
        {
            return &program;
        }
    }
    std::string &name = names.emplace_back(shape.kind == Kind::Outline  ? "outline"
                                           : shape.kind == Kind::Shadow ? "shadow volume"
                                           : shape.kind == Kind::Overlay ? "overlay sprites"
                                           : shape.kind == Kind::Base    ? "object setup"
                                           : shape.kind == Kind::Particles ? "particles"
                                           : shape.kind == Kind::Projector ? "projected texture"
                                                                        : "strip");
    name += shape.kind != Kind::Strip                  ? ""
            : shape.cull == Cull::GuardBandAndBackface ? ", guard band and backfaces"
            : shape.cull == Cull::GuardBand            ? ", guard band"
                                                       : "";
    name += shape.depthBounds ? (shape.bounds ? ", depth and bounds" : shape.white ? ", depth, affine texture, white" : ", depth, affine texture (unverified)") : "";
    name += shape.color == Color::Material && shape.kind == Kind::Strip ? ", one color"
            : shape.color == Color::Lit                                  ? ", lit"
            : shape.color == Color::LitVertex                            ? ", lit vertex colors"
            : shape.color == Color::LitPoint                             ? ", lit with point lights (unverified)"
            : shape.color == Color::LitPointVertex                       ? ", lit with point lights, vertex colors (unverified)"
                                                                         : "";
    name += shape.uv == Uv::SphereMap ? ", sphere map" : shape.uv == Uv::Wave ? ", wave" : shape.uv == Uv::Reflect ? ", reflection map" : shape.uv == Uv::Ramp ? ", ramp (unverified)" : shape.uv == Uv::Beam ? ", projected UVs (beam)" : shape.uv == Uv::Swell ? ", swell (unverified)" : "";
    name += shape.decode == Decode::Skinned ? ", skinned" : "";
    name += shape.rawColor ? ", float colors, untextured (unverified)" : "";
    name += shape.rawFloats ? " floats (unverified)" : "";
    Program &program = programs.emplace_back(shape);
    program.name = name.c_str();
    return &program;
}

uint64_t fnv(const uint8_t *bytes, uint32_t size)
{
    uint64_t hash = 14695981039346656037ull;
    for (uint32_t i = 0; i < size; ++i)
    {
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    }
    return hash;
}

bool matches(const uint8_t *code, const Piece &piece)
{
    return fnv(code + piece.start, piece.end - piece.start) == piece.hash;
}

// The entry of `table` whose piece (the member `piece`) is in `code`, or null.
template <typename Entry, size_t N>
const Entry *present(const uint8_t *code, const Entry (&table)[N], Piece Entry::*piece)
{
    for (const Entry &entry : table)
    {
        if (matches(code, entry.*piece))
        {
            return &entry;
        }
    }
    return nullptr;
}

struct Vec4
{
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

class VuData
{
public:
    explicit VuData(const uint8_t *data) : m_data(data) {}

    Vec4 quad(uint32_t q) const
    {
        Vec4 v;
        std::memcpy(&v, bytes(q), sizeof(v));
        return v;
    }
    int32_t word(uint32_t q, uint32_t lane) const
    {
        int32_t v;
        std::memcpy(&v, bytes(q) + lane * 4u, sizeof(v));
        return v;
    }
    // ILW reads the low 16 bits of a word.
    uint32_t half(uint32_t q, uint32_t lane) const { return static_cast<uint32_t>(word(q, lane)) & 0xFFFFu; }
    const uint8_t *bytes(uint32_t q) const { return m_data + (q & 1023u) * 16u; }

private:
    const uint8_t *m_data;
};

float itof15(int32_t v)
{
    return static_cast<float>(v) / 32768.0f;
}

float fromBits(uint32_t bits)
{
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

#if RG_VU1_SIMD
// Four lanes of the VU's arithmetic: each packed operation rounds as the
// scalar one it replaces (the same MXCSR: toward zero, DAZ, FTZ), so a lane
// done in the same order gives the same bits. The fourth lane of a position
// or a normal is left over and never read.
__m128 quadV(const VuData &vu, uint32_t q)
{
    return _mm_loadu_ps(reinterpret_cast<const float *>(vu.bytes(q)));
}

// itof15 of a quad's four words: the int made a float (CVTDQ2PS, rounded as
// CVTSI2SS), then / 32768, a power of two: the product by 1 / 32768 is exact.
__m128 itof15V(const VuData &vu, uint32_t q)
{
    const __m128i words = _mm_loadu_si128(reinterpret_cast<const __m128i *>(vu.bytes(q)));
    return _mm_mul_ps(_mm_cvtepi32_ps(words), _mm_set1_ps(1.0f / 32768.0f));
}

template <int Lane>
__m128 splat(__m128 v)
{
    return _mm_shuffle_ps(v, v, _MM_SHUFFLE(Lane, Lane, Lane, Lane));
}

// x < y in each lane, false where either is a NaN: MINPS gives x only where
// x < y (y where equal or a NaN), and only then differs from y. (CMPLTPS
// would say it at once, but it is a signaling compare, and this file's strict
// arithmetic, FENV_ACCESS, turns it into four scalar compares and branches;
// MINPS and the quiet compares, CMPEQPS and CMPORDPS, stay as they are.)
__m128 lessThan(__m128 x, __m128 y)
{
    return _mm_andnot_ps(_mm_cmpeq_ps(_mm_min_ps(x, y), y), _mm_cmpord_ps(x, y));
}

// std::fmin and std::fmax a lane each, as the C library gives them in the
// VU's MXCSR (the scalar code, strict, calls the library's fminf and fmaxf).
// RG_SELFTEST=vu1simd checks both against it, NaNs, signed zeros and
// denormals included.
#if defined(_UCRT)
// The UCRT's, read off it (30 million ordered pairs and every NaN pairing,
// none apart): the operand that is not a NaN (y when both are), else x where
// x < y, or where x == y (a denormal compares as a zero) and x is negative,
// else y; fmax the same with x > y and x not negative. Always an operand as
// it came: never MINPS's result, which gives a denormal as a zero.
__m128 libMin(__m128 x, __m128 y)
{
    const __m128 takeX = _mm_or_ps(_mm_or_ps(lessThan(x, y), _mm_and_ps(_mm_cmpeq_ps(x, y), x)),
                                   _mm_andnot_ps(_mm_cmpunord_ps(x, x), _mm_cmpunord_ps(y, y)));
    return _mm_blendv_ps(y, x, takeX);
}

__m128 libMax(__m128 x, __m128 y)
{
    const __m128 takeX = _mm_or_ps(_mm_or_ps(lessThan(y, x), _mm_andnot_ps(x, _mm_cmpeq_ps(x, y))),
                                   _mm_andnot_ps(_mm_cmpunord_ps(x, x), _mm_cmpunord_ps(y, y)));
    return _mm_blendv_ps(y, x, takeX);
}
#elif defined(__GLIBC__) && defined(__x86_64__)
// glibc's on x86-64 (sysdeps/x86_64/fpu/s_fminf.S, s_fmaxf.S): MINSS or MAXSS
// of x and y as they come when neither is a NaN, so MINPS and MAXPS give the
// same bits, equal zeros and denormals included; a NaN is asked of the library.
template <bool Min>
[[gnu::noinline, gnu::cold]] __m128 libPickNaN(__m128 x, __m128 y)
{
    float a[4], b[4];
    _mm_storeu_ps(a, x);
    _mm_storeu_ps(b, y);
    for (int i = 0; i < 4; ++i)
        a[i] = Min ? std::fmin(a[i], b[i]) : std::fmax(a[i], b[i]);
    return _mm_loadu_ps(a);
}

__m128 libMin(__m128 x, __m128 y)
{
    if (_mm_movemask_ps(_mm_cmpunord_ps(x, y)) != 0) [[unlikely]]
        return libPickNaN<true>(x, y);
    return _mm_min_ps(x, y);
}

__m128 libMax(__m128 x, __m128 y)
{
    if (_mm_movemask_ps(_mm_cmpunord_ps(x, y)) != 0) [[unlikely]]
        return libPickNaN<false>(x, y);
    return _mm_max_ps(x, y);
}
#else
// Another library's: where x and y are apart, or the same bits, and neither
// is a NaN or a denormal, any fmin gives the smaller as it came (fmax the
// larger); a lane with zeros of two signs, a denormal or a NaN, where
// libraries differ, is asked of the library itself.
__m128 libPick(__m128 x, __m128 y, bool min)
{
    const __m128 lt = lessThan(x, y), gt = lessThan(y, x);
    const __m128i xi = _mm_castps_si128(x), yi = _mm_castps_si128(y);
    const __m128 same = _mm_and_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(xi, yi)), _mm_cmpord_ps(x, x));
    const auto denormal = [](__m128i v) {
        const __m128i size = _mm_and_si128(v, _mm_set1_epi32(0x7FFFFFFF));
        return _mm_castsi128_ps(_mm_and_si128(_mm_cmpgt_epi32(size, _mm_setzero_si128()),
                                              _mm_cmplt_epi32(size, _mm_set1_epi32(0x00800000))));
    };
    const __m128 plain = _mm_andnot_ps(_mm_or_ps(denormal(xi), denormal(yi)), _mm_or_ps(_mm_or_ps(lt, gt), same));
    if (_mm_movemask_ps(plain) == 15)
        return _mm_blendv_ps(y, x, min ? lt : gt);
    float a[4], b[4];
    _mm_storeu_ps(a, x);
    _mm_storeu_ps(b, y);
    for (int i = 0; i < 4; ++i)
        a[i] = min ? std::fmin(a[i], b[i]) : std::fmax(a[i], b[i]);
    return _mm_loadu_ps(a);
}

__m128 libMin(__m128 x, __m128 y)
{
    return libPick(x, y, true);
}

__m128 libMax(__m128 x, __m128 y)
{
    return libPick(x, y, false);
}
#endif

float libMin(float x, float y)
{
    return _mm_cvtss_f32(libMin(_mm_set_ss(x), _mm_set_ss(y)));
}

float libMax(float x, float y)
{
    return _mm_cvtss_f32(libMax(_mm_set_ss(x), _mm_set_ss(y)));
}
#endif

// How many bones the skinning B's entry sums (A enters B at 0x960 plus
// TOP+1.w pairs when quad 76.z is set): 1, 2 or 4 (entries 4 and 6 branch
// to the same code), or 0 for another entry.
uint32_t bonesOf(const Program &program, const VuData &vu, uint32_t top)
{
    const uint32_t entry = vu.half(76, 2) != 0u ? vu.half(top + 1u, 3) : 0u;
    const uint32_t bones = entry == 0u ? 1u : entry == 2u ? 2u : entry == 4u || entry == 6u ? 4u : 0u;
    return bones <= program.maxBones ? bones : 0u;
}

// The skinning B: the position (w 1) scaled by each bone's weight (an int
// / 255), times the bone's matrix (quads 900 + 2 * index, rows 0-3, xyz),
// summed in ACC bone by bone and row by row. The indices are the low halves
// of the quad at `weights`, the weights the words of the next.
void skin(const VuData &vu, uint32_t weights, uint32_t bones, float position[3])
{
    const float scale = fromBits(0x3b808081u); // the program's I: 1/255
    float acc[3] = {};
    bool first = true;
    for (uint32_t b = 0; b < bones; ++b)
    {
        const float w = static_cast<float>(vu.word(weights + 1u, b)) * scale;
        const float scaled[4] = {position[0] * w, position[1] * w, position[2] * w, w};
        const uint32_t matrix = 900u + ((vu.half(weights, b) * 2u) & 0xFFFFu);
        for (uint32_t row = 0; row < 4u; ++row)
        {
            const Vec4 m = vu.quad(matrix + row);
            const float lanes[3] = {m.x, m.y, m.z};
            for (int i = 0; i < 3; ++i)
            {
                const float product = lanes[i] * scaled[row];
                acc[i] = first ? product : acc[i] + product;
            }
            first = false;
        }
    }
    std::memcpy(position, acc, sizeof(acc));
}

void putQuad(std::vector<uint8_t> &packet, const void *bytes)
{
    // A fixed 16-byte copy: the range insert's general path showed in the
    // VIF1 thread's profile.
    const size_t at = packet.size();
    packet.resize(at + 16u);
    std::memcpy(packet.data() + at, bytes, 16u);
}

void putWords(std::vector<uint8_t> &packet, uint32_t x, uint32_t y, uint32_t z, uint32_t w)
{
    const uint32_t words[4] = {x, y, z, w};
    putQuad(packet, words);
}

void putFloats(std::vector<uint8_t> &packet, float x, float y, float z, float w)
{
    const float words[4] = {x, y, z, w};
    putQuad(packet, words);
}

// Vertex k's position as B leaves it: the int16 / 32768 times quad 77, then
// skinned over `bones` bones (0: not skinned).
void decodePosition(const VuData &vu, uint32_t top, uint32_t k, uint32_t bones, float position[3], bool raw = false)
{
    const uint32_t positions = top + 2u;
    const Vec4 scale = vu.quad(77);
    if (raw)
    {
        for (uint32_t i = 0; i < 3u; ++i)
            position[i] = fromBits(static_cast<uint32_t>(vu.word(positions + k, i)));
    }
    else
    {
        position[0] = itof15(vu.word(positions + k, 0)) * scale.x;
        position[1] = itof15(vu.word(positions + k, 1)) * scale.y;
        position[2] = itof15(vu.word(positions + k, 2)) * scale.z;
    }
    if (bones != 0u)
    {
        skin(vu, positions + vu.half(top + 1u, 2) + k * 2u, bones, position);
    }
}

// The skinning B's normals: as skin(), rows 0-2 only, of the normal scaled
// by each weight.
void skinNormal(const VuData &vu, uint32_t weights, uint32_t bones, float normal[3])
{
    const float scale = fromBits(0x3b808081u);
    float acc[3] = {};
    bool first = true;
    for (uint32_t b = 0; b < bones; ++b)
    {
        const float w = static_cast<float>(vu.word(weights + 1u, b)) * scale;
        const float scaled[3] = {normal[0] * w, normal[1] * w, normal[2] * w};
        const uint32_t matrix = 900u + ((vu.half(weights, b) * 2u) & 0xFFFFu);
        for (uint32_t row = 0; row < 3u; ++row)
        {
            const Vec4 m = vu.quad(matrix + row);
            const float lanes[3] = {m.x, m.y, m.z};
            for (int i = 0; i < 3; ++i)
            {
                const float product = lanes[i] * scaled[row];
                acc[i] = first ? product : acc[i] + product;
            }
            first = false;
        }
    }
    std::memcpy(normal, acc, sizeof(acc));
}

// Vertex k's normal as B leaves it: the int16 (at TOP+2 plus TOP.w) / 32768
// times quad 78, then skinned.
void decodeNormal(const VuData &vu, uint32_t top, uint32_t k, uint32_t bones, float normal[3], bool raw = false)
{
    const uint32_t normals = top + 2u + vu.half(top, 3);
    const Vec4 scale = vu.quad(78);
    if (raw)
    {
        for (uint32_t i = 0; i < 3u; ++i)
            normal[i] = fromBits(static_cast<uint32_t>(vu.word(normals + k, i)));
    }
    else
    {
        normal[0] = itof15(vu.word(normals + k, 0)) * scale.x;
        normal[1] = itof15(vu.word(normals + k, 1)) * scale.y;
        normal[2] = itof15(vu.word(normals + k, 2)) * scale.z;
    }
    if (bones != 0u)
    {
        skinNormal(vu, top + 2u + vu.half(top + 1u, 2) + k * 2u, bones, normal);
    }
}

#if RG_VU1_SIMD
// skin() (rows 4) and skinNormal() (rows 3) in four lanes: each bone's
// scaled point, each row's product with the matrix row, summed in ACC in
// the same order.
__m128 skinV(const VuData &vu, uint32_t weights, uint32_t bones, __m128 point, uint32_t rows)
{
    const float scale = fromBits(0x3b808081u);
    __m128 acc = _mm_setzero_ps();
    for (uint32_t b = 0; b < bones; ++b)
    {
        const __m128 w = _mm_set1_ps(static_cast<float>(vu.word(weights + 1u, b)) * scale);
        const __m128 scaled = _mm_mul_ps(point, w);
        const __m128 by[4] = {splat<0>(scaled), splat<1>(scaled), splat<2>(scaled), w};
        const uint32_t matrix = 900u + ((vu.half(weights, b) * 2u) & 0xFFFFu);
        for (uint32_t row = 0; row < rows; ++row)
        {
            const __m128 product = _mm_mul_ps(quadV(vu, matrix + row), by[row]);
            acc = b == 0u && row == 0u ? product : _mm_add_ps(acc, product);
        }
    }
    return acc;
}

// decodePosition() and decodeNormal(), x, y and z in the first three lanes.
__m128 decodePositionV(const VuData &vu, uint32_t top, uint32_t k, uint32_t bones, bool raw)
{
    const uint32_t positions = top + 2u;
    const __m128 position = raw ? quadV(vu, positions + k) : _mm_mul_ps(itof15V(vu, positions + k), quadV(vu, 77));
    return bones != 0u ? skinV(vu, positions + vu.half(top + 1u, 2) + k * 2u, bones, position, 4u) : position;
}

__m128 decodeNormalV(const VuData &vu, uint32_t top, uint32_t k, uint32_t bones, bool raw)
{
    const uint32_t normals = top + 2u + vu.half(top, 3);
    const __m128 normal = raw ? quadV(vu, normals + k) : _mm_mul_ps(itof15V(vu, normals + k), quadV(vu, 78));
    return bones != 0u ? skinV(vu, top + 2u + vu.half(top + 1u, 2) + k * 2u, bones, normal, 3u) : normal;
}
#endif

// The lit C (91f542d0): four directional lights, their directions the lanes
// of quads 100-102, their colors quads 33-36, an ambient 37, all times the
// material (quad 82, its w by 81.w). Each light's term is clamped at 0; the
// sum goes into the vertex's RGBA slot, as floats, for D to clamp.
struct Lights
{
    Vec4 direction[3];
    Vec4 color[4];
    Vec4 ambient;

    explicit Lights(const VuData &vu)
    {
        const Vec4 material = vu.quad(82);
        const float alpha = material.w * vu.quad(81).w;
        for (uint32_t i = 0; i < 3u; ++i)
        {
            direction[i] = vu.quad(100u + i);
        }
        for (uint32_t i = 0; i < 4u; ++i)
        {
            const Vec4 c = vu.quad(33u + i);
            color[i] = {c.x * material.x, c.y * material.y, c.z * material.z, 0.0f};
        }
        const Vec4 a = vu.quad(37);
        ambient = {a.x * material.x, a.y * material.y, a.z * material.z, a.w * alpha};
    }

    Vec4 shade(const float n[3]) const
    {
        const float *d0 = &direction[0].x, *d1 = &direction[1].x, *d2 = &direction[2].x;
        float d[4];
        for (int i = 0; i < 4; ++i)
        {
            d[i] = std::fmax(d0[i] * n[0] + d1[i] * n[1] + d2[i] * n[2], 0.0f);
        }
        const float *c0 = &color[0].x, *c1 = &color[1].x, *c2 = &color[2].x, *c3 = &color[3].x;
        const float *base = &ambient.x;
        float out[3];
        for (int i = 0; i < 3; ++i)
        {
            out[i] = base[i] * 1.0f + c0[i] * d[0] + c1[i] * d[1] + c2[i] * d[2] + c3[i] * d[3];
        }
        return {out[0], out[1], out[2], ambient.w};
    }

#if RG_VU1_SIMD
    // shade() in four lanes: the four lights' terms are the lanes of one
    // sum, then each color is a lane of the other; ambient.w in the last.
    __m128 shadeV(__m128 n) const
    {
        const __m128 sum = _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_loadu_ps(&direction[0].x), splat<0>(n)),
                                                 _mm_mul_ps(_mm_loadu_ps(&direction[1].x), splat<1>(n))),
                                      _mm_mul_ps(_mm_loadu_ps(&direction[2].x), splat<2>(n)));
        const __m128 d = libMax(sum, _mm_setzero_ps());
        const __m128 base = _mm_loadu_ps(&ambient.x);
        __m128 out = _mm_mul_ps(base, _mm_set1_ps(1.0f));
        out = _mm_add_ps(out, _mm_mul_ps(_mm_loadu_ps(&color[0].x), splat<0>(d)));
        out = _mm_add_ps(out, _mm_mul_ps(_mm_loadu_ps(&color[1].x), splat<1>(d)));
        out = _mm_add_ps(out, _mm_mul_ps(_mm_loadu_ps(&color[2].x), splat<2>(d)));
        out = _mm_add_ps(out, _mm_mul_ps(_mm_loadu_ps(&color[3].x), splat<3>(d)));
        return _mm_blend_ps(out, base, 8);
    }
#endif
};

// The sphere map F (150031ee): the normal through the view's rotation
// (quads 24-26, xy, times 64-66), then (uv + 1) / 2.
struct SphereMap
{
    float rows[3][2];

    explicit SphereMap(const VuData &vu)
    {
        const Vec4 r24 = vu.quad(24), r25 = vu.quad(25), r26 = vu.quad(26);
        for (uint32_t i = 0; i < 3u; ++i)
        {
            const Vec4 m = vu.quad(64u + i);
            rows[i][0] = r24.x * m.x + r25.x * m.y + r26.x * m.z;
            rows[i][1] = r24.y * m.x + r25.y * m.y + r26.y * m.z;
        }
    }

    void uv(const float n[3], float &u, float &v) const
    {
        u = (rows[0][0] * n[0] + rows[1][0] * n[1] + rows[2][0] * n[2] + 1.0f) * 0.5f;
        v = (rows[0][1] * n[0] + rows[1][1] * n[1] + rows[2][1] * n[2] + 1.0f) * 0.5f;
    }
};

// The VU's ESIN: a polynomial in x^2, as the interpreter has it.
float vuSin(float x)
{
    constexpr float c[] = {1.0f, -0.166666567325592f, 0.008333025500178f, -0.000198074136279f,
                           0.000002601886990f};
    const float squared = x * x;
    float polynomial = c[4];
    for (int i = 3; i >= 0; --i)
        polynomial = c[i] + squared * polynomial;
    return x * polynomial;
}

// The ramp F (0594a063, UNVERIFIED: no recording holds it): u = (n . c + 1) /
// 2 with c = (quad 100.x, 101.x, 102.x), v = 0; the sum in the VU's order.
struct Ramp
{
    float c[3];

    explicit Ramp(const VuData &vu)
    {
        c[0] = vu.quad(100).x;
        c[1] = vu.quad(101).x;
        c[2] = vu.quad(102).x;
    }

    void uv(const float n[3], float &u, float &v) const
    {
        u = ((c[0] * n[0] + c[1] * n[1]) + c[2] * n[2] + 1.0f) * 0.5f;
        v = 0.0f;
    }
};

// The beam's F (b1d29245; recorded): each position through quads 72-75 (the x,
// y and w lanes, a column each), divided by w, y negated, taken from the
// point quad 75 projects (pc, y negated) and scaled by quad 82.z, then moved
// by pc + (quad 82.xy - 1) * 0.05; the UV is (that + 1) / 2.
struct Beam
{
    Vec4 col[4];
    float centerX, centerY, shiftX, shiftY, scale;

    explicit Beam(const VuData &vu)
    {
        for (uint32_t i = 0; i < 4u; ++i)
            col[i] = vu.quad(72u + i);
        const float inverse = gsNativeReciprocal(col[3].w);
        centerX = col[3].x * inverse;
        centerY = 0.0f - col[3].y * inverse;
        const Vec4 material = vu.quad(82);
        shiftX = centerX + (material.x - 1.0f) * 0.05f;
        shiftY = centerY + (material.y - 1.0f) * 0.05f;
        scale = material.z;
    }

    void uv(const float p[3], float &u, float &v) const
    {
        const float x = ((col[0].x * p[0] + col[1].x * p[1]) + col[2].x * p[2]) + col[3].x * 1.0f;
        const float y = ((col[0].y * p[0] + col[1].y * p[1]) + col[2].y * p[2]) + col[3].y * 1.0f;
        const float w = ((col[0].w * p[0] + col[1].w * p[1]) + col[2].w * p[2]) + col[3].w * 1.0f;
        const float inverse = gsNativeReciprocal(w);
        const float dx = x * inverse - centerX;
        const float dy = (0.0f - y * inverse) - centerY;
        u = ((dx * scale + shiftX) + 1.0f) * 0.5f;
        v = ((dy * scale + shiftY) + 1.0f) * 0.5f;
    }
};

// The swell F (a04c11ce, UNVERIFIED: nothing was seen to run it): each position
// pushed out along its normal, by (normal * q1) * w * s, w the vertex's clip
// w (quads 68-71, w lanes), q1 = quad 84.x / D, D the sum of quad 12-15's x
// lanes times quad 8, and s = clamp((quad 84.y - w) / quad 84.y, 0.2, 1). It
// also writes colors (max(82.rgb * 128, 1), 82.w * 81.w * 128 * s); the C that
// follows (one color) writes over them.
struct Swell
{
    float q, far;
    float lane[4];

    explicit Swell(const VuData &vu)
    {
        for (uint32_t i = 0; i < 4u; ++i)
            lane[i] = vu.quad(68u + i).w;
        const Vec4 r8 = vu.quad(8);
        const float d = ((vu.quad(12).x * r8.x + vu.quad(13).x * r8.y) + vu.quad(14).x * r8.z) + vu.quad(15).x * r8.w;
        const Vec4 range = vu.quad(84);
        q = divide(range.x, d);
        far = range.y;
        inverseFar = divide(1.0f, range.y);
    }
    float inverseFar;

    static float divide(float a, float b)
    {
        if (b != 0.0f)
            return a / b;
        return std::signbit(a) != std::signbit(b) ? -std::numeric_limits<float>::max()
                                                  : std::numeric_limits<float>::max();
    }

    void push(float p[3], const float n[3]) const
    {
        const float depth = ((lane[0] * p[0] + lane[1] * p[1]) + lane[2] * p[2]) + lane[3] * 1.0f;
        const float scale = std::fmin(std::fmax((far - depth) * inverseFar, 0.2f), 1.0f);
        for (int i = 0; i < 3; ++i)
            p[i] = p[i] + ((n[i] * q) * depth) * scale;
    }
};

// The wave F (9df36d6a): B's decoded positions (quad 103.x, a vertex each,
// in place) turned in x and y about (0, a), a = quad 84.x, by t = q *
// max(y - a, 0), q = quad 900.z / (quad 84.y - a): with c = 1 - t * t / 2 and
// s = sin t (ESIN), x' = c x - s (y - a) and y' = c (y - a) + s x + a. The
// normals stay. The products and sums keep the VU's order.
struct Wave
{
    float a, q;

    explicit Wave(const VuData &vu)
    {
        const Vec4 range = vu.quad(84);
        a = range.x;
        q = vu.quad(900).z / (range.y - range.x);
    }

    void xy(float &x, float &y) const
    {
        const float d = y - a;
        const float t = (0.0f + q) * (d > 0.0f ? d : 0.0f);
        const float s = vuSin(t);
        const float c = 1.0f - (t * t) * 0.5f;
        const float nx = (0.0f - s) * d + c * x;
        const float ny = ((0.0f + c) * d + s * x) + a;
        x = nx;
        y = ny;
    }
};

// The reflection F (ad209cd3): per vertex, W = the position through the
// object matrix (quads 60-63, a column each), V = (W - quad 28) times ERLENG
// (1 / its length), N = the normal through quads 64-66 (rotation only), r =
// V - N * 2 (V.N); the UV is ((r.x + 1) / 2, (r.z + 1) / 2). Sums run in the
// VU's order (the accumulator adds one product at a time).
struct Reflection
{
    Vec4 col[4], rot[3], eye;

    explicit Reflection(const VuData &vu)
    {
        for (uint32_t i = 0; i < 4u; ++i)
            col[i] = vu.quad(60u + i);
        for (uint32_t i = 0; i < 3u; ++i)
            rot[i] = vu.quad(64u + i);
        eye = vu.quad(28);
    }

    void uv(const float p[3], const float n[3], float &u, float &v) const
    {
        const float w[3] = {((col[0].x * p[0] + col[1].x * p[1]) + col[2].x * p[2]) + col[3].x * 1.0f,
                            ((col[0].y * p[0] + col[1].y * p[1]) + col[2].y * p[2]) + col[3].y * 1.0f,
                            ((col[0].z * p[0] + col[1].z * p[1]) + col[2].z * p[2]) + col[3].z * 1.0f};
        const float d[3] = {w[0] - eye.x, w[1] - eye.y, w[2] - eye.z};
        const float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const float inverse = length != 0.0f ? 1.0f / length : length;
        const float vx = d[0] * inverse, vy = d[1] * inverse, vz = d[2] * inverse;
        const float nx = (rot[0].x * n[0] + rot[1].x * n[1]) + rot[2].x * n[2];
        const float ny = (rot[0].y * n[0] + rot[1].y * n[1]) + rot[2].y * n[2];
        const float nz = (rot[0].z * n[0] + rot[1].z * n[1]) + rot[2].z * n[2];
        const float dot = (vx * nx + vy * ny) + vz * nz;
        const float twice = dot + dot;
        u = ((vx - nx * twice) + 1.0f) * 0.5f;
        v = ((vz - nz * twice) + 1.0f) * 0.5f;
    }
};

// A chunk read out of VU1 data memory: the FOGCOL packet, the first quads of
// the program's output (GIF header, PRIM, PRMODE, the vertex tag) and the
// strip as a mesh.
// The point lights of the lit-with-points C (127ca0b4), added to the
// directional sum: four lights, their positions quads 44, 46, 48, 50 (w: the
// falloff), their colors quads 45, 47, 49, 51 times the material (quad 82).
// For each: d = light - W, W the vertex through quads 60-63; the normal
// through quads 64-66; f = max(max(d.N, 0) / |d| - max(d.N, 0) * w, 0), the
// colors summed in light order, then added to the directional sum. (The code
// reads each light's 1 / |d| from Q or P as it completes, so the light's own;
// the interpreter gives the first two vertices of a chunk, whose code runs
// ahead of the loop, the next light's in two lanes: a difference of a few
// levels on those two vertices, not reproduced here. Checked against the
// interpreter with the oracle's synthetic mode, all other vertices.)
struct PointLights
{
    Vec4 col[4], rot[3], position[4];
    float color[4][3];

    explicit PointLights(const VuData &vu)
    {
        for (uint32_t i = 0; i < 4u; ++i)
            col[i] = vu.quad(60u + i);
        for (uint32_t i = 0; i < 3u; ++i)
            rot[i] = vu.quad(64u + i);
        const Vec4 material = vu.quad(82);
        for (uint32_t i = 0; i < 4u; ++i)
        {
            position[i] = vu.quad(44u + i * 2u);
            const Vec4 c = vu.quad(45u + i * 2u);
            color[i][0] = c.x * material.x;
            color[i][1] = c.y * material.y;
            color[i][2] = c.z * material.z;
        }
    }

    void add(const float p[3], const float n[3], float rgb[3]) const
    {
        const float w[3] = {((col[0].x * p[0] + col[1].x * p[1]) + col[2].x * p[2]) + col[3].x * 1.0f,
                            ((col[0].y * p[0] + col[1].y * p[1]) + col[2].y * p[2]) + col[3].y * 1.0f,
                            ((col[0].z * p[0] + col[1].z * p[1]) + col[2].z * p[2]) + col[3].z * 1.0f};
        const float nx = (rot[0].x * n[0] + rot[1].x * n[1]) + rot[2].x * n[2];
        const float ny = (rot[0].y * n[0] + rot[1].y * n[1]) + rot[2].y * n[2];
        const float nz = (rot[0].z * n[0] + rot[1].z * n[1]) + rot[2].z * n[2];
        float sum[3] = {};
        for (uint32_t i = 0; i < 4u; ++i)
        {
            const float dx = position[i].x - w[0], dy = position[i].y - w[1], dz = position[i].z - w[2];
            const float dot = std::fmax((dx * nx + dy * ny) + dz * nz, 0.0f);
            const float root = std::sqrt(std::fabs((dx * dx + dy * dy) + (dz * dz) * 1.0f));
            const float inverse = root != 0.0f ? 1.0f / root : std::numeric_limits<float>::max();
            const float f = std::fmax(dot * inverse - dot * position[i].w, 0.0f);
            for (int k = 0; k < 3; ++k)
                sum[k] = i == 0u ? color[i][k] * f : sum[k] + color[i][k] * f;
        }
        for (int k = 0; k < 3; ++k)
            rgb[k] = rgb[k] + sum[k];
    }
};

struct Chunk
{
    std::vector<uint8_t> fog;
    uint8_t header[4][16] = {};
    GSNativeMesh mesh;
};

// readChunk's start: the chunk's FOGCOL packet, its header and the vertex
// colors' base; the vertices follow (readVertices, or readVerticesScalar).
void readHeader(const Program &program, const VuData &vu, uint32_t top, Chunk &chunk, Vec4 &colorBase)
{
    // FOGCOL (quad 41) behind the tag in quad 19, NLOOP 1 and EOP.
    uint32_t fogTag[4];
    std::memcpy(fogTag, vu.bytes(19), sizeof(fogTag));
    putWords(chunk.fog, 0x8001u, fogTag[1], fogTag[2], fogTag[3]);
    putQuad(chunk.fog, vu.bytes(41));
    if (vu.half(87, 1) & 0x10u)
    {
        std::memset(chunk.fog.data() + 16u, 0, 4u);
    }

    // The chunk: its header at TOP, its sections after it.
    const uint32_t prim = vu.half(top, 0);
    const uint32_t count = vu.half(top, 1);
    const uint32_t primWords[4] = {prim, 0u, 0u, 0u};
    const uint32_t prmodeWords[4] = {vu.half(87, 0), 0u, 27u, 0u};
    uint32_t tag[4];
    std::memcpy(tag, vu.bytes(86), sizeof(tag));
    tag[0] = vu.half(top, 2);
    std::memcpy(chunk.header[0], vu.bytes(0), 16u);
    std::memcpy(chunk.header[1], primWords, 16u);
    std::memcpy(chunk.header[2], prmodeWords, 16u);
    std::memcpy(chunk.header[3], tag, 16u);

    GSNativeMesh::Header &h = chunk.mesh.header;
    for (uint32_t row = 0; row < 4u; ++row)
    {
        const Vec4 m = vu.quad(68u + row);
        h.matrix[row][0] = m.x;
        h.matrix[row][1] = m.y;
        h.matrix[row][2] = m.z;
        h.matrix[row][3] = m.w;
    }
    const Vec4 fog = vu.quad(40), colorMax = vu.quad(39);
    const Vec4 viewport = vu.quad(16), band = vu.quad(17), bandOffset = vu.quad(18);
    std::memcpy(h.fog, &fog, sizeof(h.fog));
    std::memcpy(h.colorMax, &colorMax, sizeof(h.colorMax));
    h.bandScale[0] = band.x * viewport.x;
    h.bandScale[1] = band.y * viewport.y;
    h.bandScale[2] = band.z;
    h.bandScale[3] = band.w;
    std::memcpy(h.bandOffset, &bandOffset, sizeof(h.bandOffset));
    h.winding = vu.quad(111).z * ((vu.half(87, 1) & 0x1000u) ? 1.0f : -1.0f);
    h.guardBand = program.cull != Cull::None ? 1u : 0u;
    h.backface = program.cull == Cull::GuardBandAndBackface ? 1u : 0u;
    h.vertexCount = count;
    if (program.depthBounds)
    {
        h.depthScale = vu.quad(87).z;
        h.depthMax = vu.quad(1).y;
    }
    h.triangleList = (prim & 7u) == 3u ? 1u : 0u;
    // A chunk slot E clips (the beam's E is a stub): E's clip space is
    // quads 72-75 (the base program's view times its clip matrix, rows as
    // 68-71's), and the renderer clips the strip at its z = -w and z = w.
    if ((vu.half(81, 0) & 2u) && program.uv != Uv::Beam)
    {
        h.clips = program.kind == Kind::Projector ? kClipsNotFar : 1u;
        for (uint32_t row = 0; row < 4u; ++row)
        {
            const Vec4 m = vu.quad(72u + row);
            h.clipPlanes[0][row] = m.z + m.w;
            h.clipPlanes[1][row] = m.w - m.z;
        }
    }

    Vec4 material = vu.quad(82);
    material.w *= vu.quad(81).w;
    const Vec4 light = vu.quad(42);
    const Vec4 ambient = vu.quad(83);
    colorBase = {material.x * light.x + ambient.x * 128.0f, material.y * light.y + ambient.y * 128.0f,
                 material.z * light.z + ambient.z * 128.0f, material.w * light.w};
    // Either C with 87.y & 0x200: quad 82 times 43, no ambient.
    if ((program.color == Color::PerVertex || program.color == Color::Material) && (vu.half(87, 1) & 0x200u))
    {
        const Vec4 other = vu.quad(43);
        colorBase = {material.x * other.x, material.y * other.y, material.z * other.z, material.w * other.w};
    }
}

// The strip's vertices as readChunk made them before readVertices (below),
// kept as they were: RG_VU1_SIMD_CHECK and RG_SELFTEST=vu1simd compare that
// with this, and a build without SSE 4.1 uses this.
void readVerticesScalar(const Program &program, const VuData &vu, uint32_t top, const Vec4 &colorBase,
                        std::vector<GSNativeMesh::Vertex> &vertices)
{
    const uint32_t count = vu.half(top, 1);
    const uint32_t positions = top + 2u;
    const uint32_t uvs = positions + vu.half(top + 1u, 0);
    const uint32_t colors = positions + vu.half(top + 1u, 1);
    const Vec4 uvScale = vu.quad(79);
    const bool perVertex = program.color == Color::PerVertex;
    const uint32_t bones = program.decode == Decode::Skinned ? bonesOf(program, vu, top) : 0u;
    const bool lit = program.color == Color::Lit || program.color == Color::LitVertex || program.color == Color::LitPoint ||
                      program.color == Color::LitPointVertex;
    const bool normals = lit || program.uv == Uv::SphereMap || program.uv == Uv::Reflect || program.uv == Uv::Ramp ||
                         program.uv == Uv::Swell;
    const Lights lights(vu);
    const PointLights points(vu);
    const SphereMap sphere(vu);
    const Wave wave(vu);
    const Reflection reflection(vu);
    const Ramp ramp(vu);
    const Beam beam(vu);
    const Swell swell(vu);
    vertices.resize(count);
    for (uint32_t k = 0; k < count; ++k)
    {
        GSNativeMesh::Vertex &v = vertices[k];
        float position[3];
        decodePosition(vu, top, k, bones, position, program.rawFloats);
        if (program.uv == Uv::Wave)
        {
            wave.xy(position[0], position[1]);
        }
        if (program.uv == Uv::Swell)
        {
            float normal[3];
            decodeNormal(vu, top, k, program.skinNormals ? bones : 0u, normal, program.rawFloats);
            swell.push(position, normal);
        }
        v.x = position[0];
        v.y = position[1];
        v.z = position[2];
        v.u = program.rawFloats ? fromBits(static_cast<uint32_t>(vu.word(uvs + k, 0))) : itof15(vu.word(uvs + k, 0)) * uvScale.x;
        v.v = program.rawFloats ? fromBits(static_cast<uint32_t>(vu.word(uvs + k, 1))) : itof15(vu.word(uvs + k, 1)) * uvScale.y;
        v.r = perVertex ? colorBase.x * itof15(vu.word(colors + k, 0)) * 256.0f : colorBase.x;
        v.g = perVertex ? colorBase.y * itof15(vu.word(colors + k, 1)) * 256.0f : colorBase.y;
        v.b = perVertex ? colorBase.z * itof15(vu.word(colors + k, 2)) * 256.0f : colorBase.z;
        v.a = perVertex ? colorBase.w * itof15(vu.word(colors + k, 3)) * 256.0f : colorBase.w;
        if (program.rawColor)
        {
            v.r = fromBits(static_cast<uint32_t>(vu.word(colors + k, 0)));
            v.g = fromBits(static_cast<uint32_t>(vu.word(colors + k, 1)));
            v.b = fromBits(static_cast<uint32_t>(vu.word(colors + k, 2)));
            v.a = fromBits(static_cast<uint32_t>(vu.word(colors + k, 3)));
        }
        if (program.uv == Uv::Beam)
            beam.uv(position, v.u, v.v);
        if (program.white)
            v.r = v.g = v.b = 128.0f;
        if (normals)
        {
            float normal[3];
            decodeNormal(vu, top, k, program.skinNormals ? bones : 0u, normal, program.rawFloats);
            if (lit)
            {
                const Vec4 c = lights.shade(normal);
                v.r = c.x;
                v.g = c.y;
                v.b = c.z;
                v.a = c.w;
                if (program.color == Color::LitPoint || program.color == Color::LitPointVertex)
                {
                    float rgb[3] = {c.x, c.y, c.z};
                    points.add(position, normal, rgb);
                    v.r = rgb[0];
                    v.g = rgb[1];
                    v.b = rgb[2];
                }
                if (program.color == Color::LitPointVertex)
                {
                    const float sign = (vu.half(87, 1) & 0x100u) ? -1.0f : 1.0f;
                    const float lit[3] = {v.r, v.g, v.b};
                    float out[3];
                    for (uint32_t i = 0; i < 3u; ++i)
                    {
                        const float cv = itof15(vu.word(colors + k, i)) * 256.0f;
                        out[i] = std::fmax((lit[i] * cv) * sign, (lit[i] + cv * 128.0f) * -sign);
                    }
                    v.r = out[0];
                    v.g = out[1];
                    v.b = out[2];
                    v.a = c.w * (itof15(vu.word(colors + k, 3)) * 256.0f);
                }
                if (program.color == Color::LitVertex)
                {
                    v.r = c.x * (itof15(vu.word(colors + k, 0)) * 256.0f);
                    v.g = c.y * (itof15(vu.word(colors + k, 1)) * 256.0f);
                    v.b = c.z * (itof15(vu.word(colors + k, 2)) * 256.0f);
                    v.a = c.w * (itof15(vu.word(colors + k, 3)) * 256.0f);
                }
            }
            if (program.uv == Uv::SphereMap)
            {
                sphere.uv(normal, v.u, v.v);
            }
            if (program.uv == Uv::Reflect)
            {
                reflection.uv(position, normal, v.u, v.v);
            }
            if (program.uv == Uv::Ramp)
            {
                ramp.uv(normal, v.u, v.v);
            }
        }
    }
}

#if RG_VU1_SIMD
// readVerticesScalar four lanes at a time where the time goes (positions,
// normals, UVs, colors, the lights), the rarer pieces by the same scalar
// helpers, each made only for a program that uses it (making one only
// reads VU memory). The same operations in the same order: the same bits.
void readVertices(const Program &program, const VuData &vu, uint32_t top, const Vec4 &colorBase,
                  std::vector<GSNativeMesh::Vertex> &vertices)
{
    // A vertex is written as runs of floats: x to u, then u and v, then r to a.
    static_assert(sizeof(GSNativeMesh::Vertex) == 10u * sizeof(float) &&
                      offsetof(GSNativeMesh::Vertex, u) == 3u * sizeof(float) &&
                      offsetof(GSNativeMesh::Vertex, r) == 5u * sizeof(float),
                  "GSNativeMesh::Vertex is ten floats, x y z u v r g b a depth");
    const uint32_t count = vu.half(top, 1);
    const uint32_t positions = top + 2u;
    const uint32_t uvs = positions + vu.half(top + 1u, 0);
    const uint32_t colors = positions + vu.half(top + 1u, 1);
    const __m128 uvScale = quadV(vu, 79);
    const __m128 base = _mm_loadu_ps(&colorBase.x);
    const __m128 times256 = _mm_set1_ps(256.0f);
    const bool perVertex = program.color == Color::PerVertex;
    const uint32_t bones = program.decode == Decode::Skinned ? bonesOf(program, vu, top) : 0u;
    const uint32_t normalBones = program.skinNormals ? bones : 0u;
    const bool lit = program.color == Color::Lit || program.color == Color::LitVertex || program.color == Color::LitPoint ||
                     program.color == Color::LitPointVertex;
    const bool pointLit = program.color == Color::LitPoint || program.color == Color::LitPointVertex;
    const bool normals = lit || program.uv == Uv::SphereMap || program.uv == Uv::Reflect || program.uv == Uv::Ramp ||
                         program.uv == Uv::Swell;
    std::optional<Lights> lights;
    std::optional<PointLights> points;
    std::optional<SphereMap> sphere;
    std::optional<Wave> wave;
    std::optional<Reflection> reflection;
    std::optional<Ramp> ramp;
    std::optional<Beam> beam;
    std::optional<Swell> swell;
    if (lit)
        lights.emplace(vu);
    if (pointLit)
        points.emplace(vu);
    if (program.uv == Uv::SphereMap)
        sphere.emplace(vu);
    if (program.uv == Uv::Wave)
        wave.emplace(vu);
    if (program.uv == Uv::Reflect)
        reflection.emplace(vu);
    if (program.uv == Uv::Ramp)
        ramp.emplace(vu);
    if (program.uv == Uv::Beam)
        beam.emplace(vu);
    if (program.uv == Uv::Swell)
        swell.emplace(vu);
    vertices.resize(count);
    for (uint32_t k = 0; k < count; ++k)
    {
        float *const v = reinterpret_cast<float *>(&vertices[k]);
        __m128 position = decodePositionV(vu, top, k, bones, program.rawFloats);
        // The position as floats, for the scalar helpers.
        float p[4];
        _mm_storeu_ps(p, position);
        if (wave || swell)
        {
            if (wave)
                wave->xy(p[0], p[1]);
            if (swell)
            {
                float n[4];
                _mm_storeu_ps(n, decodeNormalV(vu, top, k, normalBones, program.rawFloats));
                swell->push(p, n);
            }
            position = _mm_loadu_ps(p);
        }
        // x, y, z, and u written over just after.
        _mm_storeu_ps(v, position);
        const __m128 uv = program.rawFloats ? quadV(vu, uvs + k) : _mm_mul_ps(itof15V(vu, uvs + k), uvScale);
        _mm_storel_pi(reinterpret_cast<__m64 *>(v + 3), uv);
        float &u = v[3], &vv = v[4];
        __m128 color = perVertex ? _mm_mul_ps(_mm_mul_ps(base, itof15V(vu, colors + k)), times256) : base;
        if (program.rawColor)
            color = quadV(vu, colors + k);
        if (beam)
            beam->uv(p, u, vv);
        if (program.white)
            color = _mm_blend_ps(_mm_set1_ps(128.0f), color, 8);
        if (normals)
        {
            const __m128 normalV = decodeNormalV(vu, top, k, normalBones, program.rawFloats);
            float normal[4];
            _mm_storeu_ps(normal, normalV);
            if (lit)
            {
                const __m128 c = lights->shadeV(normalV);
                color = c;
                if (pointLit)
                {
                    float rgba[4];
                    _mm_storeu_ps(rgba, c);
                    points->add(p, normal, rgba);
                    color = _mm_loadu_ps(rgba);
                }
                if (program.color == Color::LitPointVertex)
                {
                    // UNVERIFIED (no recording holds it): readVerticesScalar's
                    // lines as they are.
                    float rgba[4];
                    _mm_storeu_ps(rgba, color);
                    const float sign = (vu.half(87, 1) & 0x100u) ? -1.0f : 1.0f;
                    float out[3];
                    for (uint32_t i = 0; i < 3u; ++i)
                    {
                        const float cv = itof15(vu.word(colors + k, i)) * 256.0f;
                        out[i] = std::fmax((rgba[i] * cv) * sign, (rgba[i] + cv * 128.0f) * -sign);
                    }
                    color = _mm_setr_ps(out[0], out[1], out[2], rgba[3] * (itof15(vu.word(colors + k, 3)) * 256.0f));
                }
                if (program.color == Color::LitVertex)
                {
                    color = _mm_mul_ps(c, _mm_mul_ps(itof15V(vu, colors + k), times256));
                }
            }
            if (sphere)
                sphere->uv(normal, u, vv);
            if (reflection)
                reflection->uv(p, normal, u, vv);
            if (ramp)
                ramp->uv(normal, u, vv);
        }
        _mm_storeu_ps(v + 5, color);
    }
}
#endif

// RG_VU1_SIMD_CHECK: the four-lane copies (readVertices, widenBoundsV,
// fillDepthV) checked against the scalar ones they replaced, on every chunk;
// counted in the [vu1native] line ("simd check").
bool simdCheck()
{
    static const bool on = [] {
        const char *v = std::getenv("RG_VU1_SIMD_CHECK");
        return v && std::strcmp(v, "0") != 0;
    }();
    return on;
}

std::atomic<uint64_t> g_simdChecked{0}, g_simdDiffers{0}, g_simdOtherNaN{0};

#if RG_VU1_SIMD
// Bit for bit, or a NaN where the other has a NaN (which NaN an operation
// returns when both operands are NaNs follows the order the compiler gives
// them, free in either copy).
bool sameFloats(const float *a, const float *b, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        if (std::memcmp(a + i, b + i, sizeof(float)) != 0 && !(std::isnan(a[i]) && std::isnan(b[i])))
            return false;
    }
    return true;
}

// One check: the scalar copy's floats (old) against the four-lane copy's;
// counted as the same, the same but for which NaN, or differing.
void noteSimdCheck(const char *what, const char *name, const float *old, const float *now, size_t n, bool sizesMatch = true)
{
    g_simdChecked.fetch_add(1u, std::memory_order_relaxed);
    if (sizesMatch && (n == 0u || std::memcmp(old, now, n * sizeof(float)) == 0))
        return;
    if (sizesMatch && sameFloats(old, now, n))
    {
        g_simdOtherNaN.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
    if (g_simdDiffers.fetch_add(1u, std::memory_order_relaxed) < 8u)
        std::fprintf(stderr, "[vu1native] simd check: %s of %s differs from the scalar copy\n", what, name);
}
#endif

void readChunk(const Program &program, const VuData &vu, uint32_t top, Chunk &chunk)
{
    Vec4 colorBase;
    readHeader(program, vu, top, chunk, colorBase);
#if RG_VU1_SIMD
    readVertices(program, vu, top, colorBase, chunk.mesh.vertices);
    if (simdCheck())
    {
        thread_local std::vector<GSNativeMesh::Vertex> old;
        old.clear();
        readVerticesScalar(program, vu, top, colorBase, old);
        noteSimdCheck("readChunk", program.name, reinterpret_cast<const float *>(old.data()),
                      reinterpret_cast<const float *>(chunk.mesh.vertices.data()), old.size() * 10u,
                      old.size() == chunk.mesh.vertices.size());
    }
#else
    readVerticesScalar(program, vu, top, colorBase, chunk.mesh.vertices);
#endif
}

// The outline C. With TOP.x 19 the chunk's points come in fours: an edge
// (the second and third) and the far vertices of its two triangles (the
// first and fourth); otherwise in twos, the edge alone. Each is transformed
// (quads 68-71) and divided. The edge's vertices carry ADC unless both ends
// are inside the guard band and, in fours, the two triangles face the same
// way on screen (the z of their cross products agree in sign: a
// silhouette). It is drawn as four lines, the edge moved by +-h in x, then
// in y: h = alpha / 2, alpha = clamp(10/9 - w / 360, 0, 1) of its first
// end, which is also its RGBA's (16, 16, 16, alpha * 64). The vertex tag's
// NLOOP is the edge count, also written to quad 1023.x.
uint32_t outlinePoints(const VuData &vu, uint32_t top)
{
    return vu.half(top, 0) == 19u ? 4u : 2u;
}

uint32_t outlineLoopWord(const VuData &vu, uint32_t top)
{
    const float share = outlinePoints(vu, top) == 4u ? 0.25f : 0.5f;
    return static_cast<uint32_t>(gsNativeFtoi(static_cast<float>(vu.half(top, 1)) * share + 32768.0f, 1.0f));
}

void buildOutline(const Program &program, const VuData &vu, uint32_t top,
                  std::vector<std::vector<uint8_t>> &packets)
{
    const uint32_t count = vu.half(top, 1);
    const uint32_t points = outlinePoints(vu, top);
    const uint32_t first = points == 4u ? 1u : 0u; // the edge's first end
    const uint32_t bones = program.decode == Decode::Skinned ? bonesOf(program, vu, top) : 0u;
    packets.clear();
    std::vector<uint8_t> &packet = packets.emplace_back();
    packet.reserve(64u + count / points * 144u);
    putQuad(packet, vu.bytes(0));
    putWords(packet, 1u, 0u, 0u, 0u);
    putWords(packet, vu.half(87, 0), 0u, 27u, 0u);
    uint32_t tag[4];
    std::memcpy(tag, vu.bytes(86), sizeof(tag));
    tag[0] = outlineLoopWord(vu, top);
    putQuad(packet, tag);

    float m[4][4];
    for (uint32_t row = 0; row < 4u; ++row)
    {
        std::memcpy(m[row], vu.bytes(68u + row), sizeof(m[row]));
    }
    // The guard band as A leaves it: 109 = 17 with xy times 16.xy, 110 = 18;
    // a point p is inside when every |p * 109 + 110 * 109| <= 1.
    const Vec4 viewport = vu.quad(16), band = vu.quad(17), offset = vu.quad(18);
    const float bandScale[3] = {band.x * viewport.x, band.y * viewport.y, band.z};
    const float bandOffset[3] = {offset.x * bandScale[0], offset.y * bandScale[1], offset.z * bandScale[2]};
    const float fadeBase = fromBits(0x3f8e38e4u);  // 10/9
    const float fadeSlope = fromBits(0xbb360b61u); // -1/360

    for (uint32_t edge = 0; edge < count / points; ++edge)
    {
        float s[4][3];
        float w1 = 0.0f;
        for (uint32_t j = 0; j < points; ++j)
        {
            float p[3];
            decodePosition(vu, top, edge * points + j, bones, p);
            float clip[4];
            for (int i = 0; i < 4; ++i)
            {
                clip[i] = p[0] * m[0][i] + p[1] * m[1][i] + p[2] * m[2][i] + m[3][i];
            }
            const float q = gsNativeReciprocal(clip[3]);
            for (int i = 0; i < 3; ++i)
            {
                s[j][i] = clip[i] * q;
            }
            if (j == first)
            {
                w1 = clip[3];
            }
        }
        bool outside = false;
        for (uint32_t j = first; j <= first + 1u; ++j)
        {
            for (int i = 0; i < 3; ++i)
            {
                const float g = s[j][i] * bandScale[i] + bandOffset[i];
                outside = outside || g > 1.0f || g < -1.0f;
            }
        }
        bool hidden = outside;
        if (points == 4u)
        {
            const float ax = s[1][0] - s[0][0], ay = s[1][1] - s[0][1];
            const float bx = s[2][0] - s[0][0], by = s[2][1] - s[0][1];
            const float cx = s[2][0] - s[1][0], cy = s[2][1] - s[1][1];
            const float ex = s[3][0] - s[1][0], ey = s[3][1] - s[1][1];
            const float near = ax * by - bx * ay;
            const float far = cx * ey - ex * cy;
            hidden = hidden || near * far < 0.0f;
        }
        const float alpha = std::fmin(std::fmax(fadeSlope * w1 + fadeBase, 0.0f), 1.0f);
        const float h = 0.5f * alpha;
        putWords(packet, 16u, 16u, 16u, static_cast<uint32_t>(gsNativeFtoi(alpha * 64.0f, 1.0f)));
        // MFIR sign-extends ADC's 0x8000 into the word (0xffff8000, an
        // exponent of 255), and adding the offset's 0 clamps that to -Fmax,
        // as the VU does: ADC, and fog 0xff.
        const uint32_t adc = hidden ? 0xff7fffffu : 0u;
        const float dx[8] = {h, h, -h, -h, 0.0f, 0.0f, 0.0f, 0.0f};
        const float dy[8] = {0.0f, 0.0f, 0.0f, 0.0f, -h, -h, h, h};
        for (uint32_t v = 0; v < 8u; ++v)
        {
            const float *end = s[first + (v & 1u)];
            putWords(packet, static_cast<uint32_t>(gsNativeFtoi(end[0] + dx[v], 16.0f)),
                     static_cast<uint32_t>(gsNativeFtoi(end[1] + dy[v], 16.0f)),
                     static_cast<uint32_t>(gsNativeFtoi(end[2] + 0.0f, 16.0f)), adc);
        }
    }
}

// The GIF packet at quad `q` as XGKICK sends it: tags and their data up to
// the one with EOP.
std::vector<uint8_t> gifPacket(const VuData &vu, uint32_t q)
{
    std::vector<uint8_t> packet;
    for (uint32_t tags = 0; tags < 64u; ++tags)
    {
        const uint32_t lo = static_cast<uint32_t>(vu.word(q, 0)), hi = static_cast<uint32_t>(vu.word(q, 1));
        const uint32_t loops = lo & 0x7FFFu, flag = (hi >> 26) & 3u;
        const uint32_t regs = ((hi >> 28) & 0xFu) == 0u ? 16u : (hi >> 28) & 0xFu;
        const uint32_t quads = flag == 0u ? loops * regs : flag == 1u ? (loops * regs + 1u) / 2u : loops;
        for (uint32_t i = 0; i <= quads; ++i)
        {
            putQuad(packet, vu.bytes(q + i));
        }
        q += quads + 1u;
        if (lo & 0x8000u)
        {
            break;
        }
    }
    return packet;
}

// out = rows * v as the VU's ACC sums it: ((r0 v.x + r1 v.y) + r2 v.z) + r3 v.w.
Vec4 transform(const Vec4 rows[4], const Vec4 &v)
{
    const float *r0 = &rows[0].x, *r1 = &rows[1].x, *r2 = &rows[2].x, *r3 = &rows[3].x;
    float out[4];
    for (int i = 0; i < 4; ++i)
    {
        out[i] = r0[i] * v.x + r1[i] * v.y + r2[i] * v.z + r3[i] * v.w;
    }
    return {out[0], out[1], out[2], out[3]};
}

bool clipsOwnW(const Vec4 &v)
{
    const float w = std::fabs(v.w);
    return v.x > w || v.x < -w || v.y > w || v.y < -w || v.z > w || v.z < -w;
}

// The z of OPMULA a, b then OPMSUB b, a: a.x b.y - b.x a.y.
float crossZ(const Vec4 &a, const Vec4 &b)
{
    return a.x * b.y - b.x * a.y;
}

Vec4 sub(const Vec4 &a, const Vec4 &b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z, 0.0f};
}

// The shadow volume C. The chunk's points come in threes, a triangle of
// the caster. Its world normal (quads 60-63 the model matrix) against the
// light (quad 34) must exceed 1e-4, else nothing is drawn. Its corners
// (front) and the same pushed away from the light (back: the model matrix
// times quads 30-33) go through the view (quads 8-11 times 24-27, x and y
// scaled by 16) and, unless any falls outside its own w, through the
// projection (quads 12-15, 12.x by 16.z and 13.y by 16.w) and the divide.
// It draws the volume as five fans of four: three sides, the front cap and
// the back cap, each after the A+D packet at quad 38 if it faces the screen
// (its z cross product is positive), at quad 35 if not (the blend that adds
// or takes away).
void buildShadow(const Program &program, const VuData &vu, uint32_t top,
                 std::vector<std::vector<uint8_t>> &packets)
{
    packets.clear();
    const uint32_t count = vu.half(top, 1);
    const uint32_t bones = program.decode == Decode::Skinned ? bonesOf(program, vu, top) : 0u;
    Vec4 model[4], light[4], view[4], projection[4], away[4], camera[4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        model[i] = vu.quad(60u + i);
        away[i] = vu.quad(30u + i);
        camera[i] = vu.quad(8u + i);
    }
    const Vec4 viewport = vu.quad(16);
    for (uint32_t i = 0; i < 4u; ++i)
    {
        light[i] = transform(away, model[i]);
        view[i] = transform(camera, vu.quad(24u + i));
        view[i].x *= viewport.x;
        view[i].y *= viewport.y;
        projection[i] = vu.quad(12u + i);
    }
    projection[0].x *= viewport.z;
    projection[1].y *= viewport.w;
    const Vec4 toLight = vu.quad(34);
    const float lit = fromBits(0x38d1b717u); // 1e-4

    uint8_t header[4][16];
    const uint32_t prim[4] = {5u, 0u, 0u, 0u};
    const uint32_t prmode[4] = {vu.half(87, 0), 0u, 27u, 0u};
    uint32_t tag[4];
    std::memcpy(tag, vu.bytes(86), sizeof(tag));
    tag[0] = 0x8004u;
    std::memcpy(header[0], vu.bytes(0), 16u);
    std::memcpy(header[1], prim, 16u);
    std::memcpy(header[2], prmode, 16u);
    std::memcpy(header[3], tag, 16u);
    const std::vector<uint8_t> facing = gifPacket(vu, 38), backing = gifPacket(vu, 35);

    for (uint32_t first = 0; first < count; first += 3u)
    {
        Vec4 world[3], pushed[3];
        for (uint32_t j = 0; j < 3u; ++j)
        {
            float p[3];
            decodePosition(vu, top, first + j, bones, p);
            const Vec4 point{p[0], p[1], p[2], 1.0f};
            world[j] = transform(model, point);
            pushed[j] = transform(light, point);
        }
        const Vec4 a = sub(world[1], world[0]), b = sub(world[2], world[0]);
        const float nx = a.y * b.z - b.y * a.z, ny = a.z * b.x - b.z * a.x, nz = a.x * b.y - b.x * a.y;
        if (!(toLight.x * nx + toLight.y * ny + toLight.z * nz > lit))
        {
            continue;
        }
        Vec4 corners[6];
        bool outside = false;
        for (uint32_t j = 0; j < 3u; ++j)
        {
            corners[j] = transform(view, world[j]);
            corners[3u + j] = transform(view, pushed[j]);
        }
        for (const Vec4 &corner : corners)
        {
            outside = outside || clipsOwnW(corner);
        }
        if (outside)
        {
            continue;
        }
        Vec4 screen[6];
        uint32_t fixed[6][4];
        for (uint32_t j = 0; j < 6u; ++j)
        {
            Vec4 &s = screen[j] = transform(projection, corners[j]);
            const float q = gsNativeReciprocal(s.w);
            s.x *= q;
            s.y *= q;
            s.z *= q;
            const float lanes[4] = {s.x, s.y, s.z, s.w};
            for (int i = 0; i < 4; ++i)
            {
                fixed[j][i] = static_cast<uint32_t>(gsNativeFtoi(lanes[i], 16.0f));
            }
        }
        // The fans: front 0-2, back 3-5, and the corners each takes, and
        // the two edges whose cross product says which way it faces.
        constexpr uint8_t kFans[5][4] = {{0, 3, 4, 1}, {1, 4, 5, 2}, {2, 5, 3, 0}, {0, 1, 2, 2}, {5, 4, 3, 3}};
        constexpr uint8_t kFacing[5][3] = {{0, 3, 4}, {1, 4, 5}, {2, 5, 3}, {0, 1, 2}, {5, 4, 3}};
        for (uint32_t f = 0; f < 5u; ++f)
        {
            const Vec4 &origin = screen[kFacing[f][0]];
            const float z = crossZ(sub(screen[kFacing[f][1]], origin), sub(screen[kFacing[f][2]], origin)) * 1.0f;
            packets.push_back(z > 0.0f ? facing : backing);
            std::vector<uint8_t> &fan = packets.emplace_back();
            fan.reserve(128u);
            for (const auto &quad : header)
            {
                putQuad(fan, quad);
            }
            for (uint32_t v = 0; v < 4u; ++v)
            {
                putQuad(fan, fixed[kFans[f][v]]);
            }
        }
    }
}

// The base piece (12ad73d2), run by an MSCAL at 0x000 before each object's
// chunks: it kicks the object's state packet at quad 19, then leaves in VU1
// memory what the strip programs read. With M the model rows (quads 60-63)
// and W = quads 24-27 times each: 68-71 = quads 4-7 times W (to the GS
// window), 72-75 = quads 8-11 times W (to clip space); 64-66 = the model
// rows 60-62 normalized (ERLENG: 1 / sqrt(x x + y y + z z), as the
// runtime's EFU has it), their w kept; 100-102 = the lights (quads 30-32)
// times those; 111.z = 1, or -1 when the model rows' determinant is
// negative (the winding of the strips' backface test).
void runBase(uint8_t *data, std::vector<std::vector<uint8_t>> *packets)
{
    const VuData vu(data);
    if (packets)
    {
        packets->push_back(gifPacket(vu, 19));
    }
    const auto store = [data](uint32_t q, const Vec4 &v) { std::memcpy(data + q * 16u, &v, 16u); };
    Vec4 model[4], view[4], window[4], clip[4], lights[3];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        model[i] = vu.quad(60u + i);
        view[i] = vu.quad(24u + i);
        window[i] = vu.quad(4u + i);
        clip[i] = vu.quad(8u + i);
    }
    for (uint32_t i = 0; i < 3u; ++i)
    {
        lights[i] = vu.quad(30u + i);
    }
    const Vec4 &r0 = model[0], &r1 = model[1], &r2 = model[2];
    const float cx = r0.y * r1.z - r1.y * r0.z, cy = r0.z * r1.x - r1.z * r0.x, cz = r0.x * r1.y - r1.x * r0.y;
    const float determinant = cx * r2.x + cy * r2.y + cz * r2.z;
    for (uint32_t i = 0; i < 4u; ++i)
    {
        const Vec4 w = transform(view, model[i]);
        store(68u + i, transform(window, w));
        store(72u + i, transform(clip, w));
    }
    for (uint32_t i = 0; i < 3u; ++i)
    {
        const Vec4 &r = model[i];
        const float length = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
        const float scale = length != 0.0f ? 1.0f / length : length;
        const Vec4 unit{r.x * scale, r.y * scale, r.z * scale, r.w};
        store(64u + i, unit);
        const Vec4 v{unit.x, unit.y, unit.z, 0.0f};
        Vec4 light;
        float *out = &light.x;
        const float *l0 = &lights[0].x, *l1 = &lights[1].x, *l2 = &lights[2].x;
        for (int lane = 0; lane < 4; ++lane)
        {
            out[lane] = l0[lane] * v.x + l1[lane] * v.y + l2[lane] * v.z;
        }
        store(100u + i, light);
    }
    const float sign = determinant < 0.0f ? -1.0f : 1.0f;
    std::memcpy(data + 111u * 16u + 8u, &sign, 4u);
}

// The particle D (8ecadb3a). Per particle: a position (two quads: xyz, then
// x and y scales and an angle), a color (floats, times 128, within 0-128),
// two corner offsets and two UVs (xy of two quads each). The quad faces the
// eye (quad 28): its axes are e x (0, 1, 0) and e x that, normalized (e
// from the particle to the eye), scaled, and turned by the angle, whose
// cosine and sine come from a polynomial in a triangle wave of the angle /
// 2 pi. Its corners (offset x, offset y) go through the window matrix
// (quads 12-15 times 8-11 times 24-27) and the divide, and through clip
// space (8-11 times 24-27, x and y times 16.xy): one corner outside its w
// sets ADC on all four, else the XYZF2 word w is 0x7fff (fog 0xff). Out:
// the FOGCOL packet, then the header and per particle PRIM 4 (its low word
// only: the rest of the quad is the buffer's) and four vertices of ST,
// RGBA, XYZF2.
float particleCosine(float angle)
{
    const float p = std::fabs(angle) * fromBits(0xbe22f987u); // -1 / 2 pi
    const float magic = fromBits(0x4b400000u);               // 1.5 * 2^23
    const float fraction = ((p - magic) + magic) - p;
    const float t = std::fabs(fraction - 0.5f) - 0.25f;
    const float t2 = t * t, t4 = t2 * t2, t8 = t4 * t4;
    const float a3 = t * fromBits(0xc2255de0u) * t2;
    const float a7 = t * fromBits(0xc2992661u) * t2 * t4;
    const float a5 = t * fromBits(0x42a33457u) * t4;
    const float a1 = t * fromBits(0x40c90fdau);
    const float a9 = t * fromBits(0x421ed7b7u) * t8;
    return a3 + a7 + a5 + a1 + a9;
}

// 1 / sqrt(|x|), as the runtime's RSQRT gives it (the most float at 0).
float vuReciprocalRoot(float x)
{
    const float root = std::sqrt(std::fabs(x));
    return root != 0.0f ? 1.0f / root : std::numeric_limits<float>::max();
}

// 1 / x, as the runtime's DIV gives it.
float vuReciprocal(float x)
{
    return gsNativeReciprocal(x);
}

void buildParticles(const VuData &vu, uint32_t top, std::vector<std::vector<uint8_t>> &packets)
{
    packets.clear();
    std::vector<uint8_t> &fog = packets.emplace_back();
    uint32_t fogTag[4];
    std::memcpy(fogTag, vu.bytes(19), sizeof(fogTag));
    putWords(fog, 0x8001u, fogTag[1], fogTag[2], fogTag[3]);
    putQuad(fog, vu.bytes(41));
    if (vu.half(87, 1) & 0x10u)
    {
        std::memset(fog.data() + 16u, 0, 4u);
    }

    const uint32_t count = vu.half(top, 1);
    const uint32_t positions = top + 2u;
    const uint32_t offsets = positions + vu.half(top, 3);
    const uint32_t uvs = positions + vu.half(top + 1u, 0);
    const uint32_t colors = positions + vu.half(top + 1u, 1);
    // Where A puts the output (TOP + 76.x), the vertices 4 quads on.
    const uint32_t output = top + vu.half(76, 0) + 4u;
    std::vector<uint8_t> &packet = packets.emplace_back();
    packet.reserve(64u + count * 208u);
    putQuad(packet, vu.bytes(0));
    putWords(packet, 4u, 0u, 0u, 0u);
    putWords(packet, vu.half(87, 0), 0u, 27u, 0u);
    uint32_t tag[4];
    std::memcpy(tag, vu.bytes(86), sizeof(tag));
    tag[0] = vu.half(top, 2);
    putQuad(packet, tag);

    Vec4 camera[4], window[4], clip[4], model[4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        camera[i] = vu.quad(8u + i);
        model[i] = vu.quad(60u + i);
    }
    for (uint32_t i = 0; i < 4u; ++i)
    {
        window[i] = vu.quad(12u + i);
    }
    const Vec4 viewport = vu.quad(16);
    Vec4 rows[4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        clip[i] = transform(camera, vu.quad(24u + i));
        rows[i] = transform(window, clip[i]);
        clip[i].x *= viewport.x;
        clip[i].y *= viewport.y;
    }
    const Vec4 eye = vu.quad(28);
    const float halfPi = fromBits(0x3fc90fd8u);

    for (uint32_t i = 0; i < count; ++i)
    {
        const Vec4 p = vu.quad(positions + 2u * i), shape = vu.quad(positions + 2u * i + 1u);
        const Vec4 world = transform(model, {p.x, p.y, p.z, 1.0f});
        const float ex = eye.x - world.x, ey = eye.y - world.y, ez = eye.z - world.z;
        const float rx = 0.0f + ez, ry = 0.0f, rz = 0.0f - ex;
        const float rr = rx * rx + ry * ry + rz * rz;
        const float ux = ey * rz - ry * ez, uy = ez * rx - rz * ex, uz = ex * ry - rx * ey;
        const float uu = ux * ux + uy * uy + uz * uz;
        const float rq = vuReciprocalRoot(rr), uq = vuReciprocalRoot(uu);
        const float rs[3] = {rx * rq * shape.x, ry * rq * shape.x, rz * rq * shape.x};
        const float us[3] = {ux * uq * shape.y, uy * uq * shape.y, uz * uq * shape.y};
        const float c = 0.0f - particleCosine(shape.z - halfPi), s = particleCosine(shape.z);
        float a[3], b[3];
        for (int l = 0; l < 3; ++l)
        {
            a[l] = rs[l] * s - us[l] * c;
            b[l] = rs[l] * c + us[l] * s;
        }
        const Vec4 o0 = vu.quad(offsets + 2u * i), o1 = vu.quad(offsets + 2u * i + 1u);
        const Vec4 uv0 = vu.quad(uvs + 2u * i), uv1 = vu.quad(uvs + 2u * i + 1u);
        const float corners[4][2] = {{o0.x, o0.y}, {o1.x, o0.y}, {o0.x, o1.y}, {o1.x, o1.y}};
        const float texels[4][2] = {{uv0.x, uv0.y}, {uv1.x, uv0.y}, {uv0.x, uv1.y}, {uv1.x, uv1.y}};

        const Vec4 color = vu.quad(colors + i);
        const float lanes[4] = {color.x, color.y, color.z, color.w};
        uint32_t rgba[4];
        for (int l = 0; l < 4; ++l)
        {
            rgba[l] = static_cast<uint32_t>(
                gsNativeFtoi(std::fmax(std::fmin(lanes[l] * 128.0f, 128.0f), 0.0f), 1.0f));
        }
        uint32_t st[4][4], xyz[4][4];
        bool outside = false;
        for (uint32_t v = 0; v < 4u; ++v)
        {
            float k[3];
            for (int l = 0; l < 3; ++l)
            {
                k[l] = b[l] * corners[v][1] + (&world.x)[l] + a[l] * corners[v][0];
            }
            const Vec4 corner{k[0], k[1], k[2], 1.0f};
            const Vec4 screen = transform(rows, corner);
            outside = outside || clipsOwnW(transform(clip, corner));
            const float q = vuReciprocal(screen.w);
            const float stq[4] = {texels[v][0] * q, texels[v][1] * q, 1.0f * q, 1.0f * q};
            std::memcpy(st[v], stq, sizeof(stq));
            xyz[v][0] = static_cast<uint32_t>(gsNativeFtoi(screen.x * q, 16.0f));
            xyz[v][1] = static_cast<uint32_t>(gsNativeFtoi(screen.y * q, 16.0f));
            xyz[v][2] = static_cast<uint32_t>(gsNativeFtoi(screen.z * q, 16.0f));
        }
        const uint32_t adc = outside ? 0x8000u : 0x7fffu;
        // PRIM: ISW writes the low word only; the rest is what the buffer held.
        uint32_t prim[4];
        std::memcpy(prim, vu.bytes(output + 13u * i), sizeof(prim));
        prim[0] = 4u;
        putQuad(packet, prim);
        for (uint32_t v = 0; v < 4u; ++v)
        {
            xyz[v][3] = adc;
            putQuad(packet, st[v]);
            putQuad(packet, rgba);
            putQuad(packet, xyz[v]);
        }
    }
}

// The projected texture program. F: each vertex's UV is its position through
// quads 30-33 times the model rows (60-63; x, y and w lanes), divided by w,
// and its color (128, 128, 128, 82.w * 81.w * 128), unclamped. C, a strip
// D of its own: the transform (68-71), the divide, z times 87.z at most 1.y,
// fog; vertex j's ADC from the guard band of j and of the two before it
// (the origin before the first; the earlier two tested with their scaled
// z), and the triangle's facing, skipped when cross * winding > 0. The
// XYZF2 word w is then its low half with ADC: the fog's for every vertex
// but the first, whose low half is what the buffer held.
void buildProjector(const Program &program, const VuData &vu, uint32_t top,
                    std::vector<std::vector<uint8_t>> &packets)
{
    Chunk chunk;
    readChunk(program, vu, top, chunk);
    packets.clear();
    packets.push_back(std::move(chunk.fog));
    std::vector<uint8_t> &packet = packets.emplace_back();
    const uint32_t count = vu.half(top, 1);
    packet.reserve(64u + count * 48u);
    for (const auto &quad : chunk.header)
    {
        putQuad(packet, quad);
    }
    Vec4 model[4], projector[4], window[4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        model[i] = vu.quad(60u + i);
        projector[i] = vu.quad(30u + i);
        window[i] = vu.quad(68u + i);
    }
    Vec4 texture[4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        texture[i] = transform(projector, model[i]);
    }
    const uint32_t rgba[4] = {128u, 128u, 128u,
                              static_cast<uint32_t>(gsNativeFtoi(vu.quad(82).w * vu.quad(81).w * 128.0f, 1.0f))};
    const Vec4 fog = vu.quad(40), viewport = vu.quad(16), band = vu.quad(17), offset = vu.quad(18);
    const float bandScale[3] = {band.x * viewport.x, band.y * viewport.y, band.z};
    const float bandOffset[3] = {offset.x * bandScale[0], offset.y * bandScale[1], offset.z * bandScale[2]};
    const auto outside = [&](const float p[3]) {
        bool out = false;
        for (int i = 0; i < 3; ++i)
        {
            const float g = p[i] * bandScale[i] + bandOffset[i];
            out = out || g > 1.0f || g < -1.0f;
        }
        return out;
    };
    float winding = vu.quad(111).z * ((vu.half(87, 1) & 0x1000u) ? -1.0f : 1.0f);
    const float depthScale = vu.quad(87).z, depthMax = vu.quad(1).y;
    const uint32_t output = top + vu.half(76, 0) + 4u;
    const uint32_t bones = program.decode == Decode::Skinned ? bonesOf(program, vu, top) : 0u;
    // The two vertices before (scaled z), and whether each is outside.
    float before[2][3] = {};
    bool outBefore[2] = {outside(before[0]), outside(before[1])};
    // A triangle list goes through C's own path: each triangle judged once,
    // at its last vertex, from its three vertices' guard band (each with its
    // z unscaled) and its facing with the first triangle's sign throughout;
    // only that vertex's XYZF2 word w is cut to its low half and ADC.
    const bool list = (vu.half(top, 0) & 7u) == 3u;
    bool rawBefore[2] = {false, false};
    for (uint32_t j = 0; j < count; ++j)
    {
        float position[3];
        decodePosition(vu, top, j, bones, position);
        const Vec4 point{position[0], position[1], position[2], 1.0f};
        const Vec4 t = transform(texture, point);
        const float tq = vuReciprocal(t.w);
        const float u = t.x * tq, v = t.y * tq;
        const Vec4 c = transform(window, point);
        const float q = vuReciprocal(c.w);
        const float raw[3] = {c.x * q, c.y * q, c.z * q};
        const float scaled[3] = {raw[0], raw[1], std::fmin(raw[2] * depthScale, depthMax)};
        const float f = std::fmax(std::fmin(fog.x * 1.0f + fog.w * c.w, fog.y), fog.z);
        const float ax = before[1][0] - before[0][0], ay = before[1][1] - before[0][1];
        const float bx = scaled[0] - before[1][0], by = scaled[1] - before[1][1];
        if (j != 0u && !list)
        {
            winding = 0.0f - winding;
        }
        const float facing = (ax * by - bx * ay) * winding;
        const bool rawOut = outside(raw);
        const uint32_t fogWord = static_cast<uint32_t>(gsNativeFtoi(f, 16.0f));
        uint32_t w;
        if (list)
        {
            const bool hidden = j % 3u == 2u && (rawOut || rawBefore[0] || rawBefore[1] || facing > 0.0f);
            w = j % 3u != 2u ? fogWord : (fogWord & 0xFFFFu) | (hidden ? 0x8000u : 0u);
        }
        else
        {
            const bool hidden = rawOut || outBefore[0] || outBefore[1] || facing > 0.0f;
            const uint32_t low = j == 0u ? static_cast<uint32_t>(vu.word(output + 2u, 3)) : fogWord;
            w = (low & 0xFFFFu) | (hidden ? 0x8000u : 0u);
        }
        const float stq[4] = {u * q, v * q, 1.0f * q, 0.0f};
        putQuad(packet, stq);
        putQuad(packet, rgba);
        putWords(packet, static_cast<uint32_t>(gsNativeFtoi(scaled[0], 16.0f)),
                 static_cast<uint32_t>(gsNativeFtoi(scaled[1], 16.0f)),
                 static_cast<uint32_t>(gsNativeFtoi(scaled[2], 16.0f)), w);
        rawBefore[0] = rawBefore[1];
        rawBefore[1] = rawOut;
        std::memcpy(before[0], before[1], sizeof(before[0]));
        std::memcpy(before[1], scaled, sizeof(scaled));
        outBefore[0] = outBefore[1];
        outBefore[1] = outside(scaled);
    }
}

// The projected texture's chunk as a mesh (buildProjector's arithmetic, for
// the GPU): the UV the position through the projector, divided by its w,
// per vertex (the shader then interpolates it as ST / Q, as the GS does the
// program's ST), the color (128, 128, 128, 82.w * 81.w * 128), the guard
// band and the facing as C tests them. C flips its sign before judging each
// vertex and gsNativeMeshSkips after, so at every triangle the mesh's sign is
// the opposite of C's: the header holds C's starting sign negated, as
// readChunk's does for D (a triangle list, which C judges with the starting
// sign throughout, takes -winding there, so it agrees too).
void projectorMesh(const Program &program, const VuData &vu, uint32_t top, GSNativeMesh &mesh)
{
    Vec4 projector[4], texture[4];
    for (uint32_t i = 0; i < 4u; ++i)
    {
        projector[i] = vu.quad(30u + i);
    }
    for (uint32_t i = 0; i < 4u; ++i)
    {
        texture[i] = transform(projector, vu.quad(60u + i));
    }
    GSNativeMesh::Header &h = mesh.header;
    h.guardBand = 1u;
    h.backface = 1u;
    h.winding = vu.quad(111).z * ((vu.half(87, 1) & 0x1000u) ? 1.0f : -1.0f);
    h.depthScale = vu.quad(87).z;
    h.depthMax = vu.quad(1).y;
    for (float &c : h.colorMax)
    {
        c = 255.0f;
    }
    const float alpha = static_cast<float>(gsNativeFtoi(vu.quad(82).w * vu.quad(81).w * 128.0f, 1.0f));
    const uint32_t count = vu.half(top, 1);
    const uint32_t bones = program.decode == Decode::Skinned ? bonesOf(program, vu, top) : 0u;
    mesh.vertices.resize(count);
    for (uint32_t j = 0; j < count; ++j)
    {
        float position[3];
        decodePosition(vu, top, j, bones, position);
        const Vec4 t = transform(texture, Vec4{position[0], position[1], position[2], 1.0f});
        const float tq = vuReciprocal(t.w);
        GSNativeMesh::Vertex &v = mesh.vertices[j];
        v.x = position[0];
        v.y = position[1];
        v.z = position[2];
        v.u = t.x * tq;
        v.v = t.y * tq;
        v.r = v.g = v.b = 128.0f;
        v.a = alpha;
    }
}

// The overlay B (6e42dac6), run by its own MSCAL: screen sprites over the
// bounds the last depth-and-bounds program left in quads 98 and 99, one
// pixel wider each way, within the rectangle of quads 140 and 141, in
// columns of 32 pixels. Each column is the GIF tag of quad 144 (two
// sprites' UV, XYZF2: the corners plus quad 142, plus 143.xy) in one of two
// buffers, 145 and 165, kicked in turn; then 144, made an empty EOP tag, is
// kicked to end. Nothing is kicked when the box is empty. It runs on `data`
// as the VU1 would, leaving what it leaves there, and appends its packets
// to `packets` if given.
void runOverlay(uint8_t *data, std::vector<std::vector<uint8_t>> *packets)
{
    const VuData vu(data);
    const auto store = [data](uint32_t q, const void *bytes) { std::memcpy(data + q * 16u, bytes, 16u); };
    std::memcpy(data + 145u * 16u, data + 144u * 16u, 16u);
    std::memcpy(data + 165u * 16u, data + 144u * 16u, 16u);
    const uint32_t end = 0x8000u;
    std::memcpy(data + 144u * 16u, &end, 4u);

    const Vec4 lo = vu.quad(98), hi = vu.quad(99), rectLo = vu.quad(140), rectHi = vu.quad(141);
    const Vec4 a{std::fmax(rectLo.x, lo.x - 1.0f), std::fmax(rectLo.y, lo.y - 1.0f), std::fmax(rectLo.z, lo.z), 0.0f};
    const Vec4 b{std::fmin(rectHi.x, hi.x + 1.0f), std::fmin(rectHi.y, hi.y + 1.0f), std::fmin(rectHi.z, hi.z), 0.0f};
    if (b.x - a.x < 0.0f || b.y - a.y < 0.0f)
    {
        return;
    }
    const Vec4 offset = vu.quad(142);
    const Vec4 xyOffset{vu.quad(143).x, vu.quad(143).y, 0.0f, 0.0f};
    float left = (b.x - a.x) - 1.0f;
    Vec4 from = a;
    uint32_t tag = 145u, other = 165u;
    for (;;)
    {
        const Vec4 to{std::fmin(from.x + 32.0f, b.x), b.y, b.z, b.w};
        const Vec4 corners[4] = {{from.x + offset.x, from.y + offset.y, from.z + offset.z, from.w + offset.w},
                                 {from.x + xyOffset.x, from.y + xyOffset.y, from.z + xyOffset.z, from.w + xyOffset.w},
                                 {to.x + offset.x, to.y + offset.y, to.z + offset.z, to.w + offset.w},
                                 {to.x + xyOffset.x, to.y + xyOffset.y, to.z + xyOffset.z, to.w + xyOffset.w}};
        for (uint32_t i = 0; i < 4u; ++i)
        {
            const uint32_t fixed[4] = {static_cast<uint32_t>(gsNativeFtoi(corners[i].x, 16.0f)),
                                       static_cast<uint32_t>(gsNativeFtoi(corners[i].y, 16.0f)),
                                       static_cast<uint32_t>(gsNativeFtoi(corners[i].z, 16.0f)),
                                       static_cast<uint32_t>(gsNativeFtoi(corners[i].w, 16.0f))};
            store(tag + 1u + i, fixed);
        }
        if (packets)
        {
            packets->push_back(gifPacket(vu, tag));
        }
        left -= 32.0f;
        from.x += 32.0f;
        std::swap(tag, other);
        if (left < 0.0f)
        {
            break;
        }
    }
    if (packets)
    {
        packets->push_back(gifPacket(vu, 144));
    }
}

} // namespace

const Program *identify(const uint8_t *code, uint32_t startPC)
{
    if (startPC == kBaseEntry && matches(code, kBase))
    {
        Program shape{nullptr, Cull::None, Color::Material, false, Decode::Plain, 0, Kind::Base};
        return intern(shape);
    }
    if (startPC == kOverlayEntry && matches(code, kOverlayB))
    {
        Program shape{nullptr, Cull::None, Color::Material, false, Decode::Plain, 0, Kind::Overlay};
        return intern(shape);
    }
    if (startPC != kEntry)
    {
        return nullptr;
    }
    if (matches(code, kProjectorA) && matches(code, kProjectorF) && matches(code, kProjectorC))
    {
        const DecodePiece *decode = present(code, kDecodes, &DecodePiece::b);
        if (!decode)
        {
            return nullptr;
        }
        Program shape{nullptr, Cull::GuardBandAndBackface, Color::Material, false, decode->decode,
                      decode->maxBones, Kind::Projector};
        return intern(shape);
    }
    if (matches(code, kParticleA) && matches(code, kParticleD))
    {
        Program shape{nullptr, Cull::None, Color::Material, false, Decode::Plain, 0, Kind::Particles};
        return intern(shape);
    }
    // The programs whose C draws by itself, by their A and C.
    constexpr struct
    {
        const Piece &a;
        const Piece &c;
        Kind kind;
    } kOwnDrawing[] = {{kOutlineA, kOutlineC, Kind::Outline}, {kShadowA, kShadowC, Kind::Shadow}};
    for (const auto &own : kOwnDrawing)
    {
        if (matches(code, own.a))
        {
            const DecodePiece *decode = present(code, kDecodes, &DecodePiece::b);
            if (!decode || decode->raw || !matches(code, own.c))
            {
                return nullptr;
            }
            Program shape{nullptr, Cull::None, Color::Material, false, decode->decode, decode->maxBones, own.kind};
            return intern(shape);
        }
    }
    const bool beam = matches(code, kBeamA);
    if (beam)
    {
        if (!matches(code, kBeamE))
        {
            return nullptr;
        }
    }
    else
    {
        for (const Piece &piece : kCommon)
        {
            if (!matches(code, piece))
            {
                return nullptr;
            }
        }
    }
    const DecodePiece *decode = present(code, kDecodes, &DecodePiece::b);
    const ColorPiece *color = present(code, kColors, &ColorPiece::c);
    const Finish *finish = present(code, kFinishes, &Finish::d);
    const UvPiece *uv = present(code, kUvs, &UvPiece::f);
    if (!decode || !color || !finish || !uv)
    {
        return nullptr;
    }
    if (uv->uv == Uv::Swell && color->color != Color::Material)
        return nullptr;
    // The beam's pieces go together (its F and D read and write what the
    // others do not).
    if (beam != (uv->uv == Uv::Beam) || beam != finish->white)
    {
        return nullptr;
    }
    Program shape{nullptr,          finish->cull,     color->color, finish->depthBounds,
                  decode->decode,   decode->maxBones, Kind::Strip,  uv->uv, finish->bounds, finish->affine, finish->white, decode->raw, decode->skinNormals,
                  finish->rawColor};
    return intern(shape);
}

std::string describePieces(const uint8_t *code, uint32_t startPC)
{
    if (const Program *program = identify(code, startPC); program && program->kind != Kind::Strip)
    {
        return std::string("all: ") + program->name;
    }
    if (startPC != kEntry)
    {
        return "-";
    }
    std::string out;
    for (size_t i = 0; i < std::size(kCommon); ++i)
    {
        out += matches(code, kCommon[i]) ? kCommonNames[i] : matches(code, kBeamA) ? "A:beam" : "-";
        out += ' ';
    }
    const DecodePiece *decode = present(code, kDecodes, &DecodePiece::b);
    out += !decode                             ? "B:? "
           : decode->decode == Decode::Skinned ? "B:skinned "
                                               : "B:plain ";
    const UvPiece *uv = present(code, kUvs, &UvPiece::f);
    out += !uv ? "F:? " : uv->uv == Uv::SphereMap ? "F:sphere map " : uv->uv == Uv::Wave ? "F:wave " : uv->uv == Uv::Reflect ? "F:reflection " : uv->uv == Uv::Ramp ? "F:ramp " : uv->uv == Uv::Beam ? "F:beam " : uv->uv == Uv::Swell ? "F:swell " : "F:scroll ";
    const char *color = "C:?";
    for (const ColorPiece &candidate : kColors)
    {
        if (matches(code, candidate.c))
        {
            color = candidate.color == Color::PerVertex   ? "C:vertex colors"
                    : candidate.color == Color::Lit       ? "C:lit"
                    : candidate.color == Color::LitVertex ? "C:lit vertex colors"
                    : candidate.color == Color::LitPoint ? "C:lit, point lights"
                    : candidate.color == Color::LitPointVertex ? "C:lit, point lights, vertex colors"
                                                          : "C:one color";
        }
    }
    const char *finish = "D:?";
    for (const Finish &candidate : kFinishes)
    {
        if (matches(code, candidate.d))
        {
            finish = candidate.rawColor ? "D:guard band and backfaces, float colors"
                     : candidate.white ? "D:guard band, depth, white"
                     : !candidate.bounds ? "D:guard band, depth"
                     : candidate.depthBounds && candidate.cull == Cull::GuardBandAndBackface
                         ? "D:guard band and backfaces, depth and bounds"
                     : candidate.depthBounds && candidate.cull == Cull::GuardBand ? "D:guard band, depth and bounds"
                     : candidate.depthBounds                        ? "D:depth and bounds"
                     : candidate.cull == Cull::GuardBandAndBackface ? "D:guard band and backfaces"
                     : candidate.cull == Cull::GuardBand            ? "D:guard band"
                                                                    : "D:no culling";
        }
    }
    return out + color + " " + finish;
}

const char *declineChunk(const Program &program, const uint8_t *data, uint32_t top, bool clips)
{
    const VuData vu(data);
    // Only a mesh carries the planes: a program buildMesh sends as packets
    // (the affine D, the float-colour D) would go out unclipped.
    clips = clips && hasMesh(program);
    if (program.kind == Kind::Overlay || program.kind == Kind::Base)
        return nullptr;
    if (program.decode == Decode::Plain && vu.half(76, 2) != 0u)
        return "quad 76.z set (an entry into B other than its first)";
    if (program.decode == Decode::Skinned && bonesOf(program, vu, top) == 0u)
        return "an entry into the skinning B not read";
    if (program.kind == Kind::Outline)
    {
        const uint32_t count = vu.half(top, 1);
        if (count == 0u || count % outlinePoints(vu, top) != 0u)
            return "an outline chunk not of whole edges";
        return nullptr;
    }
    if (program.kind == Kind::Shadow)
    {
        const uint32_t count = vu.half(top, 1);
        if (count == 0u || count % 3u != 0u)
            return "a shadow chunk not of whole triangles";
        return nullptr;
    }
    if (program.kind == Kind::Particles)
        return vu.half(top, 1) == 0u ? "no particles" : nullptr;
    if (program.kind == Kind::Projector)
    {
        if ((vu.half(81, 0) & 2u) && !clips)
            return "clipping (slot E)";
        // C's list path loops until it has written exactly the count's
        // vertices.
        if ((vu.half(top, 0) & 7u) == 3u && vu.half(top, 1) % 3u != 0u)
            return "triangle list not of whole triangles (C's own path)";
        return vu.half(top, 1) == 0u ? "no vertices" : nullptr;
    }
    if ((vu.half(81, 0) & 2u) && !clips && program.uv != Uv::Beam)
        return "clipping (slot E)";
    // PRIM from the chunk header. Only the backface pieces read it, with a
    // path of their own for triangle lists (a triangle at a time, its ADC on
    // its last vertex, the facing sign not alternating), which loops until
    // it has written exactly the count's vertices: another count would run
    // past the end. The others run lists through their strip code, whose
    // ADC window of three vertices lands on each triangle.
    const uint32_t primType = vu.half(top, 0) & 7u;
    if (primType == 3u && program.cull == Cull::GuardBandAndBackface &&
        (vu.half(top, 1) == 0u || vu.half(top, 1) % 3u != 0u))
        return "triangle list not of whole triangles (D's own path)";
    if (primType != 3u && primType != 4u)
        return "neither strip nor triangle list";
    const uint32_t flags = vu.half(87, 1);
    if ((flags & 0x100u) && (program.color == Color::PerVertex || program.color == Color::LitVertex))
        return "quad 87.y & 0x100 (C's other loop)";
    // The reflection's loop reads three vertices before it first looks at the
    // count.
    if (program.uv == Uv::Reflect && vu.half(top, 1) < 3u)
        return "reflection over fewer than three vertices (slot F)";
    if (program.uv == Uv::Swell && vu.half(top, 1) < 2u)
        return "swell over fewer than two vertices (slot F)";
    if (program.uv == Uv::Beam && vu.half(top, 1) < 4u)
        return "beam over fewer than four vertices (slot F)";
    if (program.uv == Uv::Plain && (vu.quad(88).x != 0.0f || vu.quad(88).y != 0.0f))
        return "scrolling UVs (slot F)";
    return nullptr;
}

namespace
{

// The bounds a depth-and-bounds chunk leaves: quads 98 and 99 as they were,
// widened lane by lane by each vertex's projected x, y, z and fog.
void boundsAfter(const Program &program, const uint8_t *data, uint32_t top, Vec4 &least, Vec4 &most)
{
    const VuData vu(data);
    least = vu.quad(98);
    most = vu.quad(99);
    Chunk chunk;
    readChunk(program, vu, top, chunk);
    for (const GSNativeMesh::Vertex &v : chunk.mesh.vertices)
    {
        const GSNativeMeshPoint p = gsNativeMeshPoint(chunk.mesh.header, v);
        const float lanes[4] = {p.px, p.py, p.pz, p.pf};
        float *lo = &least.x, *hi = &most.x;
        for (int i = 0; i < 4; ++i)
        {
            lo[i] = std::fmin(lo[i], lanes[i]);
            hi[i] = std::fmax(hi[i], lanes[i]);
        }
    }
}

// boundsAfter's widening from a mesh already decoded from the same memory:
// only the lanes it reads (gsNativeMeshPoint's px, py, pz and pf), by the
// same operations in the same order, so the same bits.
void widenBoundsScalar(const GSNativeMesh &mesh, Vec4 &least, Vec4 &most)
{
    const GSNativeMesh::Header &h = mesh.header;
    const auto &m = h.matrix;
    float *lo = &least.x, *hi = &most.x;
    for (const GSNativeMesh::Vertex &v : mesh.vertices)
    {
        float clip[4];
        for (int i = 0; i < 4; ++i)
            clip[i] = v.x * m[0][i] + v.y * m[1][i] + v.z * m[2][i] + m[3][i];
        const float q = gsNativeReciprocal(clip[3]);
        const float z = clip[2] * q;
        const float lanes[4] = {clip[0] * q, clip[1] * q, std::fmin(z * h.depthScale, h.depthMax),
                                std::fmax(std::fmin(h.fog[0] + h.fog[3] * clip[3], h.fog[1]), h.fog[2])};
        for (int i = 0; i < 4; ++i)
        {
            lo[i] = std::fmin(lo[i], lanes[i]);
            hi[i] = std::fmax(hi[i], lanes[i]);
        }
    }
}

// The Z exactly as the program has it, in each vertex's depth (the GPU
// rounds to nearest). In the caller's rounding.
void fillDepthScalar(GSNativeMesh &mesh)
{
    for (GSNativeMesh::Vertex &v : mesh.vertices)
    {
        v.depth = gsNativeMeshDepth(mesh.header, v);
    }
}

#if RG_VU1_SIMD
// The vertex through the matrix's rows, x * row 0 + y * row 1 + z * row 2 +
// row 3 in that order: gsNativeMeshPoint's clip, its four lanes at once.
__m128 clipOf(const GSNativeMesh::Vertex &v, const __m128 rows[4])
{
    return _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(v.x), rows[0]), _mm_mul_ps(_mm_set1_ps(v.y), rows[1])),
                                 _mm_mul_ps(_mm_set1_ps(v.z), rows[2])),
                      rows[3]);
}

void loadRows(const GSNativeMesh::Header &h, __m128 rows[4])
{
    for (int i = 0; i < 4; ++i)
        rows[i] = _mm_loadu_ps(h.matrix[i]);
}

// widenBoundsScalar with the clip in four lanes and the bounds' fmin and
// fmax as libMin and libMax: the same bits.
void widenBoundsV(const GSNativeMesh &mesh, Vec4 &least, Vec4 &most)
{
    const GSNativeMesh::Header &h = mesh.header;
    __m128 rows[4];
    loadRows(h, rows);
    __m128 lo = _mm_loadu_ps(&least.x), hi = _mm_loadu_ps(&most.x);
    for (const GSNativeMesh::Vertex &v : mesh.vertices)
    {
        const __m128 clip = clipOf(v, rows);
        const float w = _mm_cvtss_f32(splat<3>(clip));
        const float q = gsNativeReciprocal(w);
        const __m128 projected = _mm_mul_ps(clip, _mm_set1_ps(q));
        const float z = _mm_cvtss_f32(splat<2>(projected));
        const float depth = libMin(z * h.depthScale, h.depthMax);
        const float fog = libMax(libMin(h.fog[0] + h.fog[3] * w, h.fog[1]), h.fog[2]);
        const __m128 lanes = _mm_insert_ps(_mm_insert_ps(projected, _mm_set_ss(depth), 0x20), _mm_set_ss(fog), 0x30);
        lo = libMin(lo, lanes);
        hi = libMax(hi, lanes);
    }
    _mm_storeu_ps(&least.x, lo);
    _mm_storeu_ps(&most.x, hi);
}

// fillDepthScalar (gsNativeMeshDepth) with the clip's z and w from four
// lanes and its fmin as libMin: the same bits.
void fillDepthV(GSNativeMesh &mesh)
{
    const GSNativeMesh::Header &h = mesh.header;
    __m128 rows[4];
    loadRows(h, rows);
    for (GSNativeMesh::Vertex &v : mesh.vertices)
    {
        const __m128 clip = clipOf(v, rows);
        const float z = _mm_cvtss_f32(splat<2>(clip));
        const float w = _mm_cvtss_f32(splat<3>(clip));
        const float pz = libMin(z * gsNativeReciprocal(w) * h.depthScale, h.depthMax);
        v.depth = static_cast<float>((static_cast<uint32_t>(gsNativeFtoi(pz, 16.0f)) >> 4) & 0xFFFFFFu);
    }
}
#endif

void widenBounds(const GSNativeMesh &mesh, Vec4 &least, Vec4 &most)
{
#if RG_VU1_SIMD
    if (simdCheck())
    {
        Vec4 oldLeast = least, oldMost = most;
        widenBoundsScalar(mesh, oldLeast, oldMost);
        widenBoundsV(mesh, least, most);
        const Vec4 old[2] = {oldLeast, oldMost}, now[2] = {least, most};
        noteSimdCheck("widenBounds", "a strip", &old[0].x, &now[0].x, 8u);
        return;
    }
    widenBoundsV(mesh, least, most);
#else
    widenBoundsScalar(mesh, least, most);
#endif
}

void fillDepth(GSNativeMesh &mesh)
{
#if RG_VU1_SIMD
    if (simdCheck())
    {
        thread_local std::vector<float> old, now;
        old.clear();
        now.clear();
        fillDepthScalar(mesh);
        for (const GSNativeMesh::Vertex &v : mesh.vertices)
            old.push_back(v.depth);
        fillDepthV(mesh);
        for (const GSNativeMesh::Vertex &v : mesh.vertices)
            now.push_back(v.depth);
        noteSimdCheck("fillDepth", "a strip", old.data(), now.data(), old.size());
        return;
    }
    fillDepthV(mesh);
#else
    fillDepthScalar(mesh);
#endif
}

} // namespace

void setDepth(GSNativeMesh &mesh)
{
    const VuRounding rounding;
    fillDepth(mesh);
}

void applyMemoryEffects(const Program &program, uint8_t *data, uint32_t top, const GSNativeMesh *decoded)
{
    if (program.kind == Kind::Overlay)
    {
        const VuRounding rounding;
        runOverlay(data, nullptr);
        return;
    }
    if (program.kind == Kind::Base)
    {
        const VuRounding rounding;
        runBase(data, nullptr);
        return;
    }
    if (program.kind == Kind::Outline)
    {
        const VuRounding rounding;
        const uint32_t word = outlineLoopWord(VuData(data), top);
        std::memcpy(data + 1023u * 16u, &word, sizeof(word));
        return;
    }
    if (!program.depthBounds || !program.bounds)
    {
        return;
    }
    const VuRounding rounding;
    Vec4 least, most;
    // A strip's mesh just built from this memory (buildMesh: readChunk, and
    // only the depths after it) holds what a second decode would; a
    // projector's has been rewritten since.
    if (decoded && program.kind == Kind::Strip && hasMesh(program))
    {
        const VuData vu(data);
        least = vu.quad(98);
        most = vu.quad(99);
        widenBounds(*decoded, least, most);
    }
    else
    {
        boundsAfter(program, data, top, least, most);
    }
    std::memcpy(data + 98u * 16u, &least, sizeof(least));
    std::memcpy(data + 99u * 16u, &most, sizeof(most));
}

bool memoryEffectsMatch(const Program &program, const uint8_t *before, uint32_t top, const uint8_t *after)
{
    if (program.kind == Kind::Overlay)
    {
        const VuRounding rounding;
        std::vector<uint8_t> copy(before, before + 1024u * 16u);
        runOverlay(copy.data(), nullptr);
        return std::memcmp(copy.data() + 144u * 16u, after + 144u * 16u, 26u * 16u) == 0;
    }
    if (program.kind == Kind::Base)
    {
        const VuRounding rounding;
        std::vector<uint8_t> copy(before, before + 1024u * 16u);
        runBase(copy.data(), nullptr);
        const auto same = [&](uint32_t first, uint32_t quads) {
            return std::memcmp(copy.data() + first * 16u, after + first * 16u, quads * 16u) == 0;
        };
        return same(64u, 3u) && same(68u, 8u) && same(100u, 3u) &&
               std::memcmp(copy.data() + 111u * 16u + 8u, after + 111u * 16u + 8u, 4u) == 0;
    }
    if (program.kind == Kind::Outline)
    {
        const VuRounding rounding;
        return outlineLoopWord(VuData(before), top) == static_cast<uint32_t>(VuData(after).word(1023, 0));
    }
    if (!program.depthBounds || !program.bounds)
    {
        return true;
    }
    const VuRounding rounding;
    Vec4 least, most;
    boundsAfter(program, before, top, least, most);
    const VuData vu(after);
    const Vec4 vuLeast = vu.quad(98), vuMost = vu.quad(99);
    const float *a = &least.x, *b = &vuLeast.x, *c = &most.x, *d = &vuMost.x;
    for (int i = 0; i < 4; ++i)
    {
        const float scale = std::fmax(1.0f, std::fmax(std::fabs(a[i]), std::fabs(c[i])));
        if (std::fabs(a[i] - b[i]) > 1e-4f * scale || std::fabs(c[i] - d[i]) > 1e-4f * scale)
        {
            return false;
        }
    }
    return true;
}

void buildChunk(const Program &program, const uint8_t *data, uint32_t top,
                std::vector<std::vector<uint8_t>> &packets)
{
    const VuRounding rounding;
    if (program.kind == Kind::Outline)
    {
        buildOutline(program, VuData(data), top, packets);
        return;
    }
    if (program.kind == Kind::Shadow)
    {
        buildShadow(program, VuData(data), top, packets);
        return;
    }
    if (program.kind == Kind::Overlay)
    {
        // Its run writes the memory it reads: a copy, in storage kept from
        // one chunk to the next.
        thread_local std::vector<uint8_t> copy;
        copy.assign(data, data + 1024u * 16u);
        packets.clear();
        runOverlay(copy.data(), &packets);
        return;
    }
    if (program.kind == Kind::Base)
    {
        packets.clear();
        packets.push_back(gifPacket(VuData(data), 19));
        return;
    }
    if (program.kind == Kind::Particles)
    {
        buildParticles(VuData(data), top, packets);
        return;
    }
    if (program.kind == Kind::Projector)
    {
        buildProjector(program, VuData(data), top, packets);
        return;
    }
    Chunk chunk;
    readChunk(program, VuData(data), top, chunk);
    packets.clear();
    packets.push_back(std::move(chunk.fog));

    // The output as D writes it: the header, then ST, RGBAQ and XYZF2 per
    // vertex, ADC as the program's culling says (ISW keeps only the low half
    // of the word it sets).
    const GSNativeMesh &mesh = chunk.mesh;
    const uint32_t count = static_cast<uint32_t>(mesh.vertices.size());
    std::vector<uint8_t> &packet = packets.emplace_back();
    packet.reserve(64u + count * 48u);
    for (const auto &quad : chunk.header)
    {
        putQuad(packet, quad);
    }
    std::vector<GSNativeMeshPoint> points(count);
    for (uint32_t k = 0; k < count; ++k)
    {
        const GSNativeMeshPoint &p = points[k] = gsNativeMeshPoint(mesh.header, mesh.vertices[k]);
        if (program.rawColor)
            putFloats(packet, 0.0f, 0.0f, 1.0f, 0.0f);
        else if (program.affine)
            putFloats(packet, mesh.vertices[k].u, mesh.vertices[k].v, 1.0f, 0.0f);
        else
            putFloats(packet, p.s, p.t, p.q, 0.0f);
        putWords(packet, static_cast<uint32_t>(p.rgba[0]), static_cast<uint32_t>(p.rgba[1]),
                 static_cast<uint32_t>(p.rgba[2]), static_cast<uint32_t>(p.rgba[3]));
        putWords(packet, static_cast<uint32_t>(p.x16), static_cast<uint32_t>(p.y16), static_cast<uint32_t>(p.z16),
                 static_cast<uint32_t>(p.f16));
    }
    if (program.cull != Cull::None)
    {
        // The culling pieces clear the clip flags, then set each vertex's
        // ADC from the last three judgments: the first vertex's from its
        // own. (It never draws; it is in the packet.)
        // The backface pieces' list path judges each triangle once, at its
        // last vertex, with the sign the strips' first triangle has.
        const bool lists = mesh.header.triangleList && mesh.header.backface;
        if (count != 0u && points[0].outside && !lists)
        {
            const uint32_t w = (static_cast<uint32_t>(points[0].f16) & 0xFFFFu) | 0x8000u;
            std::memcpy(packet.data() + 64u + 2u * 16u + 12u, &w, 4u);
        }
        float winding = lists ? -mesh.header.winding : mesh.header.winding;
        for (uint32_t k = 1; k < count; ++k)
        {
            const bool skip = (!lists || k % 3u == 2u) && gsNativeMeshSkips(mesh.header, points.data(), k, winding);
            if (!lists)
                winding = -winding;
            const uint32_t w = (static_cast<uint32_t>(points[k].f16) & 0xFFFFu) | (skip ? 0x8000u : 0u);
            std::memcpy(packet.data() + 64u + (k * 3u + 2u) * 16u + 12u, &w, 4u);
        }
    }
}

void buildMesh(const Program &program, const uint8_t *data, uint32_t top,
               std::vector<std::vector<uint8_t>> &packets, GSNativeMesh &mesh, bool depth)
{
    if (!hasMesh(program))
    {
        buildChunk(program, data, top, packets);
        mesh.vertices.clear();
        mesh.header.vertexCount = 0u;
        return;
    }
    const VuRounding rounding;
    // One chunk for every call, reset to what a fresh one holds: its
    // vectors' storage, and the caller's (swapped with it below), is kept
    // from one chunk to the next instead of three vectors allocated a chunk
    // and the last chunk's freed.
    thread_local Chunk chunk;
    chunk.fog.clear();
    std::memset(chunk.header, 0, sizeof(chunk.header));
    chunk.mesh.header = GSNativeMesh::Header{};
    chunk.mesh.vertices.clear();
    readChunk(program, VuData(data), top, chunk);
    if (program.kind == Kind::Projector)
    {
        projectorMesh(program, VuData(data), top, chunk.mesh);
    }
    packets.resize(2u);
    packets[0].swap(chunk.fog);
    // PRIM and PRMODE behind the program's GIF tag, made the packet's end.
    std::vector<uint8_t> &state = packets[1];
    state.clear();
    // Its 48 bytes in one allocation where buildChunk let the storage go
    // (it clears the packets).
    state.reserve(48u);
    uint32_t tag[4];
    std::memcpy(tag, chunk.header[0], sizeof(tag));
    tag[0] |= 0x8000u;
    putQuad(state, tag);
    putQuad(state, chunk.header[1]);
    putQuad(state, chunk.header[2]);
    if (depth)
    {
        fillDepth(chunk.mesh);
    }
    mesh.header = chunk.mesh.header;
    mesh.vertices.swap(chunk.mesh.vertices);
}

bool keepable(const Program &program)
{
    return program.kind == Kind::Strip && hasMesh(program) && !program.depthBounds && program.decode == Decode::Plain &&
           program.uv == Uv::Plain && (program.color == Color::PerVertex || program.color == Color::Material) &&
           !program.rawFloats && !program.rawColor;
}

bool onGpu(const Program &program)
{
    if (program.kind != Kind::Strip || !hasMesh(program) || program.rawFloats || program.rawColor || program.white)
        return false;
    if (program.decode == Decode::Skinned && program.cull != Cull::None)
        return false;
    if (program.uv == Uv::SphereMap)
        return program.color == Color::Material && program.skinNormals;
    return program.uv == Uv::Plain &&
           (program.color == Color::Material || (program.color == Color::PerVertex && program.decode == Decode::Plain));
}

bool shines(const Program &program) { return program.uv == Uv::SphereMap; }

bool boned(const Program &program) { return program.kind == Kind::Strip && program.decode == Decode::Skinned; }

void shineRows(const uint8_t *data, float rows[2][4])
{
    const VuRounding rounding;
    const SphereMap sphere{VuData(data)};
    for (int lane = 0; lane < 2; ++lane)
        for (int i = 0; i < 4; ++i)
            rows[lane][i] = i < 3 ? sphere.rows[i][lane] : 0.0f;
}

bool readBones(const Program &program, const uint8_t *data, uint32_t top, std::vector<GSNativeMesh::Vertex> &vertices,
               std::vector<dq8::gfx::native::VertexBones> &bones)
{
    const VuRounding rounding;
    const VuData vu(data);
    const uint32_t entry = vu.half(76, 2) != 0u ? vu.half(top + 1u, 3) : 0u;
    const uint32_t count = entry == 0u ? 1u : entry == 2u ? 2u : 4u;
    bones.assign(vertices.size(), {});
    if (shines(program))
        for (uint32_t k = 0; k < vertices.size(); ++k)
            decodeNormal(vu, top, k, 0u, bones[k].normal);
    if (program.decode != Decode::Skinned)
        return true;
    for (uint32_t k = 0; k < vertices.size(); ++k)
    {
        float position[3];
        decodePosition(vu, top, k, 0u, position);
        vertices[k].x = position[0], vertices[k].y = position[1], vertices[k].z = position[2];
        const uint32_t weights = top + 2u + vu.half(top + 1u, 2) + k * 2u;
        int32_t sum = 0;
        for (uint32_t b = 0; b < count; ++b)
        {
            const int32_t weight = vu.word(weights + 1u, b);
            // Below quad 900 too: the index is signed.
            const uint32_t at = (900u - kBonesFrom + vu.half(weights, b) * 2u) & 0xFFFFu;
            if (weight < 0 || (weight != 0 && at > 252u))
                return false;
            sum += weight;
            bones[k].at[b] = static_cast<uint8_t>(weight ? at : 0u);
            bones[k].weight[b] = static_cast<float>(weight) * fromBits(0x3b808081u);
        }
        if (sum < 253 || sum > 257) // not a mean of its bones: outside their boxes
            return false;
    }
    return true;
}

bool boxCorners(const std::vector<BoneBox> &boxes, const uint8_t *data, std::vector<GSNativeMesh::Vertex> &corners)
{
    const VuData vu(data);
    corners.resize(boxes.size() * 8u);
    GSNativeMesh::Vertex *to = corners.data();
    for (const BoneBox &box : boxes)
    {
        if (box.at == kNoBone)
        {
            for (int i = 0; i < 8; ++i, ++to)
            {
                to->x = i & 1 ? box.most[0] : box.least[0];
                to->y = i & 2 ? box.most[1] : box.least[1];
                to->z = i & 4 ? box.most[2] : box.least[2];
            }
            continue;
        }
        const Vec4 rows[4] = {vu.quad(kBonesFrom + box.at), vu.quad(kBonesFrom + 1u + box.at),
                              vu.quad(kBonesFrom + 2u + box.at), vu.quad(kBonesFrom + 3u + box.at)};
        const __m128 x = _mm_loadu_ps(&rows[0].x), y = _mm_loadu_ps(&rows[1].x), z = _mm_loadu_ps(&rows[2].x),
                     w = _mm_loadu_ps(&rows[3].x);
        for (int i = 0; i < 8; ++i, ++to)
        {
            float at[4];
            _mm_storeu_ps(at, _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, _mm_set1_ps(i & 1 ? box.most[0] : box.least[0])),
                                                    _mm_mul_ps(y, _mm_set1_ps(i & 2 ? box.most[1] : box.least[1]))),
                                         _mm_add_ps(_mm_mul_ps(z, _mm_set1_ps(i & 4 ? box.most[2] : box.least[2])), w)));
            to->x = at[0], to->y = at[1], to->z = at[2];
        }
    }
    return !boxes.empty();
}

bool widenByCorners(const Program &program, const GSNativeMesh::Header &header,
                    const std::vector<GSNativeMesh::Vertex> &corners, uint8_t *data)
{
    const VuRounding rounding;
    const auto &m = header.matrix;
    for (const GSNativeMesh::Vertex &v : corners)
        if (!(v.x * m[0][3] + v.y * m[1][3] + v.z * m[2][3] + m[3][3] > 1e-3f))
            return false;
    if (!program.depthBounds || !program.bounds)
        return true;
    thread_local GSNativeMesh box;
    box.header = header;
    box.vertices = corners;
    Vec4 least = VuData(data).quad(98), most = VuData(data).quad(99);
    widenBounds(box, least, most);
    std::memcpy(data + 98u * 16u, &least, sizeof(least));
    std::memcpy(data + 99u * 16u, &most, sizeof(most));
    return true;
}

MovedApart movedApart(const uint8_t *data, const std::vector<GSNativeMesh::Vertex> &kept,
                      const std::vector<dq8::gfx::native::VertexBones> &bones, bool bySkin, const float (*rows)[4],
                      const std::vector<GSNativeMesh::Vertex> &made)
{
    const VuData vu(data);
    MovedApart apart;
    for (size_t k = 0; k < kept.size(); ++k)
    {
        const float from[4] = {kept[k].x, kept[k].y, kept[k].z, 1.0f};
        float p[3] = {from[0], from[1], from[2]}, n[3] = {bones[k].normal[0], bones[k].normal[1], bones[k].normal[2]};
        if (bySkin)
        {
            const float normal[4] = {n[0], n[1], n[2], 0.0f};
            for (int i = 0; i < 3; ++i)
                p[i] = n[i] = 0.0f;
            for (int b = 0; b < 4; ++b)
                for (uint32_t row = 0; bones[k].weight[b] != 0.0f && row < 4u; ++row)
                {
                    const Vec4 m = vu.quad(kBonesFrom + bones[k].at[b] + row);
                    const float lanes[3] = {m.x, m.y, m.z};
                    for (int i = 0; i < 3; ++i)
                    {
                        p[i] += lanes[i] * from[row] * bones[k].weight[b];
                        n[i] += lanes[i] * normal[row] * bones[k].weight[b];
                    }
                }
        }
        const float at[3] = {made[k].x, made[k].y, made[k].z};
        const float size = std::max({1.0f, std::fabs(at[0]), std::fabs(at[1]), std::fabs(at[2])});
        for (int i = 0; i < 3; ++i)
            apart.position = std::max(apart.position, std::fabs(p[i] - at[i]) / size);
        const float to[2] = {made[k].u, made[k].v};
        for (int i = 0; i < 2; ++i)
        {
            const float uv = rows ? (rows[i][0] * n[0] + rows[i][1] * n[1] + rows[i][2] * n[2] + 1.0f) * 0.5f
                                  : i == 0 ? kept[k].u : kept[k].v;
            apart.uv = std::max(apart.uv, std::fabs(uv - to[i]));
        }
    }
    return apart;
}

void keptStart(const Program &program, uint8_t *data, uint32_t top, const uint8_t first[16],
               std::vector<std::vector<uint8_t>> &packets, GSNativeMesh::Header &header, KeptKey &key)
{
    const VuRounding rounding;
    std::memcpy(data + top * 16u, first, 16u);
    const VuData vu(data);
    thread_local Chunk chunk;
    chunk.fog.clear();
    chunk.mesh.header = GSNativeMesh::Header{};
    Vec4 colorBase;
    readHeader(program, vu, top, chunk, colorBase);
    packets.resize(2u);
    packets[0].swap(chunk.fog);
    std::vector<uint8_t> &state = packets[1];
    state.clear();
    state.reserve(48u);
    uint32_t tag[4];
    std::memcpy(tag, chunk.header[0], sizeof(tag));
    tag[0] |= 0x8000u;
    putQuad(state, tag);
    putQuad(state, chunk.header[1]);
    putQuad(state, chunk.header[2]);
    header = chunk.mesh.header;
    key = KeptKey{};
    key.program = reinterpret_cast<uintptr_t>(&program);
    std::memcpy(key.position, vu.bytes(77), 16u);
    std::memcpy(key.uv, vu.bytes(79), 16u);
    if (shines(program))
        std::memcpy(key.normal, vu.bytes(78), 16u);
    std::memcpy(key.color, &colorBase, 16u);
    std::memcpy(key.most, header.colorMax, 16u);
    // What declineChunk looks at past the piece's own header.
    key.flags[0] = vu.half(76, 2);
    key.flags[1] = vu.half(87, 1) & 0x100u;
    std::memcpy(&key.flags[2], vu.bytes(88), 8u);
}

Mode modeFromEnvironment()
{
    const char *value = std::getenv("RG_VU1_NATIVE");
    if (!value || !*value)
        return rg::nativerenderer::enabled() ? Mode::Gpu : Mode::Off;
    if (std::strcmp(value, "0") == 0)
        return Mode::Off;
    if (std::strcmp(value, "check") == 0)
        return Mode::Check;
    if (std::strcmp(value, "skip") == 0)
        return Mode::Skip;
    if (std::strcmp(value, "gpu") == 0)
        return Mode::Gpu;
    return Mode::Replace;
}

void Monitor::declined(const Program &program, const char *reason)
{
    ++m_declined[std::string(program.name) + ": " + reason];
}

const char *Monitor::check(const Program &program, const std::vector<std::vector<uint8_t>> &vu,
                           const std::vector<std::vector<uint8_t>> &native)
{
    const auto events = [](const std::vector<std::vector<uint8_t>> &packets) {
        std::vector<rg::gif::GifEvent> out;
        rg::gif::GifState state;
        for (const auto &packet : packets)
        {
            rg::gif::decodeGifPacket(packet.data(), static_cast<uint32_t>(packet.size()), state, out);
        }
        return out;
    };
    rg::gif::Tolerance tolerance;
    tolerance.xy = 1u;
    tolerance.z = 16u;
    tolerance.rgba = 1u;
    tolerance.stq = 1e-5f;
    const auto reference = events(vu);
    const auto candidate = events(native);
    const rg::gif::Comparison result = rg::gif::compare(reference, candidate, tolerance);
    ++m_checked;
    if (result.mismatched == 0u && result.countDifference == 0)
    {
        return nullptr;
    }
    ++m_differ;
    const char *kind = result.countDifference != 0     ? "vertex count"
                       : result.kindMismatches != 0u   ? "ADC or register"
                       : result.maxXy > tolerance.xy   ? "position"
                       : result.maxZ > tolerance.z     ? "Z"
                       : result.maxRgba > tolerance.rgba ? "color"
                       : result.maxUv > tolerance.uv   ? "UV"
                       : result.maxStq > tolerance.stq ? "STQ"
                                                       : "fog";
    ++m_kinds[std::string(program.name) + ": " + kind];
    if (m_shown++ < 5u)
    {
        const size_t at = static_cast<size_t>(result.firstMismatch);
        std::fprintf(stderr, "[vu1native] %s differs at event %zu of %zu (%+lld events):\n  vu1    %s\n  native %s\n",
                     program.name, at, reference.size(), static_cast<long long>(result.countDifference),
                     at < reference.size() ? rg::gif::describe(reference[at]).c_str() : "-",
                     at < candidate.size() ? rg::gif::describe(candidate[at]).c_str() : "-");
    }
    return kind;
}

void Monitor::tick()
{
    // The clock read every 64th call (each VU1 program start calls this).
    if (++m_calls % 64u != 0u)
    {
        return;
    }
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::steady_clock::now().time_since_epoch()).count();
    if (now < m_next)
    {
        return;
    }
    if (m_next == 0)
    {
        m_next = now + 2;
        return;
    }
    m_next = now + 2;
    // By name, in its order: two programs can share one (the float-skinning
    // B pieces with and without the normals).
    std::map<std::string, uint64_t> byName;
    for (const auto &[program, count] : m_native)
    {
        byName[program->name] += count;
    }
    std::string line;
    for (const auto &[name, count] : byName)
    {
        line += " " + name + "=" + std::to_string(count);
    }
    std::string left;
    for (const auto &[reason, count] : m_declined)
    {
        left += " [" + reason + "]=" + std::to_string(count);
    }
    std::fprintf(stderr, "[vu1native] %s: native chunks%s; left to the VU1%s", 
                 m_mode == Mode::Check  ? "check"
                 : m_mode == Mode::Skip ? "skip"
                 : m_mode == Mode::Gpu  ? "gpu"
                                        : "replace",
                 line.empty() ? " none" : line.c_str(), left.empty() ? " none" : left.c_str());
    if (m_mode == Mode::Check)
    {
        std::fprintf(stderr, "; checked %llu, differ %llu", static_cast<unsigned long long>(m_checked),
                     static_cast<unsigned long long>(m_differ));
        for (const auto &[kind, count] : m_kinds)
        {
            std::fprintf(stderr, " [%s]=%llu", kind.c_str(), static_cast<unsigned long long>(count));
        }
    }
    if (simdCheck())
    {
        // Since the start; "differ" must stay 0.
        std::fprintf(stderr, "; simd check: %llu checked, differ %llu, another NaN %llu",
                     static_cast<unsigned long long>(g_simdChecked.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_simdDiffers.load(std::memory_order_relaxed)),
                     static_cast<unsigned long long>(g_simdOtherNaN.load(std::memory_order_relaxed)));
    }
    std::fprintf(stderr, "\n");
}

bool selfTestSimd()
{
#if !RG_VU1_SIMD
    std::printf("[selftest] vu1simd: no SSE 4.1 in this build, the scalar copies do the work\n");
    return true;
#else
    const VuRounding rounding;
    uint64_t seed = 0x2545F4914F6CDD1Dull;
    const auto next = [&seed] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    const auto bitsOf = [](float f) {
        uint32_t b;
        std::memcpy(&b, &f, sizeof(b));
        return b;
    };
    // Signed zeros, denormals, the smallest normals, infinities, quiet and
    // signaling NaNs of both signs and other payloads, and plain numbers.
    const uint32_t odd[] = {0x00000000u, 0x80000000u, 0x3F800000u, 0xBF800000u, 0x3F000000u, 0x43000000u,
                            0x43800000u, 0x437F0000u, 0x00000001u, 0x80000001u, 0x007FFFFFu, 0x807FFFFFu,
                            0x00800000u, 0x80800000u, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x7F800000u, 0xFF800000u,
                            0x7FC00000u, 0xFFC00000u, 0x7FC12345u, 0x7F800001u, 0xFF800123u, 0x3B808081u};
    bool ok = true;

    // libMin and libMax against the library's fmin and fmax (the old code's).
    uint64_t pairs = 0u, pairsDiffer = 0u;
    const auto pair = [&](uint32_t xb, uint32_t yb) {
        const float x = fromBits(xb), y = fromBits(yb);
        const float a = libMin(x, y), b = std::fmin(x, y), c = libMax(x, y), d = std::fmax(x, y);
        ++pairs;
        if (bitsOf(a) != bitsOf(b) || bitsOf(c) != bitsOf(d))
        {
            if (pairsDiffer++ < 8u)
                std::printf("[selftest] vu1simd: fmin/fmax of %08x, %08x: %08x/%08x, the library %08x/%08x\n", xb, yb,
                            bitsOf(a), bitsOf(c), bitsOf(b), bitsOf(d));
        }
    };
    for (uint32_t x : odd)
        for (uint32_t y : odd)
            pair(x, y);
    for (int i = 0; i < 2000000; ++i)
    {
        const uint32_t x = static_cast<uint32_t>(next());
        const uint32_t pick = static_cast<uint32_t>(next() % 4u);
        // Any bits, a special value, the same number of the other sign, or itself.
        const uint32_t y = pick == 0u   ? static_cast<uint32_t>(next())
                           : pick == 1u ? odd[next() % std::size(odd)]
                           : pick == 2u ? x ^ 0x80000000u
                                        : x;
        pair(x, y);
        pair(y, x);
    }
    if (pairsDiffer != 0u)
        ok = false;
    std::printf("[selftest] vu1simd: libMin/libMax against std::fmin/std::fmax: %llu pairs, %llu differ\n",
                static_cast<unsigned long long>(pairs), static_cast<unsigned long long>(pairsDiffer));

    // Chunks: random VU memory under random program shapes, the four-lane
    // copies against the scalar ones.
    std::vector<uint8_t> memory(1024u * 16u);
    const auto word = [&]() -> uint32_t {
        switch (next() % 6u)
        {
        case 0:
            return odd[next() % std::size(odd)];
        case 1:
            return static_cast<uint32_t>(next()); // any bits
        case 2:
            return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(next()))); // an int16, as B reads them
        case 3:
            return bitsOf(static_cast<float>(static_cast<int64_t>(next() % 2000001u) - 1000000) / 1024.0f);
        case 4:
            return bitsOf(static_cast<float>(static_cast<int64_t>(next() % 2001u) - 1000) / 1000.0f);
        default:
            return static_cast<uint32_t>(next() % 256u); // offsets, weights, bone indices
        }
    };
    const auto setHalf = [&](uint32_t q, uint32_t lane, uint32_t value) {
        uint8_t *at = memory.data() + (q & 1023u) * 16u + lane * 4u;
        uint32_t w;
        std::memcpy(&w, at, 4u);
        w = (w & 0xFFFF0000u) | (value & 0xFFFFu);
        std::memcpy(at, &w, 4u);
    };
    const auto sameVertices = [&](const std::vector<GSNativeMesh::Vertex> &a,
                                  const std::vector<GSNativeMesh::Vertex> &b) {
        return a.size() == b.size() &&
               sameFloats(reinterpret_cast<const float *>(a.data()), reinterpret_cast<const float *>(b.data()),
                          a.size() * 10u);
    };
    uint64_t chunks = 0u, vertices = 0u, nanOnly = 0u, differ = 0u;
    std::vector<GSNativeMesh::Vertex> now, old;
    for (int round = 0; round < 40000; ++round)
    {
        for (size_t at = 0; at < memory.size(); at += 4u)
        {
            const uint32_t w = word();
            std::memcpy(memory.data() + at, &w, 4u);
        }
        const VuData vu(memory.data());
        const uint32_t top = static_cast<uint32_t>(next() % 1024u);
        setHalf(top, 1, static_cast<uint32_t>(next() % 49u)); // the vertex count
        if (next() % 2u)
        {
            setHalf(76, 2, next() % 4u == 0u ? 0u : 1u + static_cast<uint32_t>(next() % 100u));
            const uint32_t entries[] = {0u, 2u, 4u, 6u, static_cast<uint32_t>(next())};
            setHalf(top + 1u, 3, entries[next() % std::size(entries)]);
        }
        Program program{};
        program.name = "selftest";
        program.kind = next() % 4u == 0u ? Kind::Projector : Kind::Strip;
        program.cull = static_cast<Cull>(next() % 3u);
        program.color = static_cast<Color>(next() % 6u);
        program.uv = static_cast<Uv>(next() % 7u);
        program.decode = next() % 2u ? Decode::Skinned : Decode::Plain;
        program.maxBones = static_cast<uint8_t>(next() % 5u);
        program.depthBounds = next() % 2u;
        program.white = next() % 4u == 0u;
        program.rawFloats = next() % 4u == 0u;
        program.skinNormals = next() % 2u;
        program.rawColor = next() % 4u == 0u;
        Chunk chunk;
        Vec4 colorBase;
        readHeader(program, vu, top, chunk, colorBase);
        now.clear();
        old.clear();
        readVertices(program, vu, top, colorBase, now);
        readVerticesScalar(program, vu, top, colorBase, old);
        bool same = sameVertices(now, old);
        bool exact = same && std::memcmp(now.data(), old.data(), now.size() * sizeof(GSNativeMesh::Vertex)) == 0;
        if (same)
        {
            // The bounds and the depths on that mesh.
            chunk.mesh.vertices = now;
            Vec4 least = vu.quad(98), most = vu.quad(99);
            Vec4 oldLeast = least, oldMost = most;
            widenBoundsV(chunk.mesh, least, most);
            widenBoundsScalar(chunk.mesh, oldLeast, oldMost);
            same = sameFloats(&least.x, &oldLeast.x, 4u) && sameFloats(&most.x, &oldMost.x, 4u);
            exact = exact && std::memcmp(&least, &oldLeast, sizeof(least)) == 0 &&
                    std::memcmp(&most, &oldMost, sizeof(most)) == 0;
            GSNativeMesh other = chunk.mesh;
            fillDepthV(chunk.mesh);
            fillDepthScalar(other);
            same = same && sameVertices(chunk.mesh.vertices, other.vertices);
            exact = exact && std::memcmp(chunk.mesh.vertices.data(), other.vertices.data(),
                                         other.vertices.size() * sizeof(GSNativeMesh::Vertex)) == 0;
        }
        ++chunks;
        vertices += old.size();
        if (!same)
        {
            if (differ++ < 8u)
                std::printf("[selftest] vu1simd: round %d differs (color %d, uv %d, decode %d, raw %d, top %u, %zu vertices)\n",
                            round, static_cast<int>(program.color), static_cast<int>(program.uv),
                            static_cast<int>(program.decode), static_cast<int>(program.rawFloats), top, old.size());
        }
        else if (!exact)
        {
            ++nanOnly;
        }
    }
    if (differ != 0u)
        ok = false;
    std::printf("[selftest] vu1simd: %llu chunks, %llu vertices: %llu differ, %llu only in which NaN\n",
                static_cast<unsigned long long>(chunks), static_cast<unsigned long long>(vertices),
                static_cast<unsigned long long>(differ), static_cast<unsigned long long>(nanOnly));
    return ok;
#endif
}

} // namespace rg::vu1native
