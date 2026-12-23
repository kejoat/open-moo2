// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a planet would give a colony of one empire: the facts box of the star system popup (docs/re/star-system-popup.md
// "Facts of a planet"). The original's own short rules: no buildings, and not the gravity rule of real colonies.
#include <cstdint>

#include "openmoo2/sim/economy_rules.hpp"

namespace openmoo2::sim {

// The facts about a planet and an empire the estimate needs.
struct PlanetProspectInput {
    std::uint8_t climate = 0;   // planet type 0..9
    std::uint8_t gravity = 1;   // 0 low, 1 normal, 2 heavy
    std::uint8_t mineral = 0;   // mineral class 0..4
    std::uint8_t food = 0;      // whole units per farmer
    std::uint8_t special = 0;   // planet special
    std::int8_t food_pick = 0;  // the race's bonus per farmer, in halves
    std::int8_t industry_pick = 0;
    std::int8_t research_pick = 0;
    bool light_gravity = false;  // race traits
    bool heavy_gravity = false;
    bool water_dweller = false;
    bool no_climate_upkeep = false;
    bool food_anywhere = false;  // technologies
    bool industry_plus_one = false;
    bool research_plus_one = false;
};

// What a colony there would give.
struct PlanetProspects {
    std::int32_t maintenance = 0;  // percent more building upkeep
    std::int32_t worker = 0;       // percent of the workers' output, negative = a penalty
    std::int32_t food_x2 = 0;      // per farmer, in halves
    std::int32_t industry = 0;     // per worker
    std::int32_t research = 0;     // per scientist
    friend bool operator==(const PlanetProspects&, const PlanetProspects&) = default;
};

// Pure estimate from the economy rules.
[[nodiscard]] PlanetProspects planet_prospects(const EconomyRules& rules, const PlanetProspectInput& in) noexcept;

}  // namespace openmoo2::sim
