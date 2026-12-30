// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research box and the advisor's choice (research_view.hpp): for each of the branches the next field to research,
// its applications and cost. Read-only on the research state.
#include "openmoo2/sim/research_view.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/sim/campaign_marks.hpp"

namespace openmoo2::sim {

namespace {
constexpr std::uint8_t kResearchable = 2;
constexpr std::uint8_t kSelectable = 1;
// Offsets inside the player record (docs/re/research.md section 1).
constexpr int kOffFieldState = 0xC4, kOffAppState = 0x117, kOffCompletions = 0x1D1, kOffAccumulated = 0x1EB,
              kOffTargetField = 0x321, kOffTargetApp = 0x322, kOffFreeResearch = 0x8B5;
}  // namespace

bool field_counts(const RecordTable& players, int player, int field, const std::array<std::int32_t, 4>& apps,
                  bool one_by_one) {
    constexpr int kDone = 3, kKnown = 3;
    const int state = players.u8(player, kOffFieldState + field);
    if (state == kDone || !one_by_one) {
        return state == kDone;
    }
    return state == kResearchable && field > 0 && field < kUnreachableField && !is_special_research_field(field) &&
           players.u8(player, kOffFreeResearch) == 0 &&
           std::ranges::any_of(
               apps, [&](std::int32_t app) { return app > 0 && players.u8(player, kOffAppState + app) == kKnown; });
}

std::int64_t next_field_cost(const RecordTable& players, int player, int field, const ResearchRules& rules) {
    constexpr int kDone = 3, kKnown = 3;
    const bool repeatable = field >= kFirstRepeatField;
    const std::int64_t whole = rules.cost_of(field, repeatable ? players.u8(player, kOffCompletions + field) : 0);
    if (!rules.half_further || field <= 0 || field >= kUnreachableField || is_special_research_field(field) ||
        players.u8(player, kOffFreeResearch) != 0 || players.u8(player, kOffFieldState + field) == kDone) {
        return whole;
    }
    const bool further = std::ranges::any_of(rules.field_apps[static_cast<std::size_t>(field)], [&](std::int32_t app) {
        return app > 0 && players.u8(player, kOffAppState + app) == kKnown;
    });
    return further ? (whole + 1) / 2 : whole;
}

// One slot per branch in the screen's column order; an error when the record or the rule table does not fit.
Expected<ResearchBoxView, std::string> research_box_view(const ResearchState& state, int player,
                                                         const ResearchRules& rules, bool box_mode) {
    if (player < 0 || player >= state.num_players) {
        return Unexpected{std::format("research box: player {} outside the {} players", player, state.num_players)};
    }
    const RecordTable& t = state.players;
    const auto field_state = [&](std::int32_t f) { return t.u8(player, kOffFieldState + f); };
    const int target_field = t.u8(player, kOffTargetField);
    const int target_app = t.u8(player, kOffTargetApp);
    if (target_field >= kResearchFields || target_app >= kResearchApps) {
        return Unexpected{
            std::format("research box: player {} research target field {} / app {} is outside 0..{} / 0..{}", player,
                        target_field, target_app, kResearchFields - 1, kResearchApps - 1)};
    }
    const bool free_research = t.u8(player, kOffFreeResearch) == 1;
    const auto accumulated = static_cast<std::int32_t>(t.u32(player, kOffAccumulated));
    ResearchBoxView view;
    // The box lists the target field too (the original clears the target while it builds the list); the advisor dialog
    // skips it, but clears a repeatable target before it builds the list.
    const bool forgotten = !box_mode && target_field >= kFirstRepeatField;
    const std::int32_t skip = box_mode || forgotten ? -1 : target_field;
    for (std::size_t pos = 0; pos < kResearchColumns; ++pos) {
        const std::int32_t column = rules.column_order[pos];
        if (column < 1 || column > kResearchColumns) {
            return Unexpected{std::format("research box: column order entry {} is {}", pos, column)};
        }
        auto list = research_field_list(state, player, rules, column, forgotten ? 0 : target_field);
        if (!list) {
            return Unexpected{list.error()};
        }
        view.columns[pos] = static_cast<std::uint8_t>(column);
        view.lists[pos] = std::move(*list);
        // The first field of the branch that can be researched.
        std::int32_t field = rules.column_chain_start[static_cast<std::size_t>(column) - 1];
        int steps = 0;
        while (field != 0 && !(field_state(field) == kResearchable && field != skip)) {
            field = rules.field_next[static_cast<std::size_t>(field)];
            if (++steps > kResearchFields) {
                return Unexpected{std::format("research box: the chain of column {} does not end", column)};
            }
        }
        if (field == 0) {
            continue;
        }
        ResearchSlot& slot = view.slots[pos];
        const auto f = static_cast<std::size_t>(field);
        slot.present = true;
        slot.column = static_cast<std::uint8_t>(column);
        slot.field = static_cast<std::uint8_t>(field);
        slot.repeatable = field >= kFirstRepeatField;
        slot.target = box_mode && field == target_field;
        slot.next_cost = static_cast<std::int32_t>(
            next_field_cost(t, player, field, rules));  // what the next breakthrough really takes, whatever is shown
        std::int32_t cost = slot.next_cost;
        if (slot.repeatable) {
            slot.repeat_number = static_cast<std::uint32_t>(t.u8(player, kOffCompletions + field)) + 1U;
            // 1.31 counts the level one higher while the box is open, for the cost too: 10000 more than it takes.
            slot.next_cost = static_cast<std::int32_t>(rules.cost_of(field, static_cast<int>(slot.repeat_number) - 1));
            cost = slot.next_cost + rules.shown_too_much();
            slot.lines.push_back({static_cast<std::uint16_t>(field + 0x81), false, false});
        } else {
            for (const std::int32_t app : rules.field_apps[f]) {
                if (app != 0 && t.u8(player, kOffAppState + app) == kSelectable) {
                    slot.lines.push_back({static_cast<std::uint16_t>(app), false, false});
                }
            }
            if (slot.lines.empty()) {
                slot.lines.push_back({0, true, false});
            }
        }
        slot.remaining = std::max(cost - accumulated, 0);
        slot.cost = cost;
        slot.all_lines = free_research || is_special_research_field(field);
        for (ResearchLine& line : slot.lines) {
            // A repeatable field's line carries the numeral, so it never equals the target app's plain name.
            line.bright =
                slot.target && (slot.all_lines || (!slot.repeatable && !line.placeholder && line.app == target_app));
        }
    }
    return view;
}

// Turns each slot would take at the empire's research points; nothing where that cannot be told.
std::array<std::optional<int>, kResearchColumns> research_turns(const ResearchState& state, int player,
                                                                const ResearchBoxView& view, bool exact,
                                                                bool whole_numbers) {
    constexpr int kOffPoints = 0xAC;
    std::array<std::optional<int>, kResearchColumns> out{};
    if (player < 0 || player >= state.num_players) {
        return out;
    }
    const auto collected = static_cast<std::int32_t>(state.players.u32(player, kOffAccumulated));
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (view.slots[i].present) {
            out[i] = Research::expected_turns(collected, view.slots[i].next_cost, state.players.i16(player, kOffPoints),
                                              exact, 1'000'000, whole_numbers);
            if (out[i] && *out[i] < 0) {
                out[i].reset();
            }
        }
    }
    return out;
}

