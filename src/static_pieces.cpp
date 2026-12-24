#include "static_pieces.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

#if defined(__x86_64__) || defined(_M_X64)
#include <emmintrin.h>
#endif

#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"
#include "vif1_thread.h"

namespace rg::pieces
{
namespace
{

constexpr uint32_t kBuildLinks = 0x15AF00u; // ModelMeshLinksBuildFromRes(mesh, ?, heap, temporary heap)
constexpr uint32_t kLinksTable = 0x470010u; // the class whose pieces are built once
constexpr uint32_t kRamMask = 0x01FFFFFFu;
constexpr uint32_t kHeader = 0x6C008000u; // UNPACK V4-32 to TOP: a piece's first
constexpr uint32_t kVu1Quads = 1024u;

PS2Runtime::RecompiledFunction g_build = nullptr;

// All the game's thread's, by physical address: in order, and to look up.
std::map<uint32_t, std::shared_ptr<Kept>> g_runs;
std::unordered_map<uint32_t, std::shared_ptr<Kept>> g_at;
std::map<uint32_t, std::pair<uint32_t, uint32_t>> g_heapTop; // per mesh under way: its heap, and the heap's count before
uint64_t g_list = 0;
uint32_t g_next = 0; // the next run compared unasked
std::atomic<uint64_t> g_held{0}, g_heldBytes{0}, g_refused{0}, g_changed{0};

uint32_t word(const uint8_t *p)
{
    uint32_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

uint32_t guest(const uint8_t *rdram, uint32_t address)
{
    address &= kRamMask;
    return address + 4u <= PS2_RAM_SIZE ? word(rdram + address) : 0u;
}

// Whether `size` bytes (whole quadwords) are the same. Windows' memcmp goes
// eight bytes at a time, and this reads a megabyte a list.
bool same(const uint8_t *a, const uint8_t *b, size_t size)
{
#if defined(__x86_64__) || defined(_M_X64)
    size_t at = 0u;
    const auto differ = [&](size_t i) {
        return _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i *>(a + i)),
                             _mm_loadu_si128(reinterpret_cast<const __m128i *>(b + i)));
    };
    const auto none = [](__m128i bits) {
        return _mm_movemask_epi8(_mm_cmpeq_epi8(bits, _mm_setzero_si128())) == 0xFFFF;
    };
    for (; at + 64u <= size; at += 64u)
        if (!none(_mm_or_si128(_mm_or_si128(differ(at), differ(at + 16u)),
                               _mm_or_si128(differ(at + 32u), differ(at + 48u)))))
            return false;
    for (; at + 16u <= size; at += 16u)
        if (!none(differ(at)))
            return false;
    return std::memcmp(a + at, b + at, size - at) == 0;
#else
    return std::memcmp(a, b, size) == 0;
#endif
}

using Runs = std::map<uint32_t, std::shared_ptr<Kept>>;

Runs::iterator forget(Runs::iterator it)
{
    g_heldBytes.fetch_sub(it->second->bytes.size(), std::memory_order_relaxed);
    g_held.fetch_sub(1u, std::memory_order_relaxed);
    g_at.erase(it->first);
    return g_runs.erase(it);
}

// What the memory from `from` to `to` held before a build wrote there.
void forgetRange(uint32_t from, uint32_t to)
{
    auto it = g_runs.lower_bound(from);
    if (it != g_runs.begin())
    {
        const auto before = std::prev(it);
        if (before->first + before->second->bytes.size() > from)
            it = before;
    }
    while (it != g_runs.end() && it->first < to)
        it = forget(it);
}

void afterBuild(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t mesh)
{
    uint32_t heap = 0u, before = 0u;
    if (const auto it = g_heapTop.find(mesh); it != g_heapTop.end())
    {
        heap = it->second.first;
        before = it->second.second;
        g_heapTop.erase(it);
    }
    if (guest(rdram, mesh + 0x50u) != kLinksTable)
        return;
    if (guest(rdram, heap + 0x2Cu) <= before)
        return; // built above the heap's top, never reserved
    std::set<uint32_t> mine; // the runs of this build: two groups may share one
    uint32_t group = guest(rdram, mesh + 0x130u);
    for (uint32_t groups = 0u; group != 0u && groups < 4096u; ++groups, group = guest(rdram, group))
    {
        uint32_t ref = guest(rdram, group + 0x10u) & kRamMask;
        for (uint32_t items = 0u; ref != 0u && items < 65536u; ++items, ref += 16u)
        {
            const uint32_t tag = guest(rdram, ref);
            if ((tag >> 28) != 3u)
                break;
            const uint32_t bytes = (tag & 0xFFFFu) * 16u;
            const uint32_t from = guest(rdram, ref + 4u) & kRamMask;
            if (bytes == 0u || from + bytes > PS2_RAM_SIZE || !mine.insert(from).second)
                continue;
            forgetRange(from, from + bytes);
            auto run = std::make_shared<Kept>();
            run->phys = from;
            run->bytes.assign(rdram + from, rdram + from + bytes);
            if (!read(*run))
            {
                g_refused.fetch_add(1u, std::memory_order_relaxed);
                continue;
            }
            g_held.fetch_add(1u, std::memory_order_relaxed);
            g_heldBytes.fetch_add(bytes, std::memory_order_relaxed);
            g_at[from] = run;
            g_runs[from] = std::move(run);
        }
    }
}

void build(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!rg::vif1::keepingPieces())
    {
        g_build(rdram, ctx, runtime);
        return;
    }
    const uint32_t mesh = getRegU32(ctx, 4);
    const uint32_t heap = getRegU32(ctx, 6);
    g_heapTop[mesh] = {heap, guest(rdram, heap + 0x2Cu)};
    rg::hooks::callThen(g_build, rdram, ctx, runtime, &afterBuild, mesh);
}

} // namespace

