// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The events of a turn for the viewer's empire (#293, #294, docs/design/message-log.md): one list of everything the
// windows after a turn tell, with kind, place and what would stop a run of turns. It is made from what those windows
// already use (the turn's news, the records of the turn summary, the reports the sim tells with `next_*`) and only
// reads: no rule, no random draw, no command, no change of the save, and what the viewer may not know never enters.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/run_state.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_message.hpp"
#include "openmoo2/sim/turn_reports.hpp"

namespace openmoo2::app {

// How many messages a log with `has` of them may hold: the player's number. With the log switched off (always in
// Classic) nobody has chosen one, so nothing that the save brought is lost (#989).
[[nodiscard]] std::size_t message_limit(const Session& session, std::size_t has) noexcept;
// What the window of the log shows, newest first. A limit counts from the moment it is chosen, while the log itself is
// cut with the next turn (a larger limit chosen before then still has everything).
[[nodiscard]] std::vector<TurnEvent> logged_messages(const Session& session);

// The galaxy the viewer sees (the map's data); nullopt when the save cannot be read.
[[nodiscard]] std::optional<sim::GalaxyView> session_galaxy_view(const Session& session);

// One event of a turn, for the message log and for runs of turns.
struct CollectedEvent {
    TurnEvent event{};
    StopCause cause = StopCause::event;  // what it would stop a run as
    bool logged = true;                  // false: only a reason to stop (a question), not a message
};

// What the events of a turn came to.
struct CollectedTurn {
    std::vector<CollectedEvent> events{};
    // (owner, star) of the foreign fleets seen at the viewer's colonies now: the next turn tells which are new.
    std::vector<std::pair<std::uint8_t, std::uint16_t>> fleets_now{};
};

// The log entry of a story of the turn's news (called by collect_turn_reports with the text the window shows): its
// place is the viewer's colony, else the star, else another empire the story names.
[[nodiscard]] TurnEvent news_event(const Session& session, const sim::TurnState& state, const sim::StoryArgs& args,
                                   std::string_view text);

// Whether the player may know the place of a message now: a star is known when it is explored or its name shows on the
// map (also for the lore officer or an all-seeing empire), a colony when it is the viewer's own. Checked when a message
// is recorded and again at every click, so a place stored in a save is checked as well. A fleet and an empire are
// resolved by the screens that show them, which only show what the viewer sees.
[[nodiscard]] bool event_place_known(const Session& session, const sim::GalaxyView& view, const TurnEvent& event);

// Notes at a message about a colony or a fleet what stays of its place (#1144): the planet, or the star and the owner.
void anchor_place(const Session& session, TurnEvent& event);
// The same with the viewer's view of the game as it is now (null: there is none), for many messages at once (#2096).
void anchor_place(const Session& session, const sim::GalaxyView* view, TurnEvent& event);
// Where a message leads now: its colony as long as the viewer has one on that planet, its fleet as long as the viewer
// sees it at (or on its way to) that star; else the star. A message without an anchor stays as it is.
[[nodiscard]] TurnEvent place_now(const Session& session, const sim::GalaxyView& view, TurnEvent event);
// The same for a line in the window of the log: without a place when a click would lead nowhere (in an older save a
// lost colony or a fleet that is gone; a star the viewer does not know), so that no line offers a way it does not have.
[[nodiscard]] TurnEvent reachable_place(const Session& session, const sim::GalaxyView& view, const TurnEvent& event);

// Takes the foreign fleets at the viewer's colonies as known (a game was loaded or a human sat down): the next turn
// tells only the fleets that are new after that.
void note_known_fleets(Session& session);
// The same list for another human at this computer (MessageLog::seen_fleets of his log).
[[nodiscard]] std::vector<std::pair<std::uint8_t, std::uint16_t>> known_fleets(Session& session, std::uint16_t empire);

// Reads the state of `session.save` (after a turn, before its windows) and the session's pending reports. Changes
// nothing.
[[nodiscard]] CollectedTurn collect_turn_events(Session& session);

// What a record of the turn summary stops a run as, whether the summary opens or not; `none` = it only tells.
[[nodiscard]] StopCause record_cause(const sim::Message& record) noexcept;

// During a run of turns: remembers the stars where a ship of the viewer that was under way in `before` is in orbit now.
// The report of the original tells the first arrival at a star only. Called by end_turn before the program gives orders
// of its own.
void note_arrivals(Session& session, const save::SaveFile& before);

// Whether the player's settings make `cause` stop a run (the questions always do).
[[nodiscard]] bool stop_wanted(StopCause cause, const ComfortFeatures& settings) noexcept;

// After a turn: puts the events into the log (with the comfort `message_log` on) and the reasons that want the player
// into `session.run.pending`. Called by end_turn; reads the game only.
void record_turn_events(Session& session);
// One line in the message list: the automatic save went to the second place (kClosedSaveName).
void tell_second_place(Session& session);
// The same, once, when the recording for the replay has become too large for a save (ReplayRecorder::outgrown, #1954).
// Called after a turn and after a load. With "Record the game" off, or several people, nothing is said for now.
void tell_replay_too_large(Session& session);
// The same for a human of a hot seat who looks at the reports of the turn for the first time: his log gets what the
// reports tell him (#293). Called by take_seat once the session shows his game.
void record_seat_events(Session& session);

// Takes a message out of the lines the log had before (`event_to_line` without a place); false when it is not among
// them. A long one is known by all its parts, or by the one cut line of a version before (#1843).
[[nodiscard]] bool take_known_line(std::vector<std::string>& known, const TurnEvent& event);

}  // namespace openmoo2::app
