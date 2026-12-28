#include "button_glyphs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "button_art.h"
#include "button_drawings.h"
#include "native_producer.h"
#include "gfx/backends/sdlgpu/sdlgpu_regions.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ps2_memory.h"
#include "scene_timing.h"
#include "texture_pack.h"
#include "typeface_letters.h"

namespace rg::buttons
{
namespace
{

// GaijiLoadImage(archive) copies the picture to 0x4C3180 afresh (at boot
// and with every map's resources; the texture registered stays in use while
// a loading screen shows), and GaijiGetTex answers its texture for each
// special character drawn, which the game sends from that memory.
constexpr uint32_t kGaijiLoadImage = 0x002705A0u;
constexpr uint32_t kGaijiGetTex = 0x00270510u;
constexpr uint32_t kGaijiImage = 0x004C3180u;
constexpr uint32_t kGaijiImageSize = 0x10800u;
// gaiji2.img: an IM3 archive holding one TIM2 picture, its header at +0x60,
// 256x256 8-bit indexed (stored in the GS's PSMT8 order), its 256-colour
// CLUT (CSM1 order) after the pixels.
constexpr uint32_t kTim2 = 0x50u;
constexpr int kWidth = 256;
constexpr int kHeight = 256;
constexpr uint32_t kClutBytes = 256u * 4u;

// The buttons' corner of the picture: L2, L1, R1, R2 along the top, the
// face buttons below.
constexpr int kRegionWidth = 128;
constexpr int kRegionHeight = 42;
using art::Bitmap;
using art::Cell;
using art::kCells;
using art::kFaceSize;
using art::kPlateHeight;
using art::kPlateWidth;
using art::Rgb;
// The templates: the cross's circle and L1's plate, emptied.
constexpr Cell kCircle = kCells[0];
constexpr Cell kPlate = kCells[4];

// The loading screen's "Press X" (LoadingScreenFrame, 0x3435D0) is a
// picture of its own, Loading_01 of rc/loading2_?.img, which
// LoadingScreenLoadImages reads into its arena (0x4E8970, its size after)
// and registers with NameTableRegisterImArchive(table, archive, ...), the
// call returning to 0x344774, which sends its CLUT then: an IM3 archive, its
// count at +0x8 and 0x40-byte entries from +0x10, each a name of 0x20 bytes
// then its TIM2's offset at +0x24. Loading_01 is 128x64, 8-bit; the cross's
// circle, 20x20 at (81, 42), is redrawn before that call as the face buttons
// are, its centre a pixel nearer.
constexpr uint32_t kNameTableRegisterImArchive = 0x001594D0u;
constexpr uint32_t kLoadingArchiveReturn = 0x00344774u;
constexpr uint32_t kLoadingArena = 0x004E8970u;
constexpr char kLoadingPicture[] = "Loading_01";
constexpr int kLoadingWidth = 128;
constexpr int kLoadingHeight = 64;
// FNV-1a of the cross's 400 indices as loaded, row by row: drawn over only
// when it is that one.
constexpr uint64_t kLoadingCrossHash = 0x7B28227F944320B0ull;

PS2Runtime::RecompiledFunction g_loadOriginal = nullptr;
PS2Runtime::RecompiledFunction g_getTexOriginal = nullptr;
PS2Runtime::RecompiledFunction g_registerArchiveOriginal = nullptr;
const char *g_dumpPath = nullptr;

// Packed Glyphs, four bits a button: what the presenting thread wants, and
// what the picture has (the game's thread).
std::atomic<uint32_t> g_wanted{0u};
// RG_BUTTONS set what is drawn: the menu's choice does not change it.
bool g_forced = false;
uint32_t g_applied = 0u;
bool g_loaded = false;
// The buttons' corner as loaded, unswizzled.
std::vector<uint8_t> g_original;
// The picture's palette as loaded (rg::typeface::paletteHash256): the
// colours apply() writes change it, and Typeface letters is told it is
// still this picture's (its registered mark).
uint64_t g_loadedPalette = 0u;
// The Key glyphs' labels the presenting thread wants and its count of their
// changes; the count the picture has (the game's thread).
std::mutex g_labelsMutex;
KeyLabels g_wantedLabels{};
// The keys shown in place of the battle's analog stick and "L3", and of the
// pause screens' "START"; empty: the console's.
KeyLabel g_wantedStickKey{}, g_wantedStartKey{};
std::atomic<uint32_t> g_labelsGeneration{0u};
uint32_t g_appliedGeneration = 0u;

// Above 1x (installRenderer): the cells' contents seen, each told by its
// colours (signature), with the button it shows, newest last; the game's
// thread adds them as it loads and redraws the picture, the renderer's
// reads them. The picture's palette, which the renderer's regions name.
struct Known
{
    uint64_t signature;
    size_t cell;
    drawn::Icon icon;
};
constexpr size_t kKnownMost = 64u;
std::mutex g_knownMutex;
std::deque<Known> g_known;
std::atomic<uint64_t> g_palette{0u};
std::atomic<bool> g_drawn{true};
// RG_BUTTON_DRAWINGS_TRACE=1: every region of the picture the renderer asks
// about, and what came of it.
bool g_drawTrace = false;
// The loading screen's picture's palette as last loaded, and its button's
// number among the Known cells (after the buttons' picture's).
std::atomic<uint64_t> g_loadingPalette{0u};
constexpr size_t kLoadingCell = kButtons;

// One texel of a cell's signature: its colour, or nothing where it is
// clear (the renderer's alpha and the CLUT's need not agree past that).
uint64_t signatureStep(uint64_t hash, uint8_t r, uint8_t g, uint8_t b, bool shown)
{
    const uint8_t bytes[4] = {shown ? r : uint8_t(0u), shown ? g : uint8_t(0u), shown ? b : uint8_t(0u),
                              uint8_t(shown ? 1u : 0u)};
    for (const uint8_t byte : bytes)
    {
        hash = (hash ^ byte) * 0x100000001B3ull;
    }
    return hash;
}

void noteKnown(uint64_t signature, size_t cell, const drawn::Icon &icon)
{
    std::lock_guard lock(g_knownMutex);
    // One met again goes to the end: the oldest unmet is the one let go.
    for (auto known = g_known.begin(); known != g_known.end(); ++known)
    {
        if (known->signature == signature && known->cell == cell)
        {
            g_known.erase(known);
            break;
        }
    }
    g_known.push_back({signature, cell, icon});
    if (g_known.size() > kKnownMost)
    {
        g_known.pop_front();
    }
}

uint32_t pack(const Glyphs &glyphs)
{
    uint32_t packed = 0u;
    for (size_t i = 0; i < kButtons; ++i)
    {
        packed |= static_cast<uint32_t>(glyphs[i]) << (i * 4u);
    }
    return packed;
}

Glyph glyphAt(uint32_t packed, size_t i)
{
    return static_cast<Glyph>((packed >> (i * 4u)) & 0xFu);
}

// Where pixel (x, y) of a PSMT8 picture `width` wide stored in the GS's
// order is.
uint32_t swizzled(int x, int y, int width = kWidth)
{
    const int block = (y & ~0xF) * width + (x & ~0xF) * 2;
    const int swap = (((y + 2) >> 2) & 1) * 4;
    const int row = (((y & ~3) >> 1) + (y & 1)) & 7;
    const int column = row * width * 2 + ((x + swap) & 7) * 4;
    const int byte = ((y >> 1) & 1) + ((x >> 2) & 2);
    return static_cast<uint32_t>(block + column + byte);
}

// CSM1 keeps a CLUT's entries 8-15 and 16-23 of every 32 swapped.
int clutEntry(int index)
{
    const int row = index & 31;
    if (row >= 8 && row < 16)
    {
        return index + 8;
    }
    if (row >= 16 && row < 24)
    {
        return index - 8;
    }
    return index;
}

struct Picture
{
    uint8_t *pixels = nullptr;
    uint8_t *clut = nullptr;
};

// The 8-bit TIM2 picture at `tim2`, 256 colours, if it is `width` by
// `height` and lies within `limit` bytes.
bool tim2Picture(uint8_t *rdram, uint32_t tim2, int width, int height, uint32_t limit, Picture &out)
{
    uint8_t *image = getMemPtr(rdram, tim2);
    if (!image || limit < 0x40u || std::memcmp(image, "TIM2", 4) != 0)
    {
        return false;
    }
    const uint8_t *header = image + 0x10;
    uint32_t clutBytes = 0u, pixelBytes = 0u;
    uint16_t headerBytes = 0u, colours = 0u, w = 0u, h = 0u;
    std::memcpy(&clutBytes, header + 0x04, 4);
    std::memcpy(&pixelBytes, header + 0x08, 4);
    std::memcpy(&headerBytes, header + 0x0C, 2);
    std::memcpy(&colours, header + 0x0E, 2);
    std::memcpy(&w, header + 0x14, 2);
    std::memcpy(&h, header + 0x16, 2);
    const uint8_t imageType = header[0x13];
    const uint32_t pixels = 0x10u + headerBytes;
    const uint32_t size = static_cast<uint32_t>(width * height);
    if (clutBytes != kClutBytes || pixelBytes != size || colours != 256u || imageType != 5u || w != width ||
        h != height || pixels + size + kClutBytes > limit)
    {
        return false;
    }
    out.pixels = image + pixels;
    out.clut = image + pixels + size;
    return true;
}

// The loaded picture, if it is the one this knows.
bool picture(uint8_t *rdram, Picture &out)
{
    return tim2Picture(rdram, kGaijiImage + kTim2, kWidth, kHeight, kGaijiImageSize - kTim2, out);
}

// The picture's colour nearest to `rgb` among its opaque ones.
uint8_t nearest(const Picture &pic, Rgb rgb)
{
    int best = 0;
    long bestError = -1;
    for (int index = 0; index < 256; ++index)
    {
        const uint8_t *c = pic.clut + clutEntry(index) * 4;
        if (c[3] < 0x40)
        {
            continue;
        }
        const long dr = c[0] - rgb.r, dg = c[1] - rgb.g, db = c[2] - rgb.b;
        const long error = dr * dr + dg * dg + db * db;
        if (bestError < 0 || error < bestError)
        {
            best = index;
            bestError = error;
        }
    }
    return static_cast<uint8_t>(best);
}

// `rgb` itself, in the last of the picture's colours no pixel of its
// `pixelCount` uses (opaque as `like`), or the nearest when all are in use.
uint8_t exact(const Picture &pic, uint32_t pixelCount, Rgb rgb, uint8_t like)
{
    bool used[256] = {};
    for (uint32_t i = 0; i < pixelCount; ++i)
    {
        used[pic.pixels[i]] = true;
    }
    for (int index = 255; index > 0; --index)
    {
        if (!used[index])
        {
            uint8_t *c = pic.clut + clutEntry(index) * 4;
            c[0] = rgb.r;
            c[1] = rgb.g;
            c[2] = rgb.b;
            c[3] = pic.clut[clutEntry(like) * 4 + 3];
            return static_cast<uint8_t>(index);
        }
    }
    return nearest(pic, rgb);
}

// The region, unswizzled, to draw in.
struct Region
{
    uint8_t at[kRegionHeight][kRegionWidth];
};

uint8_t originalAt(int x, int y)
{
    return g_original[static_cast<size_t>(y) * kRegionWidth + x];
}

// The cells' signatures, `at(x, y)` the corner's indices, noted with the
// buttons they show.
template <typename At>
void noteCells(const Picture &pic, At at, const std::array<drawn::Icon, kButtons> &icons)
{
    for (size_t i = 0; i < kButtons; ++i)
    {
        const Cell &cell = kCells[i];
        const int width = cell.face ? kFaceSize : kPlateWidth;
        const int height = cell.face ? kFaceSize : kPlateHeight;
        uint64_t hash = 0xCBF29CE484222325ull;
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const uint8_t *c = pic.clut + clutEntry(at(cell.x + x, cell.y + y)) * 4;
                hash = signatureStep(hash, c[0], c[1], c[2], c[3] != 0u);
            }
        }
        noteKnown(hash, i, icons[i]);
    }
}

