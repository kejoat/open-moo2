// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the program asks a rule switch at a screen or an order, one function each, so that a test turns the switch on as
// the Rules window does and asks the same question as the screen (#2317). Each is defined beside the place that asks.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/sim/race_description.hpp"

namespace openmoo2::app {

// fix.popup.freighter_box, fix.popup.colony_numbers: the two boxes say and do the right thing.
[[nodiscard]] bool freighter_box_fixed(const Session& session);
[[nodiscard]] bool colony_numbers_fixed(const Session& session);
// fix.ui.troop_numbers: the garrison box and the invasion show whole strengths.
[[nodiscard]] bool troop_numbers_whole(const Session& session);
// fix.ui.battle_report_names: monsters are named in the language of the game.
[[nodiscard]] bool battle_report_names_fixed(const Session& session);
// fix.ui.last_race_text: how the words of the last race are drawn on the race screen of a new game.
[[nodiscard]] sim::Halves last_race_halves(const Session& session);
// The switches of a new game that go into what it is built from.
void set_new_game_switches(const std::vector<std::string>& chosen, save::NewGameStateInput& in);
// fix.ui.no_transport_text: the H string the fleet panel shows when no marked ship is a transport.
[[nodiscard]] std::size_t no_transport_string(const Session& session);
// fix.ui.panel_after_order: the ship whose fleet the panel shows after an order.
[[nodiscard]] std::uint16_t shown_after_order(const Session& session, std::vector<std::uint16_t> fleet,
                                              std::optional<std::size_t> unmarked, std::size_t place);
// fix.fleets.settlers_together: one question for colony ships and outpost ships at one star.
[[nodiscard]] bool settlers_asked_together(const Session& session);
// fix.ui.list_put_back: whether colonists in the player's hand stay taken out when the colonies list is left, and
// whether the build screen counts its colony again when it opens (the second also asks fix.economy.job_memory).
[[nodiscard]] bool list_leaves_hand_behind(const Session& session);
[[nodiscard]] bool build_screen_counts_again(const Session& session);
// fix.events.monster_end_told: the news tell the end of every monster.
[[nodiscard]] bool every_monster_end_told(const Session& session);

}  // namespace openmoo2::app
