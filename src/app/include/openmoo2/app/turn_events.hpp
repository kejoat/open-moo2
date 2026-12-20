// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The events of a turn for the viewer's empire (#293, #294, docs/design/message-log.md): one list of everything the
// windows after a turn tell, with kind, place and what would stop a run of turns. It is made from what those windows
// already use (the turn's news, the records of the turn summary, the reports the sim tells with `next_*`) and only
// reads: no rule, no random draw, no command, no change of the save, and what the viewer may not know never enters.
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/run_state.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"

namespace openmoo2::app {

// The galaxy the viewer sees (the map's data); nullopt when the save cannot be read.
[[nodiscard]] std::optional<sim::GalaxyView> session_galaxy_view(const Session& session);

struct CollectedEvent {
    TurnEvent event{};
    StopCause cause = StopCause::event;  // what it would stop a run as
    bool logged = true;                  // false: only a reason to stop (a question), not a message
};

struct CollectedTurn {
    std::vector<CollectedEvent> events{};
    // (owner, star) of the foreign fleets seen at the viewer's colonies now: the next turn tells which are new.
    std::vector<std::pair<std::uint8_t, std::uint16_t>> fleets_now{};
};

// The log entry of a story of the turn's news (called by collect_turn_reports with the text the window shows): its
// place is the viewer's colony, else the star, else another empire the story names.
[[nodiscard]] TurnEvent news_event(const Session& session, const sim::TurnState& state, const sim::StoryArgs& args,
                                   std::string_view text);

// Reads the state of `session.save` (after a turn, before its windows) and the session's pending reports. Changes
// nothing.
[[nodiscard]] CollectedTurn collect_turn_events(Session& session);

// Whether the player's settings make `cause` stop a run (the questions always do).
[[nodiscard]] bool stop_wanted(StopCause cause, const ComfortFeatures& settings) noexcept;

// After a turn: puts the events into the log (with the comfort `message_log` on) and the reasons that want the player
// into `session.run.pending`. Called by end_turn; reads the game only.
void record_turn_events(Session& session);

}  // namespace openmoo2::app
