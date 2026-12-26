// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For the tests that change the rules of a running game: it can be done on the map only, with no window waiting.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/research_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/research.hpp"

namespace openmoo2::test {

// The player has looked at everything the turn told and chosen a field: he is on the map with nothing open.
inline void through_the_windows(app::Session& s) {
    constexpr std::size_t kResearchField = 0x321;
    s.pending_reports.clear();
    s.pending_news.clear();
    s.pending_effects.clear();
    s.pending_invaders.reset();
    s.pending_summary = false;
    s.open_window.reset();
    s.loaded_windows.clear();
    s.data_notice.clear();
    const auto empire = s.viewer;
    if (s.save->players[empire].raw[kResearchField] == 0) {
        auto research = save::to_research_state(*s.save, "game");
        REQUIRE(research.has_value());
        const auto rules = app::play_rules(s);
        const auto choices = sim::Research(*research, rules->research).human_choices(empire);
        REQUIRE(choices.has_value());
        if (!choices->empty()) {
            (void)app::issue_command(
                s, {.player = static_cast<sim::PlayerId>(empire),
                    .order = sim::ChooseResearch{.field = static_cast<std::uint8_t>(choices->front().field),
                                                 .app = static_cast<std::uint16_t>(choices->front().apps.front())}});
        }
    }
    auto state = save::to_turn_state(*s.save, "game");
    REQUIRE(state.has_value());
    state->reports_done = static_cast<sim::EmpireMask>(state->reports_done | (1U << empire));
    auto next = std::make_shared<save::SaveFile>(*s.save);
    REQUIRE_FALSE(save::apply_turn_state(*next, *state, "game").has_value());
    s.save = std::move(next);
}

}  // namespace openmoo2::test
