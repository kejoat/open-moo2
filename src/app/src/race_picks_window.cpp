// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The screen on which the player chooses race picks again after technology #62 (issue #261).
#include <array>
#include <cstdint>
#include <memory>
#include <utility>

#include "game_inputs.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/ui/picks_again_screen.hpp"
#include "turn_windows.hpp"

namespace openmoo2::app {

// The window for choosing race picks again, when one waits.
std::optional<ui::Transition> race_picks_window(Session& session) {
    if (!session.save || !session.assets || !session.rules || !turn_windows_wait(session)) {
        return std::nullopt;
    }
    const sim::PicksAgainRules& rules = session.rules->picks_again;
    auto state = save::to_turn_state(*session.save, session.save_name);
    const auto owned = state ? sim::pending_picks_again(*state, rules, session.viewer) : std::nullopt;
    if (!owned) {
        return std::nullopt;
    }
    auto art = ui::load_picks_again_art(*session.assets, rules.race);
    if (!art) {
        OPENMOO2_LOG_WARN("app", "race picks again: {}", art.error());
        (void)hold_question(session, art.error());
        return std::nullopt;
    }
    OPENMOO2_LOG_INFO("app", "empire {} chooses race picks again ({} picks left)", session.viewer,
                      owned->picks_left(rules.race) + sim::kPicksAgainBonus);
    auto accept = [&session](const std::array<std::int8_t, sim::kPickBytes>& picks) {
        OPENMOO2_LOG_DEBUG("app", "race picks chosen again by empire {}", session.viewer);
        (void)issue_command(session,
                            sim::Command{.player = session.viewer, .order = sim::ChoosePicksAgain{.picks = picks}});
        return ui::Transition::pop().fading(true, true);
    };
    return ui::Transition::push(
               std::make_unique<ui::PicksAgainScreen>(*art, *owned, std::move(accept),
                                                      rule_option_on(session, "fix.newgame.mutation_choices")))
        .fading(true, true);
}

}  // namespace openmoo2::app