// The loading screen's button's signature (its indices `cell`, as loaded or
// redrawn) noted with what it shows, and the picture's palette.
void noteLoading(const Picture &pic, const uint8_t (&cell)[kLoadingCross][kLoadingCross], const drawn::Icon &icon)
{
    uint64_t hash = 0xCBF29CE484222325ull;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            const uint8_t *c = pic.clut + clutEntry(cell[y][x]) * 4;
            hash = signatureStep(hash, c[0], c[1], c[2], c[3] != 0u);
        }
    }
    noteKnown(hash, kLoadingCell, icon);
    g_loadingPalette.store(rg::typeface::paletteHash256(pic.clut), std::memory_order_relaxed);
}

// The most common index of the template's pixels that `keep` accepts.
template <typename Keep>
uint8_t commonest(const Cell &cell, int width, int height, Keep keep)
{
    std::map<uint8_t, int> counts;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            if (keep(x, y))
            {
                ++counts[originalAt(cell.x + x, cell.y + y)];
            }
        }
    }
    uint8_t best = 0u;
    int bestCount = -1;
    for (const auto &[index, count] : counts)
    {
        if (count > bestCount)
        {
            best = index;
            bestCount = count;
        }
    }
    return best;
}

// A letter's cells at (x0, y0) of `at`, with a one-pixel edge around them.
template <int Height, int Width>
void stamp(uint8_t (&at)[Height][Width], const Bitmap &letter, int x0, int y0, uint8_t colour, uint8_t edge)
{
    const int width = letter.width();
    const auto on = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < width && y < letter.count && letter.rows[y][x] == 'X';
    };
    for (int y = -1; y <= letter.count; ++y)
    {
        for (int x = -1; x <= width; ++x)
        {
            const int px = x0 + x, py = y0 + y;
            if (px < 0 || py < 0 || px >= Width || py >= Height)
            {
                continue;
            }
            if (on(x, y))
            {
                at[py][px] = colour;
                continue;
            }
            bool near = false;
            for (int dy = -1; dy <= 1 && !near; ++dy)
            {
                for (int dx = -1; dx <= 1 && !near; ++dx)
                {
                    near = on(x + dx, y + dy);
                }
            }
            if (near)
            {
                at[py][px] = edge;
            }
        }
    }
}

// The cross's circle, emptied, in `cell`.
void emptyFace(Region &region, const Cell &cell)
{
    const auto distance = [](int x, int y) { return std::hypot(x - 10.5, y - 10.5); };
    const uint8_t fill = commonest(kCircle, kFaceSize, kFaceSize, [&](int x, int y) {
        const double d = distance(x, y);
        return d > 5.5 && d <= 7.6;
    });
    for (int y = 0; y < kFaceSize; ++y)
    {
        for (int x = 0; x < kFaceSize; ++x)
        {
            region.at[cell.y + y][cell.x + x] =
                distance(x, y) <= 7.6 ? fill : originalAt(kCircle.x + x, kCircle.y + y);
        }
    }
}

void drawFace(Region &region, const Picture &pic, const Cell &cell, Glyph glyph)
{
    emptyFace(region, cell);
    const Bitmap letter = art::faceLetter(glyph);
    stamp(region.at, letter, cell.x + art::faceLetterX(letter), cell.y + art::kFaceLetterY,
          nearest(pic, art::faceColour(glyph)), nearest(pic, art::kLetterEdge));
}

// A Key glyph's label as one bitmap: its picture, or its letters side by
// side (large on a plate or alone, small two or three in a circle).
struct Composed
{
    std::vector<std::string> rows;
    std::vector<const char *> pointers;

    Bitmap bitmap()
    {
        pointers.clear();
        for (const std::string &row : rows)
        {
            pointers.push_back(row.c_str());
        }
        return {pointers.data(), static_cast<int>(pointers.size())};
    }
};

Composed compose(const KeyLabel &label, bool plate)
{
    Composed out;
    if (label.icon != KeyIcon::None)
    {
        const Bitmap icon = art::keyIcon(label.icon);
        for (int y = 0; y < icon.count; ++y)
        {
            out.rows.emplace_back(icon.rows[y]);
        }
        return out;
    }
    const size_t length = std::max<size_t>(1u, strnlen(label.text, 3u));
    const bool small = !plate && length > 1u;
    out.rows.assign(small ? 5u : 7u, std::string());
    for (size_t i = 0; i < length; ++i)
    {
        Bitmap letter = art::keyChar(label.text[i], small);
        if (letter.rows == nullptr)
        {
            letter = art::keyChar('?', small);
        }
        for (int y = 0; y < letter.count; ++y)
        {
            if (i > 0u)
            {
                out.rows[y].append(static_cast<size_t>(art::kKeyGap), '.');
            }
            std::string row = letter.rows[y];
            if (!small)
            {
                // Bold, as the game's own letters are: each stroke a pixel
                // wider to the right.
                row.push_back('.');
                for (size_t x = row.size() - 1u; x > 0u; --x)
                {
                    if (row[x - 1u] == 'X')
                    {
                        row[x] = 'X';
                    }
                }
            }
            out.rows[y].append(row);
        }
    }
    return out;
}

// A key as a keyboard's: a light keycap with a dark outline and a darker
// front, its letters or picture dark on the cap; a mouse button as a mouse
// of its own, the button pressed in the game's blue. Both on the clear
// background, not on the PlayStation's circle or plate.
struct KeyColours
{
    uint8_t clear, outline, cap, front, letter, body, pressed;
};

KeyColours keyColours(const Picture &pic, uint8_t clear)
{
    return {clear,
            nearest(pic, art::kKeyOutline),
            nearest(pic, art::kKeyCap),
            nearest(pic, art::kKeyFront),
            nearest(pic, art::kKeyLetter),
            nearest(pic, art::kMouseBody),
            nearest(pic, art::kMousePressed)};
}

