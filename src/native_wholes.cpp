#include "native_wholes.h"

#if defined(RG_HAS_SDLGPU)

#include "scene_pages.h"
#include "texture_pack.h"

#include "gfx/backends/sdlgpu/sdlgpu_regions.h"
#include "gfx/gs/gs_vram.h"
#include "gfx/native/native_pipeline.h"
#include "runtime/gs/ps2_gs_psmt4.h"
#include "runtime/gs/ps2_gs_psmt8.h"

// xxHash's XXH3, the hash PCSX2 names its textures by.
#define XXH_INLINE_ALL
#include "gfx/backends/sdlgpu/xxhash.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rg::nativewholes
{
namespace
{
namespace native = dq8::gfx::native;

constexpr uint32_t kT8 = 0x13u, kT4 = 0x14u, kT8h = 0x1Bu, kT4hl = 0x24u, kT4hh = 0x2Cu;

// A texture under a palette, as the pack names it.
struct Name
{
    uint64_t texels = 0, clut = 0;
    uint32_t width = 0, height = 0;
    bool operator==(const Name &) const = default;
};
struct NameHash
{
    size_t operator()(const Name &n) const
    {
        uint64_t h = n.texels;
        for (const uint64_t v : {n.clut, uint64_t(n.width) << 32 | n.height})
            h = (h ^ v) * 1099511628211ull;
        return static_cast<size_t>(h ^ (h >> 32));
    }
};

// What a draw reads: the texture's record in a format and a size, and the
// palette's.
struct Read
{
    uint64_t texture = 0; // readOf
    native::Id palette = 0;
    bool operator==(const Read &) const = default;
};
struct ReadHash
{
    size_t operator()(const Read &r) const
    {
        const uint64_t h = (r.texture ^ (uint64_t(r.palette) << 40)) * 0x9E3779B97F4A7C15ull;
        return static_cast<size_t>(h ^ (h >> 32));
    }
};

// Records are numbered anew for new content, so what is kept by their
// numbers only grows: past this many, all of it is made again as it is
// drawn (the pictures themselves are kept by name).
constexpr size_t kMostKept = 16384u;

struct State
{
    uint64_t generation = 0;
    std::unordered_map<uint64_t, uint64_t> texels; // readOf -> PCSX2's hash of it
    std::unordered_map<uint64_t, uint64_t> cluts; // a palette and the entries read of it
    // The answers had: a picture, or none (id 0).
    std::unordered_map<Read, Picture, ReadHash> answers;
    std::unordered_map<Name, Picture, NameHash> made;
    uint64_t madeBytes = 0;
    std::unordered_set<Name, NameHash> missing;
    std::unordered_set<Name, NameHash> dumped;
    std::vector<uint8_t> bytes, pixels, original;
    Counts counts;
};

State &state()
{
    static State s;
    return s;
}

uint32_t log2of(uint32_t v)
{
    uint32_t n = 0u;
    while ((1u << n) < v)
        ++n;
    return n;
}

uint64_t readOf(const Source &t)
{
    return t.texture | uint64_t(t.psm & 0x3Fu) << 32 | uint64_t(log2of(t.width)) << 40 |
           uint64_t(log2of(t.height)) << 48;
}

// The texels as PCSX2 hashes them (GsTextureCache::pcsx2TexelHash): for a T8
// from 16x16 and a T4 from 32x16 up, the GS blocks that hold them, rows of
// blocks in order, each as the GS lays its texels out; for a smaller one,
// and the formats that share a word with something else (T8H, T4HL, T4HH),
// an index a byte, row by row. False for a format PCSX2's packs do not
// name, and for a texture the record does not hold whole.
bool texelHash(const Source &t, std::vector<uint8_t> &bytes, uint64_t &hash)
{
    const uint32_t psm = t.psm & 0x3Fu, w = t.width, h = t.height;
    const bool four = psm == kT4 || psm == kT4hl || psm == kT4hh;
    if ((!four && psm != kT8 && psm != kT8h) || !t.indices || w == 0u || h == 0u || (w & (w - 1u)) != 0u ||
        (h & (h - 1u)) != 0u || w > t.heldWidth || h > t.heldHeight)
        return false;
    const bool blocks = (psm == kT8 && w >= 16u && h >= 16u) || (psm == kT4 && w >= 32u && h >= 16u);
    if (!blocks)
    {
        bytes.resize(size_t(w) * h);
        for (uint32_t y = 0; y < h; ++y)
            std::copy_n(t.indices + size_t(y) * t.heldWidth, w, bytes.data() + size_t(y) * w);
        hash = XXH3_64bits(bytes.data(), bytes.size());
        return true;
    }
    bytes.assign(size_t(w) * h / (four ? 2u : 1u), uint8_t(0));
    const uint32_t blockW = four ? 32u : 16u;
    uint8_t *block = bytes.data();
    for (uint32_t by = 0; by < h; by += 16u)
        for (uint32_t bx = 0; bx < w; bx += blockW, block += 256u)
            for (uint32_t y = 0; y < 16u; ++y)
            {
                const uint8_t *row = t.indices + size_t(by + y) * t.heldWidth + bx;
                if (!four)
                    for (uint32_t x = 0; x < 16u; ++x)
                        block[GSPSMT8::columnTable8[y][x]] = row[x];
                else
                    for (uint32_t x = 0; x < 32u; ++x)
                    {
                        const uint32_t nibble = GSPSMT4::columnTable4[y][x];
                        block[nibble >> 1] |= static_cast<uint8_t>((row[x] & 15u) << ((nibble & 1u) * 4u));
                    }
            }
    hash = XXH3_64bits(bytes.data(), bytes.size());
    return true;
}

// The name of what a draw reads, its hashes kept by the records' numbers.
// The palette's is of the entries the format reads, the first 16 of a longer
// one for a 4-bit texture. False when it has none.
bool nameOf(State &s, const Source &t, uint64_t read, Name &name)
{
    const uint32_t psm = t.psm & 0x3Fu;
    const uint32_t entries = psm == kT4 || psm == kT4hl || psm == kT4hh ? 16u : 256u;
    if (!t.colors || t.entries < entries)
        return false;
    if (const auto known = s.texels.find(read); known != s.texels.end())
        name.texels = known->second;
    else if (texelHash(t, s.bytes, name.texels))
        s.texels.emplace(read, name.texels);
    else
        return false;
    const uint64_t palette = uint64_t(entries) << 32 | t.palette;
    if (const auto known = s.cluts.find(palette); known != s.cluts.end())
        name.clut = known->second;
    else
        s.cluts.emplace(palette, name.clut = XXH3_64bits(t.colors, size_t(entries) * 4u));
    name.width = t.width;
    name.height = t.height;
    return true;
}

// The texture's own picture, for a name (so its texels are held whole).
void expand(const Source &t, std::vector<uint8_t> &rgba)
{
    const uint32_t last = t.entries - 1u;
    rgba.resize(size_t(t.width) * t.height * 4u);
    uint8_t *to = rgba.data();
    for (uint32_t y = 0; y < t.height; ++y)
    {
        const uint8_t *row = t.indices + size_t(y) * t.heldWidth;
        for (uint32_t x = 0; x < t.width; ++x, to += 4)
            std::copy_n(t.colors + size_t(std::min<uint32_t>(row[x], last)) * 4u, 4u, to);
    }
}

void sync(State &s)
{
    if (const uint64_t now = rg::texturePack::packsGeneration() + rg::scenepages::generation(); now != s.generation)
    {
        // A pack switched: asked again, and the old pictures let go.
        s.generation = now;
        for (const auto &[name, picture] : s.made)
        {
            native::Texture gone;
            gone.id = picture.id;
            native::push(std::move(gone));
        }
        s.answers.clear();
        s.made.clear();
        s.madeBytes = 0u;
        s.missing.clear();
    }
    if (s.texels.size() > kMostKept || s.cluts.size() > kMostKept || s.answers.size() > kMostKept)
    {
        s.texels.clear();
        s.cluts.clear();
        s.answers.clear();
    }
}

// The formats a picture's blocks may keep, as the lookup takes them.
constexpr std::pair<native::PixelFormat, int> kBlocks[] = {
    {native::PixelFormat::Bc1, dq8::gfx::kRegionBc1},
    {native::PixelFormat::Bc2, dq8::gfx::kRegionBc2},
    {native::PixelFormat::Bc3, dq8::gfx::kRegionBc3},
    {native::PixelFormat::Bc7, dq8::gfx::kRegionBc7},
};
} // namespace

bool wanted()
{
    if (rg::texturePack::anyWhole() || rg::scenepages::wanted())
        return true;
    if (State &s = state(); !s.made.empty())
        sync(s); // the last such pack was switched off: its pictures let go
    return false;
}

bool picture(const Source &t, native::Id &nextTexture, Picture &out)
{
    State &s = state();
    sync(s);
    // For the scenes' pages alone, only textures of their sizes are named.
    if (!rg::texturePack::anyWhole() && !rg::scenepages::sized(t.width, t.height))
        return false;
    const Read read{readOf(t), t.palette};
    if (const auto known = s.answers.find(read); known != s.answers.end())
    {
        if (known->second.id == 0u)
            return false;
        out = known->second;
        ++s.counts.drawn;
        return true;
    }
    Name name;
    if (!nameOf(s, t, read.texture, name) || s.missing.contains(name))
    {
        s.answers[read] = {};
        return false;
    }
    if (const auto made = s.made.find(name); made != s.made.end())
    {
        out = s.answers[read] = made->second;
        ++s.counts.drawn;
        return true;
    }
    dq8::gfx::RegionRequest request;
    request.whole = true;
    request.texels = name.texels;
    request.clut = name.clut;
    request.width = name.width;
    request.height = name.height;
    const uint32_t sampled = native::sampledFormats();
    if (sampled == 0u || s.madeBytes >= native::kLargerMost)
        return false; // no frame drawn yet (what the GPU takes is not known), or no room: asked again
    for (const auto &[format, flag] : kBlocks)
        if (sampled & (1u << uint32_t(format)))
            request.blockFormats |= flag;
    uint32_t width = 0, height = 0;
    int reply = rg::texturePack::lookupRegion(request, width, height, s.pixels);
    if (reply == dq8::gfx::kRegionTexels)
    {
        expand(t, s.original);
        request.rgba = s.original.data();
        reply = rg::texturePack::lookupRegion(request, width, height, s.pixels);
    }
    const int kept = reply & dq8::gfx::kRegionBlocks;
    const int answer = reply & ~(dq8::gfx::kRegionNearest | dq8::gfx::kRegionBlocks);
    if (answer == dq8::gfx::kRegionPending)
        return false;
    native::Texture record;
    record.format = native::PixelFormat::Rgba8;
    bool known = kept == 0;
    for (const auto &[format, flag] : kBlocks)
        if (kept == flag && (request.blockFormats & flag) != 0)
        {
            record.format = format;
            known = width % 4u == 0u && height % 4u == 0u;
        }
    const uint32_t factor = width / name.width;
    if (answer != dq8::gfx::kRegionReady || !known || factor < 2u || factor > 8u || width != name.width * factor ||
        height != name.height * factor || s.pixels.size() != native::textureBytes(record.format, width, height))
    {
        s.missing.insert(name);
        s.answers[read] = {};
        return false;
    }
    out.id = nextTexture++;
    out.nearest = (reply & dq8::gfx::kRegionNearest) != 0;
    out.bytes = s.pixels.size();
    s.madeBytes += out.bytes;
    s.made[name] = s.answers[read] = out;
    ++s.counts.made;
    ++s.counts.drawn;
    record.id = out.id;
    record.width = static_cast<uint16_t>(width);
    record.height = static_cast<uint16_t>(height);
    record.scale = static_cast<uint8_t>(factor);
    record.texels = std::make_shared<std::vector<uint8_t>>(std::move(s.pixels));
    s.pixels.clear();
    native::push(std::move(record));
    return true;
}

namespace
{
const char *dumpDirectory()
{
    static const char *directory = [] {
        const char *value = std::getenv("RG_TEXTURE_DUMP_WHOLE");
        return value && *value ? value : nullptr;
    }();
    return directory;
}
} // namespace

bool dumping()
{
    return dumpDirectory() != nullptr;
}

void dump(const Source &t)
{
    State &s = state();
    sync(s);
    Name name;
    if (!dumping() || !nameOf(s, t, readOf(t), name) || !s.dumped.insert(name).second)
        return;
    char path[512];
    std::snprintf(path, sizeof(path), "%s/%llx-%llx-%08x.pam", dumpDirectory(), (unsigned long long)name.texels,
                  (unsigned long long)name.clut, (t.psm & 0x3Fu) | (log2of(t.width) << 6) | (log2of(t.height) << 10));
    std::FILE *file = std::fopen(path, "wb");
    if (!file)
        return;
    std::fprintf(file, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", t.width,
                 t.height);
    s.bytes.resize(size_t(t.width) * t.height * 4u);
    for (uint32_t y = 0; y < t.height; ++y)
        for (uint32_t x = 0; x < t.width; ++x)
            std::copy_n(t.colors + std::min<uint32_t>(t.indices[size_t(y) * t.heldWidth + x], t.entries - 1u) * 4u, 4u,
                        s.bytes.data() + (size_t(y) * t.width + x) * 4u);
    std::fwrite(s.bytes.data(), 1u, s.bytes.size(), file);
    std::fclose(file);
}

bool forget(native::Id id)
{
    State &s = state();
    for (auto it = s.made.begin(); it != s.made.end(); ++it)
        if (it->second.id == id)
        {
            s.madeBytes -= it->second.bytes;
            s.made.erase(it);
            s.answers.clear();
            return true;
        }
    return false;
}

Counts counts()
{
    return state().counts;
}

bool selfTest()
{
    // Random textures written into the GS's memory as the game's uploads
    // are, then named from there as the GS backend does and from the same
    // indices here.
    std::mt19937 rng(4321);
    std::vector<uint8_t> memory(4u << 20);
    dq8::gfx::GsVram vram;
    vram.attach(memory.data(), static_cast<uint32_t>(memory.size()));
    std::vector<uint8_t> indices, packed, blocks, scratch;
    for (int round = 0; round < 400; ++round)
    {
        const bool four = (round & 1) != 0;
        Source t;
        t.psm = four ? kT4 : kT8;
        t.width = (four ? 32u : 16u) << rng() % 5u;
        t.height = 16u << rng() % 5u;
        t.heldWidth = t.width << rng() % 2u; // a draw may read a part of what is held
        t.heldHeight = t.height << rng() % 2u;
        const uint32_t bufferWidth = std::max(2u, (t.heldWidth + 63u) / 64u), base = rng() % 0x2000u;
        indices.resize(size_t(t.heldWidth) * t.heldHeight);
        for (uint8_t &i : indices)
            i = static_cast<uint8_t>(rng()) & (four ? 15u : 255u);
        t.indices = indices.data();
        for (uint32_t y = 0; y < t.heldHeight; ++y)
        {
            const uint8_t *row = indices.data() + size_t(y) * t.heldWidth;
            if (!four)
            {
                vram.writeRunT8(base, bufferWidth, 0u, t.heldWidth, 0u, y, row, t.heldWidth);
                continue;
            }
            packed.assign(t.heldWidth / 2u, uint8_t(0));
            for (uint32_t x = 0; x < t.heldWidth; ++x)
                packed[x / 2u] |= static_cast<uint8_t>(row[x] << ((x & 1u) * 4u));
            vram.writeRunT4(base, bufferWidth, 0u, t.heldWidth, 0u, y, packed.data(), t.heldWidth);
        }
        blocks.clear();
        vram.appendBlocks(four, base, bufferWidth, t.width, t.height, blocks);
        uint64_t hash = 0u;
        if (!texelHash(t, scratch, hash) || hash != XXH3_64bits(blocks.data(), blocks.size()))
        {
            std::fprintf(stderr, "[selftest] a %s texture of %ux%u (held %ux%u) is named otherwise\n",
                         four ? "T4" : "T8", t.width, t.height, t.heldWidth, t.heldHeight);
            return false;
        }
    }
    std::printf("[selftest] whole textures: 400 named from their indices as from the GS's memory\n");
    return true;
}

} // namespace rg::nativewholes

#endif // RG_HAS_SDLGPU
