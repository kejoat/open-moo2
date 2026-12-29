// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Internal: what the two sides of the door (door.hpp) need of the seats (hotseat.cpp) and of the marks of the screens.
#include <cstdint>
#include <optional>
#include <string>

#include "openmoo2/app/door.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The human `empire` of another computer sits down at the session that holds the game: everything take_seat() changes
// in the game, without his map and without what his own program does (ships that explore, waiting build items, his
// log). Returns what he has to be told, with the numbers of the game.
[[nodiscard]] Expected<SeatNews, std::string> sit_for_far_person(Session& session, std::uint16_t empire);
// Nobody sits at the computer any more: the last one's view goes into his drawer.
void leave_computer(Session& session);

// TURN after the line broke in front of a window that waits: he sits down anew, and the windows come again on a new
// map. Without an answer he is told so and stays; is it somebody else's turn by now, his seat is over.
[[nodiscard]] ui::Transition sit_down_again(Session& session, const std::string& name);

// Marks of the screens that had no function of their own (settings_effects.cpp, turn_reports.cpp, home_star.cpp): the
// colony that opens for a click on the star, the turn summary was shown, the new name of the viewer's home star (false:
// he has none, or it is no name).
[[nodiscard]] std::optional<std::uint16_t> colony_of_star(Session& session, std::size_t star);
void note_summary_shown(Session& session);
[[nodiscard]] bool name_home_star(Session& session, const std::string& name);

}  // namespace openmoo2::app
