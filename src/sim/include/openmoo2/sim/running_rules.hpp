// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Which rules of a running game may be changed (#1094, S130, docs/design/rule-options.md "Rules of a running game";
// Remake only). Every switch of the registry has a mark in running_rules.cpp; one without a mark is locked, and a test
// fails for it. Pure rules, no I/O.
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::sim {

struct TurnRules;
struct TurnState;

// Whether a switch may change in a running game, and why not.
enum class RunningMark : std::uint8_t {
    not_judged,    // nobody has looked at it yet: locked
    open,          // both ways, at any time between two turns
    game_made,     // locked: read only while a game is made
    does_not_fit,  // locked: what the game has already would not fit the other rule
    no_effect,     // locked: changes nothing in a game of the Remake
};
[[nodiscard]] RunningMark running_mark(std::string_view id) noexcept;

// Faults of the marks against a registry: a switch without one, a mark without a switch, a wrong order. The first one,
// or an empty string.
[[nodiscard]] std::string check_running_marks(std::span<const RuleOptionDef> registry);

// What a change switches on and off, sorted.
struct RuleChanges {
    std::vector<std::string> on{};
    std::vector<std::string> off{};
    [[nodiscard]] bool empty() const noexcept { return on.empty() && off.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return on.size() + off.size(); }
};
[[nodiscard]] RuleChanges rule_changes(const std::vector<std::string>& before, const std::vector<std::string>& after);

// `now` with the open switches as in `preset`, sorted; the locked ones stay as they are.
using MarkOf = RunningMark (*)(std::string_view) noexcept;
[[nodiscard]] std::vector<std::string> with_open_ones(std::span<const RuleOptionDef> registry,
                                                      const std::vector<std::string>& now,
                                                      const std::vector<std::string>& preset,
                                                      MarkOf mark = running_mark);

// Puts a game right after its rules have changed: `rules` are the new ones, `changes` what is different. Sums that
// were stored under the old rules are worked out anew, and what was told already is not told again. Draws nothing.
void settle_changed_rules(TurnState& state, const TurnRules& rules, const RuleChanges& changes);

}  // namespace openmoo2::sim