// Chance of each slot's project at the end of this turn, as the turn draws it.
std::array<std::optional<int>, kResearchColumns> research_chances(const ResearchState& state, int player,
                                                                  const ResearchBoxView& view, bool whole_numbers) {
    constexpr int kOffPoints = 0xAC;
    std::array<std::optional<int>, kResearchColumns> out{};
    if (player < 0 || player >= state.num_players) {
        return out;
    }
    const std::int64_t points = std::int64_t{static_cast<std::int32_t>(state.players.u32(player, kOffAccumulated))} +
                                state.players.i16(player, kOffPoints);
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (view.slots[i].present) {
            out[i] = Research::breakthrough_chance(points, view.slots[i].next_cost, whole_numbers);
        }
    }
    return out;
}

// The empire has no target, or its target field is researched already.
bool research_needs_choice(const ResearchState& state, int player) {
    if (player < 0 || player >= state.num_players) {
        return false;
    }
    constexpr int kTargetField = 0x321;
    constexpr int kFieldStates = 0xC4;  // + field: 3 = researched
    constexpr int kFieldDone = 3;
    const int target = state.players.u8(player, kTargetField);
    if (research_noted(state.players, player)) {  // a campaign can leave nothing to choose (#2502)
        constexpr int kOpen = 2;
        bool open = false;
        for (int f = 1; f < kResearchFields; ++f) {
            open = open || state.players.u8(player, kFieldStates + f) == kOpen;
        }
        if (!open) {
            return false;
        }
    }
    return target == 0 || state.players.u8(player, kFieldStates + target) == kFieldDone;
}

}  // namespace openmoo2::sim
