// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the fleets screen (issue #248) gets from the program: the view with its computed values, the orders as commands
// and the original's boxes.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/fleet_panel_view.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/fleets_screen.hpp"

namespace openmoo2::app {

// Shared with app.cpp, which defines them.
[[nodiscard]] std::optional<sim::MovePlan> plan_ships(const Session& session, const std::vector<std::uint16_t>& ships,
                                                      std::size_t star);

// The fleets screen's view of the session's game, with the ships' values.
[[nodiscard]] Expected<sim::FleetsView, std::string> fleets_view_of(Session& session);
// The hit points of the fleet panel's ships, for their damage bars, and the names of the hull classes.
void fill_panel_facts(Session& session, sim::FleetPanelView& view);
// What the fleets screen asks the game: its data, the orders and the boxes.
[[nodiscard]] ui::FleetsHooks fleets_hooks(Session& session);

// The window with all data of a ship of the viewer (issue #268), as the game is after `steps` of the leaders screen.
// `renamed` runs after the ship got a new name.
[[nodiscard]] ui::Transition open_ship_window(Session& session, std::uint16_t ship,
                                              const std::vector<sim::LeaderStep>& steps = {},
                                              std::function<void()> renamed = {});
// The same window for a ship of a running battle, for ui::TacticalRun::scan.
[[nodiscard]] std::function<ui::Transition(const sim::TacticalState& state, int ship)> battle_scan(Session& session);

// The name of a guardian or of a monster fleet by its owner number (8 and up), from the player's data.
[[nodiscard]] std::string monster_name(Session& session, int owner);

// An H string of the player's data.
[[nodiscard]] std::string h_text_of(Session& session, std::size_t number);

// The original's boxes over a screen: a green note (kind 0), a red warning (kind 3), a question. `answer` says what
// follows; a screen it pushes takes the question's place.
[[nodiscard]] ui::Transition note_box(Session& session, std::string text, render::Point shift = {});
[[nodiscard]] ui::Transition warning_box(Session& session, std::string text);
[[nodiscard]] ui::Transition question_box(Session& session, std::string text,
                                          std::function<ui::Transition(bool yes)> answer);

}  // namespace openmoo2::app
