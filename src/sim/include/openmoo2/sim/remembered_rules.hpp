// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rules of the last new game as the settings file remembers them (#194, #1027, docs/design/rule-options.md): what
// was chosen, not what it meant that day. A preset is kept as its word, so it takes in every repair that comes later.
// An own choice is kept as its ids and, with a minus before them, the recommended ones it leaves out: what is in
// neither came later. Pure rules, no I/O.
#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::sim {

// What a remembered choice means today.
struct RememberedRules {
    std::vector<std::string> enabled{};  // sorted ids that are switched on
    std::vector<std::string> newer{};    // own choice only: recommended ids it does not know yet, sorted
    std::size_t dropped = 0;             // entries that cannot be switched on any more

    bool operator==(const RememberedRules&) const = default;
};

// The words the settings file gets for the ids of an accepted Rules window: "recommended", "none", "all" (Classic) or
// the entries of an own choice, sorted.
[[nodiscard]] std::vector<std::string> remembered_form(std::span<const RuleOptionDef> registry, RuleMode mode,
                                                       const std::vector<std::string>& enabled);

// Reads such words back. Files from before #1027 hold every choice as a list of ids: a list that was a preset in some
// version since #194 counts as that preset.
[[nodiscard]] RememberedRules read_remembered(std::span<const RuleOptionDef> registry, RuleMode mode,
                                              const std::vector<std::string>& remembered);

}  // namespace openmoo2::sim
