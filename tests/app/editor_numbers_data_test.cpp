// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Do the numbers of the campaign editor's guide fit (#1638, docs/design/campaign-editor-steps.md section 7, risk 6)?
// The computer plays in the player's place on galaxies the guide would offer, and the test counts how often the goal it
// proposes is reached in time. Hidden, because it takes minutes: openmoo2_tests "[.editor-numbers]", with MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/editor_screen.hpp"

using namespace openmoo2;

TEST_CASE("campaign editor: the computer reaches the goals of the guide (needs MOO2_LBX_DIR)",
          "[.editor-numbers][app][editor]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr int kGalaxies = 100, kTurns = 170;
    constexpr std::size_t kMost = 7;
    int played = 0, held_in_time = 0, money_in_time = 0, alive = 0;
    std::array<std::vector<int>, kMost> first{};  // the turn in which so many systems were held first
    for (int n = 0; n < kGalaxies; ++n) {
        app::Options options;
        options.headless = true;
        options.data_dir = dir;
        options.campaign_dir = content::to_utf8(test::unique_root("editor-numbers"));
        options.seed = 1000U + static_cast<std::uint32_t>(n) * 97U;
        app::Session session;
        session.program_mode = session.game_mode = save::SidecarMode::modern;
        session.language_chosen = true;
        auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        app::install_campaigns(options, session);
        REQUIRE(app::open_main_menu(options, session).has_value());
        auto screen = app::open_campaign_editor(options, session);
        REQUIRE(screen.has_value());
        const editor::Work& work = dynamic_cast<ui::EditorScreen&>(**screen).work();
        const editor::Task goal = work.plan().tasks.front();
        REQUIRE(goal.card == editor::Card::hold);
        const auto money = editor::new_task(editor::Card::money, work.plan(), work.galaxy(), false);
        auto package = campaign::open_package(work.document().files());
        REQUIRE(package.has_value());
        REQUIRE(app::start_campaign(options, session, *package, campaign::Level::normal).has_value());
        // A computer player sits in the player's place from now on; the campaign would call that a defeat.
        session.campaign.reset();
        auto game = std::make_shared<save::SaveFile>(*session.save);
        constexpr std::size_t kObjective = 0x28;
        game->players.front().raw[kObjective] = 2;
        session.save = game;
        std::array<int, kMost> at{};
        int kept = 0;
        bool in_time = false, rich = false;
        for (int turn = 1; turn <= kTurns; ++turn) {
            session.pending_reports.clear();
            session.pending_news.clear();
            session.game_end.reset();
            const std::string error = app::end_turn(session);
            INFO(error);
            REQUIRE(error.empty());
            const auto state = save::to_turn_state(*session.save, "numbers");
            REQUIRE(state.has_value());
            int systems = 0;
            for (int s = 0; s < state->num_stars; ++s) {
                systems += sim::owns_star(*state, 0, s) ? 1 : 0;
            }
            for (std::size_t k = 0; k < kMost; ++k) {
                at[k] = at[k] == 0 && systems >= static_cast<int>(k) ? turn : at[k];
            }
            kept = systems >= goal.count ? kept + 1 : 0;
            in_time = in_time || (kept >= goal.hold && turn <= goal.until);
            rich = rich || (session.save->players.front().treasury_bc < 1'000'000U &&
                            static_cast<int>(session.save->players.front().treasury_bc) >= money->count);
            alive +=
                turn == editor::new_task(editor::Card::survive, work.plan(), work.galaxy(), false)->count && systems > 0
                    ? 1
                    : 0;
        }
        ++played;
        held_in_time += in_time ? 1 : 0;
        money_in_time += rich ? 1 : 0;
        for (std::size_t k = 0; k < kMost; ++k) {
            if (at[k] > 0) {
                first[k].push_back(at[k]);
            }
        }
        std::cout << "seed " << *options.seed << ": hold " << goal.count << " until " << goal.until << ": "
                  << (in_time ? "in time" : "no") << "; systems 2 to 6 in turn";
        for (std::size_t k = 2; k < kMost; ++k) {
            std::cout << ' ' << at[k];
        }
        std::cout << '\n';
    }
    std::cout << "played " << played << ", held in time " << held_in_time << ", 500 BC " << money_in_time << ", alive "
              << alive << '\n';
    for (std::size_t k = 2; k < kMost; ++k) {
        std::ranges::sort(first[k]);
        std::cout << k << " systems: " << first[k].size() << " galaxies, half of them by turn "
                  << (first[k].empty() ? 0 : first[k][first[k].size() / 2]) << ", nine in ten by "
                  << (first[k].empty() ? 0 : first[k][first[k].size() * 9 / 10]) << '\n';
    }
    // A fair goal: the computer, which does not know it, reaches it in at least half of the galaxies.
    CHECK(held_in_time * 2 >= played);
}
