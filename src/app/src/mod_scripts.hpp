// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scripts of mods in the program (#2801, docs/design/scripting.md section 12; Remake only): what a new game begins
// with, the end of a turn, the save, the question before a loaded game, and what the player is told. What a script asks
// and orders is mods/script.hpp. For now they run only in a game with one person (#2803).
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/mods/window.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// What a text for the player is called in both languages, UTF-8: English, German (Session::rules_notice).
using BothTexts = std::array<std::string, 2>;

// ---- a new game ----

// Before its first turn: `turn_start` of turn 1. `game` changes when a script has ordered something. `alone` = one
// person plays it; else the scripts do not count, and that is said. An error means that the game cannot begin.
struct NewModScripts {
    std::shared_ptr<const mods::GameScripts> scripts{};  // null = the game has none
    std::vector<std::string> journal{};
    // What they told at the start, each a box of its own (Session::pending_reports), so that a save holds it.
    std::vector<std::string> reports{};
    BothTexts told{};  // that they do not count
};
[[nodiscard]] Expected<NewModScripts, std::string> begin_mod_scripts(const Session& session, save::SaveFile& game,
                                                                     bool alone);

// ---- the end of a turn ----

// Behind a finished turn that has not ended the game: worked out on a copy. Null of a game without a running script.
struct ModScriptsTurn {
    std::shared_ptr<const mods::GameScripts> after{};
    mods::ScriptsStep step{};
    std::string refusal{};  // why the turn must not count, in the player's language; empty = it does
};
[[nodiscard]] std::optional<ModScriptsTurn> mod_scripts_turn(Session& session, sim::TurnState& state,
                                                             const sim::TurnRules& rules);
// The turn counts: its scripts, the journal of its orders and the reports for the player.
void store_mod_scripts_turn(Session& session, ModScriptsTurn turn);

// ---- a question to the player (act.ask, #2845) ----

// Whether a script waits for an answer of the person at the computer: not in a game whose scripts do not run now.
[[nodiscard]] bool mod_asks(const Session& session) noexcept;
// Every question that waits, as an order is checked against it (sim::AnswerMod).
[[nodiscard]] std::vector<sim::ModQuestion> mod_questions(const Session& session);
// The order AnswerMod: the question gets its answer, the journal and the recording the order. It cannot be taken back,
// and the game stays as it is.
[[nodiscard]] sim::CommandResult give_mod_answer(Session& session, const sim::Command& command);
// The first question that waits as the box shows it, UTF-8, in the player's language.
struct ModQuestionText {
    std::string title{};  // who asks: of the program
    std::string text{};
    std::vector<std::string> answers{};
    std::size_t closed = 0;  // the answer that counts when he closes the box
    std::string closing{};   // says so, in the program's words, below the answers
    std::string way_out{};   // how he gets rid of the script: his key; "" when he has none for it
};
[[nodiscard]] std::optional<ModQuestionText> mod_question_text(const Session& session);
// Its box. Closing it is an answer, too. Where no box can be shown that answer counts at once.
[[nodiscard]] ui::Transition mod_question_box(Session& session);

// ---- save and load ----

void write_mod_scripts(const Session& session, save::Sidecar& sidecar);
// Takes them out of the sidecar of a loaded game. `told` = what the player has to know about them.
struct LoadedModScripts {
    std::shared_ptr<const mods::GameScripts> scripts{};
    BothTexts told{};
};
[[nodiscard]] LoadedModScripts take_mod_scripts(const Session& session, save::Sidecar& sidecar);
// Whether the game has a running script that the player has neither allowed nor declined: the question is not answered
// yet. No turn ends before it is (app::end_turn), whatever way led there, or the script would have missed a turn.
[[nodiscard]] bool mod_question_waits(const Session& session);
// Why the turn does not end then, in the player's language (UTF-8).
[[nodiscard]] std::string mod_question_waits_text(const Session& session);
// The first screen of a loaded game. When it was begun with scripts that the player does not know yet, the question
// comes first; after a no the game goes on without them.
[[nodiscard]] std::unique_ptr<ui::Screen> behind_mod_question(Session& session, std::unique_ptr<ui::Screen> first);

// ---- words ----

// The title of a mod as one line in quotation marks, for a sentence of the program.
[[nodiscard]] std::string quoted_mod_title(const mods::Mod& mod, Language language);
// The same with the whole title, for the title of a box.
[[nodiscard]] std::string whole_mod_title(const mods::Mod& mod, Language language);
// The question before a mod with a script is switched on; the title is a stranger's. `pages`: it has windows, too;
// `orders`: it asks for leave to give orders for him, which he can give in the game (#2847).
[[nodiscard]] std::string mod_script_question(const Session& session, const std::string& title, bool pages,
                                              bool orders = false);
// The question before a loaded game: it names the first running script that he has not allowed and how many more there
// are.
[[nodiscard]] std::string mod_load_question(const Session& session, const mods::GameScripts& scripts);
// The units of the player's data, for the texts of a mod.
[[nodiscard]] mods::Units units_of(const Session& session);
// One piece of news as a text for the player.
[[nodiscard]] std::string mod_script_report(const mods::GameScripts& scripts, const mods::ScriptNews& news,
                                            Language language, const mods::Units& units = {});

}  // namespace openmoo2::app
