// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The TURN button with tactical battles (issue #187 part 5). The turn runs on a worker thread and pauses when step 25
// has set up a tactical battle with a human side (Tactical Combat on): the tactical screen shows the battle, the human
// presses AUTO, the C++ computer player fights it round by round, and the end state goes back to the turn, which writes
// the result into the campaign tables and goes on. The other questions of the battle step and the galactic council
// (step 46, #481) pause the turn in the same way, so the player answers at the moment at which the original asks. A
// turn without a pause ends before the button's handler returns.
//
// While the turn waits the game can be saved (#439, docs/design/battle-save.md): Session::turn writes down every answer
// and every move of a battle, and the turn of a loaded game plays them again and goes on from there.
//
// When a file of the player's data is missing for a battle or a question, the turn is given up and the game stays as it
// was (#541). Nothing of its record stays, except when the turn came from a save: then it is kept (TurnRecord::kept),
// every save holds it again, and TURN goes on with it.
#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/tactical_rules.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// A turn that takes longer than this gets a sign (#2121, Remake); from then on the system hears of the program so
// often.
inline constexpr std::chrono::milliseconds kBusySignAfter{500};
inline constexpr std::chrono::milliseconds kBusyStep{50};
// Whether the turn that starts now writes the original's automatic save first (app.cpp, end_turn).
[[nodiscard]] bool saves_before_turn(const Session& session);

// The TURN button: ends the turn and returns the next galaxy map, or, when the turn pauses, a screen that shows the
// turn's battles and questions one after the other and then the next map.
// The end-of-game screens (clips, score screens, hall of fame); `finish` runs after the last one (app.cpp).
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_end_of_game(
    Session& session, std::function<ui::Transition()> finish);
[[nodiscard]] ui::Transition turn_button(Session& session, const std::string& name);
// The same as a screen that runs the turn when it opens: a loaded game in which every human is done, or one that was
// saved in the middle of its turn (Session::turn).
[[nodiscard]] std::unique_ptr<ui::Screen> turn_screen(Session& session, const std::string& name);
// Begins the thread of a turn and waits for it, without a game: only for --test-crash-in turn.
void begin_turn_for_test(Session& session);
// Behind the windows of the turn Classic draws no line of a fleet under way, as the original (#1780): on every new map
// after a turn whose windows are armed. Only when windows wait, since it is their prompt that brings the lines back
// (turn_prompt).
void hide_lines_behind_windows(const Session& session, ui::Screen& map);

}  // namespace openmoo2::app
