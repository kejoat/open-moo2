// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the race design screen's amounts and pick costs from the rule file.
#include "openmoo2/sim/race_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<RaceRules, std::string> RaceRules::from_rule_file(const RuleFile& f) {
    RaceRules r;
    OPENMOO2_TRY(
        read_table(f, "race.stat_amount", kStatGroups, 4, -1000, 1000,
                   [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) { r.stat_amount[row][col] = v; }));
    for (const auto& amount : r.stat_amount) {
        if (amount[0] != 0 && amount[0] != 1) {
            return Unexpected{at(*f.find("race.stat_amount"), "race.stat_amount") +
                              ": column 1 must be 0 or 1 (tenths flag), is " + std::to_string(amount[0])};
        }
    }
    OPENMOO2_TRY(read_table(f, "race.stat_cost", kStatGroups, 3, -100, 100,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) { r.stat_cost[row][col] = v; }));
    OPENMOO2_TRY(row(f, "race.government_cost", r.government_cost, -100, 100));
    OPENMOO2_TRY(row(f, "race.ability_cost", r.ability_cost, -100, 100));
    OPENMOO2_LOG_TRACE("sim", "race rules: read");
    return r;
}

}  // namespace openmoo2::sim
