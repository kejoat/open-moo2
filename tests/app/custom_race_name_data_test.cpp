// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: the name typed for a custom race is the race's name in the game (#801). The windows of a new game are
// played with clicks and keys, alone and with two humans at one computer, in both modes. Needs MOO2_LBX_DIR.
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/save.hpp"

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
