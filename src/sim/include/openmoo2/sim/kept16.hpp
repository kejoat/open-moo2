// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Sums and products of rule numbers that are kept in 16 bits (#1984). With the shipped numbers they fit; a mod's can be
// larger. `stop` (the game has numbers of its own) holds them at the ends instead of turning them into their opposite.
#include <algorithm>
#include <cstdint>

namespace openmoo2::sim {

// For a value that the original cuts later or not at all: without `stop` it stays as it is.
[[nodiscard]] constexpr std::int64_t within16(bool stop, std::int64_t v) noexcept {
    return stop ? std::clamp<std::int64_t>(v, -32768, 32767) : v;
}
// For a value that the original cuts to its low 16 bits (with a sign) here.
[[nodiscard]] constexpr std::int16_t kept16(bool stop, std::int64_t v) noexcept {
    return static_cast<std::int16_t>(within16(stop, v));
}

}  // namespace openmoo2::sim
