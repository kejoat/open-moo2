// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the research screen shows (docs/re/research-screen.md): the view the change-research box draws from the research
// state of one player (the player record of research.hpp, loaded from a save by save::to_research_state). Read-only.
// The rules of research itself (turn step, completion, AI choice) are in research.hpp; this only reads the record.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/research_rules.hpp"

namespace openmoo2::sim {

// One line of a research box.
struct ResearchLine {
    std::uint16_t app = 0;     // the app id; 0 with `placeholder` for a field without a selectable app
    bool placeholder = false;  // the "nothing to pick" line
    bool bright = false;       // drawn in the target colours (see research-screen.md section 3)
};

// One of the eight slots of the box (screen position order).
struct ResearchSlot {
    bool present = false;     // false: the column has no researchable field, only its header is drawn
    std::uint8_t column = 0;  // 1..8
    std::uint8_t field = 0;
    bool repeatable = false;
    std::uint32_t repeat_number = 0;  // repeatable fields: the completion counter + 1 the box shows (Roman numeral)
    std::int32_t remaining = 0;       // research points still needed, never below 0
    std::int32_t cost = 0;            // the whole project, as the box shows it
    // What the project really costs: a repeatable field stands in the box with the price of one completion more.
    std::int32_t next_cost = 0;
    bool target = false;     // the slot's field is the current research target
    bool all_lines = false;  // the project gives every app: hover brackets on every line
    std::vector<ResearchLine> lines{};
};

// One line of a column's field list (the window a click on a slot's header opens).
enum class ResearchListState : std::uint8_t {
    closed = 1,  // a field out of reach, or an app of one
    open = 2,    // can be chosen now
    known = 3,   // the empire has the app; looks like `closed`
    target = 4,  // the current project
};
struct ResearchListEntry {
    std::uint16_t app = 0;
    ResearchListState state = ResearchListState::closed;
};
struct ResearchListGroup {
    std::uint8_t field = 0;
    bool repeatable = false;
    std::uint32_t repeat_number = 0;  // as ResearchSlot
    std::int32_t cost = 0;            // the whole project
    ResearchListState state = ResearchListState::closed;
    std::vector<ResearchListEntry> entries{};
};

// The data of the research box.
struct ResearchBoxView {
    std::array<ResearchSlot, kResearchColumns> slots{};
    std::array<std::uint8_t, kResearchColumns> columns{};  // the branch at every screen position
    std::array<std::vector<ResearchListGroup>, kResearchColumns> lists{};
};

// The fields that always give every app of the field (the special fields of the research rules).
[[nodiscard]] constexpr bool is_special_research_field(int field) noexcept {
    return field == 0x16 || field == 0x17 || field == 0x1C || field == 0x1D || field == 0x37 || field == 0x39;
}

// Whether field `field` counts as researched where the original asks for a closed field: the level that makes weapons
// smaller and the comparison of two empires' research. With opt.research.repeat_each_tech (`one_by_one`, #1692) an
// ordinary field stays open for the rest of its technologies `apps`; there it counts from the first known one on, which
// is when 1.31 closes it.
[[nodiscard]] bool field_counts(const RecordTable& players, int player, int field,
                                const std::array<std::int32_t, 4>& apps, bool one_by_one);

// What the next breakthrough of field `field` costs this player: the one place where the half price of a further
// technology is reckoned (ResearchRules::half_further, #1692), else ResearchRules::cost_of. The first known technology
// of an open field counts, wherever it came from. An odd price is rounded up.
[[nodiscard]] std::int64_t next_field_cost(const RecordTable& players, int player, int field,
                                           const ResearchRules& rules);

// Builds the box's list for player `player` of `state`. `box_mode` true = the box opened from the galaxy map (the
// current target is listed in its column); false = the advisor dialog (the current target field is skipped, unless it
// is a repeatable one). In both the completion counters count one higher, as the original bumps them meanwhile. The
// error names the player or chain that is wrong.
[[nodiscard]] Expected<ResearchBoxView, std::string> research_box_view(const ResearchState& state, int player,
                                                                       const ResearchRules& rules,
                                                                       bool box_mode = true);

// The field list of branch `column` (1..8) while the project is `target` (0 = none): every field of the branch's chain
// with something in it the empire knows, can research or will get, without the finished fields
// (docs/re/research-screen.md "Field list").
[[nodiscard]] Expected<std::vector<ResearchListGroup>, std::string> research_field_list(
    const ResearchState& state, int player, const ResearchRules& rules, std::int32_t column, int target);

// The expected turns of every project of the box at the player's present research, by the estimate the original shows
// for the running one (`exact`: fix.ui.research_turns); nullopt = an empty slot, or no research.
[[nodiscard]] std::array<std::optional<int>, kResearchColumns> research_turns(const ResearchState& state, int player,
                                                                              const ResearchBoxView& view,
                                                                              bool exact = false,
                                                                              bool whole_numbers = false);

// The chance in percent that a project is finished at the end of this turn when it is the running one then: the draw of
// `Research::check_breakthrough` at the empire's present research (#703); nullopt = an empty slot.
[[nodiscard]] std::array<std::optional<int>, kResearchColumns> research_chances(const ResearchState& state, int player,
                                                                                const ResearchBoxView& view,
                                                                                bool whole_numbers = false);

// True when the original asks the human for a research choice at the start of a turn: no research target, or the target
// field is already finished (docs/re/research.md 4.1, observed 2026-12-17: the question comes right after the first
// TURN of a new game, whose target is empty).
[[nodiscard]] bool research_needs_choice(const ResearchState& state, int player);

}  // namespace openmoo2::sim
