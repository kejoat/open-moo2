// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a switch does, in one short sentence (#1094, S150): the line at the bottom of the Rules window of the Remake. It
// has to fit into one line there in both languages (tests/ui/rules_change_screen_test.cpp measures it); the whole
// explanation is in the registry (rule_options.cpp).
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::sim {

struct RuleLine {
    std::string_view id;
    std::string_view en;
    std::string_view de;
};
// Null = nobody has written one. Of a rule with several ways the line of its first other way speaks for the rule.
[[nodiscard]] const RuleLine* rule_line(std::string_view id) noexcept;

// The first switch of a registry without a sentence, or a sentence without a switch; empty = none.
[[nodiscard]] std::string check_rule_lines(std::span<const RuleOptionDef> registry);

}  // namespace openmoo2::sim
