// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads the spy bonus technologies and government defence from the rule file.
#include "openmoo2/sim/espionage_rules.hpp"

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<EspionageRules, std::string> EspionageRules::from_rule_file(const RuleFile& f) {
    EspionageRules r;
    OPENMOO2_TRY(read_table(f, "espionage.tech_bonus", kEspTechBonuses, 2, 0, 255,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                (col == 0 ? r.bonus_tech : r.bonus_value)[row] = v;
                            }));
    OPENMOO2_TRY(technology_column(f, "espionage.tech_bonus", r.bonus_tech));
    OPENMOO2_TRY(row(f, "espionage.gov_defence", r.gov_defence, -1000, 1000));
    OPENMOO2_LOG_TRACE("sim", "espionage rules: read");
    return r;
}

}  // namespace openmoo2::sim
