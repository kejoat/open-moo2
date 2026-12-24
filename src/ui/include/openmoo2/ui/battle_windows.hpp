// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Remake: windows in the bare metal of the battle's bottom panel on a wide canvas (#468, docs/design/widescreen.md "The
// panel's windows"): the weapons with numbers, special systems, crew and waiting ships of the own side at the left of
// the buttons, systems, weapons and crew of the ship under the pointer at the right. Every window has its switch; those
// that fit are shown, first the one that was switched on last (#891). At 640 columns and in Classic there are none.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/core/comfort_features.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/design_rules.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/tactical_panel.hpp"
#include "openmoo2/ui/tactical_screen.hpp"

namespace openmoo2::ui {

// The first seven are those of kBattleWindows (core/comfort_features.hpp), in its order.
enum class BattleWindow : std::uint8_t {
    numbers,         // damage, volley and chance to hit beside the weapon list
    specials,        // the special systems, which else share the place of the weapons
    crew,            // attack, defence, evasion, marines
    ships_to_move,   // names of the ships that still have their turn
    target_systems,  // of the ship under the pointer: shields, armour, structure, defences, distance
    target_weapons,
    target_crew,
    target_portrait,  // its picture and bars, which else cover the own systems; only where room is left
};

// Which windows a canvas shows, and where.
struct BattleWindowPlaces {
    struct Place {
        BattleWindow what = BattleWindow::numbers;
        std::int32_t from = 0;  // first column of the canvas
        std::int32_t to = 0;    // behind the last one
        [[nodiscard]] std::int32_t width() const noexcept { return to - from; }
        friend bool operator==(const Place&, const Place&) = default;
    };
    std::vector<Place> windows{};

    // `on`: the switches in use (all off in Classic).
    [[nodiscard]] static BattleWindowPlaces for_width(std::int32_t canvas_width, const ComfortFeatures& on);
    [[nodiscard]] const Place* find(BattleWindow what) const noexcept;
    [[nodiscard]] bool has(BattleWindow what) const noexcept { return find(what) != nullptr; }
    // The window under a point of the canvas, in the original's rows of the panel.
    [[nodiscard]] const Place* at(render::Point point) const noexcept;
    // The own systems stay on the screen while the pointer is on a ship.
    [[nodiscard]] bool target_apart() const noexcept {
        return has(BattleWindow::target_systems) || has(BattleWindow::target_portrait);
    }
};

// What the settings add to the explanation of the switch `key` while a battle on a canvas of this width has no room for
// its window; nothing for a window that is shown, or would be as soon as it is switched on, and for every other key.
[[nodiscard]] std::optional<Bilingual> battle_window_note(std::string_view key, std::int32_t canvas_width,
                                                          const ComfortFeatures& on);

inline constexpr std::size_t kBattleWindowRows = 8;

// A cloaked ship of another side than the viewer's: nothing new is told about it (#470).
[[nodiscard]] bool battle_ship_cloaked(const sim::TacticalState& state, int ship, int viewer);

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

// Everything the windows are drawn from.
struct BattleWindowScene {
    const BattleWindowPlaces& places;
    const TacticalArt& map;
    const TacticalPanelArt& art;
    const sim::TacticalState& state;
    const sim::CombatRules& rules;
    const sim::DesignRules* design = nullptr;
    const sim::TacticalBattle* battle = nullptr;    // for distances and numbers; null before it has begun
    const sim::TacticalBattle* pointing = nullptr;  // lights the weapons that reach the target, as in the panel's list
    int shown = -1;                                 // the ship of the panel
    bool weapons = true;                            // the panel's list is the one of the weapons
    TacticalTarget target{};
    int viewer = -1;
    Language language = Language::english;
    std::size_t first_waiting = 0;  // of the list of ships: the first line shown
};
void draw_battle_windows(Surface& surface, const BattleWindowScene& scene, const TacticalPortrait& portrait);
// The numbers' window without its texts (the original empties the list for a moment, too).
void clear_battle_numbers(Surface& surface, const BattleWindowPlaces& places);

// The list of ships: the last line tells how many more there are when they do not fit.
[[nodiscard]] std::size_t battle_waiting_lines(std::size_t ships, std::size_t first) noexcept;
[[nodiscard]] std::size_t battle_waiting_scrolled(std::size_t ships, std::size_t first, std::int32_t rows) noexcept;
// The line under a point of the panel, none above or below the lines.
[[nodiscard]] std::optional<std::size_t> battle_window_row(render::Point point) noexcept;

// The help of the lines that stand in the windows: technologies of the weapon list go on into the numbers, those of the
// special systems belong to their window. `down`: rows the panel stands lower than in the original.
void add_battle_window_help(ScreenHelp& help, const BattleWindowPlaces& places,
                            const std::vector<std::int16_t>& weapon_technologies,
                            const std::vector<std::int16_t>& special_technologies, std::int32_t down = 0);

}  // namespace openmoo2::ui
