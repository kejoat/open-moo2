// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: the picture choice of a new game offers the custom race used last (#844), and the word "captured" in the
// window of a ship on the map (#804). Played with clicks and keys in both modes. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../../src/app/src/fleet_handlers.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/sim/last_race.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/ship_window.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using namespace new_game_walk;

namespace {

constexpr render::Point kCustomButton{537, 398};  // of the race selection; in the picture choice the last custom race
constexpr render::Point kAcceptOptions{480, 403};

// From the main menu to the race selection of a game for one (`key` n) or several (m).
void to_races(Menu& game, char kind) {
    press(game.stack, ui::Key::character, kind);
    if (kind == 'm') {
        click(game.stack, {425, 177});
    }
    click(game.stack, kAcceptOptions);
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
}

// The pixels the window of ship 0 draws.
std::vector<std::uint8_t> window_pixels(app::Session& session) {
    auto opened = app::open_ship_window(session, 0);
    REQUIRE(opened.next);
    REQUIRE(opened.next->name() == "ship-window");
    ui::Surface surface;
    opened.next->draw(surface);
    const auto pixels = surface.pixels().pixels();
    return {pixels.begin(), pixels.end()};
}

}  // namespace

TEST_CASE("last custom race: the picture choice offers it with its picks and name (needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto folder = std::filesystem::temp_directory_path() / "openmoo2-last-race-test";
    const auto file = folder / "last-race.txt";
    const std::string typed = "Qxzvk";
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        INFO("Remake " << (mode == save::SidecarMode::modern));
        std::filesystem::remove_all(folder);
        {
            // No game with a custom race yet: the place of the button is empty.
            Menu game(dir, mode);
            game.session.last_race_file = file;
            to_races(game, 'n');
            click(game.stack, kCustomButton);
            click(game.stack, kCustomButton);
            CHECK(game.stack.top()->name() == "race-select");
        }
        CHECK_FALSE(std::filesystem::exists(file));
        {
            Menu game(dir, mode);
            game.session.last_race_file = file;
            to_races(game, 'n');
            choose_custom_race(game.stack, {400, 158}, &typed, {140, 180});
            REQUIRE(game.session.save != nullptr);
        }
        std::ifstream in(file, std::ios::binary);
        REQUIRE(in);
        const auto kept = sim::parse_last_race(std::string{std::istreambuf_iterator<char>(in), {}});
        REQUIRE(kept.has_value());
        CHECK(kept->name == typed);
        CHECK(kept->picture == 1);
        {
            // The program started again: the button opens the sheet with that race.
            Menu game(dir, mode);
            game.session.last_race_file = file;
            to_races(game, 'n');
            click(game.stack, kCustomButton);
            click(game.stack, kCustomButton);
            const auto* sheet = dynamic_cast<const ui::CustomRaceScreen*>(game.stack.top());
            REQUIRE(sheet != nullptr);
            CHECK(sheet->state().name == typed);
            CHECK(sheet->state().race.to_picks() == kept->picks);
        }
        {
            // Several people at one computer: only without the repair that takes the button away.
            Menu game(dir, mode);
            game.session.last_race_file = file;
            to_races(game, 'm');
            const auto& chosen = game.session.new_game_rule_options;
            const bool taken_away = std::ranges::find(chosen, "fix.ui.no_last_race_button_multiplayer") != chosen.end();
            click(game.stack, kCustomButton);
            click(game.stack, kCustomButton);
            CHECK(game.stack.top()->name() == (taken_away ? "race-select" : "custom-race"));
            CHECK((mode == save::SidecarMode::classic || taken_away));
        }
    }
    std::filesystem::remove_all(folder);
}

TEST_CASE("ship window of the map: only the original keeps the word captured after a battle (needs MOO2_LBX_DIR)",
          "[app][ship-window][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Menu game(dir, save::SidecarMode::classic);
    to_races(game, 'n');
    click(game.stack, {400, 110});
    press(game.stack, ui::Key::enter);
    click(game.stack, {140, 180});
    app::Session& session = game.session;
    REQUIRE(session.save != nullptr);
    session.sidecar.emplace();
    const auto plain = window_pixels(session);
    session.scanned_captured = true;
    CHECK(window_pixels(session) != plain);
    session.sidecar->options = {"fix.ui.captured_label"};
    CHECK(window_pixels(session) == plain);
}

TEST_CASE("race selection: Escape goes back a step in Classic, the Remake stays (#900, needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    // Is the custom race's picture choice open?
    const auto choosing_picture = [](Menu& game) {
        const auto* races = dynamic_cast<const ui::RaceSelectScreen*>(game.stack.top());
        return races != nullptr && races->state().picture_mode;
    };
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        CAPTURE(classic);
        Menu game(dir, mode);
        to_races(game, 'n');
        click(game.stack, kCustomButton);
        REQUIRE(choosing_picture(game));
        click(game.stack, {400, 110});
        REQUIRE(game.stack.top()->name() == "custom-race");
        press(game.stack, ui::Key::escape);
        CHECK(game.stack.top()->name() == (classic ? "race-select" : "custom-race"));
        if (!classic) {
            continue;
        }
        CHECK_FALSE(choosing_picture(game));
        click(game.stack, kCustomButton);
        REQUIRE(choosing_picture(game));
        press(game.stack, ui::Key::escape);
        CHECK(game.stack.top()->name() == "race-select");
        CHECK_FALSE(choosing_picture(game));
        press(game.stack, ui::Key::escape);
        CHECK(game.stack.top()->name() == "new-game-options");
    }
    Menu game(dir, save::SidecarMode::modern);
    to_races(game, 'n');
    press(game.stack, ui::Key::escape);
    CHECK(game.stack.top()->name() == "race-select");
}
