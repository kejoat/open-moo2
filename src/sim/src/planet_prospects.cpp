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
    out.food_x2 = rules.each(out.food_x2);
    if (out.food_x2 > 0) {
        out.food_x2 += in.food_pick;
        if (in.water_dweller && (in.climate == 4 || in.climate == 6)) {
            out.food_x2 += (pick(rules.climate_food, 8) - pick(rules.climate_food, in.climate)) * 2;
        } else if (in.water_dweller && (in.climate == 5 || in.climate == 8)) {
            out.food_x2 += (pick(rules.climate_food, 9) - pick(rules.climate_food, in.climate)) * 2;
        }
        out.food_x2 = std::max(rules.each_of_race(out.food_x2), 1);
    }
    const int worker =
        rules.each(pick(rules.mineral_industry, in.mineral) + (in.industry_plus_one ? rules.tech_worker_industry : 0));
    out.industry = std::max(rules.each_of_race(worker + in.industry_pick), 1);
    // Never less than 1, as in a colony (Economy::pop_base): a mod's smaller basis and the race can ask for less.
    const int scientist = rules.each(rules.scientist_research + rules.research_of_special(in.special));
    out.research = std::max(
        rules.each_of_race(scientist + in.research_pick + (in.research_plus_one ? rules.tech_scientist_research : 0)),
        1);
    return out;
}

}  // namespace openmoo2::sim