Keep keeping()
{
    static const Keep keep = [] {
        const char *value = std::getenv("RG_PIECES");
        return !value || !*value              ? Keep::On
               : std::strcmp(value, "0") == 0 ? Keep::Off
               : std::strcmp(value, "check") == 0 ? Keep::Check
                                                  : Keep::On;
    }();
    return keep;
}

bool gpuBones()
{
    static const bool on = [] {
        const char *v = std::getenv("RG_GPU_BONES");
        return !v || std::strcmp(v, "0") != 0;
    }();
    return on;
}

bool read(Kept &run)
{
    run.pieces.clear();
    run.codes.clear();
    run.quads = 0u;
    run.colors = run.bones = run.normals = true;
    const uint8_t *data = run.bytes.data();
    const uint32_t size = static_cast<uint32_t>(run.bytes.size());
    struct Code
    {
        uint32_t from, to;           // its bytes
        uint32_t quad, quads, lanes; // what an UNPACK writes, from TOP
        uint32_t step;               // a quadword every so many
        uint32_t needs;              // the lanes to be written over before it can go: all of an S format's
        size_t piece;
        bool kept;
    };
    std::vector<Code> codes;
    bool open = false; // a header without its MSCNT yet
    uint32_t step = 0u; // STCYCL's: a quadword after another, or every second one (the bones' weights)
    std::bitset<kVu1Quads> written;   // of the open piece, from TOP
    const auto whole = [&](uint32_t first, uint32_t count) {
        if (first > kVu1Quads || count > kVu1Quads - first)
            return false;
        for (uint32_t quad = first; quad < first + count; ++quad)
            if (!written[quad])
                return false;
        return true;
    };
    for (uint32_t at = 0u; at < size;)
    {
        if (at + 4u > size)
            return false;
        const uint32_t code = word(data + at);
        const uint32_t op = code >> 24;
        at += 4u;
        if (op == 0x00u) // NOP
            continue;
        if (op == 0x01u) // STCYCL
        {
            step = code & 0xFFu;
            if ((code & 0xFF00u) != 0x0100u || step == 0u || step > (gpuBones() ? 2u : 1u))
                return false;
            codes.push_back({at - 4u, at, 0u, 0u, 0u, 0u, 0u, 0u, true});
            continue;
        }
        if (op == 0x17u) // MSCNT: the piece is whole
        {
            if (!open)
                return false;
            open = false;
            // The header's counts and where its sections are, from quad 2 on.
            const uint8_t *header = data + run.pieces.back().header;
            const uint32_t count = word(header + 4u) & 0xFFFFu;
            const uint32_t uvs = word(header + 16u) & 0xFFFFu, colors = word(header + 20u) & 0xFFFFu;
            if (count == 0u || !whole(2u, count) || !whole(2u + uvs, count))
                return false;
            run.colors = run.colors && whole(2u + colors, count);
            run.normals = run.normals && whole(2u + (word(header + 12u) & 0xFFFFu), count);
            run.bones = run.bones && whole(2u + (word(header + 24u) & 0xFFFFu), 2u * count);
            codes.push_back({at - 4u, at, 0u, 0u, 0u, 0u, 0u, 0u, true});
            continue;
        }
        // UNPACK: no mask, no interrupt, not the 5-bit colors.
        if ((op & 0xF0u) != 0x60u || (op & 3u) == 3u || step == 0u)
            return false;
        const uint32_t count = ((code >> 16) & 0xFFu) == 0u ? 256u : (code >> 16) & 0xFFu;
        const uint32_t bytes = (count * (((op >> 2) & 3u) + 1u) * (4u >> (op & 3u)) + 3u) & ~3u;
        if (bytes > size - at)
            return false;
        const uint32_t to = code & 0x3FFu;
        const uint32_t end = to + (count - 1u) * step + 1u;
        if ((code & 0x8000u) == 0u || end > kVu1Quads) // from TOP on only
            return false;
        if ((code & 0xFF00FFFFu) == kHeader)
        {
            if (open || count != 2u || step != 1u)
                return false;
            open = true;
            written.reset();
            run.pieces.push_back({at});
        }
        else if (!open || to < 2u)
            return false;
        for (uint32_t quad = to; quad < end; quad += step)
            written.set(quad);
        run.quads = std::max(run.quads, end);
        const uint32_t lanes = ((op >> 2) & 3u) + 1u;
        codes.push_back({at - 4u, at + bytes, to, count, lanes, step, lanes == 1u ? 4u : lanes,
                         run.pieces.size() - 1u, false});
        at += bytes;
    }
    if (open || run.pieces.empty())
        return false;
    // From the last on: an UNPACK stays where it writes a lane no later one
    // of the same buffer (every other piece's) does. Another program may
    // read what a piece leaves: a character's three textured vertices in a
    // battle come without UVs, and are drawn with those left there.
    std::array<std::array<uint8_t, kVu1Quads>, 2> after{};
    for (auto code = codes.rbegin(); code != codes.rend(); ++code)
    {
        auto &lanes = after[code->piece & 1u];
        for (uint32_t i = 0u, quad = code->quad; i < code->quads; ++i, quad += code->step)
        {
            code->kept = code->kept || lanes[quad] < code->needs;
            lanes[quad] = std::max(lanes[quad], static_cast<uint8_t>(code->lanes));
        }
    }
    for (const Code &code : codes)
        if (code.kept)
            run.codes.insert(run.codes.end(), data + code.from, data + code.to);
    return true;
}

