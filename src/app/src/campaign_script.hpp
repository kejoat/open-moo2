// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The script of a campaign in the program (#159, docs/design/scripting.md sections 7 and 9): the question to the player
// before it runs for the first time, the length of one turn, and what is told when it has ended. What it asks and
// orders is campaign/script.hpp. Remake only, as every campaign.
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/core/expected.hpp"

namespace openmoo2::app {

// ---- the player's yes ----

// Whether the player has said yes to this very text of a script (its mark), now or in an earlier run of the program.
// No script runs without that, whatever way led to it.
[[nodiscard]] bool script_allowed(const Session& session, const campaign::Package& package);
// `remember` = also for later runs of the program (the settings).
void allow_script(Session& session, const campaign::Package& package, bool remember);
// The remembered marks with one more, the oldest forgotten first.
[[nodiscard]] std::string with_allowed_script(std::string_view remembered, std::string_view mark);
// The question; `then` gets the answer after a yes was noted. An error without the pictures of the box.
[[nodiscard]] Expected<ui::Transition, std::string> ask_for_script(Session& session, const campaign::Package& package,
                                                                   std::function<ui::Transition(bool yes)> then);
// The first screen of a loaded game. When its campaign has a script that the player does not know yet, the question
// comes first, and nothing of the game goes on before the answer; a no leads to the main menu.
[[nodiscard]] std::unique_ptr<ui::Screen> behind_script_question(Session& session, std::unique_ptr<ui::Screen> first);

// ---- one turn ----

// The campaign of the running game for the length of one turn. Everything is worked out on a copy; whoever drops the
// turn drops this. Null of a session without a campaign or whose script does not run: then the turn is as ever.
class ScriptedTurn {
public:
    [[nodiscard]] static std::unique_ptr<ScriptedTurn> of(const Session& session);
    // The battles of the turn are told to the script.
    void listen(sim::TurnHooks& hooks);
    [[nodiscard]] sim::MissionStep end(sim::TurnState& state, sim::UsualEnd usual, const sim::TurnRules& rules);
    [[nodiscard]] const std::shared_ptr<CampaignGame>& after() const noexcept { return after_; }
    // Why the turn must not count, in the player's language; empty = it does. When this PC could not run the script
    // twice behind each other, the game goes on without it from then on, and this says so: no script stops a game for
    // ever.
    [[nodiscard]] std::string refusal(Session& session) const;

private:
    explicit ScriptedTurn(const Session& session);
    std::shared_ptr<CampaignGame> after_;
    std::unique_ptr<campaign::MapScript> script_;  // null: the player has not said yes, so not even its text is run
};

// ---- what is told ----

// That the script has stopped, when and why, in fixed words (UTF-8).
[[nodiscard]] std::string script_stopped_text(const Session& session, const campaign::ScriptRun& script);
// That a loaded game goes on without its script, in English and German.
[[nodiscard]] std::array<std::string, 2> script_left_out_text();

}  // namespace openmoo2::app
