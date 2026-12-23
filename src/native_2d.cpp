#include "native_2d.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "gif_events.h"
#include "native_producer.h"

namespace rg::native2d
{
namespace
{
// Into `packet`, every byte of it written.
void adPacketInto(std::vector<uint8_t> &packet, const std::vector<std::pair<uint8_t, uint64_t>> &writes)
{
    packet.resize(16u + writes.size() * 16u);
    // NLOOP writes, EOP, PACKED, one register: A+D.
    const uint64_t tag[2] = {static_cast<uint64_t>(writes.size()) | (1ull << 15) | (1ull << 60), 0xEull};
    std::memcpy(packet.data(), tag, sizeof(tag));
    for (size_t i = 0; i < writes.size(); ++i)
    {
        const uint64_t pair[2] = {writes[i].second, writes[i].first};
        std::memcpy(packet.data() + 16u + i * 16u, pair, sizeof(pair));
    }
}

std::vector<uint8_t> adPacket(const std::vector<std::pair<uint8_t, uint64_t>> &writes)
{
    std::vector<uint8_t> packet;
    adPacketInto(packet, writes);
    return packet;
}

GSNativeMesh::Header screenHeader()
{
    GSNativeMesh::Header header{};
    header.matrix[0][0] = header.matrix[1][1] = header.matrix[2][2] = header.matrix[3][3] = 1.0f;
    header.fog[0] = header.fog[1] = 255.0f; // F = 255: no fog
    header.colorMax[0] = header.colorMax[1] = header.colorMax[2] = header.colorMax[3] = 255.0f;
    header.triangleList = 1u;
    return header;
}
// What the GS would carry from one packet to the next, mirrored per thread:
// the GIF vertex state, a strip or fan under way, PRMODECONT and PRMODE.
// build keeps it for what it converts, observe for what goes to the GS
// as it is.
struct Carried
{
    rg::gif::GifState state;
    std::vector<rg::gif::GifEvent> queue;
    uint16_t queuePrim = 0xFFFFu;
    bool attributesFromPrim = true; // PRMODECONT AC
    uint16_t prmode = 0u;
};
thread_local Carried t_carried;

bool sameEvent(const rg::gif::GifEvent &a, const rg::gif::GifEvent &b)
{
    return a.kind == b.kind && a.reg == b.reg && a.value == b.value && a.drawing == b.drawing && a.fog == b.fog &&
           a.prim == b.prim && a.x == b.x && a.y == b.y && a.z == b.z && a.f == b.f &&
           std::memcmp(a.rgba, b.rgba, sizeof(a.rgba)) == 0 && std::memcmp(&a.q, &b.q, sizeof(a.q)) == 0 &&
           std::memcmp(&a.s, &b.s, sizeof(a.s)) == 0 && std::memcmp(&a.t, &b.t, sizeof(a.t)) == 0 && a.u == b.u &&
           a.v == b.v;
}

bool sameCarried(const Carried &a, const Carried &b)
{
    const rg::gif::GifState &x = a.state, &y = b.state;
    return x.prim == y.prim && std::memcmp(x.rgba, y.rgba, sizeof(x.rgba)) == 0 &&
           std::memcmp(&x.q, &y.q, sizeof(x.q)) == 0 && std::memcmp(&x.s, &y.s, sizeof(x.s)) == 0 &&
           std::memcmp(&x.t, &y.t, sizeof(x.t)) == 0 && x.u == y.u && x.v == y.v && x.f == y.f &&
           a.queuePrim == b.queuePrim && a.attributesFromPrim == b.attributesFromPrim && a.prmode == b.prmode &&
           std::equal(a.queue.begin(), a.queue.end(), b.queue.begin(), b.queue.end(), sameEvent);
}

// registersOnly, without its check.
bool takeRegisters(const uint8_t *data, uint32_t size, uint8_t *pairs, uint32_t &count)
{
    Carried &carried = t_carried;
    rg::gif::GifState state = carried.state;
    if (!rg::gif::registerWrites(data, size, state, pairs, kMostWrites, count))
        return false;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t reg = pairs[i * 16u + 8u];
        if ((reg >= 0x50u && reg <= 0x53u) || (reg >= 0x60u && reg <= 0x62u))
            return false;
    }
    carried.state = state;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t reg = pairs[i * 16u + 8u];
        if (reg != 0x00u && reg != 0x1Au && reg != 0x1Bu)
            continue;
        uint64_t value;
        std::memcpy(&value, pairs + i * 16u, sizeof(value));
        if (reg == 0x1Au)
            carried.attributesFromPrim = (value & 1u) != 0u;
        else if (reg == 0x1Bu)
            carried.prmode = static_cast<uint16_t>(value & 0x7F8u);
        else
        {
            carried.queue.clear();
            carried.queuePrim = 0xFFFFu;
        }
    }
    return true;
}

