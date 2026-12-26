// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a crash report says about the running game (#1344). A made-up save, no player data.
#include "openmoo2/app/crash_info.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/save/save.hpp"

using namespace openmoo2;

TEST_CASE("a crash report names the open screen and the numbers of the game (#1344)", "[app][crash]") {
    app::Session session;
    app::note_running_game(session, "main menu");
    CHECK(app::running_game_info() == crash::AppInfo{{"screen", "main menu"}, {"game", "none"}});
    auto save = std::make_shared<save::SaveFile>();
    save->header.stardate_x10 = 35127;
    save->header.rng_seed = 4000000000U;
    save->player_count = 13;
    session.save = save;
    session.save_name = "/srv/Jane Doe/SAVE1.GAM";
    session.viewer = 2;
    session.game_mode = save::SidecarMode::classic;
    app::note_running_game(session, "galaxy");  // shorter than the name before
    CHECK(app::running_game_info() == crash::AppInfo{{"screen", "galaxy"},
                                                     {"game", "classic rules"},
                                                     {"stardate", "3512.7"},
                                                     {"empires", "13"},
                                                     {"player", "2"},
                                                     {"generator", "4000000000"}});
    session.game_mode = save::SidecarMode::modern;
    app::note_running_game(session, std::string(100, 's'));
    CHECK(app::running_game_info().front().second == std::string(31, 's'));
    CHECK(app::running_game_info().at(1).second == "remake rules");
    // Back in the main menu there is no game any more.
    session.save = nullptr;
    app::note_running_game(session, "");
    CHECK(app::running_game_info() == crash::AppInfo{{"screen", "-"}, {"game", "none"}});
}
