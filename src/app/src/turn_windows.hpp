// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows after a turn that show the game's state (docs/re/turn-reports.md section 1, issue #257). Each function
// returns the window that waits, or nothing; the map asks them in the original's order (turn_prompt in app.cpp) until
// none is left. Reading a window is a command (sim::ReadReport), sent when the window opens.
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/ui/arrival_report_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Marks one report read; false when the game refused. The orders given before can still be taken back (#1229): the
// mark joins the last of them and is made again after it. Every mark of a window goes through here.
bool mark_report_read(Session& session, sim::ReadReport::Kind kind, std::uint8_t number = 0, std::uint8_t wordings = 0);

// The scientist's sentence about a breakthrough in a field that is still open (#1692), in the game's letters. `field`
// is the field's name as the player's data has it.
[[nodiscard]] std::string open_field_sentence(std::string_view field, bool german);

// Checks 3 and 4: the scene of a finished research field and the choice of the next one.
[[nodiscard]] std::optional<ui::Transition> research_window(Session& session);
// Check 5: the empire has technology #62 and chooses race picks again (race_picks_window.cpp, issue #261).
[[nodiscard]] std::optional<ui::Transition> race_picks_window(Session& session);
// Check 8: the report of a star where a ship arrived first.
// `leaders_only`: the next report about a leader found there (fix.leaders.discovery_first).
[[nodiscard]] std::optional<ui::Transition> arrival_window(Session& session, bool leaders_only = false);
// The same report told by the choice of a planet, which opens for that star before: reads it, so that it does not come
// again, and gives what lies over the choice at first: the box of a find or the notice about a leader (#1753).
struct ArrivalFind {
    std::shared_ptr<const ui::FindBoxArt> box{};
    std::unique_ptr<ui::Screen> leader{};
};
[[nodiscard]] ArrivalFind read_arrival_at(Session& session, std::uint16_t star);
// Check 9: a leader of the empire has reached a new level.
[[nodiscard]] std::optional<ui::Transition> leader_window(Session& session);
// Check 10: what the spies did (a theft of the empire's own spy is a scene of the laboratory).
[[nodiscard]] std::optional<ui::Transition> spy_window(Session& session);
// Check 11: the ambassador of another empire says something.
[[nodiscard]] std::optional<ui::Transition> message_window(Session& session);
// For a person at another computer, whose window cannot do it: the game with the terms of the messages that wait for
// the viewer as they will be paid (#2135). Only what he is shown: the game itself stays as it is, and so does its
// recording. A message that nothing is left of is read, as the window at one computer does.
[[nodiscard]] std::shared_ptr<const save::SaveFile> with_settled_terms(Session& session);

inline constexpr int kExchangeRequest = 0x65;  // the empire wants a technology and offers a choice of others
// That choice. A copy at another computer lacks what decides (the price the empire has in mind, what the others know),
// so there the computer that decides is asked (#2292); nullopt = no answer came.
[[nodiscard]] std::optional<std::vector<std::uint16_t>> techs_to_choose(Session& session, sim::TurnState& state,
                                                                        int empire);
// The computer that decides did not say it: the player reads so, and the windows wait for TURN.
void tell_no_answer(Session& session);

// Gives the scene of an empire the date its words may name: an audience, too, when it agrees to peace.
void add_message_date(const Session& session, std::int64_t stardate, sim::AudienceView& view);
// ... and the English "a" or "an" before the names of the two races (#2662).
void add_articles(const Session& session, sim::AudienceView& view);
// Check 13: the colony screen of a colony with nothing to build.
[[nodiscard]] std::optional<ui::Transition> idle_colony_window(Session& session);

// Check 14: the colony screen of a colony with conquered people nobody has decided about.
[[nodiscard]] std::optional<ui::Transition> conquered_window(Session& session);

// The sentence of the window of check 9 (rank and name of the leader, then the player's own text), for the message
// log; empty when the texts cannot be read; its pictures are not needed (#575).
[[nodiscard]] std::string leader_level_sentence(Session& session, std::uint8_t leader);

// An order took the copy of a person at another computer from `before` to `after` (door_far.cpp): when it counted his
// new ships while a window after the turn is open, the map's panel shows them after the last window, as at one
// computer.
void count_new_ships(Session& session, const save::SaveFile& before, const save::SaveFile& after);

// True while the reports of the viewer's turn are not through (save 0x31FC8) or a research field has to be chosen.
[[nodiscard]] bool turn_windows_wait(const Session& session);
// Whether the choice of the next research field is among them.
[[nodiscard]] bool research_choice_waits(const Session& session);
// Whether TURN has to ask first: the player took back an answer he gave after the last turn, the next research field
// (#1229) or the fate of conquered people (#2255), and has given no other since.
[[nodiscard]] bool answer_taken_back(const Session& session);
// The same for the conquered people alone.
[[nodiscard]] bool conquered_answer_taken_back(const Session& session);
// On the map, after an order: he has given that answer again on another screen, so the reports are read as after the
// windows. Nothing when he took none back or a question still waits.
void close_answered_reports(Session& session);
// Nothing is left to show: the reports of this turn are through.
void finish_turn_windows(Session& session);
// Notes what the viewer's new ships have changed between two states of the empires, for the map's panel under the
// windows (Session::new_ships_unread), and which of them have left; `finish_turn_windows` forgets it.
struct ShipsAndEmpires {
    const sim::RecordTable& players;
    const sim::RecordTable& ships;
};
void hold_new_ships(Session& session, const ShipsAndEmpires& before, const ShipsAndEmpires& after);
// The new ships of the viewer that `after` sends on to another star and `before` had in orbit.
[[nodiscard]] std::vector<Session::NewShipsCount::Leaving> new_ships_leaving(int viewer, const sim::RecordTable& before,
                                                                             const sim::RecordTable& after);
// The slot of a ship of a fleet as the map shows it, by which the fleet is found again when the new ships show at their
// new place: one that stays, if there is one.
[[nodiscard]] std::optional<std::uint16_t> ship_of_shown_fleet(const Session& session, const sim::FleetSight& fleet);
// The new ships that have left show at their new place from now on; the map looks at the game again.
void show_ships_leaving(Session& session);
// Classic: what the map keeps showing behind the windows of the turn that `hooks` plays (Session::NewShipsCount::map).
// The hooks fill it; its owners are those of TurnReport::marks_before_reports. Null where nothing is held: in the
// Remake and with several people at one computer.
[[nodiscard]] std::shared_ptr<sim::HeldMap> watch_held_map(const Session& session, sim::TurnHooks& hooks);
// From here on the map shows owners and fleets as they are, also behind the windows still to come.
void release_held_map(Session& session);
// How the map looks at the game: session_view_options() and, behind the windows of a turn, what is held.
[[nodiscard]] sim::ViewOptions map_view_options(const Session& session);
// The game as the map shows it: under the windows of a turn the ships it completed are still in orbit (#1082).
[[nodiscard]] Expected<sim::GameState, save::SaveError> map_game_state(const Session& session,
                                                                       const save::SaveFile& game,
                                                                       std::string_view name);

}  // namespace openmoo2::app
