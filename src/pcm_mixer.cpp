#include "pcm_mixer.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <random>
#include <utility>

#include "runtime/ps2_native_iop.h"

namespace rg::pcm_mixer
{
namespace
{

using ps2x::iop::NativeLoopState;

// The loop is pcm_mixer+0x4F4 to +0x5B0 (188 bytes, no relocation inside;
// kHash is their FNV-1a). In C terms, with halfword samples:
//
//   do {
//       a0 = 256; do { *a3 = sat16(*a3 + (int32_t(*t0 * a1) >> 15)); t0++; a3++; } while (--a0 > 0);
//       a0 = 256; do { *a3 = sat16(*a3 + (int32_t(*t0 * a2) >> 15)); t0++; a3++; } while (--a0 > 0);
//       t1 -= 2;
//   } while (t1 > 0);
//
// The product is mult's low word (mflo); v1 holds the halfword read from a3,
// v0 the sum, at whether it was below -0x8000 (slti), HI and LO the last
// product. The code reaches +0x4F4 only from the bgtz at +0x5A8, and goes on
// at +0x5B0.
constexpr uint32_t kOffset = 0x4F4u;
constexpr uint32_t kBytes = 0xBCu;
constexpr uint64_t kHash = 0xBCE32D63313B488Full;
constexpr uint32_t kSide = 256u; // samples a side
// Instructions: 19 a sample, one more when it clamps; one a side (a0 = 256);
// three a pass of both sides (t1 -= 2, the bgtz and its delay slot).
constexpr uint64_t kSampleCycles = 19u;
constexpr uint64_t kSideCycles = 1u;
constexpr uint64_t kPassCycles = 3u;

constexpr unsigned kAt = 1u, kV0 = 2u, kV1 = 3u, kA0 = 4u, kA1 = 5u, kA2 = 6u, kA3 = 7u, kT0 = 8u, kT1 = 9u;
constexpr uint32_t kRamBytes = 2u << 20;

bool mix(NativeLoopState &s, uint8_t *ram, uint64_t budget)
{
    uint32_t *r = s.gpr;
    const int32_t count = static_cast<int32_t>(r[kT1]);
    if (count <= 0)
    {
        return false;
    }
    const uint64_t passes = (static_cast<uint64_t>(count) + 1u) / 2u;
    const uint64_t worst = passes * (2u * (kSideCycles + kSide * (kSampleCycles + 1u)) + kPassCycles);
    const uint64_t bytes = passes * 2u * kSide * 2u;
    if (worst > budget || bytes > kRamBytes)
    {
        return false;
    }
    const uint8_t *source = ps2x::iop::nativeRam(ram, r[kT0], static_cast<uint32_t>(bytes), 2u);
    uint8_t *target = ps2x::iop::nativeRam(ram, r[kA3], static_cast<uint32_t>(bytes), 2u);
    const uint8_t *code = ps2x::iop::nativeRam(ram, s.pc, kBytes, 4u);
    // The interpreter fetches the loop's code as it goes: a buffer over it
    // would change the code mid-loop.
    if (!source || !target || !code || (target < code + kBytes && code < target + bytes))
    {
        return false;
    }

    // Sample by sample, in the code's order: the source and the buffer may
    // overlap.
    uint32_t v0 = r[kV0], v1 = r[kV1], at = r[kAt], hi = s.hi, lo = s.lo;
    uint64_t cycles = 0;
    for (uint64_t pass = 0; pass < passes; ++pass)
    {
        for (unsigned side = 0; side < 2u; ++side)
        {
            const int64_t volume = static_cast<int32_t>(side == 0u ? r[kA1] : r[kA2]);
            cycles += kSideCycles + kSide * kSampleCycles;
            for (uint32_t index = 0; index < kSide; ++index)
            {
                int16_t sample = 0, mixed = 0;
                std::memcpy(&sample, source, 2u);
                std::memcpy(&mixed, target, 2u);
                const int64_t product = sample * volume;
                lo = static_cast<uint32_t>(product);
                hi = static_cast<uint32_t>(static_cast<uint64_t>(product) >> 32);
                v1 = static_cast<uint32_t>(static_cast<int32_t>(mixed));
                uint32_t sum = v1 + static_cast<uint32_t>(static_cast<int32_t>(lo) >> 15);
                if (static_cast<int32_t>(sum) >= 0x8000)
                {
                    sum = 0x7FFFu;
                    ++cycles;
                }
                at = static_cast<int32_t>(sum) < -0x8000 ? 1u : 0u;
                if (at != 0u)
                {
                    sum = 0xFFFF8000u;
                    ++cycles;
                }
                v0 = sum;
                const uint16_t out = static_cast<uint16_t>(sum);
                std::memcpy(target, &out, 2u);
                source += 2;
                target += 2;
            }
        }
        cycles += kPassCycles;
    }

    r[kAt] = at;
    r[kV0] = v0;
    r[kV1] = v1;
    r[kA0] = 0u;
    r[kT0] += static_cast<uint32_t>(bytes);
    r[kA3] += static_cast<uint32_t>(bytes);
    r[kT1] = static_cast<uint32_t>(count) - static_cast<uint32_t>(2u * passes);
    s.hi = hi;
    s.lo = lo;
    s.pc += kBytes;
    s.cycles = cycles;
    return true;
}

// A random start for PS2X_IOP_NATIVE_CHECK: the game's count (four passes,
// 2,048 samples) or another, the buffers apart, in place or overlapping,
// through each segment and mirror, now and then misaligned; samples and
// volumes at the clamps' edges and anywhere.
void trial(NativeLoopState &s, uint8_t *ram, uint64_t seed)
{
    std::mt19937_64 random(seed);
    const auto pick = [&](std::initializer_list<uint32_t> values) {
        return *(values.begin() + random() % values.size());
    };
    const uint32_t count = random() % 4u == 0u ? 8u : 1u + static_cast<uint32_t>(random() % 9u);
    const uint32_t bytes = (count + 1u) / 2u * 2u * kSide * 2u;
    const uint32_t source = 0x100000u + static_cast<uint32_t>(random() % 0x60000u) * 2u;
    uint32_t target = source;
    switch (random() % 4u)
    {
    case 0:
        target = source + bytes + static_cast<uint32_t>(random() % 64u) * 2u;
        break;
    case 1:
        break;
    case 2:
        target = source + static_cast<uint32_t>(random() % 16u) * 2u;
        break;
    default:
        target = source - static_cast<uint32_t>(random() % 16u) * 2u;
        break;
    }
    const auto sample = [&]() {
        return random() % 2u ? static_cast<uint16_t>(pick({0x7FFFu, 0x8000u, 0x0000u, 0x0001u, 0xFFFFu, 0x4000u, 0xC000u}))
                             : static_cast<uint16_t>(random());
    };
    for (uint32_t offset = 0; offset < bytes; offset += 2u)
    {
        const uint16_t in = sample(), out = sample();
        std::memcpy(ram + source + offset, &in, 2u);
        std::memcpy(ram + target + offset, &out, 2u);
    }
    const auto volume = [&]() {
        switch (random() % 3u)
        {
        case 0:
            return pick({0u, 1u, 0x4000u, 0x7FFFu, 0x8000u, 0xFFFFu, 0x10000u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu,
                         0xFFFF8000u});
        case 1:
            return static_cast<uint32_t>(random() % 0x8001u);
        default:
            return static_cast<uint32_t>(random());
        }
    };
    const auto place = [&](uint32_t address) {
        return address | pick({0u, 0u, 0x80000000u, 0xA0000000u, 0x00200000u, 0x00600000u}) |
               (random() % 32u == 0u ? 1u : 0u);
    };
    s.gpr[kT0] = place(source);
    s.gpr[kA3] = place(target);
    s.gpr[kA1] = volume();
    s.gpr[kA2] = volume();
    s.gpr[kT1] = count;
}

} // namespace

void install(PS2Runtime &runtime)
{
    ps2x::iop::NativeLoop loop;
    loop.module = "pcm_mixer";
    loop.offset = kOffset;
    loop.size = kBytes;
    loop.fnv1a = kHash;
    loop.label = "PCMPLAY's mixing loop";
    loop.run = mix;
    loop.trial = trial;
    ps2_native_iop::addNativeLoop(runtime, std::move(loop));
}

} // namespace rg::pcm_mixer
