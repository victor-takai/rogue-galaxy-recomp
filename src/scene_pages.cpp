#include "scene_pages.h"

#include "gfx/backends/sdlgpu/sdlgpu_regions.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"
#include "texture_pack.h"
#include "typeface_letters.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

// raylib's stb_image, which the runtime links in.
extern "C" unsigned char *stbi_load_from_memory(const unsigned char *buffer, int len, int *x, int *y,
                                                int *channels_in_file, int desired_channels);
extern "C" void stbi_image_free(void *retval_from_stbi_load);
// src/scene_pages/*.png (cmake/embed_file.cmake).
#define RG_PAGE(name)                                                                                                  \
    extern const unsigned char name[];                                                                                 \
    extern const size_t name##_size;
RG_PAGE(rg_page_three_key_pieces)
RG_PAGE(rg_page_three_key_pieces_fr)
RG_PAGE(rg_page_three_key_pieces_de)
RG_PAGE(rg_page_three_key_pieces_es)
RG_PAGE(rg_page_three_key_pieces_it)
RG_PAGE(rg_page_letter)
RG_PAGE(rg_page_letter_fr)
RG_PAGE(rg_page_letter_de)
RG_PAGE(rg_page_letter_es)
RG_PAGE(rg_page_letter_it)
RG_PAGE(rg_page_epilogue)
RG_PAGE(rg_page_epilogue_fr)
RG_PAGE(rg_page_epilogue_de)
RG_PAGE(rg_page_epilogue_es)
RG_PAGE(rg_page_epilogue_it)
RG_PAGE(rg_page_the_end)
RG_PAGE(rg_page_the_end_fr)
RG_PAGE(rg_page_the_end_de)
RG_PAGE(rg_page_the_end_it)
RG_PAGE(rg_page_congratulations)
RG_PAGE(rg_page_congratulations_fr)
RG_PAGE(rg_page_congratulations_de)
RG_PAGE(rg_page_congratulations_es)
RG_PAGE(rg_page_congratulations_it)
RG_PAGE(rg_page_emergency)
RG_PAGE(rg_page_emergency_large)
RG_PAGE(rg_page_fan_card_00125)
RG_PAGE(rg_page_newscast)
RG_PAGE(rg_page_newscast_logo)
RG_PAGE(rg_page_space_report)
RG_PAGE(rg_page_fan_card_78500)
RG_PAGE(rg_page_system_deleted)
#undef RG_PAGE

namespace rg::scenepages
{
namespace
{
constexpr uint32_t kFactor = 4u; // the pictures' pixels per texel

struct Page
{
    // Its file, in the text's language.
    const char *file;
    uint64_t texels, clut; // the texture's and the palette's hashes, as PCSX2 makes them
    uint16_t width, height;
    const unsigned char *png;
    const size_t *size;
    const char *also = ""; // another language's file with the same picture
    // Ours goes over the disc's picture: a second picture under the page tells
    // where (white ours, black the disc's).
    bool over = false;
    // Shown by a sprite, not on a model: named by its palette alone, hashed as
    // a region's. The sprite shows a row more than the game uploads, which the
    // GS fills with what its memory held (the native pipeline has no such row).
    bool sprite = false;