void startList(PS2Memory &memory)
{
    ++g_list;
    // One more run a list, asked for or not: what the game freed and wrote
    // over goes within seconds.
    if (g_runs.empty())
        return;
    auto it = g_runs.lower_bound(g_next);
    if (it == g_runs.end())
        it = g_runs.begin();
    g_next = it->first + 1u;
    if (!same(memory.getRDRAM() + it->first, it->second->bytes.data(), it->second->bytes.size()))
        forget(it);
}

std::shared_ptr<Kept> find(PS2Memory &memory, uint32_t address, uint32_t bytes)
{
    if (memory.isScratchpad(address))
        return {};
    const uint32_t phys = memory.translateAddress(address);
    const auto at = g_at.find(phys);
    if (at == g_at.end() || at->second->bytes.size() != bytes)
        return {};
    Kept &run = *at->second;
    if (run.comparedIn != g_list)
    {
        if (!same(memory.getRDRAM() + phys, run.bytes.data(), bytes))
        {
            g_changed.fetch_add(1u, std::memory_order_relaxed);
            forget(g_runs.find(phys));
            return {};
        }
        run.comparedIn = g_list;
    }
    return at->second;
}

Counts counts()
{
    return {g_held.load(std::memory_order_relaxed), g_heldBytes.load(std::memory_order_relaxed),
            g_refused.load(std::memory_order_relaxed), g_changed.load(std::memory_order_relaxed)};
}

