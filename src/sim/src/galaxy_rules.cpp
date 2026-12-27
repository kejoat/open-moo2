// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads and checks the galaxy generator's numbers from the rule file.
#include "openmoo2/sim/galaxy_rules.hpp"

#include <functional>

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<GalaxyRules, std::string> GalaxyRules::from_rule_file(const RuleFile& f) {
    GalaxyRules r;
    constexpr std::int32_t kMax = 100000;
    // Star counts and map extents.
    OPENMOO2_TRY(matrix(f, "galaxy.size", r.size, 1, kOriginalWidth));
    for (std::size_t i = 0; i < r.size.size(); ++i) {
        const auto& s = r.size[i];
        constexpr std::string_view kName = "galaxy.size";
        constexpr std::int32_t kMostStars = 72;
        if (s[0] > kMostStars) {
            return rule_outside(f, kName, i, 0, s[0], 1, kMostStars);
        }
        if (s[4] > kOriginalHeight) {
            return rule_outside(f, kName, i, 4, s[4], 1, kOriginalHeight);
        }
        if (s[5] < kLeastMapScale || s[5] > kOriginalMapScale) {
            return rule_outside(f, kName, i, 5, s[5], kLeastMapScale, kOriginalMapScale);
        }
        for (const std::size_t axis : {std::size_t{0}, std::size_t{1}}) {  // columns and width, rows and height
            if (s[3 + axis] < s[1 + axis]) {
                return Unexpected{rule_at(f, kName, i, 1 + axis) + ": a grid of " + std::to_string(s[1 + axis]) +
                                  " does not fit into " + rule_number(f, kName, i, 3 + axis) + " (" +
                                  std::to_string(s[3 + axis]) + ")"};
            }
        }
    }
    // Nebula counts, placement and weight tables.
    OPENMOO2_TRY(matrix(f, "galaxy.nebula_count", r.nebula_count, -4, 4));
    for (std::size_t i = 0; i < r.nebula_count.size(); ++i) {
        const auto& n = r.nebula_count[i];
        constexpr std::int32_t kSlots = 4;  // of the original
        if (n[0] < 1) {
            return rule_outside(f, "galaxy.nebula_count", i, 0, n[0], 1, kSlots);
        }
        if (n[0] + n[1] < 0 || n[0] + n[1] > kSlots) {
            return Unexpected{rule_at(f, "galaxy.nebula_count", i, 1) + ": together with " +
                              rule_number(f, "galaxy.nebula_count", i, 0) + " it is " + std::to_string(n[0] + n[1]) +
                              ", the number of nebulae must be 0..4"};
        }
    }
    OPENMOO2_TRY(matrix(f, "galaxy.placement", r.placement, 0, 1000));
    for (std::size_t i = 0; i < r.placement.size(); ++i) {
        constexpr std::int32_t kLastFont = 5;
        if (r.placement[i][2] > kLastFont) {
            return rule_outside(f, "galaxy.placement", i, 2, r.placement[i][2], 0, kLastFont);
        }
    }
    OPENMOO2_TRY(matrix(f, "galaxy.star_class_weights", r.star_class_weights, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.star_class_weights", r.star_class_weights));
    OPENMOO2_TRY(matrix(f, "galaxy.orbit_weights", r.orbit_weights, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.orbit_weights", r.orbit_weights));
    OPENMOO2_TRY(matrix(f, "galaxy.body_count", r.body_count, 0, 5));
    OPENMOO2_TRY(matrix(f, "galaxy.body_kind", r.body_kind, 1, 4));
    OPENMOO2_TRY(matrix(f, "galaxy.minerals", r.minerals, 0, 4));
    OPENMOO2_TRY(matrix(f, "galaxy.gravity", r.gravity, 0, 2));
    OPENMOO2_TRY(matrix(f, "galaxy.zone", r.zone, 0, 3));
    // The size limits must rise and end at 10.
    OPENMOO2_TRY(row(f, "galaxy.size_limits", r.size_limits, 1, 10));
    for (std::size_t k = 1; k < r.size_limits.size(); ++k) {
        if (r.size_limits[k] < r.size_limits[k - 1]) {
            return Unexpected{rule_at(f, "galaxy.size_limits", 0, k) + ": it must not be below " +
                              rule_number(f, "galaxy.size_limits", 0, k - 1)};
        }
    }
    if (r.size_limits.back() != 10) {
        return Unexpected{rule_at(f, "galaxy.size_limits", 0, r.size_limits.size() - 1) +
                          ": the last limit must be 10 so every roll gets a size"};
    }
    // Food, climate, special and monster numbers.
    OPENMOO2_TRY(row(f, "galaxy.farms", r.farms, 0, 255));
    OPENMOO2_TRY(row(f, "galaxy.food", r.food, 0, 255));
    OPENMOO2_TRY(matrix(f, "galaxy.climate_weights", r.climate_weights, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.climate_weights", r.climate_weights));
    OPENMOO2_TRY(matrix(f, "galaxy.climate_weights_organic", r.climate_weights_organic, 0, kMax));
    OPENMOO2_TRY(column_sums(f, "galaxy.climate_weights_organic", r.climate_weights_organic));
    OPENMOO2_TRY(matrix(f, "galaxy.climate_weights_home", r.climate_weights_home, 0, kMax));
    OPENMOO2_TRY(scalar(f, "galaxy.special_none_limit", r.special_none_limit, 0, 99));
    OPENMOO2_TRY(row(f, "galaxy.special_weights", r.special_weights, 0, kMax));
    OPENMOO2_TRY(row(f, "galaxy.monster_chance", r.monster_chance, 0, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.monster_max", r.monster_max, 0, 250));
    OPENMOO2_TRY(scalar(f, "galaxy.black_hole_square", r.black_hole_square, 1, 200));
    OPENMOO2_TRY(scalar(f, "galaxy.star_box", r.star_box, 1, 200));
    OPENMOO2_TRY(scalar(f, "galaxy.lane_block_radius", r.lane_block_radius, 1, 400));
    OPENMOO2_TRY(scalar(f, "galaxy.lane_join_parsecs", r.lane_join_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.home_min_distance_sq", r.home_min_distance_sq, 0, 2'000'000'000));
    OPENMOO2_TRY(scalar(f, "galaxy.home_near_planet_parsecs", r.home_near_planet_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.home_food_parsecs", r.home_food_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.planet_limit", r.planet_limit, 1, 360));
    // The numbers of the advanced start's fairness pass.
    auto& a = r.advanced;
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_near_parsecs", a.near_parsecs, 1, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_reach_percent", a.reach_percent, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_own_star_percent", a.own_star_percent, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_goal_percent", a.goal_percent, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_improve_tries", a.improve_tries, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_special_tries", a.special_tries, 1, 10000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_order_swaps", a.order_swaps, 0, 1000));
    OPENMOO2_TRY(row(f, "galaxy.advanced_proximity", a.proximity, 0, 1000));
    OPENMOO2_TRY(row(f, "galaxy.advanced_climate_percent", a.climate_percent, 0, 1000));
    OPENMOO2_TRY(row(f, "galaxy.advanced_size_room", a.size_room, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_pollution_proof_bonus", a.pollution_proof_bonus, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_percent_cap", a.percent_cap, 1, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_room_round", a.room_round, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_sub_room", a.sub_room, 0, 100));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_pop_tech_room", a.pop_tech_room, 0, 100));
    OPENMOO2_TRY(matrix(f, "galaxy.advanced_trait", a.trait, 0, 1000));
    OPENMOO2_TRY(row(f, "galaxy.advanced_mine_yield", a.mine_yield, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_third_add", a.third_add, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_third_div", a.third_div, 1, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_mine_add", a.mine_add, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_mine_div", a.mine_div, 1, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_food_normal", a.food_normal, 0, 10000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_food_poor", a.food_poor, 0, 10000));
    OPENMOO2_TRY(row(f, "galaxy.advanced_special_worth", a.special_worth, 0, 100000));
    OPENMOO2_TRY(row(f, "galaxy.advanced_climate_upkeep", a.climate_upkeep, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_wet_num", a.wet_num, 0, 1000));
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_wet_den", a.wet_den, 1, 1000));
    OPENMOO2_TRY(matrix(f, "galaxy.advanced_gravity_factor", a.gravity_factor, 0, 1000));
    for (std::size_t i = 0; i < a.gravity_factor.size(); ++i) {
        if (a.gravity_factor[i][1] < 1) {
            return Unexpected{rule_at(f, "galaxy.advanced_gravity_factor", i, 1) +
                              ": something is divided by this number, so it must be at least 1"};
        }
    }
    OPENMOO2_TRY(scalar(f, "galaxy.advanced_worth_div", a.worth_div, 1, 1000));
    OPENMOO2_LOG_TRACE("sim", "galaxy rules: read");
    return r;
}

}  // namespace openmoo2::sim
