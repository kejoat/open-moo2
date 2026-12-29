// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// How many turns a colony needs for an item (docs/re/colonies-list.md "Turns and BUY"): the one place for the build
// screen, the colony screen, the colonies list and the map. A turn adds the industry without its upkeep to what is
// stored, and the item is done in the turn that reaches its cost (the production step of the turn,
// economy_production.cpp).
#include <algorithm>
#include <cstdint>

namespace openmoo2::sim {

inline constexpr std::int16_t kNoTurns = 10000;  // "never" (no industry): the row shows no turn count

// The Remake's "never" (ViewOptions::long_turns, #2205): a modded cost can take more than 10000 turns, so the mark of
// a colony that gets nowhere lies behind every count.
inline constexpr std::int16_t kStalledTurns = INT16_MAX;

// `stored`: the production the colony has already; `net`: its industry without the upkeep. The turn that ends now is 1.
[[nodiscard]] constexpr std::int32_t turns_to_build(std::int32_t cost, std::int32_t stored, std::int32_t net) noexcept {
    if (cost <= stored) {
        return 1;
    }
    return net < 1 ? std::int32_t{kNoTurns} : std::max<std::int32_t>(1, (cost - stored + net - 1) / net);
}

}  // namespace openmoo2::sim
