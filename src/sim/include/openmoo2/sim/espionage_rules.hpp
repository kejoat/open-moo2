// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed rule values of espionage, built from data/rules/<set>/espionage.rules (docs/re/espionage.md,
// docs/tools/rule-tables.md). Plain data, no I/O; see research_rules.hpp for the pattern.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr int kEspTechBonuses = 5;

// Numbers of spying (espionage.*).
struct EspionageRules {
    std::array<std::int32_t, kEspTechBonuses> bonus_tech{};   // technology ids that raise both skill values
    std::array<std::int32_t, kEspTechBonuses> bonus_value{};  // ... by this much each
    std::array<std::int32_t, 8> gov_defence{};                // added to the defence value by the government

    // Set per game, not read from files (rule_fixes.hpp).
    bool fix_spy_hunter = false;         // fix.leaders.spy_hunter: the plain skill finds spies too (#811)
    bool fix_spy_groups = false;         // fix.ai.spy_groups: no second group takes the place of the first (#1738)
    bool fix_spy_targets = false;        // fix.ai.spy_targets: a defence above 100 does not draw the spies (#2215)
    bool fix_mind_reader_level = false;  // fix.leaders.mind_reader_level: the defence the leader's panel names (#813)

    // Reads and validates every espionage.* entry; the error names the entry, file and line.
    [[nodiscard]] static Expected<EspionageRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
