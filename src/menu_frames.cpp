#include "menu_frames.h"

#include "gfx/backends/sdlgpu/sdlgpu_region_hash.h"
#include "picture_cache.h"
#include "text_language.h"
#include "texture_pack.h"
#include "typeface_letters.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// raylib's stb_image, which the runtime links in.
extern "C" unsigned char *stbi_load_from_memory(const unsigned char *buffer, int len, int *x, int *y,
                                                int *channels_in_file, int desired_channels);
extern "C" void stbi_image_free(void *retval_from_stbi_load);
// src/insectron_icons.png (cmake/embed_file.cmake).
extern const unsigned char rg_insectron_icons[];
extern const size_t rg_insectron_icons_size;
// src/wood_grain.png and src/board_grain.png.
extern const unsigned char rg_wood_grain[];
extern const size_t rg_wood_grain_size;
extern const unsigned char rg_board_grain[];
extern const size_t rg_board_grain_size;

namespace rg::menuframes
{
namespace
{
using Rgb = std::array<float, 3>;

constexpr Rgb kDark{38, 33, 31};
constexpr Rgb kShade{114, 100, 75};
constexpr Rgb kGold{191, 170, 127};
constexpr Rgb kLight{207, 189, 154};
constexpr Rgb kWood{90, 45, 24}; // the grain's mean, where no texel has it

// The Factory's menus have the same frames about an olive wood.
constexpr Rgb kOlive{79, 76, 55};
bool isBrown(const uint8_t *t) { return t[0] <= 130u && t[0] - t[2] >= 48 && t[1] * 25 <= t[0] * 16; }
bool isOlive(const uint8_t *t)
{
    // Not a dim tab's shade, which is near.
    return t[0] >= 50u && t[0] <= 118u && t[1] * 10 >= t[0] * 9 && t[1] - t[2] >= (t[0] >= 75u ? 18 : 10);
}
constexpr uint64_t kFactoryPalette = 0xCC23655E8B735539ull, kMaterialsPalette = 0x34124558C1DFFCFFull;

// The main menu's ring: an ellipse, a quarter of it in two pieces (its side
// and its foot) which the game mirrors. Its bands follow it, from the outside
// in; a band starts at a distance inside the ellipse, in texels across,
// which goes from `side` to `foot` along the quarter.
constexpr float kRingWide = 151.02f, kRingHigh = 158.45f;
enum class Paint : uint8_t
{
    Dark,
    Shade,
    Gold,
    Light,
    Wood,
    Clear,
};
struct Band
{
    float side, foot;
    Paint paint;
};
constexpr Band kRing[] = {
    {0.00f, 0.00f, Paint::Dark},    {1.02f, 1.18f, Paint::Wood},    {1.68f, 3.18f, Paint::Dark},
    {2.58f, 3.78f, Paint::Shade},   {3.50f, 4.70f, Paint::Gold},    {12.14f, 11.48f, Paint::Light},
    {12.30f, 12.92f, Paint::Dark},  {13.42f, 14.12f, Paint::Wood},  {19.26f, 20.18f, Paint::Dark},
    {19.92f, 21.08f, Paint::Shade}, {20.60f, 22.00f, Paint::Gold},  {23.32f, 23.32f, Paint::Light},
    {23.52f, 24.58f, Paint::Dark},  {24.70f, 25.48f, Paint::Clear},
};

// A small bar across the ring's wood, between its two golds: the line it
// follows, by its normal (towards the shaded side) and how far along it the
// line passes from the piece's middle. The rest of its piece is left clear,
// for the ring under it to show: the two never quite meet otherwise.
struct Bar
{
    float normalX, normalY, offset;
};

// A piece: its texels' hash and size, and where the ring's centre falls from
// its top-left corner. The game lays the ring's pieces with a pixel of slack
// here and there: the centres are where they fall on the screen, so that the
// curves meet.
struct Piece
{
    uint64_t texels;
    uint32_t width, height;
    float centreX, centreY;
    Bar bar{};
    // The outside drawn in by as much at the piece's right end, growing along
    // it: the shadow's last piece, which ends short of where the ring covers
    // it, tucks under the ring instead of stopping at a cut.
    float tuck = 0.0f;
};
constexpr Piece kPieces[] = {
    // The ring, its side and its foot (the shadow's foot too).
    {0xD400CB8C0EE7A318ull, 76u, 162u, -76.45f, 1.53f},
    {0x716FB4E5406DA725ull, 76u, 80u, -0.95f, -80.12f},
    // Its shadow: the upper right (upside down), the lower right and the
    // lower left (mirrored).
    {0xC24AE1AED84C2E1Cull, 76u, 160u, -75.95f, -0.87f},
    {0xB5061BF6EE852863ull, 75u, 162u, -76.95f, 0.88f},
    {0xACCB8B7D1C9750BDull, 74u, 80u, 0.95f, -80.12f, {}, 2.5f},
    // The five bars, from the foot to the side.
    {0xDFB7EDB229B9C6F8ull, 12u, 12u, 4.30f, -134.12f, {1.000f, 0.000f, -0.45f}},
    {0xE411782FE9BBA4B9ull, 12u, 12u, -49.20f, -123.12f, {0.947f, -0.321f, -1.50f}},
    {0xC8D6D6D587B72FDBull, 12u, 12u, -90.70f, -94.47f, {-0.710f, 0.705f, 0.25f}},
    {0xCF51DCE6D7A01306ull, 12u, 12u, -119.00f, -50.47f, {-0.445f, 0.896f, -0.75f}},
    {0x138A93DA3FC6EF13ull, 12u, 12u, -128.40f, 9.53f, {0.000f, 1.000f, -0.50f}},
};
// kRing's bands about a bar: the golds' edges it joins and the wood between.
constexpr size_t kInnerLight = 5, kOuterDark = 6, kInnerDark = 8, kOuterShade = 9;
constexpr uint64_t kPalette = 0x090A7EDD0E52AFA6ull;
// A pixel's samples, each way: fewer where the pixels are small already.
constexpr int samplesAt(uint32_t scale) { return scale > 4u ? 4 : 8; }
constexpr int kDrawers = 4; // threads, asleep but for a menu's first look

Paint ringAt(const Piece &piece, float x, float y)
{
    const float u = (x - piece.centreX) / kRingWide, v = (y - piece.centreY) / kRingHigh;
    const float radius = std::hypot(u, v);
    if (radius <= 0.0f)
    {
        return Paint::Clear;
    }
    const float along = std::clamp(x / float(piece.width), 0.0f, 1.0f);
    const float depth = (1.0f - radius) * kRingWide - piece.tuck * along * along;
    const float turn = (v / radius) * (v / radius);
    size_t at = 0;
    while (at < std::size(kRing) && depth >= kRing[at].side + (kRing[at].foot - kRing[at].side) * turn)
    {
        ++at;
    }
    if (at == 0u)
    {
        return Paint::Clear;
    }
    --at;
    if (const Bar &bar = piece.bar; bar.normalX != 0.0f || bar.normalY != 0.0f)
    {
        if (at < kInnerLight || at > kOuterShade)
        {
            return Paint::Clear;
        }
        const float across = (x - 0.5f * float(piece.width)) * bar.normalX +
                             (y - 0.5f * float(piece.height)) * bar.normalY - bar.offset;
        const bool wood = at >= kOuterDark && at <= kInnerDark;
        if (std::abs(across) < 1.5f)
        {
            // Lit from above: a bar standing up has no light side.
            return !wood ? Paint::Gold
                   : across > 0.5f ? Paint::Shade
                   : across < -0.5f && bar.normalY > 0.5f ? Paint::Light
                                                          : Paint::Gold;
        }
        return std::abs(across) < 2.5f && wood ? Paint::Dark : Paint::Clear;
    }
    return kRing[at].paint;
}

// The small frames: gold or silver, a wall three texels wide and a bar two
// high between dark edges, lit from the upper left. The straight parts are the
// game's own texels, whole, here to be drawn as the corners are: squeezed by a
// wide screen's menus (src/ui_fit.h), the console's drawing of one drops a
// column of the wall, and would not meet the corner's.
struct Metal
{
    Rgb barLight, barShade, wallLight, wallMiddle, wallShade, dark{30, 30, 30};
};
constexpr Metal kGoldFrame{{210, 195, 166}, {115, 101, 76}, {202, 184, 147}, {191, 170, 127}, {140, 124, 93}};
constexpr Metal kSilverFrame{{205, 204, 220}, {109, 108, 120}, {196, 195, 212}, {184, 183, 205}, {130, 129, 145}};
constexpr Metal kRedFrame{{196, 130, 110}, {99, 44, 42}, {182, 118, 75}, {176, 97, 77}, {125, 60, 54}, {20, 13, 16}};
constexpr Metal kRedFrameEuropean{{196, 130, 110}, {99, 44, 42}, {187, 114, 94}, {176, 96, 78}, {125, 59, 54}, {20, 13, 16}};
constexpr Rgb kFrameDark{30, 30, 30};

enum class Shape : uint8_t
{
    EndTop,    // the upper half of a button's right end, two curves
    EndBottom, // its lower half
    Corner,
    Thin, // a small box's corner
    Straight,
};
struct Small
{
    uint64_t texels;
    uint32_t width, height;
    uint64_t palette;
    Shape shape;
    // Corner: the wall to the right, the bar on top, the wall's thin line
    // beside it, the dark rows past the bar. An end: `rows` its first row.
    bool right = false, top = false, line = false;
    int rows = 0;
    bool red = false;
};
constexpr uint64_t kSilverPalette = 0xEAA223ABC2880E9Bull;
constexpr uint64_t kShopPalette = 0x62BD40B5B363B105ull;
constexpr uint64_t kBrownPalette = 0x9BE525EF84016D9Dull; // Frog Log's box
constexpr uint64_t kPanelPalette = 0x0F31A80F9F7607D0ull;
constexpr Small kSmall[] = {
    {0x3AB21E161C6260A8ull, 16u, 16u, kPalette, Shape::EndTop},
    {0x00293AC37E6E4271ull, 16u, 16u, kSilverPalette, Shape::EndTop},
    {0x7F2A15DDE49E38ADull, 16u, 16u, kPalette, Shape::EndBottom},
    {0x191AF7A26B0F50A6ull, 16u, 16u, kSilverPalette, Shape::EndBottom},
    {0xDDF1F092FF6F83F6ull, 16u, 17u, kSilverPalette, Shape::EndBottom, false, false, false, 1},
    {0xDC75331FFB65D866ull, 16u, 16u, kPalette, Shape::Corner, false, false, true, 2},
    {0x51A906A41A9AA0A2ull, 16u, 16u, kPalette, Shape::Corner, false, true, true, 2},
    {0x0ECB78E4CE537774ull, 16u, 16u, kPalette, Shape::Corner, true, true, true, 2},
    {0x35CA047DD1621324ull, 16u, 16u, kPalette, Shape::Corner, true, false, true, 2},
    {0xCBDCB60E22DEAE62ull, 16u, 16u, kSilverPalette, Shape::Corner, false, false, true, 2},
    {0xC7D33904D52F451Cull, 16u, 16u, kSilverPalette, Shape::Corner, true, false, true, 2},
    {0x828B09E5188BBDD2ull, 16u, 16u, kSilverPalette, Shape::Corner, false, true, true, 2},
    {0xAC10E97392A6BC6Cull, 16u, 16u, kSilverPalette, Shape::Corner, true, true, true, 2},
    {0x0752EB89AAD2F284ull, 16u, 16u, kSilverPalette, Shape::Corner, true, false, false, 1},
    {0x0BBF4CEFA66AD946ull, 16u, 16u, kSilverPalette, Shape::Corner, false, true, false, 1},
    {0xEFE92B69D1F283C6ull, 16u, 16u, kSilverPalette, Shape::Corner, false, false, false, 1},
    {0xF6F092134F7CEC04ull, 16u, 16u, kSilverPalette, Shape::Corner, true, true, false, 1},
    {0xCC35E96F10A452C0ull, 16u, 12u, kPalette, Shape::Straight},
    {0x718CA26BF78590C0ull, 16u, 12u, kPalette, Shape::Straight},
    {0x98B9C70714C71ACCull, 12u, 16u, kPalette, Shape::Straight},
    {0x2BF002B70813507Bull, 10u, 16u, kPalette, Shape::Straight},
    {0xE675406F378C2131ull, 10u, 16u, kPalette, Shape::Straight},
    {0x156652A38AC71630ull, 16u, 12u, kSilverPalette, Shape::Straight},
    {0x4F57D44C2561E630ull, 16u, 12u, kSilverPalette, Shape::Straight},
    {0x7E4F02D42561E630ull, 16u, 12u, kSilverPalette, Shape::Straight},
    {0xD324966E07E8BE30ull, 16u, 12u, kSilverPalette, Shape::Straight},
    {0xC20A07F02F22F425ull, 10u, 16u, kSilverPalette, Shape::Straight},
    {0x3B35BAD3C338D6B3ull, 10u, 16u, kSilverPalette, Shape::Straight},
    {0xA4FE4EDF5B6DC7ABull, 10u, 17u, kSilverPalette, Shape::Straight},
    {0x62ED8E2F5F8560EAull, 12u, 16u, kPalette, Shape::Straight},
    {0x00FA66579D97B6B2ull, 12u, 16u, kSilverPalette, Shape::Straight},
    {0x8A097C3F31905926ull, 12u, 16u, kSilverPalette, Shape::Straight},
    {0xCCD175BA9A9525F2ull, 12u, 16u, kSilverPalette, Shape::Straight},
    {0xEFA9BF261C77BDFEull, 12u, 16u, kSilverPalette, Shape::Straight},
    // The Factory's: its buttons a row less at both ends, their middle a piece.
    {0xEF5DD79B9E2C558Bull, 16u, 16u, kFactoryPalette, Shape::EndTop, false, false, false, 1},
    {0x4E3D2A38A4B992C3ull, 16u, 16u, kFactoryPalette, Shape::EndBottom, false, false, false, -1},
    {0x155CC9B7887F30FEull, 16u, 16u, kFactoryPalette, Shape::Corner, true, true, true, 2},
    {0x96C769145BBFA625ull, 16u, 16u, kFactoryPalette, Shape::Corner, false, false, true, 2},
    {0xD57B68A383B035A5ull, 16u, 16u, kFactoryPalette, Shape::Corner, false, true, true, 2},
    {0xF904D996F89D087Eull, 16u, 16u, kFactoryPalette, Shape::Corner, true, false, true, 2},
    {0x1E5486D5831D92BDull, 12u, 16u, kFactoryPalette, Shape::Straight},
    {0x671E4652C4C18D1Dull, 12u, 16u, kFactoryPalette, Shape::Straight},
    {0x4E5E52F4B6AEDD88ull, 10u, 16u, kFactoryPalette, Shape::Straight},
    {0xCEE3F283AC29B0FAull, 10u, 16u, kFactoryPalette, Shape::Straight},
    {0x589D581AA47092AAull, 6u, 16u, kFactoryPalette, Shape::Straight},
    {0xAF2CF9A502E9B92Aull, 6u, 16u, kFactoryPalette, Shape::Straight},
    {0x2E15293D41A29AF0ull, 16u, 12u, kFactoryPalette, Shape::Straight},
    {0xD63BFFA47351FAF0ull, 16u, 12u, kFactoryPalette, Shape::Straight},
    {0xB3B9589A813A07F0ull, 16u, 2u, kFactoryPalette, Shape::EndTop, false, false, false, -15},
    // The red one about the Factory's notices.
    {0x1594369B4738435Eull, 16u, 16u, kFactoryPalette, Shape::Corner, false, true, true, 2, true},
    {0x5C7BEB8E8D29AB4Cull, 16u, 16u, kFactoryPalette, Shape::Corner, true, true, true, 2, true},
    {0xF40FC1133CA6133Eull, 16u, 16u, kFactoryPalette, Shape::Corner, false, false, true, 2, true},
    {0xCD7FB7180D252EFCull, 16u, 16u, kFactoryPalette, Shape::Corner, true, false, true, 2, true},
    {0x75185253918B38C2ull, 12u, 16u, kFactoryPalette, Shape::Straight},
    {0xBE24E06EE72A8B7Aull, 12u, 16u, kFactoryPalette, Shape::Straight},
    {0xEC736D276ABBFAF0ull, 16u, 12u, kFactoryPalette, Shape::Straight},
    {0x644B8C38735F12F0ull, 16u, 12u, kFactoryPalette, Shape::Straight},
    // The shop's, its buttons as the Factory's.
    {0xB5B96664D0ED9A3Eull, 16u, 16u, kShopPalette, Shape::EndTop, false, false, false, 1},
    {0xE78B0E0640A2BA3Bull, 16u, 16u, kShopPalette, Shape::EndBottom, false, false, false, -1},
    {0xCC99A8D39E2FC42Dull, 16u, 16u, kShopPalette, Shape::Corner, false, false, true, 2},
    {0x597AC859490920FEull, 16u, 16u, kShopPalette, Shape::Corner, true, true, true, 2},
    {0x8244F6A230638DC5ull, 16u, 16u, kShopPalette, Shape::Corner, false, true, true, 2},
    {0xE787AA85F74A9F0Eull, 16u, 16u, kShopPalette, Shape::Corner, true, false, true, 2},
    {0x2CF24C9C225FF458ull, 16u, 12u, kShopPalette, Shape::Straight},
    {0xA4D5DC6356D45A58ull, 16u, 12u, kShopPalette, Shape::Straight},
    {0x706B7371478F7FF5ull, 12u, 16u, kShopPalette, Shape::Straight},
    {0xC59E71FCF8217A37ull, 12u, 16u, kShopPalette, Shape::Straight},
    // The box the Factory's materials are counted in.
    {0x174D49D0D56CF9F1ull, 16u, 16u, kPanelPalette, Shape::Thin, true, true},
    {0x009C19C9D7D8A10Eull, 16u, 16u, kPanelPalette, Shape::Thin, false, true},
    {0x2C7669058D25F431ull, 16u, 16u, kPanelPalette, Shape::Thin, true, false},
    {0x6D8159AF74FFB402ull, 16u, 16u, kPanelPalette, Shape::Thin, false, false},
    {0x9BC78C2CB4C5CAFAull, 8u, 16u, kPanelPalette, Shape::Straight},
    {0x574E785C3B30875Cull, 8u, 16u, kPanelPalette, Shape::Straight},
    {0x5D44A388C1A46D80ull, 16u, 8u, kBrownPalette, Shape::Straight},
    {0x9F20FB640BFE5580ull, 16u, 8u, kBrownPalette, Shape::Straight},
    {0x69596E8FC29BE62Eull, 16u, 8u, kBrownPalette, Shape::Straight},
    {0xF2636659701AB3D6ull, 16u, 8u, kBrownPalette, Shape::Straight},
};

// A point's colour; its alpha below 1 only in the arrows' soft edges.
struct Ink
{
    Rgb rgb;
    float alpha = 1.0f;
    Ink(const Rgb &colour, float a = 1.0f) : rgb(colour), alpha(a) {}
};
using Drawn = std::optional<Ink>;

// A wall's profile across, from its left edge; a bar's, from its top.
Rgb wallColour(const Metal &m, float across)
{
    return across < 1.0f ? m.wallLight : across < 2.0f ? m.wallMiddle : m.wallShade;
}
Rgb barColour(const Metal &m, float down)
{
    return down < 1.0f ? m.barLight : m.barShade;
}

// A button's right end, 32 texels high: the bars above and below bend into a
// wall bulging right, with a thin line inside it bulging alike.
// `round`: the shop's and the Factory's, the corners round, and the wall as far
// in as the blue behind reaches; `reach`, how much further than the wall's curve
// the outline goes at a corner, over the Factory's blue there.
Drawn endAt(const Metal &m, float x, float y, bool round, float reach)
{
    constexpr float kMiddle = 16.0f, kEdge = 0.6f;
    const bool upper = y < kMiddle;
    const float in = upper ? y : 2.0f * kMiddle - y; // from the nearer end
    const float away = kMiddle - in;
    const float bow = (away / 11.5f) * (away / 11.5f);
    const float outer = 14.2f - 3.2f * (away / 14.0f) * (away / 14.0f);
    const float inner = round ? 10.2f - 1.9f * bow : 10.9f - 2.6f * bow, line = 6.35f - 3.6f * bow;
    // Past a corner between the bar's edge, `over` it, and the wall's.
    const auto past = [](float beside, float over, float radius) {
        return beside > -radius && over > -radius && std::hypot(beside + radius, over + radius) > radius;
    };
    const float outline = outer + 1.0f + reach * (away / 14.0f) * (away / 14.0f);
    if (round ? x > outline || past(x - outline, -in, reach > 0.0f ? 3.0f : 4.0f)
             : x > outer + 1.0f - std::max(0.0f, 0.5f * (2.0f - in)))
    {
        return std::nullopt;
    }
    if (in < 2.0f || x > outer || (round && past(x - outer, 2.0f - in, 2.0f)))
    {
        return kFrameDark;
    }
    const float down = upper ? in - 2.0f : 4.0f - in; // from the bar's top
    if (x >= inner)
    {
        // The bar turns into the wall along the corner's diagonal.
        if (in < 4.0f && outer - x > in - 2.0f)
        {
            return barColour(m, down);
        }
        if (outer - x < 1.0f)
        {
            return m.wallShade;
        }
        // The light on its inner side comes in below the middle.
        const float light = upper || x - inner >= 1.0f ? 0.0f : std::min(away / 8.0f, 1.0f);
        Rgb wall;
        for (size_t i = 0; i < wall.size(); ++i)
        {
            wall[i] = m.wallMiddle[i] + (m.wallLight[i] - m.wallMiddle[i]) * light;
        }
        return wall;
    }
    if (in < 4.0f)
    {
        return barColour(m, down);
    }
    if (std::abs(x - line) < 0.72f)
    {
        return m.wallMiddle;
    }
    if (in < 5.0f || inner - x < kEdge || std::abs(x - line) < 0.72f + kEdge)
    {
        return kFrameDark;
    }
    return std::nullopt;
}

// Inside a right angle's rounded corner: `a` and `b` in from its two sides.
bool inCorner(float a, float b, float radius)
{
    return a >= 0.0f && b >= 0.0f && (a >= radius || b >= radius || std::hypot(radius - a, radius - b) <= radius);
}

Drawn cornerAt(const Small &s, const Metal &m, float x, float y)
{
    // In from the metal's outer edges.
    const float a = s.right ? 14.0f - x : x - 2.0f;
    const float b = s.top ? y - 3.0f : 13.0f - y;
    const float dark = float(s.rows);
    if (!inCorner(a + 1.0f, b + dark, 3.0f))
    {
        return std::nullopt;
    }
    if (!inCorner(a, b, 2.0f))
    {
        return m.dark;
    }
    if (!inCorner(a - 3.0f, b - 2.0f, 1.2f))
    {
        const bool wall = b >= 2.0f || a * 2.0f < b * 3.0f;
        return wall && a < 4.0f ? wallColour(m, std::clamp(s.right ? 3.0f - a : a, 0.0f, 2.9f))
                                : barColour(m, s.top ? b : 2.0f - b);
    }
    if (s.line)
    {
        // It widens where it stands on the bar.
        const float off = std::abs(a - 8.5f), foot = 0.5f * std::max(0.0f, 3.0f - b);
        if (off < 0.5f + foot)
        {
            return m.wallMiddle;
        }
        if (off < 1.5f + foot)
        {
            return m.dark;
        }
    }
    if (!inCorner(a - 4.0f, b - 3.0f, 1.0f))
    {
        return m.dark;
    }
    return std::nullopt;
}

// `a` and `b`: in from the metal's outer edges, a wall two texels wide and a
// bar three.
struct Thin
{
    Rgb bar[3], wall[2];
    float side;          // the dark line beside the wall
    float within = 1.0f; // and the one inside it
};
// The silver's inner line runs under the ground it goes around, which narrowed
// starts up to half a pixel later.
constexpr Thin kThinGold{{{210, 195, 166}, {191, 170, 126}, {114, 100, 75}}, {{201, 183, 145}, {143, 126, 94}}, 2.0f};
constexpr Thin kThinSilver{{{205, 204, 220}, {184, 183, 205}, {109, 108, 120}}, {{196, 195, 212}, {137, 136, 152}}, 1.0f, 1.5f};
Drawn thinAt(const Thin &metal, bool right, bool top, float a, float b)
{
    constexpr Rgb kInside{29, 32, 37};
    if (!inCorner(a + metal.side, b + 1.0f, metal.side + 1.5f))
    {
        return std::nullopt;
    }
    if (!inCorner(a, b, 2.0f))
    {
        return kFrameDark;
    }
    if (inCorner(a - 2.0f, b - 3.0f, 1.0f))
    {
        return inCorner(a - 2.0f - metal.within, b - 4.0f, 0.5f) ? std::nullopt : Drawn{kInside};
    }
    if (a < 2.0f && (b >= 3.0f || a * 3.0f < b * 2.0f))
    {
        return metal.wall[(right ? 2.0f - a : a) < 1.0f ? 0 : 1];
    }
    return metal.bar[size_t(std::clamp(top ? b : 3.0f - b, 0.0f, 2.9f))];
}

Drawn smallAt(const Small &s, float x, float y, bool european)
{
    const Metal &m = s.red ? (european ? kRedFrameEuropean : kRedFrame)
                     : s.palette == kSilverPalette || s.palette == kShopPalette ? kSilverFrame
                                                                                : kGoldFrame;
    const bool round = s.palette == kShopPalette || s.palette == kFactoryPalette;
    const float reach = s.palette == kFactoryPalette ? 1.3f : 0.0f;
    switch (s.shape)
    {
    case Shape::EndTop: return y < float(s.rows) ? std::nullopt : endAt(m, x, y - float(s.rows), round, reach);
    case Shape::EndBottom:
        return y >= 16.0f + float(s.rows) ? std::nullopt : endAt(m, x, y + 16.0f - float(s.rows), round, reach);
    case Shape::Thin:
        return thinAt(kThinGold, s.right, s.top, s.right ? 13.0f - x : x - 3.0f, s.top ? y - 2.0f : 14.0f - y);
    case Shape::Corner:
    case Shape::Straight: break;
    }
    return cornerAt(s, m, x, y);
}

// A place between two of a row's or a column's values.
struct Between
{
    uint32_t from, to;
    float part; // of the second
};

// What the console's texels are too few to hold of a surface: a grey picture
// of our own, tiling, kFineAcross of its pixels to a texel, that a colour is
// multiplied by (128: as it is).
class Fine
{
public:
    Fine(const unsigned char *file, size_t size)
    {
        int width = 0, height = 0, channels = 0;
        if (unsigned char *grey = stbi_load_from_memory(file, int(size), &width, &height, &channels, 1))
        {
            m_grey.assign(grey, grey + size_t(width) * size_t(height));
            m_width = width;
            m_height = height;
            stbi_image_free(grey);
        }
    }
    float at(float x, float y) const
    {
        if (m_grey.empty())
        {
            return 1.0f;
        }
        const Between column = between(x, m_width), row = between(y, m_height);
        const uint8_t *a = &m_grey[size_t(row.from) * size_t(m_width)], *b = &m_grey[size_t(row.to) * size_t(m_width)];
        const auto level = [&](const uint8_t *from) {
            return float(from[column.from]) * (1.0f - column.part) + float(from[column.to]) * column.part;
        };
        return (level(a) * (1.0f - row.part) + level(b) * row.part) / 128.0f;
    }
    // at() in two steps, for a whole picture: a row of values, and where in it
    // each column is.
    Between column(float x) const { return m_grey.empty() ? Between{} : between(x, m_width); }
    void row(float y, std::vector<float> &to) const
    {
        to.assign(size_t(std::max(m_width, 1)), 1.0f);
        if (m_grey.empty())
        {
            return;
        }
        const Between row = between(y, m_height);
        const uint8_t *a = &m_grey[size_t(row.from) * size_t(m_width)], *b = &m_grey[size_t(row.to) * size_t(m_width)];
        for (size_t x = 0; x < to.size(); ++x)
        {
            to[x] = (float(a[x]) * (1.0f - row.part) + float(b[x]) * row.part) / 128.0f;
        }
    }

private:
    static constexpr float kFineAcross = 6.0f;
    static Between between(float at, int size)
    {
        at = at * kFineAcross - 0.5f;
        const float low = std::floor(at);
        const int from = (int(low) % size + size) % size;
        return {uint32_t(from), uint32_t(from + 1 < size ? from + 1 : 0), at - low};
    }
    std::vector<uint8_t> m_grey;
    int m_width = 0, m_height = 0;
};
const Fine &woodGrain()
{
    static const Fine fine(rg_wood_grain, rg_wood_grain_size);
    return fine;
}
const Fine &boardGrain()
{
    static const Fine fine(rg_board_grain, rg_board_grain_size);
    return fine;
}

// A piece's texels blended wide enough for none of them to show: once for the
// piece, at the texels' middles, and between those at each sample. `take` says
// which of them count.
class Smooth
{
public:
    using Sum = std::array<float, 5>; // the colour and the alpha by the weight, the weight
    template <typename Take>
    Smooth(const uint8_t *texels, uint32_t width, uint32_t height, float along, float across, const Take &take)
        : m_width(int(width)), m_height(int(height)), m_sums(size_t(width) * height)
    {
        std::vector<Sum> taken(m_sums.size());
        for (size_t i = 0; i < taken.size(); ++i)
        {
            const uint8_t *t = &texels[i * 4u];
            if (take(t))
            {
                taken[i] = {float(t[0]), float(t[1]), float(t[2]), float(t[3]), 1.0f};
            }
        }
        std::vector<Sum> rows(taken.size());
        blend(taken, rows, along, 1, 0);
        blend(rows, m_sums, across, 0, 1);
    }
    Sum at(float x, float y) const
    {
        const Between column = between(x, m_width), row = between(y, m_height);
        const Sum &a = of(column.from, row.from), &b = of(column.to, row.from), &c = of(column.from, row.to), &d = of(column.to, row.to);
        Sum sum;
        for (size_t k = 0; k < sum.size(); ++k)
        {
            sum[k] = (a[k] * (1.0f - column.part) + b[k] * column.part) * (1.0f - row.part) +
                     (c[k] * (1.0f - column.part) + d[k] * column.part) * row.part;
        }
        return sum;
    }
    // at() in two steps, as Fine's.
    Between column(float x) const { return between(x, m_width); }
    void row(float y, std::vector<Sum> &to) const
    {
        const Between row = between(y, m_height);
        to.resize(size_t(m_width));
        for (uint32_t x = 0; x < uint32_t(m_width); ++x)
        {
            for (size_t k = 0; k < to[x].size(); ++k)
            {
                to[x][k] = of(x, row.from)[k] * (1.0f - row.part) + of(x, row.to)[k] * row.part;
            }
        }
    }

private:
    static Between between(float at, int size)
    {
        at = std::clamp(at - 0.5f, 0.0f, float(size - 1));
        const int from = int(at);
        return {uint32_t(from), uint32_t(std::min(from + 1, size - 1)), at - float(from)};
    }
    const Sum &of(uint32_t x, uint32_t y) const { return m_sums[size_t(y) * size_t(m_width) + size_t(x)]; }
    void blend(const std::vector<Sum> &from, std::vector<Sum> &to, float wide, int stepX, int stepY) const
    {
        constexpr int kReach = 3;
        float weights[kReach + 1];
        for (int i = 0; i <= kReach; ++i)
        {
            weights[i] = std::exp(-0.5f * float(i * i) / (wide * wide));
        }
        for (int y = 0; y < m_height; ++y)
        {
            for (int x = 0; x < m_width; ++x)
            {
                Sum &sum = to[size_t(y) * size_t(m_width) + size_t(x)];
                for (int i = -kReach; i <= kReach; ++i)
                {
                    const int tx = x + i * stepX, ty = y + i * stepY;
                    if (tx < 0 || ty < 0 || tx >= m_width || ty >= m_height)
                    {
                        continue;
                    }
                    const Sum &one = from[size_t(ty) * size_t(m_width) + size_t(tx)];
                    for (size_t k = 0; k < sum.size(); ++k)
                    {
                        sum[k] += weights[std::abs(i)] * one[k];
                    }
                }
            }
        }
    }
    int m_width, m_height;
    std::vector<Sum> m_sums;
};

// The fine grain of a piece of wood `wide` texels across. The next piece's is
// not this one's going on: it fades out before the sides, where a step would
// show.
float woodFine(float x, float y, float wide)
{
    constexpr float kFade = 4.0f;
    return 1.0f + (woodGrain().at(x, y) - 1.0f) * std::clamp(std::min(x, wide - x) / kFade, 0.0f, 1.0f);
}

// The edge down the screen's left: its narrow strip right of the line has no
// fine grain, which showed in bars where the strip bulges about an icon.
constexpr uint32_t kEdgeWide = 56u;
constexpr float kWoodWide = 50.0f;

// The wood: the piece's own brown texels, blended longer along the grain; the
// texels of other bands are left out.
class Grain
{
public:
    // `darkest`: the red under which a brown is a line's shade, not the wood.
    Grain(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, int darkest = 66, bool olive = false)
        : m_wide(width == kEdgeWide ? kWoodWide : float(width)), m_mean(olive ? kOlive : kWood),
          m_wood(texels.data(), width, height, 1.3f, 0.8f, [&](const uint8_t *t) {
              // Brown: red well over blue, and not the gold.
              return t[3] >= 0x70u && (olive ? isOlive(t) : t[0] >= darkest && isBrown(t));
          })
    {
    }
    // The same with the fine grain, for grained().
    Grain fine() const
    {
        Grain with = *this;
        with.m_fine = true;
        return with;
    }
    Rgb at(float x, float y) const
    {
        const Smooth::Sum wood = m_wood.at(x, y);
        // Few brown texels about: the mean makes up the rest.
        const float rest = std::max(0.0f, 1.0f - wood[4]);
        const float fine = m_fine ? woodFine(x, y, m_wide) : 1.0f;
        Rgb colour;
        for (size_t c = 0; c < 3u; ++c)
        {
            colour[c] = std::min((wood[c] + rest * m_mean[c]) / (wood[4] + rest) * fine, 255.0f);
        }
        return colour;
    }

private:
    float m_wide;
    bool m_fine = false;
    Rgb m_mean;
    Smooth m_wood;
};

// The curve's lower part reaches as far in at the piece's foot as the next
// one's upper part starts at its top, to meet in a point.
constexpr float kLower = 19.2f / 18.8f;

// The wooden edge down the menu's left side: a gold line between dark ones,
// and at each icon a hole with a gold curve and the wood's outer side bulging
// about it. The game cuts it from its sheet at one of two columns.
struct Edge
{
    uint64_t texels;
    uint32_t width, height;
    float column; // the first texel's, from the sheet's cut
    bool icon;    // with a hole; or the plain end, a curve's upper part at its top
    float slot = 29.0f;    // the cord's right side
};
constexpr Edge kEdges[] = {
    {0x5218FFFA34977433ull, 56u, 38u, 0.0f, true},
    {0x93A697A9AEA8F298ull, 56u, 38u, 1.0f, true},
    {0x0D2EA3F0CB56ED81ull, 56u, 72u, 1.0f, false},
    {0x10C7861847967493ull, 56u, 72u, 0.0f, false},
};

Rgb mixed(const Rgb &a, const Rgb &b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

// The hole's rim: dark above, where the wood's edge is in shadow, lit below.
struct Rim
{
    Rgb shadow, pink, lit;
};
constexpr Rim kWoodRim{{70, 35, 19}, {131, 94, 78}, {146, 130, 99}};
Rgb holeRim(float dx, float dy, const Rgb &wood, const Rim &rim = kWoodRim)
{
    const Rgb &kShadow = rim.shadow, &kPink = rim.pink, &kLit = rim.lit;
    struct Stop
    {
        float degrees;
        const Rgb *colour; // none: the wood
    };
    const Stop kStops[] = {{-180, &kShadow}, {-75, &kShadow}, {-35, nullptr}, {0, &kPink},   {25, &kLit},
                               {65, &kLit},      {90, &kPink},    {120, &kPink},  {140, nullptr}, {180, &kShadow}};
    const float degrees = std::atan2(dy, dx) * 57.29578f;
    size_t i = 1;
    while (i + 1u < std::size(kStops) && degrees > kStops[i].degrees)
    {
        ++i;
    }
    const Stop &a = kStops[i - 1u], &b = kStops[i];
    return mixed(a.colour ? *a.colour : wood, b.colour ? *b.colour : wood,
                 (degrees - a.degrees) / (b.degrees - a.degrees));
}

Drawn edgeAt(const Edge &e, const Rgb &wood, float x, float y)
{
    constexpr Rgb kOutline{30, 30, 30}, kUnder{67, 34, 18}, kLine{56, 37, 26}, kPink{131, 94, 78};
    x += e.column;
    if (x < 1.0f || (!e.icon && y >= 71.0f))
    {
        return std::nullopt;
    }
    if (e.icon)
    {
        const float dx = x - 26.0f, dy = y - 19.0f, out = std::hypot(dx, dy) - 16.1f;
        if (out < 0.0f)
        {
            return std::nullopt;
        }
        if (out < 1.0f && std::abs(dx) > 3.0f)
        {
            return holeRim(dx, dy, wood);
        }
    }
    // The slot the cord between the icons shows through.
    if (x >= 24.0f && x < e.slot)
    {
        return std::nullopt;
    }
    if (x >= e.slot && x < e.slot + 1.0f)
    {
        return kPink;
    }
    const float bulge = e.icon ? 24.81f - std::hypot(x - 29.48f, y - 19.42f) : -1.0f;
    const float depth = std::max(51.0f - x, bulge);
    if (depth < 0.0f)
    {
        return std::nullopt;
    }
    if (depth < 1.0f)
    {
        return kOutline;
    }
    if (depth < 2.0f)
    {
        return kUnder;
    }
    const bool curved = x > 30.0f && (e.icon || (y < 19.2f && x < 47.0f)); // the end's stops at the line
    const float past = curved ? std::hypot(x - 26.75f, (y - 19.2f) * (y > 19.2f ? kLower : 1.0f)) - 21.8f : 9.0f; // outside the curve
    // Off the straight line, which goes on by itself once the end's curve met it.
    const float line = past > 0.0f || (!e.icon && y > 9.0f) ? std::abs(x - 46.5f) : 9.0f;
    const float near = std::min(std::abs(past), line);
    return near < 0.55f ? kGold : near < 1.5f ? kLine : wood;
}

// The corner over the wooden edge: a ring for the chosen icon, a thick gold
// band about it, three struts between them and the channel of the cord that
// joins the icons; and the edge along the screen's top, which goes on from it.
// Both in the corner's texels, whose columns are the edge's.
struct Corner
{
    uint64_t texels;
    uint32_t width, height;
    float column;
};
constexpr float kAlongTop = 200.0f; // any column past the corner
constexpr Corner kCorners[] = {
    {0x2B6AF555F5A1F9AAull, 106u, 74u, 0.0f},      {0x10CC19875370EFC7ull, 106u, 75u, 1.0f},
    {0x41C20E3A5031AF3Full, 65u, 20u, kAlongTop},
    {0x55E8487C945BA748ull, 64u, 20u, kAlongTop},
    {0x9A8A27EB78C991BBull, 64u, 20u, kAlongTop},
    {0xF17065A02BB55EC3ull, 65u, 20u, kAlongTop},
};

// The thin line from a band's cut end to the edge's first point: along the
// curve an icon above the first would have and, from where that is as steep as
// the cut (`steep` columns a row), straight on along it, for the two to meet
// with no corner. From the curve's middle, how far outside the line's middle.
constexpr float kStrokeHalf = 0.55f;
float strokeOff(float x, float y, float steep)
{
    return (x * steep > y ? (x + steep * y) / std::hypot(1.0f, steep) : std::hypot(x, y)) - 21.8f;
}

Drawn cornerPieceAt(const Corner &c, const Rgb &wood, float x, float y, float stretch)
{
    constexpr Rgb kOutline{30, 30, 30}, kUnder{62, 32, 18}, kLine{56, 37, 26}, kShadow{70, 35, 19};
    constexpr Rgb kEdgeUnder{67, 34, 18}; // edgeAt's
    constexpr float kFar = 100.0f;
    constexpr Rgb kLightEdge{210, 195, 166}, kSideShade{143, 127, 96}, kPink{131, 94, 78}, kLit{150, 134, 104};
    x = x * stretch + c.column;
    if (x < 1.0f || y < 1.0f)
    {
        return std::nullopt;
    }
    // The ring, lit from the upper left.
    const float rx = x - 69.0f, ry = y - 34.5f, radius = std::hypot(rx, ry);
    if (radius < 17.0f)
    {
        return std::nullopt;
    }
    if (radius < 18.0f)
    {
        return kOutline;
    }
    if (radius < 22.0f)
    {
        const float facing = -(rx + ry) / (radius * 1.41421f); // 1 at the upper left
        const float inner = radius - 18.0f, outer = 22.0f - radius;
        if (inner < 0.7f + 0.7f * facing || outer < 0.7f - 0.7f * facing)
        {
            return kShade;
        }
        const float lit = facing > 0.0f ? 1.0f - (outer - 0.4f) : 1.0f - (inner - 0.4f);
        return mixed(kGold, kLight, lit * std::min(std::abs(facing) * 2.0f, 1.0f));
    }
    // The band: `in` from its lit side, `out` past its shaded one, which the
    // bar along the top and the line down the edge go on from.
    const float squeezed = 19.2f / (float(c.height) - 55.2f); // the curve's, to reach the piece's foot
    const float stroke = strokeOff(x - 26.75f, (y - 55.2f) * squeezed, 1.0f / squeezed);
    const float cut = y < 40.0f ? (x + y - 112.5f) / 1.41421f : x > 30.0f ? stroke + kStrokeHalf : -kFar; // none left of the curve's middle
    const float bend = std::hypot(std::max(x - 74.0f, 0.0f), std::max(y - 40.0f, 0.0f)) - 21.0f;
    const float in = std::min({bend, cut, y - 12.0f});
    const float ox = std::max(x - 70.0f, 0.0f), oy = std::max(y - 36.0f, 0.0f), away = std::hypot(ox, oy);
    const float turn = away > 0.0f ? (oy / away) * (oy / away) : 0.0f;
    const float metal = std::min(away - 31.0f, y - 14.0f);
    const bool bar = y - 14.0f < away - 31.0f;
    if (in > 0.0f && metal < 0.0f)
    {
        // By its cut end the shade stops at the edge's line, and the light goes
        // on into the thin one.
        if (x < 47.05f && y > 60.0f)
        {
            return in < 1.0f ? mixed(kLightEdge, kGold, (y - 64.0f) / 3.0f) : kGold;
        }
        return metal > -1.0f ? (bar ? kShade : mixed(kSideShade, kShade, turn)) : in < 1.0f ? kLightEdge : kGold;
    }
    const float out = std::min(metal, x - 47.0f);
    if (out > 0.0f)
    {
        // Down the edge: its line's width and its shade, for the two to meet.
        const bool down = metal >= x - 47.0f;
        if (down && x < 47.05f && y > 67.0f)
        {
            return kGold;
        }
        const float wide = metal < x - 47.0f && !bar ? 3.0f + turn : 4.0f;
        if (out > wide)
        {
            return std::nullopt;
        }
        return out > wide - 1.0f ? kOutline : out < 1.0f ? kLine : out > wide - 2.0f ? (down ? kEdgeUnder : kUnder) : wood;
    }
    // The struts: right, down and between the two.
    if (x > 88.0f && y > 33.0f && y < 38.0f && in < 0.0f)
    {
        return y < 34.0f || y >= 37.0f ? kLine : y < 35.0f ? kLightEdge : y < 36.0f ? kGold : kShade;
    }
    if (y > 54.0f && x > 66.0f && x < 71.0f && in < 0.0f)
    {
        return x < 67.0f || x >= 70.0f ? kLine : x < 68.0f ? kLight : x < 69.0f ? kGold : kSideShade;
    }
    if (x > 80.0f && y > 47.0f && in < 0.0f)
    {
        const float across = std::abs(x - y - 33.7f) / 1.41421f;
        if (across < 1.7f)
        {
            return across < 0.8f ? kGold : kLine;
        }
    }
    if (radius < 23.0f || (y < 67.0f && in > -1.0f))
    {
        return kLine;
    }
    // The cord's channel: up from the edge's slot, bending into the ring.
    if (x < 48.0f && y > 30.0f)
    {
        // Off each side, square to it.
        const auto off = [&](float left, float a, float b, float from) {
            const float dx = (left + a - x) / a, dy = std::max(from - y, 0.0f) / b, level = std::hypot(dx, dy);
            const float slope = std::hypot(dx / a, dy / b) / std::max(level, 1e-3f);
            return (1.0f - level) / std::max(slope, 1e-3f); // above 0 inside, to its right
        };
        const float outer = off(24.0f, 34.0f, 33.5f, 66.0f), inner = off(29.0f, 38.5f, 34.0f, 68.0f);
        if (outer <= 0.0f && outer > -1.0f)
        {
            return kShadow;
        }
        if (outer > 0.0f && inner <= 0.0f)
        {
            return std::nullopt;
        }
        if (inner > 0.0f && inner < 1.0f)
        {
            return mixed(kLit, kPink, (y - 52.0f) / 8.0f);
        }
    }
    // The first curve of the edge, its lower part, and its line. It comes to
    // its point at the piece's foot, a row lower in one of the two cuts.
    if (y > 65.0f && x > 30.0f)
    {
        const float line = stroke > 0.0f && y > 67.0f ? std::abs(x - 46.5f) : 9.0f;
        const float near = std::min(std::abs(stroke), line);
        if (near < 1.5f)
        {
            return near < kStrokeHalf ? kGold : kLine;
        }
    }
    return wood;
}

// The same corner and edge in the silver of the save menu, over plates of
// metal held by ribs; and the Factory's edge, in its olive wood, with the
// button that starts it and the plate of its title. Its light runs along the metal as no plain colour does:
// here the drawing says which part a point is on, and Guided takes the colour
// from the game's own texels of that part.
struct Silver
{
    uint64_t texels;
    uint32_t width, height;
    enum Kind { Turn, Top, Edge, Start, Title, Level, Rail } kind;
    // The edge's: the middles of the icons' holes above and below, the second
    // a hole or only the curve that leads to it; its left frame's first row;
    // and the bars across, drawn straight, that the game's texels already
    // are: rows up to `barTop`, as far as `topRight`, and from `barBottom`.
    // A title's `hole`: its first column in the whole title.
    float hole = 0.0f, next = 0.0f;
    bool nextHole = false;
    float frame = 0.0f, barTop = 0.0f, topRight = 0.0f, barBottom = 0.0f, bottomRight = 0.0f;
    uint64_t palette = kSilverPalette;
};
constexpr float kNowhere = 1000.0f;
constexpr uint64_t kBoardPalette = 0xB27C063122DD6F68ull; // the Revelation Flow's board
constexpr Silver kSilvers[] = {
    {0x92458108CBC7C1BFull, 106u, 75u, Silver::Turn},
    {0x7CAF6FFB7EFC1F90ull, 64u, 20u, Silver::Top},
    {0xD10179458007649Cull, 64u, 20u, Silver::Top},
    {0x6374CD8EFD691EDFull, 65u, 20u, Silver::Top},
    {0xABC8D1BB2F199256ull, 56u, 38u, Silver::Edge, -1.0f, 37.0f, true, kNowhere, 4.0f, 9.0f, 32.0f, 9.0f},
    {0x7AAE5B47DB5B7BBFull, 56u, 36u, Silver::Edge, -1.0f, 37.0f, false, 18.5f, 4.0f, 9.0f, 31.0f, 50.0f},
    {0xD68EFC6212EB19A7ull, 56u, 38u, Silver::Edge, -kNowhere, kNowhere * 3.0f, false, 0.0f, 5.0f, 50.0f, 33.0f, 50.0f},
    {0x0014DD780D249AF2ull, 56u, 20u, Silver::Edge, 19.0f, kNowhere, false, kNowhere, 0.0f, 0.0f, 14.0f, 9.0f},
    {0xAB2EF5A914E229AFull, 56u, 38u, Silver::Edge, -1.0f, 37.0f, true, kNowhere, 4.0f, 10.0f, 32.0f, 10.0f, kFactoryPalette},
    {0xAD7D6547642FC818ull, 56u, 30u, Silver::Edge, -1.0f, 37.0f, false, 18.5f, 4.0f, 10.0f, kNowhere, 0.0f, kFactoryPalette},
    {0x2D408639056DD9AAull, 56u, 50u, Silver::Edge, -kNowhere, kNowhere * 3.0f, false, 0.0f, 0.0f, 0.0f, kNowhere, 0.0f, kFactoryPalette},
    {0x55A436A9ADC25FC9ull, 56u, 10u, Silver::Edge, -kNowhere, kNowhere * 3.0f, false, 0.0f, 0.0f, 0.0f, kNowhere, 0.0f, kFactoryPalette},
    {0xA280C307F52F649Aull, 56u, 20u, Silver::Edge, 19.0f, kNowhere, false, kNowhere, 0.0f, 0.0f, 14.0f, 10.0f, kFactoryPalette},
    {0x9A9E42E8AD213912ull, 56u, 62u, Silver::Start, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kFactoryPalette},
    {0x02F6D009C755A6B7ull, 202u, 46u, Silver::Title, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kFactoryPalette},
    {0xED325CB224337620ull, 202u, 46u, Silver::Title, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kBoardPalette},
    {0x5AD59A7C9F9281D3ull, 49u, 22u, Silver::Level, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kFactoryPalette},
    {0x99809A415E027E7Cull, 48u, 22u, Silver::Level, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kFactoryPalette},
    {0x297EC6F361813F46ull, 180u, 44u, Silver::Title, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kShopPalette},
    // The same in three, as the European layouts draw it.
    {0xDA21B331B5CCA82Full, 112u, 44u, Silver::Title, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kShopPalette},
    {0x25BB9F473E0DDD66ull, 34u, 44u, Silver::Title, 112.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kShopPalette},
    {0x8FDDB2D8CB336E0Full, 34u, 44u, Silver::Title, 146.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kShopPalette},
    {0x78A2C8A1483EFFEDull, 65u, 22u, Silver::Level, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kShopPalette},
    {0xA998BADB7183C2D7ull, 64u, 22u, Silver::Level, 0.0f, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, kShopPalette},
    {0x3812ABE141BC3C9Dull, 56u, 96u, Silver::Rail, 0.0f, 0.0f, false, 79.5f, 0.0f, 0.0f, 91.0f, 51.0f, kShopPalette},
    {0xA2914B0BCD107A31ull, 56u, 38u, Silver::Edge, -kNowhere, kNowhere * 3.0f, false, 0.0f, 5.0f, 51.0f, 33.0f, 51.0f, kShopPalette},
};

// The parts, in colours far from each other and from the gold drawing's; the
// strip under the band, where it narrows to nothing, nearest the dark ones.
constexpr Rgb kPlate = kWood, kRib{90, 120, 200}, kRibEdge{90, 200, 90}, kRibSide{200, 20, 20}, kSlotSide{10, 90, 10},
              kStrip{70, 60, 90};

// By how far inside a rib a point is: its lit edge, and its shadow beside it.
Rgb ribAt(float inside)
{
    return inside <= -1.0f ? kPlate : inside <= 0.0f ? kRibSide : inside < 1.0f ? kRibEdge : kRib;
}

// How far inside the corner's ribs a point is, from -1 on a plate.
float cornerRib(float x, float y)
{
    float in = -1.0f;
    const auto add = [&](float d) { in = std::max(in, d); };
    const float ring = std::hypot(x - 68.0f, y - 34.5f), slot = std::hypot(57.0f - x, 66.0f - y);
    const bool left = y > 60.0f ? x < 24.0f : slot > 33.5f; // of the cord's channel
    // About the ring, and the ribs that run into it: from the upper left, from
    // above, and along the band to the right.
    if (y < 20.0f || (x < 68.0f && y < 36.0f))
    {
        add(26.5f - ring);
    }
    if (x < 42.0f && y < 34.0f)
    {
        add(std::min(x - y - 7.5f, 16.5f - x + y) / 1.41421f);
    }
    if (x < 50.0f && y < 41.0f && left)
    {
        add(std::min(x - 36.0f, y - 23.0f));
    }
    if (y < 12.0f)
    {
        add(std::min(x - 65.0f, 71.0f - x));
    }
    if (x > 85.0f && y < 18.0f)
    {
        add(std::max(x - 100.0f, std::min((x + y - 105.5f) / 1.41421f, y - 6.0f)));
    }
    // Along the channel, and the rib from the left.
    if (left && y > 32.0f && x < 46.0f)
    {
        if (y < 52.0f)
        {
            add(40.0f - slot);
        }
        if (x < 24.0f && y < 60.0f)
        {
            add(std::min(y - 39.9f - 0.39f * x, 46.0f + 0.385f * x - y) * 0.93f);
        }
        if (y > 47.0f)
        {
            add(x - 18.0f - std::clamp((59.0f - y) * 0.17f, 0.0f, 1.2f));
            add(22.0f - std::hypot(x - 25.0f, y - 94.0f)); // into the rib about the first icon, in the piece under it
        }
    }
    return in;
}

// The left of the Factory's edge, by the curves' middles above and below: the
// rib beside the cord, the plate it lies on.
Rgb factoryRib(float x, float y, float above, float below, float frame)
{
    float in = std::max(22.0f - std::hypot(x - 26.0f, y - above), 22.0f - std::hypot(x - 26.0f, y - below));
    in = y > frame ? std::max(in, x - 19.0f) : in;
    return in > 0.0f && x > 23.0f ? kSlotSide : ribAt(in);
}

// The Factory's Run, by itself at the edge's foot: a hole in a plate of its
// own that runs in from the left, between two lines.
std::optional<Rgb> factoryStart(float x, float y)
{
    constexpr Rgb kOutline{30, 30, 30}, kUnder{67, 34, 18}, kLine{56, 37, 26};
    constexpr float kMiddle = 31.5f, kAbove = -7.0f, kBelow = 69.0f;
    if (x < 1.0f)
    {
        return std::nullopt;
    }
    const float dx = x - 26.0f, dy = y - 31.0f, out = std::hypot(dx, dy) - 16.1f;
    if (out < 0.0f)
    {
        return std::nullopt;
    }
    if (out < 1.0f)
    {
        return holeRim(dx, dy, kPlate);
    }
    const float depth = std::max(51.0f - x, 24.81f - std::hypot(x - 29.48f, y - 31.42f));
    if (depth < 2.0f)
    {
        return depth < 0.0f ? std::nullopt : std::optional<Rgb>(depth < 1.0f ? kOutline : kUnder);
    }
    const float past = std::hypot(std::max(x - 26.75f, 0.0f), y - kMiddle) - 22.0f;
    float near = std::abs(past);
    if (past > 0.0f)
    {
        const float next = std::hypot(x - 26.75f, y - (y < kMiddle ? kAbove : kBelow)) - 21.8f;
        near = std::min({near, x > 30.0f && x < 47.0f ? std::abs(next) : 9.0f, std::abs(x - 46.5f)});
        if (near >= 1.5f && x < 29.0f)
        {
            return x >= 28.0f ? std::optional<Rgb>(Rgb{131, 94, 78})
                   : x >= 24.0f ? std::nullopt
                                : std::optional<Rgb>(factoryRib(x, y, -kNowhere, kNowhere, 0.0f));
        }
    }
    return near < 0.55f ? kGold : near < 1.5f ? kLine : x > 47.0f ? kStrip : kPlate;
}

// How far outside a rectangle with round corners a point is, and which way.
struct Off
{
    float distance, x, y;
};
Off offBox(float x, float y, float left, float top, float right, float bottom, float round)
{
    const float cx = (left + right) * 0.5f, cy = (top + bottom) * 0.5f;
    const float dx = std::abs(x - cx) - (right - cx - round), dy = std::abs(y - cy) - (bottom - cy - round);
    const float sideX = x < cx ? -1.0f : 1.0f, sideY = y < cy ? -1.0f : 1.0f;
    if (dx > 0.0f && dy > 0.0f)
    {
        const float d = std::hypot(dx, dy);
        return {d - round, sideX * dx / d, sideY * dy / d};
    }
    return dx > dy ? Off{dx - round, sideX, 0.0f} : Off{dy - round, 0.0f, sideY};
}

// The title's plate: a band of gold under it which climbs, right of the word,
// in two bends to the thin one that goes on along the screen's top. A side of
// the band is level, a bend up, a bend back and level again; how far under it
// a point is.
struct Climb
{
    float x0, low, round0, x1, high, round1; // where each bend starts, its radius
    float under(float x, float y) const
    {
        const float y0 = low - round0, y1 = high + round1;
        if (x <= x0)
        {
            return y - low;
        }
        if (x >= x1)
        {
            return y - high;
        }
        return (x1 - x0) * (y - y0) > (y1 - y0) * (x - x0) ? std::hypot(x - x0, y - y0) - round0
                                                          : round1 - std::hypot(x - x1, y - y1);
    }
};
constexpr Climb kBandTop{167.0f, 33.0f, 23.8f, 198.0f, 14.0f, 11.0f}, kBandFoot{170.0f, 39.0f, 24.6f, 202.0f, 16.0f, 9.2f},
    kBandEdge{169.0f, 43.0f, 30.7f, 203.0f, 20.0f, 5.9f};
constexpr float kWordLeft = 51.0f, kWordRight = 157.0f;
// The shop's, narrower and with a longer bend, its left end cut lower.
constexpr Climb kShopTop{143.77f, 33.0f, 25.84f, 175.81f, 14.0f, 10.72f}, kShopFoot{145.9f, 39.0f, 29.39f, 178.49f, 16.0f, 5.46f},
    kShopEdge{147.51f, 43.0f, 31.5f, 180.2f, 20.0f, 3.17f};

// The band's left end is cut aslant, the Factory's a little steeper, and goes
// on as the edge's thin line to the point where the first icon's own curve
// starts, in the piece under the title.
constexpr float kStrokeFoot = 46.0f;
float titleStroke(float x, float y, bool shop)
{
    return strokeOff(x - 26.75f, y - (kStrokeFoot - 19.2f), shop ? 1.0f : 0.91f);
}

std::optional<Rgb> factoryTitle(float x, float y, bool shop)
{
    constexpr Rgb kOutline{30, 30, 30}, kUnder{67, 34, 18}, kLine{56, 37, 26};
    constexpr float kBelow = 65.0f; // the first curve's middle
    // The game lays the title a little left of the edge under it.
    x += !shop && x > 24.0f && x < 56.0f ? 0.09f * std::clamp((y - 40.0f) / 4.0f, 0.0f, 1.0f) : 0.0f;
    if (x < 1.0f || y < 1.0f || (x >= 24.0f && x < (shop ? 29.0f : 28.0f)))
    {
        return std::nullopt;
    }
    if (x < 24.0f)
    {
        return factoryRib(x, y, -kNowhere, kBelow, 0.0f);
    }
    if (x < (shop ? 30.0f : 29.0f))
    {
        return Rgb{131, 94, 78};
    }
    const float stroke = titleStroke(x, y, shop), cut = stroke + kStrokeHalf;
    const float top = std::min((shop ? kShopTop : kBandTop).under(x, y), cut);
    const float foot = (shop ? kShopFoot : kBandFoot).under(x, y);
    if (top >= 0.0f && foot < 0.0f)
    {
        // By the cut end the shade stops at the edge's line, and the light goes
        // on into the thin one.
        const bool shade = foot > -1.0f && x >= 47.05f;
        return shade && x < 56.0f ? kShade : top < 1.0f ? kLight : shade ? kShade : kGold;
    }
    if (foot >= 0.0f && x >= 47.0f)
    {
        const float edge = std::max((shop ? kShopEdge : kBandEdge).under(x, y), -kNowhere), in = std::max(-edge, 51.0f - x);
        return in < 0.0f                  ? std::nullopt
               : in < 1.0f                ? std::optional<Rgb>(kOutline)
               : in < 2.0f                ? std::optional<Rgb>(kUnder)
               : foot < 1.0f || x < 48.0f ? std::optional<Rgb>(kLine)
                                          : std::optional<Rgb>(kStrip);
    }
    float near = top < 0.0f && y <= 39.0f ? 0.6f - top : 9.0f;
    if (x < 48.0f && y > 39.0f)
    {
        near = std::min({near, std::abs(stroke), std::abs(x - 46.5f)});
    }
    return near < 0.55f ? kGold : near < 1.5f ? kLine : kPlate;
}

// The board's frame: its title's plate, which is the Factory's title a row
// higher, its left end round.
constexpr uint64_t kBoardFrame[] = {0xBA76B9FD57BA7341ull, 0x3A7EA17DD588C8BFull, 0xEDD2D75F2522E58Bull};
constexpr uint64_t kBoardTitle = 0xED325CB224337620ull;
std::optional<Rgb> boardTitle(float x, float y)
{
    constexpr Rgb kOutline{30, 30, 30}, kUnder{67, 34, 18}, kLine{56, 37, 26};
    constexpr float kShift = 1.0f;
    // How far in from the left end, its sides at a column and a row.
    const auto end = [&](float left, float top, float round) {
        return -offBox(x, y, left, top, kNowhere, kNowhere, round).distance;
    };
    const bool left = x < 100.0f;
    const float top = left ? end(15.0f, 32.0f, 6.0f) : kBandTop.under(x + kShift, y + 1.0f);
    const float foot = left ? end(17.0f, 38.0f, 2.5f) : kBandFoot.under(x + kShift, y + 1.0f);
    const float edge = left ? end(21.0f, 42.0f, 1.5f) : kBandEdge.under(x + kShift, y + 1.0f);
    if (top < 0.0f)
    {
        return top > -1.0f ? kLine : kPlate;
    }
    if (foot < 0.0f)
    {
        return top < 1.0f ? kLight : foot > -1.0f ? kShade : kGold;
    }
    return edge >= 0.0f    ? std::nullopt
           : edge > -1.0f  ? std::optional<Rgb>(kOutline)
           : edge > -2.0f  ? std::optional<Rgb>(kUnder)
           : foot < 1.0f   ? std::optional<Rgb>(kLine)
                           : std::optional<Rgb>(kStrip);
}

// The bars across the edge, each with a light line by a dark one at both its
// sides and, in a dark hollow, rivets lit from the upper left. They go on from a
// piece to the next. None off them.
constexpr Rgb kBar{150, 150, 250}, kBarLight{230, 60, 230}, kBarDark{10, 10, 160}, kHollow{10, 200, 200}, kRivetLight{131, 133, 146},
    kRivetDark{54, 57, 66};
// The shop's two icons in one piece.
constexpr float kRailFirst = 21.0f, kRailSecond = 59.0f, kRailApart = 38.0f, kRailMiddle = 40.0f, kRailShort = 10.0f;
std::optional<Rgb> barAt(const Silver &s, float x, float y, const Rgb &on)
{
    constexpr Rgb kUnder{67, 34, 18}; // the strip's dark side: only the bar's lines cross it
    if (on != kPlate && on != kUnder)
    {
        return std::nullopt;
    }
    constexpr float kHalf = 5.0f; // a bar's height
    const bool above = y < s.barTop && x < s.topRight, below = y >= s.barBottom && x < s.bottomRight;
    // The middle of the bar: of the shop's two by its icons too.
    const float middle = above                                       ? s.barTop - kHalf
                         : below                                     ? s.barBottom + kHalf
                         : s.kind == Silver::Rail && x < kRailShort ? (y < kRailMiddle ? kRailFirst : kRailSecond)
                                                                     : kNowhere;
    const float dy = y - middle, in = kHalf - std::abs(dy); // from the bar's side
    if (in <= 0.0f)
    {
        return std::nullopt;
    }
    if (in < 2.0f)
    {
        return in < 1.0f ? kBarDark : kBarLight;
    }
    if (on == kUnder)
    {
        return std::nullopt;
    }
    const float column = s.palette == kSilverPalette ? 0.0f : 1.0f;
    const bool whole = above ? s.topRight > 24.0f : below && s.bottomRight > 24.0f;
    const float dx = !whole ? x - 6.0f - column : x < 26.0f ? x - 20.0f - column : x - 32.0f - column;
    if (std::max(std::abs(dx), std::abs(dy)) < 2.0f)
    {
        const float off = offBox(dx, dy, -1.0f, -1.0f, 1.0f, 1.0f, 0.4f).distance;
        return off < 0.0f ? mixed(kRivetLight, kRivetDark, (dx + dy + 1.2f) / 2.4f) : kHollow;
    }
    return x < 1.0f + column ? kBarLight : kBar;
}
// The rivets have their colour already, not the texels'.
bool isRivet(const Rgb &part)
{
    return std::abs(part[0] - part[1]) < 4.0f && part[2] > part[0] && part[0] >= kRivetDark[0] && part[0] <= kRivetLight[0];
}

// How the thin lines and the holes' rims are toned. The console's darken down
// each piece and start light again at the next: drawn sharp, a line in patches.
struct LineTones
{
    Rgb gold, line, slot, strip, under; // the strip right of the line, and its dark side
    Rim rim;
    Rgb light, shade; // the title's band's, by its cut end
};
constexpr LineTones kSilverTones{kSilverFrame.wallMiddle, {42, 44, 56}, {104, 108, 126}, {65, 71, 95}, {50, 56, 74}, {{49, 56, 74}, {110, 113, 129}, {134, 135, 150}}, {204, 204, 219}, {108, 106, 120}},
    kFactoryTones{{196, 174, 129}, {52, 49, 42}, {111, 106, 93}, {82, 79, 55}, {63, 58, 42}, {{53, 49, 38}, {118, 114, 103}, {142, 139, 137}}, {207, 190, 152}, {115, 103, 77}};

// Which part of the silver piece a point is on; `own` on the straight bars.
std::optional<Rgb> silverPart(const Silver &s, float x, float y, bool &own)
{
    own = false;
    if (s.kind == Silver::Start)
    {
        return factoryStart(x, y);
    }
    if (s.kind == Silver::Title && s.palette == kBoardPalette)
    {
        // The word reaches over the band's climb, and in Spanish over its left
        // end: its texels there are the game's own, for the typeface to go over.
        const std::optional<Rgb> part = boardTitle(x, y);
        own = (x >= 22.0f && x < 158.0f) || (x >= 17.0f && x < 170.0f && y < 31.0f && part == kPlate);
        return part;
    }
    if (s.kind == Silver::Title || s.kind == Silver::Level)
    {
        // Along the word, all of it level, the game's own texels.
        const bool shop = s.palette == kShopPalette;
        x += s.kind == Silver::Title ? s.hole : 0.0f;
        own = s.kind == Silver::Title &&
              (shop ? x >= 44.0f && x < 125.0f && (x >= 54.0f || y < 33.0f) : x >= kWordLeft && x < kWordRight);
        return factoryTitle(s.kind == Silver::Level ? x + 210.0f : x, y, shop);
    }
    const bool factory = s.palette == kFactoryPalette || s.palette == kShopPalette; // a texel to the right
    // The last rows of the title's stroke are in the shop's piece under it.
    constexpr float kRailAbove = 44.0f;
    if (s.kind == Silver::Rail && y + kRailAbove < kStrokeFoot && x > 31.0f && x < 44.5f)
    {
        const float near = std::abs(titleStroke(x, y + kRailAbove, true));
        return near < kStrokeHalf ? kGold : near < 1.5f ? Rgb{56, 37, 26} : kPlate;
    }
    const float slot = s.palette == kFactoryPalette ? 28.0f : 29.0f;
    if (s.kind == Silver::Rail)
    {
        // The shop's two icons in one piece, between the title's curve and the
        // one the plain edge starts with.
        constexpr float kFirst = kRailFirst, kSecond = kRailSecond, kApart = kRailApart;
        const float hole = y < kFirst - kApart * 0.5f    ? kFirst - kApart
                           : y < kFirst + kApart * 0.5f  ? kFirst
                           : y < kSecond + kApart * 0.5f ? kSecond
                                                         : kSecond + kApart;
        const Drawn part = edgeAt({0u, s.width, s.height, 0.0f, hole <= kSecond, slot}, kPlate, x, y - hole + 19.0f);
        if (!part)
        {
            return std::nullopt;
        }
        const std::optional<Rgb> bar = barAt(s, x, y, part->rgb);
        return bar                 ? *bar
               : part->rgb != kPlate ? part->rgb
               : x > 47.0f         ? kStrip
               : x > 24.0f         ? kPlate
                                   : factoryRib(x, y, kFirst, kSecond, s.frame);
    }
    if (s.kind != Silver::Edge)
    {
        const Corner corner{0u, s.width, s.height, s.kind == Silver::Turn ? 1.0f : kAlongTop};
        const Drawn part = cornerPieceAt(corner, kPlate, x, y, 1.0f);
        if (!part || part->rgb != kPlate)
        {
            return part ? std::optional<Rgb>(part->rgb) : std::nullopt;
        }
        x += corner.column;
        const float away = std::hypot(std::max(x - 70.0f, 0.0f), std::max(y - 36.0f, 0.0f));
        if (x > 47.0f && (std::min(away - 31.0f, y - 14.0f) > 0.0f || y > 67.0f))
        {
            return kStrip;
        }
        return s.kind == Silver::Turn ? ribAt(cornerRib(x - 1.0f, y)) : kPlate;
    }
    // The two curves meet where the lower one's starts, as far left on every piece.
    const bool first = y < s.next - 19.0f;
    const struct Edge edge{0u, s.width, s.height, factory ? 0.0f : 1.0f, first || s.nextHole, slot};
    const Drawn part = edgeAt(edge, kPlate, x, y - (first ? s.hole : s.next) + 19.0f);
    if (!part)
    {
        return std::nullopt;
    }
    if (const std::optional<Rgb> bar = barAt(s, x, y, part->rgb))
    {
        return bar;
    }
    if (part->rgb != kPlate)
    {
        return part->rgb;
    }
    if (x > (factory ? 47.0f : 46.0f))
    {
        return kStrip;
    }
    if (x > (factory ? 24.0f : 23.0f))
    {
        return kPlate;
    }
    if (factory)
    {
        return factoryRib(x, y, s.hole, s.nextHole ? s.next : kNowhere, s.frame);
    }
    float in = 22.0f - std::hypot(x - 25.0f, y - s.hole);
    in = s.nextHole ? std::max(in, 22.0f - std::hypot(x - 25.0f, y - s.next)) : in;
    in = y > s.frame ? std::max(in, x - 18.0f) : in;
    return in > 0.0f && x > 22.0f ? kSlotSide : ribAt(in);
}

// From the middle of the nearest of an edge piece's holes, and how far outside
// it a point is; far off on a piece without one.
struct FromHole
{
    float x, y, out;
};
FromHole fromHole(const Silver &s, float x, float y)
{
    FromHole nearest{0.0f, 0.0f, kNowhere};
    if (s.kind != Silver::Edge && s.kind != Silver::Start && s.kind != Silver::Rail)
    {
        return nearest;
    }
    const bool start = s.kind == Silver::Start;
    const float dx = x - (s.palette == kSilverPalette ? 25.0f : 26.0f);
    const bool rail = s.kind == Silver::Rail;
    for (const float middle : {start ? 31.0f : rail ? kRailFirst : s.hole, rail ? kRailSecond : start || !s.nextHole ? kNowhere : s.next})
    {
        const float out = std::hypot(dx, y - middle) - 16.1f;
        nearest = out < nearest.out ? FromHole{dx, y - middle, out} : nearest;
    }
    return nearest;
}
// The console's rim is wider than the one drawn: its light is not the plate's.
bool byRim(const Silver &s, float x, float y)
{
    return fromHole(s, x, y).out < 2.3f;
}

// The game's texels seen through the drawing: a point's colour is the mean of
// the texels about it that lie on its own part.
class Guided
{
public:
    template <typename Part>
    Guided(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, const Part &part,
           bool (*aside)(const Silver &, float, float) = nullptr, const Silver *silver = nullptr) // texels no ground's colour
        : m_texels(texels), m_width(int(width)), m_height(int(height)), m_parts(size_t(width) * height), m_whole(m_parts.size()),
          m_cells(m_parts.size() * size_t(kCells * kCells))
    {
        constexpr int kAcross = 4;
        for (int i = 0; i < m_width * m_height; ++i)
        {
            Rgb sum{0, 0, 0};
            int drawn = 0;
            std::optional<Rgb> one;
            bool whole = true;
            for (int s = 0; s < kAcross * kAcross; ++s)
            {
                const std::optional<Rgb> at = part(float(i % m_width) + (float(s % kAcross) + 0.5f) / kAcross,
                                                   float(i / m_width) + (float(s / kAcross) + 0.5f) / kAcross);
                for (size_t c = 0; at && c < 3u; ++c)
                {
                    sum[c] += (*at)[c];
                }
                drawn += at ? 1 : 0;
                one = s == 0 ? at : one;
                whole = whole && at == one;
            }
            m_whole[size_t(i)] = whole && !(aside && aside(*silver, float(i % m_width) + 0.5f, float(i / m_width) + 0.5f));
            if (drawn * 2 >= kAcross * kAcross && m_texels[size_t(i) * 4u + 3u] >= 0x70u)
            {
                m_parts[size_t(i)] = Rgb{sum[0] / float(drawn), sum[1] / float(drawn), sum[2] / float(drawn)};
            }
        }
    }
    // The texel itself, or none where the game's is clear.
    std::optional<Rgb> texel(float x, float y) const
    {
        const uint8_t *t = &m_texels[(size_t(y) * size_t(m_width) + size_t(x)) * 4u];
        return t[3] < 0x40u ? std::nullopt : std::optional<Rgb>(Rgb{float(t[0]), float(t[1]), float(t[2])});
    }
    // The colour holds over a cell of the picture, a quarter of a texel.
    Rgb at(const Rgb &part, float x, float y)
    {
        const int cx = int(x * kCells), cy = int(y * kCells);
        Cell &cell = m_cells[size_t(cy) * size_t(m_width * kCells) + size_t(cx)];
        if (!cell.set || cell.part != part)
        {
            cell = {part, colour(part, (float(cx) + 0.5f) / kCells, (float(cy) + 0.5f) / kCells), true};
        }
        return cell.colour;
    }

private:
    struct Cell
    {
        Rgb part, colour;
        bool set = false;
    };
    static constexpr int kCells = 4;

    Rgb colour(const Rgb &part, float x, float y) const
    {
        // The metal keeps its texels' own grain. A line, often thinner than a
        // texel, takes the mean of a longer stretch, and looks further still
        // where no texel near is quite its own.
        constexpr float kOwn = 2.0f * 14.0f * 14.0f, kFar = 35.0f * 35.0f;
        // A ground leaves out the texels a line runs through: half light, half
        // dark, they pass for it, and would smear the line beside itself. Not
        // the strip, which has no whole texel where the band climbs.
        const bool ground = part == kPlate || part == kRib || part == kStrip || part == kBar;
        const float spread = ground ? 2.0f * 0.6f * 0.6f : 2.0f * 1.1f * 1.1f;
        for (int reach = ground ? 2 : 3;; reach += 3)
        {
            float least = 1e9f;
            const auto each = [&](const auto &use) {
                for (int ty = std::max(int(y) - reach, 0); ty <= std::min(int(y) + reach, m_height - 1); ++ty)
                {
                    for (int tx = std::max(int(x) - reach, 0); tx <= std::min(int(x) + reach, m_width - 1); ++tx)
                    {
                        const size_t at = size_t(ty) * size_t(m_width) + size_t(tx);
                        if (m_parts[at] && (!ground || part == kStrip || m_whole[at] || reach >= 9))
                        {
                            const Rgb &of = *m_parts[at];
                            const float a = of[0] - part[0], b = of[1] - part[1], c = of[2] - part[2];
                            use(at, a * a + b * b + c * c, float(tx) + 0.5f - x, float(ty) + 0.5f - y);
                        }
                    }
                }
            };
            each([&](size_t, float off, float, float) { least = std::min(least, off); });
            if (least > kFar && reach < 9)
            {
                continue;
            }
            Rgb sum{0, 0, 0};
            float weight = 0.0f;
            each([&](size_t at, float off, float dx, float dy) {
                if (off - least < 6.0f * kOwn)
                {
                    const float w = std::exp((least - off) / kOwn - (dx * dx + dy * dy) / (spread * float(reach > 3 ? 4 : 1)));
                    for (size_t c = 0; c < 3u; ++c)
                    {
                        sum[c] += w * m_texels[at * 4u + c];
                    }
                    weight += w;
                }
            });
            return weight > 0.0f ? Rgb{sum[0] / weight, sum[1] / weight, sum[2] / weight} : Rgb{66, 72, 96};
        }
    }

    const std::vector<uint8_t> &m_texels;
    int m_width, m_height;
    std::vector<std::optional<Rgb>> m_parts;
    std::vector<bool> m_whole; // of one part, the whole texel
    std::vector<Cell> m_cells;
};

// The silver corner's ring, a tube dark at both its sides all the way round:
// the game's texels averaged along it, by the angle and the distance from its
// middle.
class RingTone
{
public:
    static constexpr float kInner = 17.0f, kOuter = 22.0f;
    static float distance(float x, float y) { return std::hypot(x - kX, y - kY); }

    RingTone(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height) : m_tones(size_t(kTurn) * kRows)
    {
        constexpr float kAlong = 2.0f * 1.5f * 1.5f, kAcross = 2.0f * 0.3f * 0.3f;
        for (int i = 0; i < kTurn * kRows; ++i)
        {
            const float angle = float(i % kTurn) * 6.2831853f / kTurn, off = kInner + float(i / kTurn) * kStep;
            const float cosine = std::cos(angle), sine = std::sin(angle);
            Rgb sum{0, 0, 0};
            float weight = 0.0f;
            for (uint32_t t = 0; t < width * height; ++t)
            {
                const uint8_t *texel = &texels[size_t(t) * 4u];
                const float dx = float(t % width) + 0.5f - kX, dy = float(t / width) + 0.5f - kY;
                const float along = dy * cosine - dx * sine, across = std::hypot(dx, dy) - off;
                if (texel[3] < 0x70u || dx * cosine + dy * sine < 0.0f || std::abs(along) > 4.5f ||
                    std::abs(across) > 1.5f)
                {
                    continue;
                }
                const float w = std::exp(-along * along / kAlong - across * across / kAcross);
                for (size_t c = 0; c < 3u; ++c)
                {
                    sum[c] += w * texel[c];
                }
                weight += w;
            }
            if (weight > 0.0f)
            {
                m_tones[size_t(i)] = {sum[0] / weight, sum[1] / weight, sum[2] / weight};
            }
        }
    }
    Rgb at(float x, float y) const
    {
        const float turn = (std::atan2(y - kY, x - kX) / 6.2831853f + 1.0f) * kTurn;
        const float row = std::clamp((distance(x, y) - kInner) / kStep, 0.0f, float(kRows) - 1.001f);
        const int a = int(turn), b = int(row);
        const auto tone = [&](int angle, int off) { return m_tones[size_t(off) * kTurn + size_t(angle % kTurn)]; };
        return mixed(mixed(tone(a, b), tone(a + 1, b), turn - float(a)),
                     mixed(tone(a, b + 1), tone(a + 1, b + 1), turn - float(a)), row - float(b));
    }

private:
    static constexpr float kX = 68.0f, kY = 34.5f, kStep = 0.25f;
    static constexpr int kTurn = 120, kRows = 21;
    std::vector<Rgb> m_tones;
};

// The corner's empty hole, behind its ring: a floor off to the right in the
// shadow the ring throws on it.
struct Hole
{
    uint64_t texels;
    uint32_t width, height;
    uint64_t palette;
    float centreX, centreY; // the floor's
    float right, bottom;    // where the piece ends
};
constexpr Hole kHoles[] = {
    {0x4D525CDDC07985BFull, 34u, 34u, kPalette, 17.5f, 17.0f, 33.0f, 33.0f},
    {0x61BF0DDF8FA5E790ull, 34u, 34u, kSilverPalette, 18.5f, 18.0f, 34.0f, 34.0f},
    {0xC0EDBC9298EC5470ull, 34u, 34u, kFactoryPalette, 18.5f, 18.0f, 34.0f, 34.0f},
    {0x58F78E6BEC80E180ull, 34u, 34u, kShopPalette, 18.5f, 18.0f, 34.0f, 34.0f},
};

Drawn holeAt(const Hole &hole, float x, float y)
{
    constexpr Rgb kShadow{13, 17, 23}, kFloor{27, 34, 49};
    if (x >= hole.right || y >= hole.bottom)
    {
        // Up to the piece's own end: past it is only the half pixel's shift.
        return hole.right < float(hole.width) ? std::nullopt : Drawn{kShadow};
    }
    return std::hypot(x - hole.centreX, y - hole.centreY) < 14.5f ? kFloor : kShadow;
}

// The two arrows that point at a line: their shape as a polygon, lit from
// above right, with an outline, a soft edge and a shadow.
struct Point
{
    float x, y;
};
struct Arrow
{
    uint64_t texels;
    uint32_t width, height;
    uint64_t palette;
    bool level; // points right; or up and left
    std::array<Point, 7> shape;
    Point shadow;
};
constexpr Arrow kArrows[] = {
    {0xD67B96EA048F5AB1ull,
     26u,
     28u,
     0xAF623376CFCDADB9ull,
     false,
     {{{1.9f, 2.2f}, {20.9f, 10.9f}, {13.3f, 12.6f}, {19.5f, 21.9f}, {15.5f, 24.4f}, {9.2f, 15.9f}, {5.4f, 23.8f}}},
     {3.3f, 2.4f}},
    {0x04FD867767D6537Bull,
     32u,
     26u,
     0x039CB19449E40E6Cull,
     true,
     {{{2.0f, 9.0f}, {11.8f, 9.0f}, {8.9f, 1.9f}, {28.6f, 12.1f}, {8.9f, 22.2f}, {11.8f, 15.0f}, {2.0f, 15.0f}}},
     {2.3f, 2.0f}},
};

float toSegment(const Point &a, const Point &b, float x, float y)
{
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return std::hypot(x - a.x - t * dx, y - a.y - t * dy);
}

// How far outside a shape, below 0 inside.
float outOf(const Point *shape, size_t points, float x, float y)
{
    float nearest = 1e9f;
    bool inside = false;
    for (size_t i = 0, j = points - 1u; i < points; j = i++)
    {
        const Point &a = shape[i], &b = shape[j];
        nearest = std::min(nearest, toSegment(a, b, x, y));
        if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x)
        {
            inside = !inside;
        }
    }
    return inside ? -nearest : nearest;
}
float outOf(const Arrow &arrow, float x, float y) { return outOf(arrow.shape.data(), arrow.shape.size(), x, y); }

Rgb levelArrowAt(const Arrow &arrow, float x, float y)
{
    constexpr Rgb kWhite{242, 242, 222}, kBevel{176, 161, 126}, kTan{138, 121, 80};
    constexpr Rgb kRidge{134, 114, 69}, kLow{152, 135, 95}, kLowMiddle{188, 177, 144};
    const auto &p = arrow.shape;
    if (y < 12.0f)
    {
        const float end = x - 2.0f, barb = toSegment(p[1], p[2], x, y), slope = toSegment(p[2], p[3], x, y);
        if (end < 1.0f || (y < 9.0f && barb < 1.3f))
        {
            return kTan;
        }
        return mixed(kBevel, kWhite, (slope - 0.2f) / 1.2f);
    }
    if (y < 13.0f || x < 3.0f)
    {
        return kRidge;
    }
    if (y > 15.0f && toSegment(p[4], p[5], x, y) < 1.2f)
    {
        return kTan;
    }
    const Rgb face = mixed(mixed(kTan, kLow, (y - 13.0f) / 1.5f), kLowMiddle, (y - 14.5f) / 3.0f);
    return mixed(kLow, face, toSegment(p[3], p[4], x, y) / 2.0f);
}

Rgb leaningArrowAt(const Arrow &arrow, float x, float y)
{
    constexpr Rgb kWhite{241, 241, 222}, kUnderside{138, 123, 94};
    constexpr Rgb kFace[] = {{138, 114, 67}, {165, 142, 95}, {195, 177, 134}, {230, 223, 197}};
    constexpr float kFrom[] = {0.0f, 0.3f, 0.68f, 1.0f};
    const float ridge = 4.0f + (y - 4.5f) * 0.745f;
    if (x > ridge)
    {
        const bool under = y > 9.0f && toSegment(arrow.shape[1], arrow.shape[2], x, y) < 1.0f && x > 13.3f;
        return under ? kUnderside : kWhite;
    }
    // From the ridge to the left edge.
    const float edge = 1.9f + (y - 2.2f) * 0.162f;
    const float t = std::clamp((ridge - x) / std::max(ridge - edge, 1.5f), 0.0f, 1.0f);
    size_t i = 1;
    while (i < 3u && t > kFrom[i])
    {
        ++i;
    }
    return mixed(kFace[i - 1u], kFace[i], (t - kFrom[i - 1u]) / (kFrom[i] - kFrom[i - 1u]));
}

Drawn arrowAt(const Arrow &arrow, float x, float y)
{
    constexpr Rgb kOutline{14, 14, 14}, kShadow{30, 30, 30};
    const float out = outOf(arrow, x, y);
    if (out <= 0.0f)
    {
        return arrow.level ? levelArrowAt(arrow, x, y) : leaningArrowAt(arrow, x, y);
    }
    if (out < 1.0f)
    {
        return kOutline;
    }
    const float fringe = std::clamp(2.0f - out, 0.0f, 1.0f) * 0.7f;
    const float under = outOf(arrow, x - arrow.shadow.x, y - arrow.shadow.y);
    const float shadow = std::clamp(1.4f - under, 0.0f, 1.0f) * 0.72f;
    const float alpha = 1.0f - (1.0f - fringe) * (1.0f - shadow);
    return alpha > 0.0f ? Drawn{Ink{mixed(kShadow, kOutline, fringe), alpha}} : std::nullopt;
}

// A drawing's picture is finer than the screen's pixels where it can be (8
// times the game's at most).
uint32_t pictureScale(uint32_t scale)
{
    return std::min(8u, scale * 2u);
}

// The panels of the menu's screens (Allies' and the like) are tiles: straight
// runs, rungs across them, and these corners, of one bend each, turned four
// ways. A bend is a band of gold between two dark lines about a centre, its
// radii apart where it runs along the top and where it runs down the side, so
// that it meets the straight runs there.
struct Radius
{
    float top, side;
};
struct Bend
{
    float centreX, centreY;
    Radius line, outer, inner, lineIn; // from the outside in
};
// As the upper right corner has them: a panel's rim, the frame inside it, and
// a small box's corner.
constexpr Bend kRim{2.8f, 25.2f, {23.2f, 22.2f}, {20.2f, 20.2f}, {13.2f, 14.2f}, {12.2f, 13.2f}};
constexpr Bend kInside{0.1f, 13.9f, {11.9f, 11.9f}, {10.9f, 10.9f}, {7.9f, 7.9f}, {6.9f, 6.9f}};
constexpr Bend kBox{4.6f, 6.4f, {5.4f, 6.4f}, {4.4f, 4.4f}, {1.4f, 2.4f}, {0.4f, 1.4f}};
// A tab over the rim, from its third column in: the lit one, wood inside, runs
// into the rim's gold round a bend of its own; the others are dimmer and stop
// at the rim.
constexpr Bend kTab{9.5f, 14.5f, {13.5f, 12.5f}, {10.5f, 10.5f}, {4.5f, 5.5f}, {3.5f, 4.5f}};
constexpr float kTabFootX = 21.0f, kTabFootY = 33.0f, kTabFoot = 6.0f; // the lower bend's centre, its radius
constexpr uint32_t kTabHigh = 42u;                                     // whole; cut above in the others
constexpr Rgb kDimInside{27, 35, 50};
constexpr float kInsideRow = 16.0f; // the inside frame's top under the rim's tile

enum class Turn : uint8_t
{
    Rim,   // the rim, wood, the inside frame
    Strut, // and a strut across the wood
    Inside,
    Box,
    Tab,
    DimTab,
};
struct PanelCorner
{
    uint64_t texels;
    uint32_t width, height;
    Turn turn;
    bool left, bottom;
    float shift = 0.0f; // away from the bend's side
    bool olive = false; // the Factory's
};
constexpr PanelCorner kPanelCorners[] = {
    {0x894BE23875F4AA44ull, 30u, 30u, Turn::Rim, false, false},
    {0x31D33F8440A4F41Cull, 28u, 30u, Turn::Rim, false, false, -2.0f}, // its shadow, cut (alignFrames)
    {0x98B0616998F5381Full, 28u, 30u, Turn::Rim, false, false, -2.0f, true},
    {0x4D5426486804C47Eull, 30u, 30u, Turn::Rim, true, false},
    {0xE1625CDA64B34B31ull, 30u, 30u, Turn::Rim, true, true},
    {0xEC455144339BCBCBull, 30u, 30u, Turn::Strut, false, true},
    {0x4AD47C8457525799ull, 14u, 14u, Turn::Inside, false, false},
    {0x4C57822DC425C37Cull, 14u, 14u, Turn::Inside, false, false, 1.0f},
    {0xA564D28783EF2A58ull, 12u, 14u, Turn::Inside, false, false, 1.0f},
    {0x4D5EBB4E3C305110ull, 14u, 14u, Turn::Inside, true, false},
    {0x260D60EF5EBDA656ull, 14u, 14u, Turn::Inside, true, true},
    {0xFE8561B18BBACBF5ull, 14u, 14u, Turn::Inside, false, true},
    {0x5883CA8247F8CC55ull, 12u, 8u, Turn::Box, false, false},
    {0xAF4716B96219E86Full, 12u, 8u, Turn::Box, true, false},
    {0x08C1B15838458917ull, 12u, 8u, Turn::Box, true, true},
    {0xCD6D13F3292ABD7Bull, 12u, 8u, Turn::Box, false, true},
    {0xD42B4FA7D8BABB83ull, 14u, 14u, Turn::Inside, true, true, 1.0f},
    {0x89043947BE695DABull, 14u, 14u, Turn::Inside, false, true, 1.0f},
    {0xA41BB12F145C328Bull, 22u, 42u, Turn::Tab, true, false},
    {0x6122DCDE9C482E8Full, 22u, 42u, Turn::Tab, false, false},
    {0x61FA72122EEF0893ull, 22u, 41u, Turn::Tab, true, false},
    {0x9CEE1D1DA5E47D97ull, 22u, 41u, Turn::Tab, false, false},
    {0xA53ADE65604410FFull, 22u, 27u, Turn::DimTab, true, false},
    {0x9A44273177DB8533ull, 22u, 27u, Turn::DimTab, false, false},
    {0x8115E4AC8260F192ull, 22u, 42u, Turn::Tab, false, false, 0.0f, true},
    {0x8A880931F94B20C6ull, 22u, 42u, Turn::Tab, true, false, 0.0f, true},
    {0x782E4F18DC7F321Bull, 22u, 28u, Turn::DimTab, false, false, 0.0f, true},
    {0xD5F14C6A126F5AE0ull, 22u, 28u, Turn::DimTab, true, false, 0.0f, true},
    {0x03BEC7A161B2C37Aull, 30u, 30u, Turn::Rim, false, false, 0.0f, true},
    {0xB622E3A30ED0EC4Dull, 30u, 30u, Turn::Rim, true, false, 0.0f, true},
    {0x4644B59E91D16712ull, 30u, 30u, Turn::Rim, true, true, 0.0f, true},
    {0xD0BF51BD6F3F9CD4ull, 30u, 30u, Turn::Strut, false, true, 0.0f, true},
};

// A gold by its red.
Rgb goldOf(float red)
{
    return red < kGold[0] ? mixed(kShade, kGold, (red - kShade[0]) / (kGold[0] - kShade[0]))
                          : mixed(kGold, kLight, (red - kGold[0]) / (kLight[0] - kGold[0]));
}

// The same bend in another metal: its middle, and the texel along each side.
struct BendTones
{
    Rgb middle, barLight, barShade, wallLight, wallShade;
};

// A bend at a point of its corner turned to the upper right; nothing off it.
// `past`: the point lies outside it, not within. In gold without `tones`.
Drawn bendAt(const Bend &b, const PanelCorner &c, float x, float y, bool &past, const BendTones *tones = nullptr)
{
    const float dx = std::max(x - b.centreX, 0.0f), dy = std::max(b.centreY - y, 0.0f);
    const float radius = std::hypot(dx, dy);
    const float up = radius > 0.0f ? dy * dy / (radius * radius) : 0.0f;
    const auto at = [&](const Radius &r) { return r.side + (r.top - r.side) * up; };
    past = radius > at(b.line);
    if (past || radius < at(b.lineIn))
    {
        return std::nullopt;
    }
    const float outer = at(b.outer), inner = at(b.inner);
    if (radius > outer || radius < inner)
    {
        return kFrameDark;
    }
    // A texel along each side is lit from above and the left.
    const auto rim = [&](bool out) {
        const bool lit = c.bottom != out, litSide = c.left == out;
        if (tones)
        {
            return mixed(litSide ? tones->wallLight : tones->wallShade, lit ? tones->barLight : tones->barShade, up);
        }
        return goldOf(up * (lit ? 210.0f : 114.0f) + (1.0f - up) * (litSide ? 201.0f : 143.0f));
    };
    return radius > outer - 1.0f ? rim(true) : radius < inner + 1.0f ? rim(false) : tones ? tones->middle : kGold;
}

// The silver boxes of a battle's commands: the small box's bend, its left
// pieces cut two columns short, and the straight parts, their own texels (see
// Metal). In every language's palette, each a shade apart, so known by their
// shape; `texels` is not a corner's.
constexpr size_t kCommandSlack = 6u; // the texels of a bend that may differ
constexpr BendTones kCommandSilver{{191, 190, 209}, {207, 206, 219}, {122, 121, 130}, {207, 206, 219}, {129, 129, 133}};
constexpr PanelCorner kCommandCorners[] = {
    {0u, 12u, 8u, Turn::Box, false, false},       {0u, 12u, 8u, Turn::Box, false, true},
    {0u, 10u, 8u, Turn::Box, true, false, -2.0f}, {0u, 10u, 8u, Turn::Box, true, true, -2.0f},
    {0u, 8u, 8u, Turn::Box, true, false, -2.0f},  {0u, 8u, 8u, Turn::Box, true, true, -2.0f},
};
Drawn commandCornerAt(const PanelCorner &c, float x, float y)
{
    bool past = false;
    return bendAt(kBox, c, (c.left ? float(c.width) - x : x) - c.shift, c.bottom ? float(c.height) - y : y, past, &kCommandSilver);
}
const PanelCorner *commandCornerOf(const uint8_t *texels, uint32_t width, uint32_t height)
{
    for (const PanelCorner &c : kCommandCorners)
    {
        if (c.width != width || c.height != height)
        {
            continue;
        }
        size_t off = 0;
        for (size_t i = 0; i < size_t(width) * height; ++i)
        {
            const uint8_t *t = &texels[i * 4u];
            const Drawn ours = commandCornerAt(c, float(i % width) + 0.5f, float(i / width) + 0.5f);
            const bool drawn = t[3] >= 0x40u;
            off += drawn != ours.has_value() || (drawn && (t[0] >= 80u) != (ours->rgb[0] >= 80.0f));
        }
        if (off <= kCommandSlack)
        {
            return &c;
        }
    }
    return nullptr;
}
// Rows all alike or columns all alike, silver between dark lines.
bool isCommandStraight(const uint8_t *texels, uint32_t width, uint32_t height)
{
    if (width > 8u || height > 8u)
    {
        return false;
    }
    bool rows = true, columns = true, dark = false, metal = false;
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            const uint8_t *t = &texels[(size_t(y) * width + x) * 4u];
            rows = rows && std::equal(t, t + 4, &texels[size_t(x) * 4u]);
            columns = columns && std::equal(t, t + 4, &texels[size_t(y) * width * 4u]);
            dark = dark || (t[3] >= 0x40u && t[0] <= 32u && t[1] <= 32u && t[2] <= 32u);
            metal = metal || (t[3] >= 0x40u && t[0] >= 180u && t[1] >= 180u && t[2] >= 180u);
        }
    }
    return rows != columns && dark && metal;
}

Drawn tabAt(const PanelCorner &c, const Rgb &wood, float x, float y)
{
    const bool dim = c.turn == Turn::DimTab;
    y += dim ? 28.0f - float(c.height) : float(kTabHigh - c.height);
    if (dim || y < 28.0f)
    {
        bool past = false;
        const Drawn bend = bendAt(kTab, c, x, y, past);
        if (!bend)
        {
            return past ? std::nullopt : Drawn{dim ? kDimInside : wood};
        }
        if (!dim || bend->rgb == kFrameDark)
        {
            return bend;
        }
        constexpr Rgb kDimShade{80, 72, 56}, kDimGold{135, 122, 93}, kDimLight{171, 162, 142};
        const float red = bend->rgb[0];
        return red < kGold[0] ? mixed(kDimShade, kDimGold, (red - 114.0f) / (kGold[0] - 114.0f))
                              : mixed(kDimGold, kDimLight, (red - kGold[0]) / (210.0f - kGold[0]));
    }
    const float dx = std::max(kTabFootX - x, 0.0f), dy = std::max(y - kTabFootY, 0.0f), d = std::hypot(dx, dy);
    if (d >= kTabFoot)
    {
        return d < kTabFoot + 1.0f ? kFrameDark : wood;
    }
    if (y < 32.0f && x >= 19.0f)
    {
        return x >= 20.0f ? kFrameDark : goldOf(c.left ? 201.0f : 143.0f);
    }
    if (d > kTabFoot - 1.0f)
    {
        const float up = dy * dy / (d * d);
        return goldOf(up * 114.0f + (1.0f - up) * (c.left ? 143.0f : 201.0f));
    }
    return x >= 19.0f && y < 33.0f ? goldOf(210.0f) : kGold;
}

Drawn panelCornerAt(const PanelCorner &c, const Grain &grain, const std::vector<uint8_t> &texels, float x, float y)
{
    const Rgb wood = grain.at(x, y);
    const float ownX = x, ownY = y;
    x = (c.left ? float(c.width) - x : x) - c.shift;
    y = c.bottom ? float(c.height) - y : y;
    bool past = false;
    if (c.turn == Turn::Box)
    {
        return bendAt(kBox, c, x, y, past);
    }
    if (c.turn == Turn::Tab || c.turn == Turn::DimTab)
    {
        return tabAt(c, wood, x, y);
    }
    if (c.turn == Turn::Inside)
    {
        const Drawn bend = bendAt(kInside, c, x, y, past);
        if (bend || !past)
        {
            return bend;
        }
        // Some have the panel's stone behind: a little further out, clear of
        // the console's own curve.
        const uint32_t tx = uint32_t(std::clamp(ownX + (c.left ? -1.5f : 1.5f), 0.0f, float(c.width) - 0.5f));
        const uint32_t ty = uint32_t(std::clamp(ownY + (c.bottom ? 1.5f : -1.5f), 0.0f, float(c.height) - 0.5f));
        const uint8_t *t = &texels[(size_t(ty) * c.width + tx) * 4u];
        return t[3] < 0x70u ? Drawn{} : Drawn{Rgb{float(t[0]), float(t[1]), float(t[2])}};
    }
    const Drawn rim = bendAt(kRim, c, x, y, past);
    const bool toRim = !rim || (rim->rgb == kFrameDark && std::hypot(x - kRim.centreX, y - kRim.centreY) < 16.0f);
    if (past || (rim && !(c.turn == Turn::Strut && toRim)))
    {
        return rim;
    }
    const Drawn inside = bendAt(kInside, c, x, y - kInsideRow, past);
    // The strut, from gold to gold, over the lines between.
    if (c.turn == Turn::Strut &&
        (past || (inside && inside->rgb == kFrameDark &&
                  std::hypot(x - kInside.centreX, y - kInsideRow - kInside.centreY) > kInside.outer.top)))
    {
        const float across = (ownX - ownY - 1.1f) * 0.7071f; // to the upper right
        if (std::abs(across) < 1.1f)
        {
            return across > 0.5f ? goldOf(195.0f) : across < -0.5f ? goldOf(172.0f) : kGold;
        }
        if (std::abs(across) < 1.8f)
        {
            return kFrameDark;
        }
    }
    if (rim)
    {
        return rim;
    }
    return inside ? inside : past ? Drawn{wood} : std::nullopt;
}

// Whether a piece of the panels is a straight run or has a rung across one,
// all of its edges along the texels': few of its rows, or of its columns,
// differ but in the wood. What it is not: a bend, one cut short while a panel
// opens, a gauge.
bool straightPanel(const uint8_t *full, uint32_t width, uint32_t height)
{
    using Line = std::vector<uint32_t>;
    constexpr uint32_t kWoodClass = 1u;
    bool gold = false, dark = false;
    std::vector<uint32_t> kinds(size_t(width) * height);
    for (size_t i = 0; i < kinds.size(); ++i)
    {
        const uint8_t *t = full + i * 4u;
        gold = gold || (t[0] == 191u && t[1] > 160u && t[2] < 135u) || (t[0] == 201u && t[1] == 183u && t[2] == 145u) ||
               (t[0] == 135u && t[1] == 122u && t[2] == 93u); // a dim tab's
        dark = dark || (t[3] >= 0x70u && t[0] <= 32u && t[1] <= 32u && t[2] <= 32u);
        const bool wood = isBrown(t) || isOlive(t);
        kinds[i] = t[3] < 0x10u ? 0u
                   : wood       ? kWoodClass
                                : 2u + t[0] / 12u + (t[1] / 12u) * 32u + (t[2] / 12u) * 1024u;
    }
    if (!gold || !dark)
    {
        return false;
    }
    std::set<Line> rows, columns;
    for (uint32_t y = 0; y < height; ++y)
    {
        rows.insert(Line(kinds.begin() + size_t(y) * width, kinds.begin() + size_t(y + 1u) * width));
    }
    for (uint32_t x = 0; x < width; ++x)
    {
        Line column(height);
        for (uint32_t y = 0; y < height; ++y)
        {
            column[y] = kinds[size_t(y) * width + x];
        }
        columns.insert(std::move(column));
    }
    const size_t fewer = std::min(rows.size(), columns.size()), more = std::max(rows.size(), columns.size());
    return more <= 12u && (fewer <= 3u || width * height >= 300u);
}

// The tag over a panel's rim, a word on it (Player): one picture, its word
// Typeface letters' to draw, over this. A gold frame, a bar near each end, the
// blue between as the game has it.
constexpr uint64_t kTagPalette = 0x9C43218F59134971ull;
constexpr uint32_t kTagWidth = 96u, kTagHeight = 24u;

bool isTag(const uint8_t *texels, uint32_t width, uint32_t height)
{
    if (width != kTagWidth || height != kTagHeight)
    {
        return false;
    }
    // Its middle row: the frame and the bars.
    const auto red = [&](uint32_t x) { return texels[(size_t(12u) * width + x) * 4u]; };
    return red(1) == 30u && red(2) == 201u && red(3) == 191u && red(4) == 143u && red(10) == 191u && red(85) == 191u &&
           red(91) == 201u && red(93) == 143u && red(94) == 30u;
}

// Boxes with round corners, their frame in lines a texel wide: Strategy's green
// one, Revelation's orange one and Frog Log's brown one, their lines in the
// game's own tones, and Rare Items', gold, half clear,
// over a shadow the game's own texels give. And the ovals its rare items go in,
// with the grooves from one to another.
constexpr uint64_t kGreenPalette = 0xFCFC33022418316Cull, kRarePalette = 0xAFC56569C1ECA66Aull;
enum class BoxKind : uint8_t
{
    Frame,
    Oval,
    Groove,        // level
    LeaningGroove, // to the upper right,
    Point,
};
struct BoxPiece
{
    uint64_t texels, palette;
    uint32_t width, height;
    float left, top, right, bottom; // the box, over the piece's edges where it runs on
    BoxKind kind = BoxKind::Frame;
    float round = 3.5f, lines = 5.0f; // the lines' number, from the edge in
};
constexpr float kOn = 60.0f;
constexpr BoxPiece kBoxes[] = {
    {0x4266B4320043BD42ull, kGreenPalette, 16u, 34u, 1.0f, 1.0f, kOn, 33.0f},
    {0x302776340B0C68B1ull, kGreenPalette, 16u, 34u, -kOn, 1.0f, 15.0f, 33.0f},
    {0x3AF0DAECBF0A7106ull, kTagPalette, 16u, 32u, 1.0f, 1.0f, kOn, 31.0f, BoxKind::Frame, 2.5f, 4.0f},
    {0x95F34A65B3DC0C62ull, kTagPalette, 16u, 32u, -kOn, 1.0f, 15.0f, 31.0f, BoxKind::Frame, 2.5f, 4.0f},
    // Strategy's check box.
    {0xB92591E5E7B6097Full, kTagPalette, 16u, 16u, 3.0f, 2.0f, 14.0f, 14.0f, BoxKind::Frame, 2.5f, kOn},
    {0x1E6F215724332AD6ull, kBrownPalette, 16u, 16u, 1.0f, 1.0f, kOn, kOn, BoxKind::Frame, 8.0f, kOn},
    {0xC02298C6798E3944ull, kBrownPalette, 16u, 16u, -kOn, 1.0f, 15.0f, kOn, BoxKind::Frame, 8.0f, kOn},
    {0xABDB666F399F38FBull, kBrownPalette, 16u, 16u, 1.0f, -kOn, kOn, 15.0f, BoxKind::Frame, 8.0f, kOn},
    {0x4BBC52654BDD2AFCull, kBrownPalette, 16u, 16u, -kOn, -kOn, 15.0f, 15.0f, BoxKind::Frame, 8.0f, kOn},
    {0x92068010BB6B6F06ull, kRarePalette, 22u, 22u, 1.0f, 1.0f, kOn, kOn},
    {0x7C3639E055EF3F77ull, kRarePalette, 22u, 22u, -kOn, 1.0f, 21.0f, kOn},
    {0xA20CBD3909796211ull, kRarePalette, 22u, 22u, 1.0f, -kOn, kOn, 21.0f},
    {0x0AC6265953AFC672ull, kRarePalette, 22u, 22u, -kOn, -kOn, 21.0f, 21.0f},
    {0x377DD40F5705401Bull, kRarePalette, 22u, 8u, -kOn, -kOn, 21.0f, kOn},
    {0x3C7EFF8ED6C8B00Bull, kRarePalette, 22u, 8u, 1.0f, -kOn, kOn, kOn},
    {0x9A5ADD0D5A73B843ull, kRarePalette, 8u, 22u, -kOn, -kOn, kOn, 21.0f},
    {0xA6ACA35360356084ull, kRarePalette, 8u, 22u, -kOn, 1.0f, kOn, kOn},
    {0x876BBCCAB9DB411Full, kRarePalette, 70u, 78u, 2.0f, 2.0f, 68.0f, 76.0f, BoxKind::Oval},
    {0xB07E68BEDDCBA8DBull, kRarePalette, 54u, 14u, 1.0f, 1.0f, 54.0f, 13.0f, BoxKind::Groove},
    {0x6032789F563408C6ull, kRarePalette, 36u, 34u, 0.0f, 1.0f, 36.0f, 34.0f, BoxKind::LeaningGroove},
    // The shop's box for how many, and what points from it.
    {0x9128B7F61C9354EBull, kShopPalette, 12u, 12u, 1.0f, 1.0f, kOn, kOn, BoxKind::Frame, 8.0f, kOn},
    {0xEB5D1B1239148014ull, kShopPalette, 12u, 12u, -kOn, 1.0f, 11.0f, kOn, BoxKind::Frame, 8.0f, kOn},
    {0x9F2CF0A75E7A9729ull, kShopPalette, 12u, 12u, 1.0f, -kOn, kOn, 11.0f, BoxKind::Frame, 8.0f, kOn},
    {0x9D1A821158B418C1ull, kShopPalette, 12u, 12u, -kOn, -kOn, 11.0f, 11.0f, BoxKind::Frame, 8.0f, kOn},
    {0x1BFD7277E69D3D3Aull, kShopPalette, 8u, 12u, -kOn, 1.0f, kOn, kOn, BoxKind::Frame, 8.0f, kOn},
    {0x18F11E832C5D15A2ull, kShopPalette, 8u, 12u, -kOn, -kOn, kOn, 11.0f, BoxKind::Frame, 8.0f, kOn},
    {0x73C020197DEB5728ull, kShopPalette, 12u, 8u, 1.0f, -kOn, kOn, kOn, BoxKind::Frame, 8.0f, kOn},
    {0x680354E72DAC6ED8ull, kShopPalette, 12u, 8u, -kOn, -kOn, 11.0f, kOn, BoxKind::Frame, 8.0f, kOn},
    {0x7F892F78AFD1B433ull, kShopPalette, 14u, 18u, 0.0f, 2.0f, 14.0f, 18.0f, BoxKind::Point},
    {0xC2EF008C4A56EAB6ull, kShopPalette, 14u, 18u, 0.0f, 0.0f, 14.0f, 16.0f, BoxKind::Point}, // down
};

// Which line of a box, and which side of it, as a colour for Guided.
std::optional<Rgb> boxLine(const BoxPiece &b, float x, float y)
{
    if (b.kind == BoxKind::Point)
    {
        // Half its width, row by row, to the box's top it stands on.
        constexpr float kHalf[] = {0.0f, 0.0f, 0.9f, 1.4f, 1.7f, 2.0f, 2.4f, 2.7f, 3.0f, 3.5f, 3.9f, 4.4f, 4.8f, 5.2f, 5.6f, 6.4f};
        const float off = x - 7.0f;
        y = b.top > 0.0f ? y : float(b.height) - y;
        if (y >= 16.0f)
        {
            return std::abs(off) < 5.0f ? Rgb{200, 0, 0} : y < 17.0f ? Rgb{0, 200, 0} : Rgb{200, 0, 0};
        }
        const int row = int(y);
        const float half = row >= 15 ? kHalf[15] : kHalf[row] + (kHalf[row + 1] - kHalf[row]) * (y - float(row));
        const float in = half - std::abs(off);
        if (y < b.top || (in < 0.0f && y < 15.0f))
        {
            return std::nullopt;
        }
        return in < 1.0f ? Rgb{0, 0, 0} : in < 2.0f ? (off < 0.0f ? Rgb{0, 200, 0} : Rgb{0, 0, 200}) : Rgb{200, 0, 0};
    }
    const Off off = offBox(x, y, b.left, b.top, b.right, b.bottom, b.round);
    if (off.distance > 0.0f || off.distance < -b.lines)
    {
        return std::nullopt;
    }
    const float side = std::abs(off.x) > std::abs(off.y) ? (off.x < 0.0f ? 0.0f : 80.0f) : off.y < 0.0f ? 160.0f : 240.0f;
    return Rgb{std::floor(std::min(-off.distance, 12.0f)) * 50.0f, side, 0.0f};
}

// The shop's box: each side's lines as the game's, from the edge in; round a
// corner one side's turn into the other's.
Drawn shopBoxAt(const BoxPiece &b, float x, float y)
{
    constexpr size_t kLines = 7u;
    constexpr Rgb kLeft[kLines] = {{30, 30, 30}, {177, 163, 137}, {164, 146, 117}, {85, 71, 53}, {85, 71, 53}, {90, 75, 56}, {96, 79, 59}},
                  kRight[kLines] = {{30, 30, 30}, {125, 112, 90}, {164, 146, 117}, {73, 61, 46}, {80, 66, 47}, {90, 75, 56}, {96, 79, 59}},
                  kTop[kLines] = {{30, 30, 30}, {190, 176, 155}, {164, 146, 117}, {67, 56, 41}, {73, 61, 46}, {85, 71, 53}, {96, 79, 59}},
                  kBottom[kLines] = {{30, 30, 30}, {100, 88, 71}, {164, 146, 117}, {67, 56, 41}, {73, 61, 46}, {90, 75, 56}, {96, 79, 59}};
    const Off off = offBox(x, y, b.left, b.top, b.right, b.bottom, b.round);
    if (off.distance > 0.0f)
    {
        return std::nullopt;
    }
    const size_t line = std::min(size_t(-off.distance), kLines - 1u);
    const Rgb &across = (off.x < 0.0f ? kLeft : kRight)[line], &along = (off.y < 0.0f ? kTop : kBottom)[line];
    const float turned = off.y * off.y;
    Rgb colour;
    for (size_t c = 0; c < colour.size(); ++c)
    {
        colour[c] = across[c] + (along[c] - across[c]) * turned;
    }
    return Ink{colour};
}

// How far inside the oval a point is, and, as a colour for Guided, on which of
// its lines: gold, grey, gold, brown, gold, the stone.
float ovalDepth(const BoxPiece &b, float x, float y, float &up)
{
    const float wide = (b.right - b.left) * 0.5f, high = (b.bottom - b.top) * 0.5f;
    const float dx = (x - (b.left + b.right) * 0.5f) / wide, dy = (y - (b.top + b.bottom) * 0.5f) / high;
    const float out = std::hypot(dx, dy), slope = std::hypot(dx / wide, dy / high);
    up = out > 0.0f ? dy * dy / (out * out) : 0.0f;
    return slope > 0.0f ? (1.0f - out) * out / slope : wide;
}
Rgb ovalLine(float depth, float up)
{
    const float line = depth < 1.0f ? 0.0f : depth < 4.0f ? 1.0f : depth < 5.0f ? 2.0f : depth < 7.0f + up ? 3.0f
                       : depth < 8.0f + up ? 4.0f : 5.0f;
    return {line * 50.0f, 0.0f, 0.0f};
}

// A groove: a light line along each side, between them a shadow, darker
// towards the sides.
Drawn grooveAt(const BoxPiece &b, float x, float y)
{
    if (x < b.left || x >= b.right || y < b.top || y >= b.bottom)
    {
        return std::nullopt;
    }
    float across = y - b.top;
    if (b.kind == BoxKind::LeaningGroove)
    {
        constexpr float kLean = 0.664f, kFrom = 11.55f, kFromRow = 14.0f, kEnd = 22.2f;
        const float length = std::hypot(1.0f, kLean);
        across = (x - kFrom + kLean * (y - kFromRow)) / length;
        if ((y - kLean * x) / length >= kEnd)
        {
            return std::nullopt;
        }
    }
    constexpr float kWide = 12.0f, kLine = 0.165f;
    constexpr float kShadow[] = {0.494f, 0.431f, 0.337f, 0.235f, 0.149f, 0.071f, 0.063f, 0.094f, 0.196f, 0.306f};
    if (across < 0.0f || across >= kWide)
    {
        return std::nullopt;
    }
    if (across < 1.0f || across >= kWide - 1.0f)
    {
        return Ink{{255, 255, 255}, kLine};
    }
    const float at = std::clamp(across - 1.5f, 0.0f, float(std::size(kShadow) - 1u) - 0.001f);
    const size_t i = size_t(at);
    return Ink{{1, 1, 1}, kShadow[i] + (kShadow[i + 1u] - kShadow[i]) * (at - float(i))};
}

Drawn rareAt(const BoxPiece &b, const std::vector<uint8_t> &texels, float x, float y)
{
    const Off off = offBox(x, y, b.left, b.top, b.right, b.bottom, 3.0f);
    if (off.distance > 0.0f)
    {
        return std::nullopt;
    }
    if (off.distance > -3.0f)
    {
        return off.distance > -1.0f   ? Ink{{167, 156, 96}, 0.894f}
               : off.distance > -2.0f ? Ink{{97, 84, 55}, 0.525f}
                                      : Ink{{168, 155, 97}, 0.902f};
    }
    // The shadow, smooth between the texels inside the frame.
    x = std::clamp(x, std::max(b.left + 3.5f, 0.5f), std::min(b.right - 3.5f, float(b.width) - 0.5f)) - 0.5f;
    y = std::clamp(y, std::max(b.top + 3.5f, 0.5f), std::min(b.bottom - 3.5f, float(b.height) - 0.5f)) - 0.5f;
    const uint32_t tx = uint32_t(x), ty = uint32_t(y);
    const auto alpha = [&](uint32_t i, uint32_t j) {
        return float(texels[(size_t(std::min(j, b.height - 1u)) * b.width + std::min(i, b.width - 1u)) * 4u + 3u]);
    };
    const float fx = x - float(tx), fy = y - float(ty);
    const float a = (alpha(tx, ty) * (1.0f - fx) + alpha(tx + 1u, ty) * fx) * (1.0f - fy) +
                    (alpha(tx, ty + 1u) * (1.0f - fx) + alpha(tx + 1u, ty + 1u) * fx) * fy;
    return Ink{{20, 20, 20}, a / 128.0f};
}

// The colour, and the alpha, inside a piece: the game's own texels of those
// parts that `inside` takes (by their middles), blended.
template <typename Inside>
Drawn blended(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, float x, float y, const Inside &inside)
{
    for (int reach = 1; reach <= 3; ++reach)
    {
        std::array<float, 4> sum{};
        float weight = 0.0f;
        for (int ty = std::max(int(y) - reach, 0); ty <= std::min(int(y) + reach, int(height) - 1); ++ty)
        {
            for (int tx = std::max(int(x) - reach, 0); tx <= std::min(int(x) + reach, int(width) - 1); ++tx)
            {
                if (!inside(uint32_t(tx), uint32_t(ty)))
                {
                    continue;
                }
                const uint8_t *t = &texels[(size_t(ty) * width + size_t(tx)) * 4u];
                const float dx = float(tx) + 0.5f - x, dy = float(ty) + 0.5f - y;
                const float w = std::exp(-(dx * dx + dy * dy) / (2.0f * 0.5f * 0.5f)), a = float(t[3]) / 128.0f;
                sum = {sum[0] + w * a * t[0], sum[1] + w * a * t[1], sum[2] + w * a * t[2], sum[3] + w * a};
                weight += w;
            }
        }
        if (weight > 0.0f)
        {
            return sum[3] > 0.0f ? Drawn{Ink{{sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3]},
                                             std::min(sum[3] / weight, 1.0f)}}
                                 : std::nullopt;
        }
    }
    return std::nullopt;
}

// The places sunk into a panel (an item's, a list's, a scroll bar's), a faint
// light line about a shadow, and the bar in the last, a dark line about it.
// They are cut to many sizes, so what they are is read off their line.
constexpr uint64_t kRareSlot = 0xD7CB9FD192F34FFCull,
                   kNumberPalette = 0x768545830E86B02Bull, kMaterialPalette = 0x904EFA807F8B3204ull;
// A language's each: English, German, French, Spanish, Italian.
constexpr uint64_t kSunkPalettes[] = {0xCF60A75AC06F7E0Aull, 0xB4C8721037BCE460ull, 0x597828468371FBBDull,
                                      0xA1C56F036CE16AABull, 0x375FAC4B719BADD5ull};
bool isSunkPalette(uint64_t clut)
{
    return std::find(std::begin(kSunkPalettes), std::end(kSunkPalettes), clut) != std::end(kSunkPalettes);
}
struct Sunk
{
    float left = -kOn, top = -kOn, right = kOn, bottom = kOn;
    bool bar = false;
    float light = 0.066f; // the line's alpha
};
// `faintest`: the most alpha its light line has.
std::optional<Sunk> sunkOf(const uint8_t *texels, uint32_t width, uint32_t height, uint8_t faintest = 12u)
{
    const uint8_t darkest = faintest > 12u ? 31u : 30u; // the bar's line, by language
    for (const bool bar : {false, true})
    {
        const auto line = [&](uint32_t x, uint32_t y) {
            const uint8_t *t = texels + (size_t(y) * width + x) * 4u;
            return bar ? t[0] >= 30u && t[0] <= darkest && t[1] == t[0] && t[2] == t[0] && t[3] >= 0x70u
                       : t[0] >= 0xF0u && t[3] > 0u && t[3] <= faintest;
        };
        const auto row = [&](uint32_t y) {
            uint32_t on = 0;
            for (uint32_t x = 0; x < width; ++x)
            {
                on += line(x, y) ? 1u : 0u;
            }
            return bar ? on == 2u && width == 8u && line(3u, y) && line(4u, y) : on * 2u > width;
        };
        const auto column = [&](uint32_t x) {
            uint32_t on = 0;
            for (uint32_t y = 0; y < height; ++y)
            {
                on += line(x, y) ? 1u : 0u;
            }
            return on * 2u >= height;
        };
        Sunk sunk;
        sunk.bar = bar;
        bool any = false;
        if (width < 4u || height < 4u)
        {
            continue;
        }
        const auto found = [&](bool is, float &edge, float at) {
            if (is)
            {
                edge = at;
                any = true;
            }
        };
        found(column(1u), sunk.left, 1.0f);
        found(column(width - 2u), sunk.right, float(width) - 1.0f);
        found(row(1u), sunk.top, 1.0f);
        // The numbers' places have two clear rows under them, the others one.
        const uint32_t last = row(height - 2u) ? height - 2u : height - 3u;
        found(last > 1u && row(last), sunk.bottom, float(last) + 1.0f);
        if (any)
        {
            if (!bar && faintest > 12u)
            {
                const uint32_t x = sunk.left > 0.0f ? 1u : sunk.right < kOn ? width - 2u : width / 2u;
                const uint32_t y = x != width / 2u ? height / 2u : sunk.top > 0.0f ? 1u : last;
                sunk.light = float(texels[(size_t(y) * width + x) * 4u + 3u]) / 128.0f;
            }
            return sunk;
        }
    }
    return std::nullopt;
}

Drawn sunkAt(const Sunk &s, const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, float x, float y)
{
    const auto out = [&](float px, float py) {
        return offBox(px, py, s.left, s.top, s.right, s.bottom, s.bar ? 2.9f : 2.5f).distance;
    };
    const float off = out(x, y);
    if (off > 0.0f)
    {
        return std::nullopt;
    }
    if (off > -1.0f)
    {
        return s.bar ? Ink{kFrameDark} : Ink{{250, 250, 250}, s.light};
    }
    return blended(texels, width, height, x, y, [&](uint32_t tx, uint32_t ty) {
        const uint8_t *t = &texels[(size_t(ty) * width + tx) * 4u];
        return t[0] < 0xA0u && !(s.bar && t[0] == 30u) && out(float(tx) + 0.5f, float(ty) + 0.5f) <= -1.2f;
    });
}

// The word of Frog Log's OK, in the box's texels: its two letters traced from a
// drawing Gemini made of the game's. How far a place is out of them.
float okOutline(float x, float y)
{
    static const std::vector<Point> kO = {{19.33f, 20.23f}, {20.28f, 20.09f}, {21.17f, 19.88f}, {21.98f, 19.61f}, {22.71f, 19.28f}, {23.37f,
         18.88f}, {23.96f, 18.42f}, {24.46f, 17.89f}, {24.90f, 17.30f}, {25.25f, 16.65f}, {25.44f, 16.15f},
         {25.60f, 15.62f}, {25.72f, 15.06f}, {25.80f, 14.48f}, {25.84f, 13.89f}, {25.85f, 13.30f}, {25.81f,
         12.70f}, {25.73f, 12.12f}, {25.61f, 11.56f}, {25.45f, 11.02f}, {25.16f, 10.32f}, {24.79f, 9.69f},
         {24.33f, 9.11f}, {23.80f, 8.60f}, {23.20f, 8.15f}, {22.51f, 7.77f}, {21.76f, 7.45f}, {20.93f, 7.20f},
         {20.02f, 7.01f}, {18.86f, 6.88f}, {16.43f, 6.89f}, {15.50f, 7.01f}, {14.64f, 7.18f}, {13.85f, 7.42f},
         {13.12f, 7.71f}, {12.47f, 8.06f}, {11.88f, 8.47f}, {11.36f, 8.93f}, {10.90f, 9.46f}, {10.52f, 10.04f},
         {10.20f, 10.67f}, {9.97f, 11.34f}, {9.80f, 12.07f}, {9.70f, 12.85f}, {9.67f, 13.65f}, {9.71f, 14.47f},
         {9.81f, 15.15f}, {9.96f, 15.79f}, {10.17f, 16.39f}, {10.43f, 16.95f}, {10.74f, 17.47f}, {11.11f,
         17.95f}, {11.53f, 18.38f}, {12.01f, 18.77f}, {12.53f, 19.12f}, {13.11f, 19.43f}, {13.53f, 19.61f},
         {13.98f, 19.77f}, {14.45f, 19.91f}, {14.95f, 20.03f}, {16.01f, 20.21f}, {17.14f, 20.30f}, {18.29f,
         20.30f}};
    static const std::vector<Point> kInO = {{16.23f, 18.86f}, {15.52f, 18.67f}, {14.90f, 18.40f}, {14.36f, 18.05f}, {13.90f, 17.61f}, {13.51f,
         17.09f}, {13.20f, 16.48f}, {12.97f, 15.79f}, {12.81f, 15.01f}, {12.73f, 14.14f}, {12.71f, 13.44f},
         {12.73f, 12.78f}, {12.80f, 12.16f}, {12.91f, 11.58f}, {13.07f, 11.04f}, {13.26f, 10.55f}, {13.49f,
         10.10f}, {13.76f, 9.70f}, {14.07f, 9.35f}, {14.42f, 9.05f}, {14.93f, 8.73f}, {15.48f, 8.48f}, {16.09f,
         8.31f}, {16.78f, 8.20f}, {17.55f, 8.15f}, {18.53f, 8.18f}, {19.40f, 8.31f}, {20.17f, 8.54f}, {20.84f,
         8.87f}, {21.41f, 9.31f}, {21.87f, 9.85f}, {22.25f, 10.50f}, {22.52f, 11.26f}, {22.71f, 12.14f},
         {22.80f, 13.12f}, {22.81f, 13.86f}, {22.77f, 14.55f}, {22.69f, 15.20f}, {22.55f, 15.79f}, {22.37f,
         16.34f}, {22.14f, 16.84f}, {21.87f, 17.29f}, {21.55f, 17.69f}, {21.18f, 18.03f}, {20.77f, 18.32f},
         {20.48f, 18.47f}, {20.17f, 18.61f}, {19.83f, 18.72f}, {19.08f, 18.90f}, {18.28f, 19.00f}, {17.44f,
         19.01f}, {17.02f, 18.98f}};
    static const std::vector<Point> kK = {{33.94f, 13.94f}, {34.28f, 13.97f}, {40.33f, 19.94f}, {44.01f, 19.92f}, {35.99f, 12.58f}, {42.86f,
         7.20f}, {40.52f, 7.20f}, {34.24f, 12.33f}, {33.95f, 12.32f}, {33.92f, 7.21f}, {30.92f, 7.21f}, {30.92f,
         19.94f}, {33.92f, 19.92f}};
    const auto out = [&](const std::vector<Point> &shape) { return outOf(shape.data(), shape.size(), x, y); };
    return std::min(std::max(out(kO), -out(kInO)), out(kK));
}
// The same, from places worked out once, ten a texel: the outlines have over
// a hundred lines.
float okWord(float x, float y)
{
    constexpr int kStep = 10, kWide = 54 * kStep + 2, kHigh = 24 * kStep + 2;
    static const std::vector<float> kPlaces = [] {
        std::vector<float> places(size_t(kWide) * kHigh);
        for (int i = 0; i < kWide * kHigh; ++i)
        {
            places[size_t(i)] = okOutline(float(i % kWide) / kStep, float(i / kWide) / kStep);
        }
        return places;
    }();
    const float across = std::clamp(x * kStep, 0.0f, float(kWide) - 1.001f);
    const float down = std::clamp(y * kStep, 0.0f, float(kHigh) - 1.001f);
    const float *at = &kPlaces[size_t(int(down)) * kWide + size_t(int(across))];
    const float right = across - std::floor(across), low = down - std::floor(down);
    return std::lerp(std::lerp(at[0], at[1], right), std::lerp(at[kWide], at[kWide + 1], right), low);
}
// Its dark edge, a pixel wide, fading out.
float okEdge(float off) { return std::clamp((1.5f - off) / 0.7f, 0.0f, 1.0f); }

// Frog Log's box for its OK and the number under it: a dark line, a light one
// lit from the top left, two sunk places. The word is found by what the lower
// place has not there: ours over the game's, or, in a box cut short of it,
// the game's own.
constexpr float kOkSlot = 21.0f; // from the upper place down to the lower
bool isOkBox(const uint8_t *texels, uint32_t width, uint32_t height)
{
    const auto alpha = [&](uint32_t x) { return texels[(size_t(35) * width + x) * 4u + 3u]; };
    return height == 48u && width > 16u && width <= 54u && !alpha(0) && alpha(1) >= 0x70u && !alpha(4) && !alpha(5) &&
           alpha(6) > 0u && alpha(6) <= 12u && alpha(7) >= 0x30u;
}

Drawn okBoxAt(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, float x, float y)
{
    const float right = width == 54u ? 52.0f : kOn;
    const Off off = offBox(x, y, 1.0f, 1.0f, right, 47.0f, 2.5f);
    if (off.distance > 0.0f)
    {
        return std::nullopt;
    }
    if (off.distance > -1.0f)
    {
        return Ink{kFrameDark};
    }
    if (off.distance > -2.0f)
    {
        const Ink side = off.x < 0.0f ? Ink{{250, 249, 242}, 0.275f} : Ink{{104, 104, 95}, 0.29f};
        const Ink level = off.y < 0.0f ? Ink{{251, 251, 247}, 0.455f} : Ink{{86, 85, 80}, 0.353f};
        const float t = off.y * off.y;
        return Ink{mixed(side.rgb, level.rgb, t), side.alpha + (level.alpha - side.alpha) * t};
    }
    const bool upper = y < 24.0f;
    const float under = upper ? y + kOkSlot : y;
    const auto out = [&](float px, float py) {
        return offBox(px, py, 6.0f, 25.0f, width == 54u ? 47.0f : kOn, 44.0f, 2.5f).distance;
    };
    const float depth = out(x, under);
    if (depth > 0.0f)
    {
        return std::nullopt;
    }
    if (depth > -1.0f)
    {
        return Ink{{255, 255, 255}, 0.07f};
    }
    const auto ground = [&] {
        return blended(texels, width, height, x, under, [&](uint32_t tx, uint32_t ty) {
            return texels[(size_t(ty) * width + tx) * 4u] < 0xA0u && out(float(tx) + 0.5f, float(ty) + 0.5f) <= -1.2f;
        });
    };
    // The K's stem and the O's side, and the O's middle: the word is there.
    const auto grey = [&](uint32_t tx) { return texels[(size_t(14) * width + tx) * 4u] == 119u; };
    if (upper && width == 54u && grey(11u) && grey(32u) && !grey(18u))
    {
        const float off = okWord(x, y);
        if (off <= 0.0f)
        {
            return Ink{{119, 119, 119}};
        }
        const Drawn behind = ground();
        const float edge = okEdge(off), alpha = edge + (behind ? behind->alpha * (1.0f - edge) : 0.0f);
        return alpha > 0.0f ? Drawn{Ink{mixed(behind ? behind->rgb : kFrameDark, kFrameDark, edge / alpha), alpha}}
                            : std::nullopt;
    }
    if (upper)
    {
        const uint8_t *t = &texels[(size_t(y) * width + size_t(x)) * 4u];
        if (t[3] > texels[(size_t(under) * width + size_t(x)) * 4u + 3u] + 12u)
        {
            return Ink{{float(t[0]), float(t[1]), float(t[2])}, std::min(float(t[3]) / 127.0f, 1.0f)};
        }
    }
    return ground();
}

// The same word lit, on its blue light, drawn over the box while the two
// weapons can be combined: its texels start 6 right of the box's and 4 below.
constexpr uint32_t kOkLightWide = 40u, kOkLightHigh = 18u;
bool isOkLight(const uint8_t *texels, uint32_t width, uint32_t height)
{
    const auto red = [&](uint32_t x) { return int(texels[(size_t(10) * width + x) * 4u]); };
    return width == kOkLightWide && height == kOkLightHigh && red(12u) > 0 && red(5u) > red(12u) * 2 &&
           red(26u) > red(12u) * 2 && std::abs(red(5u) - red(26u)) <= 2;
}
Drawn okLightAt(const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, float x, float y)
{
    const float off = okWord(x + 6.0f, y + 4.0f);
    if (off <= 0.0f)
    {
        // Lit from above, the K's stem's shades down it.
        const float down = std::clamp(y - 0.5f, 4.0f, 15.0f);
        const uint32_t row = std::min(uint32_t(down), 14u);
        const auto shade = [&](uint32_t ty) {
            const uint8_t *t = &texels[(size_t(ty) * width + 26u) * 4u];
            return Rgb{float(t[0]), float(t[1]), float(t[2])};
        };
        return Ink{mixed(shade(row), shade(row + 1u), down - float(row))};
    }
    // The light, one colour that fades out at its sides.
    const Drawn all = blended(texels, width, height, x, y, [](uint32_t, uint32_t) { return true; });
    const uint8_t *in = &texels[(size_t(10) * width + 12u) * 4u];
    const Ink light{{float(in[0]), float(in[1]), float(in[2])}, all ? all->alpha : 0.0f};
    // The edge, the texel left of the K's stem.
    const uint8_t *t = &texels[(size_t(10) * width + 24u) * 4u];
    const float edge = okEdge(off);
    const Rgb dark{float(t[0]), float(t[1]), float(t[2])};
    const float alpha = light.alpha + (1.0f - light.alpha) * edge;
    return alpha > 0.0f ? Drawn{Ink{mixed(light.rgb, dark, edge / alpha), alpha}} : std::nullopt;
}

// The dashes that run about what the cursor is on, cut where they come in and
// go out (or by ui_fit's fitDashes): two texels of light in a faint ring, one
// bar of the light's size with round ends.
constexpr uint64_t kDashPalette = 0x330F437FB2C1D21Dull;
struct Dash
{
    float left, top, right, bottom;
};
std::optional<Dash> dashOf(const uint8_t *texels, uint32_t width, uint32_t height)
{
    if (!((height == 6u && width >= 1u && width <= 16u) || (width == 6u && height >= 1u && height <= 16u)))
    {
        return std::nullopt;
    }
    uint32_t x0 = width, y0 = height, x1 = 0u, y1 = 0u;
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            const uint8_t *t = texels + (size_t(y) * width + x) * 4u;
            if (t[3] && (t[0] < 0x90u || t[0] > 0xA8u || t[1] < 0xD0u || t[2] < 0xD0u))
            {
                return std::nullopt;
            }
            if (t[3] >= 0x70u)
            {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x + 1u);
                y1 = std::max(y1, y + 1u);
            }
        }
    }
    if (x0 >= x1)
    {
        return std::nullopt;
    }
    return Dash{float(x0), float(y0), float(x1), float(y1)};
}

// The ends of the line between a list's rows: dark over light, joined at the
// end, in the line's own two colours.
constexpr uint64_t kRowPalette = 0x2E2522E72559C3DFull;
struct RowEnd
{
    uint64_t texels, palette;
    uint32_t width, height;
    bool left;
};
constexpr RowEnd kRowEnds[] = {
    {0xE1F969EC7121B115ull, kRowPalette, 10u, 6u, true},
    {0x1544D8FDBC8C2EB4ull, kRowPalette, 10u, 6u, false},
    {0x61A56655B8B0E199ull, kPanelPalette, 10u, 6u, true},
    {0xBA38814C7C89DAB5ull, kPanelPalette, 10u, 6u, false},
    {0x5D3F7E0D10990B3Full, kMaterialsPalette, 10u, 6u, true},
    {0x66F9EE4D68B532B2ull, kMaterialsPalette, 10u, 6u, false},
};
// The line itself, of any length: ours too, or it steps against its ends.
bool isRow(const uint8_t *texels, uint32_t width, uint32_t height)
{
    for (uint32_t i = 0; height == 6u && i < width * height; ++i)
    {
        const uint8_t *t = texels + size_t(i) * 4u;
        const uint32_t y = i / width;
        if (y == 2u || y == 4u ? t[3] < 0x70u || (y == 2u ? t[0] > 24u : t[0] < 110u || t[0] > 126u) : t[3] != 0u)
        {
            return false;
        }
    }
    return height == 6u;
}
Drawn rowEndAt(const RowEnd &r, const std::vector<uint8_t> &texels, float x, float y)
{
    const Off off = r.left ? offBox(x, y, 2.0f, 2.0f, kOn, 5.0f, 1.0f) : offBox(x, y, -kOn, 2.0f, 8.0f, 5.0f, 1.0f);
    if (off.distance > 0.0f || off.distance <= -1.0f)
    {
        return std::nullopt;
    }
    const auto line = [&](uint32_t row) {
        const uint8_t *t = &texels[(size_t(row) * r.width + 5u) * 4u];
        return Rgb{float(t[0]), float(t[1]), float(t[2])};
    };
    // Round the end, the one runs into the other.
    return mixed(line(2u), line(4u), 0.5f + 0.5f * off.y);
}

// The files' screens: a memory card slot's frame, whole and as it is cut; the
// mark before a file's chapter, dark on the left and light on the right, as
// the rows' lines are; the shade under a level; and the buttons of a question,
// their line closed at the corners; and the two icons (iconAt).
// The transporter's picture has a palette of its own in each language, and two
// more in the Insectron's menus: English, German, French, Spanish, Italian,
// the Insectron's load and password.
constexpr uint64_t kTransporterPalettes[] = {0x1B48DC696D8B3CB6ull, 0x0F76E0D0DF0E0308ull, 0xBAD97F18E00D1F23ull,
                                             0xA8F8834343358334ull, 0x66AD50140FB77E3Eull, 0x34549CCD4568E276ull,
                                             0xA009A55F5E2CED16ull};
struct FilePiece
{
    uint64_t texels, palette;
    uint32_t width, height;
    enum Kind { Slot, Mark, Shade, Button, Clock, Transporter } kind;
};
constexpr FilePiece kFilePieces[] = {
    {0x3675ED52B69A83C7ull, kSilverPalette, 70u, 34u, FilePiece::Slot},
    {0x4FE19C508C6A2780ull, kSilverPalette, 52u, 34u, FilePiece::Slot},
    {0x6FB643CE59F77F20ull, kSilverPalette, 26u, 34u, FilePiece::Slot},
    {0x2A5E6F5C9E9BE7D1ull, kRowPalette, 6u, 24u, FilePiece::Mark},
    {0xCC66319913CA6ED0ull, kSilverPalette, 42u, 16u, FilePiece::Shade},
    {0x1A69F5B85A2D4E28ull, kSilverPalette, 52u, 26u, FilePiece::Button},
    {0x8F8634A407E27508ull, kSilverPalette, 52u, 26u, FilePiece::Button},
    {0x28A4047C8A07F78Eull, kSilverPalette, 16u, 18u, FilePiece::Clock},
    {0xC04ED60764EF8F1Cull, kTransporterPalettes[0], 22u, 24u, FilePiece::Transporter},
    {0xBD3E84A14C00B220ull, kTransporterPalettes[1], 22u, 24u, FilePiece::Transporter},
    {0x9A505149C950964Eull, kTransporterPalettes[2], 22u, 24u, FilePiece::Transporter},
    {0x3C88C8E7695CF3D5ull, kTransporterPalettes[3], 22u, 24u, FilePiece::Transporter},
    {0x60EEBDD9BC882D99ull, kTransporterPalettes[4], 22u, 24u, FilePiece::Transporter},
    {0xFB8A0D9ADA104526ull, kTransporterPalettes[5], 22u, 24u, FilePiece::Transporter},
    {0x90449E980545753Eull, kTransporterPalettes[6], 22u, 24u, FilePiece::Transporter},
};
Drawn filePieceAt(const FilePiece &p, const std::vector<uint8_t> &texels, float x, float y)
{
    const float right = float(p.width) - 1.0f, bottom = float(p.height) - 1.0f;
    if (p.kind == FilePiece::Slot)
    {
        const bool onRight = p.width == 70u && x > right * 0.5f, top = y < 17.0f;
        return thinAt(kThinSilver, onRight, top, onRight ? 68.0f - x : x - 2.0f, top ? y - 2.0f : 32.0f - y);
    }
    if (p.kind == FilePiece::Mark)
    {
        const float distance = offBox(x, y, 1.0f, 1.0f, 5.0f, 22.0f, 1.5f).distance;
        if (distance > 0.0f || distance <= -1.0f)
        {
            return std::nullopt;
        }
        // Dark over the top too, light under the bottom, from one to the other
        // about the two corners between.
        const float along = (y - 11.5f) / 10.5f;
        return mixed({0, 0, 0}, {180, 180, 180}, std::clamp(0.5f + (x - 3.0f) * 0.5f + 0.7f * std::pow(along, 9.0f), 0.0f, 1.0f));
    }
    const float distance = offBox(x, y, 1.0f, 1.0f, right, bottom, 2.0f).distance;
    if (distance > 0.0f)
    {
        return std::nullopt;
    }
    if (p.kind == FilePiece::Shade)
    {
        return Rgb{0, 0, 0};
    }
    if (distance > -1.0f)
    {
        return Rgb{117, 122, 131};
    }
    return blended(texels, p.width, p.height, x, y, [&](uint32_t tx, uint32_t ty) {
        return tx >= 2u && ty >= 2u && tx < p.width - 2u && ty < p.height - 2u;
    });
}

// The scroll bar beside the files: a round-ended frame of the small frames'
// walls and bars about a dark place, in three pieces, the ends 16 rows and
// what is between them. Its palette is the transporter's, a language's each:
// known by its walls' colours.
constexpr Metal kScrollFrame{{205, 204, 221}, {107, 108, 123}, {195, 194, 213}, {183, 183, 205}, {137, 136, 153}};
struct ScrollBar
{
    bool top = false, bottom = false; // the frame ends in this piece
};
std::optional<ScrollBar> scrollBarOf(const uint8_t *texels, uint32_t width, uint32_t height)
{
    constexpr uint32_t kWide = 16u, kEnd = 16u, kCurve = 6u;
    if (width != kWide || height < 1u || height > 64u)
    {
        return std::nullopt;
    }
    const auto texel = [&](uint32_t x, uint32_t y) { return texels + (size_t(y) * width + x) * 4u; };
    const auto clear = [&](uint32_t y) {
        for (uint32_t x = 0; x < width; ++x)
        {
            if (texel(x, y)[3] >= 0x40u)
            {
                return false;
            }
        }
        return true;
    };
    ScrollBar bar;
    bar.top = clear(0u);
    bar.bottom = clear(height - 1u);
    if ((bar.top || bar.bottom) && (height != kEnd || bar.top == bar.bottom))
    {
        return std::nullopt;
    }
    const auto is = [&](uint32_t x, uint32_t y, const Rgb &colour) {
        const uint8_t *t = texel(x, y);
        return t[3] >= 0x70u && std::abs(float(t[0]) - colour[0]) < 6.0f && std::abs(float(t[1]) - colour[1]) < 6.0f &&
               std::abs(float(t[2]) - colour[2]) < 6.0f;
    };
    for (uint32_t y = bar.top ? kCurve : 0u; y < height - (bar.bottom ? kCurve : 0u); ++y)
    {
        for (const uint32_t wall : {2u, 11u})
        {
            if (!is(wall - 1u, y, kFrameDark) || !is(wall, y, kScrollFrame.wallLight) ||
                !is(wall + 1u, y, kScrollFrame.wallMiddle) || !is(wall + 2u, y, kScrollFrame.wallShade))
            {
                return std::nullopt;
            }
        }
    }
    return bar;
}

Drawn scrollBarAt(const ScrollBar &bar, uint32_t height, float x, float y)
{
    // In from the metal's outer edges.
    const bool right = x > 8.0f;
    const float a = right ? 14.0f - x : x - 2.0f;
    const float b = bar.top ? y - 2.0f : bar.bottom ? float(height) - 2.0f - y : kOn;
    if (!inCorner(a + 1.0f, b + 1.0f, 3.0f))
    {
        return std::nullopt;
    }
    if (!inCorner(a, b, 2.0f))
    {
        return kFrameDark;
    }
    if (!inCorner(a - 3.0f, b - 2.0f, 1.2f))
    {
        const bool wall = a < 3.5f && (b >= 2.0f || a * 2.0f < b * 3.0f);
        return wall ? wallColour(kScrollFrame, std::clamp(right ? 3.0f - a : a, 0.0f, 2.9f))
                    : barColour(kScrollFrame, bar.top ? b : 2.0f - b);
    }
    if (!inCorner(a - 4.0f, b - 3.0f, 1.0f))
    {
        return kFrameDark;
    }
    // The place, lighter to the right, and dark under an end.
    const float light = std::clamp((x - 6.5f) / 3.0f, 0.0f, 1.0f) * std::clamp((b - 3.0f) / 2.0f, 0.0f, 1.0f);
    return mixed({30, 33, 38}, {44, 45, 55}, light);
}

// The gauges of the menus: HP, AP and Exp on a member's card, a weapon's
// elements. What fills one is a column of each of a few colours, drawn many
// pixels wide: they run into each other here. Its frame is a run between two
// caps, whose corners bend. Both are known by their colours, which a language's
// sheet has up to 8 apart from another's.
struct Gauge
{
    enum Part { Fill, Left, Right } part;
    float top, bottom; // of the fill, or of the frame's dark line
};
std::optional<Gauge> gaugeOf(const uint8_t *texels, uint32_t width, uint32_t height)
{
    // Each fill's first and last colour: HP, AP, Exp, then the elements.
    constexpr uint8_t kFills[][2][3] = {
        {{189, 81, 20}, {250, 226, 161}},   {{18, 187, 77}, {162, 249, 228}},   {{39, 140, 206}, {178, 219, 247}},
        {{49, 93, 193}, {156, 177, 225}},   {{164, 34, 20}, {211, 146, 136}},   {{172, 166, 51}, {214, 212, 157}},
        {{168, 221, 228}, {214, 238, 242}}, {{73, 171, 97}, {166, 215, 178}},
    };
    constexpr uint8_t kLine[] = {10, 10, 10}, kGrounds[][3] = {{51, 22, 5}, {54, 53, 52}, {48, 72, 89}};
    if ((width != 8u && width != 10u) || height < 4u || height > 8u)
    {
        return std::nullopt;
    }
    const auto texel = [&](uint32_t x, uint32_t y) { return texels + (size_t(y) * width + x) * 4u; };
    const auto opaque = [&](uint32_t x, uint32_t y) { return texel(x, y)[3] >= 0x70u; };
    const auto is = [&](uint32_t x, uint32_t y, const uint8_t *colour) {
        constexpr int kApart = 8;
        return opaque(x, y) && std::equal(colour, colour + 3, texel(x, y), [](uint8_t a, uint8_t b) { return std::abs(int(a) - int(b)) <= kApart; });
    };
    uint32_t top = 0u, bottom = height;
    while (top < height && !opaque(width / 2u, top))
    {
        ++top;
    }
    while (bottom > top && !opaque(width / 2u, bottom - 1u))
    {
        --bottom;
    }
    if (top == 0u || bottom == height || bottom - top < 3u)
    {
        return std::nullopt;
    }
    const auto rows = [&](uint32_t from, uint32_t to, const auto &holds) {
        for (uint32_t y = from; y < to; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                if (!holds(x, y))
                {
                    return false;
                }
            }
        }
        return true;
    };
    for (const auto &fill : kFills)
    {
        if (is(0u, top, fill[0]) && is(width - 1u, top, fill[1]))
        {
            const bool alike = rows(top, bottom, [&](uint32_t x, uint32_t y) { return is(x, y, texel(x, top)); });
            return alike ? std::optional<Gauge>({Gauge::Fill, float(top), float(bottom)}) : std::nullopt;
        }
    }
    for (const auto &ground : kGrounds)
    {
        if (width != 8u || !is(4u, top + 1u, ground))
        {
            continue;
        }
        // Two columns from the open side the frame is whole; its closed end is
        // a clear column, the line, and the ground two columns in.
        for (const bool left : {true, false})
        {
            const auto in = [&](uint32_t x) { return left ? x : width - 1u - x; };
            const bool cap = rows(top, bottom, [&](uint32_t x, uint32_t y) {
                const uint32_t a = in(x);
                const bool level = y == top || y == bottom - 1u;
                return a == 0u || (a == 1u && level) ? !opaque(x, y) : is(x, y, a == 1u || level ? kLine : ground);
            });
            if (cap)
            {
                return Gauge{left ? Gauge::Left : Gauge::Right, float(top), float(bottom)};
            }
        }
    }
    return std::nullopt;
}

Drawn gaugeAt(const Gauge &g, const std::vector<uint8_t> &texels, uint32_t width, float x, float y)
{
    if (g.part == Gauge::Fill)
    {
        if (y < g.top || y >= g.bottom)
        {
            return std::nullopt;
        }
        // Each column's colour with half of its neighbours', then from one
        // column's middle to the next's.
        const auto column = [&](int at) {
            const uint8_t *t = &texels[(size_t(g.top) * width + size_t(std::clamp(at, 0, int(width) - 1))) * 4u];
            return Rgb{float(t[0]), float(t[1]), float(t[2])};
        };
        const auto smooth = [&](int at) {
            return mixed(column(at), mixed(column(at - 1), column(at + 1), 0.5f), 0.5f);
        };
        const float at = std::floor(x - 0.5f);
        return mixed(smooth(int(at)), smooth(int(at) + 1), x - 0.5f - at);
    }
    const bool left = g.part == Gauge::Left;
    const float off = offBox(x, y, left ? 1.0f : -kOn, g.top, left ? kOn : float(width) - 1.0f, g.bottom, 2.0f).distance;
    const uint8_t *ground = &texels[(size_t(g.top + 1.0f) * width + 4u) * 4u];
    return off > 0.0f    ? Drawn{}
           : off > -1.0f ? Drawn{Rgb{10, 10, 10}}
                         : Drawn{Rgb{float(ground[0]), float(ground[1]), float(ground[2])}};
}

// The files' two icons, the clock by the time played and the transporter by the
// place, traced from drawings Gemini made of the game's: flat shapes, each over
// the ones before.
struct Layer
{
    enum Kind { Flat, Face, Light, Clear, Blend };
    Rgb colour;
    std::vector<Point> shape;
    Kind kind = Flat;      // Face: the clock's, its middle lighter; Light: the game's
    uint32_t column = 0u;  // shades, down this column of its texels; Clear: an opening;
                           // Blend: the game's shades, smooth
    Point least{}, most{}; // the box it lies in

    bool holds(float x, float y) const
    {
        if (x < least.x || x > most.x || y < least.y || y > most.y)
        {
            return false;
        }
        bool inside = false;
        for (size_t i = 0, j = shape.size() - 1u; i < shape.size(); j = i++)
        {
            const Point &a = shape[i], &b = shape[j];
            inside ^= (a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x;
        }
        return inside;
    }
};
std::vector<Layer> laid(std::vector<Layer> layers)
{
    for (Layer &layer : layers)
    {
        layer.least = layer.most = layer.shape.front();
        for (const Point &p : layer.shape)
        {
            layer.least = {std::min(layer.least.x, p.x), std::min(layer.least.y, p.y)};
            layer.most = {std::max(layer.most.x, p.x), std::max(layer.most.y, p.y)};
        }
    }
    return layers;
}
const std::vector<Layer> &iconOf(bool clock)
{
    static const std::vector<Layer> kClock = laid({
        {{16, 16, 16},
         {{7.13f, 16.89f}, {6.72f, 16.82f}, {5.94f, 16.6f}, {5.2f, 16.29f}, {4.5f, 15.88f}, {3.83f, 15.39f},
          {3.52f, 15.1f}, {3.22f, 14.8f}, {2.61f, 14.06f}, {2.11f, 13.27f}, {1.69f, 12.43f}, {1.37f, 11.55f},
          {1.15f, 10.64f}, {1.03f, 9.71f}, {1.0f, 8.77f}, {1.07f, 7.83f}, {1.25f, 6.9f}, {1.52f, 5.99f},
          {1.9f, 5.11f}, {2.37f, 4.27f}, {2.66f, 3.86f}, {2.97f, 3.47f}, {3.65f, 2.77f}, {4.02f, 2.46f},
          {4.82f, 1.92f}, {5.66f, 1.51f}, {6.11f, 1.35f}, {6.56f, 1.22f}, {7.25f, 1.1f}, {7.73f, 1.06f},
          {8.44f, 1.07f}, {9.15f, 1.17f}, {9.85f, 1.35f}, {10.78f, 1.73f}, {11.37f, 2.05f}, {11.92f, 2.44f},
          {12.43f, 2.89f}, {12.92f, 3.39f}, {13.5f, 4.14f}, {13.81f, 4.65f}, {14.09f, 5.17f}, {14.33f, 5.72f},
          {14.54f, 6.29f}, {14.7f, 6.87f}, {14.83f, 7.46f}, {14.91f, 8.06f}, {14.95f, 8.67f}, {14.95f, 9.29f},
          {14.91f, 9.91f}, {14.83f, 10.53f}, {14.64f, 11.36f}, {14.38f, 12.16f}, {14.05f, 12.91f}, {13.65f, 13.62f},
          {13.2f, 14.27f}, {12.68f, 14.86f}, {12.12f, 15.39f}, {11.51f, 15.85f}, {10.85f, 16.24f}, {10.16f, 16.54f},
          {9.44f, 16.77f}, {8.43f, 16.93f}, {7.69f, 16.94f}}},
        {{188, 187, 199},
         {{7.0f, 15.86f}, {6.47f, 15.73f}, {5.85f, 15.5f}, {5.36f, 15.25f}, {4.89f, 14.95f}, {4.45f, 14.61f},
          {4.04f, 14.22f}, {3.65f, 13.79f}, {3.31f, 13.33f}, {2.99f, 12.84f}, {2.72f, 12.31f}, {2.49f, 11.76f},
          {2.29f, 11.19f}, {2.15f, 10.6f}, {2.01f, 9.58f}, {2.04f, 9.51f}, {2.58f, 9.48f}, {2.77f, 9.42f},
          {2.96f, 9.17f}, {2.99f, 9.06f}, {2.98f, 8.89f}, {2.9f, 8.73f}, {2.71f, 8.55f}, {2.02f, 8.48f},
          {2.05f, 8.0f}, {2.14f, 7.44f}, {2.3f, 6.78f}, {2.52f, 6.14f}, {2.79f, 5.54f}, {3.11f, 4.97f},
          {3.47f, 4.44f}, {3.87f, 3.95f}, {4.3f, 3.51f}, {4.78f, 3.13f}, {5.28f, 2.79f}, {5.81f, 2.51f},
          {6.37f, 2.3f}, {7.26f, 2.09f}, {7.47f, 2.07f}, {7.49f, 2.64f}, {7.61f, 2.87f}, {7.81f, 3.0f},
          {7.96f, 3.03f}, {8.12f, 3.01f}, {8.26f, 2.94f}, {8.44f, 2.75f}, {8.49f, 2.09f}, {8.73f, 2.09f},
          {9.53f, 2.28f}, {10.15f, 2.52f}, {10.65f, 2.78f}, {11.13f, 3.09f}, {11.57f, 3.44f}, {11.99f, 3.84f},
          {12.37f, 4.27f}, {12.71f, 4.75f}, {13.02f, 5.26f}, {13.3f, 5.8f}, {13.53f, 6.37f}, {13.71f, 6.97f},
          {13.85f, 7.59f}, {13.94f, 8.27f}, {13.94f, 8.5f}, {13.35f, 8.52f}, {13.14f, 8.63f}, {13.05f, 8.73f},
          {13.0f, 8.85f}, {13.0f, 9.15f}, {13.1f, 9.34f}, {13.32f, 9.47f}, {13.94f, 9.51f}, {13.91f, 9.99f},
          {13.8f, 10.67f}, {13.61f, 11.36f}, {13.37f, 12.02f}, {13.08f, 12.64f}, {12.74f, 13.22f}, {12.35f, 13.75f},
          {11.93f, 14.23f}, {11.46f, 14.66f}, {10.97f, 15.03f}, {10.43f, 15.34f}, {9.88f, 15.6f}, {9.29f, 15.79f},
          {8.59f, 15.92f}, {8.51f, 15.91f}, {8.49f, 15.88f}, {8.46f, 15.36f}, {8.38f, 15.17f}, {8.15f, 15.0f},
          {7.99f, 14.98f}, {7.84f, 15.0f}, {7.64f, 15.11f}, {7.52f, 15.28f}, {7.48f, 15.91f}},
         Layer::Face},
        {{16, 16, 16},
         {{8.27f, 11.18f}, {8.43f, 11.09f}, {8.74f, 10.79f}, {12.04f, 7.46f}, {12.17f, 7.27f}, {12.22f, 6.96f},
          {12.17f, 6.75f}, {12.07f, 6.56f}, {11.82f, 6.32f}, {11.66f, 6.23f}, {11.49f, 6.18f}, {11.24f, 6.19f},
          {11.06f, 6.24f}, {10.67f, 6.57f}, {8.8f, 8.42f}, {8.77f, 4.3f}, {8.7f, 4.1f}, {8.52f, 3.88f},
          {8.24f, 3.75f}, {7.89f, 3.72f}, {7.65f, 3.76f}, {7.45f, 3.86f}, {7.3f, 4.02f}, {7.19f, 4.24f},
          {7.19f, 10.38f}, {7.21f, 10.66f}, {7.25f, 10.78f}, {7.5f, 11.07f}, {7.65f, 11.16f}, {7.91f, 11.23f},
          {8.08f, 11.23f}}},
    });
    static const std::vector<Layer> kTransporter = laid({
        {{87, 130, 149},
         {{19.7f, 17.89f}, {19.52f, 17.53f}, {19.26f, 17.16f}, {18.94f, 16.82f}, {18.7f, 16.61f}, {18.28f, 16.32f},
          {17.77f, 16.04f}, {16.48f, 15.48f}, {15.45f, 15.15f}, {14.88f, 15.01f}, {13.66f, 14.79f},
          {12.35f, 14.64f}, {11.67f, 14.6f}, {10.29f, 14.56f}, {8.68f, 14.63f}, {7.45f, 14.77f}, {5.73f, 15.1f},
          {4.98f, 15.3f}, {4.52f, 15.46f}, {3.06f, 16.11f}, {2.31f, 16.6f}, {1.89f, 16.97f}, {1.58f, 17.34f},
          {1.35f, 17.72f}, {1.2f, 18.09f}, {1.19f, 5.46f}, {1.29f, 5.28f}, {1.39f, 5.18f}, {1.51f, 5.12f},
          {1.65f, 5.1f}, {1.82f, 5.12f}, {5.23f, 6.32f}, {5.27f, 2.52f}, {5.29f, 2.39f}, {5.38f, 2.26f},
          {5.5f, 2.16f}, {5.63f, 2.12f}, {5.81f, 2.11f}, {5.95f, 2.16f}, {7.07f, 2.96f}, {7.96f, 3.45f},
          {8.4f, 3.65f}, {9.27f, 3.92f}, {9.71f, 4.0f}, {10.58f, 4.06f}, {11.45f, 3.97f}, {12.0f, 3.84f},
          {12.56f, 3.65f}, {13.13f, 3.4f}, {13.68f, 3.1f}, {14.24f, 2.74f}, {15.06f, 2.14f}, {15.27f, 2.11f},
          {15.5f, 2.17f}, {15.67f, 2.34f}, {15.71f, 2.56f}, {15.74f, 6.32f}, {16.19f, 6.18f}, {19.15f, 5.12f},
          {19.32f, 5.1f}, {19.48f, 5.12f}, {19.61f, 5.2f}, {19.74f, 5.33f}, {19.78f, 5.91f}, {19.79f, 6.97f},
          {19.79f, 18.18f}}, Layer::Light, 1u},
        {{80, 150, 175},
         {{1.64f, 16.04f}, {1.66f, 5.82f}, {1.67f, 5.6f}, {1.7f, 5.57f}, {5.23f, 6.84f}, {5.26f, 15.21f},
          {4.11f, 15.63f}, {3.0f, 16.14f}, {2.27f, 16.64f}, {1.89f, 16.97f}, {1.66f, 17.21f}}, Layer::Light, 2u},
        {{80, 150, 175},
         {{5.7f, 8.93f}, {5.73f, 2.59f}, {7.06f, 3.51f}, {7.74f, 3.87f}, {8.29f, 4.11f}, {8.66f, 4.24f},
          {9.41f, 4.43f}, {9.78f, 4.49f}, {10.54f, 4.53f}, {11.3f, 4.47f}, {11.68f, 4.4f}, {12.45f, 4.2f},
          {12.84f, 4.05f}, {13.48f, 3.75f}, {14.12f, 3.39f}, {15.25f, 2.58f}, {15.27f, 15.09f}, {14.02f, 14.85f},
          {12.65f, 14.67f}, {11.73f, 14.6f}, {10.33f, 14.56f}, {8.91f, 14.62f}, {7.82f, 14.71f}, {5.69f, 15.11f}},
         Layer::Light, 6u},
        {{80, 150, 175},
         {{19.2f, 17.08f}, {18.7f, 16.62f}, {18.2f, 16.28f}, {17.82f, 16.06f}, {16.69f, 15.56f}, {15.72f, 15.22f},
          {15.75f, 7.39f}, {15.77f, 6.84f}, {19.32f, 5.57f}, {19.35f, 17.04f}, {19.35f, 17.26f}}, Layer::Light, 2u},
        {{20, 20, 21},
         {{8.75f, 22.91f}, {7.65f, 22.8f}, {6.61f, 22.63f}, {5.63f, 22.41f}, {4.73f, 22.15f}, {3.91f, 21.84f},
          {3.19f, 21.5f}, {2.56f, 21.12f}, {2.04f, 20.71f}, {1.63f, 20.27f}, {1.35f, 19.81f}, {1.2f, 19.32f},
          {1.19f, 17.63f}, {1.4f, 17.1f}, {1.72f, 16.63f}, {2.32f, 16.07f}, {2.97f, 15.64f}, {4.04f, 15.13f},
          {5.09f, 14.75f}, {5.92f, 14.53f}, {7.35f, 14.27f}, {8.08f, 14.17f}, {9.55f, 14.06f}, {11.02f, 14.04f},
          {12.49f, 14.13f}, {13.93f, 14.31f}, {15.08f, 14.54f}, {15.97f, 14.78f}, {16.94f, 15.13f},
          {17.83f, 15.54f}, {18.51f, 15.96f}, {18.88f, 16.25f}, {19.19f, 16.55f}, {19.53f, 17.02f},
          {19.69f, 17.34f}, {19.79f, 17.69f}, {19.78f, 19.17f}, {19.75f, 19.48f}, {19.64f, 19.77f},
          {19.49f, 20.06f}, {19.29f, 20.33f}, {18.77f, 20.86f}, {18.07f, 21.34f}, {17.2f, 21.78f}, {16.18f, 22.17f},
          {14.95f, 22.5f}, {13.88f, 22.71f}, {12.74f, 22.86f}, {11.59f, 22.95f}, {10.24f, 22.98f}}},
        {{102, 72, 61},
         {{12.68f, 21.36f}, {13.6f, 21.24f}, {14.48f, 21.09f}, {15.3f, 20.9f}, {16.06f, 20.67f}, {16.76f, 20.42f},
          {17.38f, 20.14f}, {17.93f, 19.84f}, {18.4f, 19.51f}, {18.77f, 19.17f}, {19.06f, 18.8f}, {19.24f, 18.42f},
          {19.31f, 18.03f}, {19.26f, 17.64f}, {19.19f, 17.44f}, {18.96f, 17.06f}, {18.62f, 16.68f}, {18.41f, 16.5f},
          {17.9f, 16.14f}, {17.36f, 15.85f}, {16.38f, 15.44f}, {15.27f, 15.1f}, {14.47f, 14.91f}, {13.55f, 14.75f},
          {12.09f, 14.58f}, {11.14f, 14.54f}, {9.59f, 14.54f}, {8.65f, 14.6f}, {7.85f, 14.69f}, {6.68f, 14.88f},
          {5.58f, 15.13f}, {4.67f, 15.41f}, {3.83f, 15.75f}, {3.12f, 16.12f}, {2.5f, 16.55f}, {2.04f, 17.04f},
          {1.87f, 17.28f}, {1.76f, 17.51f}, {1.68f, 17.94f}, {1.72f, 18.35f}, {1.9f, 18.75f}, {2.19f, 19.14f},
          {2.6f, 19.52f}, {3.08f, 19.86f}, {3.65f, 20.17f}, {4.68f, 20.59f}, {5.46f, 20.84f}, {6.3f, 21.04f},
          {7.48f, 21.26f}, {8.46f, 21.38f}, {10.23f, 21.48f}, {11.6f, 21.45f}}},
        {{78, 51, 43},
         {{9.79f, 19.57f}, {8.74f, 19.44f}, {7.77f, 19.17f}, {7.42f, 19.02f}, {7.13f, 18.85f}, {6.89f, 18.65f},
          {6.71f, 18.46f}, {6.64f, 18.34f}, {6.56f, 18.09f}, {6.57f, 17.85f}, {6.67f, 17.6f}, {7.0f, 17.25f},
          {7.28f, 17.06f}, {7.62f, 16.89f}, {8.45f, 16.64f}, {8.84f, 16.55f}, {9.71f, 16.44f}, {11.02f, 16.42f},
          {11.88f, 16.51f}, {12.67f, 16.66f}, {13.52f, 16.97f}, {13.79f, 17.11f}, {14.12f, 17.35f},
          {14.26f, 17.52f}, {14.38f, 17.71f}, {14.42f, 17.9f}, {14.41f, 18.17f}, {14.38f, 18.31f}, {14.24f, 18.51f},
          {14.06f, 18.7f}, {13.79f, 18.89f}, {13.26f, 19.16f}, {12.41f, 19.41f}, {11.58f, 19.54f}, {10.63f, 19.59f}}},
        {{102, 72, 61},
         {{11.1f, 19.2f}, {12.14f, 19.08f}, {12.93f, 18.87f}, {13.55f, 18.6f}, {13.84f, 18.4f}, {13.95f, 18.29f},
          {14.02f, 18.15f}, {14.04f, 17.96f}, {14.01f, 17.81f}, {13.89f, 17.65f}, {13.46f, 17.35f},
          {12.81f, 17.09f}, {12.0f, 16.9f}, {11.1f, 16.8f}, {10.17f, 16.78f}, {9.27f, 16.86f}, {8.43f, 17.02f},
          {7.72f, 17.26f}, {7.22f, 17.54f}, {7.06f, 17.69f}, {6.97f, 17.84f}, {6.94f, 18.0f}, {6.96f, 18.12f},
          {7.1f, 18.36f}, {7.38f, 18.57f}, {8.04f, 18.86f}, {8.6f, 19.02f}, {9.43f, 19.17f}, {10.26f, 19.22f}}},
        {{79, 163, 197},
         {{8.81f, 15.97f}, {8.72f, 15.92f}, {8.58f, 15.77f}, {8.5f, 15.49f}, {8.55f, 15.29f}, {8.61f, 15.2f},
          {8.69f, 15.13f}, {8.88f, 15.02f}, {12.12f, 15.03f}, {12.26f, 15.1f}, {12.37f, 15.19f}, {12.46f, 15.43f},
          {12.46f, 15.64f}, {12.4f, 15.77f}, {12.26f, 15.92f}, {12.09f, 16.01f}, {9.19f, 16.01f}}},
        {{79, 163, 197},
         {{14.79f, 16.96f}, {14.57f, 16.8f}, {14.48f, 16.54f}, {14.54f, 16.28f}, {14.65f, 16.13f},
          {14.78f, 16.05f}, {15.09f, 16.02f}, {16.11f, 16.04f}, {16.27f, 16.12f}, {16.42f, 16.34f},
          {16.45f, 16.52f}, {16.41f, 16.69f}, {16.31f, 16.84f}, {16.12f, 16.98f}, {15.22f, 17.0f}}},
        {{79, 163, 197},
         {{4.88f, 16.97f}, {4.64f, 16.82f}, {4.55f, 16.67f}, {4.52f, 16.5f}, {4.61f, 16.24f}, {4.73f, 16.12f},
          {4.92f, 16.02f}, {6.15f, 16.03f}, {6.39f, 16.2f}, {6.48f, 16.35f}, {6.49f, 16.61f}, {6.42f, 16.77f},
          {6.3f, 16.9f}, {6.12f, 17.0f}, {5.14f, 17.0f}}},
        {{79, 163, 197},
         {{2.85f, 18.95f}, {2.66f, 18.81f}, {2.56f, 18.62f}, {2.56f, 17.4f}, {2.64f, 17.22f}, {2.78f, 17.09f},
          {2.95f, 17.02f}, {3.13f, 17.02f}, {3.37f, 17.15f}, {3.52f, 17.38f}, {3.53f, 18.57f}, {3.47f, 18.75f},
          {3.31f, 18.91f}, {3.1f, 18.98f}}},
        {{79, 163, 197},
         {{17.77f, 18.97f}, {17.56f, 18.82f}, {17.45f, 18.61f}, {17.45f, 17.41f}, {17.53f, 17.21f},
          {17.67f, 17.09f}, {17.84f, 17.02f}, {18.02f, 17.02f}, {18.27f, 17.14f}, {18.4f, 17.34f}, {18.42f, 17.98f},
          {18.41f, 18.64f}, {18.34f, 18.79f}, {18.15f, 18.94f}, {17.98f, 18.99f}}},
        {{79, 163, 197},
         {{4.76f, 19.92f}, {4.58f, 19.73f}, {4.52f, 19.49f}, {4.6f, 19.24f}, {4.72f, 19.11f}, {4.84f, 19.04f},
          {5.26f, 19.01f}, {6.17f, 19.03f}, {6.27f, 19.07f}, {6.35f, 19.15f}, {6.48f, 19.37f}, {6.49f, 19.54f},
          {6.42f, 19.77f}, {6.31f, 19.9f}, {6.17f, 19.97f}, {5.21f, 20.0f}, {4.9f, 19.97f}}},
        {{79, 163, 197},
         {{14.78f, 19.96f}, {14.65f, 19.88f}, {14.54f, 19.75f}, {14.5f, 19.66f}, {14.47f, 19.47f},
          {14.49f, 19.36f}, {14.57f, 19.2f}, {14.71f, 19.08f}, {14.84f, 19.01f}, {16.09f, 19.02f}, {16.3f, 19.16f},
          {16.41f, 19.31f}, {16.44f, 19.49f}, {16.41f, 19.68f}, {16.31f, 19.84f}, {16.16f, 19.96f}, {15.34f, 20.0f}}},
        {{79, 163, 197},
         {{8.74f, 20.92f}, {8.54f, 20.7f}, {8.5f, 20.42f}, {8.62f, 20.17f}, {8.88f, 20.0f}, {12.09f, 20.01f},
          {12.17f, 20.03f}, {12.33f, 20.15f}, {12.46f, 20.39f}, {12.46f, 20.58f}, {12.4f, 20.75f}, {12.29f, 20.89f},
          {12.11f, 20.99f}, {9.12f, 20.98f}, {8.87f, 20.97f}}},
    });
    return clock ? kClock : kTransporter;
}
Drawn iconAt(const FilePiece &p, const std::vector<uint8_t> &texels, float x, float y)
{
    const std::vector<Layer> &layers = iconOf(p.kind == FilePiece::Clock);
    const auto top = std::find_if(layers.rbegin(), layers.rend(), [&](const Layer &layer) { return layer.holds(x, y); });
    if (top == layers.rend())
    {
        return std::nullopt;
    }
    if (top->kind == Layer::Face && std::hypot((x - 7.99f) / 5.34f, (y - 9.01f) / 6.2f) < 1.0f)
    {
        return Rgb{200, 200, 200};
    }
    if (top->kind != Layer::Light)
    {
        return top->colour;
    }
    // From one row's shade to the next, along the rows where the column is the
    // light's: a line's or a band's.
    const uint32_t first = top->column == 6u ? 3u : top->column == 1u ? 5u : 6u, last = top->column == 6u ? 13u : 15u;
    const float row = std::clamp(y - 0.5f, float(first), float(last));
    const uint32_t above = std::min(uint32_t(row), last - 1u);
    const auto shade = [&](uint32_t ty) {
        const uint8_t *t = &texels[(size_t(ty) * p.width + top->column) * 4u];
        return Rgb{float(t[0]), float(t[1]), float(t[2])};
    };
    return mixed(shade(above), shade(above + 1u), row - float(above));
}

// The rough line between the words of Frog Log's box: the game's own, softened.
constexpr uint64_t kRough = 0x0266693AE6C0AE77ull, kRoughEnds[] = {0x69596E8FC29BE62Eull, 0xF2636659701AB3D6ull};
// The ends of the lines in the shop's box.
constexpr uint64_t kShopLineEnds[] = {0x9BEF9A99AB305C9Aull, 0xD572594B11814742ull};

// Small signs: a shape with a dark line about it, in the game's own shades or,
// where those are blotched, in two colours of ours from one point to another.
struct Shades
{
    Point from, to;
    Rgb first, last;
    float relief = 0.0f; // light on the upper left edges, dark on the others
};
constexpr uint64_t kRecorderPalette = 0x8B80D74348A7BF6Eull;
struct Sign
{
    uint64_t texels, palette;
    uint32_t width, height;
    size_t points;
    std::array<Point, 12> shape;
    float from = 0.0f; // the column it starts at, with no line before
    std::optional<Shades> shades{};
    float lineFrom = 0.0f; // the column the line about it starts at
    float ridge = 0.0f;    // the row whose shades the whole takes, column by column: the others' are blotched
    float relief = 0.0f;   // with it, as Shades', below 0 the light from the upper right
};
constexpr Sign kSigns[] = {
    // Triangles: Strategy's, Battle Recorder's, Revelation's.
    {0x34CE5CD685D3311Aull, kGreenPalette, 14u, 18u, 5u,
     {{{2.3f, 2.3f}, {11.7f, 8.6f}, {2.3f, 15.0f}, {3.0f, 12.5f}, {3.0f, 5.0f}}}, 0.0f, std::nullopt, 0.0f, 8.6f, 0.4f},
    {0xEBCEDDBF80614EB5ull, kRecorderPalette, 14u, 18u, 5u,
     {{{2.3f, 2.3f}, {11.7f, 8.6f}, {2.3f, 15.0f}, {3.0f, 12.5f}, {3.0f, 5.0f}}},
     0.0f, Shades{{2.5f, 6.0f}, {9.5f, 11.5f}, {112, 128, 136}, {56, 68, 76}}},
    {0x8EDF86492B947CD4ull, kTagPalette, 18u, 18u, 5u,
     {{{2.3f, 2.1f}, {16.2f, 8.5f}, {2.3f, 14.9f}, {3.5f, 12.0f}, {3.5f, 5.0f}}}, 0.0f, std::nullopt, 0.0f, 8.5f, 0.4f},
    // The materials' number's.
    {0xEDEE812ECF73B64Full, kPanelPalette, 18u, 18u, 5u,
     {{{2.3f, 2.1f}, {16.2f, 8.5f}, {2.3f, 14.9f}, {3.5f, 12.0f}, {3.5f, 5.0f}}}, 0.0f, std::nullopt, 0.0f, 8.5f, 0.4f},
    {0x896E7C56B30AE6C4ull, kPanelPalette, 18u, 18u, 5u,
     {{{15.7f, 2.1f}, {1.8f, 8.5f}, {15.7f, 14.9f}, {14.5f, 12.0f}, {14.5f, 5.0f}}}, 0.0f, std::nullopt, 0.0f, 8.5f, -0.4f},
    // The shop's, from an item to who can equip it.
    {0x909DD1AB3DF8E9F9ull, kShopPalette, 18u, 18u, 5u,
     {{{2.3f, 2.1f}, {16.2f, 8.5f}, {2.3f, 14.9f}, {3.5f, 12.0f}, {3.5f, 5.0f}}}, 0.0f, std::nullopt, 0.0f, 8.5f, 0.4f},
    // The tail of Frog Log's box: its first two columns lie on the box's
    // side, whose own dark line goes on in the tail's from the third.
    {0xB6AA33518D55DB17ull, kBrownPalette, 18u, 14u, 7u,
     {{{1.0f, 1.8f}, {2.0f, 1.4f}, {3.0f, 2.3f}, {15.5f, 6.9f}, {3.0f, 11.7f}, {2.0f, 12.6f}, {1.0f, 12.2f}}}, 1.0f,
     std::nullopt, 2.0f},
    // Battle Recorder's ranks: up, down, the same.
    {0x23E41613533FFCDEull, kRecorderPalette, 22u, 22u, 7u,
     {{{11.1f, 2.3f}, {19.2f, 14.4f}, {15.0f, 13.9f}, {15.0f, 19.5f}, {7.0f, 19.5f}, {7.0f, 13.9f}, {3.0f, 14.4f}}},
     0.0f, Shades{{0.0f, 3.0f}, {0.0f, 18.0f}, {182, 32, 44}, {201, 105, 114}, 0.35f}},
    {0xCBE9245B6947270Full, kRecorderPalette, 22u, 22u, 7u,
     {{{7.0f, 2.3f}, {15.0f, 2.3f}, {15.0f, 7.7f}, {19.2f, 7.2f}, {11.1f, 19.3f}, {3.0f, 7.2f}, {7.0f, 7.7f}}},
     0.0f, Shades{{0.0f, 3.0f}, {0.0f, 18.0f}, {78, 92, 170}, {52, 58, 106}, 0.35f}},
    {0xE11458476FE5F12Full, kRecorderPalette, 22u, 22u, 7u,
     {{{2.1f, 7.1f}, {8.2f, 7.1f}, {7.8f, 2.6f}, {19.7f, 11.2f}, {7.8f, 19.8f}, {8.2f, 15.8f}, {2.1f, 15.8f}}},
     0.0f, Shades{{3.0f, 0.0f}, {18.0f, 0.0f}, {157, 192, 168}, {88, 146, 106}, 0.35f}},
    // Frog Log's arrow and its plus.
    {0x50C22063A6CDE4DCull, kBrownPalette, 34u, 28u, 7u,
     {{{2.0f, 12.0f}, {19.0f, 12.0f}, {18.3f, 6.1f}, {31.7f, 13.9f}, {18.3f, 21.8f}, {19.0f, 16.0f}, {2.0f, 16.0f}}}},
    {0xB12341FD61BE1EBAull, kBrownPalette, 28u, 28u, 12u,
     {{{12.0f, 2.0f}, {16.0f, 2.0f}, {16.0f, 12.0f}, {26.0f, 12.0f}, {26.0f, 16.0f}, {16.0f, 16.0f},
       {16.0f, 26.0f}, {12.0f, 26.0f}, {12.0f, 16.0f}, {2.0f, 16.0f}, {2.0f, 12.0f}, {12.0f, 12.0f}}}},
};

// The arrows by the name over a member's commands in battle, to the right and to the left,
// known by their outlines (battlePieces).
constexpr Sign kMemberArrows[] = {
    {0u, 0u, 10u, 18u, 5u, {{{0.9f, 1.9f}, {8.6f, 8.5f}, {0.9f, 15.1f}, {2.0f, 12.0f}, {2.0f, 5.0f}}},
     0.0f, std::nullopt, 0.0f, 8.5f, 0.4f},
    {0u, 0u, 10u, 18u, 5u, {{{9.1f, 1.9f}, {1.4f, 8.5f}, {9.1f, 15.1f}, {8.0f, 12.0f}, {8.0f, 5.0f}}},
     0.0f, std::nullopt, 0.0f, 8.5f, -0.4f},
};

Drawn signAt(const Sign &s, const std::vector<uint8_t> &texels, float x, float y)
{
    if (x < s.from)
    {
        return std::nullopt;
    }
    const auto out = [&](float px, float py) { return outOf(s.shape.data(), s.points, px, py); };
    const float off = out(x, y);
    if (off > 0.0f)
    {
        const float alpha = std::clamp((1.3f - off) / 0.6f, 0.0f, 1.0f);
        return alpha > 0.0f && x >= s.lineFrom ? Drawn{Ink{kFrameDark, alpha}} : std::nullopt;
    }
    const auto relieved = [&](const Rgb &face, float relief) {
        if (relief == 0.0f || off <= -1.3f)
        {
            return face;
        }
        const float lit = std::clamp((out(x - std::copysign(0.6f, relief), y - 0.6f) - off) * 5.0f, -1.0f, 1.0f);
        const float edge = (1.0f + off / 1.3f) * std::fabs(relief * lit);
        return mixed(face, lit > 0.0f ? Rgb{255, 255, 255} : Rgb{0, 0, 0}, edge);
    };
    if (s.shades)
    {
        const Shades &c = *s.shades;
        const float dx = c.to.x - c.from.x, dy = c.to.y - c.from.y;
        const Rgb face = mixed(c.first, c.last, ((x - c.from.x) * dx + (y - c.from.y) * dy) / (dx * dx + dy * dy));
        return relieved(face, c.relief);
    }
    if (s.ridge > 0.0f)
    {
        // Between the columns near it, those well inside the shape on that row.
        std::array<float, 4> sum{};
        const uint32_t row = uint32_t(s.ridge);
        for (uint32_t tx = 0; tx < s.width; ++tx)
        {
            const float middle = float(tx) + 0.5f, apart = (x - middle) / 1.1f;
            if (out(middle, float(row) + 0.5f) <= -0.35f)
            {
                const uint8_t *t = &texels[(size_t(row) * s.width + tx) * 4u];
                const float w = std::exp(-0.5f * apart * apart) + 1e-9f;
                sum = {sum[0] + w * float(t[0]), sum[1] + w * float(t[1]), sum[2] + w * float(t[2]), sum[3] + w};
            }
        }
        return relieved({sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3]}, s.relief);
    }
    return blended(texels, s.width, s.height, x, y, [&](uint32_t tx, uint32_t ty) {
        const uint8_t *t = &texels[(size_t(ty) * s.width + tx) * 4u];
        const auto [least, most] = std::minmax({t[0], t[1], t[2]});
        const bool ofLine = most < 72u && most - least < 10; // the game's line, or half of it
        return t[3] >= 0x70u && !ofLine && out(float(tx) + 0.5f, float(ty) + 0.5f) <= -0.35f;
    });
}

// The round signs of the menus' buttons: a ball in a ring, and a figure on it with a line
// around, dark, or white in a gold ring where the cursor is. The shapes are
// drawn; each one's colours are the game's own there.
enum class Zone : uint8_t
{
    Ball,
    Ring,
    Ink,
    Edge,  // the line around the ink, in its holes too
    Thin,  // ink of its own colour
    Cut,   // cut out of the ink, or of what is faint
    Faint, // a figure behind
    FaintEdge,
    Hole, // out of the ink drawn so far, the ball in it
};
// By zone: far apart, and their mixtures too (Guided).
constexpr Rgb kZones[] = {{0, 0, 0},   {200, 200, 200}, {0, 200, 0}, {200, 0, 0},
                          {200, 0, 200}, {200, 200, 0},   {0, 0, 200}, {0, 200, 200}};
struct Stroke
{
    Zone zone;
    std::vector<Point> shape;
    Point least{}, most{}; // the box it lies in (figureOf)

    // How far out of it a point is; well away, at least how far.
    float out(float x, float y) const
    {
        constexpr float kNear = 1.5f;
        const float away = std::max({least.x - x, x - most.x, least.y - y, y - most.y});
        return away > kNear ? away : outOf(shape.data(), shape.size(), x, y);
    }
};
struct RoundSign
{
    uint64_t texels;
    uint32_t width, height;
    size_t figure;
    uint64_t palette = kFactoryPalette;
    float middle = 16.0f; // the ball's row
    float across = 16.0f; // and column
};
constexpr RoundSign kRoundSigns[] = {
    {0x704573000C859239ull, 32u, 32u, 0u},
    {0x0694DE508C66C91Full, 32u, 32u, 0u},
    {0x43A467CAA0F7FA61ull, 32u, 32u, 1u},
    {0x092A9A45D6B057D5ull, 32u, 32u, 1u},
    {0x0B58CEEFAD439FE0ull, 32u, 32u, 2u},
    {0x547D85AEC904A127ull, 32u, 32u, 2u},
    {0x4246865BE5D9BFC9ull, 32u, 32u, 3u},
    {0x72A1B856A0B334F4ull, 32u, 32u, 3u},
    {0x9EE1F6E4FD830F02ull, 32u, 32u, 4u},
    {0x8EF8BF5E9E3CEF1Full, 32u, 32u, 4u},
    {0xA125F99582BA918Bull, 32u, 32u, 5u},
    {0xE97323B356173C36ull, 32u, 32u, 5u},
    {0xF9339D60748EB48Full, 32u, 32u, 6u},
    {0xF48CDC6E67B7B509ull, 32u, 32u, 6u},
    {0x4566C7DB4C72919Full, 32u, 32u, 7u},
    {0xFD68C2B32BB8417Dull, 32u, 32u, 7u},
    {0x10A14507149695B8ull, 31u, 31u, 8u, kPalette, 15.0f},
    {0xB397756140E18435ull, 31u, 31u, 8u, kPalette, 15.0f},
    {0x59D35053BA3A850Full, 31u, 31u, 9u, kPalette, 15.0f},
    {0x20DF16D9527C8368ull, 31u, 31u, 9u, kPalette, 15.0f},
    {0xB06E266840F1CF0Dull, 31u, 31u, 10u, kPalette, 15.0f},
    {0xAD223E476AD350BEull, 31u, 31u, 10u, kPalette, 15.0f},
    {0x4BD8BAD9554F5DDEull, 31u, 31u, 11u, kPalette, 15.0f},
    {0x5B27D5B3AC0E063Dull, 31u, 31u, 11u, kPalette, 15.0f},
    {0x8C55D5094B406697ull, 31u, 31u, 12u, kPalette, 15.0f},
    {0x6B0F4BAAD2A8CC43ull, 31u, 31u, 12u, kPalette, 15.0f},
    {0xC445077340FBF775ull, 31u, 31u, 13u, kPalette, 15.0f},
    {0xF88D0A5FC32053F0ull, 31u, 31u, 13u, kPalette, 15.0f},
    {0x89D755F205EE323Full, 31u, 31u, 14u, kPalette, 15.0f},
    {0xF71C126B9A784C6Aull, 31u, 31u, 14u, kPalette, 15.0f},
    {0x74C87D425DF9F06Full, 31u, 31u, 15u, kPalette, 15.0f},
    {0x879D8EA170117611ull, 31u, 31u, 15u, kPalette, 15.0f},
    {0xAB6A950086522498ull, 31u, 31u, 16u, kSilverPalette, 16.0f},
    {0xF68D5BDF7F60B910ull, 31u, 31u, 16u, kSilverPalette, 16.0f},
    {0x2F4C7980959F7DA7ull, 31u, 31u, 17u, kShopPalette, 15.0f, 15.0f},
    {0x9EBACB27C26EEAACull, 31u, 31u, 17u, kShopPalette, 15.0f, 15.0f},
    {0x77D608808C615436ull, 31u, 31u, 18u, kShopPalette, 15.0f, 15.0f},
    {0x7C559DFF4DBFA444ull, 31u, 31u, 18u, kShopPalette, 15.0f, 15.0f},
    {0xE464521F76AE36A0ull, 31u, 31u, 19u, kSilverPalette, 16.0f},
    {0x58665CCAC91F2034ull, 31u, 31u, 19u, kSilverPalette, 16.0f},
    {0x5155EA70CCD8112Cull, 31u, 31u, 20u, kSilverPalette, 16.0f},
    {0xEF8EB9ABE3C3E6AAull, 31u, 31u, 20u, kSilverPalette, 16.0f},
    {0x283911AA756225E9ull, 31u, 31u, 21u, kSilverPalette, 16.0f},
    {0xD3AE7D31A2D1E364ull, 31u, 31u, 21u, kSilverPalette, 16.0f},
};

// With each stroke's box.
std::vector<std::vector<Stroke>> finished(std::vector<std::vector<Stroke>> figures)
{
    for (std::vector<Stroke> &figure : figures)
    {
        for (Stroke &stroke : figure)
        {
            stroke.least = stroke.most = stroke.shape.front();
            for (const Point &p : stroke.shape)
            {
                stroke.least = {std::min(stroke.least.x, p.x), std::min(stroke.least.y, p.y)};
                stroke.most = {std::max(stroke.most.x, p.x), std::max(stroke.most.y, p.y)};
            }
        }
    }
    return figures;
}

const std::vector<Stroke> &figureOf(const RoundSign &sign)
{
    static const std::vector<std::vector<Stroke>> kFigures = finished({
        // Traced from drawings Gemini made of the game's. The Factory's:
        // Place.
        {{Zone::Ink, {{14.91f, 26.81f}, {9.05f, 24.11f}, {9.05f, 19.25f}, {15.05f, 21.95f}, {15.05f, 26.54f},
         {15.03f, 26.88f}}}, {Zone::Ink, {{16.0f, 21.97f}, {22.03f, 19.25f}, {22.03f, 24.08f}, {16.59f, 26.59f},
         {16.11f, 26.8f}, {16.06f, 26.79f}, {16.03f, 26.7f}, {16.0f, 25.74f}}}, {Zone::Ink, {{12.71f, 19.89f},
         {10.0f, 18.66f}, {9.76f, 18.53f}, {9.73f, 18.49f}, {15.54f, 15.95f}, {20.3f, 18.0f}, {21.35f, 18.5f},
         {21.21f, 18.6f}, {15.51f, 21.15f}}}, {Zone::Ink, {{15.39f, 15.28f}, {9.36f, 9.8f}, {8.56f, 9.03f}, {8.8f,
         9.0f}, {9.54f, 8.98f}, {12.98f, 8.97f}, {12.98f, 4.97f}, {18.09f, 4.97f}, {18.09f, 8.97f}, {22.55f, 8.97f},
         {19.75f, 11.58f}, {15.91f, 15.02f}, {15.5f, 15.37f}}}},
        // Move.
        {{Zone::Ink, {{11.48f, 23.92f}, {19.53f, 23.92f}, {16.44f, 27.05f}, {15.52f, 27.92f}, {14.26f, 26.7f}}},
         {Zone::Ink, {{16.0f, 14.96f}, {18.04f, 14.01f}, {22.01f, 12.23f}, {22.03f, 19.11f}, {16.0f, 21.88f}}},
         {Zone::Ink, {{13.35f, 21.12f}, {9.02f, 19.09f}, {9.02f, 14.38f}, {9.06f, 12.26f}, {10.2f, 12.73f}, {15.08f,
         14.95f}, {15.07f, 20.72f}, {15.03f, 21.75f}, {14.99f, 21.82f}, {14.89f, 21.8f}}}, {Zone::Ink, {{2.99f,
         15.43f}, {5.75f, 12.69f}, {6.99f, 11.51f}, {6.98f, 19.43f}}}, {Zone::Ink, {{24.06f, 14.89f}, {24.11f,
         11.52f}, {28.08f, 15.45f}, {25.35f, 18.17f}, {24.11f, 19.37f}, {24.07f, 17.83f}}}, {Zone::Ink, {{13.65f,
         13.31f}, {9.96f, 11.62f}, {9.8f, 11.53f}, {9.74f, 11.46f}, {12.32f, 10.31f}, {15.54f, 8.96f}, {19.95f,
         10.83f}, {20.86f, 11.23f}, {21.31f, 11.48f}, {21.19f, 11.56f}, {19.83f, 12.19f}, {15.57f, 14.11f}, {14.87f,
         13.85f}}}, {Zone::Ink, {{11.65f, 6.85f}, {14.02f, 4.46f}, {15.54f, 3.0f}, {17.57f, 4.97f}, {19.48f, 6.94f},
         {11.72f, 6.94f}, {11.57f, 6.94f}}}},
        // Run.
        {{Zone::Ink, {{13.92f, 28.1f}, {13.67f, 27.96f}, {13.39f, 27.7f}, {13.22f, 27.47f}, {13.02f, 27.09f},
         {12.99f, 22.66f}, {13.04f, 21.5f}, {13.14f, 21.14f}, {13.71f, 20.58f}, {13.76f, 20.49f}, {13.78f, 20.33f},
         {13.77f, 20.03f}, {13.7f, 19.83f}, {13.2f, 19.39f}, {13.17f, 19.27f}, {13.17f, 18.92f}, {13.23f, 18.61f},
         {13.33f, 18.49f}, {13.41f, 18.45f}, {13.79f, 18.37f}, {14.95f, 18.29f}, {14.99f, 14.41f}, {14.98f, 9.36f},
         {13.92f, 7.64f}, {14.61f, 3.93f}, {14.75f, 3.88f}, {15.19f, 3.86f}, {17.19f, 3.87f}, {17.34f, 3.91f},
         {17.38f, 3.99f}, {18.03f, 7.57f}, {17.71f, 8.2f}, {16.98f, 9.4f}, {16.98f, 18.32f}, {17.94f, 18.34f},
         {18.46f, 18.41f}, {18.66f, 18.52f}, {18.73f, 18.59f}, {18.81f, 18.77f}, {18.83f, 19.1f}, {18.79f, 19.34f},
         {18.67f, 19.51f}, {18.31f, 19.8f}, {18.2f, 20.0f}, {18.17f, 20.22f}, {18.22f, 20.45f}, {18.35f, 20.66f},
         {18.82f, 21.08f}, {18.93f, 21.32f}, {18.96f, 21.5f}, {19.0f, 22.05f}, {19.02f, 23.49f}, {19.01f, 25.91f},
         {18.96f, 26.87f}, {18.9f, 27.24f}, {18.72f, 27.58f}, {18.36f, 27.97f}, {18.14f, 28.09f}, {18.0f, 28.12f},
         {17.31f, 28.19f}, {15.18f, 28.21f}, {14.31f, 28.19f}}}, {Zone::Faint, {{6.23f, 23.64f}, {7.83f, 21.31f},
         {7.52f, 20.62f}, {8.1f, 20.46f}, {8.7f, 20.19f}, {9.28f, 19.85f}, {9.94f, 19.37f}, {10.04f, 19.46f},
         {10.47f, 20.09f}, {10.97f, 20.68f}, {11.51f, 21.2f}, {12.06f, 21.65f}, {12.06f, 23.86f}, {12.03f, 24.84f},
         {11.37f, 24.52f}, {10.8f, 24.18f}, {8.37f, 25.82f}, {7.69f, 25.15f}}}, {Zone::Faint, {{21.21f, 24.18f},
         {19.94f, 24.85f}, {19.94f, 21.59f}, {20.48f, 21.18f}, {21.03f, 20.61f}, {21.57f, 19.97f}, {22.0f, 19.33f},
         {22.17f, 19.42f}, {22.74f, 19.88f}, {23.03f, 20.06f}, {23.54f, 20.31f}, {24.44f, 20.64f}, {24.44f, 20.74f},
         {24.22f, 21.18f}, {24.19f, 21.3f}, {25.8f, 23.69f}, {24.31f, 25.17f}, {23.6f, 25.82f}}}, {Zone::Ink,
         {{5.58f, 19.59f}, {5.0f, 19.34f}, {4.47f, 18.97f}, {3.91f, 18.42f}, {3.67f, 18.12f}, {3.64f, 18.04f},
         {4.0f, 18.01f}, {6.42f, 18.01f}, {6.84f, 17.95f}, {6.99f, 17.77f}, {7.29f, 17.27f}, {7.94f, 16.05f},
         {7.62f, 15.39f}, {6.91f, 14.1f}, {4.44f, 14.07f}, {3.63f, 14.01f}, {3.76f, 13.79f}, {4.15f, 13.34f},
         {4.41f, 13.09f}, {4.83f, 12.78f}, {5.3f, 12.54f}, {5.8f, 12.39f}, {6.31f, 12.31f}, {6.83f, 12.31f}, {7.35f,
         12.38f}, {7.86f, 12.52f}, {8.35f, 12.73f}, {8.8f, 13.0f}, {9.21f, 13.34f}, {9.56f, 13.75f}, {9.85f,
         14.21f}, {10.06f, 14.62f}, {14.03f, 14.62f}, {14.03f, 17.39f}, {10.1f, 17.39f}, {9.77f, 17.99f}, {9.26f,
         18.61f}, {8.62f, 19.14f}, {8.16f, 19.41f}, {7.69f, 19.6f}, {7.06f, 19.71f}, {6.26f, 19.71f}, {5.84f,
         19.66f}}}, {Zone::Ink, {{24.12f, 19.54f}, {23.48f, 19.21f}, {22.86f, 18.73f}, {22.35f, 18.17f}, {21.9f,
         17.39f}, {17.91f, 17.39f}, {17.91f, 14.62f}, {21.91f, 14.62f}, {22.13f, 14.17f}, {22.36f, 13.83f}, {22.77f,
         13.39f}, {23.12f, 13.07f}, {23.5f, 12.81f}, {23.9f, 12.6f}, {24.32f, 12.44f}, {24.74f, 12.34f}, {25.17f,
         12.29f}, {25.61f, 12.29f}, {26.04f, 12.34f}, {26.46f, 12.45f}, {26.87f, 12.62f}, {27.26f, 12.83f}, {27.63f,
         13.1f}, {28.13f, 13.61f}, {28.34f, 13.91f}, {28.36f, 14.01f}, {27.67f, 14.06f}, {25.12f, 14.07f}, {24.0f,
         16.06f}, {25.14f, 18.01f}, {27.89f, 18.02f}, {28.35f, 18.04f}, {28.36f, 18.08f}, {27.97f, 18.57f}, {27.55f,
         18.98f}, {27.07f, 19.29f}, {26.55f, 19.52f}, {26.01f, 19.67f}, {25.44f, 19.74f}, {24.88f, 19.72f}, {24.61f,
         19.68f}}}, {Zone::Faint, {{3.85f, 15.05f}, {6.38f, 15.05f}, {6.84f, 15.91f}, {6.87f, 16.03f}, {6.84f,
         16.16f}, {6.36f, 16.99f}, {3.88f, 17.03f}}}, {Zone::Faint, {{25.54f, 16.83f}, {25.09f, 16.04f}, {25.66f,
         15.05f}, {28.19f, 15.05f}, {28.15f, 16.99f}, {25.67f, 17.03f}}}, {Zone::Faint, {{9.5f, 12.37f}, {9.09f,
         12.08f}, {8.76f, 11.9f}, {8.19f, 11.66f}, {7.5f, 11.43f}, {7.54f, 11.24f}, {7.81f, 10.73f}, {6.26f, 8.43f},
         {6.29f, 8.38f}, {6.89f, 7.71f}, {8.4f, 6.19f}, {10.75f, 7.84f}, {12.14f, 7.18f}, {12.81f, 6.91f}, {13.11f,
         6.83f}, {12.93f, 7.81f}, {13.95f, 9.54f}, {12.83f, 10.03f}, {12.21f, 10.4f}, {11.64f, 10.82f}, {10.88f,
         11.55f}, {10.45f, 12.1f}, {9.99f, 12.77f}}}, {Zone::Faint, {{21.48f, 12.01f}, {20.84f, 11.28f}, {20.08f,
         10.62f}, {19.27f, 10.09f}, {18.11f, 9.56f}, {18.12f, 9.46f}, {18.23f, 9.23f}, {19.06f, 7.79f}, {18.96f,
         7.15f}, {18.95f, 6.89f}, {19.1f, 6.9f}, {19.86f, 7.2f}, {21.23f, 7.85f}, {23.61f, 6.2f}, {25.8f, 8.39f},
         {24.19f, 10.74f}, {24.56f, 11.41f}, {23.91f, 11.59f}, {23.18f, 11.91f}, {22.5f, 12.34f}, {22.0f,
         12.76f}}}},
        // Set Material.
        {{Zone::Ink, {{12.66f, 27.76f}, {11.49f, 27.49f}, {10.99f, 27.32f}, {10.55f, 27.11f}, {10.17f, 26.88f},
         {9.84f, 26.63f}, {9.57f, 26.34f}, {9.36f, 26.03f}, {9.2f, 25.69f}, {9.1f, 25.32f}, {9.06f, 24.92f}, {9.06f,
         24.58f}, {9.19f, 23.91f}, {9.45f, 23.25f}, {9.87f, 22.59f}, {10.42f, 21.95f}, {10.75f, 21.63f}, {11.51f,
         21.01f}, {12.21f, 20.53f}, {12.78f, 20.21f}, {13.29f, 20.02f}, {13.99f, 19.92f}, {14.21f, 19.92f}, {14.27f,
         19.96f}, {14.27f, 20.19f}, {14.21f, 20.52f}, {14.01f, 21.05f}, {13.74f, 21.57f}, {13.22f, 22.23f}, {13.13f,
         22.4f}, {13.12f, 22.5f}, {13.16f, 22.59f}, {13.23f, 22.68f}, {13.37f, 22.77f}, {13.53f, 22.78f}, {13.7f,
         22.72f}, {13.88f, 22.6f}, {14.06f, 22.42f}, {14.41f, 21.94f}, {14.72f, 21.32f}, {14.84f, 20.98f}, {14.93f,
         20.63f}, {15.03f, 19.91f}, {15.94f, 20.05f}, {16.24f, 20.16f}, {16.48f, 20.33f}, {16.81f, 20.68f}, {17.12f,
         21.08f}, {17.39f, 21.51f}, {17.73f, 22.16f}, {17.63f, 21.46f}, {17.33f, 20.36f}, {17.48f, 20.39f}, {17.81f,
         20.56f}, {18.55f, 21.04f}, {19.26f, 21.63f}, {19.85f, 22.25f}, {20.31f, 22.87f}, {20.64f, 23.5f}, {20.84f,
         24.12f}, {20.92f, 24.72f}, {20.87f, 25.29f}, {20.69f, 25.83f}, {20.38f, 26.32f}, {19.94f, 26.76f}, {19.38f,
         27.13f}, {18.69f, 27.43f}, {18.37f, 27.52f}, {17.59f, 27.69f}, {16.67f, 27.81f}, {15.67f, 27.89f}, {14.67f,
         27.92f}, {13.74f, 27.89f}}}, {Zone::Ink, {{16.8f, 19.53f}, {16.18f, 19.37f}, {15.53f, 19.28f}, {14.78f,
         19.25f}, {13.21f, 19.25f}, {13.04f, 19.2f}, {12.95f, 19.12f}, {12.93f, 18.85f}, {13.02f, 18.64f}, {13.19f,
         18.52f}, {13.46f, 18.43f}, {13.96f, 18.35f}, {14.83f, 18.32f}, {15.29f, 18.35f}, {16.2f, 18.47f}, {17.0f,
         18.67f}, {17.33f, 18.79f}, {17.59f, 18.93f}, {17.78f, 19.07f}, {17.87f, 19.22f}, {17.88f, 19.39f}, {17.84f,
         19.55f}, {17.75f, 19.67f}, {17.62f, 19.74f}, {17.34f, 19.7f}}}, {Zone::Ink, {{17.46f, 18.11f}, {16.9f,
         17.94f}, {16.8f, 17.84f}, {16.9f, 17.53f}, {17.11f, 17.06f}, {17.44f, 16.5f}, {16.82f, 16.99f}, {16.09f,
         17.75f}, {14.9f, 17.61f}, {14.74f, 17.46f}, {14.22f, 16.83f}, {14.03f, 16.69f}, {14.27f, 17.29f}, {14.34f,
         17.61f}, {13.09f, 17.78f}, {12.52f, 17.01f}, {12.07f, 16.25f}, {11.93f, 15.85f}, {11.92f, 15.68f}, {11.98f,
         15.41f}, {12.05f, 15.31f}, {12.23f, 15.2f}, {12.46f, 15.16f}, {12.64f, 15.17f}, {12.98f, 15.26f}, {14.1f,
         15.7f}, {14.64f, 15.77f}, {15.2f, 15.66f}, {16.58f, 15.11f}, {17.17f, 14.97f}, {17.73f, 14.95f}, {18.0f,
         14.98f}, {18.27f, 15.05f}, {18.79f, 15.26f}, {19.32f, 15.6f}, {19.79f, 16.0f}, {19.96f, 16.23f}, {20.0f,
         16.33f}, {20.02f, 16.43f}, {19.96f, 16.62f}, {19.8f, 16.79f}, {18.54f, 17.63f}, {17.78f, 18.25f}}},
         {Zone::Ink, {{15.13f, 14.05f}, {8.57f, 8.04f}, {12.91f, 7.99f}, {12.95f, 7.84f}, {12.98f, 7.36f}, {12.98f,
         4.96f}, {18.09f, 4.96f}, {18.09f, 7.96f}, {19.21f, 8.02f}, {21.98f, 7.99f}, {22.46f, 8.03f}, {20.86f,
         9.56f}, {15.54f, 14.43f}}}},
        // Remove.
        {{Zone::Ink, {{12.98f, 21.95f}, {9.59f, 21.95f}, {8.56f, 21.9f}, {12.02f, 18.69f}, {15.51f, 15.56f},
         {16.85f, 16.74f}, {22.53f, 21.92f}, {18.06f, 21.98f}, {18.03f, 25.95f}, {12.98f, 25.95f}}}, {Zone::Ink,
         {{13.59f, 14.17f}, {9.02f, 12.05f}, {9.0f, 8.71f}, {9.04f, 7.25f}, {14.0f, 9.47f}, {15.03f, 9.98f},
         {15.06f, 10.89f}, {15.06f, 12.67f}, {14.98f, 14.8f}}}, {Zone::Ink, {{15.96f, 14.72f}, {15.96f, 11.02f},
         {15.98f, 10.31f}, {16.04f, 9.97f}, {16.24f, 9.85f}, {17.68f, 9.18f}, {22.01f, 7.25f}, {22.0f, 12.06f},
         {17.1f, 14.31f}, {16.19f, 14.7f}, {16.0f, 14.75f}}}, {Zone::Ink, {{15.31f, 9.06f}, {10.65f, 6.95f}, {9.73f,
         6.49f}, {9.74f, 6.45f}, {9.91f, 6.36f}, {11.32f, 5.74f}, {15.52f, 3.95f}, {20.05f, 5.88f}, {21.31f, 6.47f},
         {21.07f, 6.62f}, {20.3f, 6.99f}, {15.56f, 9.12f}, {15.46f, 9.12f}}}},
        // Blueprints.
        {{Zone::Faint, {{8.0f, 25.02f}, {23.05f, 24.98f}, {23.08f, 6.98f}, {25.05f, 6.98f}, {25.05f, 26.0f}, {8.0f,
         26.0f}}}, {Zone::Ink, {{6.95f, 6.0f}, {22.09f, 6.0f}, {22.09f, 24.03f}, {6.95f, 24.03f}}}, {Zone::Hole,
         {{9.97f, 20.03f}, {8.0f, 20.03f}, {8.0f, 22.0f}, {9.97f, 22.0f}}}, {Zone::Hole, {{20.06f, 21.02f}, {12.0f,
         21.02f}, {12.0f, 22.0f}, {20.06f, 22.0f}}}, {Zone::Hole, {{20.06f, 18.06f}, {12.0f, 18.06f}, {12.0f,
         18.98f}, {20.06f, 18.98f}}}, {Zone::Hole, {{9.97f, 16.03f}, {8.0f, 16.03f}, {8.0f, 18.0f}, {9.97f,
         18.0f}}}, {Zone::Hole, {{20.06f, 15.97f}, {20.06f, 15.05f}, {12.0f, 15.05f}, {12.0f, 15.97f}, {14.9f,
         15.99f}}}, {Zone::Hole, {{9.97f, 12.03f}, {8.0f, 12.03f}, {8.0f, 14.0f}, {9.97f, 14.0f}}}, {Zone::Hole,
         {{20.06f, 12.03f}, {12.0f, 12.03f}, {12.0f, 13.02f}, {20.06f, 13.02f}}}, {Zone::Hole, {{9.97f, 8.03f},
         {8.0f, 8.03f}, {8.0f, 10.0f}, {9.97f, 10.0f}}}, {Zone::Hole, {{20.06f, 8.03f}, {12.0f, 8.03f}, {12.0f,
         10.0f}, {20.06f, 10.0f}}}},
        // User's Manual.
        {{Zone::Faint, {{7.01f, 14.99f}, {9.04f, 13.69f}, {9.18f, 14.5f}, {9.27f, 14.79f}, {9.5f, 15.32f}, {9.8f,
         15.79f}, {9.98f, 15.99f}, {10.38f, 16.36f}, {10.92f, 16.68f}, {11.64f, 16.92f}, {12.6f, 17.0f}, {13.42f,
         16.95f}, {13.76f, 16.85f}, {14.23f, 16.57f}, {14.61f, 16.18f}, {14.88f, 15.69f}, {14.95f, 15.44f}, {14.98f,
         15.17f}, {14.95f, 14.51f}, {14.77f, 14.03f}, {14.54f, 13.68f}, {17.17f, 12.0f}, {17.53f, 12.01f}, {17.8f,
         12.08f}, {17.92f, 12.23f}, {17.99f, 12.44f}, {18.01f, 12.69f}, {17.99f, 12.96f}, {17.94f, 13.21f}, {17.84f,
         13.4f}, {14.17f, 16.85f}, {13.63f, 17.5f}, {13.36f, 17.99f}, {13.1f, 18.76f}, {13.03f, 19.25f}, {13.0f,
         24.0f}, {6.99f, 24.0f}}}, {Zone::Ink, {{14.0f, 21.02f}, {18.01f, 21.0f}, {18.01f, 24.0f}, {14.0f, 24.0f}}},
         {Zone::Faint, {{19.02f, 20.84f}, {19.04f, 19.12f}, {19.1f, 18.77f}, {19.2f, 18.58f}, {19.36f, 18.4f},
         {21.59f, 16.28f}, {21.95f, 15.87f}, {22.23f, 15.48f}, {22.62f, 14.7f}, {22.85f, 13.99f}, {22.97f, 13.21f},
         {23.01f, 12.28f}, {24.99f, 11.02f}, {25.01f, 24.0f}, {19.01f, 24.0f}}}, {Zone::Ink, {{14.01f, 19.46f},
         {14.08f, 18.94f}, {14.18f, 18.63f}, {14.38f, 18.19f}, {14.66f, 17.78f}, {15.36f, 17.08f}, {18.17f, 14.47f},
         {18.69f, 13.91f}, {18.89f, 13.47f}, {18.98f, 13.05f}, {18.99f, 12.44f}, {18.88f, 11.92f}, {18.69f, 11.58f},
         {18.45f, 11.32f}, {18.14f, 11.14f}, {17.76f, 11.04f}, {14.18f, 11.03f}, {13.78f, 11.18f}, {13.58f, 11.31f},
         {13.32f, 11.56f}, {13.19f, 11.77f}, {13.09f, 12.0f}, {13.02f, 12.47f}, {13.01f, 13.4f}, {13.04f, 13.79f},
         {13.09f, 13.89f}, {13.18f, 13.98f}, {13.4f, 14.05f}, {13.62f, 14.18f}, {13.8f, 14.36f}, {13.89f, 14.5f},
         {13.95f, 14.65f}, {14.0f, 14.96f}, {13.97f, 15.27f}, {13.91f, 15.42f}, {13.75f, 15.68f}, {13.63f, 15.79f},
         {13.5f, 15.88f}, {13.31f, 15.94f}, {12.58f, 16.01f}, {11.76f, 15.93f}, {11.27f, 15.75f}, {10.97f, 15.57f},
         {10.71f, 15.32f}, {10.48f, 15.04f}, {10.3f, 14.71f}, {10.11f, 14.09f}, {10.03f, 13.57f}, {9.99f, 13.0f},
         {10.0f, 12.4f}, {10.04f, 11.83f}, {10.13f, 11.3f}, {10.23f, 10.91f}, {10.54f, 10.19f}, {10.97f, 9.55f},
         {11.51f, 9.01f}, {11.81f, 8.78f}, {12.5f, 8.4f}, {12.87f, 8.26f}, {13.61f, 8.07f}, {13.98f, 8.03f},
         {14.93f, 8.01f}, {17.23f, 8.0f}, {18.13f, 8.04f}, {19.01f, 8.22f}, {19.4f, 8.36f}, {19.88f, 8.59f},
         {20.45f, 8.98f}, {20.74f, 9.23f}, {21.23f, 9.82f}, {21.6f, 10.49f}, {21.85f, 11.25f}, {21.98f, 12.09f},
         {22.0f, 12.54f}, {21.97f, 13.29f}, {21.9f, 13.69f}, {21.8f, 14.06f}, {21.47f, 14.81f}, {21.17f, 15.26f},
         {20.87f, 15.6f}, {18.83f, 17.54f}, {18.38f, 18.03f}, {18.2f, 18.37f}, {18.08f, 18.76f}, {18.02f, 19.24f},
         {18.01f, 20.0f}, {13.98f, 20.0f}}}, {Zone::Faint, {{22.89f, 11.33f}, {22.8f, 10.9f}, {22.5f, 10.08f},
         {22.31f, 9.7f}, {21.83f, 8.98f}, {21.25f, 8.36f}, {20.92f, 8.1f}, {20.58f, 7.86f}, {20.0f, 7.55f}, {20.01f,
         4.99f}, {22.99f, 4.99f}, {22.99f, 11.99f}}}, {Zone::Cut, {{12.0f, 18.01f}, {10.01f, 18.0f}, {10.01f,
         20.0f}, {12.0f, 20.0f}}}, {Zone::Cut, {{22.0f, 18.81f}, {21.97f, 18.0f}, {20.0f, 18.01f}, {20.0f, 20.0f},
         {22.0f, 19.99f}}}},
        // Go Back.
        {{Zone::Ink, {{10.02f, 23.84f}, {6.96f, 20.92f}, {12.95f, 15.3f}, {12.99f, 18.99f}, {19.48f, 18.95f},
         {20.04f, 18.67f}, {20.42f, 18.36f}, {20.74f, 17.97f}, {21.02f, 17.42f}, {21.02f, 12.61f}, {20.75f, 12.08f},
         {20.43f, 11.64f}, {20.13f, 11.37f}, {19.92f, 11.23f}, {19.64f, 11.11f}, {19.38f, 11.06f}, {18.44f, 11.01f},
         {15.29f, 10.98f}, {11.89f, 7.02f}, {17.71f, 6.99f}, {19.78f, 7.05f}, {20.41f, 7.17f}, {21.03f, 7.37f},
         {21.61f, 7.62f}, {22.17f, 7.94f}, {22.68f, 8.31f}, {23.16f, 8.73f}, {23.6f, 9.2f}, {23.98f, 9.71f},
         {24.31f, 10.25f}, {24.59f, 10.84f}, {24.81f, 11.45f}, {24.96f, 12.09f}, {24.99f, 12.35f}, {25.04f, 13.78f},
         {25.05f, 15.68f}, {25.0f, 17.32f}, {24.95f, 17.93f}, {24.8f, 18.51f}, {24.6f, 19.07f}, {24.35f, 19.61f},
         {24.05f, 20.12f}, {23.71f, 20.6f}, {23.33f, 21.04f}, {22.91f, 21.45f}, {22.45f, 21.82f}, {21.96f, 22.15f},
         {21.44f, 22.43f}, {20.88f, 22.66f}, {19.72f, 23.01f}, {12.99f, 23.05f}, {12.95f, 26.6f}}}, {Zone::Thin,
         {{9.99f, 9.65f}, {7.76f, 7.02f}, {8.73f, 6.98f}, {11.74f, 10.48f}, {12.12f, 10.96f}, {11.15f, 10.98f}}},
         {Zone::Thin, {{9.79f, 7.02f}, {10.8f, 6.98f}, {14.23f, 10.98f}, {13.19f, 10.98f}}}},
        // The main menu's, and Load's.
        // Items.
        {{Zone::Ink, {{8.68f, 23.94f}, {8.02f, 23.75f}, {7.55f, 23.51f}, {7.27f, 23.32f}, {7.02f, 23.1f}, {6.73f,
         22.79f}, {6.49f, 22.45f}, {6.29f, 22.09f}, {6.15f, 21.71f}, {6.05f, 21.32f}, {6.0f, 20.92f}, {6.0f,
         20.52f}, {6.04f, 20.12f}, {6.14f, 19.72f}, {6.29f, 19.34f}, {6.48f, 18.98f}, {6.77f, 18.59f}, {15.13f,
         10.21f}, {16.16f, 10.21f}, {16.94f, 10.26f}, {17.42f, 10.32f}, {18.13f, 10.48f}, {18.91f, 10.74f}, {19.63f,
         11.04f}, {20.34f, 11.41f}, {21.02f, 11.85f}, {21.69f, 12.35f}, {22.33f, 12.91f}, {22.94f, 13.53f}, {23.51f,
         14.2f}, {24.04f, 14.9f}, {24.53f, 15.65f}, {24.96f, 16.43f}, {25.34f, 17.23f}, {25.66f, 18.06f}, {25.84f,
         18.66f}, {25.91f, 19.03f}, {25.95f, 19.75f}, {25.89f, 20.3f}, {25.81f, 20.71f}, {25.52f, 21.49f}, {25.09f,
         22.19f}, {24.54f, 22.8f}, {23.89f, 23.31f}, {23.14f, 23.68f}, {22.38f, 23.91f}, {21.62f, 23.96f}, {10.83f,
         23.98f}, {8.92f, 23.97f}}}, {Zone::Ink, {{21.26f, 10.92f}, {20.4f, 10.38f}, {19.89f, 10.11f}, {19.08f,
         9.77f}, {18.51f, 9.58f}, {17.94f, 9.43f}, {17.16f, 9.29f}, {15.33f, 9.18f}, {15.17f, 9.08f}, {15.06f,
         8.94f}, {15.01f, 8.68f}, {15.05f, 8.51f}, {15.15f, 8.36f}, {15.33f, 8.23f}, {16.5f, 8.25f}, {16.99f,
         8.28f}, {17.95f, 8.42f}, {18.41f, 8.52f}, {18.87f, 8.65f}, {19.77f, 8.97f}, {20.2f, 9.16f}, {21.06f,
         9.62f}, {21.67f, 10.01f}, {21.93f, 10.23f}, {21.99f, 10.35f}, {22.01f, 10.53f}, {21.96f, 10.7f}, {21.86f,
         10.84f}, {21.71f, 10.94f}, {21.54f, 10.99f}, {21.36f, 10.97f}}}, {Zone::Ink, {{21.29f, 8.7f}, {20.83f,
         8.44f}, {19.87f, 7.99f}, {19.36f, 7.8f}, {18.31f, 7.5f}, {17.22f, 7.31f}, {16.66f, 7.25f}, {16.1f, 7.22f},
         {15.1f, 7.23f}, {14.06f, 4.92f}, {14.03f, 4.61f}, {14.12f, 4.31f}, {14.3f, 4.14f}, {14.57f, 4.01f},
         {15.17f, 4.0f}, {15.59f, 4.03f}, {15.72f, 4.09f}, {15.9f, 4.25f}, {16.45f, 4.96f}, {16.69f, 5.2f}, {16.81f,
         5.27f}, {16.84f, 4.74f}, {16.91f, 4.49f}, {17.02f, 4.33f}, {17.19f, 4.18f}, {17.3f, 4.09f}, {17.44f,
         4.04f}, {18.38f, 4.0f}, {20.79f, 4.01f}, {21.24f, 4.08f}, {21.8f, 4.31f}, {22.13f, 4.54f}, {22.55f, 4.97f},
         {22.75f, 5.31f}, {22.9f, 5.67f}, {22.96f, 5.97f}, {22.99f, 6.59f}, {22.96f, 8.22f}, {22.84f, 8.53f},
         {22.63f, 8.8f}, {22.38f, 9.0f}, {22.14f, 9.11f}, {22.01f, 9.13f}, {21.89f, 9.09f}}}},
        // Allies.
        {{Zone::Ink, {{11.96f, 19.02f}, {10.98f, 19.02f}, {10.95f, 26.01f}, {10.11f, 26.0f}, {9.84f, 25.96f},
         {9.34f, 25.84f}, {8.91f, 25.64f}, {8.56f, 25.36f}, {8.28f, 25.01f}, {8.09f, 24.58f}, {8.06f, 24.36f},
         {7.99f, 21.71f}, {8.0f, 18.3f}, {8.06f, 16.89f}, {8.19f, 16.42f}, {8.42f, 15.96f}, {8.73f, 15.52f}, {9.12f,
         15.1f}, {9.59f, 14.71f}, {10.12f, 14.35f}, {10.72f, 14.01f}, {11.37f, 13.71f}, {12.08f, 13.45f}, {12.84f,
         13.23f}, {13.63f, 13.06f}, {14.82f, 12.89f}, {14.82f, 12.07f}, {14.24f, 11.75f}, {14.0f, 11.57f}, {13.53f,
         11.14f}, {13.32f, 10.89f}, {12.92f, 10.32f}, {12.58f, 9.68f}, {12.43f, 9.33f}, {12.14f, 8.37f}, {12.03f,
         7.61f}, {12.01f, 7.09f}, {12.03f, 6.57f}, {12.14f, 5.88f}, {12.44f, 5.11f}, {12.58f, 4.84f}, {12.92f,
         4.36f}, {13.32f, 3.94f}, {13.54f, 3.75f}, {14.02f, 3.44f}, {14.56f, 3.21f}, {15.07f, 3.06f}, {15.57f,
         2.98f}, {16.07f, 2.96f}, {16.56f, 3.0f}, {17.03f, 3.09f}, {17.49f, 3.24f}, {17.92f, 3.44f}, {18.32f, 3.7f},
         {18.69f, 4.0f}, {19.03f, 4.34f}, {19.32f, 4.74f}, {19.56f, 5.18f}, {19.78f, 5.74f}, {19.9f, 6.35f},
         {19.95f, 6.98f}, {19.93f, 7.63f}, {19.83f, 8.29f}, {19.66f, 8.93f}, {19.42f, 9.55f}, {19.13f, 10.14f},
         {18.78f, 10.68f}, {18.38f, 11.16f}, {17.93f, 11.57f}, {17.44f, 11.9f}, {17.09f, 12.08f}, {17.09f, 12.87f},
         {18.47f, 13.09f}, {19.15f, 13.25f}, {19.8f, 13.43f}, {20.99f, 13.88f}, {21.51f, 14.15f}, {22.0f, 14.44f},
         {22.43f, 14.75f}, {22.82f, 15.08f}, {23.16f, 15.43f}, {23.43f, 15.8f}, {23.8f, 16.5f}, {23.89f, 16.83f},
         {23.95f, 17.31f}, {23.98f, 19.19f}, {23.96f, 24.44f}, {23.68f, 24.99f}, {23.56f, 25.16f}, {23.27f, 25.47f},
         {22.92f, 25.71f}, {22.52f, 25.88f}, {22.06f, 25.97f}, {21.01f, 25.98f}, {20.99f, 19.1f}, {20.95f, 19.03f},
         {20.85f, 19.0f}, {19.99f, 18.99f}, {19.99f, 26.99f}, {11.99f, 26.99f}}}},
        // Strategy.
        {{Zone::Ink, {{19.25f, 23.81f}, {19.04f, 23.71f}, {18.69f, 23.45f}, {18.4f, 23.12f}, {18.18f, 22.73f},
         {18.04f, 22.27f}, {17.97f, 21.75f}, {17.97f, 21.14f}, {18.04f, 20.9f}, {18.23f, 20.74f}, {18.76f, 20.46f},
         {19.36f, 20.07f}, {20.18f, 19.36f}, {20.9f, 18.51f}, {21.33f, 17.85f}, {21.68f, 17.23f}, {21.82f, 17.06f},
         {22.0f, 17.0f}, {22.43f, 16.95f}, {22.78f, 16.96f}, {23.12f, 17.01f}, {23.43f, 17.1f}, {23.73f, 17.22f},
         {23.99f, 17.38f}, {24.23f, 17.57f}, {24.44f, 17.79f}, {24.61f, 18.04f}, {24.74f, 18.32f}, {24.84f, 18.62f},
         {24.9f, 19.18f}, {24.83f, 19.7f}, {24.64f, 20.26f}, {24.35f, 20.84f}, {23.96f, 21.43f}, {23.47f, 22.02f},
         {22.86f, 22.64f}, {22.2f, 23.18f}, {21.55f, 23.59f}, {20.92f, 23.85f}, {20.32f, 23.98f}, {19.74f,
         23.96f}}}, {Zone::Ink, {{13.08f, 20.05f}, {10.51f, 19.94f}, {9.19f, 19.83f}, {8.6f, 19.7f}, {8.03f,
         19.54f}, {7.49f, 19.33f}, {6.97f, 19.09f}, {6.49f, 18.81f}, {6.04f, 18.5f}, {5.64f, 18.17f}, {5.28f,
         17.81f}, {4.97f, 17.44f}, {4.73f, 17.05f}, {4.54f, 16.65f}, {4.42f, 16.24f}, {4.35f, 15.68f}, {4.38f,
         15.07f}, {4.49f, 14.43f}, {4.69f, 13.75f}, {4.97f, 13.03f}, {5.32f, 12.29f}, {5.75f, 11.53f}, {6.26f,
         10.76f}, {6.83f, 9.97f}, {7.48f, 9.18f}, {8.18f, 8.39f}, {8.95f, 7.61f}, {9.79f, 6.83f}, {10.63f, 6.12f},
         {11.46f, 5.49f}, {12.27f, 4.93f}, {13.07f, 4.46f}, {13.85f, 4.07f}, {14.59f, 3.76f}, {15.31f, 3.54f},
         {16.0f, 3.4f}, {16.64f, 3.36f}, {17.23f, 3.41f}, {17.78f, 3.56f}, {18.2f, 3.74f}, {18.59f, 3.97f}, {18.96f,
         4.25f}, {19.31f, 4.57f}, {19.63f, 4.93f}, {19.92f, 5.32f}, {20.18f, 5.75f}, {20.41f, 6.22f}, {20.61f,
         6.71f}, {20.76f, 7.22f}, {20.89f, 7.76f}, {20.97f, 8.32f}, {21.02f, 9.86f}, {20.99f, 13.92f}, {20.95f,
         15.2f}, {20.89f, 15.85f}, {20.6f, 16.63f}, {20.39f, 17.01f}, {19.87f, 17.77f}, {19.25f, 18.47f}, {18.9f,
         18.79f}, {18.16f, 19.34f}, {17.78f, 19.56f}, {17.01f, 19.89f}, {16.64f, 19.99f}, {16.19f, 20.05f}, {15.18f,
         20.08f}}}, {Zone::Hole, {{9.44f, 16.85f}, {10.23f, 16.46f}, {11.07f, 15.96f}, {11.92f, 15.36f}, {12.79f,
         14.68f}, {13.64f, 13.94f}, {14.48f, 13.15f}, {15.27f, 12.31f}, {16.0f, 11.46f}, {16.66f, 10.6f}, {17.23f,
         9.75f}, {17.7f, 8.93f}, {17.97f, 8.32f}, {18.23f, 7.4f}, {18.31f, 6.57f}, {18.26f, 6.09f}, {18.12f, 5.71f},
         {17.98f, 5.51f}, {17.82f, 5.35f}, {17.63f, 5.21f}, {17.16f, 5.04f}, {16.59f, 5.0f}, {15.94f, 5.08f},
         {15.23f, 5.3f}, {14.85f, 5.46f}, {14.05f, 5.86f}, {13.22f, 6.37f}, {12.38f, 6.97f}, {11.53f, 7.64f},
         {10.69f, 8.38f}, {9.88f, 9.16f}, {9.11f, 9.97f}, {8.4f, 10.8f}, {7.75f, 11.63f}, {7.19f, 12.45f}, {6.72f,
         13.25f}, {6.37f, 14.0f}, {6.17f, 14.59f}, {6.04f, 15.13f}, {5.99f, 15.62f}, {6.02f, 16.05f}, {6.12f,
         16.42f}, {6.29f, 16.73f}, {6.53f, 16.97f}, {6.84f, 17.15f}, {7.22f, 17.25f}, {7.65f, 17.29f}, {8.15f,
         17.24f}, {8.71f, 17.11f}}}},
        // Revelation.
        {{Zone::Ink, {{14.71f, 26.96f}, {14.46f, 26.85f}, {14.24f, 26.69f}, {14.02f, 26.44f}, {13.94f, 26.26f},
         {18.71f, 25.36f}, {18.87f, 25.36f}, {18.79f, 25.54f}, {18.6f, 25.77f}, {18.1f, 26.16f}, {18.01f, 26.37f},
         {17.82f, 26.61f}, {17.55f, 26.82f}, {17.35f, 26.92f}, {17.06f, 26.99f}, {16.47f, 27.01f}, {15.18f,
         27.0f}}}, {Zone::Ink, {{13.06f, 25.34f}, {13.0f, 25.18f}, {12.96f, 24.9f}, {12.97f, 24.54f}, {13.01f,
         24.47f}, {19.0f, 23.35f}, {19.01f, 24.31f}, {13.37f, 25.36f}, {13.13f, 25.4f}}}, {Zone::Ink, {{12.96f,
         22.04f}, {19.01f, 22.04f}, {19.01f, 22.34f}, {12.99f, 23.47f}, {12.96f, 23.19f}}}, {Zone::Ink, {{12.32f,
         20.83f}, {10.99f, 19.69f}, {10.53f, 19.21f}, {10.13f, 18.72f}, {9.81f, 18.23f}, {9.53f, 17.7f}, {9.19f,
         16.77f}, {9.05f, 16.1f}, {8.99f, 15.43f}, {9.01f, 14.77f}, {9.11f, 14.11f}, {9.29f, 13.46f}, {9.55f,
         12.84f}, {9.87f, 12.24f}, {10.27f, 11.67f}, {10.74f, 11.14f}, {11.27f, 10.65f}, {11.87f, 10.21f}, {12.61f,
         9.78f}, {13.39f, 9.44f}, {14.2f, 9.2f}, {15.03f, 9.05f}, {15.86f, 8.99f}, {16.69f, 9.03f}, {17.52f, 9.15f},
         {18.32f, 9.37f}, {19.1f, 9.67f}, {19.84f, 10.06f}, {20.53f, 10.54f}, {21.17f, 11.1f}, {21.55f, 11.52f},
         {21.89f, 11.96f}, {22.19f, 12.42f}, {22.43f, 12.9f}, {22.64f, 13.39f}, {22.79f, 13.9f}, {22.9f, 14.41f},
         {22.96f, 14.93f}, {22.97f, 15.46f}, {22.93f, 15.99f}, {22.84f, 16.51f}, {22.69f, 17.03f}, {22.46f, 17.64f},
         {22.15f, 18.22f}, {21.56f, 19.05f}, {20.79f, 19.85f}, {19.4f, 21.04f}, {17.53f, 21.02f}, {18.04f, 17.74f},
         {18.07f, 17.04f}, {17.96f, 16.44f}, {17.81f, 16.1f}, {17.6f, 15.79f}, {17.19f, 15.41f}, {16.87f, 15.23f},
         {16.54f, 15.11f}, {16.2f, 15.05f}, {15.85f, 15.04f}, {15.51f, 15.09f}, {15.18f, 15.19f}, {14.87f, 15.35f},
         {14.59f, 15.55f}, {14.35f, 15.81f}, {14.15f, 16.1f}, {14.0f, 16.45f}, {13.89f, 16.88f}, {13.88f, 17.22f},
         {13.93f, 17.75f}, {14.44f, 21.01f}, {12.54f, 21.04f}}}, {Zone::Ink, {{15.43f, 20.99f}, {14.94f, 17.87f},
         {14.9f, 17.38f}, {14.91f, 17.03f}, {15.03f, 16.66f}, {15.26f, 16.36f}, {15.57f, 16.17f}, {15.74f, 16.12f},
         {16.1f, 16.1f}, {16.45f, 16.2f}, {16.61f, 16.3f}, {16.75f, 16.42f}, {16.92f, 16.67f}, {17.0f, 16.86f},
         {17.04f, 17.1f}, {16.98f, 17.92f}, {16.49f, 21.01f}, {15.83f, 21.04f}, {15.52f, 21.02f}}}, {Zone::Ink,
         {{7.71f, 10.36f}, {4.88f, 8.7f}, {7.67f, 5.94f}, {9.81f, 9.5f}, {8.48f, 10.8f}}}, {Zone::Ink, {{22.16f,
         9.5f}, {24.29f, 5.94f}, {27.06f, 8.68f}, {23.49f, 10.8f}}}, {Zone::Ink, {{14.71f, 5.68f}, {13.99f, 2.98f},
         {18.01f, 2.96f}, {16.89f, 6.95f}, {15.05f, 6.96f}}}},
        // Recorder.
        {{Zone::Ink, {{19.1f, 25.0f}, {18.72f, 24.88f}, {18.53f, 24.78f}, {18.07f, 24.44f}, {17.76f, 24.17f},
         {16.34f, 22.8f}, {11.53f, 18.01f}, {11.12f, 18.0f}, {10.78f, 17.96f}, {9.71f, 17.72f}, {8.91f, 17.46f},
         {8.02f, 17.02f}, {7.61f, 16.76f}, {6.86f, 16.16f}, {6.22f, 15.47f}, {5.7f, 14.68f}, {5.3f, 13.82f}, {5.16f,
         13.36f}, {5.07f, 12.85f}, {5.01f, 12.07f}, {4.97f, 10.69f}, {5.0f, 9.41f}, {5.06f, 8.83f}, {5.24f, 8.13f},
         {5.51f, 7.47f}, {5.87f, 6.86f}, {6.3f, 6.29f}, {6.81f, 5.78f}, {7.38f, 5.32f}, {8.02f, 4.92f}, {8.71f,
         4.59f}, {9.46f, 4.32f}, {10.25f, 4.12f}, {11.09f, 4.0f}, {11.96f, 3.96f}, {12.78f, 3.99f}, {13.56f, 4.09f},
         {14.31f, 4.26f}, {15.02f, 4.49f}, {15.69f, 4.78f}, {16.31f, 5.13f}, {16.88f, 5.54f}, {17.4f, 6.0f},
         {17.85f, 6.51f}, {18.25f, 7.06f}, {18.57f, 7.67f}, {18.83f, 8.32f}, {18.92f, 8.68f}, {18.96f, 9.03f},
         {19.0f, 11.45f}, {24.97f, 17.45f}, {25.57f, 18.13f}, {25.87f, 18.59f}, {25.97f, 18.97f}, {26.01f, 19.93f},
         {25.95f, 20.43f}, {25.83f, 20.93f}, {25.65f, 21.42f}, {25.43f, 21.9f}, {25.15f, 22.36f}, {24.83f, 22.81f},
         {24.46f, 23.23f}, {24.05f, 23.62f}, {23.61f, 23.97f}, {23.12f, 24.29f}, {22.34f, 24.69f}, {21.79f, 24.88f},
         {21.21f, 25.03f}, {20.35f, 25.13f}, {19.81f, 25.13f}}}, {Zone::Hole, {{20.74f, 22.14f}, {20.99f, 21.87f},
         {21.11f, 21.63f}, {21.16f, 21.36f}, {21.13f, 20.98f}, {21.08f, 20.86f}, {20.94f, 20.69f}, {19.14f, 18.85f},
         {18.62f, 18.36f}, {18.33f, 18.13f}, {18.07f, 18.04f}, {17.73f, 18.05f}, {17.57f, 18.09f}, {17.29f, 18.26f},
         {17.08f, 18.5f}, {17.0f, 18.64f}, {16.93f, 18.95f}, {16.93f, 19.12f}, {16.97f, 19.29f}, {17.04f, 19.41f},
         {17.43f, 19.87f}, {18.71f, 21.19f}, {19.35f, 21.79f}, {19.81f, 22.17f}, {19.93f, 22.24f}, {20.21f, 22.28f},
         {20.52f, 22.23f}}}, {Zone::Hole, {{23.59f, 19.83f}, {23.76f, 19.69f}, {23.89f, 19.52f}, {23.99f, 19.32f},
         {24.04f, 19.11f}, {24.01f, 18.71f}, {23.76f, 18.34f}, {22.37f, 16.91f}, {21.29f, 15.91f}, {21.06f, 15.82f},
         {20.69f, 15.8f}, {20.51f, 15.84f}, {20.2f, 16.02f}, {19.97f, 16.29f}, {19.9f, 16.45f}, {19.85f, 16.82f},
         {19.88f, 17.01f}, {19.94f, 17.11f}, {20.27f, 17.52f}, {21.7f, 19.04f}, {22.58f, 19.84f}, {22.79f, 19.93f},
         {23.12f, 19.98f}, {23.35f, 19.94f}}}, {Zone::Hole, {{13.21f, 13.86f}, {13.78f, 13.72f}, {14.33f, 13.54f},
         {14.85f, 13.31f}, {15.34f, 13.03f}, {15.78f, 12.72f}, {16.19f, 12.37f}, {16.54f, 11.99f}, {16.85f, 11.58f},
         {17.11f, 11.15f}, {17.3f, 10.69f}, {17.44f, 10.2f}, {17.52f, 9.45f}, {17.44f, 8.72f}, {17.23f, 8.02f},
         {16.88f, 7.37f}, {16.42f, 6.78f}, {15.85f, 6.26f}, {15.19f, 5.81f}, {14.45f, 5.45f}, {13.65f, 5.18f},
         {12.79f, 5.02f}, {11.88f, 4.97f}, {10.95f, 5.05f}, {10.13f, 5.23f}, {9.37f, 5.5f}, {8.7f, 5.86f}, {8.1f,
         6.28f}, {7.58f, 6.78f}, {7.16f, 7.32f}, {6.84f, 7.92f}, {6.62f, 8.54f}, {6.51f, 9.2f}, {6.52f, 9.87f},
         {6.66f, 10.54f}, {6.92f, 11.22f}, {7.12f, 11.57f}, {7.36f, 11.91f}, {7.96f, 12.53f}, {8.69f, 13.06f},
         {9.52f, 13.48f}, {10.42f, 13.78f}, {11.38f, 13.94f}, {12.0f, 14.0f}}}},
        // Frog Log.
        {{Zone::Ink, {{13.5f, 26.0f}, {12.11f, 25.75f}, {10.88f, 25.39f}, {10.31f, 25.16f}, {9.76f, 24.9f}, {9.23f,
         24.59f}, {8.22f, 23.87f}, {7.22f, 22.96f}, {6.32f, 22.0f}, {5.93f, 21.51f}, {5.73f, 21.18f}, {5.72f,
         21.11f}, {5.81f, 21.04f}, {6.41f, 20.79f}, {6.91f, 20.49f}, {8.27f, 19.4f}, {9.35f, 18.65f}, {9.87f,
         18.35f}, {10.39f, 18.1f}, {10.91f, 17.89f}, {11.42f, 17.73f}, {11.94f, 17.62f}, {12.47f, 17.55f}, {13.0f,
         17.53f}, {13.55f, 17.54f}, {14.11f, 17.6f}, {15.1f, 17.8f}, {16.04f, 18.13f}, {16.7f, 18.45f}, {17.42f,
         18.86f}, {18.96f, 19.86f}, {20.27f, 20.64f}, {21.45f, 21.23f}, {22.0f, 21.45f}, {23.08f, 21.79f}, {24.16f,
         21.97f}, {24.7f, 22.02f}, {26.34f, 22.03f}, {25.26f, 23.07f}, {24.59f, 23.6f}, {23.87f, 24.08f}, {23.1f,
         24.51f}, {22.28f, 24.9f}, {21.42f, 25.23f}, {20.52f, 25.51f}, {19.57f, 25.74f}, {18.59f, 25.91f}, {17.56f,
         26.04f}, {16.5f, 26.11f}, {15.41f, 26.12f}, {14.31f, 26.09f}}}, {Zone::Ink, {{24.11f, 20.96f}, {23.26f,
         20.75f}, {22.82f, 20.6f}, {21.9f, 20.21f}, {21.42f, 19.96f}, {20.94f, 19.69f}, {19.91f, 19.04f}, {17.76f,
         17.49f}, {16.79f, 16.9f}, {16.33f, 16.67f}, {15.88f, 16.47f}, {14.99f, 16.19f}, {14.54f, 16.09f}, {13.6f,
         15.99f}, {12.62f, 15.99f}, {11.78f, 16.07f}, {11.01f, 16.26f}, {10.65f, 16.4f}, {10.29f, 16.58f}, {9.56f,
         17.03f}, {8.79f, 17.65f}, {7.59f, 18.69f}, {7.08f, 19.04f}, {6.6f, 19.34f}, {5.93f, 19.64f}, {5.53f,
         19.74f}, {5.28f, 19.77f}, {5.06f, 19.75f}, {4.85f, 19.68f}, {4.66f, 19.58f}, {4.5f, 19.44f}, {4.22f,
         19.06f}, {4.02f, 18.52f}, {3.92f, 17.86f}, {3.91f, 17.48f}, {3.95f, 16.79f}, {4.0f, 16.46f}, {4.18f,
         15.82f}, {4.31f, 15.5f}, {4.64f, 14.89f}, {4.84f, 14.58f}, {5.33f, 13.97f}, {6.17f, 13.08f}, {5.54f,
         12.32f}, {5.22f, 11.75f}, {5.01f, 11.15f}, {4.89f, 10.53f}, {4.87f, 9.92f}, {4.95f, 9.33f}, {5.11f, 8.77f},
         {5.35f, 8.25f}, {5.68f, 7.8f}, {6.09f, 7.43f}, {6.57f, 7.15f}, {7.12f, 6.98f}, {7.44f, 6.94f}, {7.74f,
         6.95f}, {8.05f, 7.0f}, {8.35f, 7.09f}, {8.64f, 7.23f}, {9.21f, 7.62f}, {9.75f, 8.18f}, {10.01f, 8.52f},
         {10.5f, 9.32f}, {12.17f, 8.94f}, {13.01f, 8.82f}, {12.98f, 8.71f}, {12.47f, 7.97f}, {12.25f, 7.53f},
         {12.09f, 7.07f}, {11.98f, 6.61f}, {11.92f, 6.14f}, {11.92f, 5.68f}, {11.98f, 5.22f}, {12.09f, 4.77f},
         {12.25f, 4.33f}, {12.47f, 3.91f}, {12.74f, 3.51f}, {13.07f, 3.14f}, {13.43f, 2.81f}, {13.8f, 2.54f},
         {14.18f, 2.32f}, {14.57f, 2.16f}, {14.96f, 2.06f}, {15.36f, 2.02f}, {15.75f, 2.04f}, {16.14f, 2.11f},
         {16.53f, 2.24f}, {16.92f, 2.43f}, {17.29f, 2.68f}, {17.66f, 2.98f}, {18.03f, 3.35f}, {18.47f, 3.91f},
         {18.75f, 4.45f}, {18.88f, 4.98f}, {18.87f, 5.35f}, {18.8f, 5.7f}, {18.68f, 5.96f}, {18.52f, 6.1f}, {18.44f,
         6.13f}, {18.27f, 6.07f}, {18.02f, 5.61f}, {17.86f, 5.41f}, {17.66f, 5.23f}, {17.43f, 5.1f}, {16.91f,
         4.92f}, {16.35f, 4.89f}, {16.08f, 4.94f}, {15.82f, 5.02f}, {15.57f, 5.15f}, {15.36f, 5.32f}, {15.21f,
         5.49f}, {15.09f, 5.69f}, {14.94f, 6.16f}, {14.9f, 6.42f}, {14.93f, 6.98f}, {15.07f, 7.56f}, {15.19f,
         7.86f}, {15.33f, 8.14f}, {15.81f, 8.89f}, {16.91f, 9.09f}, {17.99f, 9.35f}, {19.06f, 9.65f}, {20.42f,
         10.11f}, {20.68f, 9.23f}, {21.03f, 8.52f}, {21.47f, 7.92f}, {22.14f, 7.36f}, {22.69f, 7.08f}, {23.25f,
         6.95f}, {23.79f, 6.96f}, {24.31f, 7.1f}, {24.79f, 7.36f}, {25.21f, 7.73f}, {25.56f, 8.2f}, {25.84f, 8.76f},
         {26.01f, 9.39f}, {26.08f, 10.1f}, {26.02f, 10.87f}, {25.89f, 11.47f}, {25.62f, 12.27f}, {25.23f, 13.1f},
         {25.83f, 13.61f}, {26.46f, 14.3f}, {27.04f, 15.07f}, {27.5f, 15.82f}, {27.77f, 16.43f}, {27.98f, 17.22f},
         {28.04f, 17.61f}, {28.07f, 18.39f}, {27.97f, 19.12f}, {27.75f, 19.76f}, {27.59f, 20.03f}, {27.41f, 20.27f},
         {27.09f, 20.56f}, {26.9f, 20.68f}, {26.48f, 20.87f}, {25.73f, 21.03f}, {24.85f, 21.05f}}}, {Zone::Hole,
         {{25.84f, 16.74f}, {25.99f, 16.53f}, {26.05f, 16.31f}, {26.05f, 16.08f}, {25.97f, 15.84f}, {25.83f,
         15.62f}, {25.64f, 15.41f}, {25.4f, 15.22f}, {25.11f, 15.07f}, {24.79f, 14.95f}, {24.44f, 14.89f}, {24.06f,
         14.88f}, {23.7f, 14.93f}, {23.41f, 15.03f}, {23.19f, 15.18f}, {23.04f, 15.35f}, {22.96f, 15.55f}, {22.95f,
         15.77f}, {23.01f, 16.0f}, {23.13f, 16.23f}, {23.32f, 16.45f}, {23.57f, 16.66f}, {23.89f, 16.85f}, {24.36f,
         17.03f}, {24.97f, 17.06f}, {25.53f, 16.95f}}}, {Zone::Hole, {{6.42f, 16.72f}, {6.72f, 16.48f}, {6.94f,
         16.2f}, {7.06f, 15.9f}, {7.08f, 15.61f}, {6.98f, 15.35f}, {6.76f, 15.13f}, {6.61f, 15.07f}, {6.26f,
         15.04f}, {6.08f, 15.07f}, {5.71f, 15.21f}, {5.37f, 15.45f}, {5.22f, 15.6f}, {5.0f, 15.96f}, {4.94f,
         16.15f}, {4.93f, 16.49f}, {5.06f, 16.74f}, {5.3f, 16.91f}, {5.45f, 16.95f}, {5.82f, 16.95f}, {6.02f,
         16.9f}}}, {Zone::Hole, {{7.84f, 11.53f}, {8.86f, 10.76f}, {9.04f, 10.58f}, {9.09f, 10.4f}, {9.0f, 10.0f},
         {8.8f, 9.59f}, {8.66f, 9.41f}, {8.3f, 9.14f}, {7.89f, 8.97f}, {7.67f, 8.93f}, {7.22f, 8.95f}, {7.0f,
         9.01f}, {6.8f, 9.11f}, {6.53f, 9.3f}, {6.31f, 9.53f}, {6.14f, 9.77f}, {6.03f, 10.04f}, {5.96f, 10.32f},
         {5.95f, 10.6f}, {5.98f, 10.88f}, {6.07f, 11.15f}, {6.21f, 11.4f}, {6.39f, 11.63f}, {6.63f, 11.82f}, {7.1f,
         12.05f}, {7.23f, 12.03f}}}, {Zone::Hole, {{24.52f, 11.7f}, {24.73f, 11.47f}, {24.87f, 11.21f}, {24.97f,
         10.93f}, {25.01f, 10.64f}, {25.0f, 10.35f}, {24.95f, 10.06f}, {24.84f, 9.78f}, {24.68f, 9.53f}, {24.48f,
         9.31f}, {24.23f, 9.13f}, {23.93f, 8.99f}, {23.69f, 8.93f}, {23.44f, 8.91f}, {22.97f, 8.99f}, {22.76f,
         9.08f}, {22.37f, 9.35f}, {22.08f, 9.72f}, {21.98f, 9.93f}, {21.91f, 10.17f}, {21.87f, 10.76f}, {23.86f,
         12.01f}, {23.96f, 12.02f}, {24.12f, 11.97f}}}},
        // Factory.
        {{Zone::Ink, {{7.01f, 14.16f}, {12.97f, 8.13f}, {12.98f, 12.25f}, {13.02f, 14.07f}, {14.87f, 12.26f},
         {18.98f, 8.16f}, {19.04f, 14.16f}, {24.99f, 8.22f}, {25.01f, 12.75f}, {24.99f, 23.02f}, {7.01f, 23.05f}}},
         {Zone::Ink, {{20.02f, 4.01f}, {22.98f, 4.01f}, {23.01f, 9.05f}, {19.99f, 12.07f}}}, {Zone::Hole, {{11.99f,
         17.02f}, {9.99f, 17.05f}, {9.96f, 18.99f}, {11.99f, 18.99f}}}, {Zone::Hole, {{17.01f, 17.05f}, {15.01f,
         17.02f}, {15.01f, 18.99f}, {17.04f, 18.99f}}}, {Zone::Hole, {{22.02f, 17.02f}, {20.02f, 17.05f}, {19.99f,
         18.99f}, {22.02f, 18.99f}}}},
        // System.
        {{Zone::Ink, {{7.54f, 22.97f}, {7.22f, 22.88f}, {6.83f, 22.67f}, {6.57f, 22.46f}, {6.29f, 22.14f}, {6.15f,
         21.82f}, {6.07f, 21.11f}, {6.02f, 17.43f}, {6.03f, 9.09f}, {6.07f, 6.72f}, {6.1f, 6.3f}, {6.2f, 5.84f},
         {6.27f, 5.71f}, {6.69f, 5.3f}, {6.91f, 5.15f}, {7.05f, 5.1f}, {7.69f, 5.02f}, {11.63f, 5.01f}, {11.87f,
         5.2f}, {12.17f, 5.52f}, {13.29f, 6.96f}, {21.77f, 7.02f}, {23.42f, 7.07f}, {23.72f, 7.11f}, {24.09f,
         7.24f}, {24.68f, 7.8f}, {24.83f, 8.11f}, {24.89f, 8.36f}, {24.97f, 9.92f}, {24.98f, 18.08f}, {24.95f,
         20.78f}, {24.92f, 21.29f}, {24.82f, 21.91f}, {24.75f, 22.09f}, {24.66f, 22.22f}, {24.16f, 22.72f}, {24.03f,
         22.81f}, {23.84f, 22.88f}, {23.56f, 22.93f}, {21.76f, 23.02f}, {10.92f, 23.03f}, {8.01f, 23.01f}}},
         {Zone::Hole, {{23.01f, 10.01f}, {7.99f, 10.01f}, {7.99f, 21.02f}, {23.01f, 21.02f}}}, {Zone::Ink, {{9.0f,
         18.98f}, {8.98f, 16.04f}, {15.01f, 16.04f}, {15.01f, 18.99f}, {10.19f, 19.01f}, {9.12f, 19.0f}}},
         {Zone::Ink, {{16.01f, 18.98f}, {15.99f, 16.04f}, {22.02f, 16.04f}, {22.02f, 18.99f}, {17.2f, 19.01f},
         {16.13f, 19.0f}}}, {Zone::Ink, {{9.01f, 12.01f}, {14.98f, 12.01f}, {15.01f, 14.99f}, {8.97f, 14.99f}}},
         {Zone::Ink, {{16.02f, 12.01f}, {21.99f, 12.01f}, {21.99f, 14.96f}, {15.99f, 14.99f}}}, {Zone::Hole,
         {{13.96f, 17.02f}, {10.02f, 17.02f}, {10.02f, 18.01f}, {13.96f, 18.01f}}}, {Zone::Hole, {{20.98f, 13.02f},
         {17.04f, 13.02f}, {17.04f, 14.01f}, {20.98f, 14.01f}}}},
        // Load.
        {{Zone::Ink, {{7.65f, 24.78f}, {7.29f, 24.46f}, {7.13f, 24.18f}, {7.02f, 23.83f}, {6.95f, 23.14f}, {6.95f,
         22.07f}, {8.0f, 22.07f}, {7.96f, 21.05f}, {6.98f, 21.04f}, {6.94f, 20.04f}, {7.99f, 20.04f}, {7.99f,
         19.05f}, {6.94f, 19.05f}, {6.98f, 18.04f}, {7.99f, 18.0f}, {7.99f, 17.02f}, {6.95f, 17.02f}, {6.95f,
         16.04f}, {7.96f, 16.01f}, {8.0f, 14.99f}, {6.95f, 14.99f}, {6.95f, 9.41f}, {6.97f, 7.78f}, {7.06f, 6.99f},
         {7.11f, 6.84f}, {7.24f, 6.62f}, {7.4f, 6.46f}, {7.61f, 6.29f}, {8.15f, 6.01f}, {22.0f, 6.01f}, {24.05f,
         8.08f}, {24.02f, 14.96f}, {23.01f, 15.0f}, {23.01f, 16.04f}, {24.05f, 16.04f}, {24.05f, 17.02f}, {23.01f,
         17.02f}, {23.01f, 18.0f}, {24.02f, 18.04f}, {24.02f, 19.02f}, {23.01f, 19.06f}, {23.01f, 20.03f}, {24.02f,
         20.07f}, {24.06f, 21.01f}, {23.64f, 21.08f}, {23.04f, 21.05f}, {23.0f, 22.07f}, {24.07f, 22.07f}, {24.03f,
         23.22f}, {23.99f, 23.8f}, {23.93f, 24.07f}, {23.77f, 24.38f}, {23.43f, 24.74f}, {23.22f, 24.87f}, {22.78f,
         24.96f}, {21.83f, 25.0f}, {8.08f, 25.02f}}}, {Zone::Hole, {{21.82f, 21.87f}, {21.94f, 21.64f}, {22.0f,
         21.05f}, {22.02f, 15.41f}, {21.6f, 14.99f}, {9.34f, 14.99f}, {8.98f, 15.35f}, {8.99f, 20.97f}, {9.05f,
         21.72f}, {9.1f, 21.84f}, {9.22f, 21.95f}, {9.49f, 22.0f}, {10.78f, 22.02f}, {18.78f, 22.01f}, {21.28f,
         21.97f}, {21.71f, 21.93f}}}, {Zone::Hole, {{17.98f, 9.87f}, {18.08f, 9.66f}, {17.91f, 9.43f}, {17.2f,
         8.67f}, {16.06f, 7.53f}, {15.68f, 7.18f}, {15.59f, 7.12f}, {15.48f, 7.1f}, {15.35f, 7.14f}, {15.17f,
         7.27f}, {14.31f, 8.11f}, {13.12f, 9.36f}, {12.97f, 9.56f}, {12.92f, 9.72f}, {12.95f, 9.83f}, {13.09f,
         9.91f}, {13.69f, 9.99f}, {17.35f, 10.0f}, {17.77f, 9.97f}, {17.89f, 9.93f}}}},
        // The shop's.
        // Buy.
        {{Zone::Ink, {{10.81f, 25.99f}, {9.95f, 25.89f}, {9.21f, 25.74f}, {8.33f, 25.44f}, {7.87f, 25.17f}, {7.51f,
         24.86f}, {7.3f, 24.58f}, {7.1f, 24.09f}, {7.05f, 23.55f}, {7.1f, 23.16f}, {7.23f, 22.77f}, {7.47f, 22.27f},
         {8.24f, 21.1f}, {9.29f, 19.82f}, {10.52f, 18.56f}, {11.81f, 17.41f}, {13.04f, 16.52f}, {13.6f, 16.2f},
         {14.21f, 15.97f}, {14.55f, 15.89f}, {15.28f, 15.81f}, {16.04f, 15.83f}, {16.78f, 15.95f}, {17.49f, 16.16f},
         {17.81f, 16.3f}, {18.43f, 16.68f}, {19.01f, 17.12f}, {19.14f, 17.26f}, {18.99f, 17.46f}, {15.33f, 21.11f},
         {21.72f, 24.46f}, {20.69f, 24.88f}, {19.66f, 25.16f}, {18.43f, 25.43f}, {17.04f, 25.66f}, {15.54f, 25.85f},
         {13.84f, 26.0f}, {11.78f, 26.03f}}}, {Zone::Ink, {{22.82f, 23.4f}, {17.14f, 20.52f}, {23.58f, 14.22f},
         {23.7f, 17.09f}, {24.2f, 16.9f}, {24.7f, 16.64f}, {25.14f, 16.34f}, {25.51f, 15.99f}, {25.79f, 15.62f},
         {25.97f, 15.23f}, {26.02f, 14.91f}, {25.95f, 14.53f}, {25.78f, 14.04f}, {25.39f, 13.19f}, {24.71f, 12.06f},
         {24.25f, 11.46f}, {23.77f, 10.91f}, {23.26f, 10.4f}, {22.71f, 9.93f}, {22.15f, 9.51f}, {21.56f, 9.13f},
         {20.95f, 8.8f}, {20.33f, 8.52f}, {19.68f, 8.29f}, {19.03f, 8.11f}, {18.36f, 7.98f}, {17.09f, 7.86f},
         {17.09f, 5.01f}, {17.87f, 5.05f}, {18.53f, 5.16f}, {19.95f, 5.56f}, {20.64f, 5.83f}, {21.26f, 6.12f},
         {22.02f, 6.56f}, {22.74f, 7.06f}, {23.42f, 7.59f}, {24.04f, 8.18f}, {24.62f, 8.8f}, {25.14f, 9.45f},
         {25.61f, 10.14f}, {26.02f, 10.87f}, {26.37f, 11.61f}, {26.66f, 12.39f}, {26.89f, 13.18f}, {27.04f, 13.99f},
         {27.13f, 15.24f}, {27.07f, 16.44f}, {26.97f, 16.98f}, {26.7f, 17.97f}, {26.31f, 18.85f}, {25.81f, 19.61f},
         {25.51f, 19.95f}, {24.85f, 20.54f}, {24.47f, 20.8f}, {23.81f, 21.15f}, {23.88f, 23.91f}}}, {Zone::Ink,
         {{18.24f, 15.73f}, {18.08f, 15.53f}, {17.71f, 15.3f}, {17.3f, 15.14f}, {16.84f, 15.02f}, {16.36f, 14.95f},
         {15.6f, 14.92f}, {14.38f, 15.07f}, {14.13f, 15.03f}, {13.96f, 14.89f}, {13.88f, 14.66f}, {13.91f, 14.39f},
         {14.09f, 14.13f}, {14.26f, 14.04f}, {13.46f, 13.04f}, {14.11f, 12.48f}, {14.53f, 12.03f}, {15.01f, 11.41f},
         {15.25f, 10.96f}, {17.34f, 11.03f}, {18.63f, 11.21f}, {18.97f, 11.3f}, {19.49f, 11.53f}, {19.69f, 11.67f},
         {19.96f, 12.0f}, {20.04f, 12.2f}, {20.08f, 12.57f}, {20.06f, 12.76f}, {19.91f, 13.16f}, {19.64f, 13.57f},
         {19.26f, 13.97f}, {18.3f, 14.68f}, {18.67f, 15.11f}, {18.76f, 15.39f}, {18.67f, 15.64f}, {18.52f, 15.76f},
         {18.29f, 15.83f}}}, {Zone::Ink, {{9.44f, 12.9f}, {8.72f, 12.62f}, {8.05f, 12.22f}, {7.45f, 11.7f}, {7.18f,
         11.41f}, {6.72f, 10.75f}, {6.36f, 10.01f}, {6.25f, 9.66f}, {6.08f, 8.95f}, {6.02f, 8.21f}, {6.09f, 7.11f},
         {6.26f, 6.39f}, {6.38f, 6.05f}, {6.83f, 5.16f}, {7.19f, 4.66f}, {7.61f, 4.23f}, {8.06f, 3.86f}, {8.56f,
         3.56f}, {9.08f, 3.33f}, {9.63f, 3.17f}, {10.19f, 3.08f}, {10.77f, 3.07f}, {11.35f, 3.14f}, {11.93f, 3.29f},
         {12.49f, 3.53f}, {13.0f, 3.83f}, {13.46f, 4.19f}, {13.87f, 4.61f}, {14.22f, 5.08f}, {14.52f, 5.6f},
         {14.76f, 6.15f}, {14.93f, 6.73f}, {15.05f, 7.33f}, {15.09f, 7.95f}, {15.07f, 8.57f}, {14.97f, 9.19f},
         {14.8f, 9.81f}, {14.58f, 10.35f}, {14.31f, 10.84f}, {14.0f, 11.3f}, {13.64f, 11.7f}, {13.25f, 12.06f},
         {12.82f, 12.37f}, {12.37f, 12.62f}, {11.89f, 12.82f}, {11.39f, 12.96f}, {10.88f, 13.03f}, {10.35f, 13.04f},
         {9.82f, 12.98f}}}, {Zone::Hole, {{17.93f, 14.15f}, {17.7f, 13.86f}, {17.36f, 13.64f}, {16.97f, 13.49f},
         {16.35f, 13.35f}, {15.76f, 13.34f}, {15.42f, 13.41f}, {15.14f, 13.55f}, {14.94f, 13.8f}, {15.61f, 13.77f},
         {16.27f, 13.81f}, {17.14f, 13.95f}, {17.91f, 14.21f}}}, {Zone::Hole, {{12.1f, 11.62f}, {12.43f, 11.34f},
         {12.73f, 11.02f}, {12.98f, 10.67f}, {13.39f, 9.87f}, {13.64f, 8.97f}, {13.71f, 8.49f}, {13.7f, 7.51f},
         {13.62f, 7.01f}, {13.46f, 6.42f}, {13.24f, 5.87f}, {12.94f, 5.37f}, {12.59f, 4.93f}, {12.18f, 4.55f},
         {11.71f, 4.24f}, {11.44f, 4.17f}, {11.31f, 4.2f}, {11.2f, 4.3f}, {11.15f, 4.43f}, {11.18f, 4.61f}, {11.32f,
         4.77f}, {11.94f, 5.19f}, {12.39f, 5.7f}, {12.63f, 6.1f}, {12.83f, 6.55f}, {12.97f, 7.02f}, {13.05f, 7.46f},
         {13.08f, 7.9f}, {13.04f, 8.74f}, {12.96f, 9.15f}, {12.69f, 9.9f}, {12.28f, 10.55f}, {12.03f, 10.84f},
         {11.75f, 11.09f}, {11.27f, 11.41f}, {11.15f, 11.57f}, {11.15f, 11.68f}, {11.21f, 11.83f}, {11.28f, 11.91f},
         {11.42f, 11.95f}, {11.67f, 11.89f}}}, {Zone::Hole, {{11.22f, 9.85f}, {9.07f, 9.81f}, {11.14f, 6.88f},
         {11.14f, 6.16f}, {8.31f, 6.16f}, {8.31f, 6.91f}, {9.77f, 6.92f}, {10.06f, 6.95f}, {8.09f, 9.8f}, {8.09f,
         10.6f}, {11.22f, 10.6f}}}},
        // Sell.
        {{Zone::Ink, {{9.93f, 25.99f}, {8.82f, 25.86f}, {7.97f, 25.67f}, {7.28f, 25.39f}, {6.69f, 25.02f}, {6.4f,
         24.69f}, {6.28f, 24.5f}, {6.14f, 24.09f}, {6.09f, 23.64f}, {6.11f, 23.39f}, {6.22f, 22.9f}, {6.61f,
         22.07f}, {7.01f, 21.45f}, {7.51f, 20.79f}, {8.08f, 20.11f}, {9.37f, 18.75f}, {10.74f, 17.52f}, {11.41f,
         16.99f}, {12.05f, 16.55f}, {12.64f, 16.21f}, {13.15f, 15.99f}, {13.7f, 15.86f}, {14.31f, 15.81f}, {14.95f,
         15.82f}, {15.59f, 15.9f}, {16.2f, 16.05f}, {16.77f, 16.26f}, {17.19f, 16.49f}, {17.63f, 16.78f}, {18.07f,
         17.13f}, {18.95f, 17.98f}, {19.79f, 18.99f}, {20.18f, 19.53f}, {20.88f, 20.67f}, {21.17f, 21.24f}, {21.61f,
         22.35f}, {21.72f, 22.82f}, {21.77f, 23.23f}, {21.74f, 23.59f}, {21.57f, 24.02f}, {21.24f, 24.33f}, {20.9f,
         24.52f}, {19.94f, 24.9f}, {19.33f, 25.08f}, {17.89f, 25.4f}, {15.28f, 25.79f}, {12.91f, 26.0f}, {10.89f,
         26.04f}}}, {Zone::Ink, {{5.54f, 20.12f}, {4.91f, 19.41f}, {4.32f, 18.59f}, {3.81f, 17.71f}, {3.53f,
         17.12f}, {3.2f, 16.19f}, {2.97f, 15.23f}, {2.85f, 14.25f}, {2.83f, 13.28f}, {2.92f, 12.32f}, {3.13f,
         11.41f}, {3.39f, 10.68f}, {3.73f, 10.02f}, {4.15f, 9.42f}, {4.64f, 8.89f}, {5.2f, 8.43f}, {6.14f, 7.91f},
         {6.06f, 5.13f}, {12.81f, 8.53f}, {6.35f, 14.85f}, {6.24f, 11.97f}, {5.65f, 12.19f}, {4.94f, 12.6f}, {4.51f,
         12.98f}, {4.15f, 13.46f}, {3.95f, 13.91f}, {3.96f, 14.32f}, {4.19f, 14.98f}, {4.6f, 15.76f}, {5.14f,
         16.57f}, {5.72f, 17.27f}, {6.48f, 18.02f}, {7.31f, 18.71f}, {5.91f, 20.45f}}}, {Zone::Ink, {{17.13f,
         15.54f}, {16.95f, 15.4f}, {16.46f, 15.17f}, {15.47f, 14.96f}, {14.34f, 14.94f}, {13.41f, 15.08f}, {13.24f,
         15.06f}, {13.11f, 15.0f}, {13.01f, 14.89f}, {12.95f, 14.75f}, {12.94f, 14.46f}, {13.07f, 14.2f}, {13.3f,
         14.03f}, {12.55f, 13.15f}, {12.2f, 12.59f}, {12.09f, 12.33f}, {12.03f, 11.88f}, {12.07f, 11.68f}, {12.16f,
         11.51f}, {12.3f, 11.36f}, {12.49f, 11.24f}, {12.84f, 11.11f}, {13.16f, 11.04f}, {13.77f, 10.99f}, {15.28f,
         10.99f}, {16.43f, 11.03f}, {17.31f, 11.13f}, {17.99f, 11.3f}, {18.37f, 11.46f}, {18.65f, 11.63f}, {18.87f,
         11.82f}, {19.02f, 12.04f}, {19.1f, 12.29f}, {19.12f, 12.55f}, {19.08f, 12.82f}, {18.97f, 13.1f}, {18.58f,
         13.68f}, {18.3f, 13.97f}, {17.96f, 14.25f}, {17.32f, 14.69f}, {17.64f, 15.0f}, {17.75f, 15.2f}, {17.77f,
         15.5f}, {17.68f, 15.66f}, {17.51f, 15.78f}, {17.34f, 15.82f}}}, {Zone::Ink, {{19.83f, 13.88f}, {20.06f,
         13.41f}, {20.2f, 12.96f}, {20.5f, 12.91f}, {20.84f, 12.73f}, {21.33f, 12.34f}, {21.68f, 11.95f}, {21.98f,
         11.51f}, {22.22f, 11.04f}, {22.41f, 10.53f}, {22.54f, 10.0f}, {22.61f, 9.45f}, {22.63f, 8.9f}, {22.58f,
         8.35f}, {22.48f, 7.81f}, {22.32f, 7.28f}, {22.09f, 6.78f}, {21.8f, 6.32f}, {21.56f, 6.02f}, {21.14f,
         5.61f}, {20.72f, 5.31f}, {20.38f, 5.16f}, {20.27f, 5.17f}, {20.14f, 5.26f}, {20.05f, 5.39f}, {20.04f,
         5.53f}, {20.14f, 5.69f}, {20.75f, 6.11f}, {21.12f, 6.48f}, {21.42f, 6.91f}, {21.66f, 7.39f}, {21.84f,
         7.91f}, {21.94f, 8.46f}, {21.98f, 9.02f}, {21.95f, 9.59f}, {21.85f, 10.15f}, {21.68f, 10.69f}, {21.43f,
         11.19f}, {20.99f, 11.77f}, {20.48f, 12.2f}, {20.23f, 12.34f}, {20.02f, 11.64f}, {20.11f, 11.56f}, {20.12f,
         10.83f}, {19.3f, 10.81f}, {18.82f, 10.56f}, {18.3f, 10.35f}, {20.03f, 7.86f}, {20.03f, 7.14f}, {17.21f,
         7.14f}, {17.21f, 7.92f}, {18.96f, 7.93f}, {17.41f, 10.13f}, {15.05f, 10.0f}, {14.99f, 9.93f}, {14.93f,
         9.56f}, {14.92f, 8.86f}, {14.98f, 8.17f}, {15.12f, 7.52f}, {15.34f, 6.91f}, {15.62f, 6.34f}, {15.96f,
         5.83f}, {16.36f, 5.37f}, {16.81f, 4.97f}, {17.31f, 4.63f}, {17.85f, 4.37f}, {18.43f, 4.19f}, {19.04f,
         4.08f}, {19.67f, 4.07f}, {20.27f, 4.14f}, {20.84f, 4.29f}, {21.38f, 4.51f}, {21.88f, 4.8f}, {22.34f,
         5.16f}, {22.75f, 5.57f}, {23.1f, 6.04f}, {23.41f, 6.56f}, {23.65f, 7.13f}, {23.83f, 7.73f}, {23.95f,
         8.37f}, {23.99f, 9.04f}, {23.95f, 9.68f}, {23.85f, 10.29f}, {23.68f, 10.88f}, {23.45f, 11.43f}, {23.17f,
         11.94f}, {22.83f, 12.41f}, {22.44f, 12.83f}, {22.0f, 13.2f}, {21.53f, 13.51f}, {21.02f, 13.75f}, {20.47f,
         13.93f}, {19.72f, 14.05f}}}, {Zone::Hole, {{16.9f, 14.01f}, {16.68f, 13.8f}, {16.21f, 13.56f}, {15.77f,
         13.42f}, {15.27f, 13.34f}, {14.83f, 13.34f}, {14.47f, 13.41f}, {14.19f, 13.55f}, {13.99f, 13.76f}, {14.06f,
         13.8f}, {14.98f, 13.78f}, {15.67f, 13.85f}, {16.36f, 13.99f}, {16.95f, 14.22f}, {16.97f, 14.16f}}}},
        // The save point's.
        // Teleport.
        {{Zone::Ink, {{18.42f, 23.92f}, {17.73f, 23.82f}, {16.41f, 23.53f}, {15.8f, 23.34f}, {14.66f, 22.87f},
         {13.69f, 22.29f}, {13.27f, 21.97f}, {12.91f, 21.62f}, {12.43f, 21.02f}, {12.17f, 20.53f}, {12.08f, 20.28f},
         {11.98f, 19.76f}, {11.97f, 19.24f}, {12.0f, 18.98f}, {12.15f, 18.47f}, {12.26f, 18.22f}, {12.7f, 17.55f},
         {13.31f, 16.94f}, {14.07f, 16.4f}, {14.95f, 15.95f}, {15.94f, 15.57f}, {17.01f, 15.28f}, {18.15f, 15.08f},
         {19.33f, 14.98f}, {20.54f, 14.97f}, {21.75f, 15.07f}, {22.94f, 15.28f}, {24.1f, 15.6f}, {24.84f, 15.87f},
         {25.5f, 16.19f}, {26.1f, 16.54f}, {26.62f, 16.92f}, {27.06f, 17.33f}, {27.42f, 17.76f}, {27.7f, 18.21f},
         {27.89f, 18.68f}, {27.99f, 19.16f}, {28.0f, 19.65f}, {27.92f, 20.15f}, {27.74f, 20.64f}, {27.44f, 21.16f},
         {27.03f, 21.65f}, {26.53f, 22.1f}, {25.94f, 22.51f}, {25.27f, 22.88f}, {24.53f, 23.2f}, {23.73f, 23.48f},
         {22.88f, 23.7f}, {21.99f, 23.86f}, {21.06f, 23.97f}, {20.11f, 24.01f}, {19.14f, 23.98f}}}, {Zone::Ink,
         {{5.26f, 22.91f}, {5.1f, 22.78f}, {4.94f, 22.5f}, {5.01f, 17.14f}, {5.07f, 16.5f}, {5.3f, 14.96f}, {5.63f,
         13.51f}, {5.83f, 12.81f}, {6.05f, 12.13f}, {6.58f, 10.81f}, {6.89f, 10.17f}, {7.58f, 8.92f}, {8.35f,
         7.75f}, {8.76f, 7.22f}, {9.61f, 6.26f}, {10.5f, 5.44f}, {11.39f, 4.79f}, {11.84f, 4.53f}, {12.7f, 4.17f},
         {13.12f, 4.06f}, {15.08f, 4.0f}, {17.89f, 4.08f}, {18.36f, 4.2f}, {18.95f, 4.48f}, {19.76f, 5.07f},
         {20.47f, 5.85f}, {21.34f, 7.23f}, {23.18f, 7.05f}, {23.37f, 7.07f}, {23.54f, 7.19f}, {23.6f, 7.29f},
         {23.6f, 7.45f}, {23.43f, 7.91f}, {21.06f, 12.97f}, {20.72f, 13.62f}, {20.61f, 13.71f}, {20.4f, 13.76f},
         {20.29f, 13.72f}, {20.15f, 13.61f}, {18.26f, 11.75f}, {15.86f, 9.34f}, {15.16f, 8.61f}, {15.05f, 8.45f},
         {15.12f, 8.21f}, {15.26f, 8.07f}, {16.81f, 7.8f}, {16.46f, 7.26f}, {15.84f, 6.58f}, {16.21f, 6.31f},
         {16.7f, 6.03f}, {17.23f, 5.85f}, {17.49f, 5.8f}, {18.01f, 5.83f}, {18.27f, 5.89f}, {18.54f, 5.99f},
         {19.12f, 6.31f}, {19.9f, 6.9f}, {19.42f, 6.2f}, {18.85f, 5.63f}, {18.46f, 5.38f}, {17.97f, 5.13f}, {17.14f,
         5.14f}, {16.67f, 5.22f}, {16.21f, 5.41f}, {15.32f, 5.98f}, {14.71f, 6.46f}, {14.13f, 7.02f}, {13.57f,
         7.64f}, {13.04f, 8.32f}, {12.53f, 9.05f}, {12.06f, 9.82f}, {11.63f, 10.63f}, {11.25f, 11.48f}, {10.91f,
         12.35f}, {10.62f, 13.24f}, {10.23f, 14.89f}, {10.04f, 16.23f}, {9.98f, 17.57f}, {9.93f, 21.89f}, {9.91f,
         22.41f}, {9.82f, 22.75f}, {9.65f, 22.89f}, {9.53f, 22.92f}, {8.5f, 22.99f}, {6.06f, 22.99f}, {5.43f,
         22.95f}}}, {Zone::Hole, {{21.76f, 21.91f}, {21.94f, 21.69f}, {21.97f, 21.43f}, {21.85f, 21.18f}, {21.69f,
         21.05f}, {21.56f, 21.02f}, {20.55f, 20.99f}, {18.46f, 21.01f}, {18.3f, 21.04f}, {18.16f, 21.15f}, {18.05f,
         21.3f}, {18.0f, 21.46f}, {18.01f, 21.63f}, {18.08f, 21.78f}, {18.22f, 21.91f}, {18.4f, 21.98f}, {20.75f,
         22.01f}, {21.56f, 21.98f}}}, {Zone::Hole, {{16.88f, 20.79f}, {16.96f, 20.59f}, {16.95f, 20.31f}, {16.84f,
         20.14f}, {16.64f, 20.04f}, {16.13f, 20.01f}, {15.37f, 20.03f}, {15.13f, 20.16f}, {15.0f, 20.38f}, {14.99f,
         20.55f}, {15.03f, 20.71f}, {15.12f, 20.85f}, {15.28f, 20.96f}, {16.73f, 20.97f}}}, {Zone::Hole, {{24.83f,
         20.85f}, {24.96f, 20.68f}, {24.99f, 20.49f}, {24.94f, 20.29f}, {24.73f, 20.03f}, {23.39f, 20.02f}, {23.16f,
         20.14f}, {23.02f, 20.36f}, {23.0f, 20.55f}, {23.06f, 20.74f}, {23.15f, 20.87f}, {23.3f, 20.95f}, {23.68f,
         20.98f}, {24.5f, 20.98f}, {24.68f, 20.95f}}}, {Zone::Hole, {{13.78f, 19.91f}, {13.91f, 19.76f}, {13.96f,
         19.54f}, {13.95f, 18.38f}, {13.84f, 18.18f}, {13.73f, 18.08f}, {13.59f, 18.02f}, {13.38f, 18.02f}, {13.18f,
         18.12f}, {12.99f, 18.33f}, {13.02f, 19.72f}, {13.11f, 19.86f}, {13.34f, 19.98f}, {13.6f, 19.99f}}},
         {Zone::Hole, {{26.79f, 19.91f}, {26.9f, 19.82f}, {26.96f, 19.65f}, {26.98f, 18.33f}, {26.69f, 18.05f},
         {26.56f, 18.01f}, {26.41f, 18.02f}, {26.15f, 18.15f}, {26.03f, 18.38f}, {25.99f, 19.69f}, {26.2f, 19.89f},
         {26.38f, 19.99f}, {26.58f, 20.0f}}}, {Zone::Hole, {{16.8f, 17.87f}, {16.94f, 17.69f}, {16.97f, 17.41f},
         {16.88f, 17.21f}, {16.69f, 17.01f}, {15.32f, 17.03f}, {15.11f, 17.17f}, {15.0f, 17.37f}, {14.99f, 17.59f},
         {15.04f, 17.73f}, {15.14f, 17.85f}, {15.27f, 17.93f}, {15.64f, 17.99f}, {16.3f, 18.0f}, {16.67f, 17.94f}}},
         {Zone::Hole, {{24.8f, 17.9f}, {24.95f, 17.72f}, {24.99f, 17.42f}, {24.89f, 17.21f}, {24.68f, 17.04f},
         {24.04f, 17.0f}, {23.32f, 17.03f}, {23.14f, 17.15f}, {23.02f, 17.34f}, {22.99f, 17.48f}, {23.03f, 17.69f},
         {23.16f, 17.87f}, {23.29f, 17.94f}, {23.64f, 17.99f}, {24.29f, 18.0f}, {24.66f, 17.96f}}}, {Zone::Hole,
         {{21.79f, 16.87f}, {21.93f, 16.7f}, {21.96f, 16.41f}, {21.87f, 16.21f}, {21.65f, 15.98f}, {18.28f, 16.01f},
         {18.09f, 16.22f}, {18.0f, 16.43f}, {18.01f, 16.63f}, {18.07f, 16.76f}, {18.23f, 16.91f}, {18.33f, 16.92f},
         {20.78f, 16.97f}, {21.62f, 16.93f}}}},
        // Exchange Points.
        {{Zone::Ink, {{12.67f, 27.87f}, {12.06f, 27.54f}, {11.71f, 27.23f}, {11.41f, 26.85f}, {11.19f, 26.43f},
         {10.89f, 25.37f}, {10.61f, 24.77f}, {9.68f, 23.35f}, {8.27f, 21.38f}, {7.72f, 20.76f}, {7.31f, 20.37f},
         {5.27f, 18.69f}, {4.88f, 18.29f}, {4.55f, 17.88f}, {4.03f, 16.99f}, {3.74f, 16.26f}, {3.55f, 15.51f},
         {3.46f, 14.75f}, {3.48f, 13.99f}, {3.59f, 13.25f}, {3.79f, 12.52f}, {4.08f, 11.83f}, {4.45f, 11.17f},
         {4.91f, 10.56f}, {5.45f, 10.01f}, {6.06f, 9.53f}, {6.75f, 9.12f}, {7.37f, 8.84f}, {8.01f, 8.64f}, {8.66f,
         8.52f}, {9.31f, 8.46f}, {9.97f, 8.48f}, {10.61f, 8.57f}, {11.25f, 8.72f}, {11.86f, 8.94f}, {12.45f, 9.23f},
         {13.01f, 9.59f}, {13.53f, 10.01f}, {14.0f, 10.49f}, {14.6f, 11.26f}, {15.04f, 12.08f}, {15.21f, 12.51f},
         {15.43f, 13.4f}, {15.49f, 13.87f}, {15.5f, 14.85f}, {15.3f, 16.34f}, {15.3f, 17.24f}, {15.43f, 18.03f},
         {15.82f, 19.61f}, {16.06f, 20.77f}, {16.25f, 21.26f}, {16.44f, 21.53f}, {17.42f, 22.42f}, {17.7f, 22.75f},
         {17.9f, 23.11f}, {18.04f, 23.52f}, {18.11f, 24.21f}, {18.0f, 24.87f}, {17.72f, 25.46f}, {17.29f, 25.96f},
         {16.74f, 26.32f}, {16.42f, 26.45f}, {15.77f, 26.59f}, {15.41f, 27.07f}, {15.11f, 27.38f}, {14.77f, 27.63f},
         {14.4f, 27.82f}, {13.96f, 27.95f}, {13.46f, 27.99f}, {12.99f, 27.96f}}}, {Zone::Ink, {{17.25f, 20.9f},
         {17.1f, 20.73f}, {16.97f, 20.47f}, {16.98f, 9.48f}, {17.03f, 7.39f}, {17.16f, 7.21f}, {17.39f, 7.02f},
         {22.09f, 7.03f}, {22.87f, 7.1f}, {23.37f, 7.24f}, {24.2f, 7.68f}, {24.62f, 8.01f}, {24.99f, 8.38f},
         {25.31f, 8.8f}, {25.57f, 9.24f}, {25.77f, 9.72f}, {25.9f, 10.21f}, {25.97f, 10.72f}, {25.98f, 11.24f},
         {25.91f, 11.77f}, {25.78f, 12.29f}, {25.57f, 12.8f}, {25.24f, 13.34f}, {24.66f, 13.98f}, {23.95f, 14.49f},
         {23.3f, 14.8f}, {22.87f, 14.92f}, {22.5f, 14.96f}, {19.97f, 15.03f}, {19.96f, 19.94f}, {19.88f, 20.7f},
         {19.8f, 20.83f}, {19.67f, 20.91f}, {19.24f, 20.98f}, {17.94f, 20.99f}, {17.5f, 20.96f}}}, {Zone::Hole,
         {{13.8f, 24.93f}, {13.93f, 24.7f}, {13.97f, 24.57f}, {13.96f, 24.48f}, {12.95f, 22.62f}, {12.75f, 22.32f},
         {12.63f, 22.22f}, {12.38f, 22.19f}, {12.18f, 22.26f}, {12.08f, 22.35f}, {11.96f, 22.51f}, {11.94f, 22.77f},
         {13.0f, 24.73f}, {13.12f, 24.92f}, {13.33f, 25.04f}, {13.57f, 25.05f}}}, {Zone::Hole, {{15.83f, 23.78f},
         {15.9f, 23.56f}, {15.78f, 23.17f}, {14.83f, 21.43f}, {14.67f, 21.24f}, {14.54f, 21.16f}, {14.3f, 21.15f},
         {14.13f, 21.21f}, {14.01f, 21.32f}, {13.93f, 21.47f}, {13.91f, 21.65f}, {13.95f, 21.84f}, {15.02f, 23.82f},
         {15.2f, 23.96f}, {15.4f, 24.01f}, {15.66f, 23.93f}}}, {Zone::Hole, {{11.24f, 17.08f}, {11.82f, 16.84f},
         {12.1f, 16.69f}, {12.6f, 16.33f}, {13.04f, 15.9f}, {13.22f, 15.66f}, {13.51f, 15.14f}, {13.74f, 14.42f},
         {13.79f, 13.97f}, {13.77f, 13.51f}, {13.7f, 13.06f}, {13.56f, 12.62f}, {13.38f, 12.2f}, {13.13f, 11.79f},
         {12.84f, 11.42f}, {12.51f, 11.08f}, {12.12f, 10.77f}, {11.7f, 10.51f}, {11.24f, 10.29f}, {10.69f, 10.11f},
         {10.14f, 10.0f}, {9.6f, 9.97f}, {9.07f, 10.0f}, {8.55f, 10.09f}, {8.06f, 10.25f}, {7.61f, 10.47f}, {7.19f,
         10.75f}, {6.81f, 11.08f}, {6.48f, 11.46f}, {6.22f, 11.89f}, {5.97f, 12.5f}, {5.87f, 13.13f}, {5.89f,
         13.96f}, {5.95f, 14.24f}, {6.12f, 14.74f}, {6.36f, 15.2f}, {6.65f, 15.63f}, {7.0f, 16.01f}, {7.4f, 16.35f},
         {7.83f, 16.64f}, {8.3f, 16.88f}, {8.8f, 17.06f}, {9.31f, 17.19f}, {9.85f, 17.24f}, {10.39f, 17.24f}}},
         {Zone::Hole, {{22.84f, 12.8f}, {23.14f, 12.62f}, {23.4f, 12.4f}, {23.61f, 12.14f}, {23.77f, 11.85f},
         {23.88f, 11.54f}, {23.94f, 11.21f}, {23.94f, 10.87f}, {23.88f, 10.54f}, {23.77f, 10.21f}, {23.59f, 9.89f},
         {23.34f, 9.6f}, {23.1f, 9.38f}, {22.84f, 9.22f}, {22.54f, 9.11f}, {21.66f, 9.02f}, {19.98f, 9.03f},
         {19.98f, 12.94f}, {20.57f, 12.99f}, {21.96f, 12.98f}, {22.49f, 12.93f}}}},
        // Item Storage.
        {{Zone::Ink, {{16.54f, 27.7f}, {6.87f, 25.04f}, {6.53f, 24.92f}, {6.34f, 24.8f}, {6.07f, 24.45f}, {6.0f,
         23.97f}, {5.98f, 23.27f}, {5.97f, 16.45f}, {11.47f, 11.0f}, {17.99f, 17.52f}, {17.99f, 28.05f}}},
         {Zone::Ink, {{19.0f, 27.79f}, {18.99f, 20.29f}, {19.03f, 18.57f}, {19.91f, 19.42f}, {20.36f, 19.77f},
         {20.55f, 19.85f}, {20.86f, 19.9f}, {21.25f, 19.9f}, {21.49f, 19.83f}, {21.81f, 19.61f}, {22.32f, 19.14f},
         {26.99f, 14.51f}, {27.0f, 19.62f}, {26.96f, 20.23f}, {26.86f, 20.52f}, {26.63f, 20.81f}, {25.84f, 21.63f},
         {19.94f, 27.47f}, {19.56f, 27.8f}, {19.29f, 27.92f}, {19.01f, 27.98f}}}, {Zone::Ink, {{20.83f, 19.11f},
         {20.57f, 19.02f}, {19.89f, 18.4f}, {11.47f, 10.02f}, {5.52f, 15.96f}, {4.74f, 15.98f}, {4.48f, 15.93f},
         {4.35f, 15.84f}, {4.25f, 15.68f}, {4.2f, 15.56f}, {4.22f, 15.43f}, {4.37f, 15.18f}, {4.89f, 14.62f},
         {12.25f, 7.31f}, {19.13f, 4.3f}, {19.87f, 4.04f}, {20.18f, 4.03f}, {20.47f, 4.15f}, {21.13f, 4.74f},
         {23.37f, 6.91f}, {26.75f, 10.29f}, {27.93f, 11.54f}, {28.0f, 11.76f}, {28.03f, 11.99f}, {27.97f, 12.38f},
         {27.8f, 12.61f}, {25.51f, 14.97f}, {22.51f, 17.99f}, {21.42f, 19.03f}, {21.13f, 19.11f}}}, {Zone::Hole,
         {{14.96f, 26.28f}, {14.97f, 21.02f}, {14.96f, 20.61f}, {14.85f, 20.42f}, {14.68f, 20.24f}, {14.48f,
         20.14f}, {10.39f, 19.03f}, {9.56f, 18.85f}, {9.33f, 18.86f}, {9.19f, 18.93f}, {9.03f, 19.2f}, {8.99f,
         19.53f}, {8.97f, 24.72f}, {14.69f, 26.3f}, {14.94f, 26.35f}}}, {Zone::Hole, {{11.97f, 16.65f}, {11.94f,
         13.48f}, {11.67f, 13.27f}, {11.37f, 13.24f}, {11.11f, 13.38f}, {11.01f, 13.59f}, {11.0f, 16.69f}, {11.26f,
         16.91f}, {11.48f, 16.98f}, {11.7f, 16.9f}}}},
    });
    return kFigures[sign.figure];
}

// `clear`, when asked for, gets how far about the point its zone surely holds.
std::optional<Zone> roundSignAt(const std::vector<Stroke> &figure, Point centre, float x, float y,
                                float *clear = nullptr)
{
    constexpr float kLine = 1.0f;
    const float out = std::hypot(x - centre.x, y - centre.y);
    if (clear)
    {
        *clear = std::min(std::abs(out - 14.0f), std::abs(out - 15.0f));
    }
    if (out > 15.0f)
    {
        return std::nullopt;
    }
    if (out > 14.0f)
    {
        return Zone::Ring;
    }
    std::array<float, std::size(kZones)> near;
    near.fill(1e9f);
    for (const Stroke &stroke : figure)
    {
        const float away = stroke.out(x, y);
        if (stroke.zone == Zone::Hole)
        {
            near[size_t(Zone::Ink)] = std::max(near[size_t(Zone::Ink)], -away);
            continue;
        }
        near[size_t(stroke.zone)] = std::min(near[size_t(stroke.zone)], away);
    }
    for (size_t i = 0; clear && i < near.size(); ++i)
    {
        *clear = std::min({*clear, std::abs(near[i]), std::abs(near[i] - kLine)});
    }
    const auto off = [&](Zone zone) { return near[size_t(zone)]; };
    return off(Zone::Cut) < 0.0f                                ? Zone::Cut
           : off(Zone::Ink) < 0.0f                              ? Zone::Ink
           : off(Zone::Thin) < 0.0f                             ? Zone::Thin
           : std::min(off(Zone::Ink), off(Zone::Thin)) < kLine ? Zone::Edge
           : off(Zone::Faint) < 0.0f                            ? Zone::Faint
           : off(Zone::Faint) < kLine                           ? Zone::FaintEdge
                                                                : Zone::Ball;
}

// The same, a cell of a quarter of a texel at a time: measured point by point
// only where a line crosses the cell.
class RoundSignCells
{
public:
    RoundSignCells(const std::vector<Stroke> &figure, Point centre, uint32_t width, uint32_t height)
        : m_figure(figure), m_centre(centre), m_across(width * kCells), m_cells(size_t(m_across) * height * kCells)
    {
        for (size_t i = 0; i < m_cells.size(); ++i)
        {
            float clear = 0.0f;
            m_cells[i].zone = roundSignAt(figure, centre, (float(i % m_across) + 0.5f) / kCells,
                                          (float(i / m_across) + 0.5f) / kCells, &clear);
            m_cells[i].whole = clear > 0.72f / kCells; // half the cell's diagonal
        }
    }
    std::optional<Zone> at(float x, float y) const
    {
        const Cell &cell = m_cells[size_t(y * kCells) * m_across + size_t(x * kCells)];
        return cell.whole ? cell.zone : roundSignAt(m_figure, m_centre, x, y);
    }

private:
    static constexpr uint32_t kCells = 4u;
    struct Cell
    {
        std::optional<Zone> zone;
        bool whole = false;
    };
    const std::vector<Stroke> &m_figure;
    Point m_centre;
    uint32_t m_across;
    std::vector<Cell> m_cells;
};

// The Settings screen's buttons, one picture cut to three widths: a faint light
// line, a dark one, and a face with its lit and its shaded sides, which go
// round the corners here. The words are pieces of their own.
constexpr uint64_t kButtonPalette = 0x51E454356D8835DBull;
constexpr uint32_t kButtonHigh = 26u, kButtonLeast = 49u;
Drawn buttonAt(const std::vector<uint8_t> &texels, uint32_t width, float x, float y)
{
    constexpr float kLeft = 3.0f, kTop = 3.0f, kRight = 69.0f, kBottom = 22.0f, kRound = 4.0f;
    const auto out = [&](float line) {
        return offBox(x, y, kLeft - line, kTop - line, kRight + line, kBottom + line, kRound + line).distance;
    };
    if (out(2.0f) > 0.0f)
    {
        return std::nullopt;
    }
    if (out(1.0f) > 0.0f)
    {
        return Ink{{215, 215, 215}, 0.275f};
    }
    if (out(0.0f) > 0.0f)
    {
        return Ink{kFrameDark};
    }
    const float most = std::min(kRight, float(width)) - 0.5f;
    const auto face = [&](float fx, float fy) {
        fx = std::clamp(fx, kLeft + 0.5f, most) - 0.5f;
        fy = std::clamp(fy, kTop + 0.5f, kBottom - 0.5f) - 0.5f;
        const size_t tx = size_t(fx), ty = size_t(fy);
        const auto texel = [&](size_t i, size_t j) {
            const uint8_t *t = &texels[(std::min<size_t>(ty + j, kButtonHigh - 1u) * width + std::min<size_t>(tx + i, width - 1u)) * 4u];
            return Rgb{float(t[0]), float(t[1]), float(t[2])};
        };
        const float ax = fx - float(tx), ay = fy - float(ty);
        // Past the face's last texel lies the dark line, not to be blended in.
        const size_t right = float(tx) + 1.5f <= most ? 1u : 0u, under = float(ty) + 1.5f < kBottom ? 1u : 0u;
        return mixed(mixed(texel(0u, 0u), texel(right, 0u), ax), mixed(texel(0u, under), texel(right, under), ax), ay);
    };
    const bool left = x < 36.0f, top = y < 12.5f;
    const float cx = left ? kLeft + kRound : kRight - kRound, cy = top ? kTop + kRound : kBottom - kRound;
    const float dx = left ? cx - x : x - cx, dy = top ? cy - y : y - cy;
    if (dx <= 0.0f || dy <= 0.0f)
    {
        return face(x, y);
    }
    const float reach = std::max(std::hypot(dx, dy), 0.01f), level = dy * dy / (reach * reach);
    return mixed(face(left ? cx - reach : cx + reach, cy), face(cx, top ? cy - reach : cy + reach), level);
}

Drawn tagAt(const uint8_t *texels, float x, float y)
{
    constexpr Rgb kInnerLine{29, 32, 37};
    if (offBox(x, y, 1.0f, 1.0f, 95.0f, 23.0f, 4.0f).distance > 0.0f)
    {
        return std::nullopt;
    }
    const Off out = offBox(x, y, 2.0f, 3.0f, 94.0f, 21.0f, 3.0f), in = offBox(x, y, 5.0f, 5.0f, 91.0f, 19.0f, 1.5f);
    if (out.distance > 0.0f)
    {
        return kFrameDark;
    }
    // Lit from above and the left, by the way a side faces.
    const auto rim = [](float nx, float ny) {
        return goldOf(nx * nx * (nx < 0.0f ? 201.0f : 143.0f) + ny * ny * (ny < 0.0f ? 210.0f : 114.0f));
    };
    if (in.distance > 0.0f)
    {
        return out.distance > -1.0f ? rim(out.x, out.y) : in.distance < 1.0f ? rim(-in.x, -in.y) : kGold;
    }
    if ((x >= 10.0f && x < 11.0f) || (x >= 85.0f && x < 86.0f))
    {
        return kGold;
    }
    constexpr float kFills[][2] = {{6.0f, 9.0f}, {12.0f, 84.0f}, {87.0f, 90.0f}};
    for (const auto &fill : kFills)
    {
        if (offBox(x, y, fill[0], 6.0f, fill[1], 18.0f, 1.0f).distance <= 0.0f)
        {
            // The console's own corners are cut square: the colour beside.
            const bool side = x < fill[0] + 1.0f || x >= fill[1] - 1.0f;
            const float row = side ? std::clamp(y, 7.0f, 16.5f) : y;
            const uint8_t *t = &texels[(size_t(row) * kTagWidth + size_t(x)) * 4u];
            return Rgb{float(t[0]), float(t[1]), float(t[2])};
        }
    }
    return kInnerLine;
}

// The Revelation Flow's board. Its cells' frames are tiles of 8 by 8: a line
// of gold between two dark ones, or a groove in the stone for the cells not
// open yet, straight or in a bend about the tile's corner. The
// game's bends reach a texel into some of the tiles beside them, not all: here
// a bend ends with its tile, a straight line is one from end to end. They are known by
// their own look: the game has them over three grounds.
constexpr uint32_t kTileSide = 8u;
constexpr float kBandWide = 6.0f, kLineAt = 1.0f; // the band, from the tile's side
constexpr float kPast = 0.5f; // a bend's middle, off the corner
constexpr Rgb kBlack{30, 30, 30}, kBoardGold{161, 135, 106};
struct Tile
{
    bool groove;
    float cornerX, cornerY; // the bend's; far off along a straight line
    float sideX, sideY;     // where the band is from it
};

// The band's texels from its upper or left side: across a level line, and
// across an upright one.
Ink bandAt(bool groove, bool level, float across)
{
    static const Ink kGoldLevel[] = {kBlack, Rgb{189, 170, 151}, kBoardGold, kBoardGold, Rgb{97, 82, 64}, kBlack};
    static const Ink kGoldUpright[] = {kBlack, Rgb{174, 153, 125}, kBoardGold, kBoardGold, Rgb{118, 103, 77}, kBlack};
    static const Ink kGrooveLevel[] = {{{255, 255, 255}, 0.10f}, {{13, 13, 13}, 0.67f}, {{19, 19, 19}, 0.52f},
                                       {{27, 27, 27}, 0.36f},    {{24, 24, 24}, 0.41f}, {{255, 255, 255}, 0.10f}};
    static const Ink kGrooveUpright[] = {{{255, 255, 255}, 0.10f}, {{17, 17, 17}, 0.58f}, {{23, 23, 23}, 0.44f},
                                         {{29, 29, 29}, 0.33f},    {{27, 27, 27}, 0.36f}, {{255, 255, 255}, 0.10f}};
    const size_t at = size_t(std::clamp(int(across), 0, int(kBandWide) - 1));
    return (groove ? level ? kGrooveLevel : kGrooveUpright : level ? kGoldLevel : kGoldUpright)[at];
}

// One colour going into another, each by its cover.
Ink blendInk(const Ink &a, const Ink &b, float t)
{
    const float wa = a.alpha * (1.0f - t), wb = b.alpha * t, sum = wa + wb;
    return sum > 0.0f ? Ink{mixed(a.rgb, b.rgb, wb / sum), sum} : Ink{a.rgb, 0.0f};
}

// The band at a point, or nothing; `off` is how far out of it, below 0 on the
// bend's inner side.
Drawn tileBand(const Tile &t, float x, float y, float &off)
{
    const float dx = std::max((x - t.cornerX) * t.sideX + kPast, 0.0f), dy = std::max((y - t.cornerY) * t.sideY + kPast, 0.0f);
    const float radius = std::hypot(dx, dy), across = radius - kPast - kLineAt;
    off = across < 0.0f ? across : std::max(across - kBandWide, 0.0f);
    if (across < 0.0f || across >= kBandWide)
    {
        return std::nullopt;
    }
    return blendInk(bandAt(t.groove, false, t.sideX > 0.0f ? across : kBandWide - across),
                    bandAt(t.groove, true, t.sideY > 0.0f ? across : kBandWide - across), dy * dy / (radius * radius));
}

struct TileLook
{
    Tile tile;
    std::array<std::array<float, 4>, kTileSide * kTileSide> texels; // the colour by its cover, the cover
    std::array<bool, kTileSide * kTileSide> inside;                 // all of the texel in the band
};
const std::vector<TileLook> &tileLooks()
{
    static const std::vector<TileLook> looks = [] {
        constexpr float kFar = 1000.0f, kSide = float(kTileSide);
        std::vector<TileLook> all;
        for (const bool groove : {false, true})
        {
            all.push_back({{groove, kFar, 0.0f, 1.0f, 1.0f}, {}, {}});
            all.push_back({{groove, 0.0f, kFar, 1.0f, 1.0f}, {}, {}});
            for (const float x : {1.0f, -1.0f})
            {
                for (const float y : {1.0f, -1.0f})
                {
                    all.push_back({{groove, x > 0.0f ? 0.0f : kSide, y > 0.0f ? 0.0f : kSide, x, y}, {}, {}});
                }
            }
        }
        constexpr int kAcross = 4;
        for (TileLook &look : all)
        {
            for (size_t i = 0; i < look.texels.size(); ++i)
            {
                int in = 0;
                for (int s = 0; s < kAcross * kAcross; ++s)
                {
                    float off = 0.0f;
                    const Drawn at = tileBand(look.tile, float(i % kTileSide) + (float(s % kAcross) + 0.5f) / kAcross,
                                              float(i / kTileSide) + (float(s / kAcross) + 0.5f) / kAcross, off);
                    if (at)
                    {
                        ++in;
                        for (size_t c = 0; c < 3u; ++c)
                        {
                            look.texels[i][c] += at->alpha * at->rgb[c] / float(kAcross * kAcross);
                        }
                        look.texels[i][3] += at->alpha / float(kAcross * kAcross);
                    }
                }
                look.inside[i] = in == kAcross * kAcross;
            }
        }
        return all;
    }();
    return looks;
}

// The tile the texels show, or none.
const Tile *tileOf(const uint8_t *texels)
{
    const Tile *best = nullptr;
    float least = 14.0f; // a level of 255, on the average
    for (const TileLook &look : tileLooks())
    {
        float off = 0.0f;
        int count = 0;
        for (size_t i = 0; i < look.texels.size(); ++i)
        {
            const uint8_t *t = texels + i * 4u;
            const float alpha = float(t[3]) / 128.0f;
            // Where the band is whole, and where neither has anything: about a
            // bend the ground may be there.
            if (!look.inside[i] && (look.texels[i][3] != 0.0f || t[3] != 0u))
            {
                continue;
            }
            for (size_t c = 0; c < 3u; ++c)
            {
                off += std::abs(look.texels[i][c] - alpha * float(t[c])) / 3.0f;
            }
            off += std::abs(look.texels[i][3] - alpha) * 64.0f;
            ++count;
        }
        off /= float(std::max(count, 1));
        if (off < least)
        {
            least = off;
            best = &look.tile;
        }
    }
    return best;
}

Drawn tileAt(const Tile &tile, const std::vector<uint8_t> &texels, float x, float y)
{
    float off = 0.0f;
    if (const Drawn band = tileBand(tile, x, y, off))
    {
        return band;
    }
    // The ground outside the bend, clear of the band's own steps. Inside it,
    // a corner of a texel, the cell's own ground under the tile shows.
    if (off < 0.0f)
    {
        return std::nullopt;
    }
    return blended(texels, kTileSide, kTileSide, x, y, [&](uint32_t tx, uint32_t ty) {
        float past = 0.0f;
        tileBand(tile, float(tx) + 0.5f, float(ty) + 0.5f, past);
        return past > 0.6f;
    });
}

// The arrows between the cells, gold or cut in the stone: one shape each way
// it lies, by its tail's end, the barbs and the point.
struct BoardArrow
{
    uint64_t texels;
    bool upright, back, groove;
};
constexpr BoardArrow kBoardArrows[] = {
    {0x522CF63C1E7D1DADull, false, false, false}, {0xF251C27A86280593ull, false, true, false},
    {0x0E4D219A0AFEB00Full, true, false, false},  {0x20426737FD1D20B9ull, true, true, false},
    {0xB99A94D6B5931AFBull, false, false, true},  {0x3777B06B75FAEDD9ull, false, true, true},
    {0xC5A73A8E7B5CD4C1ull, true, false, true},   {0xEC75F6EFD0035443ull, true, true, true},
};
constexpr uint32_t kArrowLong = 30u, kArrowTall = 32u, kArrowWide = 20u;

// A shape of the board, gold with a dark line around it or cut in the stone:
// its light from above and the left. A side that faces down at a slant has a
// wider shade than a straight one.
Drawn reliefAt(const Point *shape, size_t points, bool groove, float x, float y)
{
    const float out = outOf(shape, points, x, y);
    if (out > 0.0f)
    {
        return out >= 1.0f ? Drawn{} : groove ? Drawn{Ink{{255, 255, 255}, 0.10f}} : Drawn{kBlack};
    }
    const float turn = [&] { // the way round the points go
        float area = 0.0f;
        for (size_t i = 0, j = points - 1u; i < points; j = i++)
        {
            area += shape[j].x * shape[i].y - shape[i].x * shape[j].y;
        }
        return area > 0.0f ? 1.0f : -1.0f;
    }();
    float light = 0.0f, dark = 0.0f;
    for (size_t i = 0, j = points - 1u; i < points; j = i++)
    {
        const Point &a = shape[j], &b = shape[i];
        const float dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        const float nx = turn * dy / length, ny = -turn * dx / length; // outwards
        const float up = -0.55f * nx - ny;
        // Off the side's ends, in a corner that goes in, its shade dies away.
        const float along = ((x - a.x) * dx + (y - a.y) * dy) / length;
        const float past = std::max({-along, along - length, 0.0f}), away = std::abs((x - a.x) * nx + (y - a.y) * ny);
        const float lean = std::min(std::abs(nx), std::abs(ny));
        const bool barb = lean > 0.05f && lean < 0.4f; // a barb's back: hardly any
        const float wide = barb ? 1.0f : groove ? 2.4f : lean >= 0.4f && up < 0.0f ? 3.2f : 1.0f;
        const float near = wide == 1.0f ? (away < 1.0f ? 1.0f : 0.0f)
                                        : std::clamp((wide - away) / (wide - 0.7f), 0.0f, 1.0f);
        (up > 0.0f ? light : dark) = std::max(up > 0.0f ? light : dark, near * std::clamp(1.0f - past / 0.7f, 0.0f, 1.0f) * std::min(std::abs(up), 1.0f) * (barb ? 0.4f : 1.0f));
    }
    if (groove)
    {
        // The upper sides' shadow falls in it, the lower ones are half in it.
        return Ink{{0, 0, 0}, std::max(0.31f + 0.37f * std::min(light * 1.6f, 1.0f), 0.31f + 0.12f * dark)};
    }
    constexpr Rgb kFace{216, 181, 101}, kLit{228, 202, 147}, kShaded{127, 106, 61};
    return dark > 0.0f ? mixed(kFace, kShaded, dark) : mixed(kFace, kLit, light);
}

Drawn boardArrowAt(const BoardArrow &arrow, float x, float y)
{
    static constexpr std::array<Point, 7> kLevel{{{2.0f, 7.0f}, {14.6f, 7.0f}, {12.9f, 1.9f}, {26.4f, 10.0f},
                                                  {12.9f, 18.1f}, {14.6f, 13.0f}, {2.0f, 13.0f}}};
    static constexpr std::array<Point, 7> kUpright{{{2.0f, 7.0f}, {15.6f, 7.0f}, {13.8f, 1.8f}, {28.6f, 10.0f},
                                                    {13.8f, 18.2f}, {15.6f, 13.0f}, {2.0f, 13.0f}}};
    std::array<Point, 7> shape = arrow.upright ? kUpright : kLevel;
    if (arrow.groove)
    {
        // Its barbs are shorter: a balloon over it hides them.
        shape[2] = arrow.upright ? Point{14.9f, 2.5f} : Point{13.9f, 2.5f};
        shape[4] = {shape[2].x, 17.5f};
    }
    for (Point &p : shape)
    {
        p.x = arrow.back ? (arrow.upright ? 31.0f : 29.0f) - p.x : p.x;
        p = arrow.upright ? Point{p.y, p.x} : p;
    }
    return reliefAt(shape.data(), shape.size(), arrow.groove, x, y);
}

// The three rays about the light bulb of the "Revealed" window, each with its
// shadow a texel to the right and down.
constexpr uint64_t kRays = 0x289987895D5CCCF5ull;
Drawn raysAt(float x, float y)
{
    // Its outer end's two corners, then its inner end's.
    static constexpr std::array<Point, 4> kShapes[] = {
        {{{0.9f, 9.5f}, {5.9f, 4.7f}, {10.1f, 15.2f}, {9.2f, 16.0f}}},
        {{{14.0f, 1.0f}, {20.0f, 1.0f}, {18.1f, 12.0f}, {15.9f, 12.0f}}},
        {{{27.3f, 3.9f}, {32.0f, 9.0f}, {25.3f, 15.0f}, {23.9f, 14.4f}}},
    };
    constexpr std::pair<float, Rgb> kTones[] = {{0.10f, {232, 212, 140}}, {0.36f, {232, 214, 161}}, {0.60f, {234, 219, 179}},
                                                {0.72f, {235, 221, 194}}, {0.84f, {238, 227, 205}}, {1.00f, {240, 231, 219}}};
    bool shadow = false;
    for (const std::array<Point, 4> &s : kShapes)
    {
        if (outOf(s.data(), s.size(), x, y) <= 0.0f)
        {
            // How far along it, from the middle of one end to the other's.
            const Point from{(s[0].x + s[1].x) / 2.0f, (s[0].y + s[1].y) / 2.0f}, to{(s[2].x + s[3].x) / 2.0f, (s[2].y + s[3].y) / 2.0f};
            const float dx = to.x - from.x, dy = to.y - from.y;
            const float along = ((x - from.x) * dx + (y - from.y) * dy) / (dx * dx + dy * dy);
            size_t i = 1u;
            while (i + 1u < std::size(kTones) && along > kTones[i].first)
            {
                ++i;
            }
            const auto &[start, first] = kTones[i - 1u];
            const auto &[end, last] = kTones[i];
            return mixed(first, last, std::clamp((along - start) / (end - start), 0.0f, 1.0f));
        }
        shadow = shadow || outOf(s.data(), s.size(), x - 1.0f, y - 1.0f) <= 0.0f;
    }
    return shadow ? Drawn{kBlack} : std::nullopt;
}

// What a cell gives, on its medal: the arrow of a rise; its black has a step
// under it.
constexpr uint64_t kRise = 0xC4B006AE65C91BBAull;
Drawn riseAt(float x, float y)
{
    static constexpr std::array<Point, 9> kShape{{{9.0f, 1.6f}, {15.0f, 7.6f}, {15.0f, 9.0f}, {12.0f, 9.0f}, {12.0f, 16.0f},
                                                  {6.0f, 16.0f}, {6.0f, 9.0f}, {3.0f, 9.0f}, {3.0f, 7.6f}}};
    constexpr Rgb kFace{216, 181, 101}, kSide{136, 113, 65}, kLine{20, 20, 20};
    const auto out = [&](float px, float py) { return outOf(kShape.data(), kShape.size(), px, py); };
    if (out(x, y) > 0.0f)
    {
        return std::min(out(x, y), out(x, y - 1.0f)) < 1.0f ? Drawn{kLine} : std::nullopt;
    }
    // Shaded at its right and its foot.
    const bool foot = y >= (x >= 6.0f && x < 12.0f ? 15.0f : 8.0f);
    const bool side = (y >= 8.0f ? x >= 11.0f : x - 9.0f > y - 1.6f - 1.41421f);
    return foot || side ? kSide : kFace;
}

// The medal at a cell's corner: a disc of the frame's gold, the frame's two
// lines running into it. The game's to the right meets that line a texel
// too high, the one down at `column`, half a one too far left, or where
// setMedalColumn says.
constexpr uint64_t kMedal = 0xED1BF9EA2C9D0973ull;
constexpr uint32_t kMedalSide = 29u;
constexpr float kStretchSteps = 4096.0f, kMedalSteps = 64.0f; // of a job's `stretch`
Drawn medalAt(float x, float y, float column)
{
    constexpr float kMiddle = 14.0f, kRound = 13.0f, kRow = 14.0f; // where the line to the right starts
    const float dx = x - kMiddle, dy = y - kMiddle, radius = std::hypot(dx, dy);
    const float right = dx > 0.0f ? y - kRow : -1.0f, down = dy > 0.0f ? x - column : -1.0f;
    const bool inRight = right >= 1.0f && right < kBandWide - 1.0f, inDown = down >= 1.0f && down < kBandWide - 1.0f;
    if (radius < kRound - 1.0f)
    {
        if (radius < kRound - 2.0f || inRight || inDown)
        {
            return kBoardGold;
        }
        const float level = dy * dy / (radius * radius);
        return blendInk(bandAt(false, false, dx < 0.0f ? 1.5f : 4.5f), bandAt(false, true, dy < 0.0f ? 1.5f : 4.5f), level);
    }
    if (right >= 0.0f && right < kBandWide && (inRight || radius >= kRound))
    {
        return bandAt(false, true, right);
    }
    if (down >= 0.0f && down < kBandWide && (inDown || radius >= kRound))
    {
        return bandAt(false, false, down);
    }
    return radius < kRound ? Drawn{kBlack} : std::nullopt;
}

// The two signs drawn on the board, traced from drawings Gemini made of the
// game's: a closed cell's question mark, cut in the stone, and the medal's
// sword.
constexpr uint64_t kMark = 0x9411415500461D2Bull, kSword = 0x8FEC9B0884CB8555ull;
float outOfAll(const std::vector<std::vector<Point>> &shapes, float x, float y)
{
    float out = 1000.0f;
    for (const std::vector<Point> &shape : shapes)
    {
        out = std::min(out, outOf(shape.data(), shape.size(), x, y));
    }
    return out;
}
Drawn markAt(float x, float y)
{
    static const std::vector<std::vector<Point>> kShapes = {
        {{10.26f, 31.93f}, {9.8f, 31.77f}, {9.18f, 31.41f}, {8.66f, 30.91f}, {8.38f, 30.52f}, {8.12f,
         29.97f}, {8.0f, 29.39f}, {7.98f, 28.79f}, {8.06f, 28.21f}, {8.3f, 27.59f}, {8.54f, 27.19f}, {9.02f,
         26.67f}, {9.39f, 26.39f}, {9.8f, 26.18f}, {10.46f, 25.99f}, {10.89f, 25.95f}, {11.73f, 26.04f},
         {12.13f, 26.16f}, {12.85f, 26.57f}, {13.43f, 27.15f}, {13.66f, 27.5f}, {13.83f, 27.89f}, {14.02f,
         28.73f}, {14.03f, 29.13f}, {13.89f, 29.9f}, {13.75f, 30.26f}, {13.34f, 30.91f}, {12.77f, 31.44f},
         {12.44f, 31.65f}, {12.08f, 31.82f}, {11.51f, 31.97f}, {10.77f, 32.0f}},
        {{10.41f, 24.52f}, {9.84f, 24.39f}, {9.55f, 24.25f}, {9.23f, 23.97f}, {9.04f, 23.59f}, {9.0f,
         23.09f}, {9.05f, 22.17f}, {9.13f, 21.62f}, {9.33f, 20.85f}, {9.82f, 19.72f}, {10.32f, 18.92f},
         {11.38f, 17.54f}, {14.18f, 14.33f}, {14.84f, 13.41f}, {15.45f, 12.28f}, {15.7f, 11.65f}, {15.88f,
         11.01f}, {15.99f, 10.36f}, {16.03f, 9.7f}, {16.0f, 9.05f}, {15.9f, 8.41f}, {15.74f, 7.84f},
         {15.53f, 7.33f}, {15.25f, 6.87f}, {14.9f, 6.45f}, {14.48f, 6.06f}, {13.98f, 5.71f}, {12.99f,
         5.29f}, {11.93f, 5.06f}, {11.22f, 5.03f}, {10.44f, 5.05f}, {9.28f, 5.22f}, {8.3f, 5.57f}, {7.73f,
         5.91f}, {7.22f, 6.34f}, {6.74f, 6.92f}, {6.52f, 7.28f}, {6.2f, 8.11f}, {6.09f, 8.56f}, {5.97f,
         9.51f}, {6.01f, 10.5f}, {6.2f, 11.49f}, {6.47f, 12.28f}, {6.91f, 13.04f}, {7.74f, 14.07f}, {7.87f,
         14.31f}, {7.98f, 14.79f}, {7.9f, 15.25f}, {7.64f, 15.64f}, {7.23f, 15.92f}, {6.67f, 16.07f},
         {6.29f, 16.05f}, {5.75f, 15.94f}, {4.96f, 15.6f}, {4.62f, 15.38f}, {3.98f, 14.84f}, {3.39f,
         14.19f}, {3.13f, 13.82f}, {2.68f, 13.03f}, {2.5f, 12.61f}, {2.17f, 11.53f}, {2.06f, 10.9f}, {2.0f,
         10.25f}, {2.03f, 8.84f}, {2.17f, 7.95f}, {2.47f, 6.93f}, {2.77f, 6.25f}, {3.14f, 5.61f}, {3.57f,
         5.02f}, {4.07f, 4.47f}, {4.62f, 3.97f}, {5.24f, 3.52f}, {5.9f, 3.13f}, {6.62f, 2.79f}, {7.38f,
         2.5f}, {8.19f, 2.28f}, {9.32f, 2.09f}, {10.27f, 2.01f}, {11.64f, 2.0f}, {12.59f, 2.06f}, {14.15f,
         2.32f}, {14.75f, 2.49f}, {15.86f, 2.91f}, {16.85f, 3.45f}, {17.3f, 3.77f}, {18.12f, 4.49f},
         {18.82f, 5.34f}, {19.13f, 5.83f}, {19.61f, 6.92f}, {19.91f, 8.11f}, {20.02f, 9.36f}, {20.01f,
         9.99f}, {19.83f, 11.25f}, {19.66f, 11.86f}, {19.3f, 12.8f}, {18.8f, 13.77f}, {18.36f, 14.43f},
         {17.49f, 15.54f}, {14.66f, 18.74f}, {14.15f, 19.43f}, {13.76f, 20.06f}, {13.46f, 20.7f}, {13.19f,
         21.54f}, {13.07f, 22.25f}, {12.97f, 23.54f}, {12.84f, 23.87f}, {12.52f, 24.2f}, {12.03f, 24.43f},
         {11.28f, 24.54f}}};
    // How far out of it each corner of a quarter of a texel is, measured once.
    static constexpr uint32_t kCells = 4u, kAcross = 22u * kCells + 1u, kDown = 34u * kCells + 1u;
    static const std::vector<float> kOut = [] {
        std::vector<float> all(size_t(kAcross) * kDown);
        for (size_t i = 0; i < all.size(); ++i)
        {
            all[i] = outOfAll(kShapes, float(i % kAcross) / kCells, float(i / kAcross) / kCells);
        }
        return all;
    }();
    const auto outAt = [](float px, float py) {
        px = std::clamp(px * kCells, 0.0f, float(kAcross) - 1.01f);
        py = std::clamp(py * kCells, 0.0f, float(kDown) - 1.01f);
        const size_t cx = size_t(px), cy = size_t(py);
        const float *cell = &kOut[cy * kAcross + cx], *under = cell + kAcross, ax = px - float(cx), ay = py - float(cy);
        return (cell[0] + (cell[1] - cell[0]) * ax) * (1.0f - ay) + (under[0] + (under[1] - under[0]) * ax) * ay;
    };
    const float out = outAt(x, y);
    if (out > 0.0f)
    {
        return out < 1.0f ? Drawn{Ink{{255, 255, 255}, 0.10f}} : std::nullopt;
    }
    // Lit from above and the left: the upper sides' shadow falls in it, the
    // lower ones are half in it.
    constexpr float kAside = 0.8f, kOver = 1.4f;
    const auto shade = [](float past) { return std::clamp((past + 0.6f) / 1.3f, 0.0f, 1.0f); };
    const float upper = shade(outAt(x - kAside, y - kOver)), lower = shade(outAt(x + kAside, y + kOver));
    return Ink{{0, 0, 0}, 0.31f + std::max(0.37f * upper, 0.12f * lower)};
}
Drawn swordAt(float x, float y)
{
    static const std::vector<std::vector<Point>> kWhole = {
        {{14.47f, 16.08f}, {11.9f, 13.56f}, {13.5f, 11.95f}, {15.59f, 14.05f}, {16.05f, 14.58f}, {16.06f,
         14.76f}, {16.0f, 14.88f}, {15.02f, 15.87f}, {14.78f, 16.08f}},
        {{7.8f, 14.54f}, {14.54f, 7.79f}, {15.49f, 8.77f}, {8.77f, 15.51f}},
        {{2.02f, 5.52f}, {2.02f, 2.02f}, {5.52f, 2.02f}, {12.35f, 8.83f}, {8.83f, 12.34f}}};
    static const std::vector<std::vector<Point>> kLit = {
        {{12.47f, 12.98f}, {13.49f, 11.96f}, {16.01f, 14.5f}, {16.05f, 14.65f}, {16.02f, 14.85f}, {15.18f,
         15.7f}},
        {{7.81f, 14.54f}, {14.54f, 7.81f}, {15.1f, 8.37f}, {8.37f, 15.09f}},
        {{2.8f, 5.16f}, {2.8f, 2.82f}, {5.13f, 2.81f}, {11.75f, 9.4f}, {9.4f, 11.75f}}};
    constexpr Rgb kFace{216, 181, 101}, kSide{136, 113, 65}, kLine{20, 20, 20};
    if (const float out = outOfAll(kWhole, x, y); out > 0.0f)
    {
        // Its line, twice as thick below.
        const auto lined = [&](float down) { return outOfAll(kWhole, x, y - down) < 1.0f; };
        return out < 1.0f || (out < 2.0f && (lined(1.0f) || lined(0.67f) || lined(0.33f))) ? Drawn{kLine} : std::nullopt;
    }
    return outOfAll(kLit, x, y) <= 0.0f ? kFace : kSide;
}

// The light bulb under them, traced from a drawing Gemini made of the game's:
// its black outline, and in it the screw's gold, then the glass, the
// filament's black left out.
constexpr uint64_t kBulb = 0xA904AFF0D7EC99F4ull;
Drawn bulbAt(float x, float y)
{
    static const std::vector<std::vector<Point>> kWhole = {
        {{11.53f, 22.89f}, {13.41f, 21.2f}, {13.82f, 20.79f}, {13.95f, 20.63f}, {13.99f, 19.75f}, {14.0f, 16.11f},
         {14.69f, 15.67f}, {15.36f, 15.16f}, {16.04f, 14.59f}, {16.61f, 14.04f}, {17.05f, 13.55f}, {17.55f, 12.89f},
         {18.16f, 11.85f}, {18.61f, 10.75f}, {18.91f, 9.59f}, {18.98f, 8.67f}, {18.93f, 7.44f}, {18.72f, 6.48f}, {18.44f,
         5.69f}, {18.08f, 4.93f}, {17.65f, 4.2f}, {17.16f, 3.51f}, {16.6f, 2.87f}, {15.99f, 2.27f}, {15.33f, 1.73f},
         {14.62f, 1.26f}, {13.88f, 0.86f}, {13.1f, 0.53f}, {12.09f, 0.23f}, {11.39f, 0.09f}, {10.68f, 0.03f}, {9.5f,
         0.03f}, {8.6f, 0.11f}, {7.75f, 0.26f}, {7.34f, 0.37f}, {6.55f, 0.66f}, {5.79f, 1.03f}, {5.04f, 1.5f}, {4.28f,
         2.07f}, {3.59f, 2.68f}, {2.98f, 3.34f}, {2.45f, 4.03f}, {2.0f, 4.76f}, {1.64f, 5.51f}, {1.35f, 6.29f}, {1.16f,
         7.08f}, {1.05f, 7.88f}, {1.03f, 8.7f}, {1.1f, 9.51f}, {1.27f, 10.33f}, {1.44f, 10.86f}, {1.64f, 11.39f}, {1.89f,
         11.91f}, {2.51f, 12.92f}, {3.27f, 13.88f}, {4.17f, 14.77f}, {5.19f, 15.58f}, {6.03f, 16.13f}, {6.03f, 19.97f},
         {6.05f, 20.51f}, {6.09f, 20.67f}, {6.58f, 21.18f}, {7.62f, 22.16f}, {8.26f, 22.74f}, {8.52f, 22.92f}, {8.86f,
         22.99f}, {9.52f, 22.99f}, {11.05f, 22.95f}}};
    static const std::vector<std::vector<Point>> kGolden = {
        {{8.84f, 21.88f}, {9.03f, 21.73f}, {12.63f, 19.64f}, {12.94f, 19.49f}, {12.96f, 20.41f}, {11.31f, 21.9f}},
        {{7.07f, 20.42f}, {7.1f, 20.07f}, {10.67f, 18.01f}, {12.97f, 18.01f}, {12.94f, 18.44f}, {10.2f, 20.1f}, {8.29f,
         21.2f}, {8.09f, 21.24f}, {7.96f, 21.19f}},
        {{7.08f, 18.49f}, {7.09f, 18.16f}, {7.12f, 18.03f}, {9.07f, 18.03f}, {7.1f, 19.12f}},
        {{7.08f, 15.36f}, {7.43f, 14.97f}, {12.56f, 14.97f}, {12.96f, 15.49f}, {12.94f, 16.72f}, {7.08f, 16.74f}}};
    static const std::vector<std::vector<Point>> kGlass = {
        {{5.96f, 14.87f}, {5.55f, 14.59f}, {4.78f, 13.98f}, {4.08f, 13.31f}, {3.46f, 12.59f}, {2.95f, 11.84f}, {2.74f,
         11.46f}, {2.56f, 11.08f}, {2.29f, 10.34f}, {2.12f, 9.55f}, {2.04f, 8.74f}, {2.05f, 7.93f}, {2.15f, 7.12f},
         {2.36f, 6.35f}, {2.59f, 5.75f}, {2.89f, 5.16f}, {3.25f, 4.59f}, {3.66f, 4.05f}, {4.12f, 3.53f}, {4.62f, 3.06f},
         {5.16f, 2.62f}, {5.73f, 2.23f}, {6.32f, 1.89f}, {6.94f, 1.6f}, {7.58f, 1.36f}, {8.55f, 1.13f}, {9.2f, 1.04f},
         {10.0f, 1.02f}, {11.11f, 1.09f}, {11.65f, 1.17f}, {12.67f, 1.45f}, {13.16f, 1.64f}, {13.64f, 1.86f}, {14.56f,
         2.42f}, {15.01f, 2.75f}, {15.87f, 3.53f}, {16.52f, 4.28f}, {17.06f, 5.07f}, {17.47f, 5.89f}, {17.77f, 6.74f},
         {17.94f, 7.6f}, {18.0f, 8.48f}, {17.93f, 9.35f}, {17.75f, 10.22f}, {17.45f, 11.07f}, {17.02f, 11.89f}, {16.48f,
         12.69f}, {15.82f, 13.44f}, {15.17f, 14.04f}, {14.28f, 14.72f}, {13.4f, 15.25f}, {12.89f, 14.72f}, {12.88f,
         9.87f}, {12.85f, 9.31f}, {12.79f, 9.16f}, {12.7f, 9.08f}, {12.48f, 9.05f}, {12.39f, 9.01f}, {11.85f, 8.37f},
         {11.54f, 8.07f}, {11.42f, 8.0f}, {11.04f, 8.45f}, {10.59f, 9.12f}, {9.44f, 9.12f}, {8.77f, 8.16f}, {8.64f,
         8.01f}, {8.54f, 7.96f}, {8.22f, 8.28f}, {7.62f, 9.01f}, {7.53f, 9.06f}, {7.27f, 9.09f}, {7.17f, 9.22f}, {7.15f,
         9.31f}, {7.12f, 10.14f}, {7.12f, 14.75f}, {6.76f, 15.16f}, {6.62f, 15.24f}, {6.5f, 15.2f}},
        {{7.93f, 13.99f}, {7.91f, 9.3f}, {8.24f, 8.84f}, {8.47f, 8.6f}, {8.62f, 8.74f}, {8.87f, 9.07f}, {9.36f, 9.85f},
         {10.63f, 9.87f}, {11.01f, 9.25f}, {11.51f, 8.57f}, {12.11f, 9.31f}, {12.07f, 14.06f}, {8.55f, 14.04f}, {7.96f,
         14.02f}}};
    if (outOfAll(kWhole, x, y) > 0.0f)
    {
        return std::nullopt;
    }
    if (y < 15.7f && outOfAll(kGlass, x, y) <= 0.0f)
    {
        // Lit from above and the left.
        constexpr Rgb kTones[] = {{240, 231, 219}, {238, 227, 205}, {235, 221, 194}, {234, 219, 179}, {232, 214, 161}, {229, 205, 162}};
        const float tone = std::clamp((std::hypot(x - 7.35f, (y - 6.97f) * 1.1f) - 2.4f) / 1.33f, 0.0f, 4.99f);
        return mixed(kTones[size_t(tone)], kTones[size_t(tone) + 1u], tone - std::floor(tone));
    }
    if (y > 14.0f && outOfAll(kGolden, x, y) <= 0.0f)
    {
        constexpr Rgb kLit{229, 205, 162}, kFace{216, 181, 101}, kSide{136, 113, 65};
        // The band is lit at its left, the thread at its middle; both darken
        // to the right, the band to its foot too and the thread to the left.
        const bool band = y < 17.4f;
        const float lit = band ? (9.5f - x) / 1.5f : 1.6f - std::abs(x - 9.8f);
        const float dark = band ? std::max(x - 12.0f, y - 15.9f) : std::max(x - 11.8f, 8.4f - x);
        return dark > 0.0f ? mixed(kFace, kSide, std::min(dark, 1.0f)) : mixed(kFace, kLit, std::clamp(lit, 0.0f, 1.0f));
    }
    return Rgb{30, 30, 30};
}

// The upper half of the oval an item is shown in, the other its mirror.
constexpr uint64_t kOval = 0x9DEB80561A57D9A5ull;
Drawn boardOvalAt(float x, float y)
{
    constexpr float kWide = 25.0f, kHigh = 27.0f;
    constexpr Rgb kLine{216, 181, 101}, kFrom{46, 53, 60}, kTo{64, 75, 86};
    const float u = (x - 26.0f) / kWide, v = (y - 28.0f) / kHigh, radius = std::hypot(u, v);
    if (radius >= 1.0f)
    {
        return std::nullopt;
    }
    const float turn = radius > 0.0f ? v * v / (radius * radius) : 0.0f;
    const float depth = (1.0f - radius) * (kWide + (kHigh - kWide) * turn);
    return depth < 1.0f   ? kBlack
           : depth < 3.0f ? kLine
                          : mixed(kFrom, kTo, (depth - 4.6f) / 4.0f);
}

// The balloon with what a cell teaches, dim or blue: its two round ends, what
// goes between them and the tail. Its ground's shade is the game's own texels
// inward from a side.
struct Balloon
{
    uint64_t texels;
    uint32_t width, height;
    enum Part { Middle, Right, Left, Tail } part;
};
constexpr Balloon kBalloons[] = {
    {0x386CF870BCB220FAull, 8u, 34u, Balloon::Middle}, {0xA4FDC42587661552ull, 8u, 34u, Balloon::Middle},
    {0xC7CEBFC412D70414ull, 16u, 34u, Balloon::Right}, {0xF12E93A9151D5271ull, 16u, 34u, Balloon::Right},
    {0xE4D59137F349656Aull, 16u, 34u, Balloon::Left},  {0x7619D55E66487D93ull, 16u, 34u, Balloon::Left},
    {0xEA20F93F1F661F49ull, 12u, 48u, Balloon::Tail},  {0x8D58C846A500D9A9ull, 12u, 48u, Balloon::Tail},
};
Drawn balloonAt(const Balloon &b, const std::vector<uint8_t> &texels, float x, float y)
{
    constexpr float kTop = 1.0f, kFoot = 33.0f, kRound = 8.0f;
    constexpr Rgb kMetal{201, 175, 146}, kAbove{217, 197, 178}, kBelow{124, 108, 89}, kLeft{206, 188, 151}, kRight{155, 133, 106};
    if (b.part == Balloon::Tail && y >= 31.0f)
    {
        // Down to a point, its line around it.
        constexpr Point kTail[] = {{0.4f, 31.0f}, {11.6f, 31.0f}, {6.0f, 45.0f}};
        if (const float out = outOf(kTail, std::size(kTail), x, y); out > 0.0f && y >= kFoot)
        {
            return out < 1.0f ? Drawn{kBlack} : std::nullopt;
        }
        else if (out <= 0.0f)
        {
            const bool right = x > 6.0f;
            const float in = toSegment(kTail[right ? 1 : 0], kTail[2], x, y);
            return mixed(kMetal, Rgb{114, 100, 76}, right ? 1.4f - 0.55f * in : 0.5f - 0.5f * in);
        }
    }
    const float side = b.part == Balloon::Right ? 1.0f : b.part == Balloon::Left ? -1.0f : 0.0f;
    // From the end's edge at column 15 or 1, the bends' middles.
    const float dx = side > 0.0f ? std::max(x - 7.0f, 0.0f) : side < 0.0f ? std::max(9.0f - x, 0.0f) : 0.0f;
    const float up = std::max(kTop + kRound - y, 0.0f), down = std::max(y - (kFoot - kRound), 0.0f), dy = std::max(up, down);
    const float radius = std::hypot(dx, dy), depth = kRound - radius;
    if (depth < 0.0f)
    {
        return std::nullopt;
    }
    if (depth < 1.0f)
    {
        return kBlack;
    }
    const float level = radius > 0.0f ? dy * dy / (radius * radius) : 0.0f;
    if (depth < 3.0f)
    {
        return depth < 2.0f ? mixed(side > 0.0f ? kRight : kLeft, up > 0.0f ? kAbove : kBelow, level) : kMetal;
    }
    // The ground, by the texel at that depth from the side, as far in as its
    // shade goes.
    const uint32_t row = side < 0.0f ? b.width - 1u : 0u; // a column all of whose texels are the ground's
    const auto ground = [&](bool upright) {
        const float at = std::clamp(depth - 0.5f, 3.0f, 7.0f);
        const auto one = [&](float d) {
            const uint32_t from = uint32_t(d);
            const uint32_t tx = !upright ? row : side > 0.0f ? 14u - from : 1u + from;
            const uint32_t ty = upright ? 16u : up > 0.0f ? 1u + from : 32u - from;
            const uint8_t *t = &texels[(size_t(ty) * b.width + tx) * 4u];
            return Rgb{float(t[0]), float(t[1]), float(t[2])};
        };
        return mixed(one(std::floor(at)), one(std::min(std::floor(at) + 1.0f, 7.0f)), at - std::floor(at));
    };
    return level >= 1.0f || side == 0.0f ? ground(false) : level <= 0.0f ? ground(true) : mixed(ground(true), ground(false), level);
}

// The place of an item: lit when the item is there, and with the cursor's
// line about it.
constexpr uint64_t kLitPlace = 0xC4F0E4DE5EA54898ull, kPicked = 0x7CFDE491FB8AB9A0ull, kPlace = 0xDA311A65978C8429ull;
Drawn placeAt(uint64_t piece, const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, float x, float y)
{
    if (piece == kLitPlace)
    {
        const Off off = offBox(x, y, 2.0f, 2.0f, float(width) - 2.0f, float(height) - 2.0f, 2.6f);
        if (off.distance >= 0.0f)
        {
            return off.distance < 1.0f ? Drawn{Ink{{167, 180, 195}, 0.078f}} : std::nullopt;
        }
        constexpr Rgb kFace{167, 180, 195};
        const Rgb rim = off.y < 0.0f ? mixed(kFace, {173, 191, 210}, -off.y)
                                     : mixed(off.x > 0.0f ? Rgb{148, 162, 178} : kFace, {140, 153, 166}, off.y);
        return off.distance > -1.0f ? Rgb{78, 81, 90} : off.distance > -2.0f ? rim : kFace;
    }
    const Off off = offBox(x, y, 1.0f, 1.0f, float(width) - 1.0f, float(height) - 1.0f, 3.5f);
    if (off.distance > 0.0f)
    {
        return std::nullopt;
    }
    if (off.distance > -1.0f)
    {
        return Ink{{67, 250, 253}, 0.25f};
    }
    if (off.distance > -2.0f)
    {
        return Ink{{69, 251, 255}, 0.77f};
    }
    if (off.distance > -3.0f)
    {
        // Over the place's own shade, which is the deeper above and at the left.
        return Ink{{26, 95, 98}, 0.535f - 0.105f * (off.x * std::abs(off.x) + off.y * std::abs(off.y))};
    }
    return blended(texels, width, height, x, y, [&](uint32_t tx, uint32_t ty) {
        return offBox(float(tx) + 0.5f, float(ty) + 0.5f, 1.0f, 1.0f, float(width) - 1.0f, float(height) - 1.0f, 3.5f).distance <= -3.4f;
    });
}

// An open cell's ground, sent after the frame's corners: its own came over their
// inner line, for a texel. It ends at the bend here (tileBand), in the units it
// is drawn in, on the sides whose column src/ui_fit.cpp (markGrounds) left out.
// The corners below come after it.
struct Ground
{
    uint64_t texels;
    uint32_t width;
    bool left, right;
};
constexpr uint64_t kWholeGround = 0xDA9F93B1B38625C2ull; // 64 wide
constexpr Ground kGrounds[] = {
    {kWholeGround, 64u, false, false},
    {0x511EA0C588EA5523ull, 63u, true, false},
    {0xADB56C9977140786ull, 63u, false, true},
    {0xFE463D584B70DA4Bull, 62u, true, true},
};
constexpr uint32_t kGroundHigh = 64u;
// The tiles of the menus' blue and grey panels, which have no bend, by their
// first texels: the game cuts a row's last one to the width that is left.
constexpr Ground kPanelGround{0u, 64u, false, false};
constexpr uint64_t kPanelGrounds[] = {0x0E3147E4E1F28E05ull, 0x5AA3CA8F4A52DFB7ull, 0x409D1284519843A9ull};
bool isPanelGround(const uint8_t *rgba, uint32_t width, uint32_t height)
{
    constexpr uint32_t kWide = 8u, kHigh = 16u;
    if (width < kWide || width > kPanelGround.width || height != kGroundHigh)
    {
        return false;
    }
    uint64_t key = 1469598103934665603ull;
    for (uint32_t y = 0; y < kHigh; ++y)
    {
        for (uint32_t x = 0; x < kWide; ++x)
        {
            key = (key ^ rgba[(size_t(y) * width + x) * 4u]) * 1099511628211ull;
        }
    }
    return std::find(std::begin(kPanelGrounds), std::end(kPanelGrounds), key) != std::end(kPanelGrounds);
}
const Ground *groundOf(uint64_t texels, const uint8_t *rgba, uint32_t width, uint32_t height)
{
    const auto it = std::find_if(std::begin(kGrounds), std::end(kGrounds), [&](const Ground &g) {
        return g.texels == texels && g.width == width && height == kGroundHigh;
    });
    return it != std::end(kGrounds) ? it : isPanelGround(rgba, width, height) ? &kPanelGround : nullptr;
}
Drawn groundAt(const Ground &ground, const Smooth &mottling, float x, float y, bool grain)
{
    constexpr float kWide = 44.0f, kHigh = 48.0f, kMiddle = 1.5f, kRound = 1.5f;
    const float u = x * kWide / float(ground.width), v = y * kHigh / float(kGroundHigh);
    const float side = std::min(ground.left ? u : kWide, ground.right ? kWide - u : kWide);
    const float dx = kMiddle - side, dy = kMiddle - v;
    if (dx > 0.0f && dy > 0.0f && std::hypot(dx, dy) > kRound)
    {
        return std::nullopt;
    }
    // The console's mottling without its texels' edges, and the fine grain.
    const Smooth::Sum sum = mottling.at(x, y);
    const float fine = (grain ? boardGrain().at(x, y) : 1.0f) / sum[4];
    // (Rounded: an even ground's alpha stays one value, which sampled() needs.)
    return Ink{{std::min(sum[0] * fine, 255.0f), std::min(sum[1] * fine, 255.0f), std::min(sum[2] * fine, 255.0f)},
               std::min(std::round(sum[3] / sum[4]) / 128.0f, 1.0f)};
}

// Which pieces of the board are drawn.
bool isBoard(const dq8::gfx::RegionRequest &request)
{
    const auto among = [&](const auto &table) {
        return std::any_of(std::begin(table), std::end(table), [&](const auto &p) { return p.texels == request.texels; });
    };
    const auto sized = [&](uint32_t width, uint32_t height) { return request.width == width && request.height == height; };
    if (sized(kTileSide, kTileSide))
    {
        return tileOf(request.full) != nullptr;
    }
    return (sized(kArrowLong, kArrowWide) || sized(kArrowWide, kArrowTall)) ? among(kBoardArrows)
           : among(kBalloons) || request.texels == kRise || request.texels == kMedal || request.texels == kOval ||
                 request.texels == kLitPlace || request.texels == kPicked || request.texels == kMark || request.texels == kSword ||
                 request.texels == kRays || request.texels == kBulb;
}

Drawn boardAt(uint64_t piece, const Tile *tile, const std::vector<uint8_t> &texels, uint32_t width, uint32_t height, float x, float y,
              float medalColumn)
{
    if (tile)
    {
        return tileAt(*tile, texels, x, y);
    }
    for (const BoardArrow &arrow : kBoardArrows)
    {
        if (arrow.texels == piece)
        {
            return boardArrowAt(arrow, x, y);
        }
    }
    for (const Balloon &balloon : kBalloons)
    {
        if (balloon.texels == piece)
        {
            return balloonAt(balloon, texels, x, y);
        }
    }
    if (piece == kRays)
    {
        return raysAt(x, y);
    }
    if (piece == kBulb)
    {
        return bulbAt(x, y);
    }
    if (piece == kMark || piece == kSword)
    {
        return piece == kMark ? markAt(x, y) : swordAt(x, y);
    }
    return piece == kRise ? riseAt(x, y) : piece == kMedal ? medalAt(x, y, medalColumn) : piece == kOval ? boardOvalAt(x, y)
                                                                                            : placeAt(piece, texels, width, height, x, y);
}

// RGBA, straight alpha in the GS's range (0x80 opaque), `at` giving the
// drawing's colour at a point in texels and `outside` the one a filter over
// an edge blends in. Each of the picture's texels holds the mean over a whole
// pixel of the screen, so a line comes out alike wherever the pixels fall on
// it, in two pieces that meet too. The pixel starts at the texel's middle, as
// the screen shows a picture from a pixel's corner, or lies about it
// (`centred`).
template <typename At>
std::vector<uint8_t> sampled(uint32_t texelsWide, uint32_t texelsHigh, uint32_t scale, const Rgb &outside,
                             bool centred, const At &at, uint32_t larger = 0u)
{
    const int samplesWide = samplesAt(scale);
    larger = larger ? larger : pictureScale(scale); // the picture's scale
    const uint32_t width = texelsWide * larger, height = texelsHigh * larger;
    const int fine = int(scale) * samplesWide, across = int(texelsWide) * fine, down = int(texelsHigh) * fine;
    const float step = 1.0f / float(fine);
    // The first of the samples a texel takes.
    const auto first = [&](uint32_t texel) {
        return int((2u * texel + 1u) * uint32_t(fine) / (2u * larger)) - (centred ? samplesWide / 2 : 0);
    };
    using Sum = std::array<float, 4>; // the colour by its cover, the cover
    const auto add = [](Sum &to, const Sum &from) {
        for (size_t i = 0; i < 4u; ++i)
        {
            to[i] += from[i];
        }
    };
    // The samples are taken half a pixel's lines at a time, in blocks. One
    // whose four corners are of one colour, or nearly, is filled in between
    // them; only the others, where a line passes, are drawn sample by sample.
    // Over the 286 pieces collected, at 4x: 1.75 times the speed, a texel in
    // some ten thousand off by 3 or more, 11 the most (19 at 8x).
    const int half = samplesWide / 2;
    constexpr float kAlike = 2.0f;
    const auto drawn = [&](float x, float y) {
        const Drawn c = at(x, y);
        return c ? Sum{c->alpha * c->rgb[0], c->alpha * c->rgb[1], c->alpha * c->rgb[2], c->alpha} : Sum{};
    };
    const auto corner = [&](int block, int end) {
        return std::clamp(float(block * half), 0.5f, float(end) - 0.5f) * step;
    };
    const auto alike = [&](const Sum &a, const Sum &b) {
        return a[3] == b[3] && std::abs(a[0] - b[0]) <= kAlike && std::abs(a[1] - b[1]) <= kAlike &&
               std::abs(a[2] - b[2]) <= kAlike;
    };
    const int blocks = across / half, held = samplesWide + half;
    std::vector<Sum> above(size_t(blocks) + 1u), below(size_t(blocks) + 1u), samples(size_t(across) * half);
    const auto cornersOf = [&](int band, std::vector<Sum> &to) {
        for (int b = 0; b <= blocks; ++b)
        {
            to[size_t(b)] = drawn(corner(b, across), corner(band, down));
        }
    };
    cornersOf(0, below);
    // The last lines of samples, summed across each texel's.
    std::vector<Sum> lines(size_t(width) * size_t(held));
    int made = -1;
    const auto makeLines = [&] {
        const int start = made + 1;
        std::swap(above, below);
        cornersOf(start / half + 1, below);
        for (int b = 0; b < blocks; ++b)
        {
            const Sum &a = above[size_t(b)], &c = above[size_t(b) + 1u], &d = below[size_t(b)], &e = below[size_t(b) + 1u];
            const bool plain = alike(a, c) && alike(a, d) && alike(a, e) && alike(c, d) && alike(c, e) && alike(d, e);
            for (int j = 0; j < half; ++j)
            {
                for (int i = 0; i < half; ++i)
                {
                    const int x = b * half + i;
                    Sum &to = samples[size_t(j) * size_t(across) + size_t(x)];
                    if (!plain)
                    {
                        to = drawn((float(x) + 0.5f) * step, (float(start + j) + 0.5f) * step);
                        continue;
                    }
                    const float u = (float(i) + 0.5f) / half, v = (float(j) + 0.5f) / half;
                    for (size_t k = 0; k < 4u; ++k)
                    {
                        to[k] = (a[k] * (1.0f - u) + c[k] * u) * (1.0f - v) + (d[k] * (1.0f - u) + e[k] * u) * v;
                    }
                }
            }
        }
        for (int j = 0; j < half; ++j)
        {
            const Sum *from = &samples[size_t(j) * size_t(across)];
            Sum *to = &lines[size_t((start + j) % held) * width];
            for (uint32_t px = 0; px < width; ++px)
            {
                to[px] = Sum{};
                for (int s = 0; s < samplesWide; ++s)
                {
                    add(to[px], from[size_t(std::clamp(first(px) + s, 0, across - 1))]);
                }
            }
        }
        made += half;
    };
    std::vector<uint8_t> rgba(size_t(width) * height * 4u);
    for (uint32_t py = 0; py < height; ++py)
    {
        const int top = first(py);
        while (made < std::min(top + samplesWide, down) - 1)
        {
            makeLines();
        }
        for (uint32_t px = 0; px < width; ++px)
        {
            Sum sum{};
            for (int s = 0; s < samplesWide; ++s)
            {
                add(sum, lines[size_t(std::clamp(top + s, 0, down - 1) % held) * width + px]);
            }
            uint8_t *to = &rgba[(size_t(py) * width + px) * 4u];
            for (size_t i = 0; i < 3u; ++i)
            {
                to[i] = uint8_t(std::lround(sum[3] > 0.0f ? sum[i] / sum[3] : outside[i]));
            }
            to[3] = uint8_t(std::lround(128.0f * sum[3] / float(samplesWide * samplesWide)));
        }
    }
    return rgba;
}

// sampled(), and over it the fine grain of what `at` draws with it when its last
// argument is true: once for each of the picture's pixels, since the grain in
// every sample took several times as long (no block was of one colour).
template <typename At>
std::vector<uint8_t> grained(uint32_t texelsWide, uint32_t texelsHigh, uint32_t scale, const Rgb &outside, bool centred,
                             const At &at, uint32_t larger = 0u)
{
    std::vector<uint8_t> rgba = sampled(texelsWide, texelsHigh, scale, outside, centred,
                                        [&](float x, float y) { return at(x, y, false); }, larger);
    larger = larger ? larger : pictureScale(scale);
    const uint32_t width = texelsWide * larger, height = texelsHigh * larger;
    // The middle of the screen's pixel a picture's pixel holds.
    const auto middle = [&](uint32_t pixel, uint32_t texels) {
        const float x = (float(pixel) + 0.5f) / float(larger) + (centred ? 0.0f : 0.5f / float(scale));
        return std::min(x, float(texels) - 0.01f);
    };
    for (uint32_t py = 0; py < height; ++py)
    {
        for (uint32_t px = 0; px < width; ++px)
        {
            uint8_t *to = &rgba[(size_t(py) * width + px) * 4u];
            const float x = middle(px, texelsWide), y = middle(py, texelsHigh);
            const Drawn plain = to[3] ? Drawn(at(x, y, false)) : Drawn{}, fine = plain ? Drawn(at(x, y, true)) : Drawn{};
            for (size_t c = 0; c < 3u && fine; ++c)
            {
                to[c] = uint8_t(std::lround(std::clamp(float(to[c]) + fine->rgb[c] - plain->rgb[c], 0.0f, 255.0f)));
            }
        }
    }
    return rgba;
}

// A ground with no bend, which holds no line to draw sample by sample: quick
// enough to be made as it is asked for.
bool plainGround(const Ground &ground)
{
    return !ground.left && !ground.right;
}
std::vector<uint8_t> groundPicture(const uint8_t *texels, uint32_t texelsWide, uint32_t texelsHigh, uint32_t scale)
{
    const Smooth mottling(texels, texelsWide, texelsHigh, 1.0f, 1.0f, [](const uint8_t *) { return true; });
    const uint32_t larger = pictureScale(scale), width = texelsWide * larger, height = texelsHigh * larger;
    // The middle of the screen's pixel, as in grained().
    const auto middle = [&](uint32_t pixel) { return (float(pixel) + 0.5f) / float(larger) + 0.5f / float(scale); };
    // groundAt's colours, a row at a time: what a column blends is the same in
    // every row.
    std::vector<Between> across(width), grainAcross(width);
    for (uint32_t px = 0; px < width; ++px)
    {
        across[px] = mottling.column(middle(px));
        grainAcross[px] = boardGrain().column(middle(px));
    }
    std::vector<Smooth::Sum> row;
    std::vector<float> grain;
    std::vector<uint8_t> rgba(size_t(width) * height * 4u);
    uint8_t *to = rgba.data();
    for (uint32_t py = 0; py < height; ++py)
    {
        mottling.row(middle(py), row);
        boardGrain().row(middle(py), grain);
        for (uint32_t px = 0; px < width; ++px, to += 4)
        {
            const Between &m = across[px], &g = grainAcross[px];
            const Smooth::Sum &a = row[m.from], &b = row[m.to];
            const auto blend = [&](size_t k) { return a[k] + (b[k] - a[k]) * m.part; };
            const float weight = 1.0f / blend(4u), fine = (grain[g.from] + (grain[g.to] - grain[g.from]) * g.part) * weight;
            for (size_t c = 0; c < 3u; ++c)
            {
                to[c] = uint8_t(std::min(blend(c) * fine, 255.0f) + 0.5f);
            }
            to[3] = uint8_t(std::min(blend(3u) * weight, 128.0f) + 0.5f);
        }
    }
    return rgba;
}

// The Factory's production plan: its boxes with a thin line, the steps' round
// numbers with the lines and the arrow between them, the materials' rows, the
// gold oval, the frame of the item made, and the green one about OPERATING.
constexpr uint64_t kPlanPalette = 0xF4316CA59C88B748ull, kPlanBoxPalette = 0x71E92346695A617Eull;
struct PlanPiece
{
    uint64_t texels, palette;
    uint32_t width, height;
    enum Kind
    {
        Box,      // its line in the game's own colour, and what is in it
        Fill,     // the light in a box
        Straight, // the game's own texels
        Bend,     // a line's, down and to one side
        Arrow,
        Oval,
        Item,
        Icon,
        Running, // the frame about OPERATING, its light from the upper left
    } kind;
    float left = -kOn, top = 1.0f, right = kOn, bottom = kOn, round = 1.5f;
    bool word = false; // a word in it, Typeface letters' to draw over this
    int icon = -1;     // kFactoryIcons', in it or all of it
};
constexpr PlanPiece kPlanPieces[] = {
    {0x31F3295ED355F0E4ull, kPlanBoxPalette, 4u, 26u, PlanPiece::Box, 1.0f, 1.0f, kOn, 25.0f},
    {0xDAACA966666B1484ull, kPlanBoxPalette, 4u, 26u, PlanPiece::Box, -kOn, 1.0f, 3.0f, 25.0f},
    {0xFAD73F6C69BDFD30ull, kPlanBoxPalette, 4u, 26u, PlanPiece::Straight},
    {0x7B8EBCF70D53B724ull, kPlanBoxPalette, 48u, 26u, PlanPiece::Fill, 0.0f, 2.0f, 48.0f, 24.0f},
    {0x29981417A098FEEAull, kPlanBoxPalette, 128u, 24u, PlanPiece::Box, 1.0f, 1.0f, 127.0f, 23.0f, 1.5f, true},
    {0x4BC766D11A6CA2C2ull, kPlanBoxPalette, 128u, 24u, PlanPiece::Box, 1.0f, 1.0f, 127.0f, 23.0f, 1.5f, true},
    // The materials' kinds.
    {0xD4E75EF905B8CD52ull, kFactoryPalette, 22u, 22u, PlanPiece::Box, 1.0f, 1.0f, 21.0f, 21.0f, 1.5f, false, 1},
    {0xAF41D600E4C68B46ull, kFactoryPalette, 22u, 22u, PlanPiece::Box, 1.0f, 1.0f, 21.0f, 21.0f, 1.5f, false, 2},
    {0x500268EE7B8D8496ull, kFactoryPalette, 22u, 22u, PlanPiece::Box, 1.0f, 1.0f, 21.0f, 21.0f, 1.5f, false, 3},
    {0x14437A0E1A63C885ull, kFactoryPalette, 22u, 22u, PlanPiece::Box, 1.0f, 1.0f, 21.0f, 21.0f, 1.5f, false, 4},
    {0xB68029ECAFECE018ull, kFactoryPalette, 22u, 22u, PlanPiece::Box, 1.0f, 1.0f, 21.0f, 21.0f, 1.5f, false, 5},
    {0xD622505A2E2B2CC0ull, kFactoryPalette, 22u, 22u, PlanPiece::Box, 1.0f, 1.0f, 21.0f, 21.0f, 1.5f, false, 0},
    // The sign in a notice, and the plans not known yet.
    {0x9AFD304C032B73E3ull, kFactoryPalette, 24u, 24u, PlanPiece::Icon, 0.0f, 0.0f, 24.0f, 24.0f, 0.0f, false, 6},
    {0x68F81C216BD4E701ull, kMaterialPalette, 26u, 42u, PlanPiece::Icon, 0.0f, 0.0f, 26.0f, 42.0f, 0.0f, false, 7},
    {0x48C5C09C43A82149ull, kPlanPalette, 14u, 28u, PlanPiece::Box, 1.0f, 1.0f, kOn, 27.0f, 13.0f},
    {0x7E3BCDA1CFA8D534ull, kPlanPalette, 14u, 28u, PlanPiece::Box, -kOn, 1.0f, 13.0f, 27.0f, 13.0f},
    {0x0169F3D64131EDA5ull, kPlanPalette, 8u, 28u, PlanPiece::Straight},
    {0x03A2E4DBAE6C6AD3ull, kPlanPalette, 24u, 24u, PlanPiece::Box, 1.0f, 1.0f, 23.0f, 23.0f, 11.0f},
    {0x199D1D8E309AF8EBull, kPlanPalette, 8u, 8u, PlanPiece::Straight},
    {0x7670CC2F4742F8EBull, kPlanPalette, 8u, 8u, PlanPiece::Straight},
    {0xD0884266E8D3872Dull, kPlanPalette, 8u, 8u, PlanPiece::Straight},
    {0x92233D7FB7A4872Dull, kPlanPalette, 8u, 8u, PlanPiece::Bend, 2.0f, -kOn, kOn, 6.0f},
    {0xF302749559CEF8EBull, kPlanPalette, 8u, 8u, PlanPiece::Bend, -kOn, -kOn, 6.0f, 6.0f},
    {0xC046002FA31FC8A9ull, kPlanPalette, 20u, 14u, PlanPiece::Arrow},
    {0xCE9A48AD7F21A2D7ull, kPlanPalette, 110u, 38u, PlanPiece::Oval, 8.0f, 1.0f, 102.0f, 37.0f, 0.0f, true},
    {0x8DBD925800A7CB76ull, kPlanPalette, 234u, 46u, PlanPiece::Running, 1.0f, 1.0f, 157.0f, 44.0f, 4.5f, true},
    {0xFB939E13D67D6231ull, kMaterialPalette, 50u, 56u, PlanPiece::Item, 1.0f, 1.0f, 49.0f, 55.0f, 3.5f},
};
const PlanPiece *planPiece(uint64_t texels, uint64_t palette, uint32_t width, uint32_t height)
{
    const auto p = std::find_if(std::begin(kPlanPieces), std::end(kPlanPieces), [&](const PlanPiece &d) {
        return d.texels == texels && d.palette == palette && d.width == width && d.height == height;
    });
    return p != std::end(kPlanPieces) ? p : nullptr;
}

const std::vector<Layer> &factoryIcon(int icon)
{
    static const std::vector<Layer> kFactoryIcons[] = {
#include "factory_icons.inc"
    };
    return kFactoryIcons[icon];
}

std::vector<uint8_t> planPicture(const PlanPiece &p, const std::vector<uint8_t> &texels, uint32_t scale, uint32_t larger = 0u)
{
    constexpr Rgb kPlanLine{119, 126, 133}, kPlanFill{60, 67, 76};
    const auto texel = [&](float x, float y) -> Drawn {
        const uint8_t *t = &texels[(size_t(y) * p.width + size_t(x)) * 4u];
        return t[3] < 0x40u ? Drawn{} : Drawn{Rgb{float(t[0]), float(t[1]), float(t[2])}};
    };
    const auto out = [&](float x, float y) { return offBox(x, y, p.left, p.top, p.right, p.bottom, p.round).distance; };
    // The word's columns, by the dark line about it, where `in` it may be.
    float wordFrom = float(p.width), wordTo = 0.0f;
    const auto findWord = [&](const auto &in) {
        for (uint32_t ty = 0; ty < p.height; ++ty)
        {
            for (uint32_t tx = 0; tx < p.width; ++tx)
            {
                const uint8_t *t = &texels[(size_t(ty) * p.width + tx) * 4u];
                if (t[0] < 40u && t[1] < 40u && in(float(tx) + 0.5f, float(ty) + 0.5f))
                {
                    wordFrom = std::min(wordFrom, float(tx));
                    wordTo = std::max(wordTo, float(tx + 1u));
                }
            }
        }
    };
    const auto picture = [&](const auto &at) { return sampled(p.width, p.height, scale, kFrameDark, false, at, larger); };
    const auto icon = [&](float x, float y) -> Drawn {
        const std::vector<Layer> &layers = factoryIcon(p.icon);
        const auto top = std::find_if(layers.rbegin(), layers.rend(), [&](const Layer &l) { return l.holds(x, y); });
        if (top == layers.rend() || top->kind == Layer::Clear)
        {
            return std::nullopt;
        }
        // The shades of the texels clear of the dark line.
        return top->kind != Layer::Blend ? Drawn{top->colour}
                                         : blended(texels, p.width, p.height, x, y, [&](uint32_t tx, uint32_t ty) {
                                               const uint8_t *t = &texels[(size_t(ty) * p.width + tx) * 4u];
                                               return t[3] >= 0x70u && t[1] >= 58u;
                                           });
    };
    if (p.kind == PlanPiece::Icon)
    {
        return picture(icon);
    }
    if (p.kind == PlanPiece::Arrow)
    {
        // Its stem goes on up in the line's.
        constexpr Point kShape[] = {{8.0f, -9.0f}, {12.0f, -9.0f}, {12.0f, 2.0f}, {18.6f, 2.0f}, {18.9f, 4.7f},
                                    {10.0f, 13.2f}, {1.1f, 4.7f}, {1.4f, 2.0f}, {8.0f, 2.0f}};
        return picture([&](float x, float y) -> Drawn {
            const float off = outOf(kShape, std::size(kShape), x, y);
            return off > 0.0f ? Drawn{} : Drawn{off > -1.0f ? kPlanLine : kPlanFill};
        });
    }
    if (p.kind == PlanPiece::Bend)
    {
        return picture([&](float x, float y) -> Drawn {
            const float off = out(x, y), inner = p.left > 0.0f ? x - 5.0f : 3.0f - x;
            return off > 0.0f || (inner > 1.0f && y < 2.0f)          ? Drawn{}
                   : off > -1.0f || (inner > 0.0f && y < 3.0f) ? Drawn{kPlanLine}
                                                                     : Drawn{kPlanFill};
        });
    }
    if (p.kind == PlanPiece::Oval)
    {
        const BoxPiece oval{p.texels, p.palette, p.width, p.height, p.left, p.top, p.right, p.bottom, BoxKind::Oval};
        float up = 0.0f;
        findWord([&](float x, float y) { return ovalDepth(oval, x, y, up) > 4.5f; });
        // On the dark line about the word or beside it: the German one runs
        // over the oval's line.
        const auto nearWord = [&](int x, int y) {
            for (int ty = std::max(y - 1, 0); ty <= std::min(y + 1, int(p.height) - 1); ++ty)
            {
                for (int tx = std::max(x - 1, 0); tx <= std::min(x + 1, int(p.width) - 1); ++tx)
                {
                    const uint8_t *t = &texels[(size_t(ty) * p.width + size_t(tx)) * 4u];
                    if (t[0] < 45u && t[1] < 45u && ovalDepth(oval, float(tx) + 0.5f, float(ty) + 0.5f, up) > 1.3f)
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        return picture([&](float x, float y) -> Drawn {
            const float depth = ovalDepth(oval, x, y, up);
            if (depth < 3.0f)
            {
                return depth < 0.0f                   ? Drawn{}
                       : depth < 1.0f                 ? Drawn{Rgb{19, 19, 19}}
                       : nearWord(int(x), int(y)) ? texel(x, y)
                                                      : Drawn{Rgb{195, 183, 125}};
            }
            // The word's texels as they are, the shade about it smooth.
            return (depth > 4.5f && x >= wordFrom && x < wordTo && y >= 7.0f && y < 29.0f) || nearWord(int(x), int(y))
                       ? texel(x, y)
                       : blended(texels, p.width, p.height, x, y, [&](uint32_t tx, uint32_t ty) {
                             return ovalDepth(oval, float(tx) + 0.5f, float(ty) + 0.5f, up) >= 3.4f;
                         });
        });
    }
    if (p.kind == PlanPiece::Item)
    {
        const BoxPiece frame{p.texels, p.palette, p.width, p.height, p.left, p.top, p.right, p.bottom, BoxKind::Frame, p.round, 4.0f};
        const auto line = [&](float x, float y) { return boxLine(frame, x, y); };
        Guided guided(texels, p.width, p.height, line);
        return picture([&](float x, float y) -> Drawn {
            if (const std::optional<Rgb> at = line(x, y))
            {
                return guided.at(*at, x, y);
            }
            return out(x, y) > 0.0f ? Drawn{} : blended(texels, p.width, p.height, x, y, [&](uint32_t tx, uint32_t ty) {
                return tx >= 5u && tx < p.width - 5u && ty >= 5u && ty < p.height - 5u;
            });
        });
    }
    if (p.kind == PlanPiece::Running)
    {
        // Between two dark lines, three lines along the top and the foot, two
        // down each side, those fading from row to row: the palette's steps smooth.
        constexpr uint32_t kFirst = 7u, kLast = 37u; // the sides' rows clear of the corners
        constexpr float kFade = 4.0f;
        constexpr float kGreen = 3.0f, kGreenIn = 2.0f, kClearIn = 1.5f; // the corners', fitted to the console's
        const auto at = [&](uint32_t x, uint32_t y) {
            const uint8_t *t = &texels[(size_t(y) * p.width + x) * 4u];
            return Rgb{float(t[0]), float(t[1]), float(t[2])};
        };
        const uint32_t leftAt = uint32_t(p.left), rightAt = uint32_t(p.right) - 1u, topAt = uint32_t(p.top),
                       footAt = uint32_t(p.bottom) - 1u, middle = (leftAt + rightAt) / 2u;
        const Rgb dark = at(middle, topAt);
        // From the outside in: the top's lines, the foot's.
        const std::array<std::array<Rgb, 3>, 2> bars{{{at(middle, topAt + 1u), at(middle, topAt + 2u), at(middle, topAt + 3u)},
                                                      {at(middle, footAt - 1u), at(middle, footAt - 2u), at(middle, footAt - 3u)}}};
        const auto side = [&](uint32_t x, float y) {
            Rgb sum{0, 0, 0};
            float weight = 0.0f;
            y = std::clamp(y, float(kFirst) + 0.5f, float(kLast) + 0.5f);
            for (uint32_t ty = kFirst; ty <= kLast; ++ty)
            {
                const float w = std::max(kFade - std::abs(float(ty) + 0.5f - y), 0.0f);
                const Rgb of = at(x, ty);
                for (size_t c = 0; c < 3u; ++c)
                {
                    sum[c] += w * of[c];
                }
                weight += w;
            }
            return Rgb{sum[0] / weight, sum[1] / weight, sum[2] / weight};
        };
        // In from the nearer side and the nearer end; past a round corner, above 0.
        const auto past = [](float a, float b, float round) {
            const float dx = std::max(round - a, 0.0f), dy = std::max(round - b, 0.0f);
            return dx > 0.0f && dy > 0.0f ? std::hypot(dx, dy) - round : -std::min(a, b);
        };
        return picture([&](float x, float y) -> Drawn {
            const bool left = x - p.left < p.right - x, top = y - p.top < p.bottom - y;
            const float a = left ? x - p.left : p.right - x, b = top ? y - p.top : p.bottom - y;
            if (past(a, b, p.round) > 0.0f)
            {
                return std::nullopt;
            }
            const float outer = -past(a - 1.0f, b - 1.0f, kGreen); // in from the green's outer edge
            const float inner = past(a - 3.0f, b - 4.0f, kGreenIn);      // and out from its inner one
            if (outer < 0.0f)
            {
                return dark;
            }
            if (inner <= 0.0f)
            {
                if (past(a - 4.0f, b - 5.0f, kClearIn) > 0.0f)
                {
                    return dark;
                }
                // Under Typeface letters' word, nothing: the console's shadow
                // has a column past the word's box.
                const uint8_t *t = &texels[(size_t(y) * p.width + size_t(x)) * 4u];
                return t[3] && !larger ? Drawn{Ink{Rgb{float(t[0]), float(t[1]), float(t[2])}, std::min(float(t[3]) / 127.0f, 1.0f)}} : std::nullopt;
            }
            // How far across it, and how much of the bar there is to a side's turn.
            const float across = std::min(outer / (outer + inner), 0.999f);
            const float dx = std::max(kGreen + 1.0f - a, 0.0f), dy = std::max(kGreen + 2.0f - b, 0.0f);
            const float up = dx > 0.0f || dy > 0.0f ? dy * dy / (dx * dx + dy * dy) : a < b ? 0.0f : 1.0f;
            const Rgb bar = bars[top ? 0u : 1u][size_t(across * 3.0f)];
            const uint32_t column = across < 0.5f ? 1u : 2u;
            return mixed(side(left ? leftAt + column : rightAt - column, y), bar, up);
        });
    }
    if (p.kind == PlanPiece::Fill)
    {
        return picture([&](float x, float y) -> Drawn {
            return out(x, y) > 0.0f ? Drawn{} : blended(texels, p.width, p.height, x, y, [&](uint32_t, uint32_t ty) {
                return float(ty) >= p.top && float(ty) < p.bottom;
            });
        });
    }
    if (p.kind == PlanPiece::Straight)
    {
        return picture(texel);
    }
    if (p.word)
    {
        findWord([&](float x, float y) { return out(x, y) <= -2.0f; });
    }
    // The line's colour, from the middle of a side.
    const Drawn line = texel(p.left > 0.0f ? p.left + 0.5f : p.right - 0.5f, float(p.height / 2u));
    // And the ground's; by a corner, clear of what is in the box.
    const Drawn ground = texel(p.left > 0.0f ? p.left + 1.5f : p.right - 1.5f,
                               p.palette == kPlanPalette ? float(p.height / 2u) : 3.5f);
    return picture([&](float x, float y) -> Drawn {
        const float off = out(x, y);
        if (p.word && off <= -1.0f && (off > -2.5f || x < wordFrom || x >= wordTo || y < 4.0f))
        {
            // The shade about the word, smooth.
            return blended(texels, p.width, p.height, x, y, [&](uint32_t tx, uint32_t ty) {
                return out(float(tx) + 0.5f, float(ty) + 0.5f) <= -1.4f;
            });
        }
        if (const Drawn at = off <= -1.0f && p.icon >= 0 ? icon(x, y) : std::nullopt)
        {
            return at;
        }
        return off > 0.0f    ? Drawn{}
               : off > -1.0f ? line
               : off > -2.5f || p.icon >= 0 || p.palette == kPlanPalette ? ground
                             : texel(x, y);
    });
}

// Where each table's drawings start.
// The battle's panels and its end's: shapes of one colour or of a shading, laid
// one over another, the colours the game's own. A layer's are of its texels
// alone, blended (`soft`, in texels: past the dither of the palette's shadings).
// The European sheets hold the same shapes in shades of their own: a piece is
// known by its size and its outline, in any language's palette, here in the
// order of kFactoryPalettes, English first.
enum class BattleSheet : uint8_t { Panel, End, Bag, Faces };
constexpr uint64_t kBattlePalettes[][5] = {
    {0x06AF12817D54138Full, 0xA84198C6822B8174ull, 0xF3CB53EEC4376ABAull, 0x388F4B77B19768FEull, 0x46E180FD59A15605ull},
    {0x965318A3D3241704ull, 0xBE226348DE18B79Aull, 0xD779864DCA7E6087ull, 0x689B568F57D0CB47ull, 0x6AC516A3BD3AFB25ull},
    {0xB1A8978B7A105276ull, 0xF7965471BA9413E0ull, 0xE1832B6AA006FBDAull, 0xB5E5CE62C948DADCull, 0x008309413AAADBD0ull},
    {0x65C09A53E5E17FB6ull, 0x65C09A53E5E17FB6ull, 0x65C09A53E5E17FB6ull, 0x65C09A53E5E17FB6ull, 0x65C09A53E5E17FB6ull}, // one for all
};
std::optional<BattleSheet> battleSheet(uint64_t clut)
{
    for (size_t i = 0; i < std::size(kBattlePalettes); ++i)
    {
        if (std::find(std::begin(kBattlePalettes[i]), std::end(kBattlePalettes[i]), clut) != std::end(kBattlePalettes[i]))
        {
            return BattleSheet(i);
        }
    }
    return std::nullopt;
}
struct BattleLayer
{
    float soft;
    std::vector<Point> shape;
    float radius = 0.0f; // a circle's, `shape` its middle alone
    bool fades = false;  // its texels' alpha too, a glow's, not one for all of it
};
float outOf(const BattleLayer &layer, float x, float y)
{
    return layer.radius > 0.0f ? std::hypot(x - layer.shape[0].x, y - layer.shape[0].y) - layer.radius
                               : outOf(layer.shape.data(), layer.shape.size(), x, y);
}
struct BattlePiece
{
    BattleSheet sheet;
    uint32_t width, height;
    std::vector<BattleLayer> layers;
    uint8_t solid = 0x40u;       // the alpha from which a texel counts
    float hole = 0.0f;           // the radius within which a glow's do not
    std::vector<bool> covered{}; // the texels whose middle a layer holds
};

// `from` followed by a circle's part, in degrees, clockwise from the right.
std::vector<Point> withArc(std::vector<Point> from, float x, float y, float radius, float start, float end)
{
    const int parts = std::max(24, int(std::abs(end - start) / 5.0f));
    for (int i = 0; i <= parts; ++i)
    {
        const float turn = (start + (end - start) * float(i) / float(parts)) * 3.14159265f / 180.0f;
        from.push_back({x + radius * std::cos(turn), y + radius * std::sin(turn)});
    }
    return from;
}

BattleLayer disc(float soft, float x, float y, float radius, bool fades = false) { return {soft, {{x, y}}, radius, fades}; }

std::vector<Point> joined(std::vector<Point> from, const std::vector<Point> &more)
{
    from.insert(from.end(), more.begin(), more.end());
    return from;
}

// The money's bag, traced from a drawing Gemini made of the game's; each layer
// lies within the one before, the cord's over them.
const std::vector<Layer> &moneyBag()
{
    static const std::vector<Layer> kBag = laid({
        {{47, 23, 15}, {{7.35f, 30.96f}, {6.88f, 30.88f}, {6.39f, 30.74f}, {5.65f, 30.45f}, {5.15f, 30.19f}, {4.65f,
         29.88f}, {3.7f, 29.17f}, {2.9f, 28.38f}, {2.25f, 27.51f}, {1.97f, 27.04f}, {1.52f, 26.04f}, {1.21f,
         24.96f}, {1.1f, 24.38f}, {1.03f, 23.7f}, {1.0f, 22.73f}, {1.03f, 22.0f}, {1.17f, 20.99f}, {1.29f, 20.44f},
         {1.64f, 19.35f}, {1.86f, 18.8f}, {2.42f, 17.7f}, {3.11f, 16.61f}, {3.51f, 16.07f}, {4.65f, 14.72f}, {6.6f,
         12.75f}, {8.88f, 10.62f}, {8.92f, 10.53f}, {8.99f, 10.11f}, {9.14f, 9.69f}, {8.86f, 9.4f}, {5.66f, 6.46f},
         {5.35f, 6.1f}, {5.1f, 5.62f}, {4.99f, 5.12f}, {5.02f, 4.61f}, {5.09f, 4.36f}, {5.32f, 3.88f}, {5.49f,
         3.65f}, {5.88f, 3.26f}, {6.46f, 2.82f}, {7.35f, 2.23f}, {8.83f, 1.35f}, {9.22f, 1.18f}, {9.76f, 1.05f},
         {15.29f, 1.02f}, {24.02f, 1.04f}, {24.35f, 1.05f}, {24.56f, 1.1f}, {25.1f, 1.33f}, {25.53f, 1.7f}, {25.84f,
         2.18f}, {25.99f, 2.73f}, {25.99f, 3.44f}, {25.92f, 3.87f}, {25.79f, 4.25f}, {24.74f, 6.35f}, {25.27f,
         6.7f}, {25.63f, 7.0f}, {26.1f, 7.47f}, {26.59f, 8.06f}, {27.11f, 8.36f}, {27.38f, 8.61f}, {27.61f, 8.9f},
         {27.78f, 9.23f}, {27.9f, 9.62f}, {27.98f, 10.07f}, {28.01f, 10.78f}, {28.0f, 11.71f}, {27.96f, 11.94f},
         {27.85f, 12.23f}, {27.7f, 12.47f}, {27.38f, 12.76f}, {27.12f, 12.89f}, {26.65f, 13.03f}, {28.16f, 14.43f},
         {29.17f, 15.53f}, {29.58f, 16.06f}, {29.93f, 16.58f}, {30.22f, 17.11f}, {30.46f, 17.64f}, {30.65f, 18.19f},
         {30.8f, 18.76f}, {30.9f, 19.35f}, {30.99f, 20.45f}, {30.99f, 22.27f}, {30.88f, 23.38f}, {30.71f, 24.3f},
         {30.46f, 25.15f}, {30.13f, 25.95f}, {29.72f, 26.69f}, {29.22f, 27.4f}, {28.72f, 27.98f}, {28.16f, 28.53f},
         {27.21f, 29.3f}, {26.13f, 29.99f}, {25.36f, 30.4f}, {24.49f, 30.76f}, {23.84f, 30.93f}, {23.5f, 30.99f},
         {9.34f, 30.99f}}},
        {{93, 58, 44}, {{7.27f, 29.96f}, {6.9f, 29.88f}, {6.15f, 29.61f}, {5.78f, 29.42f}, {5.03f, 28.97f}, {4.32f,
         28.42f}, {4.0f, 28.12f}, {3.69f, 27.79f}, {3.17f, 27.13f}, {2.75f, 26.43f}, {2.58f, 26.07f}, {2.3f, 25.3f},
         {2.2f, 24.89f}, {2.11f, 24.47f}, {2.01f, 23.57f}, {1.99f, 22.61f}, {2.04f, 21.8f}, {2.25f, 20.63f}, {2.63f,
         19.48f}, {3.21f, 18.3f}, {3.62f, 17.61f}, {4.0f, 17.03f}, {4.7f, 16.15f}, {5.9f, 14.82f}, {7.65f, 13.09f},
         {9.48f, 11.41f}, {9.64f, 11.38f}, {10.19f, 11.52f}, {10.58f, 11.58f}, {11.16f, 11.56f}, {11.67f, 11.44f},
         {12.25f, 11.16f}, {12.58f, 11.12f}, {12.94f, 11.21f}, {13.55f, 11.59f}, {14.01f, 11.68f}, {15.49f, 11.67f},
         {15.75f, 11.63f}, {16.34f, 11.46f}, {16.71f, 11.42f}, {16.98f, 11.46f}, {17.8f, 11.67f}, {18.16f, 11.71f},
         {18.68f, 11.7f}, {19.28f, 11.63f}, {20.1f, 11.39f}, {20.57f, 11.15f}, {20.78f, 11.01f}, {21.14f, 10.68f},
         {21.37f, 10.38f}, {21.55f, 10.38f}, {22.6f, 11.1f}, {23.84f, 12.03f}, {25.54f, 13.38f}, {26.34f, 14.05f},
         {27.34f, 14.99f}, {28.16f, 15.83f}, {28.67f, 16.46f}, {29.1f, 17.09f}, {29.44f, 17.74f}, {29.7f, 18.4f},
         {29.87f, 19.07f}, {29.97f, 19.75f}, {30.02f, 21.08f}, {29.99f, 22.42f}, {29.86f, 23.56f}, {29.71f, 24.24f},
         {29.51f, 24.89f}, {29.25f, 25.51f}, {28.94f, 26.09f}, {28.57f, 26.65f}, {28.15f, 27.17f}, {27.67f, 27.67f},
         {27.13f, 28.14f}, {26.53f, 28.59f}, {25.88f, 29.01f}, {25.16f, 29.41f}, {24.5f, 29.72f}, {23.93f, 29.91f},
         {23.43f, 30.0f}, {8.85f, 30.01f}, {7.62f, 30.01f}, {7.27f, 29.96f}, {16.74f, 26.94f}, {18.86f, 26.74f},
         {20.91f, 26.41f}, {22.75f, 25.98f}, {23.88f, 25.6f}, {23.87f, 25.49f}, {23.8f, 25.38f}, {21.61f, 23.08f},
         {21.51f, 23.03f}, {21.42f, 23.02f}, {21.08f, 23.57f}, {20.81f, 23.89f}, {20.63f, 24.06f}, {20.35f, 24.26f},
         {20.08f, 24.38f}, {19.65f, 24.52f}, {18.43f, 24.76f}, {17.28f, 24.9f}, {16.32f, 24.98f}, {14.31f, 24.99f},
         {13.47f, 24.94f}, {12.59f, 24.82f}, {12.08f, 24.67f}, {12.01f, 24.61f}, {11.98f, 24.53f}, {12.04f, 24.36f},
         {12.24f, 24.11f}, {13.08f, 23.41f}, {14.49f, 22.45f}, {16.15f, 21.42f}, {16.32f, 21.41f}, {18.35f, 22.97f},
         {18.49f, 23.03f}, {18.72f, 22.96f}, {18.91f, 22.73f}, {19.09f, 22.45f}, {19.11f, 22.3f}, {19.05f, 22.17f},
         {18.88f, 21.99f}, {17.34f, 20.8f}, {17.34f, 20.62f}, {18.64f, 19.69f}, {19.89f, 18.72f}, {21.11f, 17.7f},
         {22.7f, 16.31f}, {22.93f, 16.18f}, {23.61f, 15.97f}, {23.79f, 15.87f}, {23.92f, 15.72f}, {24.01f, 15.55f},
         {24.04f, 15.37f}, {23.99f, 15.21f}, {23.87f, 15.13f}, {23.66f, 15.04f}, {22.41f, 14.7f}, {21.03f, 14.42f},
         {20.08f, 14.26f}, {19.1f, 14.14f}, {17.57f, 14.01f}, {15.83f, 14.0f}, {15.1f, 14.01f}, {14.18f, 14.08f},
         {12.88f, 14.23f}, {12.05f, 14.37f}, {11.25f, 14.53f}, {10.09f, 14.82f}, {8.55f, 15.35f}, {8.54f, 15.49f},
         {10.2f, 17.12f}, {10.85f, 17.68f}, {11.14f, 17.88f}, {11.36f, 17.96f}, {11.53f, 17.95f}, {11.65f, 17.87f},
         {12.05f, 17.18f}, {12.43f, 16.76f}, {12.94f, 16.46f}, {13.65f, 16.24f}, {14.87f, 16.04f}, {16.16f, 15.98f},
         {17.76f, 16.01f}, {19.04f, 16.14f}, {19.18f, 16.18f}, {19.19f, 16.31f}, {19.12f, 16.41f}, {18.71f, 16.85f},
         {18.04f, 17.47f}, {16.97f, 18.31f}, {15.52f, 19.28f}, {15.39f, 19.29f}, {13.76f, 18.04f}, {13.54f, 18.0f},
         {13.38f, 18.06f}, {13.03f, 18.49f}, {13.0f, 18.6f}, {13.02f, 18.8f}, {13.17f, 18.96f}, {14.35f, 19.89f},
         {14.36f, 20.07f}, {11.08f, 22.26f}, {8.88f, 23.77f}, {8.1f, 24.14f}, {8.01f, 24.22f}, {7.96f, 24.33f},
         {7.95f, 24.55f}, {8.02f, 24.91f}, {8.22f, 25.28f}, {8.42f, 25.5f}, {8.68f, 25.7f}, {9.0f, 25.9f}, {9.57f,
         26.15f}, {10.01f, 26.3f}, {10.49f, 26.44f}, {11.57f, 26.67f}, {13.4f, 26.91f}, {15.38f, 26.98f}, {16.74f,
         26.94f}, {7.27f, 29.96f}, {17.13f, 9.95f}, {17.02f, 9.91f}, {16.99f, 9.77f}, {16.54f, 6.23f}, {16.48f,
         6.13f}, {16.39f, 6.05f}, {16.21f, 6.04f}, {16.13f, 6.07f}, {16.02f, 6.2f}, {16.0f, 6.35f}, {16.37f, 9.48f},
         {16.38f, 9.77f}, {15.89f, 9.73f}, {14.73f, 9.22f}, {14.33f, 9.13f}, {14.0f, 9.17f}, {13.72f, 9.26f},
         {13.42f, 9.41f}, {12.88f, 9.74f}, {12.58f, 9.87f}, {12.27f, 9.91f}, {11.9f, 9.89f}, {11.34f, 9.73f},
         {10.12f, 9.22f}, {6.52f, 5.96f}, {6.15f, 5.56f}, {6.02f, 5.27f}, {5.98f, 4.89f}, {6.02f, 4.69f}, {6.09f,
         4.5f}, {6.26f, 4.24f}, {6.43f, 4.06f}, {7.14f, 3.54f}, {8.97f, 2.38f}, {9.41f, 2.16f}, {9.79f, 2.04f},
         {11.76f, 2.0f}, {24.18f, 2.01f}, {24.56f, 2.14f}, {24.81f, 2.35f}, {24.9f, 2.49f}, {25.0f, 2.74f}, {25.03f,
         3.12f}, {24.98f, 3.57f}, {24.89f, 3.85f}, {24.57f, 4.52f}, {23.97f, 5.67f}, {23.62f, 6.28f}, {23.08f,
         6.36f}, {22.71f, 6.45f}, {22.35f, 6.59f}, {21.64f, 6.95f}, {21.0f, 7.43f}, {20.46f, 7.99f}, {20.05f,
         8.61f}, {19.85f, 9.04f}, {19.35f, 9.15f}, {18.76f, 9.41f}, {18.64f, 9.41f}, {18.64f, 9.3f}, {18.92f,
         7.06f}, {18.89f, 6.93f}, {18.76f, 6.81f}, {18.58f, 6.79f}, {18.47f, 6.83f}, {18.39f, 6.93f}, {18.35f,
         7.08f}, {17.99f, 9.75f}, {17.84f, 9.86f}, {17.64f, 9.93f}, {17.34f, 9.97f}, {17.13f, 9.95f}, {7.27f,
         29.96f}, {9.91f, 5.79f}, {11.46f, 5.09f}, {11.75f, 5.02f}, {12.43f, 4.94f}, {12.77f, 4.84f}, {14.47f,
         4.02f}, {21.78f, 3.98f}, {22.39f, 3.84f}, {22.78f, 3.66f}, {23.03f, 3.47f}, {23.06f, 3.22f}, {22.84f,
         3.06f}, {22.39f, 3.02f}, {12.03f, 3.02f}, {11.08f, 3.03f}, {10.49f, 3.1f}, {9.89f, 3.29f}, {9.43f, 3.6f},
         {9.1f, 4.01f}, {8.91f, 4.5f}, {8.87f, 4.86f}, {8.88f, 5.08f}, {8.96f, 5.37f}, {9.1f, 5.61f}, {9.3f, 5.79f},
         {9.5f, 5.89f}, {9.63f, 5.88f}, {9.91f, 5.79f}, {7.27f, 29.96f}}},
        {{110, 73, 54}, {{7.01f, 29.9f}, {6.67f, 29.8f}, {5.96f, 29.51f}, {5.6f, 29.33f}, {4.91f, 28.88f}, {4.25f,
         28.35f}, {3.94f, 28.06f}, {3.39f, 27.43f}, {3.05f, 26.94f}, {2.75f, 26.42f}, {2.5f, 25.87f}, {2.3f,
         25.29f}, {2.15f, 24.68f}, {2.01f, 23.56f}, {1.98f, 22.63f}, {2.0f, 22.18f}, {2.11f, 21.3f}, {2.2f, 20.87f},
         {2.44f, 20.01f}, {2.6f, 19.59f}, {2.99f, 18.73f}, {3.44f, 17.9f}, {3.77f, 17.38f}, {4.53f, 16.35f}, {5.44f,
         15.31f}, {7.51f, 13.23f}, {8.11f, 12.67f}, {8.47f, 12.39f}, {8.83f, 12.34f}, {9.83f, 12.04f}, {10.26f,
         12.0f}, {11.69f, 11.97f}, {11.85f, 11.83f}, {11.93f, 11.69f}, {11.98f, 11.52f}, {11.99f, 11.28f}, {12.23f,
         11.17f}, {12.53f, 11.13f}, {12.83f, 11.17f}, {13.04f, 11.26f}, {12.98f, 11.79f}, {13.05f, 11.93f}, {13.14f,
         11.97f}, {19.19f, 11.98f}, {21.61f, 11.91f}, {22.49f, 11.98f}, {23.31f, 12.13f}, {24.38f, 12.46f}, {26.08f,
         13.84f}, {27.18f, 14.84f}, {28.08f, 15.75f}, {28.75f, 16.57f}, {29.15f, 17.2f}, {29.48f, 17.83f}, {29.72f,
         18.47f}, {29.88f, 19.14f}, {29.97f, 19.83f}, {30.02f, 21.09f}, {29.98f, 22.53f}, {29.91f, 23.25f}, {29.71f,
         24.25f}, {29.4f, 25.17f}, {29.2f, 25.6f}, {28.73f, 26.42f}, {28.14f, 27.18f}, {27.79f, 27.54f}, {27.15f,
         28.11f}, {26.55f, 28.56f}, {25.59f, 29.17f}, {24.63f, 29.65f}, {24.04f, 29.88f}, {23.6f, 29.99f}, {8.18f,
         29.99f}, {7.41f, 29.98f}, {7.01f, 29.9f}, {17.23f, 26.92f}, {19.07f, 26.72f}, {20.82f, 26.44f}, {22.42f,
         26.07f}, {23.38f, 25.78f}, {23.88f, 25.59f}, {23.89f, 25.49f}, {23.78f, 25.36f}, {21.55f, 23.02f}, {21.41f,
         23.03f}, {21.09f, 23.54f}, {20.84f, 23.86f}, {20.57f, 24.11f}, {20.28f, 24.29f}, {19.9f, 24.44f}, {19.37f,
         24.58f}, {17.98f, 24.82f}, {16.19f, 24.98f}, {14.72f, 24.99f}, {13.8f, 24.96f}, {12.94f, 24.87f}, {12.21f,
         24.72f}, {12.06f, 24.65f}, {12.01f, 24.6f}, {12.0f, 24.46f}, {12.05f, 24.34f}, {12.23f, 24.12f}, {12.54f,
         23.85f}, {13.49f, 23.13f}, {15.36f, 21.9f}, {15.95f, 21.54f}, {16.21f, 21.42f}, {16.31f, 21.41f}, {18.35f,
         22.98f}, {18.53f, 23.03f}, {18.71f, 22.97f}, {19.09f, 22.47f}, {19.11f, 22.31f}, {19.06f, 22.16f}, {17.34f,
         20.79f}, {17.34f, 20.63f}, {18.52f, 19.79f}, {19.7f, 18.88f}, {20.91f, 17.88f}, {22.7f, 16.32f}, {22.94f,
         16.18f}, {23.59f, 15.99f}, {23.79f, 15.88f}, {23.93f, 15.73f}, {24.01f, 15.57f}, {24.04f, 15.36f}, {24.0f,
         15.23f}, {23.93f, 15.16f}, {23.74f, 15.06f}, {22.68f, 14.77f}, {21.63f, 14.53f}, {20.21f, 14.28f}, {19.16f,
         14.14f}, {17.65f, 14.01f}, {15.8f, 14.0f}, {15.02f, 14.01f}, {13.83f, 14.12f}, {12.68f, 14.26f}, {11.59f,
         14.45f}, {10.08f, 14.81f}, {9.18f, 15.1f}, {8.53f, 15.35f}, {8.53f, 15.5f}, {10.32f, 17.24f}, {11.01f,
         17.8f}, {11.21f, 17.92f}, {11.38f, 17.96f}, {11.53f, 17.95f}, {11.65f, 17.88f}, {12.05f, 17.17f}, {12.21f,
         16.97f}, {12.48f, 16.72f}, {12.8f, 16.53f}, {13.12f, 16.4f}, {13.91f, 16.19f}, {14.87f, 16.05f}, {16.54f,
         15.97f}, {17.77f, 16.02f}, {19.19f, 16.16f}, {19.18f, 16.31f}, {19.06f, 16.48f}, {18.56f, 16.99f}, {17.91f,
         17.58f}, {16.84f, 18.4f}, {15.56f, 19.26f}, {15.34f, 19.25f}, {13.75f, 18.03f}, {13.54f, 18.0f}, {13.39f,
         18.05f}, {13.02f, 18.51f}, {12.99f, 18.63f}, {13.01f, 18.79f}, {13.2f, 18.99f}, {14.34f, 19.89f}, {14.34f,
         20.08f}, {11.13f, 22.22f}, {8.89f, 23.77f}, {8.64f, 23.91f}, {8.11f, 24.12f}, {8.02f, 24.2f}, {7.96f,
         24.34f}, {7.96f, 24.66f}, {8.07f, 25.05f}, {8.24f, 25.31f}, {8.48f, 25.56f}, {8.84f, 25.81f}, {9.15f,
         25.98f}, {9.51f, 26.13f}, {10.36f, 26.41f}, {11.9f, 26.74f}, {13.72f, 26.94f}, {15.5f, 26.98f}, {17.23f,
         26.92f}, {7.01f, 29.9f}, {17.11f, 9.94f}, {17.03f, 9.9f}, {17.0f, 9.75f}, {16.56f, 6.3f}, {16.51f, 6.15f},
         {16.38f, 6.05f}, {16.18f, 6.04f}, {16.02f, 6.18f}, {15.99f, 6.31f}, {16.03f, 6.74f}, {16.01f, 6.88f},
         {15.76f, 7.26f}, {15.06f, 8.14f}, {14.86f, 8.46f}, {14.75f, 8.72f}, {14.71f, 9.15f}, {14.15f, 9.15f},
         {13.87f, 9.19f}, {13.59f, 9.3f}, {12.93f, 9.71f}, {12.62f, 9.85f}, {12.3f, 9.9f}, {11.86f, 9.88f}, {11.35f,
         9.73f}, {10.09f, 9.21f}, {6.51f, 5.94f}, {6.2f, 5.62f}, {6.02f, 5.28f}, {5.98f, 4.89f}, {6.09f, 4.51f},
         {6.27f, 4.23f}, {6.46f, 4.04f}, {7.16f, 3.53f}, {9.06f, 2.33f}, {9.43f, 2.15f}, {9.81f, 2.04f}, {11.56f,
         2.0f}, {22.13f, 2.01f}, {24.14f, 2.03f}, {24.46f, 2.1f}, {24.78f, 2.32f}, {24.97f, 2.66f}, {25.03f, 3.12f},
         {24.98f, 3.54f}, {24.89f, 3.78f}, {24.73f, 3.89f}, {24.73f, 4.17f}, {24.49f, 4.63f}, {24.4f, 4.68f},
         {24.14f, 4.69f}, {24.17f, 5.0f}, {24.15f, 5.27f}, {24.07f, 5.37f}, {23.86f, 5.83f}, {23.64f, 5.86f},
         {23.59f, 5.96f}, {23.59f, 6.28f}, {23.16f, 6.34f}, {22.5f, 6.49f}, {21.73f, 6.89f}, {21.34f, 7.14f},
         {20.97f, 7.44f}, {20.64f, 7.77f}, {20.22f, 8.3f}, {19.86f, 9.01f}, {19.66f, 9.07f}, {19.28f, 9.07f},
         {19.19f, 9.02f}, {19.11f, 8.9f}, {18.98f, 8.52f}, {18.85f, 7.9f}, {18.91f, 7.15f}, {18.9f, 6.95f}, {18.85f,
         6.87f}, {18.75f, 6.8f}, {18.61f, 6.78f}, {18.49f, 6.81f}, {18.4f, 6.9f}, {18.34f, 7.12f}, {17.97f, 9.77f},
         {17.56f, 9.93f}, {17.3f, 9.96f}, {17.11f, 9.94f}, {7.01f, 29.9f}, {9.85f, 5.83f}, {11.41f, 5.12f}, {11.73f,
         5.03f}, {12.38f, 4.96f}, {12.63f, 4.9f}, {14.15f, 4.21f}, {14.71f, 4.03f}, {15.33f, 4.0f}, {20.31f, 4.0f},
         {21.98f, 3.96f}, {22.43f, 3.84f}, {22.88f, 3.6f}, {23.06f, 3.45f}, {23.07f, 3.25f}, {23.0f, 3.13f},
         {22.84f, 3.05f}, {22.31f, 3.0f}, {11.94f, 3.01f}, {10.93f, 3.03f}, {10.56f, 3.07f}, {10.01f, 3.22f},
         {9.81f, 3.32f}, {9.45f, 3.57f}, {9.17f, 3.88f}, {9.06f, 4.05f}, {8.91f, 4.44f}, {8.87f, 4.64f}, {8.86f,
         5.03f}, {8.92f, 5.32f}, {9.01f, 5.5f}, {9.2f, 5.72f}, {9.39f, 5.86f}, {9.6f, 5.89f}, {9.85f, 5.83f},
         {7.01f, 29.9f}}},
        {{141, 94, 70}, {{7.0f, 29.89f}, {6.61f, 29.78f}, {5.84f, 29.45f}, {5.46f, 29.24f}, {4.71f, 28.73f}, {4.02f,
         28.13f}, {3.7f, 27.8f}, {3.15f, 27.1f}, {2.82f, 26.55f}, {2.54f, 25.97f}, {2.24f, 25.04f}, {2.1f, 24.35f},
         {2.02f, 23.62f}, {2.0f, 22.3f}, {2.1f, 21.41f}, {2.18f, 20.97f}, {2.42f, 20.1f}, {2.57f, 19.67f}, {2.96f,
         18.79f}, {3.64f, 17.59f}, {4.06f, 16.97f}, {4.56f, 16.32f}, {5.47f, 15.28f}, {7.07f, 13.66f}, {7.97f,
         12.8f}, {8.21f, 12.61f}, {9.15f, 12.24f}, {9.94f, 12.03f}, {11.7f, 11.97f}, {11.84f, 11.84f}, {11.95f,
         11.68f}, {12.0f, 11.29f}, {12.22f, 11.18f}, {12.52f, 11.13f}, {12.8f, 11.17f}, {13.02f, 11.26f}, {12.98f,
         11.78f}, {13.03f, 11.92f}, {13.12f, 11.97f}, {19.33f, 11.98f}, {21.59f, 11.91f}, {22.3f, 11.96f}, {23.13f,
         12.1f}, {23.82f, 12.28f}, {24.4f, 12.49f}, {25.61f, 13.44f}, {27.02f, 14.69f}, {27.98f, 15.64f}, {28.68f,
         16.49f}, {29.12f, 17.14f}, {29.46f, 17.8f}, {29.71f, 18.46f}, {29.88f, 19.15f}, {29.97f, 19.87f}, {30.02f,
         21.63f}, {29.99f, 22.42f}, {29.91f, 23.15f}, {29.8f, 23.83f}, {29.64f, 24.46f}, {29.44f, 25.06f}, {29.2f,
         25.62f}, {28.9f, 26.15f}, {28.56f, 26.65f}, {28.17f, 27.13f}, {27.73f, 27.59f}, {27.13f, 28.12f}, {26.45f,
         28.63f}, {25.74f, 29.09f}, {24.67f, 29.64f}, {24.02f, 29.88f}, {23.55f, 29.99f}, {8.2f, 29.99f}, {7.42f,
         29.98f}, {7.0f, 29.89f}, {17.17f, 26.92f}, {19.06f, 26.73f}, {20.85f, 26.43f}, {22.45f, 26.06f}, {23.9f,
         25.6f}, {23.88f, 25.48f}, {23.75f, 25.32f}, {21.56f, 23.02f}, {21.41f, 23.03f}, {21.07f, 23.57f}, {20.86f,
         23.83f}, {20.65f, 24.05f}, {20.28f, 24.29f}, {19.99f, 24.41f}, {19.54f, 24.54f}, {18.11f, 24.8f}, {16.88f,
         24.93f}, {16.02f, 24.98f}, {14.8f, 24.99f}, {13.51f, 24.93f}, {12.56f, 24.8f}, {12.1f, 24.67f}, {12.0f,
         24.62f}, {12.01f, 24.46f}, {12.06f, 24.34f}, {12.55f, 23.83f}, {13.38f, 23.2f}, {15.07f, 22.09f}, {16.19f,
         21.42f}, {16.31f, 21.41f}, {18.31f, 22.96f}, {18.49f, 23.02f}, {18.7f, 22.98f}, {19.08f, 22.49f}, {19.11f,
         22.37f}, {19.08f, 22.2f}, {18.86f, 21.97f}, {17.34f, 20.79f}, {17.34f, 20.63f}, {18.6f, 19.72f}, {19.89f,
         18.73f}, {20.99f, 17.82f}, {22.66f, 16.35f}, {22.97f, 16.17f}, {23.56f, 16.0f}, {23.78f, 15.89f}, {23.91f,
         15.75f}, {24.01f, 15.56f}, {24.04f, 15.37f}, {23.99f, 15.21f}, {23.91f, 15.14f}, {23.72f, 15.05f}, {22.88f,
         14.81f}, {21.73f, 14.55f}, {20.47f, 14.31f}, {18.43f, 14.07f}, {16.39f, 13.98f}, {14.37f, 14.06f}, {13.03f,
         14.2f}, {12.27f, 14.32f}, {10.37f, 14.74f}, {9.34f, 15.04f}, {8.53f, 15.35f}, {8.52f, 15.49f}, {10.37f,
         17.28f}, {10.99f, 17.8f}, {11.21f, 17.92f}, {11.34f, 17.96f}, {11.55f, 17.95f}, {11.64f, 17.9f}, {12.15f,
         17.04f}, {12.5f, 16.7f}, {13.07f, 16.42f}, {13.76f, 16.22f}, {14.93f, 16.04f}, {16.31f, 15.97f}, {17.86f,
         16.03f}, {19.19f, 16.17f}, {19.18f, 16.32f}, {19.08f, 16.45f}, {18.51f, 17.03f}, {18.07f, 17.43f}, {17.02f,
         18.26f}, {15.57f, 19.27f}, {15.4f, 19.27f}, {15.33f, 19.23f}, {13.72f, 18.02f}, {13.55f, 17.98f}, {13.39f,
         18.05f}, {13.03f, 18.48f}, {12.99f, 18.63f}, {13.01f, 18.78f}, {13.19f, 18.98f}, {14.34f, 19.89f}, {14.34f,
         20.07f}, {10.89f, 22.38f}, {8.88f, 23.77f}, {8.66f, 23.89f}, {8.12f, 24.11f}, {8.0f, 24.22f}, {7.95f,
         24.35f}, {7.97f, 24.76f}, {8.06f, 25.02f}, {8.2f, 25.27f}, {8.54f, 25.6f}, {8.83f, 25.81f}, {9.29f,
         26.04f}, {10.35f, 26.41f}, {11.2f, 26.61f}, {12.16f, 26.77f}, {13.75f, 26.94f}, {15.5f, 26.98f}, {17.17f,
         26.92f}, {7.0f, 29.89f}, {17.12f, 9.93f}, {17.03f, 9.89f}, {17.02f, 9.85f}, {16.55f, 6.26f}, {16.5f,
         6.14f}, {16.38f, 6.04f}, {16.19f, 6.03f}, {16.1f, 6.08f}, {16.01f, 6.18f}, {15.99f, 6.31f}, {16.02f,
         6.75f}, {15.99f, 6.91f}, {14.89f, 8.39f}, {14.74f, 8.73f}, {14.69f, 9.14f}, {14.18f, 9.14f}, {13.88f,
         9.19f}, {13.49f, 9.35f}, {12.87f, 9.74f}, {12.65f, 9.84f}, {12.35f, 9.89f}, {11.91f, 9.89f}, {11.39f,
         9.74f}, {10.1f, 9.21f}, {6.45f, 5.88f}, {6.25f, 5.69f}, {6.11f, 5.48f}, {6.0f, 5.19f}, {5.98f, 4.9f},
         {6.05f, 4.6f}, {6.12f, 4.46f}, {6.46f, 4.04f}, {7.41f, 3.37f}, {9.09f, 2.32f}, {9.47f, 2.14f}, {9.82f,
         2.04f}, {14.43f, 2.0f}, {22.71f, 2.02f}, {22.88f, 2.12f}, {23.01f, 2.27f}, {23.07f, 2.44f}, {23.06f,
         2.61f}, {22.93f, 2.84f}, {22.66f, 2.99f}, {14.63f, 2.97f}, {10.62f, 3.0f}, {9.8f, 3.07f}, {9.12f, 3.32f},
         {8.8f, 3.51f}, {8.54f, 3.74f}, {8.24f, 4.17f}, {7.96f, 4.93f}, {7.86f, 5.08f}, {7.67f, 5.09f}, {7.53f,
         5.05f}, {7.17f, 4.77f}, {7.08f, 4.77f}, {7.02f, 4.83f}, {7.02f, 5.32f}, {7.12f, 5.51f}, {7.31f, 5.7f},
         {7.56f, 5.85f}, {7.81f, 5.92f}, {8.67f, 6.0f}, {9.26f, 5.96f}, {9.84f, 5.84f}, {11.41f, 5.12f}, {11.71f,
         5.04f}, {12.35f, 4.97f}, {12.61f, 4.91f}, {14.24f, 4.17f}, {14.76f, 4.02f}, {15.54f, 4.0f}, {16.05f,
         4.04f}, {16.44f, 4.2f}, {17.04f, 4.62f}, {17.26f, 4.74f}, {17.46f, 4.79f}, {17.78f, 4.81f}, {17.99f,
         4.79f}, {18.2f, 4.72f}, {19.1f, 4.19f}, {19.49f, 4.0f}, {22.06f, 3.96f}, {22.49f, 3.81f}, {22.88f, 3.6f},
         {23.28f, 3.29f}, {23.77f, 2.83f}, {23.91f, 2.65f}, {23.95f, 2.53f}, {23.91f, 2.01f}, {24.3f, 2.05f},
         {24.55f, 2.15f}, {24.82f, 2.36f}, {24.91f, 2.5f}, {24.98f, 2.72f}, {25.02f, 3.25f}, {24.96f, 3.62f},
         {24.89f, 3.77f}, {24.31f, 4.17f}, {23.65f, 4.77f}, {23.15f, 5.33f}, {22.13f, 6.65f}, {21.23f, 7.22f},
         {20.66f, 7.74f}, {20.2f, 8.32f}, {19.83f, 9.04f}, {19.33f, 9.08f}, {19.21f, 9.02f}, {19.14f, 8.93f},
         {19.02f, 8.63f}, {18.87f, 7.95f}, {18.86f, 7.71f}, {18.92f, 6.99f}, {18.84f, 6.85f}, {18.72f, 6.79f},
         {18.58f, 6.78f}, {18.45f, 6.84f}, {18.38f, 6.93f}, {18.34f, 7.09f}, {17.97f, 9.75f}, {17.81f, 9.85f},
         {17.58f, 9.93f}, {17.32f, 9.95f}, {17.12f, 9.93f}, {7.0f, 29.89f}}},
        {{167, 118, 84}, {{7.05f, 29.9f}, {6.66f, 29.79f}, {5.86f, 29.46f}, {5.47f, 29.24f}, {4.71f, 28.72f}, {4.0f,
         28.11f}, {3.68f, 27.77f}, {3.12f, 27.04f}, {2.7f, 26.32f}, {2.49f, 25.82f}, {2.31f, 25.29f}, {2.17f,
         24.72f}, {2.07f, 24.1f}, {2.01f, 23.48f}, {2.03f, 22.01f}, {2.13f, 21.23f}, {2.24f, 20.74f}, {2.54f,
         19.76f}, {2.95f, 18.79f}, {3.21f, 18.31f}, {3.8f, 17.34f}, {4.51f, 16.38f}, {5.39f, 15.37f}, {7.09f,
         13.65f}, {8.2f, 12.62f}, {9.09f, 12.27f}, {9.92f, 12.04f}, {10.31f, 12.0f}, {11.94f, 11.97f}, {12.02f,
         11.28f}, {12.25f, 11.18f}, {12.48f, 11.14f}, {12.78f, 11.17f}, {12.99f, 11.26f}, {12.96f, 11.75f}, {13.04f,
         11.96f}, {17.62f, 11.99f}, {20.05f, 11.96f}, {21.63f, 11.91f}, {22.44f, 11.99f}, {23.26f, 12.14f}, {24.08f,
         12.37f}, {24.43f, 12.51f}, {26.22f, 13.96f}, {27.43f, 15.09f}, {28.19f, 15.88f}, {28.84f, 16.7f}, {29.21f,
         17.3f}, {29.51f, 17.92f}, {29.82f, 18.88f}, {29.94f, 19.55f}, {30.01f, 20.73f}, {30.0f, 22.24f}, {29.94f,
         22.93f}, {29.85f, 23.57f}, {29.72f, 24.17f}, {29.55f, 24.74f}, {29.35f, 25.27f}, {29.11f, 25.78f}, {28.82f,
         26.26f}, {28.5f, 26.72f}, {28.14f, 27.17f}, {27.68f, 27.64f}, {27.16f, 28.1f}, {26.27f, 28.75f}, {25.64f,
         29.14f}, {24.65f, 29.64f}, {23.89f, 29.92f}, {23.42f, 29.99f}, {22.73f, 30.01f}, {22.74f, 29.86f}, {22.77f,
         29.82f}, {23.94f, 29.26f}, {24.97f, 28.69f}, {26.04f, 28.01f}, {26.73f, 27.5f}, {27.57f, 26.72f}, {28.01f,
         26.2f}, {28.35f, 25.67f}, {28.69f, 24.91f}, {28.91f, 24.02f}, {28.99f, 23.2f}, {29.01f, 21.15f}, {28.98f,
         20.5f}, {28.93f, 20.2f}, {28.78f, 19.77f}, {28.63f, 19.46f}, {28.46f, 19.17f}, {28.15f, 18.77f}, {27.92f,
         18.54f}, {27.55f, 18.26f}, {27.25f, 18.1f}, {27.04f, 18.06f}, {27.02f, 18.62f}, {26.92f, 19.18f}, {26.72f,
         19.71f}, {26.58f, 19.96f}, {26.21f, 20.44f}, {25.74f, 20.9f}, {24.73f, 21.64f}, {24.25f, 22.05f}, {23.92f,
         22.44f}, {23.77f, 22.7f}, {23.68f, 22.97f}, {23.64f, 23.41f}, {23.79f, 23.82f}, {24.14f, 24.23f}, {25.02f,
         24.9f}, {25.22f, 25.08f}, {25.29f, 25.19f}, {25.34f, 25.36f}, {25.34f, 25.52f}, {25.26f, 25.71f}, {25.04f,
         25.98f}, {24.71f, 26.28f}, {24.4f, 26.5f}, {23.67f, 26.91f}, {23.26f, 27.1f}, {22.36f, 27.43f}, {21.37f,
         27.7f}, {20.86f, 27.8f}, {19.79f, 27.95f}, {18.98f, 27.99f}, {12.64f, 27.99f}, {11.42f, 27.95f}, {10.29f,
         27.71f}, {9.62f, 27.48f}, {9.18f, 27.27f}, {7.49f, 26.27f}, {5.82f, 25.46f}, {5.14f, 25.05f}, {4.7f,
         24.7f}, {4.17f, 24.17f}, {3.55f, 23.37f}, {3.15f, 22.65f}, {3.01f, 22.65f}, {3.05f, 23.83f}, {3.15f,
         24.4f}, {3.29f, 24.94f}, {3.63f, 25.78f}, {3.88f, 26.23f}, {4.17f, 26.66f}, {4.49f, 27.07f}, {5.26f,
         27.84f}, {6.19f, 28.54f}, {7.29f, 29.17f}, {7.9f, 29.46f}, {8.81f, 29.83f}, {8.81f, 30.0f}, {7.59f,
         29.99f}, {7.05f, 29.9f}, {17.36f, 26.91f}, {19.19f, 26.71f}, {20.91f, 26.43f}, {22.48f, 26.06f}, {23.42f,
         25.77f}, {23.88f, 25.6f}, {23.89f, 25.49f}, {23.77f, 25.33f}, {21.53f, 23.02f}, {21.41f, 23.03f}, {20.9f,
         23.79f}, {20.64f, 24.05f}, {20.37f, 24.24f}, {20.1f, 24.36f}, {19.64f, 24.51f}, {18.36f, 24.76f}, {17.18f,
         24.9f}, {16.21f, 24.97f}, {14.81f, 24.99f}, {13.87f, 24.96f}, {12.95f, 24.87f}, {12.28f, 24.73f}, {12.02f,
         24.61f}, {12.0f, 24.5f}, {12.04f, 24.37f}, {12.44f, 23.94f}, {13.4f, 23.19f}, {14.99f, 22.14f}, {16.19f,
         21.42f}, {16.28f, 21.42f}, {16.42f, 21.51f}, {18.34f, 22.98f}, {18.53f, 23.02f}, {18.7f, 22.98f}, {19.09f,
         22.48f}, {19.11f, 22.32f}, {19.07f, 22.17f}, {18.88f, 21.99f}, {17.35f, 20.8f}, {17.37f, 20.61f}, {18.65f,
         19.69f}, {19.8f, 18.81f}, {21.09f, 17.74f}, {22.71f, 16.31f}, {22.95f, 16.18f}, {23.58f, 16.0f}, {23.77f,
         15.89f}, {23.92f, 15.75f}, {24.01f, 15.58f}, {24.04f, 15.36f}, {24.01f, 15.22f}, {23.94f, 15.15f}, {23.73f,
         15.05f}, {22.85f, 14.8f}, {21.81f, 14.56f}, {20.75f, 14.36f}, {19.68f, 14.2f}, {18.59f, 14.08f}, {17.49f,
         14.01f}, {16.22f, 13.98f}, {15.5f, 13.99f}, {14.05f, 14.09f}, {13.33f, 14.17f}, {11.91f, 14.39f}, {10.57f,
         14.68f}, {9.94f, 14.85f}, {8.52f, 15.35f}, {8.52f, 15.5f}, {10.43f, 17.34f}, {11.05f, 17.83f}, {11.25f,
         17.93f}, {11.42f, 17.97f}, {11.57f, 17.94f}, {11.67f, 17.86f}, {12.09f, 17.12f}, {12.27f, 16.91f}, {12.47f,
         16.73f}, {12.98f, 16.46f}, {13.86f, 16.2f}, {14.69f, 16.07f}, {16.13f, 15.98f}, {17.76f, 16.03f}, {19.17f,
         16.17f}, {19.17f, 16.35f}, {18.7f, 16.85f}, {18.06f, 17.44f}, {16.93f, 18.34f}, {15.56f, 19.27f}, {15.38f,
         19.27f}, {13.72f, 18.01f}, {13.55f, 17.98f}, {13.41f, 18.03f}, {13.25f, 18.19f}, {13.02f, 18.49f}, {12.99f,
         18.62f}, {13.01f, 18.79f}, {13.19f, 18.99f}, {14.34f, 19.89f}, {14.34f, 20.07f}, {11.14f, 22.2f}, {8.89f,
         23.76f}, {8.64f, 23.9f}, {8.11f, 24.11f}, {8.0f, 24.21f}, {7.96f, 24.34f}, {7.95f, 24.66f}, {8.06f,
         25.04f}, {8.29f, 25.38f}, {8.46f, 25.54f}, {8.65f, 25.7f}, {9.15f, 25.98f}, {9.77f, 26.23f}, {10.42f,
         26.43f}, {11.02f, 26.58f}, {12.01f, 26.76f}, {13.86f, 26.95f}, {16.02f, 26.98f}, {17.36f, 26.91f}, {7.05f,
         29.9f}, {11.85f, 9.87f}, {11.18f, 9.66f}, {10.07f, 9.17f}, {6.4f, 5.84f}, {6.23f, 5.65f}, {6.05f, 5.33f},
         {5.98f, 5.0f}, {6.03f, 4.67f}, {6.19f, 4.35f}, {6.46f, 4.04f}, {7.45f, 3.34f}, {9.12f, 2.31f}, {9.69f,
         2.07f}, {9.84f, 2.04f}, {10.13f, 2.03f}, {16.28f, 2.0f}, {22.41f, 2.03f}, {22.69f, 2.04f}, {22.89f, 2.14f},
         {23.03f, 2.34f}, {23.05f, 2.57f}, {23.0f, 2.73f}, {22.89f, 2.86f}, {22.73f, 2.95f}, {22.47f, 2.98f},
         {14.63f, 2.97f}, {10.08f, 3.01f}, {9.76f, 3.07f}, {9.42f, 3.18f}, {9.03f, 3.36f}, {8.76f, 3.54f}, {8.53f,
         3.75f}, {8.25f, 4.13f}, {8.11f, 4.44f}, {7.95f, 4.94f}, {7.85f, 5.07f}, {7.73f, 5.09f}, {7.59f, 5.07f},
         {7.19f, 4.78f}, {7.05f, 4.77f}, {6.98f, 5.08f}, {7.01f, 5.29f}, {7.17f, 5.58f}, {7.34f, 5.73f}, {7.56f,
         5.85f}, {7.77f, 5.92f}, {8.69f, 6.0f}, {9.29f, 5.97f}, {9.79f, 5.85f}, {10.19f, 5.69f}, {11.43f, 5.12f},
         {11.69f, 5.05f}, {12.33f, 4.97f}, {12.64f, 4.9f}, {14.21f, 4.18f}, {14.75f, 4.03f}, {15.53f, 4.0f},
         {16.14f, 4.07f}, {16.43f, 4.2f}, {17.19f, 4.71f}, {17.39f, 4.79f}, {17.69f, 4.82f}, {17.97f, 4.8f},
         {18.17f, 4.73f}, {19.18f, 4.16f}, {19.5f, 4.02f}, {22.05f, 3.96f}, {22.46f, 3.83f}, {22.85f, 3.63f},
         {23.3f, 3.27f}, {23.77f, 2.83f}, {23.91f, 2.66f}, {23.95f, 2.54f}, {23.91f, 2.01f}, {24.27f, 2.05f},
         {24.57f, 2.16f}, {24.77f, 2.31f}, {24.91f, 2.52f}, {25.0f, 2.78f}, {25.02f, 3.08f}, {24.99f, 3.42f},
         {24.92f, 3.75f}, {24.27f, 4.2f}, {23.67f, 4.75f}, {23.11f, 5.37f}, {22.06f, 6.69f}, {21.52f, 7.01f},
         {20.99f, 7.39f}, {20.51f, 7.47f}, {20.17f, 7.46f}, {19.92f, 7.36f}, {19.69f, 7.18f}, {19.33f, 6.79f},
         {19.13f, 6.67f}, {18.76f, 6.67f}, {18.42f, 6.86f}, {18.35f, 7.01f}, {18.28f, 7.37f}, {17.98f, 9.7f},
         {17.93f, 9.78f}, {17.52f, 9.85f}, {17.15f, 9.85f}, {17.03f, 9.82f}, {16.78f, 7.84f}, {16.78f, 7.73f},
         {16.95f, 7.55f}, {16.95f, 7.12f}, {16.75f, 7.12f}, {16.69f, 7.09f}, {16.53f, 6.19f}, {16.44f, 6.07f},
         {16.26f, 6.02f}, {16.09f, 6.08f}, {15.89f, 6.37f}, {14.27f, 7.62f}, {13.53f, 8.32f}, {13.32f, 8.59f},
         {13.07f, 8.97f}, {12.93f, 9.34f}, {12.85f, 9.74f}, {12.65f, 9.83f}, {12.39f, 9.89f}, {12.12f, 9.91f},
         {11.85f, 9.87f}, {7.05f, 29.9f}}},
        {{196, 144, 95}, {{7.26f, 29.94f}, {6.37f, 29.68f}, {5.77f, 29.4f}, {5.17f, 29.04f}, {4.3f, 28.38f}, {3.7f,
         27.78f}, {3.4f, 27.42f}, {2.88f, 26.65f}, {2.67f, 26.25f}, {2.34f, 25.37f}, {2.12f, 24.42f}, {2.05f,
         23.91f}, {2.0f, 22.82f}, {2.06f, 21.7f}, {2.27f, 20.62f}, {2.62f, 19.56f}, {2.94f, 18.85f}, {3.32f,
         18.12f}, {4.01f, 17.05f}, {4.88f, 15.95f}, {6.0f, 14.73f}, {7.15f, 13.59f}, {8.04f, 12.75f}, {8.3f,
         12.58f}, {9.0f, 12.31f}, {9.64f, 12.11f}, {10.16f, 12.02f}, {10.55f, 12.0f}, {18.82f, 12.0f}, {21.42f,
         11.92f}, {21.9f, 11.94f}, {22.05f, 11.97f}, {22.39f, 12.12f}, {23.17f, 12.58f}, {23.76f, 13.02f}, {24.24f,
         13.46f}, {24.68f, 13.96f}, {25.17f, 14.6f}, {26.19f, 16.17f}, {26.49f, 16.68f}, {26.79f, 17.31f}, {26.94f,
         17.72f}, {27.01f, 18.07f}, {27.01f, 18.59f}, {26.98f, 18.94f}, {26.75f, 19.62f}, {26.52f, 20.04f}, {26.21f,
         20.43f}, {25.81f, 20.82f}, {24.58f, 21.74f}, {24.22f, 22.06f}, {24.03f, 22.27f}, {23.82f, 22.58f}, {23.65f,
         23.04f}, {23.63f, 23.37f}, {23.66f, 23.53f}, {23.72f, 23.69f}, {23.91f, 24.0f}, {24.22f, 24.31f}, {25.05f,
         24.93f}, {25.19f, 25.06f}, {25.3f, 25.24f}, {25.34f, 25.42f}, {25.3f, 25.61f}, {25.21f, 25.77f}, {25.0f,
         26.0f}, {24.63f, 26.33f}, {24.29f, 26.57f}, {23.9f, 26.79f}, {23.01f, 27.2f}, {21.99f, 27.53f}, {21.44f,
         27.67f}, {20.29f, 27.87f}, {19.09f, 27.99f}, {15.58f, 28.0f}, {12.09f, 27.99f}, {11.07f, 27.88f}, {10.13f,
         27.65f}, {9.24f, 27.29f}, {8.65f, 26.97f}, {7.42f, 26.22f}, {5.95f, 25.52f}, {5.34f, 25.18f}, {4.74f,
         24.73f}, {4.26f, 24.26f}, {3.82f, 23.73f}, {3.55f, 23.35f}, {3.13f, 22.59f}, {2.99f, 22.59f}, {3.03f,
         23.69f}, {3.08f, 24.11f}, {3.28f, 24.92f}, {3.58f, 25.69f}, {3.98f, 26.42f}, {4.23f, 26.76f}, {4.79f,
         27.42f}, {5.11f, 27.72f}, {5.67f, 28.18f}, {6.12f, 28.5f}, {6.85f, 28.95f}, {7.4f, 29.23f}, {8.78f,
         29.83f}, {8.78f, 30.0f}, {7.64f, 29.99f}, {7.26f, 29.94f}, {22.77f, 29.83f}, {23.81f, 29.34f}, {25.07f,
         28.65f}, {26.12f, 27.97f}, {26.99f, 27.29f}, {27.73f, 26.56f}, {28.28f, 25.82f}, {28.56f, 25.29f}, {28.84f,
         24.4f}, {28.96f, 23.73f}, {29.0f, 23.23f}, {29.02f, 20.9f}, {28.93f, 20.1f}, {28.68f, 19.03f}, {28.33f,
         17.97f}, {27.85f, 16.91f}, {27.57f, 16.38f}, {26.92f, 15.32f}, {26.05f, 14.13f}, {26.02f, 13.94f}, {26.15f,
         13.94f}, {26.38f, 14.11f}, {27.34f, 14.99f}, {28.44f, 16.18f}, {28.98f, 16.92f}, {29.2f, 17.28f}, {29.55f,
         18.02f}, {29.8f, 18.79f}, {29.88f, 19.16f}, {29.99f, 20.35f}, {30.01f, 21.41f}, {29.98f, 22.43f}, {29.81f,
         23.78f}, {29.71f, 24.18f}, {29.48f, 24.95f}, {29.33f, 25.31f}, {28.97f, 26.01f}, {28.76f, 26.35f}, {28.28f,
         26.99f}, {28.01f, 27.3f}, {27.4f, 27.89f}, {26.7f, 28.44f}, {25.93f, 28.96f}, {25.06f, 29.44f}, {24.51f,
         29.7f}, {24.04f, 29.87f}, {23.45f, 29.98f}, {22.77f, 30.01f}, {22.77f, 29.83f}, {7.26f, 29.94f}, {17.12f,
         26.94f}, {18.98f, 26.75f}, {20.79f, 26.45f}, {22.45f, 26.07f}, {23.88f, 25.61f}, {23.9f, 25.46f}, {21.55f,
         23.01f}, {21.4f, 23.03f}, {21.17f, 23.4f}, {20.89f, 23.78f}, {20.59f, 24.08f}, {20.28f, 24.28f}, {19.54f,
         24.53f}, {18.32f, 24.76f}, {17.21f, 24.89f}, {16.23f, 24.97f}, {15.0f, 24.99f}, {13.77f, 24.95f}, {12.9f,
         24.85f}, {12.15f, 24.69f}, {12.01f, 24.59f}, {12.01f, 24.46f}, {12.05f, 24.36f}, {12.52f, 23.87f}, {13.33f,
         23.25f}, {14.59f, 22.4f}, {16.13f, 21.43f}, {16.32f, 21.43f}, {18.34f, 22.98f}, {18.49f, 23.04f}, {18.7f,
         22.98f}, {18.86f, 22.81f}, {19.1f, 22.46f}, {19.13f, 22.31f}, {19.07f, 22.15f}, {18.9f, 22.0f}, {17.35f,
         20.8f}, {17.35f, 20.63f}, {18.63f, 19.71f}, {19.99f, 18.66f}, {21.23f, 17.62f}, {22.7f, 16.33f}, {22.93f,
         16.19f}, {23.63f, 15.98f}, {23.79f, 15.89f}, {23.95f, 15.71f}, {24.04f, 15.51f}, {24.04f, 15.32f}, {23.99f,
         15.21f}, {23.88f, 15.11f}, {23.73f, 15.05f}, {22.81f, 14.79f}, {20.66f, 14.34f}, {18.44f, 14.06f}, {16.25f,
         13.97f}, {14.28f, 14.06f}, {13.16f, 14.19f}, {12.06f, 14.35f}, {11.02f, 14.57f}, {10.04f, 14.82f}, {9.15f,
         15.1f}, {8.52f, 15.34f}, {8.52f, 15.5f}, {10.43f, 17.34f}, {11.0f, 17.8f}, {11.19f, 17.92f}, {11.4f,
         17.98f}, {11.54f, 17.95f}, {11.68f, 17.86f}, {12.1f, 17.11f}, {12.46f, 16.74f}, {12.95f, 16.47f}, {13.61f,
         16.27f}, {14.67f, 16.08f}, {15.89f, 15.99f}, {17.25f, 16.0f}, {19.17f, 16.17f}, {19.17f, 16.31f}, {19.11f,
         16.4f}, {18.72f, 16.82f}, {18.08f, 17.42f}, {17.02f, 18.26f}, {15.56f, 19.27f}, {15.38f, 19.27f}, {13.76f,
         18.03f}, {13.53f, 17.98f}, {13.38f, 18.04f}, {13.02f, 18.49f}, {12.99f, 18.62f}, {13.01f, 18.81f}, {13.18f,
         18.99f}, {14.33f, 19.89f}, {14.34f, 20.07f}, {11.05f, 22.26f}, {8.91f, 23.74f}, {8.66f, 23.89f}, {8.11f,
         24.11f}, {8.02f, 24.18f}, {7.95f, 24.31f}, {7.95f, 24.63f}, {8.0f, 24.9f}, {8.2f, 25.28f}, {8.4f, 25.5f},
         {8.82f, 25.81f}, {9.28f, 26.05f}, {10.34f, 26.42f}, {11.19f, 26.62f}, {12.13f, 26.78f}, {13.67f, 26.94f},
         {15.06f, 27.0f}, {17.12f, 26.94f}, {7.26f, 29.94f}, {17.23f, 8.1f}, {17.09f, 7.92f}, {17.01f, 7.63f},
         {16.95f, 5.33f}, {16.9f, 5.15f}, {16.81f, 5.07f}, {16.58f, 5.03f}, {16.14f, 5.01f}, {15.3f, 5.01f},
         {14.89f, 5.05f}, {14.5f, 5.17f}, {13.39f, 5.69f}, {12.88f, 5.9f}, {12.56f, 5.97f}, {12.11f, 6.01f}, {11.7f,
         6.13f}, {10.55f, 6.69f}, {10.07f, 6.87f}, {9.34f, 7.0f}, {8.25f, 7.01f}, {7.74f, 6.97f}, {7.59f, 6.91f},
         {6.36f, 5.79f}, {6.13f, 5.51f}, {6.02f, 5.26f}, {5.99f, 4.99f}, {6.02f, 4.71f}, {6.15f, 4.41f}, {6.34f,
         4.16f}, {7.05f, 3.61f}, {9.07f, 2.34f}, {9.51f, 2.13f}, {9.94f, 2.03f}, {10.26f, 2.02f}, {10.33f, 2.12f},
         {10.36f, 2.29f}, {10.35f, 2.42f}, {10.21f, 2.66f}, {10.0f, 2.79f}, {9.0f, 3.29f}, {7.81f, 4.05f}, {7.2f,
         4.55f}, {7.08f, 4.71f}, {7.01f, 4.88f}, {6.98f, 5.15f}, {7.05f, 5.42f}, {7.22f, 5.64f}, {7.39f, 5.77f},
         {7.59f, 5.86f}, {7.88f, 5.94f}, {8.76f, 6.01f}, {9.34f, 5.96f}, {9.78f, 5.86f}, {11.38f, 5.14f}, {11.66f,
         5.05f}, {12.38f, 4.96f}, {12.66f, 4.89f}, {14.15f, 4.21f}, {14.69f, 4.04f}, {15.61f, 4.0f}, {16.1f, 4.07f},
         {16.41f, 4.2f}, {17.21f, 4.72f}, {17.44f, 4.81f}, {17.67f, 4.83f}, {17.95f, 4.81f}, {18.2f, 4.73f},
         {19.12f, 4.19f}, {19.59f, 4.0f}, {21.63f, 3.99f}, {22.11f, 3.95f}, {22.5f, 3.82f}, {22.88f, 3.6f}, {23.31f,
         3.27f}, {23.76f, 2.85f}, {23.88f, 2.7f}, {23.95f, 2.52f}, {23.91f, 2.01f}, {24.39f, 2.08f}, {24.66f,
         2.22f}, {24.85f, 2.42f}, {24.98f, 2.73f}, {24.99f, 2.98f}, {24.38f, 3.63f}, {24.02f, 3.96f}, {23.46f,
         4.38f}, {22.98f, 4.67f}, {22.52f, 4.86f}, {21.97f, 4.99f}, {18.47f, 5.0f}, {18.33f, 5.09f}, {18.19f,
         5.29f}, {18.06f, 5.81f}, {17.84f, 7.75f}, {17.72f, 7.98f}, {17.59f, 8.1f}, {17.39f, 8.16f}, {17.23f, 8.1f},
         {7.26f, 29.94f}}},
        {{230, 181, 130}, {{7.41f, 25.14f}, {6.6f, 25.0f}, {6.2f, 24.89f}, {5.46f, 24.55f}, {4.77f, 24.09f}, {4.15f,
         23.5f}, {3.61f, 22.79f}, {3.36f, 22.39f}, {3.01f, 21.69f}, {3.04f, 21.11f}, {3.17f, 20.38f}, {3.33f,
         19.83f}, {3.64f, 19.14f}, {4.03f, 18.48f}, {4.55f, 17.82f}, {5.79f, 16.47f}, {7.38f, 14.85f}, {9.0f,
         13.3f}, {10.46f, 12.0f}, {20.83f, 11.97f}, {21.67f, 12.54f}, {22.5f, 13.18f}, {23.27f, 13.86f}, {23.72f,
         14.31f}, {24.34f, 15.02f}, {24.89f, 15.77f}, {25.34f, 16.5f}, {25.7f, 17.23f}, {25.93f, 17.9f}, {25.97f,
         18.42f}, {25.89f, 18.9f}, {25.77f, 19.22f}, {25.59f, 19.53f}, {25.18f, 20.03f}, {24.6f, 20.58f}, {23.46f,
         21.44f}, {22.58f, 22.02f}, {21.62f, 22.57f}, {20.29f, 23.22f}, {19.01f, 23.75f}, {17.73f, 24.2f}, {16.28f,
         24.6f}, {14.38f, 24.98f}, {13.39f, 24.91f}, {12.49f, 24.77f}, {12.07f, 24.64f}, {12.02f, 24.59f}, {12.0f,
         24.5f}, {12.11f, 24.29f}, {12.36f, 24.02f}, {12.78f, 23.66f}, {13.42f, 23.18f}, {14.92f, 22.19f}, {16.16f,
         21.44f}, {16.29f, 21.44f}, {16.49f, 21.57f}, {18.3f, 22.97f}, {18.52f, 23.04f}, {18.65f, 23.02f}, {18.74f,
         22.96f}, {18.98f, 22.66f}, {19.11f, 22.45f}, {19.13f, 22.29f}, {19.07f, 22.16f}, {18.91f, 22.0f}, {17.37f,
         20.8f}, {17.38f, 20.62f}, {19.0f, 19.44f}, {20.02f, 18.64f}, {22.72f, 16.31f}, {22.96f, 16.18f}, {23.55f,
         16.02f}, {23.78f, 15.9f}, {23.92f, 15.76f}, {24.02f, 15.58f}, {24.05f, 15.38f}, {24.02f, 15.22f}, {23.94f,
         15.14f}, {23.77f, 15.06f}, {22.75f, 14.77f}, {21.58f, 14.5f}, {20.31f, 14.28f}, {18.03f, 14.03f}, {17.25f,
         13.99f}, {15.84f, 13.98f}, {15.11f, 14.0f}, {13.91f, 14.1f}, {12.76f, 14.24f}, {11.66f, 14.43f}, {10.14f,
         14.79f}, {9.23f, 15.07f}, {8.52f, 15.34f}, {8.52f, 15.5f}, {10.28f, 17.21f}, {11.01f, 17.81f}, {11.21f,
         17.93f}, {11.38f, 17.98f}, {11.53f, 17.96f}, {11.7f, 17.82f}, {12.01f, 17.25f}, {12.25f, 16.94f}, {12.4f,
         16.8f}, {12.56f, 16.68f}, {12.93f, 16.48f}, {13.68f, 16.25f}, {14.37f, 16.12f}, {15.1f, 16.03f}, {15.91f,
         16.0f}, {17.05f, 16.0f}, {17.97f, 16.05f}, {19.16f, 16.17f}, {19.16f, 16.35f}, {18.42f, 17.11f}, {17.72f,
         17.72f}, {16.59f, 18.57f}, {15.52f, 19.27f}, {15.39f, 19.27f}, {13.75f, 18.02f}, {13.62f, 17.98f}, {13.4f,
         18.03f}, {13.01f, 18.5f}, {12.99f, 18.65f}, {13.02f, 18.82f}, {13.19f, 19.0f}, {14.34f, 19.9f}, {14.34f,
         20.07f}, {11.15f, 22.19f}, {8.9f, 23.75f}, {8.65f, 23.89f}, {8.06f, 24.14f}, {7.97f, 24.26f}, {7.93f,
         24.48f}, {8.04f, 25.17f}, {7.41f, 25.14f}, {28.91f, 19.98f}, {28.78f, 19.36f}, {28.51f, 18.46f}, {28.01f,
         17.2f}, {27.59f, 16.4f}, {27.1f, 15.58f}, {26.62f, 14.86f}, {26.1f, 14.18f}, {26.07f, 13.99f}, {26.24f,
         13.99f}, {27.17f, 14.84f}, {28.15f, 15.84f}, {28.84f, 16.72f}, {29.12f, 17.15f}, {29.37f, 17.64f}, {29.57f,
         18.1f}, {29.78f, 18.73f}, {29.9f, 19.3f}, {29.92f, 19.65f}, {29.13f, 20.18f}, {28.94f, 20.19f}, {28.91f,
         19.98f}, {7.41f, 25.14f}, {17.19f, 8.06f}, {17.07f, 7.86f}, {17.0f, 7.48f}, {16.96f, 5.28f}, {16.91f,
         5.15f}, {16.8f, 5.05f}, {16.54f, 5.02f}, {15.35f, 5.01f}, {14.84f, 5.05f}, {14.4f, 5.21f}, {13.38f, 5.7f},
         {13.0f, 5.85f}, {12.65f, 5.94f}, {12.02f, 6.02f}, {11.7f, 6.12f}, {10.56f, 6.68f}, {10.08f, 6.86f}, {9.38f,
         6.99f}, {8.38f, 7.0f}, {7.85f, 6.97f}, {7.6f, 6.92f}, {6.41f, 5.83f}, {6.18f, 5.57f}, {6.04f, 5.31f},
         {5.99f, 5.02f}, {6.03f, 4.68f}, {6.19f, 4.36f}, {6.35f, 4.16f}, {6.56f, 3.97f}, {7.07f, 3.6f}, {9.09f,
         2.33f}, {9.42f, 2.17f}, {9.94f, 2.03f}, {10.23f, 2.02f}, {10.32f, 2.11f}, {10.35f, 2.39f}, {10.29f, 2.55f},
         {10.21f, 2.65f}, {10.03f, 2.77f}, {8.85f, 3.38f}, {7.89f, 3.99f}, {7.24f, 4.5f}, {7.12f, 4.64f}, {7.01f,
         4.87f}, {6.97f, 5.1f}, {7.01f, 5.33f}, {7.11f, 5.51f}, {7.27f, 5.69f}, {7.5f, 5.83f}, {7.8f, 5.93f},
         {8.17f, 5.99f}, {8.62f, 6.01f}, {9.3f, 5.97f}, {9.82f, 5.85f}, {11.44f, 5.12f}, {12.69f, 4.89f}, {14.25f,
         4.17f}, {14.81f, 4.02f}, {15.54f, 4.0f}, {16.02f, 4.05f}, {16.51f, 4.26f}, {17.17f, 4.71f}, {17.41f, 4.8f},
         {17.66f, 4.83f}, {17.96f, 4.81f}, {18.2f, 4.73f}, {19.12f, 4.2f}, {19.55f, 4.0f}, {21.61f, 4.0f}, {22.16f,
         3.94f}, {22.53f, 3.8f}, {22.86f, 3.62f}, {23.31f, 3.28f}, {23.76f, 2.85f}, {23.89f, 2.7f}, {23.97f, 2.49f},
         {23.93f, 2.03f}, {24.3f, 2.06f}, {24.62f, 2.2f}, {24.86f, 2.44f}, {24.96f, 2.63f}, {24.99f, 2.97f},
         {24.45f, 3.55f}, {23.86f, 4.08f}, {23.28f, 4.49f}, {22.9f, 4.7f}, {22.43f, 4.89f}, {21.97f, 4.98f},
         {21.17f, 5.01f}, {18.54f, 4.99f}, {18.44f, 5.01f}, {18.31f, 5.1f}, {18.17f, 5.32f}, {18.05f, 5.8f},
         {17.96f, 6.45f}, {17.88f, 7.52f}, {17.83f, 7.76f}, {17.72f, 7.97f}, {17.58f, 8.1f}, {17.34f, 8.13f},
         {17.19f, 8.06f}, {7.41f, 25.14f}}},
        {{241, 218, 171}, {{5.49f, 17.87f}, {5.37f, 17.68f}, {5.35f, 17.51f}, {5.36f, 17.32f}, {5.51f, 16.87f},
         {5.69f, 16.59f}, {8.05f, 14.22f}, {9.25f, 13.08f}, {10.33f, 12.12f}, {10.46f, 12.04f}, {10.57f, 12.01f},
         {11.87f, 12.0f}, {12.18f, 12.15f}, {12.2f, 12.33f}, {12.01f, 12.56f}, {9.95f, 14.21f}, {8.77f, 15.19f},
         {8.46f, 15.38f}, {8.43f, 15.47f}, {7.51f, 16.36f}, {6.59f, 17.41f}, {6.25f, 17.75f}, {6.02f, 17.91f},
         {5.87f, 17.96f}, {5.64f, 17.95f}, {5.49f, 17.87f}, {7.48f, 6.82f}, {6.43f, 5.86f}, {6.44f, 5.66f}, {6.66f,
         5.56f}, {6.96f, 5.6f}, {7.64f, 5.94f}, {8.12f, 6.26f}, {8.2f, 6.37f}, {8.23f, 6.54f}, {8.2f, 6.69f},
         {8.11f, 6.8f}, {7.89f, 6.89f}, {7.59f, 6.92f}, {7.48f, 6.82f}, {5.49f, 17.87f}, {12.11f, 5.92f}, {11.94f,
         5.75f}, {11.84f, 5.53f}, {11.84f, 5.24f}, {11.93f, 5.05f}, {12.7f, 4.89f}, {13.9f, 4.33f}, {14.44f, 4.11f},
         {14.75f, 4.04f}, {15.07f, 4.0f}, {15.93f, 4.04f}, {16.18f, 4.1f}, {16.41f, 4.2f}, {16.7f, 4.4f}, {16.81f,
         4.53f}, {16.82f, 4.66f}, {16.79f, 4.78f}, {16.52f, 4.93f}, {16.29f, 4.97f}, {15.27f, 5.0f}, {14.85f,
         5.05f}, {14.47f, 5.16f}, {13.36f, 5.69f}, {12.87f, 5.88f}, {12.37f, 5.98f}, {12.11f, 5.92f}, {5.49f,
         17.87f}}},
        {{51, 2, 5}, {{25.29f, 12.98f}, {25.05f, 12.94f}, {24.93f, 12.89f}, {22.94f, 11.32f}, {22.82f, 11.14f},
         {22.76f, 10.96f}, {22.73f, 10.46f}, {22.17f, 9.95f}, {21.79f, 9.95f}, {21.58f, 10.01f}, {21.46f, 10.11f},
         {21.21f, 10.49f}, {21.02f, 10.68f}, {20.66f, 10.89f}, {20.27f, 10.97f}, {19.8f, 10.93f}, {19.26f, 10.99f},
         {18.25f, 10.98f}, {18.1f, 10.9f}, {17.99f, 10.75f}, {17.95f, 10.54f}, {17.98f, 10.27f}, {18.05f, 10.16f},
         {18.19f, 10.04f}, {18.64f, 9.97f}, {18.69f, 9.67f}, {18.76f, 9.55f}, {18.86f, 9.43f}, {19.09f, 9.27f},
         {19.57f, 9.09f}, {20.26f, 9.03f}, {20.47f, 8.92f}, {20.93f, 8.57f}, {21.24f, 8.22f}, {21.76f, 7.72f},
         {22.25f, 7.35f}, {22.65f, 7.14f}, {22.92f, 7.05f}, {23.33f, 7.0f}, {23.68f, 7.01f}, {23.86f, 6.65f},
         {24.05f, 6.41f}, {24.26f, 6.3f}, {24.54f, 6.31f}, {24.96f, 6.53f}, {25.38f, 6.82f}, {25.93f, 7.34f},
         {26.57f, 8.08f}, {27.04f, 8.35f}, {27.45f, 8.73f}, {27.63f, 9.0f}, {27.78f, 9.32f}, {27.89f, 9.7f},
         {27.96f, 10.11f}, {27.97f, 11.79f}, {27.86f, 12.15f}, {27.64f, 12.51f}, {27.4f, 12.72f}, {27.19f, 12.84f},
         {26.56f, 13.0f}, {25.89f, 13.01f}, {25.29f, 12.98f}, {25.99f, 10.99f}, {26.11f, 10.69f}, {26.13f, 10.36f},
         {26.03f, 10.06f}, {25.99f, 10.01f}, {25.91f, 10.01f}, {25.51f, 10.39f}, {25.09f, 10.71f}, {25.09f, 10.84f},
         {25.64f, 11.01f}, {25.92f, 11.03f}, {25.99f, 10.99f}, {25.29f, 12.98f}, {10.3f, 11.0f}, {10.15f, 10.94f},
         {10.02f, 10.84f}, {9.94f, 10.71f}, {9.92f, 10.59f}, {9.92f, 10.41f}, {9.96f, 10.25f}, {10.05f, 10.13f},
         {10.21f, 10.03f}, {10.79f, 9.99f}, {11.64f, 10.01f}, {11.8f, 10.06f}, {11.88f, 10.12f}, {11.99f, 10.29f},
         {12.03f, 10.5f}, {12.0f, 10.71f}, {11.89f, 10.88f}, {11.72f, 10.99f}, {10.3f, 11.0f}, {25.29f, 12.98f},
         {13.24f, 10.95f}, {13.15f, 10.89f}, {13.04f, 10.73f}, {12.99f, 10.42f}, {13.11f, 10.14f}, {13.33f, 10.01f},
         {15.03f, 9.99f}, {15.69f, 10.02f}, {15.81f, 10.07f}, {15.93f, 10.2f}, {16.01f, 10.42f}, {16.0f, 10.65f},
         {15.94f, 10.79f}, {15.84f, 10.91f}, {15.71f, 10.98f}, {15.14f, 11.01f}, {13.74f, 11.02f}, {13.39f, 11.0f},
         {13.24f, 10.95f}, {25.29f, 12.98f}}},
        {{111, 6, 10}, {{25.69f, 12.01f}, {24.99f, 11.86f}, {24.38f, 11.57f}, {23.95f, 11.26f}, {23.64f, 10.96f},
         {23.15f, 10.73f}, {22.64f, 10.37f}, {22.17f, 9.93f}, {21.99f, 9.67f}, {21.95f, 9.45f}, {21.98f, 9.31f},
         {22.05f, 9.18f}, {22.26f, 9.01f}, {22.49f, 8.98f}, {22.72f, 9.06f}, {23.35f, 9.66f}, {23.78f, 9.93f},
         {24.01f, 9.98f}, {24.27f, 9.99f}, {24.48f, 9.93f}, {24.66f, 9.84f}, {24.94f, 9.61f}, {25.01f, 9.45f},
         {25.0f, 9.32f}, {24.89f, 9.11f}, {24.73f, 8.88f}, {24.21f, 8.38f}, {23.93f, 8.19f}, {23.62f, 8.05f},
         {23.22f, 8.01f}, {22.91f, 8.05f}, {22.57f, 8.17f}, {22.34f, 8.31f}, {22.02f, 8.57f}, {21.52f, 9.04f},
         {21.33f, 9.12f}, {21.14f, 9.09f}, {20.98f, 8.93f}, {20.93f, 8.68f}, {21.02f, 8.48f}, {21.49f, 7.99f},
         {22.04f, 7.51f}, {22.46f, 7.24f}, {22.86f, 7.08f}, {23.29f, 7.0f}, {23.8f, 7.06f}, {24.34f, 7.27f},
         {24.73f, 7.51f}, {25.1f, 7.82f}, {25.45f, 8.19f}, {25.74f, 8.57f}, {25.95f, 8.91f}, {26.39f, 9.08f},
         {26.66f, 9.29f}, {26.85f, 9.56f}, {26.97f, 9.93f}, {27.01f, 10.26f}, {27.03f, 10.92f}, {27.01f, 11.71f},
         {26.95f, 11.82f}, {26.84f, 11.94f}, {26.68f, 12.0f}, {26.12f, 12.03f}, {25.69f, 12.01f}, {26.02f, 10.97f},
         {26.12f, 10.66f}, {26.14f, 10.32f}, {26.07f, 10.08f}, {25.96f, 9.99f}, {25.86f, 10.01f}, {25.61f, 10.3f},
         {25.06f, 10.73f}, {25.09f, 10.85f}, {25.51f, 11.0f}, {25.91f, 11.05f}, {25.96f, 11.04f}, {26.02f, 10.97f},
         {25.69f, 12.01f}, {10.23f, 10.98f}, {10.11f, 10.92f}, {9.99f, 10.79f}, {9.93f, 10.67f}, {9.91f, 10.51f},
         {9.93f, 10.34f}, {9.99f, 10.2f}, {10.08f, 10.11f}, {10.22f, 10.02f}, {10.42f, 9.99f}, {11.69f, 10.02f},
         {11.88f, 10.13f}, {11.99f, 10.31f}, {12.02f, 10.49f}, {11.99f, 10.69f}, {11.9f, 10.85f}, {11.75f, 10.96f},
         {10.84f, 11.0f}, {10.23f, 10.98f}, {25.69f, 12.01f}, {13.31f, 10.98f}, {13.21f, 10.94f}, {13.11f, 10.84f},
         {13.02f, 10.57f}, {13.06f, 10.26f}, {13.12f, 10.15f}, {13.26f, 10.04f}, {14.44f, 9.99f}, {15.67f, 10.01f},
         {15.86f, 10.12f}, {15.93f, 10.21f}, {16.0f, 10.4f}, {16.0f, 10.61f}, {15.93f, 10.8f}, {15.78f, 10.95f},
         {15.67f, 10.99f}, {13.31f, 10.98f}, {25.69f, 12.01f}, {18.22f, 10.97f}, {18.09f, 10.89f}, {18.0f, 10.77f},
         {17.96f, 10.61f}, {17.95f, 10.43f}, {18.04f, 10.17f}, {18.25f, 10.02f}, {19.49f, 9.96f}, {20.21f, 9.86f},
         {20.39f, 9.92f}, {20.54f, 10.12f}, {20.59f, 10.33f}, {20.56f, 10.52f}, {20.46f, 10.67f}, {20.29f, 10.77f},
         {19.41f, 10.98f}, {18.46f, 11.0f}, {18.22f, 10.97f}, {25.69f, 12.01f}}},
        {{187, 27, 24}, {{26.07f, 10.95f}, {26.14f, 10.62f}, {26.14f, 10.39f}, {26.12f, 10.19f}, {26.02f, 10.01f},
         {25.97f, 9.98f}, {25.87f, 9.98f}, {25.54f, 10.35f}, {25.35f, 10.37f}, {25.24f, 9.95f}, {25.02f, 9.58f},
         {24.98f, 9.24f}, {24.58f, 8.7f}, {24.33f, 8.46f}, {23.93f, 8.18f}, {23.66f, 8.06f}, {23.17f, 7.99f},
         {23.07f, 7.93f}, {22.98f, 7.74f}, {22.95f, 7.46f}, {23.0f, 7.2f}, {23.1f, 7.05f}, {23.38f, 7.01f}, {23.83f,
         7.08f}, {24.18f, 7.19f}, {24.53f, 7.39f}, {24.88f, 7.65f}, {25.38f, 8.12f}, {25.66f, 8.47f}, {25.94f,
         8.92f}, {26.36f, 9.07f}, {26.56f, 9.2f}, {26.71f, 9.36f}, {26.84f, 9.55f}, {26.96f, 9.91f}, {27.01f,
         10.37f}, {27.01f, 10.88f}, {26.76f, 11.0f}, {26.46f, 11.04f}, {26.07f, 11.06f}, {26.07f, 10.95f}, {23.78f,
         10.97f}, {23.36f, 10.82f}, {22.94f, 10.58f}, {22.51f, 10.25f}, {22.18f, 9.92f}, {22.01f, 9.69f}, {21.96f,
         9.55f}, {21.99f, 9.33f}, {22.11f, 9.12f}, {22.26f, 9.02f}, {22.38f, 8.99f}, {22.53f, 9.0f}, {22.67f,
         9.04f}, {23.43f, 9.73f}, {23.83f, 9.95f}, {24.01f, 10.0f}, {24.22f, 10.01f}, {24.6f, 10.41f}, {24.93f,
         10.61f}, {24.94f, 10.78f}, {24.68f, 10.89f}, {24.19f, 10.99f}, {23.78f, 10.97f}, {26.07f, 10.95f}, {10.11f,
         10.9f}, {9.99f, 10.77f}, {9.92f, 10.51f}, {9.98f, 10.25f}, {10.09f, 10.11f}, {10.28f, 10.02f}, {10.75f,
         10.02f}, {10.89f, 10.06f}, {11.02f, 10.16f}, {11.09f, 10.31f}, {11.12f, 10.56f}, {11.07f, 10.75f}, {10.94f,
         10.91f}, {10.79f, 10.98f}, {10.53f, 10.99f}, {10.22f, 10.96f}, {10.11f, 10.9f}, {26.07f, 10.95f}, {14.15f,
         10.93f}, {14.01f, 10.76f}, {13.96f, 10.61f}, {13.95f, 10.45f}, {14.03f, 10.22f}, {14.19f, 10.05f}, {14.53f,
         10.02f}, {15.67f, 10.01f}, {15.86f, 10.13f}, {15.97f, 10.3f}, {15.99f, 10.5f}, {15.96f, 10.71f}, {15.87f,
         10.87f}, {15.72f, 10.96f}, {14.63f, 10.99f}, {14.26f, 10.97f}, {14.15f, 10.93f}, {26.07f, 10.95f}, {18.17f,
         10.93f}, {18.06f, 10.83f}, {17.99f, 10.71f}, {17.96f, 10.41f}, {18.05f, 10.18f}, {18.28f, 10.02f}, {19.62f,
         10.0f}, {19.76f, 10.07f}, {19.88f, 10.21f}, {19.93f, 10.4f}, {19.92f, 10.65f}, {19.84f, 10.79f}, {19.69f,
         10.91f}, {19.3f, 10.97f}, {18.3f, 10.99f}, {18.17f, 10.93f}, {26.07f, 10.95f}}},
        {{211, 67, 42}, {{26.08f, 10.93f}, {26.15f, 10.45f}, {26.11f, 10.2f}, {25.96f, 9.87f}, {26.01f, 9.45f},
         {25.98f, 8.99f}, {26.25f, 9.02f}, {26.42f, 9.1f}, {26.66f, 9.3f}, {26.79f, 9.48f}, {26.94f, 9.85f},
         {27.02f, 10.57f}, {27.01f, 10.85f}, {26.88f, 10.95f}, {26.49f, 11.04f}, {26.07f, 11.05f}}},
    });
    return kBag;
}

// The "Suggestions" balloon, under its word (drawTagUnder): the panel, its rim
// curling at the left into a tail, the rim's dark edge.
constexpr uint32_t kBalloonWide = 70u, kBalloonHigh = 32u;
const std::vector<BattleLayer> &balloon()
{
    static const std::vector<BattleLayer> kLayers{
        {1.0f, joined(withArc({}, 11.7f, 11.6f, 7.2f, -90.0f, -250.0f), {{12.0f, 19.5f}, {17.5f, 20.0f}, {63.3f, 20.0f}, {68.9f, 4.4f}})},
        {1.0f, joined(withArc({{69.0f, 4.9f}, {69.0f, 1.0f}}, 11.7f, 11.6f, 10.6f, -90.0f, -225.0f),
                      withArc({{16.1f, 31.0f}, {18.0f, 31.0f}, {18.0f, 19.0f}, {12.3f, 19.0f}}, 11.7f, 11.6f, 6.7f, -250.0f, -90.0f))},
        {0.8f, joined(withArc({{68.0f, 3.9f}, {68.0f, 2.0f}}, 11.7f, 11.6f, 9.6f, -90.0f, -225.0f),
                      withArc({{17.0f, 30.4f}, {17.0f, 20.0f}, {11.8f, 20.0f}}, 11.7f, 11.6f, 7.7f, -250.0f, -90.0f))},
        // The rim's shaded inner half.
        {0.8f, joined(withArc({{68.0f, 3.9f}, {68.0f, 3.0f}}, 11.7f, 11.6f, 8.6f, -90.0f, -190.0f),
                      withArc({}, 11.7f, 11.6f, 7.7f, -190.0f, -90.0f))}};
    return kLayers;
}

// How many texels may be off: a soft edge's texels fall on either side of the
// outline, some pieces hold a column of the next one, and the languages'
// palettes round the alpha apart. A piece of another shape is off by more.
constexpr size_t battleSlack(uint32_t width, uint32_t height) { return std::min((width + height) / 2u, 20u) + width * height / 300u; }

const std::vector<BattlePiece> &battlePieces()
{
    static const std::vector<BattlePiece> kPiecesOf = [] {
        const BattleSheet party = BattleSheet::Panel, end = BattleSheet::End;
        // A gauge's cell, and the band behind the cells: its ends lean, its foot
        // goes on under the line below.
        const std::vector<Point> cell{{3.0f, 2.0f}, {10.8f, 2.0f}, {7.7f, 10.5f}, {-0.2f, 10.5f}};
        const std::vector<Point> bandLeft{{4.4f, 1.0f}, {9.0f, 1.0f}, {9.0f, 10.5f}, {0.8f, 10.5f}};
        const std::vector<Point> bandRight{{-1.0f, 1.0f}, {6.2f, 1.0f}, {2.8f, 10.5f}, {-1.0f, 10.5f}};
        // The suggestions' box: its two ends, whole, cut a texel apart one way and
        // the other, and the strips between them, which are straight. The game draws
        // it a little stretched: the console's strips fall on whole lines, and would
        // not meet our ends.
        const auto boxStrip = [](float width) {
            const auto band = [&](float top, float bottom) {
                return std::vector<Point>{{-1.0f, top}, {width + 1.0f, top}, {width + 1.0f, bottom}, {-1.0f, bottom}};
            };
            return std::vector<BattleLayer>{{1.0f, band(1.0f, 53.0f)}, {0.6f, band(52.0f, 53.0f)}, {0.6f, band(25.0f, 26.0f)}, {0.6f, band(27.0f, 28.0f)}};
        };
        // The rim, a texel wide outside the dark, thins out up the corner: at the
        // foot's left from `foot` down to it, at the top right from the side `x`.
        const auto rimFoot = [](float x, float foot) {
            return std::vector<Point>{{15.0f, foot - 1.0f}, {15.0f, foot}, {x + 9.0f, foot}, {x + 7.2f, foot - 0.25f}, {x + 5.8f, foot - 0.8f},
                                      {x + 4.5f, foot - 1.6f}, {x + 3.6f, foot - 2.4f}, {x + 5.2f, foot - 1.6f}, {x + 6.8f, foot - 1.15f}, {x + 8.3f, foot - 1.0f}};
        };
        const auto rimTop = [](float x, float bottom) {
            return std::vector<Point>{{x - 1.0f, bottom}, {x - 1.0f, 9.2f}, {x - 1.15f, 7.4f}, {x - 1.9f, 4.6f}, {x - 1.25f, 5.8f},
                                      {x - 0.65f, 7.0f}, {x - 0.2f, 8.1f}, {x, 9.2f}, {x, bottom}};
        };
        const auto boxLeft = [&](float x) {
            return std::vector<BattleLayer>{
                {1.0f, withArc(withArc({{15.0f, 1.0f}, {15.0f, 52.0f}}, x + 8.0f, 44.0f, 8.0f, 90.0f, 180.0f), x + 8.0f, 9.0f, 8.0f, 180.0f, 270.0f)},
                {0.6f, rimFoot(x, 53.0f)},
                {0.6f, {{x + 4.0f, 25.0f}, {15.0f, 25.0f}, {15.0f, 26.0f}, {x + 4.0f, 26.0f}}},
                {0.6f, {{x + 5.0f, 27.0f}, {15.0f, 27.0f}, {15.0f, 28.0f}, {x + 5.0f, 28.0f}}}};
        };
        const auto boxRight = [&](float x) {
            return std::vector<BattleLayer>{
                {1.0f, withArc(withArc({{-1.0f, 53.0f}, {-1.0f, 1.0f}}, x - 9.0f, 9.0f, 8.0f, -90.0f, 0.0f), x - 8.0f, 45.0f, 8.0f, 0.0f, 90.0f)},
                {0.6f, withArc(joined(withArc({{-1.0f, 53.0f}, {-1.0f, 52.0f}}, x - 8.0f, 45.0f, 7.0f, 90.0f, 0.0f),
                                      rimTop(x, 45.0f)),
                               x - 8.0f, 45.0f, 8.0f, 0.0f, 90.0f)},
                {0.6f, {{-1.0f, 25.0f}, {x - 6.0f, 25.0f}, {x - 6.0f, 26.0f}, {-1.0f, 26.0f}}},
                {0.6f, {{-1.0f, 27.0f}, {x - 5.0f, 27.0f}, {x - 5.0f, 28.0f}, {-1.0f, 28.0f}}}};
        };
        // The money's and the gauges' ends in the battle's end.
        const std::vector<Point> endLeft{{3.15f, 1.0f}, {9.0f, 1.0f}, {9.0f, 7.0f}, {1.3f, 7.0f}};
        const std::vector<Point> endRight{{-1.0f, 1.0f}, {6.65f, 1.0f}, {4.8f, 7.0f}, {-1.0f, 7.0f}};
        std::vector<BattlePiece> pieces{
            // HP and AP, an enemy's HP, and the dark under the first two.
            {party, 75u, 6u, {{2.5f, {{2.75f, 1.0f}, {74.75f, 1.0f}, {73.1f, 5.0f}, {1.1f, 5.0f}}}}},
            {party, 100u, 6u, {{2.5f, {{1.4f, 1.0f}, {100.4f, 1.0f}, {98.8f, 5.0f}, {-0.2f, 5.0f}}}}},
            {party, 78u, 8u, {{1.0f, {{3.4f, 1.0f}, {76.6f, 1.0f}, {74.4f, 7.0f}, {1.2f, 7.0f}}}}},
            {party, 8u, 10u, {{1.0f, bandLeft}}},
            {party, 8u, 10u, {{1.0f, bandRight}}},
            {party, 12u, 10u, {{1.2f, cell}}},
            // A member's panel, and the line between the face and the numbers.
            {party, 130u, 50u,
             {{2.0f, {{129.10f, 1.00f}, {110.65f, 49.00f}, {14.96f, 49.00f}, {13.61f, 48.50f}, {10.40f,
               47.00f}, {8.01f, 45.50f}, {6.15f, 44.00f}, {4.70f, 42.50f}, {3.58f, 41.00f}, {2.74f,
               39.50f}, {2.16f, 38.00f}, {1.81f, 36.50f}, {1.70f, 35.00f}, {1.72f, 34.00f}, {1.81f,
               32.50f}, {1.97f, 31.00f}, {2.21f, 29.50f}, {2.53f, 28.00f}, {2.93f, 26.50f}, {3.42f,
               25.00f}, {3.99f, 23.50f}, {4.65f, 22.00f}, {5.40f, 20.50f}, {6.26f, 19.00f}, {7.22f,
               17.50f}, {8.30f, 16.00f}, {9.51f, 14.50f}, {10.86f, 13.00f}, {12.37f, 11.50f}, {14.07f,
               10.00f}, {15.99f, 8.50f}, {18.18f, 7.00f}, {20.73f, 5.50f}, {23.78f, 4.00f}, {27.61f,
               2.50f}, {33.13f, 1.00f}}},
              {1.0f, {{48.6f, 2.0f}, {50.3f, 2.0f}, {33.95f, 48.0f}, {32.25f, 48.0f}}}}},
            // The dark behind the face over the suggestions.
            {BattleSheet::Faces, 52u, 50u,
             {{2.0f, {{50.60f, 1.0f}, {33.00f, 49.0f}, {17.44f, 49.0f}, {15.44f, 48.5f}, {11.77f, 47.5f},
               {9.92f, 46.5f}, {8.38f, 45.5f}, {7.17f, 44.5f}, {6.21f, 43.5f}, {5.40f, 42.5f}, {4.74f,
               41.5f}, {4.24f, 40.5f}, {3.43f, 38.5f}, {2.89f, 36.5f}, {2.67f, 34.5f}, {2.65f, 32.5f},
               {2.80f, 30.5f}, {3.15f, 28.5f}, {3.65f, 26.5f}, {4.28f, 24.5f}, {5.24f, 22.5f}, {6.27f,
               20.5f}, {7.45f, 18.5f}, {8.82f, 16.5f}, {10.43f, 14.5f}, {12.27f, 12.5f}, {14.35f, 10.5f},
               {16.72f, 8.5f}, {19.57f, 6.5f}, {21.15f, 5.5f}, {23.21f, 4.5f}, {25.58f, 3.5f}, {28.24f,
               2.5f}, {32.51f, 1.5f}, {36.01f, 1.0f}}}}, 0x25u},
            // The dark bands' round ends: SKIP's, and the corners of the items' (lit on the right and below).
            {party, 12u, 20u, {{1.0f, withArc({{13.0f, 19.0f}, {13.0f, 1.0f}}, 10.0f, 10.0f, 9.0f, 270.0f, 90.0f)}}},
            {party, 12u, 20u, {{1.0f, withArc({{-1.0f, 19.0f}, {-1.0f, 1.0f}}, 0.0f, 10.0f, 9.0f, -90.0f, 90.0f)}}},
            {party, 14u, 15u, {{1.0f, withArc({{15.0f, 1.0f}, {15.0f, 16.0f}, {1.0f, 16.0f}}, 9.0f, 9.0f, 8.0f, 180.0f, 270.0f)}}},
            {party, 14u, 15u,
             {{1.0f, withArc({{13.0f, 16.0f}, {-1.0f, 16.0f}, {-1.0f, 1.0f}}, 4.0f, 9.0f, 8.0f, -90.0f, 0.0f)}, {0.6f, rimTop(13.0f, 16.0f)}}},
            {party, 14u, 13u,
             {{1.0f, withArc({{1.0f, -1.0f}, {15.0f, -1.0f}, {15.0f, 11.0f}}, 9.0f, 3.0f, 8.0f, 90.0f, 180.0f)}, {0.6f, rimFoot(1.0f, 12.0f)}}},
            {party, 14u, 13u,
             {{1.0f, withArc({{-1.0f, 12.0f}, {-1.0f, -1.0f}, {13.0f, -1.0f}}, 5.0f, 4.0f, 8.0f, 0.0f, 90.0f)},
              {0.6f, withArc(joined(withArc({{-1.0f, 12.0f}, {-1.0f, 11.0f}}, 5.0f, 4.0f, 7.0f, 90.0f, 0.0f), {{12.0f, -1.0f}, {13.0f, -1.0f}}),
                             5.0f, 4.0f, 8.0f, 0.0f, 90.0f)}}},
            {party, 4u, 54u, boxStrip(4.0f)},
            {party, 5u, 54u, boxStrip(5.0f)},
            {party, 6u, 54u, boxStrip(6.0f)},
            {party, 8u, 54u, boxStrip(8.0f)},
            {party, 14u, 54u, boxLeft(0.0f)},
            {party, 14u, 54u, boxLeft(1.0f)},
            {party, 14u, 54u, boxRight(12.0f)},
            {party, 14u, 54u, boxRight(13.0f)},
            // The suggestions: the circle about the number, its glow and its ground, and the box's tail.
            {party, 50u, 50u,
             {disc(1.0f, 25.0f, 25.0f, 24.0f), disc(1.5f, 25.0f, 25.0f, 23.0f), disc(1.5f, 25.0f, 25.0f, 22.0f),
              disc(1.0f, 25.0f, 25.0f, 21.0f), disc(2.5f, 25.0f, 25.0f, 20.0f)}, 0x38u},
            {party, 34u, 34u, {disc(0.7f, 17.0f, 17.0f, 15.6f, true)}, 0x38u, 14.0f},
            {party, 22u, 22u, {disc(1.0f, 11.0f, 11.0f, 9.8f)}, 0x38u},
            {party, 14u, 22u,
             {{1.0f, {{1.0f, 1.0f}, {11.4f, 1.0f}, {2.5f, 19.0f}, {1.0f, 19.0f}}},
              {1.0f, {{11.0f, 1.0f}, {12.2f, 1.0f}, {3.0f, 20.0f}, {1.0f, 20.0f}, {1.0f, 19.0f}, {2.4f, 19.0f}}}}},
            // The weapon's: its circle, open at the top right, where its rim goes up to the gauge's frame.
            {party, 46u, 46u,
             {disc(2.5f, 23.0f, 23.0f, 18.5f),
              {1.0f, joined(withArc({}, 23.0f, 23.0f, 22.3f, -59.0f, -360.0f),
                            withArc({{45.0f, 16.6f}, {45.5f, 16.0f}, {47.0f, 15.6f}, {47.0f, 3.7f}, {45.3f, 4.0f}, {44.0f, 5.0f},
                                     {42.7f, 6.6f}, {41.7f, 8.4f}, {40.8f, 10.6f}, {40.2f, 12.6f}, {40.0f, 14.5f}},
                                    23.0f, 23.0f, 17.0f, 0.0f, 301.0f))},
              {0.8f, joined(withArc({}, 23.0f, 23.0f, 21.0f, -62.0f, -360.0f),
                            withArc({{44.0f, 16.6f}, {44.6f, 15.5f}, {47.0f, 14.8f}, {47.0f, 4.8f}, {45.7f, 5.0f}, {44.7f, 5.8f},
                                     {43.5f, 7.3f}, {42.6f, 9.0f}, {41.7f, 11.1f}, {41.2f, 12.9f}, {41.0f, 14.6f}},
                                    23.0f, 23.0f, 18.0f, 0.0f, 298.0f))}}},
            {party, 115u, 17u,
             {{1.0f, {{-1.0f, 4.3f}, {0.0f, 3.6f}, {1.3f, 3.0f}, {113.0f, 3.0f}, {113.0f, 6.6f}, {109.9f, 15.0f}, {1.2f, 15.0f}, {0.0f, 15.5f}, {-1.0f, 16.2f}}},
              {0.8f, {{-1.0f, 5.4f}, {0.0f, 4.7f}, {1.5f, 4.0f}, {112.0f, 4.0f}, {112.0f, 6.4f}, {109.2f, 14.0f}, {-1.0f, 14.0f}}},
              // Its shaded sides: under the top, along the end, the foot.
              {0.8f, {{6.4f, 5.0f}, {111.0f, 5.0f}, {109.3f, 6.0f}, {6.0f, 6.0f}}},
              {0.8f, {{110.9f, 5.0f}, {112.0f, 5.0f}, {112.0f, 6.4f}, {109.2f, 14.0f}, {-1.0f, 14.0f}, {-1.0f, 13.0f}, {108.5f, 13.0f}, {110.9f, 6.3f}}},
              {1.0f, {{7.2f, 6.0f}, {109.1f, 6.0f}, {106.9f, 12.0f}, {5.0f, 12.0f}}},
              {1.0f, {{8.3f, 7.0f}, {107.7f, 7.0f}, {106.2f, 11.0f}, {6.4f, 11.0f}}}}},
            // A smaller gauge, blue, its circle open at the top left and joined at the foot.
            {party, 88u, 6u, {{2.5f, {{2.5f, 1.0f}, {87.4f, 1.0f}, {85.8f, 5.0f}, {0.8f, 5.0f}}}, {0.6f, {{86.4f, 1.0f}, {87.4f, 1.0f}, {85.8f, 5.0f}, {84.8f, 5.0f}}}}},
            {party, 90u, 14u,
             {{1.0f, {{91.0f, 1.0f}, {91.0f, 13.0f}, {0.0f, 13.0f}, {0.0f, 8.4f}, {3.7f, 1.0f}}},
              {0.8f, {{91.0f, 2.0f}, {91.0f, 12.0f}, {1.0f, 12.0f}, {1.0f, 8.8f}, {4.4f, 2.0f}}},
              // Its shaded sides: under the top and along the end, the foot.
              {0.8f, {{91.0f, 3.0f}, {91.0f, 4.0f}, {6.3f, 4.0f}, {3.8f, 9.0f}, {2.8f, 9.0f}, {5.4f, 3.0f}}},
              {0.8f, {{91.0f, 11.0f}, {91.0f, 12.0f}, {1.0f, 12.0f}, {1.8f, 11.0f}}},
              {1.0f, {{91.0f, 4.0f}, {91.0f, 10.0f}, {3.9f, 10.0f}, {3.9f, 8.8f}, {6.3f, 4.0f}}},
              {1.0f, {{91.0f, 5.0f}, {91.0f, 9.0f}, {5.2f, 9.0f}, {7.2f, 5.0f}}}}},
            {party, 34u, 36u,
             {disc(2.5f, 16.5f, 17.5f, 15.6f),
              {1.0f, {{-1.0f, 26.5f}, {4.0f, 26.5f}, {1.5f, 31.5f}, {-1.0f, 31.5f}}},
              {1.0f, joined(withArc({}, 16.5f, 17.5f, 16.5f, -141.0f, 90.0f),
                            withArc({{16.5f, 35.0f}, {-1.0f, 35.0f}, {-1.0f, 31.0f}, {0.8f, 31.0f}, {2.8f, 27.0f}, {-1.0f, 27.0f}, {-1.0f, 23.0f}, {5.8f, 23.0f}},
                                    16.5f, 17.5f, 12.5f, 153.0f, -141.0f))},
              {0.8f, joined(withArc({}, 16.5f, 17.5f, 15.5f, -137.0f, 90.0f),
                            withArc({{15.0f, 34.0f}, {-1.0f, 34.0f}, {-1.0f, 32.0f}, {1.6f, 32.0f}, {4.4f, 26.0f}, {-1.0f, 26.0f}, {-1.0f, 24.0f}, {4.7f, 24.0f}},
                                    16.5f, 17.5f, 13.5f, 151.0f, -137.0f))},
              {0.8f, {{-1.0f, 25.0f}, {3.4f, 25.0f}, {4.4f, 26.0f}, {-1.0f, 26.0f}}},
              {0.8f, {{-1.0f, 33.0f}, {16.5f, 33.0f}, {15.0f, 34.0f}, {-1.0f, 34.0f}}}}},
            // The balloon, its word in it: balloonPicture draws it.
            {party, kBalloonWide, kBalloonHigh, balloon(), 0x38u},
            // The battle's end: the gauges' frames, the corner of the items' frame.
            {end, 8u, 8u, {{1.0f, endLeft}, {1.0f, {{6.0f, 2.0f}, {9.0f, 2.0f}, {9.0f, 6.0f}, {6.0f, 6.0f}}}}},
            {end, 8u, 8u, {{1.0f, endRight}, {1.0f, {{-1.0f, 2.0f}, {2.0f, 2.0f}, {2.0f, 6.0f}, {-1.0f, 6.0f}}}}},
            {end, 72u, 8u,
             {{1.0f, {{3.15f, 1.0f}, {70.65f, 1.0f}, {68.8f, 7.0f}, {1.3f, 7.0f}}},
              {1.0f, {{6.0f, 2.0f}, {66.0f, 2.0f}, {66.0f, 6.0f}, {6.0f, 6.0f}}}}},
            {end, 12u, 14u,
             {{1.0f, withArc(joined(withArc({{8.0f, 15.0f}, {1.0f, 15.0f}}, 9.0f, 9.0f, 8.0f, 180.0f, 270.0f), {{13.0f, 1.0f}, {13.0f, 9.0f}}),
                              12.0f, 13.0f, 4.0f, 270.0f, 180.0f)}}},
            // The frame's side under that corner, as wide as its foot (ui_fit.cpp's joinItemsFrame).
            {end, 10u, 4u, {{1.0f, {{1.0f, -1.0f}, {8.0f, -1.0f}, {8.0f, 5.0f}, {1.0f, 5.0f}}}}},
            // The arrow beside a member's points, red, or blue for one who did not fight.
            {end, 10u, 16u,
             {{1.0f, {{0.5f, 8.0f}, {7.9f, 0.6f}, {9.0f, 0.6f}, {9.0f, 15.4f}, {7.9f, 15.4f}}}, {0.6f, {{3.6f, 8.0f}, {8.0f, 3.6f}, {8.0f, 12.4f}}}}},
            // The money's bag, by its outline alone: moneyBag draws it.
            {BattleSheet::Bag, 31u, 31u, {{1.0f, moneyBag().front().shape}}},
            // The arrows by the name over a member's commands, by their outlines too: kMemberArrows draws them.
            {BattleSheet::Bag, kMemberArrows[0].width, kMemberArrows[0].height,
             {{1.0f, {{-0.2f, 1.6f}, {1.2f, 0.6f}, {9.4f, 8.5f}, {1.2f, 16.0f}, {-0.2f, 15.0f}, {0.8f, 12.5f}, {0.8f, 4.5f}}}}},
            {BattleSheet::Bag, kMemberArrows[1].width, kMemberArrows[1].height,
             {{1.0f, {{10.2f, 1.6f}, {8.8f, 0.6f}, {0.6f, 8.5f}, {8.8f, 16.0f}, {10.2f, 15.0f}, {9.2f, 12.5f}, {9.2f, 4.5f}}}}},
        };
        for (BattlePiece &p : pieces)
        {
            for (size_t i = 0; i < size_t(p.width) * p.height; ++i)
            {
                const float x = float(i % p.width) + 0.5f, y = float(i / p.width) + 0.5f;
                p.covered.push_back(std::any_of(p.layers.begin(), p.layers.end(), [&](const BattleLayer &layer) {
                    const float out = outOf(layer, x, y);
                    return out <= 0.0f && (p.hole == 0.0f || out + layer.radius >= p.hole);
                }));
            }
        }
        return pieces;
    }();
    return kPiecesOf;
}

// The piece these texels are, by the size and the outline: the one whose
// texels are nearest, or none when too many are off. `sheet` empty, any.
const BattlePiece *battlePieceOf(std::optional<BattleSheet> sheet, const uint8_t *texels, uint32_t width, uint32_t height)
{
    const BattlePiece *nearest = nullptr;
    size_t least = 0;
    for (const BattlePiece &p : battlePieces())
    {
        if ((sheet && p.sheet != *sheet) || p.width != width || p.height != height)
        {
            continue;
        }
        size_t off = 0;
        for (size_t i = 0; i < p.covered.size(); ++i)
        {
            off += (texels[i * 4u + 3u] >= p.solid) != p.covered[i];
        }
        // The balloon's word runs past its foot, by its language.
        const bool worded = width == kBalloonWide && height == kBalloonHigh;
        if (off <= battleSlack(width, height) + (worded ? 20u : 0u) && (!nearest || off < least))
        {
            nearest = &p;
            least = off;
        }
    }
    return nearest;
}

std::vector<uint8_t> battlePicture(const std::vector<BattleLayer> &layers, const std::vector<uint8_t> &texels, uint32_t width,
                                   uint32_t height, uint32_t scale, uint32_t larger = 0u)
{
    const auto off = [&](size_t layer, float x, float y) {
        return outOf(layers[layer], x, y);
    };
    // Each layer's colour at the texels' middles, and a glow's alpha.
    std::vector<std::vector<Rgb>> colours(layers.size());
    std::vector<std::vector<float>> glows(layers.size());
    std::vector<float> alphas(layers.size(), 1.0f);
    for (size_t l = 0; l < layers.size(); ++l)
    {
        // Its whole texels, not an edge's; of a thin one, those it covers the most of.
        std::vector<const uint8_t *> own(size_t(width) * height);
        bool any = false;
        for (const float within : {0.49f, 0.25f, 0.15f}) // a line a texel wide has its texels' middles at 0.5
        {
            if (within == (layers[l].radius > 0.0f ? 0.49f : 0.25f))
            {
                continue; // round, that line has few texels so well inside, all at its four sides
            }
            for (size_t i = 0; i < own.size(); ++i)
            {
                const float x = float(i % width) + 0.5f, y = float(i / width) + 0.5f;
                bool mine = (layers[l].fades || texels[i * 4u + 3u] != 0u) && off(l, x, y) <= -within;
                for (size_t over = l + 1u; mine && over < layers.size(); ++over)
                {
                    mine = off(over, x, y) > (layers[l].radius > 0.0f ? within : 0.49f);
                }
                own[i] = mine ? &texels[i * 4u] : nullptr;
                any = any || mine;
            }
            if (any)
            {
                break;
            }
        }
        if (any && !layers[l].fades)
        {
            // The layer's own alpha, most of its texels': the others hold an edge too.
            std::vector<uint8_t> seen;
            for (const uint8_t *t : own)
            {
                if (t)
                {
                    seen.push_back(t[3]);
                }
            }
            std::nth_element(seen.begin(), seen.begin() + std::ptrdiff_t(seen.size() / 2u), seen.end());
            const int most = seen[seen.size() / 2u];
            for (const uint8_t *&t : own)
            {
                t = t && std::abs(t[3] - most) <= most / 10 ? t : nullptr;
            }
        }
        float alpha = 0.0f, count = 0.0f;
        for (const uint8_t *t : own)
        {
            alpha += t ? float(t[3]) : 0.0f;
            count += t ? 1.0f : 0.0f;
        }
        alphas[l] = count > 0.0f ? std::min(alpha / count / 128.0f, 1.0f) : 1.0f;
        colours[l].assign(own.size(), kFrameDark);
        glows[l].assign(layers[l].fades ? own.size() : 0u, 0.0f);
        const float soft = layers[l].soft;
        for (size_t i = 0; i < own.size() && count > 0.0f; ++i)
        {
            // Those near it; where the layer has none, the nearest there are.
            std::array<double, 4> sum{};
            double near = 0.0;
            const int cx = int(i % width), cy = int(i / width);
            for (int reach = int(std::ceil(3.0f * soft)); sum[3] <= 0.0; reach *= 2)
            {
                for (int ty = std::max(cy - reach, 0); ty <= std::min(cy + reach, int(height) - 1); ++ty)
                {
                    for (int tx = std::max(cx - reach, 0); tx <= std::min(cx + reach, int(width) - 1); ++tx)
                    {
                        if (const uint8_t *t = own[size_t(ty) * width + size_t(tx)])
                        {
                            const float dx = float(tx - cx), dy = float(ty - cy);
                            const double w = std::exp(-double(dx * dx + dy * dy) / (2.0 * soft * soft)) + 1e-30, part = layers[l].fades ? w * (t[3] + 1e-3) : w;
                            near += w;
                            sum = {sum[0] + part * t[0], sum[1] + part * t[1], sum[2] + part * t[2], sum[3] + part};
                        }
                    }
                }
            }
            colours[l][i] = {float(sum[0] / sum[3]), float(sum[1] / sum[3]), float(sum[2] / sum[3])};
            if (layers[l].fades)
            {
                glows[l][i] = std::min(float(sum[3] / near / 128.0), 1.0f);
            }
        }
    }
    const auto glowAt = [&](size_t layer, float x, float y) {
        const float u = std::clamp(x - 0.5f, 0.0f, float(width - 1u)), v = std::clamp(y - 0.5f, 0.0f, float(height - 1u));
        const size_t tx = size_t(u), ty = size_t(v), nx = std::min(tx + 1u, size_t(width) - 1u), ny = std::min(ty + 1u, size_t(height) - 1u);
        const std::vector<float> &g = glows[layer];
        const float top = g[ty * width + tx] + (g[ty * width + nx] - g[ty * width + tx]) * (u - float(tx));
        const float bottom = g[ny * width + tx] + (g[ny * width + nx] - g[ny * width + tx]) * (u - float(tx));
        return top + (bottom - top) * (v - float(ty));
    };
    const auto colourAt = [&](size_t layer, float x, float y) {
        const float u = std::clamp(x - 0.5f, 0.0f, float(width - 1u)), v = std::clamp(y - 0.5f, 0.0f, float(height - 1u));
        const size_t tx = size_t(u), ty = size_t(v), nx = std::min(tx + 1u, size_t(width) - 1u), ny = std::min(ty + 1u, size_t(height) - 1u);
        const std::vector<Rgb> &c = colours[layer];
        return mixed(mixed(c[ty * width + tx], c[ty * width + nx], u - float(tx)),
                     mixed(c[ny * width + tx], c[ny * width + nx], u - float(tx)), v - float(ty));
    };
    return sampled(width, height, scale, colourAt(0u, float(width) * 0.5f, float(height) * 0.5f), false, [&](float x, float y) -> Drawn {
        for (size_t l = layers.size(); l-- > 0u;)
        {
            if (off(l, x, y) <= 0.0f)
            {
                return Ink{colourAt(l, x, y), layers[l].fades ? glowAt(l, x, y) : alphas[l]};
            }
        }
        return std::nullopt;
    }, larger);
}

// The balloon with the word the game has in it, for when Typeface letters does
// not draw it: the word's texels, the light ones off the rim and the opaque dark
// ones about them, as they are, and the panel's own put under them.
std::vector<uint8_t> balloonPicture(const std::vector<uint8_t> &texels, uint32_t scale)
{
    std::vector<bool> word(texels.size() / 4u, false);
    std::vector<uint8_t> bare = texels;
    const uint8_t *panel = nullptr;
    for (size_t i = 0; i < word.size(); ++i)
    {
        const float x = float(i % kBalloonWide) + 0.5f, y = float(i / kBalloonWide) + 0.5f;
        const uint8_t *t = &texels[i * 4u];
        const bool inside = outOf(balloon()[1], x, y) > 0.0f && x > 5.0f && y > 5.0f && y < 21.0f;
        word[i] = inside && t[3] >= 0x48u;
        if (inside && !panel && !word[i] && t[3] >= 0x38u && t[0] < 16u)
        {
            panel = t;
        }
    }
    for (size_t i = 0; panel && i < word.size(); ++i)
    {
        if (word[i])
        {
            std::copy(panel, panel + 4, &bare[i * 4u]);
        }
    }
    std::vector<uint8_t> picture = battlePicture(balloon(), bare, kBalloonWide, kBalloonHigh, scale);
    const uint32_t larger = pictureScale(scale), wide = kBalloonWide * larger;
    for (size_t i = 0; i < picture.size() / 4u; ++i)
    {
        const size_t from = i / wide / larger * kBalloonWide + i % wide / larger;
        if (word[from])
        {
            std::copy(&texels[from * 4u], &texels[from * 4u] + 4, &picture[i * 4u]);
        }
    }
    return picture;
}

#include "insectron_frames.inc"

constexpr size_t kFirstSmall = std::size(kPieces), kFirstEdge = kFirstSmall + std::size(kSmall),
                 kFirstArrow = kFirstEdge + std::size(kEdges),
                 kFirstCorner = kFirstArrow + std::size(kArrows), kFirstHole = kFirstCorner + std::size(kCorners),
                 kFirstPanelCorner = kFirstHole + std::size(kHoles),
                 kFirstSilver = kFirstPanelCorner + std::size(kPanelCorners),
                 kFirstBox = kFirstSilver + std::size(kSilvers),
                 kFirstSign = kFirstBox + std::size(kBoxes),
                 kStraightPanel = kFirstSign + std::size(kSigns),               // no table: straightPanel
                 kTag = kStraightPanel + 1u,                                    // nor this: isTag
                 kSunk = kTag + 1u,                                             // sunkOf
                 kOkBox = kSunk + 1u, kOkLight = kOkBox + 1u, kDash = kOkLight + 1u, kRoughLine = kDash + 1u, kRow = kRoughLine + 1u,
                 kButton = kRow + 1u, kBoard = kButton + 1u, kPlan = kBoard + 1u, kBattle = kPlan + 1u,
                 kScrollBar = kBattle + 1u, // scrollBarOf
                 kGauge = kScrollBar + 1u,  // gaugeOf
                 kInsect = kGauge + 1u,     // insectPieceOf
                 kCommandCorner = kInsect + 1u,          // commandCornerOf
                 kCommandStraight = kCommandCorner + 1u, // isCommandStraight
                 kFirstRowEnd = kCommandStraight + 1u,
                 kFirstRoundSign = kFirstRowEnd + std::size(kRowEnds),
                 kFirstFilePiece = kFirstRoundSign + std::size(kRoundSigns);
static_assert(kFirstFilePiece + std::size(kFilePieces) <= 1u << 24u); // the key's three bytes

// A piece of the save menu's or the Factory's edge; `larger` as sampled's.
// The shop's title and the edge under it are two pieces, each toned a little
// apart: over the last rows of one and the first of the other a part's colour
// turns into the one both have where they meet.
constexpr float kSeamRows = 8.0f;
void joinTones(const Silver &s, const Rgb &part, float x, float y, Rgb &colour)
{
    x += s.kind == Silver::Title ? s.hole : 0.0f;
    const float away = s.palette != kShopPalette   ? kSeamRows
                       : s.kind == Silver::Title   ? float(s.height) - y
                       : s.kind == Silver::Rail    ? y
                                                   : kSeamRows;
    if (away >= kSeamRows || x >= 56.0f)
    {
        return;
    }
    constexpr Rgb kSlot{131, 94, 78}, kDark{56, 37, 26};
    const Rgb tone = part == kGold     ? (x > 45.5f ? Rgb{154, 153, 171} : Rgb{138, 137, 153})
                     : part == kDark   ? Rgb{47, 50, 62}
                     : part == kStrip  ? Rgb{69, 75, 99}
                     : part == kSlot   ? Rgb{107, 111, 130}
                     : part == kPlate && x > 24.0f ? Rgb{63, 69, 92}
                     : part == kRib    ? Rgb{68, 74, 98}
                                       : colour;
    const float t = 1.0f - away / kSeamRows, share = t * t * (3.0f - 2.0f * t);
    for (size_t c = 0; c < colour.size(); ++c)
    {
        colour[c] += (tone[c] - colour[c]) * share;
    }
}

// The thin lines of the save menu's, the shop's and the Factory's edge, of one tone each all
// the way, from where they leave the corner's or the title's band; and the rims
// of the edge's holes.
template <typename Plate>
void evenLine(const Silver &s, const Rgb &part, float x, float y, Rgb &colour, const Plate &plate)
{
    const bool edge = s.kind == Silver::Edge || s.kind == Silver::Start || s.kind == Silver::Rail;
    x += s.kind == Silver::Title ? s.hole : 0.0f;
    if (s.palette == kBoardPalette || (!edge && s.kind != Silver::Turn && s.kind != Silver::Title))
    {
        return;
    }
    const LineTones &tones = s.palette == kFactoryPalette ? kFactoryTones : kSilverTones; // the shop's metal is the save menu's
    if (const FromHole hole = fromHole(s, x, y);
        hole.out >= 0.0f && hole.out < 1.0f && (s.kind == Silver::Start || std::abs(hole.x) > 3.0f))
    {
        colour = holeRim(hole.x, hole.y, plate(), tones.rim);
        return;
    }
    if (s.kind == Silver::Turn && x < 24.0f && (part == kRibEdge || part == kRibSide))
    {
        // The rib's foot, as the one it runs into starts in the piece under it.
        const float t = std::clamp((y - 66.0f) / 6.0f, 0.0f, 1.0f);
        colour = mixed(colour, part == kRibEdge ? Rgb{82, 88, 112} : Rgb{48, 53, 69}, t);
        return;
    }
    if (s.kind == Silver::Turn && y > 60.0f && x < 52.0f && part[0] >= kGold[0])
    {
        // The band's cut end, its light going on into the thin line.
        const Rgb end = mixed(tones.gold, tones.light, (part[0] - kGold[0]) / 19.0f);
        colour = mixed(colour, end, (52.0f - x) / 4.0f);
        return;
    }
    if (s.kind == Silver::Title && (part == kLight || part == kShade))
    {
        const Rgb light = mixed(tones.light, tones.gold, (y - 36.0f) / 3.0f);
        colour = mixed(colour, part == kLight ? light : tones.shade, std::clamp((54.0f - x) / 4.0f, 0.0f, 1.0f));
        return;
    }
    constexpr Rgb kLine{56, 37, 26}, kSlot{131, 94, 78}, kUnder{67, 34, 18};
    const bool strip = part == kStrip || part == kUnder, title = s.kind == Silver::Title;
    const Rgb *tone = part == kGold    ? &tones.gold
                      : part == kLine  ? &tones.line
                      : part == kSlot  ? &tones.slot
                      : part == kStrip ? &tones.strip
                      : part == kUnder ? &tones.under
                                       : nullptr;
    if (!tone || (!edge && x >= (strip ? 53.0f : 48.0f)))
    {
        return;
    }
    // The bands' rows; the strip starts under them.
    const float leaves = strip ? (title ? 42.0f : 68.0f) : title ? 39.0f : 44.0f, even = strip ? (title ? 46.0f : 74.0f) : title ? 41.0f : 52.0f;
    const bool stroke = title && part == kGold && (y >= leaves || (x < 47.05f && y >= 37.0f)); // one tone from the band down
    const float t = edge || stroke ? 1.0f : std::clamp((y - leaves) / (even - leaves), 0.0f, 1.0f);
    colour = mixed(colour, *tone, t * t * (3.0f - 2.0f * t));
}

std::vector<uint8_t> silverPicture(const Silver &silver, const std::vector<uint8_t> &texels, uint32_t scale, float stretch,
                                   uint32_t larger = 0u, bool worded = false)
{
    bool own = false;
    // `worded`: a title whose word another drawing goes over (cleanBand).
    const auto part = [&](float x, float y) {
        const std::optional<Rgb> at = silverPart(silver, x, y, own);
        own = own && (!worded || at == kPlate);
        return at;
    };
    Guided guided(texels, silver.width, silver.height, part, byRim, &silver);
    const std::optional<RingTone> ring =
        silver.kind == Silver::Turn ? std::optional<RingTone>(std::in_place, texels, silver.width, silver.height)
                                    : std::nullopt;
    const bool wooden = silver.palette == kBoardPalette || silver.palette == kFactoryPalette;
    return grained(silver.width, silver.height, scale, kFrameDark, false, [&](float x, float y, bool grained) -> Drawn {
        // The game's texels are those of the drawing before its stretch.
        x = std::min(x * stretch, float(silver.width) - 0.01f);
        const std::optional<Rgb> at = part(x, y);
        if (!at)
        {
            return std::nullopt;
        }
        if (const float off = ring ? RingTone::distance(x, y) : 0.0f;
            off >= RingTone::kInner && off < RingTone::kOuter)
        {
            return ring->at(x, y);
        }
        const std::optional<Rgb> texel = own && (silver.palette != kSilverPalette || *at != kGold) ? guided.texel(x, y) : std::nullopt;
        Rgb colour = texel ? *texel : isRivet(*at) ? *at : guided.at(*at, x, y);
        joinTones(silver, *at, x, y, colour);
        evenLine(silver, *at, x, y, colour, [&] { return guided.at(kPlate, x, y); });
        if (grained && wooden && *at == kPlate)
        {
            const uint8_t t[] = {uint8_t(colour[0]), uint8_t(colour[1]), uint8_t(colour[2])};
            const float fine = isBrown(t) || isOlive(t) ? woodFine(x, y, silver.width == kEdgeWide ? kWoodWide : float(silver.width)) : 1.0f; // not the word's texels
            for (float &c : colour)
            {
                c *= fine;
            }
        }
        return colour;
    }, larger);
}

// The Factory's, the shop's and the board's titles stand on a band, and the console's soft
// shadow of the word is printed on it, a stain about the letters drawn anew:
// each row of the band behind the word takes its colour from the columns at the
// word's right, where it is as level and holds no letter. False for another title.
bool cleanBand(const Silver &s, std::vector<uint8_t> &texels)
{
    const bool shop = s.palette == kShopPalette;
    const bool board = s.palette == kBoardPalette; // only what hangs below the word, a "g" or a "j"
    if (s.kind != Silver::Title || (shop ? s.hole > 0.0f : !board && s.palette != kFactoryPalette))
    {
        return false;
    }
    constexpr uint32_t kFirstRow = 31u, kLightRow = 33u, kLastRow = 43u;
    constexpr Rgb kDark{56, 37, 26};
    const uint32_t from = shop ? 100u : board ? 146u : 158u, to = shop ? 111u : board ? 154u : 166u;
    for (uint32_t y = board ? kLightRow - 1u : kFirstRow; y < std::min(kLastRow, s.height); ++y)
    {
        uint8_t *row = &texels[size_t(y) * s.width * 4u];
        uint32_t sum[3] = {};
        for (uint32_t x = from; x < to; ++x)
        {
            for (size_t c = 0; c < 3u; ++c)
            {
                sum[c] += row[x * 4u + c];
            }
        }
        for (uint32_t x = shop ? 44u : board ? 24u : 51u; x < from; ++x)
        {
            bool own = false;
            const std::optional<Rgb> part = silverPart(s, float(x) + 0.5f, float(y) + 0.5f, own);
            // The level edge's dark line, its light and the body; the lines
            // in other rows are the slanted end's.
            const bool level = part && (board ? part == kLight || part == kGold || part == kShade
                                        : y < kLightRow ? part == kDark : part == kGold || (y == kLightRow && part == kLight));
            for (size_t c = 0; c < 3u && level; ++c)
            {
                row[x * 4u + c] = uint8_t(sum[c] / (to - from));
            }
        }
    }
    return true;
}

// The drawing `index`: kPieces', then kSmall's, kEdges', kArrows', kCorners',
// kHoles', kPanelCorners', kSilvers', kBoxes' and kSigns', or a straight one of `width` by `height`.
std::vector<uint8_t> draw(size_t index, uint32_t scale, float stretch, uint32_t width, uint32_t height,
                          const std::vector<uint8_t> &texels, uint64_t texelsHash, uint64_t clut)
{
    if (index == kStraightPanel)
    {
        bool olive = false;
        for (size_t i = 0; i < texels.size(); i += 4u)
        {
            olive = olive || (texels[i + 3u] >= 0x70u && isOlive(&texels[i]));
        }
        const Grain grain(texels, width, height, 66, olive), fine = grain.fine();
        // The chosen tab's middle is a narrow piece stretched under its name,
        // which would smear the grain: its ends (Turn::Tab) go without too.
        const bool stretched = width < 16u;
        return grained(width, height, scale, kFrameDark, false, [&](float x, float y, bool grained) -> Drawn {
            const uint8_t *t = &texels[(size_t(y) * width + size_t(x)) * 4u];
            const bool wood = olive ? isOlive(t) : t[0] >= 66u && isBrown(t);
            return t[3] < 0x40u ? Drawn{}
                   : wood       ? Drawn{(grained && !stretched ? fine : grain).at(x, y)}
                                : Drawn{Rgb{float(t[0]), float(t[1]), float(t[2])}};
        });
    }
    if (index == kTag)
    {
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) { return tagAt(texels.data(), x, y); });
    }
    if (index == kSunk)
    {
        const std::optional<Sunk> sunk = sunkOf(texels.data(), width, height);
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
            return sunk ? sunkAt(*sunk, texels, width, height, x, y) : std::nullopt;
        });
    }
    if (index == kScrollBar)
    {
        const std::optional<ScrollBar> bar = scrollBarOf(texels.data(), width, height);
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
            return bar ? scrollBarAt(*bar, height, x, y) : std::nullopt;
        });
    }
    if (index == kGauge)
    {
        const std::optional<Gauge> gauge = gaugeOf(texels.data(), width, height);
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
            return gauge ? gaugeAt(*gauge, texels, width, x, y) : std::nullopt;
        });
    }
    if (index == kInsect)
    {
        const InsectArt art{texels.data(), int(width), int(height)};
        const std::optional<InsectSheet> sheet = insectSheet(clut);
        const std::optional<InsectPiece> piece = sheet ? insectPieceOf(*sheet, art) : std::nullopt;
        return piece ? insectPicture(*piece, texels, width, height, scale) : std::vector<uint8_t>{};
    }
    if (index == kCommandCorner)
    {
        const PanelCorner *corner = commandCornerOf(texels.data(), width, height);
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
            return corner ? commandCornerAt(*corner, x, y) : std::nullopt;
        });
    }
    if (index == kCommandStraight)
    {
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
            const uint32_t tx = std::min(uint32_t(x), width - 1u), ty = std::min(uint32_t(y), height - 1u);
            const uint8_t *t = &texels[(size_t(ty) * width + tx) * 4u];
            return t[3] < 0x40u ? Drawn{} : Drawn{Rgb{float(t[0]), float(t[1]), float(t[2])}};
        });
    }
    if (index == kOkBox)
    {
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) { return okBoxAt(texels, width, height, x, y); });
    }
    if (index == kOkLight)
    {
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) { return okLightAt(texels, width, height, x, y); });
    }
    if (const Ground *ground = index == kBoard ? groundOf(texelsHash, texels.data(), width, height) : nullptr)
    {
        if (plainGround(*ground))
        {
            return groundPicture(texels.data(), width, height, scale);
        }
        const Smooth mottling(texels.data(), width, height, 1.0f, 1.0f, [](const uint8_t *) { return true; });
        return grained(width, height, scale, kFrameDark, false,
                       [&](float x, float y, bool fine) { return groundAt(*ground, mottling, x, y, fine); });
    }
    if (index == kBoard)
    {
        const Tile *tile = width == kTileSide && height == kTileSide ? tileOf(texels.data()) : nullptr;
        const float column = 14.0f + (stretch - 1.0f) * kStretchSteps / kMedalSteps;
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) { return boardAt(texelsHash, tile, texels, width, height, x, y, column); });
    }
    if (index == kBattle)
    {
        const BattlePiece *piece = battlePieceOf(std::nullopt, texels.data(), width, height);
        if (piece && piece->sheet == BattleSheet::Bag && piece->width == kMemberArrows[0].width)
        {
            const Sign &arrow = kMemberArrows[piece->covered[2u * width] ? 0u : 1u]; // the right one's back is at the left
            return sampled(width, height, scale, kFrameDark, false,
                           [&](float x, float y) { return signAt(arrow, texels, x, y); });
        }
        if (piece && piece->sheet == BattleSheet::Bag)
        {
            return sampled(width, height, scale, moneyBag().front().colour, false, [&](float x, float y) -> Drawn {
                const auto top = std::find_if(moneyBag().rbegin(), moneyBag().rend(), [&](const Layer &layer) { return layer.holds(x, y); });
                return top == moneyBag().rend() ? Drawn{} : Drawn{top->colour};
            });
        }
        if (piece && piece->width == kBalloonWide && piece->height == kBalloonHigh)
        {
            return balloonPicture(texels, scale);
        }
        return piece ? battlePicture(piece->layers, texels, width, height, scale) : std::vector<uint8_t>{};
    }
    if (index == kPlan)
    {
        const auto p = std::find_if(std::begin(kPlanPieces), std::end(kPlanPieces),
                                    [&](const PlanPiece &d) { return d.texels == texelsHash; });
        return planPicture(*p, texels, scale);
    }
    if (index == kButton)
    {
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) { return buttonAt(texels, width, x, y); });
    }
    if (index == kDash)
    {
        constexpr Rgb kLit{160, 244, 240};
        const std::optional<Dash> d = dashOf(texels.data(), width, height);
        return sampled(width, height, scale, kLit, false, [&](float x, float y) -> Drawn {
            return d && offBox(x, y, d->left, d->top, d->right, d->bottom, 1.0f).distance <= 0.0f ? Drawn{Ink{kLit}}
                                                                                                  : std::nullopt;
        });
    }
    if (index == kRow)
    {
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) -> Drawn {
            const uint8_t *t = &texels[(size_t(y) * width + size_t(x)) * 4u];
            return t[3] ? Drawn{Rgb{float(t[0]), float(t[1]), float(t[2])}} : std::nullopt;
        });
    }
    if (index == kRoughLine)
    {
        return sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
            return blended(texels, width, height, x, y, [](uint32_t, uint32_t) { return true; });
        });
    }
    if (index >= kFirstFilePiece)
    {
        const FilePiece &piece = kFilePieces[index - kFirstFilePiece];
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) {
                           return piece.kind >= FilePiece::Clock ? iconAt(piece, texels, x, y)
                                                                 : filePieceAt(piece, texels, x, y);
                       });
    }
    if (index >= kFirstRoundSign)
    {
        const RoundSign &sign = kRoundSigns[index - kFirstRoundSign];
        const RoundSignCells cells(figureOf(sign), {sign.across, sign.middle}, width, height);
        const auto zone = [&](float x, float y) -> std::optional<Rgb> {
            const std::optional<Zone> at = cells.at(x, y);
            return at ? std::optional<Rgb>(kZones[size_t(*at)]) : std::nullopt;
        };
        Guided guided(texels, width, height, zone);
        const Rgb ring = guided.at(kZones[size_t(Zone::Ring)], sign.across, sign.middle - 14.5f);
        return sampled(width, height, scale, ring, false, [&](float x, float y) -> Drawn {
            const std::optional<Rgb> at = zone(x, y);
            return !at ? Drawn{} : *at == kZones[size_t(Zone::Ring)] ? Drawn{ring} : Drawn{guided.at(*at, x, y)};
        });
    }
    if (index >= kFirstRowEnd)
    {
        const RowEnd &end = kRowEnds[index - kFirstRowEnd];
        return sampled(width, height, scale, kFrameDark, false,
                       [&](float x, float y) { return rowEndAt(end, texels, x, y); });
    }
    if (index >= kFirstSign)
    {
        const Sign &sign = kSigns[index - kFirstSign];
        return sampled(sign.width, sign.height, scale, kFrameDark, false,
                       [&](float x, float y) { return signAt(sign, texels, x, y); });
    }
    if (index >= kFirstBox)
    {
        const BoxPiece &box = kBoxes[index - kFirstBox];
        if (box.kind == BoxKind::Groove || box.kind == BoxKind::LeaningGroove)
        {
            return sampled(box.width, box.height, scale, kFrameDark, false,
                           [&](float x, float y) { return grooveAt(box, x, y); });
        }
        if (box.kind == BoxKind::Oval)
        {
            float up = 0.0f;
            const auto line = [&](float x, float y) -> std::optional<Rgb> {
                const float depth = ovalDepth(box, x, y, up);
                return depth < 0.0f ? std::nullopt : std::optional<Rgb>(ovalLine(depth, up));
            };
            Guided guided(texels, box.width, box.height, line);
            return sampled(box.width, box.height, scale, kFrameDark, false, [&](float x, float y) -> Drawn {
                const float depth = ovalDepth(box, x, y, up);
                if (depth < 0.0f)
                {
                    return depth > -1.0f ? Drawn{Ink{{19, 19, 19}, 0.46f}} : std::nullopt;
                }
                // The stone is the game's, but for the texels the gold's steps are in.
                const std::optional<Rgb> texel = depth > 9.7f + up ? guided.texel(x, y) : std::nullopt;
                return texel ? *texel : guided.at(ovalLine(depth, up), x, y);
            });
        }
        if (box.palette == kRarePalette)
        {
            return sampled(box.width, box.height, scale, kFrameDark, false,
                           [&](float x, float y) { return rareAt(box, texels, x, y); });
        }
        if (box.palette == kShopPalette && box.kind == BoxKind::Frame)
        {
            return sampled(box.width, box.height, scale, kFrameDark, false,
                           [&](float x, float y) { return shopBoxAt(box, x, y); });
        }
        const auto line = [&](float x, float y) { return boxLine(box, x, y); };
        Guided guided(texels, box.width, box.height, line);
        return sampled(box.width, box.height, scale, kFrameDark, false, [&](float x, float y) -> Drawn {
            const std::optional<Rgb> at = line(x, y);
            return at ? Drawn{guided.at(*at, x, y)} : std::nullopt;
        });
    }
    if (index >= kFirstSilver)
    {
        return silverPicture(kSilvers[index - kFirstSilver], texels, scale, stretch);
    }
    if (index >= kFirstPanelCorner)
    {
        const PanelCorner &corner = kPanelCorners[index - kFirstPanelCorner];
        const Grain grain(texels, corner.width, corner.height, 66, corner.olive), fine = grain.fine();
        return grained(corner.width, corner.height, scale, kFrameDark, false,
                       [&](float x, float y, bool grained) { return panelCornerAt(corner, grained && corner.turn != Turn::Tab ? fine : grain, texels, x, y); });
    }
    if (index >= kFirstHole)
    {
        const Hole &hole = kHoles[index - kFirstHole];
        return sampled(hole.width, hole.height, scale, kFrameDark, false,
                       [&](float x, float y) { return holeAt(hole, x, y); });
    }
    if (index >= kFirstCorner)
    {
        const Corner &corner = kCorners[index - kFirstCorner];
        const Grain grain(texels, corner.width, corner.height, 78), fine = grain.fine();
        return grained(corner.width, corner.height, scale, kFrameDark, false,
                       [&](float x, float y, bool grained) { return cornerPieceAt(corner, (grained ? fine : grain).at(x, y), x, y, stretch); });
    }
    if (index >= kFirstArrow)
    {
        const Arrow &arrow = kArrows[index - kFirstArrow];
        return sampled(arrow.width, arrow.height, scale, kFrameDark, false,
                       [&](float x, float y) { return arrowAt(arrow, x, y); });
    }
    if (index >= kFirstEdge)
    {
        const Edge &edge = kEdges[index - kFirstEdge];
        const Grain grain(texels, edge.width, edge.height, edge.icon ? 84 : 72), fine = grain.fine();
        return grained(edge.width, edge.height, scale, kFrameDark, false,
                       [&](float x, float y, bool grained) { return edgeAt(edge, (grained ? fine : grain).at(x, y), x, y); });
    }
    if (index >= kFirstSmall)
    {
        const Small &small = kSmall[index - kFirstSmall];
        // The European sheets' red has its light side pinker.
        bool european = false;
        for (size_t i = 0; small.red && i < texels.size(); i += 4u)
        {
            european = european || (texels[i] == 187u && texels[i + 1u] == 114u && texels[i + 2u] == 94u);
        }
        return sampled(small.width, small.height, scale, kFrameDark, false, [&](float x, float y) -> Drawn {
            if (small.shape != Shape::Straight)
            {
                return smallAt(small, x, y, european);
            }
            // The ends of Frog Log's rough line, softened as the line is.
            const bool left = small.texels == kRoughEnds[0];
            if (left ? x >= 4.0f : small.texels == kRoughEnds[1] && x < 12.0f)
            {
                return blended(texels, small.width, small.height, x, y,
                               [&](uint32_t tx, uint32_t) { return left ? tx >= 4u : tx < 12u; });
            }
            const uint32_t tx = std::min(uint32_t(x), small.width - 1u);
            const uint32_t ty = std::min(uint32_t(y), small.height - 1u);
            const uint8_t *t = &texels[(size_t(ty) * small.width + tx) * 4u];
            return t[3] < 0x40u ? Drawn{} : Drawn{Rgb{float(t[0]), float(t[1]), float(t[2])}};
        });
    }
    const Piece &piece = kPieces[index];
    const Grain grain(texels, piece.width, piece.height), fine = grain.fine();
    // A bar ends in the golds, everything else in its outline. Half of the
    // pieces are mirrored: their pixels lie about the texels.
    const bool bar = piece.bar.normalX != 0.0f || piece.bar.normalY != 0.0f;
    return grained(piece.width, piece.height, scale, bar ? kGold : kDark, true, [&](float x, float y, bool grained) -> Drawn {
        switch (ringAt(piece, x, y))
        {
        case Paint::Dark: return kDark;
        case Paint::Shade: return kShade;
        case Paint::Gold: return kGold;
        case Paint::Light: return kLight;
        case Paint::Wood: return (grained ? fine : grain).at(x, y);
        case Paint::Clear: break;
        }
        return std::nullopt;
    });
}

// The Factory's, the shop's and the Revelation Flow's art is the same in every language,
// its palettes and the numbers of its colours are not.
struct Twin
{
    uint64_t english, others[4];
};
#include "factory_languages.inc"

// The language a palette of theirs is of, 1 to 4, `clut` then the English one; or 0.
int toEnglish(uint64_t &clut)
{
    for (const Twin &t : kFactoryPalettes)
    {
        if (const auto p = std::find(std::begin(t.others), std::end(t.others), clut); p != std::end(t.others))
        {
            clut = t.english;
            return int(p - std::begin(t.others)) + 1;
        }
    }
    return 0;
}

// An English palette or piece in the language, 0 English (rg::textlanguage::language()'s order).
template <size_t N>
uint64_t inLanguage(const Twin (&table)[N], uint64_t english, int language)
{
    const auto t = std::find_if(std::begin(table), std::end(table), [&](const Twin &d) { return d.english == english; });
    return language > 0 && t != std::end(table) ? t->others[language - 1] : english;
}

// Which drawing a region is, or -1.
int drawingOf(const dq8::gfx::RegionRequest &request)
{
    const auto same = [&](const auto &p) {
        return p.texels == request.texels && p.width == request.width && p.height == request.height;
    };
    const auto in = [&](const auto &table, size_t first, const auto &palette) {
        const auto p = std::find_if(std::begin(table), std::end(table),
                                    [&](const auto &d) { return palette(d) == request.clut && same(d); });
        return p != std::end(table) ? int(first + size_t(p - std::begin(table))) : -1;
    };
    if (const std::optional<InsectSheet> sheet = insectSheet(request.clut))
    {
        // Asked at every draw until its picture is made, and the search of the
        // icons is long: the answers are kept.
        static thread_local std::unordered_map<uint64_t, bool> known;
        uint64_t key = dq8::gfx::regionhash::kSeed;
        for (const uint64_t part : {request.texels, request.clut, uint64_t(request.width) << 32u | request.height})
        {
            key = dq8::gfx::regionhash::step(key, part);
        }
        auto answer = known.find(key);
        if (answer == known.end())
        {
            if (known.size() >= 4096u)
            {
                known.clear();
            }
            const bool ours = insectPieceOf(*sheet, {request.full, int(request.width), int(request.height)}).has_value();
            answer = known.emplace(key, ours).first;
        }
        if (answer->second)
        {
            return int(kInsect);
        }
        if (*sheet != InsectSheet::Trap && *sheet != InsectSheet::Help) // the others are the Insectron's alone
        {
            return -1;
        }
    }
    const auto gold = [](const auto &) { return kPalette; };
    const auto own = [](const auto &d) { return d.palette; };
    int at = in(kPieces, 0u, gold);
    at = at < 0 ? in(kSmall, kFirstSmall, own) : at;
    at = at < 0 ? in(kEdges, kFirstEdge, gold) : at;
    at = at < 0 ? in(kCorners, kFirstCorner, gold) : at;
    at = at < 0 ? in(kHoles, kFirstHole, own) : at;
    at = at < 0 ? in(kArrows, kFirstArrow, own) : at;
    at = at < 0 ? in(kPanelCorners, kFirstPanelCorner, [](const auto &c) { return c.olive ? kMaterialsPalette : kPanelPalette; }) : at;
    at = at < 0 ? in(kSilvers, kFirstSilver, own) : at;
    at = at < 0 ? in(kBoxes, kFirstBox, own) : at;
    at = at < 0 ? in(kSigns, kFirstSign, own) : at;
    at = at < 0 ? in(kRowEnds, kFirstRowEnd, own) : at;
    at = at < 0 ? in(kRoundSigns, kFirstRoundSign, own) : at;
    at = at < 0 ? in(kFilePieces, kFirstFilePiece, own) : at;
    if (at < 0 && (request.clut == kRowPalette || request.clut == kPanelPalette || request.clut == kMaterialsPalette) &&
        isRow(request.full, request.width, request.height))
    {
        return int(kRow);
    }
    if (at < 0 && gaugeOf(request.full, request.width, request.height))
    {
        return int(kGauge);
    }
    if (planPiece(request.texels, request.clut, request.width, request.height))
    {
        return int(kPlan);
    }
    if (const std::optional<BattleSheet> sheet = battleSheet(request.clut))
    {
        if (battlePieceOf(sheet, request.full, request.width, request.height))
        {
            return int(kBattle);
        }
        if (*sheet == BattleSheet::Bag && commandCornerOf(request.full, request.width, request.height))
        {
            return int(kCommandCorner);
        }
        if (*sheet == BattleSheet::Bag && isCommandStraight(request.full, request.width, request.height))
        {
            return int(kCommandStraight);
        }
    }
    if (at < 0 && groundOf(request.texels, request.full, request.width, request.height))
    {
        return int(kBoard);
    }
    if (request.clut == kBoardPalette && at < 0)
    {
        return std::find(std::begin(kBoardFrame), std::end(kBoardFrame), request.texels) != std::end(kBoardFrame) ? int(kStraightPanel)
               : request.texels == kPlace                                                                         ? int(kSunk)
               : isBoard(request)                                                                                 ? int(kBoard)
                                                                                                                  : -1;
    }
    if (at < 0 && std::find(std::begin(kTransporterPalettes), std::end(kTransporterPalettes), request.clut) !=
                      std::end(kTransporterPalettes))
    {
        return scrollBarOf(request.full, request.width, request.height) ? int(kScrollBar) : -1;
    }
    if (request.clut == kButtonPalette)
    {
        return request.height == kButtonHigh && request.width >= kButtonLeast ? int(kButton) : -1;
    }
    if (request.clut == kDashPalette)
    {
        return dashOf(request.full, request.width, request.height) ? int(kDash) : -1;
    }
    if (request.clut == kShopPalette && at < 0 &&
        std::find(std::begin(kShopLineEnds), std::end(kShopLineEnds), request.texels) != std::end(kShopLineEnds))
    {
        return int(kRoughLine);
    }
    if (request.clut == kBrownPalette && at < 0)
    {
        return request.texels == kRough                                 ? int(kRoughLine)
               : isOkBox(request.full, request.width, request.height)   ? int(kOkBox)
               : isOkLight(request.full, request.width, request.height) ? int(kOkLight)
                                                                        : -1;
    }
    if (isSunkPalette(request.clut) || request.clut == kNumberPalette ||
        request.clut == kMaterialPalette || request.texels == kRareSlot)
    {
        return sunkOf(request.full, request.width, request.height) ? int(kSunk) : -1;
    }
    if (request.clut == kTagPalette)
    {
        return at >= 0 ? at : isTag(request.full, request.width, request.height) ? int(kTag) : -1;
    }
    return at < 0 && (request.clut == kPanelPalette || request.clut == kMaterialsPalette) &&
                   straightPanel(request.full, request.width, request.height)
               ? int(kStraightPanel)
               : at;
}

std::atomic<bool> g_enabled{false};
std::atomic<uint32_t> g_scale{1u};
std::atomic<int> g_forced{-1}; // RG_MENU_FRAMES, over the menu: -1 unset
bool g_trace = false;
// setCornerStretch, over 1 in steps of 1/kStretchSteps, from -127 to 127.
std::atomic<int> g_stretch[2]{}; // the frame's, the shadow's
constexpr uint32_t kStretchNote = 1u, kMedalNote = 3u; // in rg::pictureCache, 1 and 2 the stretches
std::atomic<int> g_medalColumn{0}; // setMedalColumn's, from 14 in steps of 1/kMedalSteps

// The drawings, made on threads of their own, by a hash of the scale, the piece
// and, the corner's, stretch; from kStraightPanel on, of the texels, palette and
// size too, which those are drawn from.
struct Job
{
    uint64_t key;
    uint32_t scale, piece, stretch, width, height;
    std::vector<uint8_t> texels;
    uint64_t hash, clut; // the texels', the palette's
};
std::mutex g_mutex;
std::condition_variable g_wake;
std::deque<Job> g_queue, g_ahead; // g_ahead: what no draw waits for, after the rest
std::unordered_set<uint64_t> g_asked;
std::unordered_map<uint64_t, std::vector<uint8_t>> g_ready;

void drawer()
{
    curveTop(), curveFoot(), insectIcons(); // before lookup() asks for them
    for (;;)
    {
        Job job;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait(lock, [] { return !g_queue.empty() || !g_ahead.empty(); });
            std::deque<Job> &from = g_queue.empty() ? g_ahead : g_queue;
            job = std::move(from.front());
            from.pop_front();
        }
        const uint32_t scale = job.scale, piece = job.piece;
        const float stretch = 1.0f + float(int(job.stretch) - 128) / kStretchSteps;
        const auto begun = std::chrono::steady_clock::now();
        std::vector<uint8_t> picture = draw(piece, scale, stretch, job.width, job.height, job.texels, job.hash, job.clut);
        if (g_trace)
        {
            std::fprintf(stderr, "[frames] piece %u drawn at %ux in %.1f ms\n", piece, scale,
                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count());
        }
        rg::pictureCache::Picture kept{job.width * pictureScale(scale), job.height * pictureScale(scale), false,
                                       std::move(picture)};
        {
            std::lock_guard lock(g_mutex);
            g_ready[job.key] = kept.bytes;
        }
        rg::pictureCache::keep(rg::pictureCache::Maker::Frames, job.key, scale, kept);
    }
}

// The members' cards' palette, kPalette, in German, French, Italian and
// Spanish: gaugeOf knows their gauges by the colours.
constexpr uint64_t kCardPalettes[] = {0x3EC15F67781A076Dull, 0x8D7119B9A1FFE2A5ull, 0xDF11E32B53518EE7ull,
                                      0xFA0B45B6270DE8CEull};

bool wantedPalette(uint64_t clut)
{
    toEnglish(clut);
    return (clut == kPalette || clut == kPanelPalette || clut == kTagPalette || clut == kSilverPalette ||
            clut == kShopPalette || clut == kGreenPalette || clut == kRarePalette || clut == kBrownPalette ||
            isSunkPalette(clut) || clut == kNumberPalette || clut == kRecorderPalette || clut == kDashPalette ||
            clut == kRowPalette || clut == kFactoryPalette || clut == kMaterialsPalette ||
            clut == kPlanPalette || clut == kPlanBoxPalette || clut == kMaterialPalette || clut == kButtonPalette || clut == kBoardPalette ||
            battleSheet(clut) || insectSheet(clut) ||
            clut == kArrows[0].palette || clut == kArrows[1].palette ||
            std::find(std::begin(kCardPalettes), std::end(kCardPalettes), clut) != std::end(kCardPalettes) ||
            std::find(std::begin(kTransporterPalettes), std::end(kTransporterPalettes), clut) != std::end(kTransporterPalettes)) &&
           g_enabled.load(std::memory_order_relaxed);
}

int lookup(const dq8::gfx::RegionRequest &asked, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    if (asked.whole || asked.border || asked.shadow || !asked.full ||
        asked.scale < 2u || asked.scale > 8u || !g_enabled.load(std::memory_order_relaxed))
    {
        return dq8::gfx::kRegionNone;
    }
    dq8::gfx::RegionRequest request = asked;
    const int language = toEnglish(request.clut);
    if (language)
    {
        const auto t = std::find_if(std::begin(kFactoryTwins), std::end(kFactoryTwins),
                                    [&](const Twin &d) { return d.others[language - 1] == asked.texels; });
        request.texels = t != std::end(kFactoryTwins) ? t->english : asked.texels;
    }
    const int drawing = drawingOf(request);
    if (drawing < 0)
    {
        return dq8::gfx::kRegionNone;
    }
    const bool corner = size_t(drawing) >= kFirstCorner && size_t(drawing) < kFirstHole;
    // The shadow is cut a column before the frame (kCorners).
    const bool shadow = corner && kCorners[size_t(drawing) - kFirstCorner].column == 0.0f;
    const bool silver = size_t(drawing) == kFirstSilver;
    const bool medal = size_t(drawing) == kBoard && request.texels == kMedal;
    const uint32_t stretch = uint32_t(128 + (medal              ? g_medalColumn.load(std::memory_order_relaxed)
                                             : corner || silver ? g_stretch[shadow].load(std::memory_order_relaxed)
                                                                : 0));
    uint64_t key = dq8::gfx::regionhash::step(dq8::gfx::regionhash::kSeed,
                                             uint64_t(stretch) << 32u | uint64_t(drawing) << 8u | request.scale);
    if (size_t(drawing) >= kStraightPanel)
    {
        for (const uint64_t part : {request.texels, request.clut, uint64_t(request.width) << 32u | request.height})
        {
            key = dq8::gfx::regionhash::step(key, part);
        }
    }
    if (language)
    {
        // A piece may hold a word.
        key = dq8::gfx::regionhash::step(key, uint64_t(language));
    }
    width = request.width * pictureScale(request.scale);
    height = request.height * pictureScale(request.scale);
    std::unique_lock lock(g_mutex);
    auto ready = g_ready.find(key);
    if (rg::pictureCache::Picture kept; ready == g_ready.end() &&
        rg::pictureCache::find(rg::pictureCache::Maker::Frames, key, kept) && kept.width == width && kept.height == height)
    {
        ready = g_ready.emplace(key, std::move(kept.bytes)).first;
    }
    // A panel's ground is not waited for: it was a hole in the panel, and the
    // game cuts its last tile to a new width at each step of its opening.
    if (const Ground *ground = ready == g_ready.end() && size_t(drawing) == kBoard
                                   ? groundOf(request.texels, request.full, request.width, request.height)
                                   : nullptr;
        ground && plainGround(*ground))
    {
        lock.unlock();
        const auto begun = std::chrono::steady_clock::now();
        std::vector<uint8_t> made = groundPicture(request.full, request.width, request.height, request.scale);
        if (g_trace)
        {
            std::fprintf(stderr, "[frames] ground %ux%u drawn at %ux in %.1f ms\n", request.width, request.height, request.scale,
                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count());
        }
        lock.lock();
        ready = g_ready.insert_or_assign(key, std::move(made)).first;
    }
    if (ready != g_ready.end())
    {
        if (!request.ahead)
        {
            rgba = ready->second;
        }
        // Whole: the game mirrors the pieces to close the ring.
        return dq8::gfx::kRegionReady | dq8::gfx::kRegionUnmasked;
    }
    if (g_asked.insert(key).second)
    {
        (request.ahead ? g_ahead : g_queue)
            .push_back({key, request.scale, uint32_t(drawing), stretch, request.width, request.height,
                        {request.full, request.full + size_t(request.width) * request.height * 4u}, request.texels, request.clut});
        g_wake.notify_one();
    }
    else if (!request.ahead)
    {
        // Asked for ahead, and now a draw waits for it.
        const auto ahead = std::find_if(g_ahead.begin(), g_ahead.end(), [&](const Job &job) { return job.key == key; });
        if (ahead != g_ahead.end())
        {
            g_queue.push_back(std::move(*ahead));
            g_ahead.erase(ahead);
        }
    }
    return dq8::gfx::kRegionPending;
}

// The frame about "Press", its button and two arrows, in pictures of many palettes,
// a language's each: known by its lines, silver ones or the Factory's gold.
struct PressMetal
{
    Rgb lit, dim, top, middle, foot; // the sides' two lines, the three along
};
constexpr PressMetal kPressMetals[] = {
    {{205, 205, 220}, {129, 129, 142}, {207, 207, 221}, {191, 191, 210}, {121, 121, 133}},
    {{226, 206, 161}, {150, 130, 85}, {228, 208, 163}, {212, 192, 147}, {141, 121, 76}},
};
// Its outline's edges, or none.
struct PressBox
{
    int left, top, right, bottom;
    const PressMetal *metal;
};
// `middle`: a row across its sides.
std::optional<PressBox> pressBoxOf(const PressMetal &metal, const uint8_t *texels, int width, int height, int middle)
{
    const uint8_t lit = uint8_t(metal.lit[0]), dim = uint8_t(metal.dim[0]);
    const uint8_t kSide[] = {30, 30, lit, dim, 30}, kOther[] = {30, 30, dim, lit, 30};
    const uint8_t kAlong[] = {30, uint8_t(metal.top[0]), uint8_t(metal.middle[0]), uint8_t(metal.foot[0]), 30};
    constexpr int kLines = 5, kLeastWide = 40, kLeastHigh = 20;
    const auto texel = [&](int x, int y) { return &texels[(size_t(y) * size_t(width) + size_t(x)) * 4u]; };
    const auto opaque = [&](int x, int y) { return texel(x, y)[3] >= 0x70u; };
    const auto alike = [&](int x, int y, uint8_t red) { return opaque(x, y) && std::abs(int(texel(x, y)[0]) - red) <= 4; };
    if (width < kLeastWide || height < kLeastHigh)
    {
        return std::nullopt;
    }
    PressBox b{0, 0, width, height, &metal};
    while (b.left < width && !opaque(b.left, middle))
    {
        ++b.left;
    }
    while (b.right > b.left && !opaque(b.right - 1, middle))
    {
        --b.right;
    }
    // The European pictures' frame is larger than what the game shows of it
    // under a card: its last columns and rows missing.
    for (int missing = 1; missing <= 2 && b.right == width; ++missing)
    {
        bool cut = true;
        for (int i = missing; i < kLines; ++i)
        {
            cut = cut && alike(width - 1 - i + missing, middle, kOther[i]);
        }
        b.right += cut ? missing : 0;
    }
    if (b.right - b.left < kLeastWide)
    {
        return std::nullopt;
    }
    const int column = b.left + 2 * kLines;
    while (b.top < height && !opaque(column, b.top))
    {
        ++b.top;
    }
    while (b.bottom > b.top && !opaque(column, b.bottom - 1))
    {
        --b.bottom;
    }
    for (int shown = 1; shown < kLines && b.bottom == height; ++shown)
    {
        bool cut = true;
        for (int i = 0; i < shown; ++i)
        {
            cut = cut && alike(column, height - shown + i, kAlong[i]);
        }
        if (cut && (shown > 1 || !alike(column, height - 2, kAlong[3])))
        {
            b.bottom = height + kLines - shown;
        }
    }
    if (b.bottom - b.top < kLeastHigh)
    {
        return std::nullopt;
    }
    for (int i = 0; i < kLines; ++i)
    {
        if (!alike(b.left + i, middle, kSide[i]) || (b.right - 1 - i < width && !alike(b.right - 1 - i, middle, kOther[i])) ||
            !alike(column, b.top + i, kAlong[i]) ||
            (b.bottom - kLines + i < height && !alike(column, b.bottom - kLines + i, kAlong[i])))
        {
            return std::nullopt;
        }
    }
    return b;
}

std::optional<PressBox> pressBoxOf(const uint8_t *texels, int width, int height)
{
    const auto empty = [&](int y) {
        const uint8_t *row = &texels[size_t(y) * size_t(width) * 4u];
        int x = 0;
        while (x < width && row[x * 4 + 3] < 0x70u)
        {
            ++x;
        }
        return x == width;
    };
    // The Factory's picture is taller than its frame, which lies at the top.
    int first = 0, last = height;
    while (first < last && empty(first))
    {
        ++first;
    }
    while (last > first && empty(last - 1))
    {
        --last;
    }
    if (first == last)
    {
        return std::nullopt;
    }
    for (const PressMetal &metal : kPressMetals)
    {
        for (const int middle : {height / 2, (first + last) / 2})
        {
            if (const std::optional<PressBox> box = pressBoxOf(metal, texels, width, height, middle))
            {
                return box;
            }
        }
    }
    return std::nullopt;
}

// The frame at a point, `ground` inside it.
Drawn pressFrameAt(const PressBox &b, const Rgb &ground, float x, float y)
{
    const PressMetal &metal = *b.metal;
    const float left = float(b.left), top = float(b.top), right = float(b.right), bottom = float(b.bottom);
    if (offBox(x, y, left, top, right, bottom, 4.0f).distance > 0.0f)
    {
        return std::nullopt;
    }
    const Off off = offBox(x, y, left + 2.0f, top + 1.0f, right - 2.0f, bottom - 1.0f, 2.8f);
    if (off.distance > 0.0f)
    {
        return kFrameDark;
    }
    if (offBox(x, y, left + 5.0f, top + 5.0f, right - 5.0f, bottom - 5.0f, 1.0f).distance <= 0.0f)
    {
        return ground;
    }
    if (offBox(x, y, left + 4.0f, top + 4.0f, right - 4.0f, bottom - 4.0f, 1.3f).distance <= 0.0f)
    {
        return kFrameDark;
    }
    // Two lines at the sides, three along; the light from the upper left.
    const float share = off.y * off.y, deep = std::clamp(-off.distance / (2.0f + share), 0.0f, 0.999f);
    const float across = off.x < 0.0f ? deep : 1.0f - deep, down = off.y < 0.0f ? deep : 1.0f - deep;
    const Rgb &side = across < 0.5f ? metal.lit : metal.dim;
    const Rgb &along = down < 1.0f / 3.0f ? metal.top : down < 2.0f / 3.0f ? metal.middle : metal.foot;
    Rgb colour;
    for (size_t c = 0; c < colour.size(); ++c)
    {
        colour[c] = side[c] + (along[c] - side[c]) * share;
    }
    return Ink{colour};
}

// The two arrows at the frame's right, each a dark blue triangle, lighter
// towards its tip's row, with a pale one in it. Known by three texels.
constexpr int kPressArrowApart = 9; // from one's left side to the other's
constexpr int kPressArrowWide = 9, kPressArrowHigh = 14;
struct Texel
{
    int x, y;
};
// Where the first one starts, its place in the frame a language's own.
std::optional<Texel> pressArrowsAt(const PressBox &b, const uint8_t *texels, int width, int height)
{
    for (int top = b.top + 5; top + kPressArrowHigh <= std::min(b.bottom - 5, height); ++top)
    {
        for (int left = std::max(b.right - 32, b.left); left <= b.right - 22; ++left)
        {
            const auto arrow = [&](int from) {
                const auto alike = [&](int x, int y, const Rgb &colour) {
                    const uint8_t *t = &texels[(size_t(top + y) * size_t(width) + size_t(from + x)) * 4u];
                    return std::abs(t[0] - colour[0]) <= 4.0f && std::abs(t[1] - colour[1]) <= 4.0f &&
                           std::abs(t[2] - colour[2]) <= 4.0f;
                };
                return from + kPressArrowWide <= width && alike(0, 0, {30, 81, 121}) && alike(2, 6, {137, 210, 240}) &&
                       alike(7, 7, {56, 149, 220});
            };
            if (arrow(left) && arrow(left + kPressArrowApart))
            {
                return Texel{left, top};
            }
        }
    }
    return std::nullopt;
}
Drawn pressArrowAt(const Texel &first, const Rgb &ground, float x, float y)
{
    constexpr float kHigh = float(kPressArrowHigh) * 0.5f, kTip = 8.35f;
    constexpr Rgb kPale{137, 210, 240}, kEnd{29, 78, 117}, kLit{56, 150, 222};
    const float away = std::abs(y - float(first.y) - kHigh);
    x -= float(first.x);
    x -= x < float(kPressArrowApart) ? 0.0f : float(kPressArrowApart);
    if (x < 0.0f || away > kHigh || x > kTip * (1.0f - away / (kHigh + 0.6f)))
    {
        return ground;
    }
    if (x >= 1.0f && x < 5.4f - away * 1.1f)
    {
        return kPale;
    }
    const float share = std::pow(1.0f - away / kHigh, 0.75f);
    Rgb colour;
    for (size_t c = 0; c < colour.size(); ++c)
    {
        colour[c] = kEnd[c] + (kLit[c] - kEnd[c]) * share;
    }
    return colour;
}

// Under the tag's word, the Factory's and the board's titles, the plan's words
// the battle's "Suggestions" and the Insectron's "VS" and plates, for
// Typeface letters.
void drawTagUnder(uint64_t clut, uint32_t, uint32_t, uint32_t width, uint32_t height, uint32_t scale,
                  const uint8_t *texels, std::vector<uint8_t> &under)
{
    toEnglish(clut);
    if (clut == kTagPalette && g_enabled.load(std::memory_order_relaxed) && isTag(texels, width, height) &&
        under.size() == size_t(width) * scale * height * scale * 4u)
    {
        under = sampled(width, height, scale, kFrameDark, false,
                        [&](float x, float y) { return tagAt(texels, x, y); }, scale);
    }
    if (battleSheet(clut) == BattleSheet::Panel && width == kBalloonWide && height == kBalloonHigh &&
        g_enabled.load(std::memory_order_relaxed) && under.size() == size_t(width) * scale * height * scale * 4u)
    {
        under = battlePicture(balloon(), std::vector<uint8_t>(texels, texels + size_t(width) * height * 4u), width, height, scale, scale);
    }
    if (insectSheet(clut) == InsectSheet::Main && g_enabled.load(std::memory_order_relaxed) &&
        under.size() == size_t(width) * scale * height * scale * 4u)
    {
        if (const std::optional<InsectPiece> piece = insectWordless({texels, int(width), int(height)}))
        {
            const std::vector<uint8_t> own(texels, texels + size_t(width) * height * 4u);
            under = insectPicture(*piece, own, width, height, scale, scale);
        }
    }
    const auto worded = std::find_if(std::begin(kPlanPieces), std::end(kPlanPieces), [&](const PlanPiece &p) {
        return p.word && p.palette == clut && p.width == width && p.height == height;
    });
    if (worded != std::end(kPlanPieces) && g_enabled.load(std::memory_order_relaxed) &&
        under.size() == size_t(width) * scale * height * scale * 4u)
    {
        const std::vector<uint8_t> own(texels, texels + size_t(width) * height * 4u);
        under = planPicture(*worded, own, scale, scale);
    }
    const auto title = std::find_if(std::begin(kSilvers), std::end(kSilvers), [&](const Silver &s) {
        return s.kind == Silver::Title && s.palette == clut && s.width == width && s.height == height;
    });
    if (title != std::end(kSilvers) && g_enabled.load(std::memory_order_relaxed) &&
        under.size() == size_t(width) * scale * height * scale * 4u)
    {
        std::vector<uint8_t> own(texels, texels + size_t(width) * height * 4u);
        const bool clean = cleanBand(*title, own);
        under = silverPicture(*title, own, scale, 1.0f, scale, clean);
    }
}

// The drawings kept from the runs before, unpacked before a menu asks for
// them all at once.
void prepare()
{
    static std::atomic<uint32_t> prepared{0u};
    const uint32_t scale = g_scale.load(std::memory_order_relaxed);
    if (scale < 2u || !g_enabled.load(std::memory_order_relaxed) || prepared.exchange(scale) == scale)
    {
        return;
    }
    std::thread([scale] {
        // The stretches of the run before, until the menus give theirs.
        for (int i = 0; i < 2; ++i)
        {
            if (int steps = 0, none = 0; rg::pictureCache::noted(kStretchNote + uint32_t(i), steps))
            {
                g_stretch[i].compare_exchange_strong(none, std::clamp(steps, -127, 127));
            }
        }
        if (int steps = 0, none = 0; rg::pictureCache::noted(kMedalNote, steps))
        {
            g_medalColumn.compare_exchange_strong(none, std::clamp(steps, -127, 127));
        }
        rg::pictureCache::each(rg::pictureCache::Maker::Frames, scale, [](uint64_t key, rg::pictureCache::Picture &&kept) {
            std::lock_guard lock(g_mutex);
            g_ready.emplace(key, std::move(kept.bytes));
        });
    }).detach();
}

} // namespace

void installRenderer()
{
    if (const char *forced = std::getenv("RG_MENU_FRAMES"); forced && *forced)
    {
        g_forced = *forced != '0' ? 1 : 0;
        g_enabled = g_forced == 1;
    }
    if (const char *trace = std::getenv("RG_MENU_FRAMES_TRACE"); trace && *trace && *trace != '0')
    {
        g_trace = true;
    }
    for (int i = 0; i < kDrawers; ++i)
    {
        std::thread(drawer).detach();
    }
    rg::texturePack::addFirstSource(&lookup, &wantedPalette, false, true);
    rg::typeface::addKeptArtDrawer(&drawTagUnder, [](uint64_t) { return enabled() ? 1 : 0; });
}

void setEnabled(bool on)
{
    if (const int forced = g_forced.load(); forced >= 0)
    {
        on = forced == 1;
    }
    if (g_enabled.exchange(on, std::memory_order_relaxed) != on)
    {
        prepare();
        rg::typeface::keptArtChanged(); // and the drawings here
    }
}

bool enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

void setScale(uint32_t scale)
{
    if (g_scale.exchange(scale, std::memory_order_relaxed) != scale)
    {
        prepare();
    }
}

uint32_t scale()
{
    return g_scale.load(std::memory_order_relaxed);
}

bool showing()
{
    return enabled() && g_scale.load(std::memory_order_relaxed) > 1u;
}

bool drawsGrounds()
{
    if (!showing())
    {
        return false;
    }
    const int language = rg::textlanguage::language();
    dq8::gfx::RegionRequest whole;
    whole.texels = inLanguage(kFactoryTwins, kWholeGround, language);
    whole.clut = inLanguage(kFactoryPalettes, kBoardPalette, language);
    whole.width = whole.height = kGroundHigh;
    whole.scale = g_scale.load(std::memory_order_relaxed);
    return !rg::texturePack::hasPicture(whole);
}

void drawPressFrame(const uint8_t *texels, uint32_t width, uint32_t height, uint32_t scale, std::vector<uint8_t> &picture)
{
    if (scale < 2u || picture.size() != size_t(width) * scale * height * scale * 4u)
    {
        return;
    }
    const std::optional<PressBox> box = pressBoxOf(texels, int(width), int(height));
    if (!box)
    {
        return;
    }
    constexpr int kLines = 5;
    const uint8_t *in = &texels[(size_t(box->top + kLines + 1) * width + size_t(box->left + kLines + 1)) * 4u];
    const Rgb ground{float(in[0]), float(in[1]), float(in[2])};
    const std::optional<Texel> arrows = pressArrowsAt(*box, texels, int(width), int(height));
    const auto inArrows = [&](float x, float y) {
        return arrows && x >= float(arrows->x) && x < float(arrows->x + kPressArrowApart + kPressArrowWide) &&
               y >= float(arrows->y) && y < float(arrows->y + kPressArrowHigh);
    };
    const std::vector<uint8_t> frame = sampled(width, height, scale, kFrameDark, false, [&](float x, float y) {
        return inArrows(x, y) ? pressArrowAt(*arrows, ground, x, y) : pressFrameAt(*box, ground, x, y);
    }, scale);
    // What is inside the lines stays, but for the texel in each corner and the arrows.
    for (int y = 0; y < int(height); ++y)
    {
        const int beyondY = std::min(y - box->top, box->bottom - 1 - y) - kLines;
        for (int x = 0; x < int(width); ++x)
        {
            const int beyondX = std::min(x - box->left, box->right - 1 - x) - kLines;
            if (std::min(beyondX, beyondY) >= 0 && std::max(beyondX, beyondY) > 0 && !inArrows(float(x), float(y)))
            {
                continue;
            }
            for (uint32_t row = 0; row < scale; ++row)
            {
                const size_t at = ((size_t(y) * scale + row) * width + size_t(x)) * scale * 4u;
                std::copy_n(frame.begin() + std::ptrdiff_t(at), size_t(scale) * 4u, picture.begin() + std::ptrdiff_t(at));
            }
        }
    }
}

void setMedalColumn(float column)
{
    const int steps = std::clamp(int(std::lround((column - 14.0f) * kMedalSteps)), -127, 127);
    rg::pictureCache::note(kMedalNote, steps);
    if (g_medalColumn.exchange(steps, std::memory_order_relaxed) != steps && g_enabled.load(std::memory_order_relaxed))
    {
        rg::texturePack::refresh();
    }
}

void setCornerStretch(bool shadow, float stretch)
{
    const int steps = std::clamp(int(std::lround((stretch - 1.0f) * kStretchSteps)), -127, 127);
    rg::pictureCache::note(kStretchNote + uint32_t(shadow), steps);
    if (g_stretch[shadow].exchange(steps, std::memory_order_relaxed) != steps && g_enabled.load(std::memory_order_relaxed))
    {
        if (g_trace)
        {
            std::fprintf(stderr, "[frames] %s corner's stretch %d\n", shadow ? "shadow" : "frame", steps);
        }
        rg::texturePack::refresh();
    }
}

} // namespace rg::menuframes
