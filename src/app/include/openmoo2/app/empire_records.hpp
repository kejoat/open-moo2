// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The records of the people's empires (#2416, sim/empire_record.hpp, docs/design/empire-record.md) in the running game:
// what a turn adds, the lines of the save, and what the two own pages of the information screen show. Remake only.
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/ui/info_own_pages.hpp"

namespace openmoo2::app {

// One turn end. Made right before the turn runs: it asks the turn for its battles and losses and takes what the game
// looked like. A turn that fails adds nothing, because only done() reaches the session.
class RecordedTurn {
public:
    RecordedTurn(const Session& session, sim::TurnState& before);
    // After the turn, with the game as it is kept.
    void done(Session& session, const sim::TurnState& after);

private:
    struct Person {
        int empire = 0;
        int scrapped = 0;  // ships by order in this turn
    };
    std::vector<Person> people_{};
    std::shared_ptr<sim::EmpireRecords> records_{};  // null = a game that notes nothing (Classic)
};

// The lines of the save, and the counterpart after a load (session.sidecar).
[[nodiscard]] std::vector<std::string> empire_record_lines(const Session& session);
void restore_empire_records(Session& session);

// "Hard, large galaxy, average age ...": the settings of a new game for a page of our own, in the codes of the fonts.
[[nodiscard]] std::string new_game_words(const Session& session, const sim::NewGameSettings& settings);

// What the two pages show to the viewer now, with what has happened since the last turn end. Null in Classic.
[[nodiscard]] std::shared_ptr<const ui::OwnPages> own_info_pages(const Session& session, const sim::TurnState& now);

}  // namespace openmoo2::app
