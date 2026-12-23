// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Typed values of the race pick tables, built from data/rules/<set>/race.rules (docs/re/new-game.md "Race picks",
// docs/tools/rule-tables.md). Plain data, no I/O; see leader_rules.hpp for the pattern.
#include <array>
#include <cstdint>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/core/rule_file.hpp"

namespace openmoo2::sim {

inline constexpr std::size_t kPickBytes = 31;       // pick bytes of a race
inline constexpr std::size_t kStatGroups = 9;       // picks 1..9
inline constexpr std::size_t kGovernments = 4;      // pick 0 holds 2 * government
inline constexpr std::size_t kAbilityOptions = 22;  // the custom race screen's list (rich and poor home apart)

// Amounts and costs of the race picks (race.*).
struct RaceRules {
    // Per stat group: 1 if the amounts are tenths, the amount of pick value 1, 2 and 3.
    std::array<std::array<std::int32_t, 4>, kStatGroups> stat_amount{};
    // The custom race screen's cost of pick value 1, 2, 3 of each stat group (negative = gives picks back).
    std::array<std::array<std::int32_t, 3>, kStatGroups> stat_cost{};
    std::array<std::int32_t, kGovernments> government_cost{};
    std::array<std::int32_t, kAbilityOptions> ability_cost{};

    // Reads them from the rule file.
    [[nodiscard]] static Expected<RaceRules, std::string> from_rule_file(const RuleFile& file);
};

}  // namespace openmoo2::sim