// The mouse in the box at (x0, y0), `width` by `height`: an oval, its
// buttons above a line across, split down the middle.
template <int Height, int Width>
void drawMouse(uint8_t (&at)[Height][Width], int x0, int y0, int width, int height, KeyIcon icon,
               const KeyColours &colours)
{
    const int cx = x0 + width / 2 - 1;
    const double cy = y0 + (height - 1) / 2.0;
    // A pixel in from the box's top and bottom, its ends three pixels wide
    // (no one-pixel nub), as the keycaps keep a pixel's margin.
    const double a = (height >= 22 ? 6.0 : 5.0) + 0.5;
    const double b = (height - 3) / 2.0 + 0.35;
    const auto inside = [&](int x, int y) {
        const double dx = (x - cx) / a, dy = (y - cy) / b;
        return dx * dx + dy * dy <= 1.0;
    };
    const int split = static_cast<int>(std::floor(cy - b * 0.25));
    for (int y = y0; y < y0 + height; ++y)
    {
        for (int x = x0; x < x0 + width; ++x)
        {
            if (y < 0 || x < 0 || y >= Height || x >= Width || !inside(x, y))
            {
                continue;
            }
            // Outline where any of the eight around is out: closed at the
            // ends, where four would leave a gap.
            bool edge = false;
            for (int dy = -1; dy <= 1 && !edge; ++dy)
            {
                for (int dx = -1; dx <= 1 && !edge; ++dx)
                {
                    edge = !inside(x + dx, y + dy);
                }
            }
            uint8_t colour = colours.body;
            if (edge || y == split || (y < split && x == cx))
            {
                colour = colours.outline;
            }
            else if (y < split && ((icon == KeyIcon::MouseLeft && x < cx) || (icon == KeyIcon::MouseRight && x > cx)))
            {
                colour = colours.pressed;
            }
            if (icon == KeyIcon::MouseMiddle && y > y0 + 2 && y < split - 1 && x >= cx - 1 && x <= cx + 1)
            {
                colour = colours.pressed;
            }
            at[y][x] = colour;
        }
    }
}

// A keycap in the box at (x0, y0), a pixel in from its sides, with `label`
// on its cap.
template <int Height, int Width>
void drawKeyCap(uint8_t (&at)[Height][Width], int x0, int y0, int width, int height, const KeyLabel &label,
                bool plate, const KeyColours &colours)
{
    const int left = x0 + 1, top = y0 + 1, right = x0 + width - 2, bottom = y0 + height - 2;
    for (int y = top; y <= bottom; ++y)
    {
        for (int x = left; x <= right; ++x)
        {
            const bool corner = (x == left || x == right) && (y == top || y == bottom);
            if (corner)
            {
                continue;
            }
            const bool border = x == left || x == right || y == top || y == bottom;
            at[y][x] = border ? colours.outline : y >= bottom - 2 ? colours.front : colours.cap;
        }
    }
    Composed composed = compose(label, plate);
    const Bitmap bitmap = composed.bitmap();
    const int capWidth = right - left - 1, capHeight = bottom - top - 3;
    stamp(at, bitmap, left + 1 + (capWidth - bitmap.width()) / 2, top + 1 + (capHeight - bitmap.count) / 2,
          colours.letter, colours.cap);
}

bool mouseIcon(KeyIcon icon)
{
    return icon == KeyIcon::MouseLeft || icon == KeyIcon::MouseRight || icon == KeyIcon::MouseMiddle;
}

// A Key glyph in a face's cell or a plate's, on the clear background.
void drawKey(Region &region, const Picture &pic, const Cell &cell, const KeyLabel &label)
{
    const int width = cell.face ? kFaceSize : kPlateWidth;
    const int height = cell.face ? kFaceSize : kPlateHeight;
    const KeyColours colours = keyColours(pic, originalAt(kCircle.x, kCircle.y));
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            region.at[cell.y + y][cell.x + x] = colours.clear;
        }
    }
    if (mouseIcon(label.icon))
    {
        drawMouse(region.at, cell.x, cell.y, width, height, label.icon, colours);
    }
    else
    {
        drawKeyCap(region.at, cell.x, cell.y, width, height, label, !cell.face, colours);
    }
}

// L1's plate, emptied, in `cell`.
void emptyPlate(Region &region, const Picture &pic, const Cell &cell)
{
    const auto onFace = [](int x, int y) {
        return x >= art::kPlateFaceLeft && x <= art::kPlateFaceRight && y >= art::kPlateFaceTop &&
               y <= art::kPlateFaceBottom;
    };
    const uint8_t body = commonest(kPlate, kPlateWidth, kPlateHeight, onFace);
    const uint8_t shade = nearest(pic, art::kPlateShade);
    for (int y = 0; y < kPlateHeight; ++y)
    {
        for (int x = 0; x < kPlateWidth; ++x)
        {
            uint8_t index = originalAt(kPlate.x + x, kPlate.y + y);
            if (onFace(x, y))
            {
                index = body;
            }
            else if (x >= art::kPlateFaceLeft && x <= art::kPlateFaceRight && y == art::kPlateFaceBottom + 1)
            {
                index = shade;
            }
            region.at[cell.y + y][cell.x + x] = index;
        }
    }
}

void drawPlate(Region &region, const Picture &pic, const Cell &cell, Glyph glyph)
{
    emptyPlate(region, pic, cell);
    const uint8_t white = nearest(pic, art::kPlateWhite), edge = nearest(pic, art::kPlateEdge);
    for (const bool second : {false, true})
    {
        stamp(region.at, art::plateLetter(glyph, second), cell.x + art::plateLetterX(glyph, second),
              cell.y + art::kPlateLetterY, white, edge);
    }
}


bool faceGlyph(Glyph glyph)
{
    return glyph == Glyph::A || glyph == Glyph::B || glyph == Glyph::X || glyph == Glyph::Y;
}

bool plateGlyph(Glyph glyph)
{
    return glyph == Glyph::LB || glyph == Glyph::RB || glyph == Glyph::LT || glyph == Glyph::RT;
}

// A plate the game has under that name (L1, R1, L2, R2).
bool ownPlateGlyph(Glyph glyph)
{
    return glyph == Glyph::L1 || glyph == Glyph::R1 || glyph == Glyph::L2 || glyph == Glyph::R2;
}

// The game's plate named by `glyph`, copied into `cell`.
void copyPlate(Region &region, const Cell &cell, Glyph glyph)
{
    const Cell &from = kCells[4u + (static_cast<size_t>(glyph) - static_cast<size_t>(Glyph::L1))];
    for (int y = 0; y < kPlateHeight; ++y)
    {
        for (int x = 0; x < kPlateWidth; ++x)
        {
            region.at[cell.y + y][cell.x + x] = originalAt(from.x + x, from.y + y);
        }
    }
}

void apply(uint8_t *rdram, uint32_t packed)
{
    Picture pic;
    if (!picture(rdram, pic))
    {
        return;
    }
    KeyLabels labels;
    {
        std::lock_guard lock(g_labelsMutex);
        labels = g_wantedLabels;
        g_appliedGeneration = g_labelsGeneration.load(std::memory_order_relaxed);
    }
    Region region;
    for (int y = 0; y < kRegionHeight; ++y)
    {
        for (int x = 0; x < kRegionWidth; ++x)
        {
            region.at[y][x] = originalAt(x, y);
        }
    }
    std::array<drawn::Icon, kButtons> icons;
    for (size_t i = 0; i < kButtons; ++i)
    {
        const Glyph glyph = glyphAt(packed, i);
        const Cell &cell = kCells[i];
        icons[i].ps = static_cast<int>(i);
        if (cell.face && faceGlyph(glyph))
        {
            drawFace(region, pic, cell, glyph);
            icons[i].glyph = glyph;
        }
        else if (!cell.face && plateGlyph(glyph))
        {
            drawPlate(region, pic, cell, glyph);
            icons[i].glyph = glyph;
        }
        else if (!cell.face && ownPlateGlyph(glyph))
        {
            copyPlate(region, cell, glyph);
            icons[i].glyph = glyph;
        }
        else if (glyph == Glyph::Key)
        {
            drawKey(region, pic, cell, labels[i]);
            icons[i].glyph = glyph;
            icons[i].label = labels[i];
        }
    }
    noteCells(pic, [&](int x, int y) { return region.at[y][x]; }, icons);
    for (int y = 0; y < kRegionHeight; ++y)
    {
        for (int x = 0; x < kRegionWidth; ++x)
        {
            pic.pixels[swizzled(x, y)] = region.at[y][x];
        }
    }
    rg::typeface::notePaletteAlias(rg::typeface::paletteHash256(pic.clut), g_loadedPalette);
    // Redrawn in place: hashed in full at its next upload (step B1).
    rg::nativeproducer::touched(getConstMemPtr(rdram, kGaijiImage), kGaijiImageSize);
    g_applied = packed;
    // RG_GAIJI_DUMP's FILE.applied: the picture as drawn.
    if (g_dumpPath)
    {
        if (FILE *out = std::fopen((std::string(g_dumpPath) + ".applied").c_str(), "wb"))
        {
            std::fwrite(getConstMemPtr(rdram, kGaijiImage), 1, kGaijiImageSize, out);
            std::fclose(out);
        }
    }
}

