// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Small formulas the rules calculate with and the encyclopedia's pages about the rules show (#2813, #2817): one place,
// so that a page cannot say something else than the game does. Pure integer, no state.
#include <cstdint>

#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/economy_rules.hpp"

namespace openmoo2::sim {

// The places for inhabitants in the record of a colony: more never live there, whatever the planet could hold (#1183).
inline constexpr int kMostPeople = 42;

// What a colonist makes in this gravity (0 low, 1 normal, 2 heavy; another one gives `other`), in quarters: 4 = all.
[[nodiscard]] constexpr int gravity_quarters(int gravity, bool light_race, bool heavy_race, int other = 4) noexcept {
    switch (gravity) {
        case 0:
            return light_race ? 4 : 3;
        case 1:
            return light_race ? 3 : 4;
        case 2:
            return heavy_race ? 4 : 2;
        default:
            return other;
    }
}

// BC to buy what is missing of an item (economy.buy_rate): above half the cost, down to a tenth, below a tenth.
[[nodiscard]] int price_to_buy(const EconomyRules& rules, int cost, int done) noexcept;

// The original's integer square root (binary search; unsigned input, result capped at 0xFFFF).
[[nodiscard]] int int_sqrt(std::int64_t value) noexcept;
// Growth of `people` of a race in a colony of `all` inhabitants that holds at most `most` of it, in thousandths of an
// inhabitant per turn, before every percentage.
[[nodiscard]] int natural_growth(int most, int all, int people) noexcept;

// The smallest roll of a beam that hits after this to-hit change of the distance, the smallest throw of 1..100 that can
// hit at all with this advantage over the defence, and of 100 throws those that hit (opt.combat.distance_counts_*).
[[nodiscard]] int beam_threshold(DistanceWeight weight, int to_hit) noexcept;
[[nodiscard]] int beam_least_throw(DistanceWeight weight, int advantage, int to_hit) noexcept;
[[nodiscard]] int beam_chance(DistanceWeight weight, int advantage, int to_hit) noexcept;

}  // namespace openmoo2::sim
