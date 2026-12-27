// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Groups an empire's list of colonists under way by planet and turn (settlers.hpp).
#include "openmoo2/sim/settlers.hpp"

#include <algorithm>

#include "pop_words.hpp"

namespace openmoo2::sim {
namespace {

// The empire's list of colonists under way (docs/re/colony-jobs.md): its length, its words and the most of them.
constexpr int kCount = 0x40, kList = 0x42, kMost = 25;

}  // namespace

std::vector<SettlerGroup> settlers_under_way(const TurnState& state, int player) {
    std::vector<SettlerGroup> out;
    if (player < 0 || player >= state.num_players) {
        return out;
    }
    const int count = std::clamp(state.players.i16(player, kCount), 0, kMost);
    for (int k = 0; k < count; ++k) {
        const std::uint32_t word = state.players.u32(player, kList + 4 * k);
        const int planet = cmd::transport_planet(word, state.planets.count());
        const auto turns = static_cast<std::uint8_t>((word >> 20) & 0xFU);
        if (planet >= state.planets.count() || turns == 0) {
            continue;  // a damaged list
        }
        const auto same =
            std::ranges::find_if(out, [&](const SettlerGroup& g) { return g.planet == planet && g.turns == turns; });
        if (same != out.end()) {
            ++same->count;
            continue;
        }
        const int colony = state.planets.i16(planet, 0);
        // Nobody can live in an outpost: who arrives there is lost, as at a colony of somebody else (#1477).
        const bool own = colony >= 0 && colony < state.num_colonies && state.colonies.i8(colony, 0) == player &&
                         state.colonies.u8(colony, 6) == 0;
        out.push_back({.planet = static_cast<std::uint16_t>(planet),
                       .star = static_cast<std::uint8_t>(state.planets.u8(planet, 2)),
                       .colony = own ? colony : -1,
                       .count = 1,
                       .turns = turns});
    }
    std::ranges::stable_sort(out, {}, &SettlerGroup::turns);
    return out;
}

}  // namespace openmoo2::sim