void install(PS2Runtime &runtime)
{
    if (keeping() == Keep::Off)
        return;
    if (!rg::timing::hookFunction(runtime, kBuildLinks, &build, g_build))
        std::fprintf(stderr, "[pieces] no hook at %08x: no model's pieces are kept\n", kBuildLinks);
}

namespace
{
// A run of random pieces, as the game builds them.
struct Random
{
    uint64_t seed = 0x9E3779B97F4A7C15ull;
    uint64_t operator()()
    {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    }
    float within(float most) { return (static_cast<float>((*this)() % 2000001u) / 1000000.0f - 1.0f) * most; }
};

void put(std::vector<uint8_t> &out, uint32_t value)
{
    const auto *p = reinterpret_cast<const uint8_t *>(&value);
    out.insert(out.end(), p, p + 4u);
}

void putUnpack(std::vector<uint8_t> &out, Random &next, uint32_t op, uint32_t count, uint32_t to)
{
    put(out, (op << 24) | (count << 16) | 0x8000u | to);
    const uint32_t bytes = (count * (((op >> 2) & 3u) + 1u) * (4u >> (op & 3u)) + 3u) & ~3u;
    for (uint32_t i = 0u; i < bytes; i += 4u)
        put(out, static_cast<uint32_t>(next()));
}

// The UNPACKs of one piece, into VU1 memory at `top`: signed, one quadword
// a vector; a lane the format does not have is left as it is.
void unpack(const uint8_t *data, uint32_t &at, uint8_t *vu, uint32_t top)
{
    for (;;)
    {
        const uint32_t code = word(data + at), op = code >> 24;
        at += 4u;
        if (op == 0x17u)
            return;
        if (op < 0x60u)
            continue;
        const uint32_t lanes = ((op >> 2) & 3u) + 1u, size = 4u >> (op & 3u), count = (code >> 16) & 0xFFu;
        for (uint32_t v = 0u; v < count; ++v)
            for (uint32_t lane = 0u; lane < lanes; ++lane)
            {
                const uint8_t *from = data + at + (v * lanes + lane) * size;
                int32_t value = 0;
                if (size == 4u)
                    std::memcpy(&value, from, 4u);
                else if (size == 2u)
                    value = static_cast<int16_t>(from[0] | (from[1] << 8));
                else
                    value = static_cast<int8_t>(from[0]);
                std::memcpy(vu + ((top + (code & 0x3FFu) + v) & 1023u) * 16u + lane * 4u, &value, 4u);
            }
        at += (count * lanes * size + 3u) & ~3u;
    }
}
} // namespace

