// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The reports after a turn end (docs/re/turn-reports.md, issue #225): the news of the random events and the messages of
// the turn summary, built from the turn's state with the texts of the player's own data and shown as notice boxes.
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// Fills `session.pending_reports` for `session.viewer` from the state a finished turn left (before the state is written
// back: the news draws from the generator like the original's screens do). Missing texts are logged, the item is left
// out.
void collect_turn_reports(Session& session, sim::TurnState& state);

// The next pending report as a notice box over the map, or a stay when none is left (the caller arms the map's prompt
// again so the next one follows when the box closes).
ui::Transition next_turn_report(Session& session);

// Text of a story with its placeholder codes filled (exposed for tests): `fields` = the slot's values.
struct StoryValues {
    std::string viewer_word{};   // "your"
    std::string third_word{};    // "the"
    std::string subject_race{};  // race of the subject
    std::string second_race{};   // race of the second empire
    bool subject_is_viewer = false;
    bool second_is_viewer = false;
    std::string colony{};  // colony or planet name
    std::string star{};
    int count1 = 0;
    int count2 = 0;
};
[[nodiscard]] std::string expand_story(std::string_view text, const StoryValues& v);

}  // namespace openmoo2::app