// Whether build, from `before`, gives the writes registersOnly gave and
// leaves the converter as it did. The converter is left as registersOnly
// left it.
bool asBuild(const Carried &before, const uint8_t *data, uint32_t size, const uint8_t *pairs, uint32_t count)
{
    const Carried after = t_carried;
    t_carried = before;
    thread_local std::vector<Piece> pieces;
    const Span one{data, size};
    std::string why;
    bool vertices = true;
    bool same = build(&one, 1u, pieces, why, &vertices) && !vertices && sameCarried(t_carried, after) &&
                pieces.size() == (count != 0u ? 1u : 0u);
    if (same && count != 0u)
        same = !pieces[0].view && pieces[0].packet.size() == 16u + size_t(count) * 16u &&
               std::memcmp(pieces[0].packet.data() + 16u, pairs, size_t(count) * 16u) == 0;
    t_carried = after;
    return same;
}

bool registerCheck()
{
    static const bool on = [] {
        const char *value = std::getenv("RG_NATIVE_2D_CHECK");
        return value && std::strcmp(value, "0") != 0;
    }();
    return on;
}
} // namespace

std::vector<uint8_t> registerPacket(const std::vector<std::pair<uint8_t, uint64_t>> &writes)
{
    return adPacket(writes);
}

bool enabled()
{
    static const bool on = [] {
        const char *value = std::getenv("RG_NATIVE_2D");
        return rg::nativeproducer::pipelineOn() && !(value && std::strcmp(value, "0") == 0);
    }();
    return on;
}

bool registersOnly(const uint8_t *data, uint32_t size, uint8_t *pairs, uint32_t &count)
{
    if (!registerCheck())
        return takeRegisters(data, size, pairs, count);
    const Carried before = t_carried;
    if (!takeRegisters(data, size, pairs, count))
    {
        if (!sameCarried(before, t_carried))
            std::fprintf(stderr, "[native2d] register check: differ, a refused packet changed the converter\n");
        return false;
    }
    static std::atomic<uint64_t> checked{0u}, differ{0u};
    if (!asBuild(before, data, size, pairs, count) && differ.fetch_add(1u) < 8u)
        std::fprintf(stderr, "[native2d] register check: differ, a packet of %u bytes, %u writes\n", size, count);
    const uint64_t n = ++checked;
    if (n % 1000000u == 0u)
        std::fprintf(stderr, "[native2d] register check: %llu packets, differ %llu\n",
                     static_cast<unsigned long long>(n), static_cast<unsigned long long>(differ.load()));
    return true;
}

