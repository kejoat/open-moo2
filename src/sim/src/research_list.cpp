// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The field list of one research branch (docs/re/research-screen.md "Field list").
#include <algorithm>
#include <format>

#include "openmoo2/sim/research_view.hpp"

namespace openmoo2::sim {
namespace {

// Offsets inside the player record (docs/re/research.md section 1).
constexpr int kOffFieldState = 0xC4, kOffAppState = 0x117, kOffCompletions = 0x1D1;
constexpr int kKnownApp = 3;
constexpr std::uint32_t kLastNumeral = 20;  // a repeatable field with more completions is no longer listed
constexpr int kRepeatAppOffset = 0x81;      // app of repeatable field f = f + 0x81

constexpr int kDone = 3;  // field states: 0 out of reach, 2 open, 3 researched

// A stored state byte as the list's state (anything else is closed), and the applications of a field.
ResearchListState list_state(int value) noexcept {
    return value >= static_cast<int>(ResearchListState::closed) && value <= static_cast<int>(ResearchListState::target)
               ? static_cast<ResearchListState>(value)
               : ResearchListState::closed;
}

std::vector<std::int32_t> apps_of(const ResearchRules& rules, std::int32_t field) {
    if (field >= kFirstRepeatField) {
        return {field + kRepeatAppOffset};
    }
    std::vector<std::int32_t> out;
    for (const std::int32_t app : rules.field_apps[static_cast<std::size_t>(field)]) {
        if (app != 0) {
            out.push_back(app);
        }
    }
    return out;
}

}  // namespace

// The fields of a branch along its chain, with cost, state and known applications; `target` is shown in any case.
Expected<std::vector<ResearchListGroup>, std::string> research_field_list(const ResearchState& state, int player,
                                                                          const ResearchRules& rules,
                                                                          std::int32_t column, int target) {
    if (player < 0 || player >= state.num_players || column < 1 || column > kResearchColumns) {
        return Unexpected{std::format("research list: player {} of {} / branch {} of {}", player, state.num_players,
                                      column, kResearchColumns)};
    }
    const RecordTable& t = state.players;
    std::vector<ResearchListGroup> out;
    int steps = 0;
    for (std::int32_t field = rules.column_chain_start[static_cast<std::size_t>(column) - 1]; field != 0;
         field = rules.field_next[static_cast<std::size_t>(field)]) {
        if (++steps > kResearchFields) {
            return Unexpected{std::format("research list: the chain of column {} does not end", column)};
        }
        ResearchListGroup group;
        group.field = static_cast<std::uint8_t>(field);
        group.repeatable = field >= kFirstRepeatField;
        if (group.repeatable) {
            group.repeat_number = static_cast<std::uint32_t>(t.u8(player, kOffCompletions + field)) + 1U;
        }
        group.cost = rules.field_cost[static_cast<std::size_t>(field)] +
                     rules.hyper_step * (static_cast<std::int32_t>(group.repeat_number) -
                                         (group.repeatable && rules.fix_repeat_cost_shown ? 1 : 0));
        const std::vector<std::int32_t> apps = apps_of(rules, field);
        const int field_state = t.u8(player, kOffFieldState + field);
        if (field == target) {
            group.state = ResearchListState::target;
        } else if (field_state == kDone || group.repeat_number > kLastNumeral) {
            continue;
        } else if (field_state == 0) {
            // A field out of reach is listed only when the empire has one of its apps from elsewhere.
            if (std::ranges::none_of(apps,
                                     [&](std::int32_t app) { return t.u8(player, kOffAppState + app) == kKnownApp; })) {
                continue;
            }
            group.state = ResearchListState::closed;
        } else {
            group.state = list_state(field_state);
        }
        for (const std::int32_t app : apps) {
            const int app_state = t.u8(player, kOffAppState + app);
            if (app_state == 0) {
                continue;
            }
            const ResearchListState own = list_state(app_state);
            const bool as_field = group.state == ResearchListState::target ||
                                  (own == ResearchListState::closed && group.state == ResearchListState::open);
            group.entries.push_back({static_cast<std::uint16_t>(app), as_field ? group.state : own});
        }
        if (!group.entries.empty()) {
            out.push_back(std::move(group));
        }
    }
    return out;
}

}  // namespace openmoo2::sim