void afterLoad(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    Picture pic;
    if (!picture(rdram, pic))
    {
        std::fprintf(stderr, "[buttons] gaiji2.img is not the picture expected, left as it is\n");
        g_loaded = false;
        return;
    }
    if (g_dumpPath)
    {
        if (FILE *out = std::fopen(g_dumpPath, "wb"))
        {
            std::fwrite(getConstMemPtr(rdram, kGaijiImage), 1, kGaijiImageSize, out);
            std::fclose(out);
        }
    }
    // Loaded afresh: the PlayStation's buttons.
    g_original.resize(static_cast<size_t>(kRegionWidth) * kRegionHeight);
    for (int y = 0; y < kRegionHeight; ++y)
    {
        for (int x = 0; x < kRegionWidth; ++x)
        {
            g_original[static_cast<size_t>(y) * kRegionWidth + x] = pic.pixels[swizzled(x, y)];
        }
    }
    g_loaded = true;
    g_applied = 0u;
    rg::nativeproducer::touched(getConstMemPtr(rdram, kGaijiImage), kGaijiImageSize);
    g_loadedPalette = rg::typeface::paletteHash256(pic.clut);
    g_palette.store(g_loadedPalette, std::memory_order_relaxed);
    std::array<drawn::Icon, kButtons> icons;
    for (size_t i = 0; i < kButtons; ++i)
    {
        icons[i].ps = static_cast<int>(i);
    }
    noteCells(pic, originalAt, icons);
    if (const uint32_t wanted = g_wanted.load(std::memory_order_relaxed); wanted != 0u)
    {
        apply(rdram, wanted);
    }
}

void gaijiLoadImage(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_loadOriginal, rdram, ctx, runtime, &afterLoad, 0u);
}

void gaijiGetTex(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_loaded)
    {
        if (const uint32_t wanted = g_wanted.load(std::memory_order_relaxed);
            wanted != g_applied || g_labelsGeneration.load(std::memory_order_relaxed) != g_appliedGeneration)
        {
            apply(rdram, wanted);
        }
    }
    g_getTexOriginal(rdram, ctx, runtime);
}

// Loading_01 of the loading screen's archive, if it is there.
bool loadingPicture(uint8_t *rdram, uint32_t archive, Picture &out)
{
    uint32_t arena = 0u, arenaSize = 0u, count = 0u;
    const uint8_t *limits = getConstMemPtr(rdram, kLoadingArena);
    if (!limits)
    {
        return false;
    }
    std::memcpy(&arena, limits, 4);
    std::memcpy(&arenaSize, limits + 4, 4);
    const uint8_t *im3 = getConstMemPtr(rdram, archive);
    if (!im3 || archive < arena || archive + 0x10u > arena + arenaSize || std::memcmp(im3, "IM3", 4) != 0)
    {
        return false;
    }
    const uint32_t size = arena + arenaSize - archive;
    std::memcpy(&count, im3 + 8, 4);
    for (uint32_t i = 0; i < count && 0x10u + (i + 1u) * 0x40u <= size; ++i)
    {
        const uint8_t *entry = im3 + 0x10u + i * 0x40u;
        uint32_t offset = 0u;
        std::memcpy(&offset, entry + 0x24, 4);
        if (std::strncmp(reinterpret_cast<const char *>(entry), kLoadingPicture, 0x20) == 0)
        {
            return offset < size &&
                   tim2Picture(rdram, archive + offset, kLoadingWidth, kLoadingHeight, size - offset, out);
        }
    }
    return false;
}

// The loading screen's pictures, before they are registered: its cross as
// the button bound to Cross shows.
void drawLoadingCross(uint8_t *rdram, uint32_t archive)
{
    const Glyph glyph = glyphAt(g_wanted.load(std::memory_order_relaxed), 0);
    Picture pic;
    if (!loadingPicture(rdram, archive, pic))
    {
        return;
    }
    // Redrawn for an Xbox pad's face button or a key; else the console's
    // cross stays (a trigger bound to Cross has no circle to show).
    const bool redrawn = faceGlyph(glyph) || glyph == Glyph::Key;
    uint8_t cell[kLoadingCross][kLoadingCross];
    uint64_t hash = 0xCBF29CE484222325ull;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            cell[y][x] = pic.pixels[swizzled(kLoadingCrossX + x, kLoadingCrossY + y, kLoadingWidth)];
            hash = (hash ^ cell[y][x]) * 0x100000001B3ull;
        }
    }
    if (hash != kLoadingCrossHash)
    {
        if (redrawn)
        {
            std::fprintf(stderr, "[buttons] the loading screen's cross is not the one expected, left as it is\n");
        }
        return;
    }
    if (!redrawn)
    {
        noteLoading(pic, cell, drawn::Icon{});
        return;
    }
    drawn::Icon icon;
    icon.glyph = glyph;
    const auto distance = [](int x, int y) { return std::hypot(x - 9.5, y - 9.5); };
    std::map<uint8_t, int> counts;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            if (const double d = distance(x, y); d > 5.5 && d <= 7.6)
            {
                ++counts[cell[y][x]];
            }
        }
    }
    const uint8_t fill =
        std::max_element(counts.begin(), counts.end(), [](const auto &a, const auto &b) { return a.second < b.second; })
            ->first;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            if (distance(x, y) <= 7.6)
            {
                cell[y][x] = fill;
            }
        }
    }
    const auto put = [&] {
        for (int y = 0; y < kLoadingCross; ++y)
        {
            for (int x = 0; x < kLoadingCross; ++x)
            {
                pic.pixels[swizzled(kLoadingCrossX + x, kLoadingCrossY + y, kLoadingWidth)] = cell[y][x];
            }
        }
    };
    // Its 256 colours are all in use, the cross's blues by the cross alone:
    // emptied, one of them takes the letter's colour. The palette so changed,
    // Typeface letters is told it is still this picture's (the "Press"
    // beside the button keeps its colours).
    const uint64_t originalPalette = rg::typeface::paletteHash256(pic.clut);
    put();
    if (glyph == Glyph::Key)
    {
        // The key on the screen's own background (the cell's corners) where
        // the whole circle was, the screen's pixels around it kept; a mouse's
        // pressed button in the colour the cross's blues leave free.
        KeyLabel label;
        {
            std::lock_guard lock(g_labelsMutex);
            label = g_wantedLabels[0];
        }
        icon.label = label;
        const uint8_t corners[4] = {cell[0][0], cell[0][kLoadingCross - 1], cell[kLoadingCross - 1][0],
                                    cell[kLoadingCross - 1][kLoadingCross - 1]};
        uint8_t background = corners[0];
        for (const uint8_t candidate : corners)
        {
            if (std::count(std::begin(corners), std::end(corners), candidate) >
                std::count(std::begin(corners), std::end(corners), background))
            {
                background = candidate;
            }
        }
        for (int y = 0; y < kLoadingCross; ++y)
        {
            for (int x = 0; x < kLoadingCross; ++x)
            {
                if (distance(x, y) <= kLoadingCross / 2.0)
                {
                    cell[y][x] = background;
                }
            }
        }
        KeyColours colours = keyColours(pic, background);
        if (mouseIcon(label.icon))
        {
            put();
            colours.pressed = exact(pic, kLoadingWidth * kLoadingHeight, art::kMousePressed, background);
            drawMouse(cell, 0, 0, kLoadingCross, kLoadingCross, label.icon, colours);
        }
        else
        {
            drawKeyCap(cell, 0, 0, kLoadingCross, kLoadingCross, label, false, colours);
        }
    }
    else
    {
        const uint8_t colour = exact(pic, kLoadingWidth * kLoadingHeight, art::faceColour(glyph), fill);
        const Bitmap letter = art::faceLetter(glyph);
        stamp(cell, letter, art::faceLetterX(letter) - 1, art::kFaceLetterY - 1, colour,
              nearest(pic, art::kLetterEdge));
    }
    put();
    rg::typeface::notePaletteAlias(rg::typeface::paletteHash256(pic.clut), originalPalette);
    noteLoading(pic, cell, icon);
}

void nameTableRegisterImArchive(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kLoadingArchiveReturn)
    {
        drawLoadingCross(rdram, getRegU32(ctx, 5));
    }
    g_registerArchiveOriginal(rdram, ctx, runtime);
}

// After the text's buttons in the menus' pictures' list
// (tools/buttons/find_places.py, which has their boxes too): the battle's
// analog stick beside "SKIP: L3 button", up and pressed; with a keyboard,
// the key that presses it in its box. Then, in a picture whose words are
// known, what a keyboard with keys for L3 and START changes: "L3" (its key
// takes its place), the piece with "button" (emptied; the pause screens'
// "START button" draws it too), the piece with "START" (its key, at the
// piece's right, by ":Continue") and the stick again (emptied: the battle's
// row reads "SKIP:" and the key).
constexpr size_t kStickUp = kButtons;
constexpr size_t kStickPressed = kButtons + 1u;
constexpr size_t kStickWord = kButtons + 2u;
constexpr size_t kStickButtonWord = kButtons + 3u;
constexpr size_t kStartWord = kButtons + 4u;
constexpr size_t kStickUpWorded = kButtons + 5u;
constexpr size_t kStickPressedWorded = kButtons + 6u;
// The Burning Strike's own picture (chn/common.pac): its row's face buttons,
// 34 texels square, then the signs that fly across the screen, 64 texels
// square; each four in the text's order (Cross, Circle, Square, Triangle).
constexpr size_t kBurningRow = kButtons + 7u;
constexpr size_t kBurningSign = kButtons + 11u;
constexpr size_t kPlaceKinds = kButtons + 15u;

