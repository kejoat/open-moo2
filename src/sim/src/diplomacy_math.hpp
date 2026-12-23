// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Integer helpers of the diplomacy code: the original's 8, 16 and 32 bit wraps and C division.
#include <cstdint>

namespace openmoo2::sim::dipmath {

// Signed and unsigned cuts as the original's registers make them.
constexpr std::int64_t s8(std::int64_t v) {
    v &= 0xFF;
    return (v & 0x80) != 0 ? v - 0x100 : v;
}
constexpr std::int64_t s16(std::int64_t v) {
    v &= 0xFFFF;
    return (v & 0x8000) != 0 ? v - 0x10000 : v;
}
constexpr std::int64_t s32(std::int64_t v) {
    v &= 0xFFFFFFFFLL;
    return (v & 0x80000000LL) != 0 ? v - 0x100000000LL : v;
}
constexpr std::int64_t u32(std::int64_t v) {
    return v & 0xFFFFFFFFLL;
}
// C division (truncates toward zero). A zero divisor faults in the original and never occurs in a parity run; here it
// gives 0 so a damaged save cannot stop the program.
constexpr std::int64_t cdiv(std::int64_t a, std::int64_t b) {
    return b == 0 ? 0 : a / b;
}
constexpr std::int64_t iabs(std::int64_t v) {
    return v < 0 ? -v : v;
}
// The original's integer square root (binary search; unsigned input, result capped at 0xFFFF).
constexpr std::int64_t int_sqrt(std::int64_t value) {
    const std::int64_t x = u32(value);
    if (x >= 0xFFFE0001LL) {
        return 0xFFFF;
    }
    std::int64_t lo = x <= 0xFFFF ? 0 : 0x100;
    std::int64_t hi = x <= 0xFFFF ? 0x100 : 0xFFFF;
    while (lo + 1 < hi) {
        const std::int64_t mid = (lo + hi) / 2;
        if (mid * mid <= x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

}  // namespace openmoo2::sim::dipmath
