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
// fix.ui.no_last_race_button_multiplayer: several people get no button for the last race.
[[nodiscard]] bool last_race_hidden_for_several(const Session& session);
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
// fix.ui.panel_place, race_traits_all, message_to_colony, planets_both_ships, planets_send_choice: the fleet panel's
// place, all traits on the information screen, a message leads to its colony, the planets list's two kinds and its
// choice.
[[nodiscard]] bool panel_place_fixed(const Session& session);
[[nodiscard]] bool traits_all_fixed(const Session& session);
[[nodiscard]] bool message_to_colony_fixed(const Session& session);
[[nodiscard]] bool planets_both_ships_fixed(const Session& session);
[[nodiscard]] bool send_choice_fixed(const Session& session);
// fix.ui.unexplored_star_name: no name of a star the player does not know.
[[nodiscard]] bool unexplored_names_hidden(const Session& session);
// fix.ui.refused_boarding_list, captured_label, system_question_side, trip_report: the battle's box of a refused
// boarding, the label of a scanned ship, the side of a question about a system, the report of a colonists' trip.
[[nodiscard]] bool boarding_list_fixed(const Session& session);
[[nodiscard]] bool captured_label_fixed(const Session& session);
[[nodiscard]] bool system_question_side_fixed(const Session& session);
[[nodiscard]] bool trip_report_fixed(const Session& session);
// fix.events.monster_end_told: the news tell the end of every monster.
[[nodiscard]] bool every_monster_end_told(const Session& session);
// fix.leaders.discovery_first: after a turn a hero found at a star joins before the offer of a leader is asked.
[[nodiscard]] bool heroes_join_first(const Session& session);
// fix.ui.race_selection_custom_button, chosen for a new game: the custom button of the race selection keeps its label.
[[nodiscard]] bool custom_button_keeps_label(const Session& session);
// fix.ui.right_button_after_load: whether the right button turns a ship in a battle of the turn (in Classic only after
// a map was opened, or with the repair).
[[nodiscard]] bool turn_battle_right_button(const Session& session);
// opt.research.keep_surplus: what the encyclopedia says a breakthrough takes of the collected points.
[[nodiscard]] bool surplus_kept(const Session& session);
// opt.colony.repeat_settlement_base: whether the notice about a full colony table says that the build list at this star
// waits with its settlement base.
[[nodiscard]] bool list_waits_with_base(const Session& session, std::uint8_t star);

}  // namespace openmoo2::app