bool wordPlace(size_t button)
{
    return button == kStickWord || button == kStickButtonWord || button == kStartWord;
}

// A menu's picture's button's size in texels: a face button's circle, a
// plate, the analog stick, or a word's piece.
void placeSize(size_t button, uint32_t &width, uint32_t &height)
{
    if (button == kStickWord)
    {
        width = height = 16u;
    }
    else if (button == kStickButtonWord || button == kStartWord)
    {
        width = 76u;
        height = 18u;
    }
    else if (button >= kBurningRow)
    {
        width = height = button >= kBurningSign ? 64u : 34u;
    }
    else if (button >= kStickUp)
    {
        width = uint32_t(drawn::kStickWidth);
        height = uint32_t(drawn::kStickHeight);
    }
    else
    {
        width = button < 4u ? uint32_t(kLoadingCross) : uint32_t(kPlateWidth);
        height = button < 4u ? uint32_t(kLoadingCross) : uint32_t(kPlateHeight);
    }
}

// A button in a piece of a menu's picture: what it shows (icon.ps kStickUp
// or kStickPressed for the analog stick), its top-left texel in the piece (a
// face button's circle, 20 texels square, a plate, or the stick's box), and
// the colour behind it (r, g, b and the GS's alpha; 0 clear).
struct Over
{
    drawn::Icon icon;
    // Signed: a piece may be a strip of the button's box, starting inside it.
    int32_t x, y;
    uint8_t ground[4];
};
// Above 1x: the cells' pictures drawn on a thread of their own (a plate at
// 8x is some milliseconds), each asked by its signature, scale and region
// size; the renderer draws a cell enlarged until its picture is made.
struct DrawJob
{
    uint64_t key;
    drawn::Icon icon;
    uint32_t scale, width, height;
    // A piece of the loading screen's picture (lookupLoading): its texels as
    // the renderer has them, the button's top-left at (buttonX, buttonY) in
    // it; empty for a cell.
    std::vector<uint8_t> texels{};
    uint32_t buttonX = 0u, buttonY = 0u;
    // A piece of a menu's picture (lookupPlaces): the buttons it holds.
    std::vector<Over> overs{};
};
struct Drawing
{
    uint32_t width = 0u, height = 0u;
    std::vector<uint8_t> rgba;
};
std::mutex g_drawMutex;
std::condition_variable g_drawWake;
std::deque<DrawJob> g_drawQueue;
std::unordered_set<uint64_t> g_drawAsked;
std::unordered_map<uint64_t, Drawing> g_drawReady;
constexpr size_t kDrawingsMost = 256u;
// The same for their bytes (a piece of a menu's picture is kept whole).
constexpr size_t kDrawingsBytes = 96u * 1024u * 1024u;
size_t g_drawReadyBytes = 0u;
// A menu's picture's button was handed to the renderer since setGlyphs last
// had it ask again.
std::atomic<bool> g_placesHanded{false};
// installRenderer has run with the drawings on.
std::atomic<bool> g_rendererInstalled{false};

// `texels` (width x height, RGBA) enlarged `scale` times, each a block.
std::vector<uint8_t> enlarged(const uint8_t *texels, uint32_t width, uint32_t height, uint32_t scale)
{
    const uint32_t w = width * scale;
    std::vector<uint8_t> out(size_t(w) * height * scale * 4u);
    for (uint32_t y = 0; y < height * scale; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
        {
            std::memcpy(&out[(size_t(y) * w + x) * 4u], texels + (size_t(y / scale) * width + x / scale) * 4u, 4u);
        }
    }
    return out;
}

// The loading screen's button drawn over `picture` (`pictureWidth` pixels a
// row, alpha 0x80 opaque), its top-left at texel (x, y): the square's pixels
// replaced (the console's are clear past the circle too).
void drawButtonOver(const drawn::Icon &icon, uint32_t scale, uint32_t x, uint32_t y, std::vector<uint8_t> &picture,
                    uint32_t pictureWidth)
{
    std::vector<uint8_t> button;
    if (!drawn::drawLoading(icon, scale, button))
    {
        return;
    }
    const uint32_t side = uint32_t(kLoadingCross) * scale;
    for (uint32_t row = 0; row < side; ++row)
    {
        for (uint32_t column = 0; column < side; ++column)
        {
            const uint8_t *from = &button[(size_t(row) * side + column) * 4u];
            uint8_t *to = &picture[(size_t(y * scale + row) * pictureWidth + x * scale + column) * 4u];
            to[0] = from[0];
            to[1] = from[1];
            to[2] = from[2];
            to[3] = uint8_t((uint32_t(from[3]) * 128u + 127u) / 255u);
        }
    }
}

// The Burning Strike's buttons as drawn (drawn::drawBurning), kept: its
// flying sign is drawn whole and then in slices of its trail, a new slice
// each frame, and each needs the same drawing at once (lookupPlaces).
std::mutex g_burningMutex;
std::unordered_map<uint64_t, std::vector<uint8_t>> g_burning;

uint64_t burningKey(const drawn::Icon &icon, uint32_t scale)
{
    uint64_t key = 0xCBF29CE484222325ull;
    const auto mix = [&key](uint64_t part) { key = (key ^ part) * 0x100000001B3ull; };
    mix(uint64_t(icon.ps));
    mix(uint64_t(icon.glyph));
    mix(uint64_t(icon.label.icon));
    for (const char c : icon.label.text)
    {
        mix(uint64_t(uint8_t(c)));
    }
    mix(scale);
    return key;
}

// The drawing of the place `icon` (ps kBurningRow and up) into `button`;
// with `make` false only if it is kept already. False if there is none.
bool burningArt(const drawn::Icon &icon, uint32_t scale, bool make, std::vector<uint8_t> &button)
{
    const size_t ps = size_t(icon.ps);
    if (ps < kBurningRow || ps >= kPlaceKinds)
    {
        return false;
    }
    const uint64_t key = burningKey(icon, scale);
    {
        std::lock_guard lock(g_burningMutex);
        if (const auto kept = g_burning.find(key); kept != g_burning.end())
        {
            button = kept->second;
            return !button.empty();
        }
    }
    if (!make)
    {
        return false;
    }
    drawn::Icon face = icon;
    face.ps = int((ps - kBurningRow) % 4u);
    uint32_t w = 0u, h = 0u;
    placeSize(ps, w, h);
    if (!drawn::drawBurning(face, int(w), ps >= kBurningSign, scale, button))
    {
        button.clear();
    }
    std::lock_guard lock(g_burningMutex);
    // The eight of a device at a scale; far more is a session changing both.
    if (g_burning.size() >= 64u)
    {
        g_burning.clear();
    }
    g_burning[key] = button;
    return !button.empty();
}

drawn::Icon placeIcon(size_t ps);

