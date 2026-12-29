// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the colony and empire economy, built from data/rules/<set>/economy.rules
// (docs/design/rule-tables.md, docs/re/economy.md). Plain data, no I/O; see galaxy_rules.hpp for the pattern.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kEconomyBuildingIds = 49;  // building ids 0..48

// The economy.* rows of the rule file.
struct EconomyRules {
    std::array<std::int32_t, 5> mineral_industry{};      // by mineral class
    std::array<std::int32_t, 10> climate_food{};         // by planet type
    std::array<std::int32_t, 5> ai_production_bonus{};   // by difficulty, 1/20 units per pop
    std::array<std::int32_t, 5> ai_tax_bonus{};          // by difficulty
    std::array<std::int32_t, 5> deep_mining_bonus{};     // by mineral class
    std::array<std::int32_t, 5> pollution_tolerance{};   // by planet size
    std::array<std::int32_t, 8> government_morale{};     // by government
    std::array<std::int32_t, 4> no_capital_morale{};     // by government class
    std::array<std::int32_t, 8> barracks_morale{};       // by government
    std::array<std::int32_t, 10> maintenance_percent{};  // by effective planet type
    std::array<std::int32_t, kEconomyBuildingIds> building_upkeep{};
    std::array<std::int32_t, kEconomyBuildingIds> building_cost{};
    std::array<std::int32_t, 5> size_pop_base{};         // by planet size
    std::array<std::int32_t, 5> size_farms{};            // by planet size: farm slots of a built planet
    std::array<std::int32_t, 10> climate_pop_percent{};  // by planet type
    std::array<std::int32_t, 8> integration_rate{};      // by government
    std::array<std::int32_t, 8> ground_force_base{};     // by planet size
    std::array<std::int32_t, 3> buy_rate{};  // BC per missing point: above half the cost, down to a tenth, below
    // Of the leaders' tables, which the economy and the spies read too (leaders.level_start, .hero_value_a,
    // .hero_value_b, .hero_divisor, .no_famous_leader, .cost_scale): the experience a level begins with, the discount
    // of a famous one, and who is never famous. The values of the original where no file is read.
    std::array<std::int32_t, 6> level_start{0, 60, 150, 300, 500, 1000};
    std::int32_t hero_value_a = 600, hero_value_b = 900, hero_divisor = 10;
    std::int32_t no_famous_leader = 66;
    std::int32_t cost_scale = 10;  // leaders.cost_scale: the pay follows the hire price
    bool stop_sums = false;        // as LeaderRules::stop_sums
    // What an empire gets back for a finished building 11 that it gives up: half its cost.
    [[nodiscard]] std::int32_t base_refund() const noexcept { return building_cost[11] / 2; }
    // fix.colony.garrison_limit (set per game, not read from files): ground units within the limit by population stay
    // (#773).
    bool fix_garrison_limit = false;
    // fix.colony.lost_refit_officer (set per game, not read from files): the officer of a ship that is lost with its
    // yard goes to the pool (#1259).
    bool fix_lost_refit_officer = false;
    // fix.leaders.gone_stays_gone (set per game, not read from files): the officer of a scrapped ship who serves nobody
    // any more does not come back into service (#1386).
    bool fix_gone_stays_gone = false;
    // fix.fleets.turns_after_lost_colony (set per game, not read from files): fleets on their way to a star whose
    // slowing building is destroyed with its colony are counted again (#2263).
    bool fix_turns_after_lost_colony = false;
    // fix.leaders.only_serving (set per game, not read from files): a debt lets only leaders in service go (#1423).
    bool fix_only_serving = false;
    // fix.economy.food_from_production (set per game, not read from files): building 16 stops when the production is
    // used up (#775).
    bool fix_food_from_production = false;
    // fix.colony.spy_without_room (set per game, not read from files): a spy without room brings what trade goods
    // would, and no other item is lost (#777).
    bool fix_spy_without_room = false;
    // fix.colony.conquered_purchase (set per game, not read from files): what the last owner had bought and not used is
    // lost with a conquered colony, as its progress is (#2266).
    bool fix_conquered_purchase = false;
    // opt.colony.repeat_settlement_base (set per game, not read from files): a settlement base with a repeat marker
    // stays in the queue while its star has a place for another one; 1.31 builds one (#2282).
    bool repeat_settlement_base = false;
    // fix.economy.scrap_count (set per game, not read from files): a ship scrapped for a debt no longer counts when the
    // debt is worked out again (#784).
    bool fix_scrap_count = false;

    // Reads and validates every economy.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<EconomyRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
