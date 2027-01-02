// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The lines the battle step of a turn leaves in the message log (#293): what its windows told is gone after a click.
#include <string>

#include "battle_questions.hpp"

namespace openmoo2::app {

// One line each for an attack on a human, a battle's report, a bombing and an invasion; other questions leave none.
// Own sentences; `place` is the name the window prints. With several humans at one computer the line goes into the logs
// of the humans who took part (an attack: the one who is attacked), never into another one's.
// `once`: not when the same line of this turn stands there already.
void log_battle(Session& session, const BattleQuestion& q, const save::SaveFile& game, const std::string& place,
                bool once = false);

// The words a battle's report begins with in the language of the program; the name of the place follows.
[[nodiscard]] std::string battle_report_start(const Session& session);

// The counts of a battle as the report and the log tell them: where the attacking guardian holds out to the last round
// nobody has won, as the records count it (#3045). Classic keeps the original's words: the defender has won.
[[nodiscard]] sim::CombatSummary told_summary(const Session& session, const sim::EconomyState& tables,
                                              sim::CombatSummary summary);

// The same report without a window, once the turn has settled the losses of a battle played on screen.
// `unseen`: ships of the attacker that were lost before the defender saw the battle; the defender is not told of them.
// `fought` false: there was no battle behind the mines, so only the owner of those ships gets a line.
void log_tactical_battle(Session& session, sim::EconomyState& tables, const sim::CombatState& combat, int star,
                         int result, int unseen = 0, bool once = false, bool fought = true);
// A calculated battle without a report window here, including one that could not be finished by hand.
void log_computed_battle(Session& session, sim::EconomyState& tables, const sim::CombatSummary& summary,
                         bool once = false);

// A human's own bombing, when its popup (kind `bombing`) is answered: the hits have fallen by then, and the record says
// whether the colony is gone. The same line as for a bombing by anybody else, for the attacker and a bombed human; none
// when the popup was left before the first hit.
void log_human_bombing(Session& session, const BattleQuestion& q, const save::SaveFile& game, const std::string& place);

// The turn that has left its lines does not count after all (a saved battle that cannot go on, a missing file): its
// battles have not happened, so the logs of everybody at this computer lose them.
void forget_battle_lines(Session& session);

// Where the question's battle is: the colony slot and the star, -1 = none.
struct BattlePlace {
    int colony = -1;
    int star = -1;
};
[[nodiscard]] BattlePlace battle_place_of(const BattleQuestion& q);
// True for the questions that leave a line.
[[nodiscard]] bool leaves_log_line(const BattleQuestion& q) noexcept;

}  // namespace openmoo2::app
