// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a planet would give a colony, from plain facts (planet_prospects.hpp), for lists and hints.
#include "openmoo2/sim/planet_prospects.hpp"

#include <algorithm>

#include "economy_internal.hpp"

namespace openmoo2::sim {

// Upkeep percent, gravity penalty and the output of one farmer, worker and scientist.
PlanetProspects planet_prospects(const EconomyRules& rules, const PlanetProspectInput& in) noexcept {
    using econ::pick;
    PlanetProspects out;
    out.maintenance = in.no_climate_upkeep ? 0 : pick(rules.maintenance_percent, in.climate);
    if ((in.gravity == 0 && !in.light_gravity) || (in.gravity == 1 && in.light_gravity)) {
        out.worker = -25;
    } else if (in.gravity == 2 && !in.heavy_gravity) {
        out.worker = -50;
    }
    out.food_x2 = in.food * 2;
    if (out.food_x2 == 0 && in.food_anywhere) {
        out.food_x2 = rules.tech_barren_food;
    }
    if (out.food_x2 > 0) {
        out.food_x2 += in.food_pick;
        if (in.water_dweller && (in.climate == 4 || in.climate == 6)) {
            out.food_x2 += (pick(rules.climate_food, 8) - pick(rules.climate_food, in.climate)) * 2;
        } else if (in.water_dweller && (in.climate == 5 || in.climate == 8)) {
            out.food_x2 += (pick(rules.climate_food, 9) - pick(rules.climate_food, in.climate)) * 2;
        }
        out.food_x2 = std::max(out.food_x2, 1);
    }
    out.industry = std::max(pick(rules.mineral_industry, in.mineral) +
                                (in.industry_plus_one ? rules.tech_worker_industry : 0) + in.industry_pick,
                            1);
    out.research = rules.scientist_research + in.research_pick +
                   (in.research_plus_one ? rules.tech_scientist_research : 0) + rules.research_of_special(in.special);
    return out;
}

}  // namespace openmoo2::sim
