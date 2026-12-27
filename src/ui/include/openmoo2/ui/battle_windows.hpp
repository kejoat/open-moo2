// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Remake: what the tiles of a battle's bottom panel tell beside the original's own lists (#468, #1015): the numbers of
// the weapons, the rows of crew and systems, the ships that still have their turn. Drawn by battle_tiles_view.hpp.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// A cloaked ship of another side than the viewer's: nothing new is told about it (#470).
[[nodiscard]] bool battle_ship_cloaked(const sim::TacticalState& state, int ship, int viewer);
// The panel in the turn of such a ship, with `battle_hide_cloaked` (#1154): nothing of the ship, only that it is
// hidden. False when `shown` is none: of the panel only the target of fighters that fly home to a hidden ship changes
// (#1635).
bool hide_battle_turn(TacticalPanel& panel, const sim::TacticalState& state, int shown, int viewer, Language language);

// The numbers of one line of the weapon list; "-" = nothing to tell.
struct BattleNumbers {
    int row = 0;
    std::string each{};    // damage of one shot at the target's distance, before its shields
    std::string volley{};  // of everything the slot would fire now
    std::string chance{};  // to hit; beams only, and only at a target the slot reaches
    friend bool operator==(const BattleNumbers&, const BattleNumbers&) = default;
};
[[nodiscard]] std::vector<BattleNumbers> battle_numbers(const sim::TacticalState& state,
                                                        const sim::TacticalBattle& battle,
                                                        const sim::CombatRules& rules, int ship, TacticalTarget target);
// "12" or "10-20"; `brief`: thousands as "k".
[[nodiscard]] std::string battle_range_text(std::int64_t low, std::int64_t high, bool brief = false);

// The ships of the viewer that still have their turn, in the order in which they come; the current one is left out.
[[nodiscard]] std::vector<int> battle_ships_to_move(const sim::TacticalState& state, int viewer);

// A label and its value, each in a long and a short form (UTF-8).
struct BattleRow {
    std::string label{};
    std::string brief_label{};
    std::string value{};
    std::string brief_value{};
    friend bool operator==(const BattleRow&, const BattleRow&) = default;
};
// Shields towards the current ship, armour, structure, defences and distance.
[[nodiscard]] std::vector<BattleRow> battle_system_rows(const sim::TacticalState& state,
                                                        const sim::TacticalBattle* battle,
                                                        const sim::CombatRules& rules, const sim::DesignRules* design,
                                                        int ship, Language language);
[[nodiscard]] std::vector<BattleRow> battle_crew_rows(const sim::TacticalState& state, int ship, Language language);

// The line under a point of the panel, none above or below the lines.
[[nodiscard]] std::optional<std::size_t> battle_window_row(render::Point point) noexcept;

}  // namespace openmoo2::ui