// A menu's picture's button drawn over `picture` (as drawButtonOver's). The
// console's button goes first: every texel the game's own button covers
// (its drawing, which is the console's shape) takes the colour behind it,
// so a key, smaller than a circle or a plate, has none of it left around.
// Then the button, laid over what is there (a bar, an arrow beside it).
void drawPlaceOver(const Over &over, uint32_t scale, std::vector<uint8_t> &picture, uint32_t pictureWidth,
                   bool make = true)
{
    const bool face = over.icon.ps < 4;
    const bool stick = over.icon.ps >= int(kStickUp);
    drawn::Icon own;
    own.ps = over.icon.ps;
    std::vector<uint8_t> button, console;
    uint32_t w = 0u, h = 0u;
    placeSize(size_t(over.icon.ps), w, h);
    if (const size_t ps = size_t(over.icon.ps); ps >= kBurningRow)
    {
        // The Burning Strike's: the console's is the whole box.
        if (!burningArt(over.icon, scale, make, button))
        {
            return;
        }
    }
    else if (stick)
    {
        // The analog stick and its words: the console's is the whole box.
        // What goes over it: the stick, a keyboard's key, or nothing.
        const size_t ps = size_t(over.icon.ps);
        const bool key = over.icon.glyph == Glyph::Key;
        bool drawn = false;
        if (!key)
        {
            drawn = !wordPlace(ps) &&
                    drawn::drawStick(ps == kStickPressed || ps == kStickPressedWorded, scale, button);
            if (!drawn)
            {
                return;
            }
        }
        else if (ps == kStickUp || ps == kStickPressed || ps == kStickWord)
        {
            drawn = drawn::drawKeyIn(over.icon, int(w), int(h), scale, button);
        }
        else if (ps == kStartWord)
        {
            // In a square at the piece's right end, a texel inside it: the
            // key's dark edge at the piece's own edge is cut away on the
            // screen (seen in play, 2026-12-09: Enter's key without it).
            std::vector<uint8_t> square;
            const uint32_t in = h - 2u;
            if (drawn::drawKeyIn(over.icon, int(in), int(in), scale, square))
            {
                const size_t side = size_t(in) * scale, row = size_t(w) * scale, margin = scale;
                button.assign(row * size_t(h) * scale * 4u, 0u);
                for (size_t y = 0; y < side; ++y)
                {
                    std::memcpy(&button[((y + margin) * row + row - side - margin) * 4u], &square[y * side * 4u],
                                side * 4u);
                }
                drawn = true;
            }
        }
        if (!drawn)
        {
            button.assign(size_t(w) * scale * h * scale * 4u, 0u);
        }
    }
    else if (!(face ? drawn::drawLoading(over.icon, scale, button) : drawn::draw(over.icon, scale, button)) ||
             !(face ? drawn::drawLoading(own, scale, console) : drawn::draw(own, scale, console)))
    {
        return;
    }
    w *= scale;
    h *= scale;
    // The texel of the picture under the button's (row, column), or null
    // past the piece (a piece that cuts the button's box).
    const int64_t pictureHeight = pictureWidth != 0u ? int64_t(picture.size() / 4u / pictureWidth) : 0;
    const auto at = [&](uint32_t row, uint32_t column) -> uint8_t * {
        const int64_t py = int64_t(over.y) * scale + row, px = int64_t(over.x) * scale + column;
        if (py < 0 || px < 0 || py >= pictureHeight || px >= int64_t(pictureWidth))
        {
            return nullptr;
        }
        return &picture[(size_t(py) * pictureWidth + size_t(px)) * 4u];
    };
    for (uint32_t ty = 0; ty < h; ty += scale)
    {
        for (uint32_t tx = 0; tx < w; tx += scale)
        {
            bool covered = stick;
            for (uint32_t row = ty; row < ty + scale && !covered; ++row)
            {
                for (uint32_t column = tx; column < tx + scale && !covered; ++column)
                {
                    covered = console[(size_t(row) * w + column) * 4u + 3u] != 0u;
                }
            }
            if (!covered)
            {
                continue;
            }
            for (uint32_t row = ty; row < ty + scale; ++row)
            {
                for (uint32_t column = tx; column < tx + scale; ++column)
                {
                    if (uint8_t *to = at(row, column))
                    {
                        std::memcpy(to, over.ground, 4u);
                    }
                }
            }
        }
    }
    for (uint32_t row = 0; row < h; ++row)
    {
        for (uint32_t column = 0; column < w; ++column)
        {
            const uint8_t *from = &button[(size_t(row) * w + column) * 4u];
            uint8_t *to = at(row, column);
            if (to == nullptr)
            {
                continue;
            }
            // Straight alpha, 0 to 255: the button over the texel.
            const uint32_t a = from[3];
            const uint32_t under = std::min<uint32_t>(to[3], 128u) * 255u / 128u;
            const uint32_t rest = under * (255u - a) / 255u;
            const uint32_t alpha = a + rest;
            if (alpha == 0u)
            {
                continue;
            }
            for (int c = 0; c < 3; ++c)
            {
                to[c] = uint8_t((uint32_t(from[c]) * a + uint32_t(to[c]) * rest + alpha / 2u) / alpha);
            }
            to[3] = uint8_t((alpha * 128u + 127u) / 255u);
        }
    }
}

void drawer()
{
    for (;;)
    {
        DrawJob job;
        {
            std::unique_lock lock(g_drawMutex);
            g_drawWake.wait(lock, [] { return !g_drawQueue.empty(); });
            job = std::move(g_drawQueue.front());
            g_drawQueue.pop_front();
        }
        Drawing drawing;
        std::vector<uint8_t> cell;
        if (!job.texels.empty())
        {
            drawing.width = job.width * job.scale;
            drawing.height = job.height * job.scale;
            drawing.rgba = enlarged(job.texels.data(), job.width, job.height, job.scale);
            if (job.overs.empty())
            {
                drawButtonOver(job.icon, job.scale, job.buttonX, job.buttonY, drawing.rgba, drawing.width);
            }
            bool burning = false;
            for (const Over &over : job.overs)
            {
                drawPlaceOver(over, job.scale, drawing.rgba, drawing.width);
                burning = burning || size_t(over.icon.ps) >= kBurningRow;
            }
            // The Burning Strike's others too: ready when their turn comes.
            for (size_t ps = kBurningRow; burning && ps < kPlaceKinds; ++ps)
            {
                std::vector<uint8_t> unused;
                burningArt(placeIcon(ps), job.scale, true, unused);
            }
        }
        else if (drawn::draw(job.icon, job.scale, cell, drawn::Look{.keyToRight = true}))
        {
            // The cell at the region's top-left (a region a texel wider or
            // taller than the cell has clear texels past it), its alpha the
            // GS's (0x80 opaque).
            const uint32_t cw = uint32_t(drawn::cellWidth(job.icon.ps)) * job.scale;
            const uint32_t ch = uint32_t(drawn::cellHeight(job.icon.ps)) * job.scale;
            drawing.width = job.width * job.scale;
            drawing.height = job.height * job.scale;
            drawing.rgba.assign(size_t(drawing.width) * drawing.height * 4u, 0u);
            for (uint32_t y = 0; y < std::min(ch, drawing.height); ++y)
            {
                for (uint32_t x = 0; x < std::min(cw, drawing.width); ++x)
                {
                    const uint8_t *from = &cell[(size_t(y) * cw + x) * 4u];
                    uint8_t *to = &drawing.rgba[(size_t(y) * drawing.width + x) * 4u];
                    to[0] = from[0];
                    to[1] = from[1];
                    to[2] = from[2];
                    to[3] = uint8_t((uint32_t(from[3]) * 128u + 127u) / 255u);
                }
            }
        }
        std::lock_guard lock(g_drawMutex);
        // Far more than the icons of a session at its scales: start over.
        if (g_drawReady.size() >= kDrawingsMost || g_drawReadyBytes + drawing.rgba.size() > kDrawingsBytes)
        {
            g_drawReady.clear();
            g_drawAsked.clear();
            g_drawReadyBytes = 0u;
        }
        g_drawAsked.insert(job.key);
        g_drawReadyBytes += drawing.rgba.size();
        g_drawReady[job.key] = std::move(drawing);
    }
}

template <typename Make>
int drawingFor(uint64_t key, Make make, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba);

int lookupDrawn(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    const uint64_t palette = g_palette.load(std::memory_order_relaxed);
    if (!g_drawn.load(std::memory_order_relaxed) || request.whole || request.border || request.shadow ||
        !request.full || request.scale < 2u || request.scale > 8u || palette == 0u || request.clut != palette)
    {
        return dq8::gfx::kRegionNone;
    }
    // The cell the region is: at its corner, as large or a texel more.
    size_t cell = kButtons;
    for (size_t i = 0; i < kButtons; ++i)
    {
        const uint32_t w = kCells[i].face ? kFaceSize : kPlateWidth;
        const uint32_t h = kCells[i].face ? kFaceSize : kPlateHeight;
        if (request.x == uint32_t(kCells[i].x) && request.y == uint32_t(kCells[i].y) && request.width >= w &&
            request.width <= w + 1u && request.height >= h && request.height <= h + 1u)
        {
            cell = i;
        }
    }
    if (cell == kButtons)
    {
        if (g_drawTrace)
        {
            std::fprintf(stderr, "[buttons] region %ux%u at %u,%u of the picture, no cell\n", request.width,
                         request.height, request.x, request.y);
        }
        return dq8::gfx::kRegionNone;
    }
    const int cw = kCells[cell].face ? kFaceSize : kPlateWidth;
    const int ch = kCells[cell].face ? kFaceSize : kPlateHeight;
    uint64_t signature = 0xCBF29CE484222325ull;
    for (int y = 0; y < ch; ++y)
    {
        for (int x = 0; x < cw; ++x)
        {
            const uint8_t *t = request.full + (size_t(y) * request.width + size_t(x)) * 4u;
            signature = signatureStep(signature, t[0], t[1], t[2], t[3] != 0u);
        }
    }
    drawn::Icon icon;
    bool known = false;
    {
        std::lock_guard lock(g_knownMutex);
        for (auto at = g_known.rbegin(); at != g_known.rend() && !known; ++at)
        {
            if (at->signature == signature && at->cell == cell)
            {
                icon = at->icon;
                known = true;
            }
        }
    }
    if (g_drawTrace)
    {
        std::fprintf(stderr, "[buttons] cell %zu asked, %ux%u at %u,%u, %ux: %s\n", cell, request.width,
                     request.height, request.x, request.y, request.scale,
                     known ? "drawn" : "colours not known");
    }
    if (!known)
    {
        return dq8::gfx::kRegionNone;
    }
    uint64_t key = signature;
    for (const uint64_t part : {uint64_t(cell), uint64_t(request.scale), uint64_t(request.width),
                                uint64_t(request.height)})
    {
        key = (key ^ part) * 0x100000001B3ull;
    }
    return drawingFor(key, [&] { return DrawJob{key, icon, request.scale, request.width, request.height}; }, width,
                      height, rgba);
}