bool selfTestRegisters()
{
    // Random packets, of one to three tags of any kind, any registers and
    // values, cut short now and then, through one converter in a row, so a
    // strip can be under way: what registersOnly takes against build, and
    // what it refuses left to build, as sendPacket does.
    uint64_t seed = 0x9E3779B97F4A7C15ull;
    const auto next = [&seed] {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    static constexpr uint8_t kRegisters[] = {0x00u, 0x01u, 0x02u, 0x03u, 0x06u, 0x07u, 0x08u, 0x0Au, 0x14u,
                                             0x16u, 0x18u, 0x1Au, 0x1Bu, 0x3Bu, 0x3Du, 0x3Fu, 0x40u, 0x42u,
                                             0x46u, 0x47u, 0x4Cu, 0x4Eu, 0x7Fu, 0xFFu};
    static constexpr uint8_t kSeldom[] = {0x04u, 0x05u, 0x0Cu, 0x0Du, 0x50u, 0x51u, 0x52u, 0x53u, 0x60u, 0x61u, 0x62u};
    const Carried kept = t_carried;
    t_carried = Carried{};
    std::vector<uint8_t> packet;
    std::vector<Piece> pieces;
    uint64_t taken = 0u, writes = 0u, refused = 0u, underWay = 0u, several = 0u;
    bool ok = true;
    for (int round = 0; round < 1000000 && ok; ++round)
    {
        packet.clear();
        const auto quad = [&packet](uint64_t lo, uint64_t hi) {
            const uint64_t q[2] = {lo, hi};
            const auto *bytes = reinterpret_cast<const uint8_t *>(q);
            packet.insert(packet.end(), bytes, bytes + sizeof(q));
        };
        const bool drawing = next() % 8u == 0u;
        const uint32_t tags = 1u + static_cast<uint32_t>(next() % 3u);
        for (uint32_t t = 0; t < tags; ++t)
        {
            const uint32_t nloop = static_cast<uint32_t>(next() % 64u == 0u ? next() % 40u : next() % 5u);
            const uint32_t nreg = next() % 4u != 0u ? 1u : static_cast<uint32_t>(next() % 16u);
            const uint32_t flg = next() % 32u == 0u ? static_cast<uint32_t>(next() % 4u) : 0u;
            uint64_t regs = 0u;
            for (uint32_t r = 0; r < 16u; ++r)
            {
                uint64_t d = next() % 4u != 0u ? 0xEu : next() % 16u;
                if (!drawing && (d == 4u || d == 5u || d == 0xCu || d == 0xDu))
                    d = 0xFu;
                regs |= d << (4u * r);
            }
            const uint64_t eop = next() % 2u, pre = next() % 4u == 0u, prim = next() % 7u | (next() & 0x7F8u);
            quad(uint64_t(nloop) | eop << 15 | pre << 46 | prim << 47 | uint64_t(flg) << 58 | uint64_t(nreg) << 60,
                 regs);
            for (uint32_t i = 0; i < nloop * (nreg == 0u ? 16u : nreg); ++i)
            {
                const uint64_t reg = next() % (drawing ? 4u : 256u) == 0u ? kSeldom[next() % std::size(kSeldom)]
                                                                         : kRegisters[next() % std::size(kRegisters)];
                // The type 7 would stop build half way.
                const uint64_t value = reg == 0u ? next() % 7u | (next() & ~7ull) : next();
                quad(value, reg | (next() & ~0xFFull));
            }
        }
        if (next() % 32u == 0u && packet.size() > 16u) // cut short
            packet.resize(16u + next() % (packet.size() / 16u) * 16u);
        const uint32_t size = static_cast<uint32_t>(packet.size());
        const Carried before = t_carried;
        alignas(16) uint8_t pairs[kMostWrites * 16u];
        uint32_t count = 0u;
        if (takeRegisters(packet.data(), size, pairs, count))
        {
            ok = asBuild(before, packet.data(), size, pairs, count);
            // The registers sendRaw must see (transfers, SIGNAL, FINISH, LABEL).
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint8_t reg = pairs[i * 16u + 8u];
                ok = ok && !(reg >= 0x50u && reg <= 0x53u) && !(reg >= 0x60u && reg <= 0x62u);
            }
            ++taken;
            writes += count;
            underWay += !before.queue.empty();
            several += tags > 1u;
        }
        else
        {
            ok = sameCarried(before, t_carried);
            const Span one{packet.data(), size};
            std::string why;
            build(&one, 1u, pieces, why);
            ++refused;
        }
        if (!ok)
            std::fprintf(stderr, "[selftest] registers: round %d differs (%u bytes, %u tags, %u writes)\n", round,
                         size, tags, count);
    }
    t_carried = kept;
    if (ok && (taken == 0u || refused == 0u || underWay == 0u || several == 0u))
    {
        std::fprintf(stderr, "[selftest] registers: a kind of packet never came up\n");
        ok = false;
    }
    if (ok)
        std::printf("[selftest] registers: %llu packets of %llu writes as build gives them (%llu with a strip under "
                    "way), %llu left to build\n",
                    static_cast<unsigned long long>(taken), static_cast<unsigned long long>(writes),
                    static_cast<unsigned long long>(underWay), static_cast<unsigned long long>(refused));
    return ok;
}

