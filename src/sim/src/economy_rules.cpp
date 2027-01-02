// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loads the economy tables (economy_rules.hpp) from the rule file.
#include "openmoo2/sim/economy_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// All economy.* rows with their allowed ranges.
Expected<EconomyRules, std::string> EconomyRules::from_rule_file(const RuleFile& f) {
    EconomyRules r;
    OPENMOO2_TRY(row(f, "economy.mineral_industry", r.mineral_industry, 0, 100));
    OPENMOO2_TRY(row(f, "economy.climate_food", r.climate_food, 0, 20));
    OPENMOO2_TRY(row(f, "economy.ai_production_bonus", r.ai_production_bonus, -20, 200));
    OPENMOO2_TRY(row(f, "economy.ai_tax_bonus", r.ai_tax_bonus, 0, 20));
    OPENMOO2_TRY(row(f, "economy.deep_mining_bonus", r.deep_mining_bonus, 0, 1000));
    OPENMOO2_TRY(row(f, "economy.pollution_tolerance", r.pollution_tolerance, 0, 1000));
    OPENMOO2_TRY(row(f, "economy.government_morale", r.government_morale, -50, 50));
    OPENMOO2_TRY(row(f, "economy.no_capital_morale", r.no_capital_morale, -50, 50));
    OPENMOO2_TRY(row(f, "economy.barracks_morale", r.barracks_morale, -50, 50));
    OPENMOO2_TRY(row(f, "economy.maintenance_percent", r.maintenance_percent, 0, 1000));
    OPENMOO2_TRY(row(f, "economy.building_upkeep", r.building_upkeep, 0, 255));
    OPENMOO2_TRY(row(f, "economy.building_cost", r.building_cost, 0, 30000));
    OPENMOO2_TRY(row(f, "economy.size_pop_base", r.size_pop_base, 0, 100));
    OPENMOO2_TRY(row(f, "economy.size_farms", r.size_farms, 0, 100));
    OPENMOO2_TRY(row(f, "economy.climate_pop_percent", r.climate_pop_percent, 0, 100));
    OPENMOO2_TRY(row(f, "economy.integration_rate", r.integration_rate, 0, 1000));
    OPENMOO2_TRY(row(f, "economy.ground_force_base", r.ground_force_base, 0, 1000));
    OPENMOO2_TRY(row(f, "economy.buy_rate", r.buy_rate, 0, 1000));
    // What buildings give. One inhabitant's work and what a colony holds in a byte or 16 bits stop at their ends
    // (Economy), so the limits only keep the sums of all buildings far from 32 bits.
    constexpr std::int32_t kMostEach = 20, kMostFlat = 1000, kMostPercent = 1000, kMostMorale = 50;
    OPENMOO2_TRY(row(f, "economy.building_farmer_food", r.building_farmer_food, 0, kMostEach));
    OPENMOO2_TRY(row(f, "economy.building_worker_industry", r.building_worker_industry, 0, kMostEach));
    OPENMOO2_TRY(row(f, "economy.building_scientist_research", r.building_scientist_research, 0, kMostEach));
    OPENMOO2_TRY(row(f, "economy.building_food", r.building_food, 0, kMostFlat));
    OPENMOO2_TRY(row(f, "economy.building_industry", r.building_industry, 0, kMostFlat));
    OPENMOO2_TRY(row(f, "economy.building_industry_per_person", r.building_industry_per_person, 0, kMostEach));
    OPENMOO2_TRY(row(f, "economy.building_research", r.building_research, 0, kMostFlat));
    OPENMOO2_TRY(row(f, "economy.building_money_percent", r.building_money_percent, 0, kMostPercent));
    OPENMOO2_TRY(row(f, "economy.building_morale", r.building_morale, -kMostMorale, kMostMorale));
    OPENMOO2_TRY(row(f, "economy.building_clean_percent", r.building_clean_percent, 0, 100));
    OPENMOO2_TRY(read_table(f, "economy.building_replicator", 1, 2, 0, 100,
                            [&r](std::uint32_t, std::uint32_t c, std::int32_t v) {
                                (c == 0 ? r.replicator_industry : r.replicator_money) = v;
                            }));
    if (r.replicator_industry < 1) {  // it divides
        return rule_outside(f, "economy.building_replicator", 0, 0, r.replicator_industry, 1, 100);
    }
    OPENMOO2_TRY(scalar(f, "economy.building_integration", r.building_integration, 0, 1000));
    // What technologies give.
    OPENMOO2_TRY(scalar(f, "economy.tech_barren_food", r.tech_barren_food, 0, kMostEach));
    OPENMOO2_TRY(scalar(f, "economy.tech_worker_industry", r.tech_worker_industry, 0, kMostEach));
    OPENMOO2_TRY(scalar(f, "economy.tech_scientist_research", r.tech_scientist_research, 0, kMostEach));
    OPENMOO2_TRY(scalar(f, "economy.tech_tolerance_percent", r.tech_tolerance_percent, 0, kMostPercent));
    OPENMOO2_TRY(scalar(f, "economy.tech_money_percent", r.tech_money_percent, 0, kMostPercent));
    OPENMOO2_TRY(
        scalar(f, "economy.tech_low_government_morale", r.tech_low_government_morale, -kMostMorale, kMostMorale));
    OPENMOO2_TRY(scalar(f, "economy.tech_morale", r.tech_morale, -kMostMorale, kMostMorale));
    // What governments give: at least nothing at all (-100 percent).
    OPENMOO2_TRY(row(f, "economy.government_food", r.government_food, -20, 100));
    OPENMOO2_TRY(row(f, "economy.government_industry", r.government_industry, -20, 100));
    OPENMOO2_TRY(row(f, "economy.government_research", r.government_research, -20, 100));
    OPENMOO2_TRY(row(f, "economy.government_money_percent", r.government_money_percent, -100, kMostPercent));
    OPENMOO2_TRY(row(f, "economy.government_ship_price", r.government_ship_price, 1, 24));
    // What people and planets give.
    OPENMOO2_TRY(scalar(f, "economy.scientist_research", r.scientist_research, 0, 100));
    OPENMOO2_TRY(row(f, "economy.android_work", r.android_work, 0, kMostEach));
    OPENMOO2_TRY(scalar(f, "economy.native_food", r.native_food, 0, kMostEach));
    OPENMOO2_TRY(scalar(f, "economy.mixed_races_morale", r.mixed_races_morale, -kMostMorale, 0));
    OPENMOO2_TRY(scalar(f, "economy.head_tax", r.head_tax, 0, 100));
    OPENMOO2_TRY(row(f, "economy.special_money", r.special_money, 0, 100));
    OPENMOO2_TRY(row(f, "economy.special_research", r.special_research, 0, kMostEach));
    OPENMOO2_TRY(scalar(f, "economy.pollution_loss_percent", r.pollution_loss_percent, 0, 100));
    OPENMOO2_TRY(row(f, "economy.trade_goods_percent", r.trade_goods_percent, 0, kMostPercent));
    // Checked by LeaderRules as well.
    OPENMOO2_TRY(row(f, "leaders.level_start", r.level_start, 0, 32767));
    OPENMOO2_TRY(scalar(f, "leaders.hero_value_a", r.hero_value_a, 0, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.hero_value_b", r.hero_value_b, 0, 10000));
    OPENMOO2_TRY(scalar(f, "leaders.hero_divisor", r.hero_divisor, 1, 1000));
    OPENMOO2_TRY(scalar(f, "leaders.no_famous_leader", r.no_famous_leader, 0, 66));
    OPENMOO2_TRY(scalar(f, "leaders.cost_scale", r.cost_scale, 0, 1000));
    OPENMOO2_LOG_TRACE("sim", "economy rules read");
    return r;
}

}  // namespace openmoo2::sim
