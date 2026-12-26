// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A whole game with the example mod (#158): switched on in the window of the main menu, begun, played, saved, and
// played on without the mod; and without a mod the same game byte for byte, whether there is a folder or not. Needs
// MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/mod_choice.hpp"
#include "openmoo2/app/replay_player.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/ui/mods_screen.hpp"

using namespace openmoo2;
using namespace new_game_walk;
namespace fs = std::filesystem;

namespace {

constexpr render::Point kAcceptOptions{480, 403}, kRacePicture{400, 158}, kBanner{140, 180};

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// The window Mods, as run() sets it up.
void with_mods(Menu& game, const fs::path& folder) {
    game.options.mods_dir = folder.string();
    game.session.open_mods = [&game] {
        auto window = app::open_mods(game.options, game.session);
        REQUIRE(window.has_value());
        return ui::Transition::push(std::move(*window));
    };
}
// From the main menu into a new game for one with the settings as they stand.
void begin(Menu& game) {
    press(game.stack, ui::Key::character, 'n');
    click(game.stack, kAcceptOptions);
    REQUIRE(game.stack.top()->name() == "rules");
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    click(game.stack, kRacePicture);
    press(game.stack, ui::Key::enter);
    click(game.stack, kBanner);
    REQUIRE(game.session.save != nullptr);
}
std::string bytes_of_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void end_turns(app::Session& session, int count) {
    for (int n = 0; n < count; ++n) {
        const std::string error = app::end_turn(session);
        INFO(error);
        REQUIRE(error.empty());
    }
}

}  // namespace

TEST_CASE("game with a mod: from the window to the save, and on without the mod (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mod-game");
    fs::create_directories(root / "mods");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards", root / "mods" / "busy-yards",
             fs::copy_options::recursive);
    const fs::path file = root / "SAVE1.omsave";
    std::string at_the_end;
    {
        Menu game(dir, save::SidecarMode::modern);
        game.session.comforts.replays = true;
        with_mods(game, root / "mods");
        press(game.stack, ui::Key::character, 'd');
        REQUIRE(game.stack.top()->name() == "mods");
        click(game.stack, middle(ui::mod_switch_rect(0)));
        CHECK(game.session.mods == std::vector<std::string>{"example.busy-yards:folder"});
        press(game.stack, ui::Key::escape);
        begin(game);
        REQUIRE(game.session.sidecar);
        CHECK(game.session.sidecar->rule_changes.lines().size() == 9);
        CHECK(app::play_rules(game.session)->economy.building_cost[7] == 45);
        end_turns(game.session, 3);
        REQUIRE(app::write_game_save(game.session, *game.session.save, file).empty());
        end_turns(game.session, 5);
        REQUIRE(app::write_game_save(game.session, *game.session.save, root / "END1.omsave").empty());
        at_the_end = bytes_of_file(root / "END1.omsave");
    }
    // The mod is gone. The game has its numbers, plays the same turns, and its recording can be watched.
    fs::remove_all(root / "mods");
    {
        Menu game(dir, save::SidecarMode::modern);
        game.options.load = file.string();
        game.session.comforts.replays = true;
        const auto map = app::open_galaxy_map(game.options, game.session);
        INFO((map ? std::string{} : map.error()));
        REQUIRE(map.has_value());
        CHECK(game.session.rules_notice[0].empty());
        CHECK(app::play_rules(game.session)->economy.building_cost[7] == 45);
        end_turns(game.session, 5);
        REQUIRE(app::write_game_save(game.session, *game.session.save, root / "END2.omsave").empty());
        CHECK(bytes_of_file(root / "END2.omsave") == at_the_end);
        const auto watched = app::ReplayPlayer::open(game.session);
        INFO((watched ? std::string{} : watched.error()));
        REQUIRE(watched.has_value());
        CHECK((*watched)->turns() == 9);  // the places between and around eight turns
        CHECK((*watched)->go_to((*watched)->turns() - 1));
        INFO((*watched)->problem());
        CHECK((*watched)->problem().empty());
        const auto read = save::read_remake_save_file(root / "END2.omsave");
        REQUIRE(read.has_value());
        REQUIRE(read->meta.mods.size() == 1);
        CHECK(read->meta.mods[0].id == "example.busy-yards");
    }
    fs::remove_all(root);
}

TEST_CASE("game with a mod: a folder with mods that are off changes no byte, in no mode (needs MOO2_LBX_DIR)",
          "[app][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-mods-off");
    fs::create_directories(root / "mods");
    fs::copy(fs::path(OPENMOO2_SOURCE_DIR) / "examples" / "mods" / "busy-yards", root / "mods" / "busy-yards",
             fs::copy_options::recursive);
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("Remake " << (mode == save::SidecarMode::modern));
        const std::string name = mode == save::SidecarMode::classic ? "SAVE1.GAM" : "SAVE1.omsave";
        const int looks = app::mod_folder_looks();
        std::vector<std::string> games;
        for (const bool folder : {false, true}) {
            Menu game(dir, mode);
            if (folder) {
                with_mods(game, root / "mods");
                // Classic does not even look when the settings say that one is on.
                game.session.mods = {mode == save::SidecarMode::classic ? "example.busy-yards:folder"
                                                                        : "-example.busy-yards:folder"};
            }
            begin(game);
            end_turns(game.session, 3);
            REQUIRE(app::write_game_save(game.session, *game.session.save, root / name).empty());
            games.push_back(bytes_of_file(root / name));
        }
        CHECK_FALSE(games[0].empty());
        CHECK(games[0] == games[1]);
        CHECK(app::mod_folder_looks() == looks);
    }
    fs::remove_all(root);
}
