// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a turn, an order or a new game takes from the player's data and puts into the game (#541). A file that cannot be
// read is an error that names it: the game never goes on with empty names or sizes. Every function that gives a text
// returns "" when all is well. A file the edition of the data never had is no error (the first versions of the game
// kept their texts in the program).
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::app {

// The archive an error message names ("TECHNAME.LBX"); "" = the error is about something else.
[[nodiscard]] std::string data_file_of(std::string_view error);

// Whether the error is about a file of the data that this edition should have: then the game must wait for the file.
[[nodiscard]] bool stops_the_game(const Session& session, std::string_view error);

// The names of ships, designs and monsters the rules write into the game.
[[nodiscard]] std::string fill_ship_texts(const Session& session, sim::TurnState& state);
// The list of ship names; the ships of the invaders and the prize ship are named from it too.
[[nodiscard]] std::string fill_ship_names(const Session& session, sim::TurnState& state);
// The nebulae's cells for the trip planner: whoever makes a turn state from a save and lets it plan, count or fly trips
// calls it first.
[[nodiscard]] std::string fill_nebulae(const Session& session, sim::TurnState& state);
// Width and frame count of the explosion pictures by kind (the player's own graphics): the explosion draws of a turn's
// battles depend on them (docs/re/tactical-ai.md section 9).
[[nodiscard]] std::string fill_effect_pictures(const Session& session, sim::TurnState& state);
// Whether everything the reports, the message log and the score take from the data can be read.
[[nodiscard]] std::string check_report_data(const Session& session);

// The shape "fits my window" means now (new_game.cpp). No number of empires = a random one.
[[nodiscard]] sim::GalaxyShape shape_of_window(const Session& session, std::uint8_t galaxy_size,
                                               std::optional<std::uint8_t> empires);

// Before the next try: looks whether the file the last notice was about has come back into the folder.
void look_for_missing_file(Session& session);

// What did not happen because of the file.
enum class DataStop : std::uint8_t { turn, order, question, start, end };
// Puts the notice for the player into the session (Session::data_notice) when the error is about a file of the data.
// True = it was about such a file.
bool tell_data_stop(Session& session, DataStop what, std::string_view error);
// The notice after a turn that ended with an error, whatever the reason. `ran` = the turn itself is through.
void tell_turn_failed(Session& session, std::string_view error, bool ran);
// A question of the game that cannot be shown stays open: the player is told, and TURN asks again.
// False = not because of a file of the data.
bool hold_question(Session& session, std::string_view error);
// The end of the game cannot be shown (#1146): the player is told why, whatever the reason, and TURN tries again.
void hold_end(Session& session, std::string_view error);

}  // namespace openmoo2::app
