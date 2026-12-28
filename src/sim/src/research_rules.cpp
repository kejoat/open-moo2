// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Loads the research tables (research_rules.hpp) from the rule file and cross-checks their indexes.
#include "openmoo2/sim/research_rules.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

namespace {

// The research choice shows the branches in this order (#1989): one that stands twice hides another one. A game that
// has it already shows the missing branches in the places of the second ones.
Expected<bool, std::string> each_branch_once(const RuleFile& f, std::array<std::int32_t, kResearchColumns>& order) {
    std::array<bool, kResearchColumns + 1> seen{};
    std::vector<std::size_t> second;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (!std::exchange(seen[static_cast<std::size_t>(order[i])], true)) {
            continue;
        }
        if (!reading_kept_numbers()) {
            const auto first = static_cast<std::size_t>(std::ranges::find(order, order[i]) - order.begin());
            // Both places are named: a mod may have changed either of them.
            return Unexpected{rule_at(f, "research.column_order", 0, first) + " and " +
                              rule_number(f, "research.column_order", 0, i) + " are both branch " +
                              std::to_string(order[i]) + "; each of 1.." + std::to_string(kResearchColumns) +
                              " is allowed once"};
        }
        second.push_back(i);
    }
    std::size_t missing = 1;
    for (const std::size_t i : second) {
        while (seen[missing]) {
            ++missing;
        }
        if (tell_kept({.where = rule_at(f, "research.column_order", 0, i),
                       .value = order[i],
                       .lowest = 1,
                       .highest = static_cast<std::int32_t>(kResearchColumns),
                       .used = static_cast<std::int32_t>(missing),
                       .twice = true})) {
            OPENMOO2_LOG_WARN("sim", "{}: branch {} stands twice; this game shows branch {} there",
                              rule_at(f, "research.column_order", 0, i), order[i], missing);
        }
        order[i] = static_cast<std::int32_t>(missing);
        seen[missing] = true;
    }
    return true;
}

}  // namespace

// All research.* tables; the applications of each field are collected from the app table.
Expected<ResearchRules, std::string> ResearchRules::from_rule_file(const RuleFile& f) {
    ResearchRules r;
    OPENMOO2_TRY(read_table(f, "research.field", kResearchFields, 3, 0, 1'000'000,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                (col == 0 ? r.field_cost : col == 1 ? r.field_next : r.field_tier)[row] = v;
                            }));
    OPENMOO2_TRY(read_table(f, "research.app", kResearchApps, 3, -1, 255,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                (col == 0 ? r.app_field : col == 1 ? r.app_flag : r.app_kind)[row] = v;
                            }));
    OPENMOO2_TRY(read_table(f, "research.kind", kResearchKinds, 2, 0, 255,
                            [&r](std::uint32_t row, std::uint32_t col, std::int32_t v) {
                                (col == 0 ? r.kind_weight : r.kind_stack)[row] = v;
                            }));
    OPENMOO2_TRY(row(f, "research.tier_factor", r.tier_factor, 0, 1'000'000));
    OPENMOO2_TRY(row(f, "research.column_chain_start", r.column_chain_start, 0, kResearchFields - 1));
    OPENMOO2_TRY(row(f, "research.column_order", r.column_order, 1, kResearchColumns));
    OPENMOO2_TRY(each_branch_once(f, r.column_order));
    OPENMOO2_TRY(scalar(f, "research.hyper_step", r.hyper_step, 0, 1'000'000));
    // The one table of another file; the start of a game (new_game_rules.cpp) reads it, too.
    if (f.find("newgame.excluded_apps") != nullptr) {
        OPENMOO2_TRY(matrix(f, "newgame.excluded_apps", r.excluded_apps, 0, kResearchApps - 1));
    }
    // A field that can be offered needs a price: at 0 no points give a chance and it is never finished (#2082). Row 0
    // is "no field". A game that has such a price already goes on with 1, so the next turn with points finishes it.
    for (std::size_t i = 1; i < r.field_cost.size(); ++i) {
        OPENMOO2_TRY(narrowed(f, "research.field", i, 0, r.field_cost[i], 1, 1'000'000, 1));
    }
    // Cross checks: every index a rule table holds must point into a table, or a lookup would leave it.
    for (int i = 0; i < kResearchFields; ++i) {
        if (r.field_next[static_cast<std::size_t>(i)] >= kResearchFields) {
            return rule_outside(f, "research.field", static_cast<std::size_t>(i), 1,
                                r.field_next[static_cast<std::size_t>(i)], 0, kResearchFields - 1);
        }
    }
    // Every branch must come to an end: a chain that turns back on itself would keep who walks it for ever (#937).
    for (std::size_t c = 0; c < r.column_chain_start.size(); ++c) {
        std::int32_t field = r.column_chain_start[c];
        for (int steps = 0; field != 0; ++steps) {
            if (steps > kResearchFields) {
                return Unexpected{rule_at(f, "research.field", kAnyPlace, 1) + ": the chain from " +
                                  rule_number(f, "research.column_chain_start", 0, c) + " (field " +
                                  std::to_string(r.column_chain_start[c]) + ") does not end"};
            }
            const auto at = static_cast<std::size_t>(field);
            const std::int32_t next = r.field_next[at];
            // The last field of a branch is a repeatable one. A branch that stops before would open field 0 (#2082);
            // a game that has such a branch already ends it there (Research::advance_chain).
            if (next == 0 && field < kFirstRepeatField) {
                if (!reading_kept_numbers()) {
                    return Unexpected{rule_at(f, "research.field", at, 1) +
                                      ": a branch ends in a repeatable field (75..82), not with 0 after field " +
                                      std::to_string(field)};
                }
                // Own tables of the player and a running game are named (#2078) and keep the 0.
                if (tell_kept({.where = rule_at(f, "research.field", at, 1),
                               .value = 0,
                               .lowest = kFirstRepeatField,
                               .highest = kResearchFields - 1,
                               .used = 0})) {
                    OPENMOO2_LOG_WARN("sim", "{}: the branch ends at field {} without a repeatable field",
                                      rule_at(f, "research.field", at, 1), field);
                }
            }
            field = next;
        }
    }
    for (int a = 0; a < kResearchApps; ++a) {
        const auto k = static_cast<std::size_t>(a);
        if (r.app_field[k] >= kResearchFields) {
            return rule_outside(f, "research.app", k, 0, r.app_field[k], -1, kResearchFields - 1);
        }
        if (r.app_flag[k] > 1) {
            return rule_outside(f, "research.app", k, 1, r.app_flag[k], 0, 1);
        }
        if (r.app_kind[k] < 0 || r.app_kind[k] >= kResearchKinds) {
            return rule_outside(f, "research.app", k, 2, r.app_kind[k], 0, kResearchKinds - 1);
        }
        if (r.app_field[k] == 0 || r.app_field[k] == kUnreachableField || r.app_field[k] < 0) {
            continue;  // start techs, the unused field and never researchable apps have no slot
        }
        auto& slots = r.field_apps[static_cast<std::size_t>(r.app_field[k])];
        std::size_t free_slot = 0;
        while (free_slot < slots.size() && slots[free_slot] != 0) {
            ++free_slot;
        }
        if (free_slot == slots.size()) {
            // Which of the five is one too many nobody can say: the message names the column.
            return Unexpected{rule_at(f, "research.app", kAnyPlace, 0) + ": more than 4 technologies have field " +
                              std::to_string(r.app_field[k])};
        }
        slots[free_slot] = a;
    }
    OPENMOO2_LOG_TRACE("sim", "research rules read");
    return r;
}

}  // namespace openmoo2::sim
