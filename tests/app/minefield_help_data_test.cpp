// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's help for the minefield in the running program (#2275): it names the numbers of the game that is open
// now, also when another game with other numbers follows on the same data. Needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>

#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/rule_changes.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/minefield_help.hpp"

using namespace openmoo2;

TEST_CASE("app: the help of the minefield follows the numbers of the open game (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    new_game_walk::Menu game(dir, save::SidecarMode::modern);  // the data are opened here and stay
    const auto record = sim::kBuildingHelpRecord[ui::kMinefieldBuilding];
    const std::optional<std::string> plain = game.session.assets->own_help(record);
    REQUIRE(plain.has_value());
    CHECK(plain->find("93") == std::string::npos);

    game.session.sidecar = save::Sidecar{};  // a game with a mod that changes the chance against the smallest hull
    game.session.sidecar->mode = save::SidecarMode::modern;
    game.session.sidecar->rule_changes = RuleChangeLines{{"combat.net_chance 0 0 93"}};
    const std::optional<std::string> changed = game.session.assets->own_help(record);
    REQUIRE(changed.has_value());
    CHECK(changed->find("93") != std::string::npos);

    game.session.sidecar.reset();  // the next game is without the mod
    CHECK(game.session.assets->own_help(record) == plain);
}

TEST_CASE("app: Classic keeps the data's help of the minefield, also with other numbers (needs MOO2_LBX_DIR)",
          "[app][mods][data][classic]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    new_game_walk::Menu game(dir, save::SidecarMode::classic);
    const auto record = sim::kBuildingHelpRecord[ui::kMinefieldBuilding];
    CHECK_FALSE(game.session.assets->own_help(record).has_value());
    game.session.sidecar = save::Sidecar{};
    game.session.sidecar->rule_changes = RuleChangeLines{{"combat.net_chance 0 0 93"}};
    CHECK_FALSE(game.session.assets->own_help(record).has_value());
}
