// The hash of a texture's texels and palette that names the host's larger
// pictures (RegionRequest::texels and clut; Rogue Galaxy: moved out of
// sdlgpu_textures.cpp, for the native pipeline's producer to name the same
// art alike).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dq8::gfx::regionhash {

// FNV-1a. Not cryptographic, and does not need to be: a texture pack holds
// thousands of entries, not billions.
constexpr uint64_t kSeed = 1469598103934665603ull;

inline uint64_t step(uint64_t hash, uint64_t value) {
    for (int byte = 0; byte < 8; ++byte) {
        hash ^= (value >> (byte * 8)) & 0xffull;
        hash *= 1099511628211ull;
    }
    return hash;
}

// The same FNV-1a over a byte string, one machine word at a time. The
// per-pixel step it replaces cost eight multiply-xor rounds per texel,
// which at 512x448 was a third of what expansion cost.
inline uint64_t bytes(uint64_t hash, const uint8_t *data, size_t size) {
    size_t i = 0;
    for (; i + 8u <= size; i += 8u) {
        uint64_t word;
        std::memcpy(&word, data + i, sizeof(word));
        hash = (hash ^ word) * 1099511628211ull;
    }
    for (; i < size; ++i)
        hash = (hash ^ data[i]) * 1099511628211ull;
    return hash;
}

} // namespace dq8::gfx::regionhash
