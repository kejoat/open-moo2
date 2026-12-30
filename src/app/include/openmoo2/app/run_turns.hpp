// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// "Run turns" (#294) and the window of the message log (#293), docs/design/message-log.md. Remake only; both only read
// what the windows after a turn use and press the TURN button as the player would: no rule, no random draw.
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// How many human empires play (control byte 100, not eliminated). A run needs exactly one.
[[nodiscard]] int human_empires(const Session& session);

// The key: starts a run and shows the box that ends the turns one after the other. Without a run (the comfort is off,
// more than one human, the game is over) a stay, and a note for the player.
[[nodiscard]] ui::Transition start_run(Session& session, ui::GalaxyMapScreen& map);

// The same for the campaign editor's test game (#1638): `turns` turns, stopped only by what needs an answer.
[[nodiscard]] ui::Transition start_test_run(Session& session, ui::GalaxyMapScreen& map, int turns);

// Called when a turn has ended, before the map is made: decides whether the run goes on. With nothing that wants the
// player (the turn's `session.run.pending` against the settings) the windows of the turn are read as a click on each of
// them would do, and true comes back; otherwise the run ends with a note and the windows open as after a single turn.
// `turn_ok` false: the turn failed (ends the run).
[[nodiscard]] bool run_after_turn(Session& session, bool turn_ok);
// The reason a run's note names among the wanted stops: a question first, else the first one with a text, else the
// first (the turn summary has no text of its own). Null when nothing stops.
[[nodiscard]] const PendingStop* main_stop(const std::vector<PendingStop>& pending, const ComfortFeatures& settings);
// The map of a run that goes on shows the box and presses TURN again.
void arm_run_turns(Session& session, ui::Screen& map);
// The map `top` between two turns of a run: the box has closed for the turn and is not back yet. No picture is shown
// then, so the one with the box stays; else the box would go on and off with every turn, many times a second (#2449).
[[nodiscard]] bool between_run_turns(const Session& session, const ui::Screen* top);
// Ends the run with a note (the turn stopped for a battle, a question was asked, ...).
void stop_run(Session& session, std::string_view what, std::string_view english, std::string_view german);

// The messages that window lists, newest first: the names as they are shown and the places a click leads to, both now.
[[nodiscard]] std::vector<TurnEvent> listed_messages(Session& session);
// The message log window over the map (nothing without a map or data, with a note).
[[nodiscard]] ui::Transition open_message_log(Session& session, ui::GalaxyMapScreen& map);

}  // namespace openmoo2::app
