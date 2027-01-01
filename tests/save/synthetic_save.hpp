// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Synthetic saves for the tests and the fuzz seeds: deterministic pseudo-random bytes (so no byte is "accidentally
// zero"), valid table counts, no game data.
#pragma once
#include <cstdint>

#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"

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

namespace openmoo2::test {

// A synthetic save whose galaxy is drawable (#61): 36 stars spread over a 759 x 600 galaxy with valid sizes (0..2) and
// spectral classes (star i: class i % 7, so stars 6, 13, ... are black holes), one nebula of kind 6 at (99, 132), the
// galaxy block of a 36-star game (whole-galaxy scale 15, zoom cap 1).
inline save::Bytes synthetic_galaxy_save_bytes(std::uint32_t seed = 7) {
    save::Bytes b = synthetic_save_bytes(seed);
    const auto put16 = [&](std::size_t off, std::uint16_t v) {
        b[off] = static_cast<std::uint8_t>(v & 0xFF);
        b[off + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    for (std::size_t i = 0; i < 36; ++i) {
        const std::size_t at = save::kStarOffset + i * save::kStarSize;
        b[at] = static_cast<std::uint8_t>('A' + (i % 26));
        b[at + 1] = 0;
        put16(at + 15, static_cast<std::uint16_t>(40 + (i % 6) * 120));
        put16(at + 17, static_cast<std::uint16_t>(30 + (i / 6) * 95));
        b[at + 0x13] = static_cast<std::uint8_t>(i % 3);
        b[at + 0x16] = static_cast<std::uint8_t>(i % 7);
    }
    put16(0x31BE2, 0);    // current player
    put16(0x31BE4, 15);   // whole-galaxy scale
    put16(0x31BE6, 1);    // zoom cap
    put16(0x31BE9, 759);  // galaxy width
    put16(0x31BEB, 600);  // galaxy height
    for (std::size_t i = 0; i < 20; ++i) {
        b[0x31BEF + i] = 0;
    }
    put16(0x31BEF, 99);
    put16(0x31BF1, 132);
    b[0x31BF3] = 6;
    b[0x31C03] = 1;      // nebula count
    put16(0x32892, 10);  // the saved view (ignored when loading)
    put16(0x32894, 264);
    put16(0x32896, 199);
    return b;
}

}  // namespace openmoo2::test

namespace openmoo2::test {

// The same galaxy as a game that can be loaded: no record names one that does not exist (#689, #991). Empty orbits,
// free colonies, ships and leaders, every planet at star 0 without a colony; no wormhole, and no empire names anything
// but a form of government there is.
inline save::Bytes loadable_galaxy_save_bytes(std::uint32_t seed = 7) {
    save::Bytes b = synthetic_galaxy_save_bytes(seed);
    const auto none = [&](std::size_t off) { b[off] = b[off + 1] = 0xFF; };
    for (std::size_t s = 0; s < save::kStarSlots; ++s) {
        for (std::size_t k = 0; k < 5; ++k) {
            none(save::kStarOffset + s * save::kStarSize + 0x4A + 2 * k);
        }
        b[save::kStarOffset + s * save::kStarSize + 0x29] = 0xFF;  // wormhole
        for (std::size_t e = 0; e < 8; ++e) {
            b[save::kStarOffset + s * save::kStarSize + 0x42 + e] = 0xFF;  // governor
            none(save::kStarOffset + s * save::kStarSize + 0x54 + 2 * e);  // where new ships gather
        }
    }
    for (std::size_t p = 0; p < save::kPlanetSlots; ++p) {
        none(save::kPlanetOffset + p * save::kPlanetSize);
        b[save::kPlanetOffset + p * save::kPlanetSize + 2] = 0;
    }
    for (std::size_t c = 0; c < save::kColonySlots; ++c) {
        b[save::kColonyOffset + c * save::kColonySize] = save::kColonyFreeOwner;
    }
    for (std::size_t k = 0; k < save::kShipSlots; ++k) {
        b[save::kShipOffset + k * save::kShipSize + 0x64] = save::kShipFreeMode;
    }
    for (std::size_t l = 0; l < 67; ++l) {
        b[save::kStarGapOffset + l * 0x3B + 0x39] = 0xFF;  // the leader is in nobody's service
    }
    for (std::size_t e = 0; e < save::kPlayerSlots; ++e) {
        const std::size_t at = save::kPlayerOffset + e * save::kPlayerSize;
        none(at + 0x29);                  // home planet
        b[at + 0x40] = b[at + 0x41] = 0;  // colonists on their way
        b[at + 0x59E] = b[at + 0x5A1] = 0xFF;
        b[at + 0x89F] = 2;  // the government
    }
    // No invader ships (#2045): the three tables of nine counters.
    for (const std::size_t table :
         {save::kInvaderDefenseOffset, save::kInvaderBuiltOffset, save::kInvaderDeployedOffset}) {
        for (std::size_t at = table; at < table + 2 * 9; ++at) {
            b[at] = 0;
        }
    }
    return b;
}

}  // namespace openmoo2::test