// The loading screen's button in a piece of its picture (`texels` as the
// renderer has them, the piece at (x, y) of the picture, `width` by
// `height`): what it shows, if the piece holds all of it and its colours
// are known.
bool loadingIcon(uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t scale,
                 const uint8_t *texels, drawn::Icon &icon)
{
    const uint64_t palette = g_loadingPalette.load(std::memory_order_relaxed);
    if (!g_drawn.load(std::memory_order_relaxed) || palette == 0u || clut != palette || !texels || scale < 2u ||
        scale > 8u)
    {
        return false;
    }
    const uint32_t bx = uint32_t(kLoadingCrossX), by = uint32_t(kLoadingCrossY), side = uint32_t(kLoadingCross);
    if (bx < x || by < y || bx + side > x + width || by + side > y + height)
    {
        return false;
    }
    uint64_t signature = 0xCBF29CE484222325ull;
    for (uint32_t row = 0; row < side; ++row)
    {
        for (uint32_t column = 0; column < side; ++column)
        {
            const uint8_t *t = texels + (size_t(by - y + row) * width + (bx - x + column)) * 4u;
            signature = signatureStep(signature, t[0], t[1], t[2], t[3] != 0u);
        }
    }
    bool known = false;
    {
        std::lock_guard lock(g_knownMutex);
        for (auto at = g_known.rbegin(); at != g_known.rend() && !known; ++at)
        {
            if (at->signature == signature && at->cell == kLoadingCell)
            {
                icon = at->icon;
                known = true;
            }
        }
    }
    if (g_drawTrace)
    {
        std::fprintf(stderr, "[buttons] the loading screen's button in its piece %ux%u at %u,%u, %ux: %s\n", width,
                     height, x, y, scale, known ? "drawn" : "colours not known");
    }
    return known;
}

// The buttons in the menus' own pictures, copies of the text's art (the
// battle's suggestions, the pause screens' Triangle, the help lines of the
// Factory, the Insectron, the shops, the save screens): each picture's
// palette as the renderer names it, the button's top-left texel (a face
// button's circle, or a plate), the button in the game's order (then the
// battle's analog stick: kStickUp, kStickPressed), and the colour behind
// it. tools/buttons/find_places.py makes the list from the
// disc (the European languages' pictures too), in the palettes' order. A
// picture is told by its palette alone: one put in its place by a mod with
// the same colours and its buttons elsewhere would get them drawn here.
struct Place
{
    uint64_t palette;
    uint16_t x, y;
    uint8_t button;
    uint8_t ground[4];
};
constexpr Place kPlaces[] = {
#include "button_places.inc"
};

// What the button `ps` shows now (as apply() chooses for the text's): the
// controller's or the key's when it has one of that shape, else the game's.
drawn::Icon placeIcon(size_t ps)
{
    if (ps >= kBurningRow)
    {
        // The Burning Strike's: as the text's face button of its sign.
        drawn::Icon icon = placeIcon((ps - kBurningRow) % 4u);
        icon.ps = int(ps);
        return icon;
    }
    drawn::Icon icon;
    icon.ps = int(ps);
    if (ps >= kButtons)
    {
        // The analog stick: the same for every controller, a keyboard's
        // key that presses it.
        std::lock_guard lock(g_labelsMutex);
        const bool stick = g_wantedStickKey != KeyLabel{}, start = g_wantedStartKey != KeyLabel{};
        // The words' places change together or not at all: "button" is
        // both rows'.
        if (ps == kStickUp || ps == kStickPressed ? stick : stick && start)
        {
            icon.glyph = Glyph::Key;
            icon.label = ps == kStartWord ? g_wantedStartKey : g_wantedStickKey;
        }
        return icon;
    }
    const Glyph glyph = glyphAt(g_wanted.load(std::memory_order_relaxed), ps);
    const bool face = ps < 4u;
    if ((face && faceGlyph(glyph)) || (!face && (plateGlyph(glyph) || ownPlateGlyph(glyph))))
    {
        icon.glyph = glyph;
    }
    else if (glyph == Glyph::Key)
    {
        icon.glyph = glyph;
        std::lock_guard lock(g_labelsMutex);
        icon.label = g_wantedLabels[ps];
    }
    return icon;
}

// The buttons a piece of a menu's picture holds (the piece at (x, y) of the
// picture with palette `clut`), their places in the piece: a button whole,
// or the piece a strip of one (the battle's second suggestion draws its L2
// plate as three strips, 32x2, 32x14 and 32x3: seen in play, 2026-12-08),
// which gets its part of the drawing.
bool placesIn(uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t scale,
              std::vector<Over> &overs)
{
    if (!g_drawn.load(std::memory_order_relaxed) || scale < 2u || scale > 8u)
    {
        return false;
    }
    const auto range = std::equal_range(std::begin(kPlaces), std::end(kPlaces), Place{clut, 0, 0, 0, {}},
                                        [](const Place &a, const Place &b) { return a.palette < b.palette; });
    for (auto place = range.first; place != range.second; ++place)
    {
        uint32_t w = 0u, h = 0u;
        placeSize(place->button, w, h);
        // A word's piece: with a key alone, and the piece itself.
        const bool word = wordPlace(place->button);
        const drawn::Icon icon = placeIcon(place->button);
        if (word && (icon.glyph != Glyph::Key || place->x != x || place->y != y || w != width || h != height))
        {
            continue;
        }
        // The Burning Strike's flying sign stays the game's for its own
        // controller.
        if (place->button >= kBurningSign && icon.glyph == Glyph::PlayStation)
        {
            continue;
        }
        const bool whole = place->x >= x && place->y >= y && place->x + w <= x + width && place->y + h <= y + height;
        // A strip: inside the box, across its whole width or height.
        const bool strip = !word && x >= place->x && y >= place->y && x + width <= place->x + w &&
                           y + height <= place->y + h && (width == w || height == h);
        if (whole || strip)
        {
            Over over{icon, int32_t(place->x) - int32_t(x), int32_t(place->y) - int32_t(y), {}};
            std::memcpy(over.ground, place->ground, 4u);
            overs.push_back(over);
        }
    }
    if (g_drawTrace && range.first != range.second)
    {
        std::fprintf(stderr, "[buttons] piece %ux%u at %u,%u of a menu's picture (%016llX), %ux: %zu buttons\n",
                     width, height, x, y, static_cast<unsigned long long>(clut), scale, overs.size());
    }
    if (!overs.empty())
    {
        g_placesHanded.store(true, std::memory_order_relaxed);
    }
    return !overs.empty();
}

// Typeface letters' piece with art it keeps (rg::typeface::addKeptArtDrawer):
// the loading screen's button beside "Press", or a menu's picture's buttons,
// drawn over the piece.
void drawKeptArt(uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t scale,
                 const uint8_t *texels, std::vector<uint8_t> &under)
{
    if (under.size() != size_t(width) * scale * height * scale * 4u)
    {
        return;
    }
    drawn::Icon icon;
    if (loadingIcon(clut, x, y, width, height, scale, texels, icon))
    {
        drawButtonOver(icon, scale, uint32_t(kLoadingCrossX) - x, uint32_t(kLoadingCrossY) - y, under,
                       width * scale);
        return;
    }
    std::vector<Over> overs;
    if (placesIn(clut, x, y, width, height, scale, overs))
    {
        for (const Over &over : overs)
        {
            drawPlaceOver(over, scale, under, width * scale);
        }
    }
}

// A piece of a menu's picture holding buttons, when Typeface letters leaves
// it: enlarged as the game shows it, its buttons drawn.
int lookupPlaces(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba)
{
    std::vector<Over> overs;
    if (request.whole || request.border || request.shadow || !request.full ||
        !placesIn(request.clut, request.x, request.y, request.width, request.height, request.scale, overs))
    {
        return dq8::gfx::kRegionNone;
    }
    // The Burning Strike's, their drawings kept: answered at once (a slice of
    // the flying sign's trail is shown for a frame or two, and a drawing
    // asked for then came after it had gone: the game's own sign flew by,
    // seen in play 2026-12-09).
    {
        bool ready = true;
        std::vector<uint8_t> unused;
        for (const Over &over : overs)
        {
            ready = ready && size_t(over.icon.ps) >= kBurningRow && burningArt(over.icon, request.scale, false, unused);
        }
        if (ready)
        {
            width = request.width * request.scale;
            height = request.height * request.scale;
            rgba = enlarged(request.full, request.width, request.height, request.scale);
            for (const Over &over : overs)
            {
                drawPlaceOver(over, request.scale, rgba, width, false);
            }
            return dq8::gfx::kRegionReady;
        }
    }
    const size_t bytes = size_t(request.width) * request.height * 4u;
    uint64_t key = 0xCBF29CE484222325ull;
    const auto mix = [&key](uint64_t part) { key = (key ^ part) * 0x100000001B3ull; };
    for (size_t i = 0; i < bytes; ++i)
    {
        mix(request.full[i]);
    }
    for (const uint64_t part : {uint64_t(request.clut), uint64_t(request.x), uint64_t(request.y),
                                uint64_t(request.width), uint64_t(request.height), uint64_t(request.scale)})
    {
        mix(part);
    }
    for (const Over &over : overs)
    {
        mix(uint64_t(over.icon.ps));
        mix(uint64_t(over.icon.glyph));
        mix(uint64_t(over.icon.label.icon));
        for (const char c : over.icon.label.text)
        {
            mix(uint64_t(uint8_t(c)));
        }
    }
    return drawingFor(
        key,
        [&] {
            DrawJob job{key, drawn::Icon{}, request.scale, request.width, request.height};
            job.texels.assign(request.full, request.full + bytes);
            job.overs = overs;
            return job;
        },
        width, height, rgba);
}

