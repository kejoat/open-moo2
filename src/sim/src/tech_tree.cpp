// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research tree as the screen shows it, column by column.
#include "openmoo2/sim/tech_tree.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/research_view.hpp"

namespace openmoo2::sim {
namespace {

// Offsets inside the player record (docs/re/research.md section 1).
constexpr int kOffFieldState = 0xC4, kOffAppState = 0x117, kOffCompletions = 0x1D1, kOffTargetField = 0x321,
              kOffTargetApp = 0x322, kOffRandomResearch = 0x8B4, kOffFreeResearch = 0x8B5;
constexpr int kNotOffered = 0, kSelectable = 1, kKnown = 3;
constexpr int kFieldOpen = 2, kFieldDone = 3;
constexpr int kGovernmentField = 6;  // its technologies are the next forms of the four governments

}  // namespace

// Follows each column's chain of fields; marks finished, passed over and current ones.
std::array<std::vector<TreeStep>, kResearchColumns> tech_tree(const ResearchRules& rules, const ResearchState* state,
                                                              int player) {
    const bool own = state != nullptr && player >= 0 && player < state->num_players;
    const auto byte = [&](int offset) { return own ? static_cast<int>(state->players.u8(player, offset)) : 0; };
    const int target_field = byte(kOffTargetField);
    const int target_app = byte(kOffTargetApp);
    const bool every = byte(kOffFreeResearch) == 1 || is_special_research_field(target_field);
    // A technology the empire is not offered. When the race cannot choose, most of these are only hidden, and nobody
    // may learn from the tree which one the lot has taken: there only what is sure for every such race is told.
    const bool hides = byte(kOffRandomResearch) != 0;
    const auto never = [&](int field, int app, int have) {
        return own && have == kNotOffered &&
               (!hides || field == kGovernmentField || left_out_of_game(state->options, rules, app));
    };
    // A field that a campaign has opened again for one technology does not offer those the empire once passed over
    // (#2502): they look as if never offered, but its race and this game would have them.
    const auto passed = [&](int field, int app) {
        return !hides && field != kGovernmentField && research_noted(state->players, player) &&
               !never_offered(*state, rules, player, app);
    };
    std::array<std::vector<TreeStep>, kResearchColumns> out{};
    for (std::size_t place = 0; place < out.size(); ++place) {
        const auto column = static_cast<std::size_t>(std::clamp(rules.column_order[place], 1, kResearchColumns) - 1);
        int field = rules.column_chain_start[column];
        // A chain is shorter than the number of fields; the bound ends one that leads back (a quirk of the data).
        for (int n = 0; n < kResearchFields && field > 0 && field < kResearchFields; ++n) {
            const auto f = static_cast<std::size_t>(field);
            TreeStep step{.field = field, .cost = rules.field_cost[f], .repeatable = field >= kFirstRepeatField};
            if (step.repeatable) {
                step.completions = byte(kOffCompletions + field);
                step.cost = static_cast<std::int32_t>(rules.cost_of(field, step.completions));
            } else {
                step.finished = byte(kOffFieldState + field) == kFieldDone;
            }
            if (own && !step.repeatable) {
                step.cost = static_cast<std::int32_t>(next_field_cost(state->players, player, field, rules));
            }
            step.target = own && field == target_field;
            for (const int app : rules.field_apps[f]) {
                if (app <= 0 || app >= kResearchApps) {
                    continue;
                }
                const int have = byte(kOffAppState + app);
                TreeApp entry{.app = app};
                if (step.target && (app == target_app || (every && have == kSelectable))) {
                    entry.state = TreeAppState::researching;
                } else if (have == kKnown && !step.repeatable) {
                    entry.state = TreeAppState::known;
                } else if (own && technology_locked(state->players, player, app)) {
                    entry.state = TreeAppState::locked;
                } else if (step.finished) {
                    entry.state = TreeAppState::passed_over;
                } else if (!step.repeatable && never(field, app, have)) {
                    entry.state = passed(field, app) ? TreeAppState::passed_over : TreeAppState::never;
                }
                step.apps.push_back(entry);
            }
            const bool last = step.repeatable;
            out[place].push_back(std::move(step));
            const int next = rules.field_next[f];
            if (last || next == field) {
                break;
            }
            field = next;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "tech tree: built for empire {} (with its state: {})", player, own);
    return out;
}

TechReach tech_reach(const ResearchRules& rules, const ResearchState& state, int player, int app) {
    if (player < 0 || player >= state.num_players || app <= 0 || app >= kResearchApps) {
        return TechReach::future;
    }
    const int field = rules.app_field[static_cast<std::size_t>(app)];
    const bool real = field > 0 && field < kResearchFields;
    if (field == 0 || state.players.u8(player, kOffAppState + app) == kKnown ||
        (real && field >= kFirstRepeatField && state.players.u8(player, kOffCompletions + field) > 0)) {
        return TechReach::have;
    }
    const bool open = real && state.players.u8(player, kOffFieldState + field) >= kFieldOpen;
    return open || field == kGovernmentField ? TechReach::reachable : TechReach::future;
}

bool held_by_locks(const std::vector<TreeStep>& branch) noexcept {
    bool locked = false;
    for (const TreeStep& step : branch) {
        for (const TreeApp& app : step.apps) {
            if (app.state == TreeAppState::open || app.state == TreeAppState::researching) {
                return false;
            }
            locked = locked || app.state == TreeAppState::locked;
        }
    }
    return locked;
}

}  // namespace openmoo2::sim
