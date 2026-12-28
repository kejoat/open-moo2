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
