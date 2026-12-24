// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The two faults of the original's list behind LOAD for several players (#604): Classic keeps both until the bug-fix
// menu mends them, each on its own.
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/app/game_menu.hpp"
#include "openmoo2/sim/rule_options.hpp"

namespace app = openmoo2::app;
namespace sim = openmoo2::sim;

TEST_CASE("list for several: Classic without the fixes shows the number one too low and no month",
          "[app][hotseat][classic]") {
    using Chosen = std::optional<std::vector<std::string>>;
    const std::vector<std::string> none =
        sim::preset_options(sim::rule_option_registry(), sim::RuleMode::classic, sim::RulePreset::none);
    // Nothing chosen yet, the preset "None" and other fixes leave the original.
    for (const Chosen& chosen : {Chosen{}, Chosen{none}, Chosen{std::vector<std::string>{"fix.ui.score_icons"}}}) {
        const app::MultiplayerListFixes fixes = app::multiplayer_list_fixes(chosen);
        CHECK_FALSE(fixes.month);
        CHECK_FALSE(fixes.slot_number);
        CHECK(app::refused_slot_number(fixes, 1) == 1);
        CHECK(app::multiplayer_list_date(fixes, "Dec", 4, 2026, 9, 5) == "     4, 2026  09:05");
    }
}

TEST_CASE("list for several: each entry of the bug-fix menu mends its own fault", "[app][hotseat][classic]") {
    const auto month = app::multiplayer_list_fixes(std::vector<std::string>{"fix.ui.load_list_month"});
    CHECK(app::multiplayer_list_date(month, "Dec", 4, 2026, 9, 5) == "Dec  4, 2026  09:05");
    CHECK(app::refused_slot_number(month, 1) == 1);
    const auto number = app::multiplayer_list_fixes(std::vector<std::string>{"fix.ui.load_slot_number"});
    CHECK(app::refused_slot_number(number, 1) == 2);
    CHECK(app::multiplayer_list_date(number, "Dec", 4, 2026, 9, 5) == "     4, 2026  09:05");
    // Both are entries of Classic's menu, in "All" and "Recommended" (they change what is shown only).
    for (const sim::RulePreset preset : {sim::RulePreset::all, sim::RulePreset::recommended}) {
        const auto both = app::multiplayer_list_fixes(
            sim::preset_options(sim::rule_option_registry(), sim::RuleMode::classic, preset));
        CHECK(both.month);
        CHECK(both.slot_number);
    }
}
