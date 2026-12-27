// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small helpers shared by the AI sources (not part of the public interface).
#include <cstdint>

#include "economy_internal.hpp"

namespace openmoo2::sim::aiu {

using econ::s16;
using econ::td;
using econ::tdiv;

// The original's integer square root (binary search; the input is taken as an unsigned 32-bit value, the result is
// capped at 0xFFFF), so a negative argument gives the cap like in the original.
[[nodiscard]] inline int isqrt(std::int64_t value) {
    const auto x = static_cast<std::uint32_t>(value);
    if (x >= 0xFFFE0001U) {
        return 0xFFFF;
    }
    std::uint32_t lo = x <= 0xFFFFU ? 0U : 0x100U;
    std::uint32_t hi = x <= 0xFFFFU ? 0x100U : 0xFFFFU;
    while (lo + 1 < hi) {
        const std::uint32_t mid = (lo + hi) / 2;
        if (static_cast<std::uint64_t>(mid) * mid <= x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return static_cast<int>(lo);
}

// The root of a value that can be below zero: the original's gives the cap there, with fix.ai.shortage_as_wealth 0
// (#1741).
[[nodiscard]] inline int isqrt_of_balance(std::int64_t value, bool fixed) {
    return fixed && value < 0 ? 0 : isqrt(value);
}

// Distance in parsecs between two map points, rounded up (the original's 900 units per parsec).
[[nodiscard]] std::int64_t parsecs_xy(int x1, int y1, int x2, int y2);

// Player record offsets the AI reads (own names; the rest is addressed by number like in the model).
inline constexpr int pAlive = 0x24, pRange = 0x324, pContact = 0x584, pTreaty = 0x627, pResearchFallback = 0x59D,
                     pFoodNet = 0xB0, pBcNet = 0xB2;

}  // namespace openmoo2::sim::aiu