#if !defined(RG_HAS_SDLGPU)
// No native renderer in this build: nothing is kept.
bool selfTest() { return true; }
#else
bool selfTest()
{
    Random next;
    const auto fail = [](int round, const char *what) {
        std::fprintf(stderr, "[selftest] pieces: round %d: %s\n", round, what);
        return false;
    };
    const rg::vu1native::Program programs[] = {
        {"strip", rg::vu1native::Cull::GuardBand, rg::vu1native::Color::PerVertex},
        {"facing strip", rg::vu1native::Cull::GuardBandAndBackface, rg::vu1native::Color::PerVertex},
        {"plain color", rg::vu1native::Cull::GuardBandAndBackface, rg::vu1native::Color::Material},
        {"uncut", rg::vu1native::Cull::None, rg::vu1native::Color::Material},
    };
    uint64_t drawn = 0u, broken = 0u, moved = 0u, still = 0u, corners = 0u, saved = 0u, apart = 0u, whole = 0u;
    std::vector<uint8_t> vu(kVu1Quads * 16u), bare;
    std::vector<std::vector<uint8_t>> packets, keptPackets;
    for (int round = 0; round < 20000; ++round)
    {
        const rg::vu1native::Program &program = programs[next() % std::size(programs)];
        if (!rg::vu1native::keepable(program))
            return fail(round, "a program is not keepable");
        // The constants, near enough to a scene that some triangles are cut.
        for (uint32_t i = 0u; i < 112u * 4u; ++i)
        {
            const float f = next.within(2.0f);
            std::memcpy(vu.data() + i * 4u, &f, 4u);
        }
        const auto set = [&vu](uint32_t quad, uint32_t lane, uint32_t value) {
            std::memcpy(vu.data() + quad * 16u + lane * 4u, &value, 4u);
        };
        set(76u, 2u, 0u);
        set(81u, 0u, next() % 2u ? 2u : 0u);
        set(87u, 1u, static_cast<uint32_t>(next()) & 0x1250u);
        for (uint32_t lane = 0u; lane < 4u; ++lane)
            set(88u, lane, 0u);
        const float ahead = 3.0f;
        std::memcpy(vu.data() + 71u * 16u + 12u, &ahead, 4u);
        std::memcpy(vu.data() + 75u * 16u + 12u, &ahead, 4u);

        Kept run;
        const uint32_t count = 1u + static_cast<uint32_t>(next() % 6u);
        const bool list = next() % 4u == 0u;
        std::vector<uint32_t> starts;
        put(run.bytes, 0x01000101u);
        for (uint32_t p = 0u; p < count; ++p)
        {
            const uint32_t n = list ? 3u * (1u + static_cast<uint32_t>(next() % 14u))
                                    : 1u + static_cast<uint32_t>(next() % 42u);
            starts.push_back(static_cast<uint32_t>(run.bytes.size()));
            put(run.bytes, 0x6C028000u);
            for (const uint32_t w : {list ? 3u : 4u, n, n | 0x8000u, 0u, n, 2u * n, 0u, 0u})
                put(run.bytes, w);
            putUnpack(run.bytes, next, 0x69u, n, 2u);
            putUnpack(run.bytes, next, 0x65u, n, 2u + n);
            putUnpack(run.bytes, next, 0x6Eu, n, 2u + 2u * n);
            put(run.bytes, 0x17000000u);
        }
        while (run.bytes.size() % 16u != 0u)
            put(run.bytes, 0u);
        if (!read(run) || run.pieces.size() != count || !run.colors)
            return fail(round, "a run is not read");

        // Broken in one place, it is refused.
        {
            Kept bad;
            bad.bytes = run.bytes;
            const uint32_t at = starts[next() % count];
            const uint32_t uvs = at + 36u + 4u + ((word(run.bytes.data() + at + 8u) * 6u + 3u) & ~3u);
            switch (next() % 10u)
            {
            case 0: bad.bytes[at + 3u] |= 0x10u; break;     // masked
            case 1: bad.bytes[at + 3u] |= 0x80u; break;     // an interrupt
            case 2: bad.bytes[at + 1u] &= 0x7Fu; break;     // not from TOP
            case 3: bad.bytes[uvs] += 1u; break;            // a section short of its first
            case 4: bad.bytes[0] = 2u; break;               // STCYCL 2, 1
            case 6: bad.bytes[at + 36u] += 1u; break;       // the positions likewise
            case 7: bad.bytes[uvs + 3u] |= 0x10u; break;    // the UVs masked
            case 8: bad.bytes[uvs + 1u] &= 0x7Fu; break;    // the UVs not from TOP
            case 5: std::memset(bad.bytes.data(), 0, 4u); break; // no STCYCL
            default: bad.bytes.resize(at + 36u); break;     // cut short
            }
            if (read(bad))
                return fail(round, "a broken run is read");
            ++broken;
        }

        const uint32_t base = 200u, room = 400u;
        // Its codes leave the memory it leaves, over whatever was there.
        {
            for (uint32_t quad = base; quad < base + 2u * room; ++quad)
                for (uint32_t lane = 0u; lane < 4u; ++lane)
                    set(quad, lane, static_cast<uint32_t>(next()));
            bare = vu;
            uint32_t whole = 0u, less = 0u;
            for (uint32_t p = 0u; p < count; ++p)
            {
                unpack(run.bytes.data(), whole, vu.data(), base + (p & 1u) * room);
                unpack(run.codes.data(), less, bare.data(), base + (p & 1u) * room);
            }
            if (less != run.codes.size() || bare != vu)
                return fail(round, "its codes leave another memory");
            saved += run.bytes.size() - run.codes.size();
        }
        const auto decode = [&](std::vector<std::vector<GSNativeMesh::Vertex>> &pieces, bool compare) -> const char * {
            uint32_t at = 0u;
            for (uint32_t p = 0u; p < count; ++p)
            {
                const uint32_t top = base + (p & 1u) * room;
                for (uint32_t w = 0u; w < room * 4u; ++w) // what an older piece left
                    set(top, w, static_cast<uint32_t>(next()));
                bare = vu;
                unpack(run.bytes.data(), at, vu.data(), top);
                if (rg::vu1native::declineChunk(program, vu.data(), top, true))
                    return "a piece is not drawn natively";
                GSNativeMesh mesh;
                rg::vu1native::buildMesh(program, vu.data(), top, packets, mesh, false);
                if (compare)
                {
                    GSNativeMesh::Header header;
                    rg::vu1native::KeptKey key;
                    rg::vu1native::keptStart(program, bare.data(), top, run.bytes.data() + run.pieces[p].header,
                                             keptPackets, header, key);
                    if (packets != keptPackets)
                        return "the state differs";
                    if (std::memcmp(&header, &mesh.header, sizeof(header)) != 0)
                        return "the header differs";
                }
                pieces.push_back(std::move(mesh.vertices));
            }
            return nullptr;
        };
        const auto keyNow = [&] {
            GSNativeMesh::Header header;
            rg::vu1native::KeptKey key;
            bare = vu;
            rg::vu1native::keptStart(program, bare.data(), base, run.bytes.data() + run.pieces[0].header, keptPackets,
                                     header, key);
            return std::pair(header, key);
        };
        std::vector<std::vector<GSNativeMesh::Vertex>> pieces, again;
        if (const char *what = decode(pieces, true))
            return fail(round, what);
        const auto [header, key] = keyNow();
        const auto kept = rg::nativeproducer::keepVertices(pieces, key.most);
        const uint32_t first = static_cast<uint32_t>(next() % count);
        if (!rg::nativeproducer::checkKept(header, pieces, first, rg::nativeproducer::keptTogether(*kept, first), kept,
                                           vu.data()))
            return fail(round, "the triangles or the alpha differ");
        ++drawn;
        corners += header.clips != 0u;

        // Pieces of other alphas do not go together.
        const size_t most = rg::nativeproducer::keptTogether(*kept, 0u);
        if (most < count && rg::nativeproducer::checkKept(header, pieces, 0u, most + 1u, kept, vu.data()))
            return fail(round, "pieces of two ranges of alpha taken as one");
        ++(most < count ? apart : whole);

        // Another constant: where the vertices differ, so does the key.
        const uint32_t quads[] = {39u, 42u, 43u, 77u, 78u, 79u, 81u, 82u, 83u};
        const float other = next.within(2.0f);
        const uint32_t quad = quads[next() % std::size(quads)];
        std::memcpy(vu.data() + quad * 16u + (quad == 81u ? 3u : next() % 4u) * 4u, &other, 4u);
        if (const char *what = decode(again, false))
            return fail(round, what);
        bool differ = false;
        for (uint32_t p = 0u; p < count; ++p)
            differ = differ || std::memcmp(pieces[p].data(), again[p].data(),
                                           pieces[p].size() * sizeof(GSNativeMesh::Vertex)) != 0;
        const auto after = keyNow().second;
        const bool sameKey = std::memcmp(&key, &after, sizeof(key)) == 0;
        if (differ && sameKey)
            return fail(round, "other vertices under the same key");
        ++(differ ? moved : still);
    }
    if (moved == 0u || still == 0u || corners == 0u || saved < 100000u || apart == 0u || whole == 0u)
        return fail(20000, "a kind of round never came up");
    std::printf("[selftest] pieces: %llu runs drawn as their pieces one by one, %llu broken ones refused, %llu changed "
                "constants told apart\n",
                static_cast<unsigned long long>(drawn), static_cast<unsigned long long>(broken),
                static_cast<unsigned long long>(moved));
    return true;
}
#endif

} // namespace rg::pieces
