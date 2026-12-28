// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: the name typed for a custom race is the race's name in the game (#801). The windows of a new game are
// played with clicks and keys, alone and with two humans at one computer, in both modes. Needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/save.hpp"
#include "running_game.hpp"

using namespace openmoo2;
using namespace new_game_walk;

namespace {

// The race names of the first `count` empires after writing and reading the game again.
std::vector<std::string> names_in_file(const app::Session& session, std::size_t count) {
    REQUIRE(session.save != nullptr);
    const auto bytes = save::serialize_save(*session.save);
    REQUIRE(bytes.has_value());
    const auto again = save::parse_save(*bytes, "again");
    REQUIRE(again.has_value());
    REQUIRE(again->players.size() >= count);
    std::vector<std::string> out;
    for (std::size_t p = 0; p < count; ++p) {
        out.push_back(again->players[p].race);
    }
    return out;
}

}  // namespace

TEST_CASE("custom race: the typed name is the name of the race in the game (needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const std::string typed = "Qxzvk";
    const std::string empty;
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("Remake " << (mode == save::SidecarMode::modern));
        std::string shown;  // the race whose picture is taken
        for (const std::string* name : {static_cast<const std::string*>(nullptr), &typed, &empty}) {
            Menu game(dir, mode);
            press(game.stack, ui::Key::character, 'n');
            click(game.stack, {480, 403});  // ACCEPT of the options, Enter in the window of the rules
            press(game.stack, ui::Key::enter);
            choose_custom_race(game.stack, {400, 110}, name, {140, 180});
            const std::string race = names_in_file(game.session, 1).front();
            if (name == nullptr) {
                shown = race;
                CHECK_FALSE(shown.empty());
            } else {
                CHECK(race == *name);
            }
        }
        // Two humans, each with a name of his own.
        Menu game(dir, mode);
        const std::string second = "Wjy";
        press(game.stack, ui::Key::character, 'm');  // several players: the item's place differs between the modes
        click(game.stack, {425, 177});
        click(game.stack, {480, 403});
        press(game.stack, ui::Key::enter);
        choose_custom_race(game.stack, {400, 110}, &typed, {140, 180});
        click(game.stack, {318, 228});  // one more human
        choose_custom_race(game.stack, {400, 158}, &second, {260, 180});
        click(game.stack, {318, 265});  // begin, and YES to the question
        click(game.stack, {260, 314});
        CHECK(names_in_file(game.session, 2) == std::vector<std::string>{typed, second});
    }
}

// A new game that fails after it was made: the game of before stays whole, and the player is told why (#2000).
TEST_CASE("new game: whatever fails after the game is made, the game of before goes on (needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    enum class Fails { refused_target, write, map, next_player };
    for (const Fails fails : {Fails::refused_target, Fails::write, Fails::map, Fails::next_player}) {
        CAPTURE(static_cast<int>(fails));
        const auto root = openmoo2::test::unique_root("new-game-refused");
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
        Menu game(dir, save::SidecarMode::modern);
        game.session.language = Language::german;
        if (fails == Fails::refused_target) {  // a save of the original under the name
            const auto target = root / "SAVE1.GAM";
            REQUIRE(
                save::write_original_save_file(target, openmoo2::test::saves::synthetic_game(7, 35001)).has_value());
            game.options.save_to = content::to_utf8(target);
        } else if (fails == Fails::write) {  // something stands where the file is written first
            const auto target = root / "new.omsave";
            std::filesystem::create_directories(root / "new.omsave.tmp" / "in the way");
            game.options.save_to = content::to_utf8(target);
        }
        const auto before = std::make_shared<const save::SaveFile>(openmoo2::test::saves::synthetic_game(9, 35007));
        const auto campaign = std::make_shared<const app::CampaignGame>();
        game.session.save = before;
        game.session.save_name = "before";
        game.session.journal = {"a line of the game before"};
        game.session.sidecar = save::Sidecar{};
        game.session.sidecar->mode = save::SidecarMode::modern;
        game.session.campaign = campaign;
        game.session.viewer = 1;
        std::vector<app::NewGameChoices> humans{{.race = 0, .ruler_name = "One", .banner = 1}};
        if (fails == Fails::next_player) {
            humans.push_back({.race = 1, .ruler_name = "Two", .banner = 2});
        }
        // The hook of a campaign: it takes the pictures away, so the map or the next player cannot be shown.
        app::PrepareCampaign prepare{};
        if (fails == Fails::map || fails == Fails::next_player) {
            prepare = [&game](save::SaveFile&) -> Expected<std::shared_ptr<const app::CampaignGame>, std::string> {
                game.session.assets.reset();
                return std::shared_ptr<const app::CampaignGame>{};
            };
        }
        sim::NewGameSettings settings;
        settings.players = 4;
        const auto started = app::start_new_game(game.options, game.session, settings, humans, prepare);
        CHECK_FALSE(started.has_value());
        CHECK_FALSE(game.session.data_notice.empty());
        // The sentence in front is the player's (#2077).
        CHECK(game.session.data_notice.find("Das neue Spiel lie") == 0);
        // What the player reads is in his words: the program's own reason stays in the log (#2077).
        if (fails == Fails::map || fails == Fails::next_player) {
            CHECK(game.session.data_notice.find("galaxy map") == std::string::npos);
            CHECK(game.session.data_notice.find("next player") == std::string::npos);
        }
        CHECK(game.session.save == before);
        CHECK(game.session.save_name == "before");
        CHECK(game.session.journal == std::vector<std::string>{"a line of the game before"});
        CHECK(game.session.campaign == campaign);
        CHECK(game.session.viewer == 1);
        CHECK(game.session.save_to.empty());
        CHECK_FALSE(game.session.in_game);
    }
}
