// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's clock at the pointer while a game is read (#2477): the whole program with a script and the player's
// data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/sim/commands.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

TEST_CASE("the clock at the pointer: while a game is read, when the mouse was moving (#2477, needs MOO2_LBX_DIR)",
          "[app][pointer][input-script][classic][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::array<sim::HumanSetup, 1> kHuman{{{5, 0}}};
    sim::NewGameSettings settings;
    settings.players = 3;
    settings.galaxy_size = 0;
    settings.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(settings, 0x2477, test::plain_picks(), std::span<const sim::HumanSetup>{kHuman}), "clock");
    REQUIRE(game.has_value());
    game->header.stardate_x10 = 35001;  // the home star has its name
    // Something to research and to build, so no question stands in the way.
    constexpr std::size_t kFieldState = 0xC4, kFields = 83;
    constexpr std::uint8_t kResearchable = 2;
    const auto& human = game->players[0].raw;
    std::size_t field = 1;
    while (field < kFields && human[kFieldState + field] != kResearchable) {
        ++field;
    }
    REQUIRE(field < kFields);
    game->players[0].research_target = static_cast<std::uint8_t>(field);
    for (save::Colony& colony : game->colonies) {
        colony.queue[0] = sim::kQueueTradeGoods;
    }
    const fs::path root = test::unique_root("pointer-clock", fs::path(OPENMOO2_SOURCE_DIR) / "local" / "tmp");
    struct Case {
        const char* name;
        bool classic;
        app::PointerStyle pointer;
        std::string script;
        int clocks;
    };
    // The main menu's CONTINUE, and F9 in a game: there the question closes in the round in which the game is read.
    // Escape closes the choice of the rules, which the Remake offers for a save of the original.
    const std::string menu = "at 200 key c\nat 300 move 5 5\n";
    const std::string quick = "at 20 key f5\nat 60 key f9\nat 100 key y\nat 200 move 5 5\n";
    const auto own = app::PointerStyle::original;
    const Case cases[] = {
        {"continue-moving", true, own, "at 150 move 480 180\nat 199 move 490 183\n" + menu, 1},
        {"continue-at-rest", true, own, "at 150 move 490 183\n" + menu, 0},
        {"quick-moving", false, own, "at 10 key escape\nat 12 move 300 200\nat 99 move 310 210\n" + quick, 1},
        {"quick-at-rest", false, own, "at 10 key escape\nat 12 move 300 200\n" + quick, 0},
        {"quick-system", false, app::PointerStyle::system,
         "at 10 key escape\nat 12 move 300 200\nat 99 move 310 210\n" + quick, 0},
    };
    for (const Case& c : cases) {
        INFO(c.name);
        const fs::path folder = root / c.name;
        fs::create_directories(folder / "saves");
        const fs::path file = folder / "saves" / "SAVE10.GAM";
        REQUIRE(save::write_original_save_file(file, *game).has_value());
        std::ofstream(folder / "script.txt", std::ios::binary) << c.script;
        app::Options o;
        o.headless = true;
        o.mute = true;
        o.skip_intro = true;
        o.window_size = {640, 480};
        o.presentation = c.classic ? app::Presentation::classic : app::Presentation::modern;
        o.pointer = c.pointer;
        o.data_dir = dir;
        o.rules_dir = content::to_utf8(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        o.save_dir = content::to_utf8(folder / "saves");
        o.input_script = content::to_utf8(folder / "script.txt");
        if (!c.classic) {
            o.load = content::to_utf8(file);
        }
        REQUIRE(app::run(o) == 0);
        CHECK(app::clocks_shown() == c.clocks);
    }
}