    bool reading = false; // on a thread of its own
    std::vector<uint8_t> rgba;
};

// The file's texels are bottom row first, as the model shows them.
Page g_pages[] = {
    {"ev09_0010_0_cut00pic_en.chr", 0x5d661d50e34bb577ull, 0x0d058c86d1207eb4ull, 512, 256, rg_page_three_key_pieces, &rg_page_three_key_pieces_size},
    {"ev09_0010_0_cut00pic_fr.chr", 0x8b7a82ba7cf9855aull, 0x9fca05836001f620ull, 512, 256, rg_page_three_key_pieces_fr, &rg_page_three_key_pieces_fr_size},
    {"ev09_0010_0_cut00pic_de.chr", 0xcdcd4f8d83eb4bdeull, 0x9fca05836001f620ull, 512, 256, rg_page_three_key_pieces_de, &rg_page_three_key_pieces_de_size},
    {"ev09_0010_0_cut00pic_es.chr", 0xbb553a2ba11abad2ull, 0x9fca05836001f620ull, 512, 256, rg_page_three_key_pieces_es, &rg_page_three_key_pieces_es_size},
    {"ev09_0010_0_cut00pic_it.chr", 0xe7faab1f9e9b016eull, 0x9fca05836001f620ull, 512, 256, rg_page_three_key_pieces_it, &rg_page_three_key_pieces_it_size},
    {"ev10_0030_0_cut04pic_en.chr", 0x41e108c0106c6ffaull, 0xe98d172932fa2748ull, 512, 512, rg_page_letter, &rg_page_letter_size},
    {"ev10_0030_0_cut04pic_fr.chr", 0xefc950263b633884ull, 0x6961980b915af14full, 512, 512, rg_page_letter_fr, &rg_page_letter_fr_size},
    {"ev10_0030_0_cut04pic_de.chr", 0xd7ca059cf1d0a1baull, 0x0b64a8e45b367d78ull, 512, 512, rg_page_letter_de, &rg_page_letter_de_size},
    {"ev10_0030_0_cut04pic_es.chr", 0x422baa9714a927e2ull, 0xb0374a6ad88b64f5ull, 512, 512, rg_page_letter_es, &rg_page_letter_es_size},
    {"ev10_0030_0_cut04pic_it.chr", 0x43d2cefcbdf31c12ull, 0x895ccfe717852d47ull, 512, 512, rg_page_letter_it, &rg_page_letter_it_size},
    {"ev13_0070_1_cut144_mess_en.chr", 0xc6119f27088bd70full, 0x9fca05836001f620ull, 512, 256, rg_page_epilogue, &rg_page_epilogue_size},
    {"ev13_0070_1_cut144_mess_fr.chr", 0x2490bc3d26db86a7ull, 0xce52dac2dcf5496cull, 512, 256, rg_page_epilogue_fr, &rg_page_epilogue_fr_size},
    {"ev13_0070_1_cut144_mess_de.chr", 0x75a80e9b8327074full, 0x44ab735ea7ed304full, 512, 256, rg_page_epilogue_de, &rg_page_epilogue_de_size},
    {"ev13_0070_1_cut144_mess_es.chr", 0x141fcf412f30d6bcull, 0xce52dac2dcf5496cull, 512, 256, rg_page_epilogue_es, &rg_page_epilogue_es_size},
    {"ev13_0070_1_cut144_mess_it.chr", 0x1008e5d4bd5cc496ull, 0xc4e081f895d08c6full, 512, 256, rg_page_epilogue_it, &rg_page_epilogue_it_size},
    {"ev13_0070_1_the_end_en.chr", 0x10d35e2d6579ddb1ull, 0x33bb7252109d225cull, 512, 512, rg_page_the_end, &rg_page_the_end_size},
    {"ev13_0070_1_the_end_fr.chr", 0xa355b6a64d20df24ull, 0x398558a56dd3e93bull, 512, 512, rg_page_the_end_fr, &rg_page_the_end_fr_size, "ev13_0070_1_the_end_es.chr"},
    {"ev13_0070_1_the_end_de.chr", 0x77f696b17a04d9daull, 0xa0d11a01653adb2dull, 512, 512, rg_page_the_end_de, &rg_page_the_end_de_size},
    {"ev13_0070_1_the_end_it.chr", 0xd82e2b9189ba3a56ull, 0xa0d11a01653adb2dull, 512, 512, rg_page_the_end_it, &rg_page_the_end_it_size},
    {"ev14_0300_0_cut03pic_en.chr", 0xef66b0efa1b1ebeaull, 0x3edbc3a7c8b14eb1ull, 512, 256, rg_page_congratulations, &rg_page_congratulations_size},
    {"ev14_0300_0_cut03pic_fr.chr", 0x6f1819da6d5563a8ull, 0x2777787e3587d7edull, 512, 256, rg_page_congratulations_fr, &rg_page_congratulations_fr_size},
    {"ev14_0300_0_cut03pic_de.chr", 0x5791dd61f590f483ull, 0x20200c9ce2130480ull, 512, 256, rg_page_congratulations_de, &rg_page_congratulations_de_size},
    {"ev14_0300_0_cut03pic_es.chr", 0x7d29239e74a98a93ull, 0xd3e40f0b9da727d6ull, 512, 256, rg_page_congratulations_es, &rg_page_congratulations_es_size},
    {"ev14_0300_0_cut03pic_it.chr", 0xbdf292152511d227ull, 0xccb26bef3e23b426ull, 512, 256, rg_page_congratulations_it, &rg_page_congratulations_it_size},
    // The signs in the scenes' art (tools/typeface/scene_signs.py).
    {"ev04_010_moni2.chr", 0x9ac736bc327079d5ull, 0x28590e53b9e0ffedull, 128, 64, rg_page_emergency, &rg_page_emergency_size, "ev04_010_moni2_en.chr"},
    {"ev04_010_moni3.chr", 0x683027808fb908a8ull, 0x6af8d660440d490eull, 256, 128, rg_page_emergency_large, &rg_page_emergency_large_size},
    {"ev04_0060_card.img", 0u, 0xbd5fd1a2cd7ebaceull, 512, 429, rg_page_fan_card_00125, &rg_page_fan_card_00125_size, "", true, true},
    {"ev05_001_np_c11.chr", 0x46e37abc66ad891full, 0xa4bd580258cc1ebeull, 256, 128, rg_page_newscast, &rg_page_newscast_size, "ev05_001_np_c13.chr", true},
    {"ev05_001_np_c11.chr", 0xb3d7d64f216b80d9ull, 0x787c312e1601ababull, 256, 128, rg_page_newscast_logo, &rg_page_newscast_logo_size, "ev05_001_np_c13.chr", true},
    {"ev05_001_np_c13.chr", 0x7a95c8570016b6b9ull, 0x9a005f3d133e6fa9ull, 512, 256, rg_page_space_report, &rg_page_space_report_size, "", true},
    {"ev05_0140_0_cut10pic.chr", 0x308a6df4d8223d79ull, 0xaa136e53b0601782ull, 512, 512, rg_page_fan_card_78500, &rg_page_fan_card_78500_size, "", true},
    {"ev15_016_dis.chr", 0x53b8746c57389cb3ull, 0xdb4a5b7b024baa47ull, 128, 64, rg_page_system_deleted, &rg_page_system_deleted_size},
};
std::mutex g_mutex; // the pages' last two
// g_asked: a scene asked for a page; it stays, as nothing tells when the last
// page was shown.
std::atomic<bool> g_asked{false}, g_on{false};
std::atomic<uint64_t> g_generation{0u};

uint8_t over255(uint32_t v) // v / 255, rounded, for v up to 255 * 255
{
    v += 128u;
    return static_cast<uint8_t>((v + (v >> 8)) >> 8);
}

// The picture as the texture has it: bottom row first, 0x80 opaque; then, for
// a page over the disc's, how much of the disc's stays at each pixel (the same
// in its 4 bytes), its rows alike, and the page already less that much.
void read(Page &page)
{
    int w = 0, h = 0, channels = 0;
    unsigned char *pixels = stbi_load_from_memory(page.png, static_cast<int>(*page.size), &w, &h, &channels, 4);
    std::vector<uint8_t> rgba;
    const int rows = int(page.height * kFactor), pictures = page.over ? 2 : 1;
    if (pixels && w == int(page.width * kFactor) && h == rows * pictures)
    {
        const size_t row = size_t(w) * 4u;
        rgba.resize(row * size_t(h));
        for (int y = 0; y < h; ++y)
        {
            const int first = y / rows * rows;
            uint8_t *to = rgba.data() + size_t(first + rows - 1 - (y - first)) * row;
            std::memcpy(to, pixels + size_t(y) * row, row);
            for (size_t x = 3u; x < row; x += 4u)
            {
                to[x] = static_cast<uint8_t>((to[x] * 128u + 127u) / 255u);
            }
        }
        if (page.over)
        {
            const size_t size = row * size_t(rows);
            for (size_t x = 0; x < size; x += 4u)
            {
                uint8_t *ours = rgba.data() + x, *where = ours + size;
                const uint32_t share = where[0];
                for (size_t c = 0; c < 4u; ++c)
                {
                    ours[c] = over255(ours[c] * share);
                    where[c] = static_cast<uint8_t>(255u - share);
                }
            }
        }
    }
    else
    {
        std::fprintf(stderr, "[rg] the scene page %s could not be read\n", page.file);
    }
    stbi_image_free(pixels);
    std::lock_guard<std::mutex> lock(g_mutex);
    page.rgba = std::move(rgba);
    page.reading = false;
}

// A page over the disc's picture (`disc`, its texels' RGBA, `height` rows of
// them): the two as one, in the page's own bytes (`rgba`), the disc's enlarged
// as the GPU would filter it. On a few threads, as the frame waits for it.
void together(const Page &page, const uint8_t *disc, uint32_t height, std::vector<uint8_t> &rgba)
{
    static_assert(kFactor == 4u);
    const size_t across = page.width, row = across * kFactor * 4u;
    uint8_t *const ours = rgba.data();
    const uint8_t *const rest = ours + row * page.height * kFactor;
    // The pixel at `at` is between two texels: the first, and the second's
    // share in eighths.
    struct Between
    {
        size_t first, second;
        uint32_t share;
    };
    const auto between = [](size_t at, size_t count) -> Between {
        const size_t eighths = at * 2u + 5u, second = eighths / 8u; // counted from a texel before the first
        return {std::max<size_t>(second, 1u) - 1u, std::min(second, count - 1u), uint32_t(eighths % 8u)};
    };
    // A row of texels, made `row` long: its values 8 times as large.
    const auto wide = [&](size_t y, std::vector<uint16_t> &to) {
        const uint8_t *from = disc + y * across * 4u;
        to.resize(row);
        for (size_t x = 0; x < across * kFactor; ++x)
        {
            const Between b = between(x, across);
            for (size_t c = 0; c < 4u; ++c)
            {
                to[x * 4u + c] =
                    static_cast<uint16_t>(from[b.first * 4u + c] * (8u - b.share) + from[b.second * 4u + c] * b.share);
            }
        }
    };
    const auto rows = [&](size_t first, size_t last) {
        std::vector<uint16_t> upper, lower;
        size_t inUpper = SIZE_MAX, inLower = SIZE_MAX;
        for (size_t y = first; y < last; ++y)
        {
            const Between b = between(y, height);
            if (inUpper != b.first)
            {
                if (inLower == b.first)
                {
                    upper.swap(lower);
                    inLower = SIZE_MAX;
                }
                else
                {
                    wide(b.first, upper);
                }
                inUpper = b.first;
            }
            if (inLower != b.second)
            {
                wide(b.second, lower);
                inLower = b.second;
            }
            uint8_t *to = ours + y * row;
            const uint8_t *r = rest + y * row;
            const uint16_t *u = upper.data(), *l = lower.data();
            for (size_t x = 0; x < row; ++x)
            {
                const uint32_t theirs = (u[x] * (8u - b.share) + l[x] * b.share + 32u) / 64u;
                to[x] = static_cast<uint8_t>(to[x] + over255(theirs * r[x]));
            }
        }
    };
    constexpr size_t kThreads = 4u;
    const size_t all = size_t(height) * kFactor;
    std::thread others[kThreads - 1u];
    for (size_t i = 1u; i < kThreads; ++i)
    {
        others[i - 1u] = std::thread(rows, all * i / kThreads, all * (i + 1u) / kThreads);
    }
    rows(0u, all / kThreads);
    for (std::thread &other : others)
    {
        other.join();
    }
    rgba.resize(row * all);
}

// With g_mutex held.
void start(Page &page)
{
    if (!page.reading && page.rgba.empty())
    {
        page.reading = true;
        std::thread(read, std::ref(page)).detach();
    }
}

// PathLocalize(to, path) writes a file's name as it is in the game's language;
// the loader calls it for every file asked for (typeface_letters.cpp).
constexpr uint32_t kPathLocalize = 0x001C28C0u;
PS2Runtime::RecompiledFunction g_originalPathLocalize = nullptr;

void fileAsked(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t path)
{
    constexpr size_t kLongest = 0x80u; // the loader's own buffer
    path &= PS2_RAM_SIZE - 1u;
    if (path + kLongest > PS2_RAM_SIZE)
    {
        return;
    }
    const char *text = reinterpret_cast<const char *>(getConstMemPtr(rdram, path));
    std::string file(text, strnlen(text, kLongest));
    std::transform(file.begin(), file.end(), file.begin(),
                   [](unsigned char c) { return c == '\\' ? '/' : static_cast<char>(std::tolower(c)); });
    if (file.rfind("event/", 0u) != 0u)
    {
        return;
    }
    file.erase(0u, file.find_last_of('/') + 1u);
    std::lock_guard<std::mutex> lock(g_mutex);
    for (Page &page : g_pages)
    {
        if (file == page.file || file == page.also)
        {
            g_asked.store(true, std::memory_order_relaxed);
            if (g_on.load(std::memory_order_relaxed))
            {
                start(page); // a file may have several
            }
        }
    }
}

void pathLocalize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_originalPathLocalize, rdram, ctx, runtime, &fileAsked, getRegU32(ctx, 4));
}
} // namespace

