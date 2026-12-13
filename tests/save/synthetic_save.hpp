// Synthetic saves for the tests and the fuzz seeds: deterministic pseudo-random bytes (so no byte is "accidentally
// zero"), valid table counts, no game data.
#pragma once
#include <cstdint>

#include "openmoo2/save/save.hpp"

namespace openmoo2::test {

inline save::Bytes synthetic_save_bytes(std::uint32_t seed = 1, std::size_t size = save::kStandardSize) {
    save::Bytes b(size);
    std::uint32_t x = seed * 2654435761U + 12345U;
    for (auto& v : b) {
        x = x * 1664525U + 1013904223U;
        v = static_cast<std::uint8_t>(x >> 24);
    }
    const auto put16 = [&](std::size_t off, std::uint16_t v) {
        b[off] = static_cast<std::uint8_t>(v & 0xFF);
        b[off + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    put16(save::kPlanetCountOffset, 90);
    put16(save::kStarCountOffset, 36);
    put16(save::kPlayerCountOffset, 5);
    put16(save::kShipCountOffset, 12);
    return b;
}

}  // namespace openmoo2::test