// rg::typeface::setPieceClaim's: a word's piece a keyboard's key takes
// (Typeface letters would draw the word).
bool claimPiece(uint64_t clut, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    if (!g_drawn.load(std::memory_order_relaxed))
    {
        return false;
    }
    const auto range = std::equal_range(std::begin(kPlaces), std::end(kPlaces), Place{clut, 0, 0, 0, {}},
                                        [](const Place &a, const Place &b) { return a.palette < b.palette; });
    if (g_drawTrace && range.first != range.second)
    {
        std::fprintf(stderr, "[buttons] piece %ux%u at %u,%u of a menu's picture (%016llX) asked of Typeface letters\n",
                     width, height, x, y, static_cast<unsigned long long>(clut));
    }
    for (auto place = range.first; place != range.second; ++place)
    {
        uint32_t w = 0u, h = 0u;
        placeSize(place->button, w, h);
        if (wordPlace(place->button) && place->x == x && place->y == y && w == width && h == height)
        {
            // Asked again when the key comes or goes (setGlyphs).
            g_placesHanded.store(true, std::memory_order_relaxed);
            return placeIcon(place->button).glyph == Glyph::Key;
        }
    }
    return false;
}

bool wantedPlaces(uint64_t clut)
{
    if (!g_drawn.load(std::memory_order_relaxed))
    {
        return false;
    }
    const auto range = std::equal_range(std::begin(kPlaces), std::end(kPlaces), Place{clut, 0, 0, 0, {}},
                                        [](const Place &a, const Place &b) { return a.palette < b.palette; });
    return range.first != range.second;
}

// The loading screen's piece when Typeface letters leaves it (off, or a
// European picture): enlarged as the game shows it, its button drawn.
int lookupLoading(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                  std::vector<uint8_t> &rgba)
{
    drawn::Icon icon;
    if (request.whole || request.border || request.shadow ||
        !loadingIcon(request.clut, request.x, request.y, request.width, request.height, request.scale,
                     request.full, icon))
    {
        return dq8::gfx::kRegionNone;
    }
    const size_t bytes = size_t(request.width) * request.height * 4u;
    uint64_t key = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < bytes; ++i)
    {
        key = (key ^ request.full[i]) * 0x100000001B3ull;
    }
    for (const uint64_t part : {uint64_t(kLoadingCell), uint64_t(request.x), uint64_t(request.y),
                                uint64_t(request.width), uint64_t(request.height), uint64_t(request.scale)})
    {
        key = (key ^ part) * 0x100000001B3ull;
    }
    return drawingFor(
        key,
        [&] {
            DrawJob job{key, icon, request.scale, request.width, request.height};
            job.texels.assign(request.full, request.full + bytes);
            job.buttonX = uint32_t(kLoadingCrossX) - request.x;
            job.buttonY = uint32_t(kLoadingCrossY) - request.y;
            return job;
        },
        width, height, rgba);
}

bool wantedLoading(uint64_t clut)
{
    const uint64_t palette = g_loadingPalette.load(std::memory_order_relaxed);
    return g_drawn.load(std::memory_order_relaxed) && palette != 0u && clut == palette;
}

// The drawing made for `key`, or the job `make` gives queued for it.
template <typename Make>
int drawingFor(uint64_t key, Make make, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    std::lock_guard lock(g_drawMutex);
    if (auto ready = g_drawReady.find(key); ready != g_drawReady.end())
    {
        // Kept: the renderer asks again whenever it lets its copies go
        // (F8, a pack's switch), and the icon would show enlarged while it
        // was drawn anew.
        const Drawing &drawing = ready->second;
        if (drawing.rgba.empty())
        {
            return dq8::gfx::kRegionNone;
        }
        width = drawing.width;
        height = drawing.height;
        rgba = drawing.rgba;
        return dq8::gfx::kRegionReady;
    }
    if (g_drawAsked.insert(key).second)
    {
        g_drawQueue.push_back(make());
        g_drawWake.notify_one();
    }
    return dq8::gfx::kRegionPending;
}

bool wantedPalette(uint64_t clut)
{
    const uint64_t palette = g_palette.load(std::memory_order_relaxed);
    return g_drawn.load(std::memory_order_relaxed) && palette != 0u && clut == palette;
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *dump = std::getenv("RG_GAIJI_DUMP"); dump && *dump)
    {
        g_dumpPath = dump;
    }
    // RG_BUTTONS=xbox draws an Xbox pad's from the start, deck a Steam
    // Deck's (the Xbox letters with the game's L1, R1, L2, R2), and keys the
    // keyboard's and mouse's of the default keys, for tests.
    if (const char *buttons = std::getenv("RG_BUTTONS"); buttons && std::strcmp(buttons, "xbox") == 0)
    {
        setGlyphs({Glyph::A, Glyph::B, Glyph::X, Glyph::Y, Glyph::LB, Glyph::RB, Glyph::LT, Glyph::RT});
        g_forced = true;
    }
    else if (buttons && std::strcmp(buttons, "deck") == 0)
    {
        setGlyphs({Glyph::A, Glyph::B, Glyph::X, Glyph::Y, Glyph::L1, Glyph::R1, Glyph::L2, Glyph::R2});
        g_forced = true;
    }
    else if (buttons && std::strcmp(buttons, "keys") == 0)
    {
        Glyphs glyphs;
        glyphs.fill(Glyph::Key);
        setGlyphs(glyphs, {KeyLabel{KeyIcon::MouseLeft, {}}, KeyLabel{KeyIcon::Space, {}}, KeyLabel{KeyIcon::None, "F"},
                           KeyLabel{KeyIcon::None, "TAB"}, KeyLabel{KeyIcon::None, "Q"}, KeyLabel{KeyIcon::None, "E"},
                           KeyLabel{KeyIcon::None, "1"}, KeyLabel{KeyIcon::None, "2"}},
                  KeyLabel{KeyIcon::None, "C"}, KeyLabel{KeyIcon::None, "ENT"});
        g_forced = true;
    }
    if (!rg::timing::hookFunction(runtime, kGaijiLoadImage, &gaijiLoadImage, g_loadOriginal) ||
        !rg::timing::hookFunction(runtime, kGaijiGetTex, &gaijiGetTex, g_getTexOriginal) ||
        !rg::timing::hookFunction(runtime, kNameTableRegisterImArchive, &nameTableRegisterImArchive,
                                  g_registerArchiveOriginal))
    {
        std::fprintf(stderr, "[rg] the button symbols stay the PlayStation's\n");
    }
}

void installRenderer()
{
    if (const char *on = std::getenv("RG_BUTTON_DRAWINGS"); on && *on == '0')
    {
        g_drawn = false;
        return;
    }
    if (const char *trace = std::getenv("RG_BUTTON_DRAWINGS_TRACE"); trace && *trace == '1')
    {
        g_drawTrace = true;
    }
    std::thread(drawer).detach();
    g_rendererInstalled = true;
    // The cells before Typeface letters (it draws the buttons' picture's
    // registered mark), the loading screen's piece after it (it draws the
    // "Press" there, the button through drawKeptArt); a texture pack's
    // picture of either goes before the drawing.
    rg::texturePack::addFirstSource(&lookupDrawn, &wantedPalette, true, true);
    rg::texturePack::addFirstSource(&lookupLoading, &wantedLoading, false, true);
    // The menus' pictures' buttons the same: after Typeface letters, which
    // draws a piece's word and hands its buttons to drawKeptArt.
    rg::texturePack::addFirstSource(&lookupPlaces, &wantedPlaces, false, true);
    rg::typeface::addKeptArtDrawer(&drawKeptArt, [](uint64_t clut) {
        return wantedPlaces(clut) || wantedLoading(clut) ? rg::typeface::kArtNotKept : 0;
    });
    rg::typeface::setPieceClaim(&claimPiece);
}

void setGlyphs(const Glyphs &glyphs, const KeyLabels &labels, const KeyLabel &stickKey, const KeyLabel &startKey)
{
    if (g_forced)
    {
        return;
    }
    bool labelsChanged = false;
    {
        // The labels before the glyphs, so a Key glyph never shows the last
        // ones.
        std::lock_guard lock(g_labelsMutex);
        if (labels != g_wantedLabels)
        {
            g_wantedLabels = labels;
            g_labelsGeneration.fetch_add(1u, std::memory_order_relaxed);
            labelsChanged = true;
        }
        // The stick's is no cell of the text's picture: nothing to redraw
        // there, the menus' pictures alone ask again.
        if (stickKey != g_wantedStickKey || startKey != g_wantedStartKey)
        {
            g_wantedStickKey = stickKey;
            g_wantedStartKey = startKey;
            labelsChanged = true;
        }
    }
    const uint32_t packed = pack(glyphs);
    const bool changed = g_wanted.exchange(packed, std::memory_order_relaxed) != packed;
    // The menus' pictures' buttons are drawn with what was wanted then: if
    // any was handed over since the last time, the renderer asks again, and
    // Typeface letters forgets its pieces (one with a word and a button was
    // made with the old button). The text's follow the picture the game
    // redraws.
    if ((changed || labelsChanged) && g_rendererInstalled.load(std::memory_order_relaxed) &&
        g_placesHanded.exchange(false, std::memory_order_relaxed))
    {
        rg::typeface::forgetDrawn();
        rg::texturePack::refresh();
    }
}

} // namespace rg::buttons
