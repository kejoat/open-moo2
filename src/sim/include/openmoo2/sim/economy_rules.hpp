// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of the colony and empire economy, built from data/rules/<set>/economy.rules
// (docs/design/rule-tables.md, docs/re/economy.md). Plain data, no I/O; see galaxy_rules.hpp for the pattern.
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kEconomyBuildingIds = 49;  // building ids 0..48
inline constexpr std::size_t kPlanetSpecials = 12;      // planet specials 0..11

// One number for every building id.
using BuildingRow = std::array<std::int32_t, kEconomyBuildingIds>;
// One number for every government 0..7.
using GovernmentRow = std::array<std::int32_t, 8>;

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
    // What a building gives its colony (#2943). Nothing of it is asked but through Economy, which knows the colony.
    BuildingRow building_farmer_food{};          // one farmer, in halves of a food, where anything grows
    BuildingRow building_worker_industry{};      // one worker
    BuildingRow building_scientist_research{};   // one scientist
    BuildingRow building_food{};                 // without a farmer
    BuildingRow building_industry{};             // without a worker
    BuildingRow building_industry_per_person{};  // for each inhabitant
    BuildingRow building_research{};             // without a scientist
    BuildingRow building_money_percent{};        // of the taxes and the planet special
    BuildingRow building_morale{};               // in 5 percent steps, without the barracks (2, 22)
    BuildingRow building_clean_percent{};        // of the pollution, taken away one after the other
    std::int32_t replicator_industry = 0;        // building 16: industry for one food, never 0
    std::int32_t replicator_money = 0;           // building 16: BC for one food
    std::int32_t building_integration = 0;       // integration per turn with building 1
    // What a technology gives every colony of its empire.
    std::int32_t tech_barren_food = 0;  // one farmer where nothing grows, in halves
    std::int32_t tech_worker_industry = 0;
    std::int32_t tech_scientist_research = 0;     // of the empire's own race
    std::int32_t tech_tolerance_percent = 0;      // more pollution absorbed
    std::int32_t tech_money_percent = 0;          // of the taxes and the planet special
    std::int32_t tech_low_government_morale = 0;  // in 5 percent steps, governments 0..3
    std::int32_t tech_morale = 0;
    // What a government gives its colonies.
    GovernmentRow government_food{};           // in 5 percent steps of what people make
    GovernmentRow government_industry{};       // likewise
    GovernmentRow government_research{};       // likewise
    GovernmentRow government_money_percent{};  // of the taxes and the planet special
    GovernmentRow government_ship_price{};     // in twelfths, see ship_price_under
    // What people and planets give.
    std::int32_t scientist_research = 0;
    std::array<std::int32_t, 3> android_work{};  // farmer (halves), worker, scientist
    std::int32_t native_food = 0;                // in halves
    std::int32_t mixed_races_morale = 0;         // in 5 percent steps
    std::int32_t head_tax = 0;                   // in quarters of a BC
    std::array<std::int32_t, kPlanetSpecials> special_money{};
    std::array<std::int32_t, kPlanetSpecials> special_research{};  // one scientist
    std::int32_t pollution_loss_percent = 0;
    std::array<std::int32_t, 2> trade_goods_percent{};  // without, with the trait for trade
    std::array<std::int32_t, 3> buy_rate{};  // BC per missing point: above half the cost, down to a tenth, below
    // Of the leaders' tables, which the economy and the spies read too (leaders.level_start, .hero_value_a,
    // .hero_value_b, .hero_divisor, .no_famous_leader, .cost_scale): the experience a level begins with, the discount
    // of a famous one, and who is never famous. The values of the original where no file is read.
    std::array<std::int32_t, 6> level_start{0, 60, 150, 300, 500, 1000};
    std::int32_t hero_value_a = 600, hero_value_b = 900, hero_divisor = 10;
    std::int32_t no_famous_leader = 66;
    std::int32_t cost_scale = 10;  // leaders.cost_scale: the pay follows the hire price
    bool stop_sums = false;        // as LeaderRules::stop_sums
    // What a special of a planet gives; nothing for a number that is none.
    [[nodiscard]] std::int32_t money_of_special(int special) const noexcept { return entry(special_money, special); }
    [[nodiscard]] std::int32_t research_of_special(int special) const noexcept {
        return entry(special_research, special);
    }
    // What people make more or less in a job (0 food, 1 industry, 2 research) under a government, in 5 percent steps.
    [[nodiscard]] std::int32_t government_work(int job, int government) const noexcept {
        return entry(job == 0 ? government_food : job == 1 ? government_industry : government_research, government);
    }
    [[nodiscard]] std::int32_t government_money(int government) const noexcept {
        return entry(government_money_percent, government);
    }
    // What one inhabitant makes before his race counts. The record of a colony has a byte for it and the job memory one
    // with a sign, so a mod's numbers stop where the race still fits above them.
    [[nodiscard]] std::int32_t each(std::int32_t v) const noexcept {
        constexpr std::int32_t kMostEach = 100;
        return stop_sums && v > kMostEach ? kMostEach : v;
    }
    // The same with what his race and its own technology add: the job memory keeps a byte with a sign.
    [[nodiscard]] std::int32_t each_of_race(std::int32_t v) const noexcept {
        constexpr std::int32_t kMostOfRace = 127;
        return stop_sums && v > kMostOfRace ? kMostOfRace : v;
    }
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

    template <std::size_t N>
    [[nodiscard]] static constexpr std::int32_t entry(const std::array<std::int32_t, N>& row, int place) noexcept {
        return place >= 0 && static_cast<std::size_t>(place) < N ? row[static_cast<std::size_t>(place)] : 0;
    }
};

// The price of a ship under a government (economy.government_ship_price: twelfths of it), rounded up; a number that is
// no government pays all.
[[nodiscard]] constexpr std::int64_t ship_price_under(const GovernmentRow& twelfths, int government,
                                                      std::int64_t price) noexcept {
    constexpr std::int32_t kWhole = 12;
    const bool known = government >= 0 && static_cast<std::size_t>(government) < twelfths.size();
    const std::int32_t part = known ? twelfths[static_cast<std::size_t>(government)] : kWhole;
    // In lowest terms, as the original divides by 3: below 0 the rounding would be another one.
    const std::int32_t by = std::gcd(part, kWhole);
    return part == kWhole ? price : (price * (part / by) + kWhole / by - 1) / (kWhole / by);
}

}  // namespace openmoo2::sim
