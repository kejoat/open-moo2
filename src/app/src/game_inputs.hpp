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
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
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
// calls it first. A flight of a state for which nobody did is an error in the log and fails the app's tests.
[[nodiscard]] std::string fill_nebulae(const Session& session, sim::TurnState& state);
// The same for a game that is not the session's yet; `true_place`: its fix.galaxy.nebula_mark.
[[nodiscard]] std::string fill_nebulae_of(const Session& session, const save::SaveFile& game, bool true_place,
                                          sim::TurnState& state);
// Width and frame count of the explosion pictures by kind (the player's own graphics): the explosion draws of a turn's
// battles depend on them (docs/re/tactical-ai.md section 9).
[[nodiscard]] std::string fill_effect_pictures(const Session& session, sim::TurnState& state);
// Whether everything the reports, the message log and the score take from the data can be read.
[[nodiscard]] std::string check_report_data(const Session& session);

// The size of a galaxy with the rule tables of this session, for the windows that name its stars (new_game.cpp).
[[nodiscard]] sim::DimensionsOf dimensions_of(const Session& session);

// Before the next try: looks whether the file the last notice was about has come back into the folder.
void look_for_missing_file(Session& session);
// The same for a try that no click on the notice has come before, as at a console: the notice about that file goes, and
// comes again when it is still missing. Every other notice stays until somebody has read it.
void look_again_without_click(Session& session);

// What did not happen because of the file.
enum class DataStop : std::uint8_t { turn, order, question, research, start, end };
// Puts the notice for the player into the session (Session::data_notice) when the error is about a file of the data.
// True = it was about such a file.
bool tell_data_stop(Session& session, DataStop what, std::string_view error);
// A screen or a box that a click or a key asked for cannot be opened: the log says why, and in the Remake the player
// reads which file of the data it needed. Else the button would seem dead. The screen in front stays.
ui::Transition cannot_open(Session& session, std::string_view error);
// The notice after a turn that did not happen, whatever the reason.
void tell_turn_failed(Session& session, std::string_view error);
// Something failed after a turn that has happened (a file that cannot be written): the player reads it among the
// windows of that turn, which all come. With several people whoever sits down next, at the end of the game at once.
void tell_after_turn(Session& session, std::string_view error);
// A window that only tells something cannot be shown. It counts as read and the next one follows; the player hears once
// per turn and file which file of the data it needed.
void tell_lost_window(Session& session, std::string_view what, std::string_view error);
// A window inside a turn that was left out because it could not be shown: whom it spoke to (-1 = everybody) and why.
struct LeftOut {
    int empire = -1;
    std::string error{};
};
// The same for them, once the turn has happened. With several people each hears only of his own and of what was for
// everybody, when he sits down.
void tell_left_out(Session& session, const std::vector<LeftOut>& windows);
// The map after a turn cannot be shown. `ran`: the turn has happened (else it is the map of the unchanged game).
// `turn_button`: the map before still stands there and TURN tries again, else closing the notice does.
void tell_no_map(Session& session, std::string_view error, bool ran, bool turn_button);
// A question of the game that cannot be shown stays open: the player is told, and TURN asks again.
// False = not because of a file of the data.
bool hold_question(Session& session, std::string_view error, bool research = false);
// What a player can do about a file that cannot be read, as the start of a sentence (no full stop): an imported game
// can be imported again, a folder that no import made can only get the file back.
[[nodiscard]] std::string repair_advice(const Session& session);
// A replay stops because of an error (UTF-8, for its box): a file of the data is named, with what to do about it
// (#2171), any other error stays as it is.
[[nodiscard]] std::string replay_stop_text(Session& session, std::string_view error);
// The box's text about a colony without a project whose screen cannot be shown (#1803).
[[nodiscard]] std::string idle_colony_text(const Session& session, std::string_view colony, std::string_view file);
// The end of the game cannot be shown (#1146): the player is told why, whatever the reason, and TURN tries again.
void hold_end(Session& session, std::string_view error);

}  // namespace openmoo2::app