void install(PS2Runtime &runtime)
{
    rg::timing::hookFunction(runtime, kPathLocalize, &pathLocalize, g_originalPathLocalize);
}

bool spritePalette(uint64_t clut)
{
    return std::any_of(std::begin(g_pages), std::end(g_pages),
                       [=](const Page &page) { return page.sprite && page.clut == clut; });
}

void installRenderer()
{
    rg::texturePack::addFirstSource(&lookup, &spritePalette, false, true);
}

void setScale(uint32_t scale)
{
    const bool on = scale > 1u && rg::typeface::enabled();
    if (g_on.exchange(on, std::memory_order_relaxed) != on && g_asked.load(std::memory_order_relaxed))
    {
        g_generation.fetch_add(1u, std::memory_order_release);
        rg::texturePack::refresh();
    }
}

bool wanted()
{
    return g_asked.load(std::memory_order_relaxed) && g_on.load(std::memory_order_relaxed);
}

bool sized(uint32_t width, uint32_t height)
{
    return std::any_of(std::begin(g_pages), std::end(g_pages),
                       [=](const Page &page) { return !page.sprite && page.width == width && page.height == height; });
}

uint64_t generation()
{
    return g_generation.load(std::memory_order_acquire);
}

int lookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    if (!g_on.load(std::memory_order_relaxed) || request.border || request.shadow || request.ahead)
    {
        return dq8::gfx::kRegionNone;
    }
    for (Page &page : g_pages)
    {
        const bool same = page.sprite ? !request.whole && request.x == 0u && request.y == 0u &&
                                            (request.height == page.height || request.height + 1u == page.height)
                                      : request.whole && page.texels == request.texels && page.height == request.height;
        if (!same || page.clut != request.clut || page.width != request.width)
        {
            continue;
        }
        std::unique_lock<std::mutex> lock(g_mutex);
        if (page.rgba.empty())
        {
            start(page);
            return dq8::gfx::kRegionPending;
        }
        const uint8_t *disc = request.full ? request.full : request.rgba;
        if (page.over && !disc)
        {
            return dq8::gfx::kRegionTexels;
        }
        width = page.width * kFactor;
        height = request.height * kFactor;
        rgba = std::move(page.rgba);
        page.rgba = {};
        lock.unlock();
        if (page.over)
        {
            together(page, disc, request.height, rgba);
        }
        return dq8::gfx::kRegionReady;
    }
    return dq8::gfx::kRegionNone;
}

} // namespace rg::scenepages