void observe(const uint8_t *data, uint32_t size)
{
    Carried &carried = t_carried;
    thread_local std::vector<rg::gif::GifEvent> events;
    rg::gif::eachPacket(data, size, [&](uint32_t at, uint32_t piece) {
        events.clear();
        rg::gif::decodeGifPacket(data + at, piece, carried.state, events);
        for (const rg::gif::GifEvent &e : events)
        {
            if (e.kind == rg::gif::GifEvent::Kind::Register)
            {
                if (e.reg == 0x1Au)
                    carried.attributesFromPrim = (e.value & 1u) != 0u;
                else if (e.reg == 0x1Bu)
                    carried.prmode = static_cast<uint16_t>(e.value & 0x7F8u);
                else if (e.reg != 0x00u)
                    continue;
            }
            // A PRIM write, or a vertex the GS queued itself: whatever strip
            // the converter had under way is not the GS's any more.
            carried.queue.clear();
            carried.queuePrim = 0xFFFFu;
        }
    });
}

bool build(const Span *packets, size_t count, std::vector<Piece> &out, std::string &why, bool *vertices)
{
    // The last call's meshes' vertex storage, for this call's meshes, and
    // its register packets' for this call's: a packet's pieces would
    // otherwise allocate and free them each time.
    thread_local std::vector<std::vector<GSNativeMesh::Vertex>> spare;
    thread_local std::vector<std::vector<uint8_t>> sparePackets;
    for (Piece &old : out)
    {
        if (old.mesh.vertices.capacity() != 0u && spare.size() < 64u)
        {
            old.mesh.vertices.clear();
            spare.push_back(std::move(old.mesh.vertices));
        }
        if (old.packet.capacity() != 0u && sparePackets.size() < 64u)
        {
            old.packet.clear();
            sparePackets.push_back(std::move(old.packet));
        }
    }
    out.clear();
    Carried &carried = t_carried;
    rg::gif::GifState &state = carried.state;
    std::vector<rg::gif::GifEvent> &queue = carried.queue;
    uint16_t &queuePrim = carried.queuePrim;
    thread_local std::vector<rg::gif::GifEvent> events;
    thread_local std::vector<std::pair<uint8_t, uint64_t>> writes;
    writes.clear();
    Piece mesh;
    uint16_t meshPrim = 0xFFFFu;

    const auto closeMesh = [&] {
        // Nothing open (every register write closes the mesh): it is as a
        // close leaves it, unless it is to take a spare.
        if (meshPrim == 0xFFFFu && (mesh.mesh.vertices.capacity() != 0u || spare.empty()))
            return;
        if (!mesh.mesh.vertices.empty())
        {
            if (meshPrim != 0xFFFFu && (meshPrim & 0x20u))
            {
                // Fogged: clip = (x w, y w, 0, w) with w = 1 + F/255, and
                // F = -255 + 255 w gives each vertex its own F back (the
                // shader's varyings are noperspective; Z is the vertex's own).
                GSNativeMesh::Header &h = mesh.mesh.header;
                h.matrix[2][2] = 0.0f;
                h.matrix[2][3] = 1.0f;
                h.matrix[3][3] = 0.0f;
                h.fog[0] = -255.0f;
                h.fog[1] = 255.0f;
                h.fog[2] = 0.0f;
                h.fog[3] = 255.0f;
                // Texel UVs too: an FST draw reads gs_native.vert's
                // coordinate, (u, v) / w, as texels, without dividing by Q.
                const bool texels = (meshPrim & 0x110u) == 0x110u;
                for (GSNativeMesh::Vertex &v : mesh.mesh.vertices)
                {
                    v.x *= v.z;
                    v.y *= v.z;
                    if (texels)
                    {
                        v.u *= v.z;
                        v.v *= v.z;
                    }
                }
            }
            mesh.mesh.header.vertexCount = static_cast<uint32_t>(mesh.mesh.vertices.size());
            out.push_back(std::move(mesh));
        }
        // An empty mesh keeps its storage for the next (every register write
        // closes the mesh: replacing it freed a spare each time).
        std::vector<GSNativeMesh::Vertex> kept;
        kept.swap(mesh.mesh.vertices);
        mesh = Piece{};
        if (kept.capacity() != 0u)
        {
            mesh.mesh.vertices.swap(kept);
        }
        else if (!spare.empty())
        {
            mesh.mesh.vertices = std::move(spare.back());
            spare.pop_back();
        }
        meshPrim = 0xFFFFu;
    };
    const auto flushWrites = [&] {
        if (!writes.empty())
        {
            closeMesh();
            Piece piece;
            if (!sparePackets.empty())
            {
                piece.packet = std::move(sparePackets.back());
                sparePackets.pop_back();
            }
            adPacketInto(piece.packet, writes);
            out.push_back(std::move(piece));
            writes.clear();
        }
    };
    const auto vertexOf = [&](const rg::gif::GifEvent &e, const rg::gif::GifEvent &provoking, uint16_t prim, bool &ok) {
        GSNativeMesh::Vertex v;
        v.x = static_cast<float>(e.x) / 16.0f;
        v.y = static_cast<float>(e.y) / 16.0f;
        v.z = static_cast<float>(e.z);
        v.depth = v.z; // the Z as the packet has it
        if (prim & 0x20u) // FGE: w carries F (closeMesh scales x and y by it)
            v.z = 1.0f + (static_cast<float>(e.f) + 0.25f) / 255.0f;
        const rg::gif::GifEvent &c = (prim & 0x08u) ? e : provoking; // IIP
        v.r = c.rgba[0];
        v.g = c.rgba[1];
        v.b = c.rgba[2];
        v.a = c.rgba[3];
        if (prim & 0x10u) // TME
        {
            if (prim & 0x100u) // FST: texel UVs, 10.4 (Piece::texelUvs)
            {
                v.u = static_cast<float>(e.u) / 16.0f;
                v.v = static_cast<float>(e.v) / 16.0f;
            }
            else
            {
                const float q = e.q != 0.0f ? e.q : 1.0f;
                v.u = e.s / q;
                v.v = e.t / q;
            }
        }
        return v;
    };
    const auto openMesh = [&](uint16_t prim) {
        if (meshPrim == prim)
            return;
        closeMesh();
        // The draw state the mesh takes is the GS's PRIM: its attributes,
        // as a triangle, written just before it.
        writes.emplace_back(0x00u, static_cast<uint64_t>((prim & ~7u) | 3u));
        flushWrites();
        mesh.mesh.header = screenHeader();
        mesh.texelUvs = (prim & 0x110u) == 0x110u;
        mesh.sprites = (prim & 7u) == 6u;
        meshPrim = prim;
    };
    const auto triangle = [&](const rg::gif::GifEvent &a, const rg::gif::GifEvent &b, const rg::gif::GifEvent &c,
                              uint16_t prim, bool &ok) {
        openMesh(prim);
        mesh.mesh.vertices.push_back(vertexOf(a, c, prim, ok));
        mesh.mesh.vertices.push_back(vertexOf(b, c, prim, ok));
        mesh.mesh.vertices.push_back(vertexOf(c, c, prim, ok));
    };
    const auto sprite = [&](const rg::gif::GifEvent &a, const rg::gif::GifEvent &b, uint16_t prim, bool &ok) {
        openMesh(prim);
        // Corners from the two vertices; Z and colour are the second's.
        rg::gif::GifEvent corner[4] = {a, b, a, b};
        corner[0].z = corner[2].z = b.z;
        corner[1].x = b.x; corner[1].y = a.y; corner[1].u = b.u; corner[1].v = a.v; corner[1].s = b.s; corner[1].t = a.t;
        corner[2].x = a.x; corner[2].y = b.y; corner[2].u = a.u; corner[2].v = b.v; corner[2].s = a.s; corner[2].t = b.t;
        corner[1].q = corner[2].q = b.q;
        corner[0].q = a.q;
        const GSNativeMesh::Vertex v0 = vertexOf(corner[0], b, prim & ~0x08u, ok);
        const GSNativeMesh::Vertex v1 = vertexOf(corner[1], b, prim & ~0x08u, ok);
        const GSNativeMesh::Vertex v2 = vertexOf(corner[2], b, prim & ~0x08u, ok);
        const GSNativeMesh::Vertex v3 = vertexOf(corner[3], b, prim & ~0x08u, ok);
        mesh.mesh.vertices.insert(mesh.mesh.vertices.end(), {v0, v1, v3, v0, v3, v2});
    };

    bool ok = true;
    bool anyVertex = false;
    // One DIRECT's bytes hold as many GIF packets as the game put there, each
    // up to its EOP, and the GS reads on past an EOP (eachPacket): every one
    // of them, not only the first.
    thread_local std::vector<std::pair<uint32_t, uint32_t>> pieces;
    for (size_t index = 0; index < count; ++index)
    {
        const Span &packet = packets[index];
        pieces.clear();
        rg::gif::eachPacket(packet.data, packet.size, [&](uint32_t at, uint32_t size) { pieces.emplace_back(at, size); });
        for (const auto &[at, size] : pieces)
        {
            events.clear();
            const rg::gif::GifDecodeStats stats = rg::gif::decodeGifPacket(packet.data + at, size, state, events);
            // A tag cut at the packet's end (an IMAGE tag whose data follows
            // through the image callback, a PACKED tag a DIRECT cuts short) is
            // what GS::processGIFPacket takes as far as it goes and then drops:
            // the events decoded up to the cut are what the GS would draw.
            if (stats.imageQwords != 0u)
            {
                // An upload: on as it is, in its place.
                flushWrites();
                closeMesh();
                queue.clear();
                Piece piece;
                piece.view = packet.data + at;
                piece.viewSize = size;
                out.push_back(std::move(piece));
                continue;
            }
            for (const rg::gif::GifEvent &e : events)
            {
                if (e.kind == rg::gif::GifEvent::Kind::Register)
                {
                    if (e.reg == 0x1Au)
                        carried.attributesFromPrim = (e.value & 1u) != 0u;
                    if (e.reg == 0x1Bu)
                        carried.prmode = static_cast<uint16_t>(e.value & 0x7F8u);
                    if (e.reg == 0x00u)
                    {
                        queue.clear();
                        queuePrim = 0xFFFFu;
                    }
                    closeMesh();
                    writes.emplace_back(e.reg, e.value);
                    continue;
                }
                anyVertex = true;
                // With PRMODECONT's AC clear the attributes are PRMODE's.
                const uint16_t prim = carried.attributesFromPrim
                                          ? e.prim
                                          : static_cast<uint16_t>((e.prim & 7u) | carried.prmode);
                const uint32_t type = prim & 7u;
                if (type == 7u)
                {
                    why = "a reserved primitive type";
                    return false;
                }
                if (prim != queuePrim)
                {
                    queue.clear();
                    queuePrim = prim;
                }
                switch (type)
                {
                case 0u: // point: a pixel's square
                    if (e.drawing)
                    {
                        rg::gif::GifEvent a = e, b = e;
                        a.x = static_cast<uint16_t>(e.x & ~15u);
                        a.y = static_cast<uint16_t>(e.y & ~15u);
                        b.x = static_cast<uint16_t>(a.x + 16u);
                        b.y = static_cast<uint16_t>(a.y + 16u);
                        sprite(a, b, static_cast<uint16_t>(prim & ~0x08u), ok);
                    }
                    break;
                case 1u: // line
                case 2u: // line strip
                    queue.push_back(e);
                    if (queue.size() > 2u)
                        queue.erase(queue.begin());
                    if (queue.size() == 2u && e.drawing)
                    {
                        // Half a pixel either side of the centre line, as the
                        // backend widens the GS's lines.
                        const rg::gif::GifEvent &p0 = queue[0], &p1 = queue[1];
                        const float dx = (static_cast<float>(p1.x) - p0.x) / 16.0f;
                        const float dy = (static_cast<float>(p1.y) - p0.y) / 16.0f;
                        const float length = std::sqrt(dx * dx + dy * dy);
                        const float nx = length > 1e-6f ? -dy / length * 0.5f : 0.5f;
                        const float ny = length > 1e-6f ? dx / length * 0.5f : 0.0f;
                        openMesh(prim);
                        GSNativeMesh::Vertex v[4] = {vertexOf(p0, p1, prim, ok), vertexOf(p0, p1, prim, ok),
                                                     vertexOf(p1, p1, prim, ok), vertexOf(p1, p1, prim, ok)};
                        v[0].x += nx; v[0].y += ny;
                        v[1].x -= nx; v[1].y -= ny;
                        v[2].x -= nx; v[2].y -= ny;
                        v[3].x += nx; v[3].y += ny;
                        mesh.mesh.vertices.insert(mesh.mesh.vertices.end(), {v[0], v[1], v[2], v[0], v[2], v[3]});
                        if (type == 1u)
                            queue.clear();
                    }
                    else if (type == 1u && queue.size() == 2u)
                    {
                        queue.clear();
                    }
                    break;
                case 6u: // sprite
                    queue.push_back(e);
                    if (queue.size() == 2u)
                    {
                        if (e.drawing)
                            sprite(queue[0], queue[1], prim, ok);
                        queue.clear();
                    }
                    break;
                case 3u: // triangle
                    queue.push_back(e);
                    if (queue.size() == 3u)
                    {
                        if (e.drawing)
                            triangle(queue[0], queue[1], queue[2], prim, ok);
                        queue.clear();
                    }
                    break;
                case 4u: // strip
                    queue.push_back(e);
                    if (queue.size() > 3u)
                        queue.erase(queue.begin());
                    if (queue.size() == 3u && e.drawing)
                        triangle(queue[0], queue[1], queue[2], prim, ok);
                    break;
                case 5u: // fan
                    if (queue.size() == 3u)
                    {
                        queue[1] = queue[2];
                        queue.pop_back();
                    }
                    queue.push_back(e);
                    if (queue.size() == 3u && e.drawing)
                        triangle(queue[0], queue[1], queue[2], prim, ok);
                    break;
                default:
                    break;
                }

            }
        }
    }
    // The vertex registers the meshes took in (RGBAQ, ST, UV, FOG) and PRIM
    // as the packets left them: the GS keeps them for what comes next, and a
    // packet after the block may draw with them (an ST and XYZ with the Q of
    // an earlier RGBAQ).
    if (anyVertex)
    {
        uint32_t q;
        std::memcpy(&q, &state.q, sizeof(q));
        uint32_t sBits, tBits;
        std::memcpy(&sBits, &state.s, sizeof(sBits));
        std::memcpy(&tBits, &state.t, sizeof(tBits));
        closeMesh();
        const auto put = [&](uint8_t reg, uint64_t value) { writes.emplace_back(reg, value); };
        put(0x00u, static_cast<uint64_t>(state.prim));
        put(0x01u, static_cast<uint64_t>(state.rgba[0]) | (static_cast<uint64_t>(state.rgba[1]) << 8) |
                                       (static_cast<uint64_t>(state.rgba[2]) << 16) |
                                       (static_cast<uint64_t>(state.rgba[3]) << 24) | (static_cast<uint64_t>(q) << 32));
        put(0x02u, static_cast<uint64_t>(sBits) | (static_cast<uint64_t>(tBits) << 32));
        put(0x03u, static_cast<uint64_t>(state.u & 0x3FFFu) | (static_cast<uint64_t>(state.v & 0x3FFFu) << 16));
        put(0x0Au, static_cast<uint64_t>(state.f) << 56);
    }
    flushWrites();
    closeMesh();
    // The open (empty) mesh's storage, for the next call.
    if (mesh.mesh.vertices.capacity() != 0u && spare.size() < 64u)
    {
        spare.push_back(std::move(mesh.mesh.vertices));
    }
    if (vertices)
        *vertices = anyVertex;
    return true;
}

} // namespace rg::native2d
