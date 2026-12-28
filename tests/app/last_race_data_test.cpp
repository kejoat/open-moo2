// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: the picture choice of a new game offers the custom race used last (#844), and the word "captured" in the
// window of a ship on the map (#804). Played with clicks and keys in both modes. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../../src/app/src/fleet_handlers.hpp"
#include "../test_tmp.hpp"
#include "new_game_walk.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/last_race.hpp"
#include "openmoo2/ui/galaxy_settings_screen.hpp"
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
    const auto folder = test::unique_root("openmoo2-last-race-test");  // two runs at the same time (#1167)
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
        {
            // A damaged file: no button, and the main loop tells the player why (Classic drops the notice, #1724).
            in.close();
            std::ofstream(file, std::ios::binary | std::ios::trunc) << "no race";
            Menu game(dir, mode);
            game.session.last_race_file = file;
            to_races(game, 'n');
            click(game.stack, kCustomButton);  // to the pictures, where the button of the last race would be
            const auto told = game.session.file_notices.take();
            REQUIRE(told);
            CHECK(told->kind == app::FileNotice::Kind::race_damaged);
            CHECK(told->file == file);
            CHECK(game.session.file_notices.empty());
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

TEST_CASE("race selection: Escape goes back a step in both modes (#900, needs MOO2_LBX_DIR)", "[app][newgame][data]") {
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
        CHECK(game.stack.top()->name() == "race-select");
        CHECK_FALSE(choosing_picture(game));
        click(game.stack, kCustomButton);
        REQUIRE(choosing_picture(game));
        press(game.stack, ui::Key::escape);
        CHECK(game.stack.top()->name() == "race-select");
        CHECK_FALSE(choosing_picture(game));
        press(game.stack, ui::Key::escape);
        CHECK(game.stack.top()->name() == "new-game-options");
        // From there the way goes on as before.
        click(game.stack, kAcceptOptions);
        press(game.stack, ui::Key::enter);
        CHECK(game.stack.top()->name() == "race-select");
    }
}

TEST_CASE("race selection: Escape shows the options with the number of empires chosen last (#1178, needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto options_of = [](Menu& game) {
        INFO("screen " << game.stack.top()->name());
        REQUIRE(game.stack.top()->name() == "new-game-options");
        return dynamic_cast<const ui::NewGameOptionsScreen&>(*game.stack.top()).state().settings;
    };
    // One empire fewer in the Galaxy window, which the Rules window leads to.
    const auto one_fewer = [](Menu& game) {
        click(game.stack, kAcceptOptions);
        press(game.stack, ui::Key::character, 'g');
        REQUIRE(dynamic_cast<const ui::GalaxySettingsScreen*>(game.stack.top()) != nullptr);
        const render::Rect fewer = ui::galaxy_arrow_rect(0);
        click(game.stack, {fewer.x + fewer.w / 2, fewer.y + fewer.h / 2});
    };
    Menu game(dir, save::SidecarMode::modern);
    press(game.stack, ui::Key::character, 'n');
    const auto first = options_of(game);
    one_fewer(game);
    press(game.stack, ui::Key::escape);  // BACK: nothing of the window counts
    CHECK(options_of(game).players == first.players);
    one_fewer(game);
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    press(game.stack, ui::Key::escape);
    const auto back = options_of(game);
    CHECK(back.players == first.players - 1);
    CHECK(back.difficulty == first.difficulty);
    CHECK(back.galaxy_size == first.galaxy_size);
    // Accepted again as it stands: the number is still the new one.
    click(game.stack, kAcceptOptions);
    press(game.stack, ui::Key::enter);
    REQUIRE(game.stack.top()->name() == "race-select");
    CHECK(game.session.options.new_game.players == first.players - 1);
}

TEST_CASE("race selection: Escape in the name box keeps a race of one's own (#1109, needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    static constexpr render::Point kPicture{400, 110};
    constexpr render::Point kAcceptSheet{540, 458};
    constexpr render::Point kBanner{140, 180};
    const std::string typed = "Qxzvk";
    const auto sheet_of = [](Menu& game) -> const ui::CustomRaceState& {
        INFO("screen " << game.stack.top()->name());
        REQUIRE(game.stack.top()->name() == "custom-race");
        return dynamic_cast<const ui::CustomRaceScreen&>(*game.stack.top()).state();
    };
    // With the pointer where no button is, coming from the first race: the race touched last stays lit (#1654).
    const auto drawn = [](Menu& game) {
        ui::InputEvent away;
        away.type = ui::InputEvent::Type::mouse_move;
        away.pos = kPicture;
        game.stack.handle(away);
        away.pos = {5, 5};
        game.stack.handle(away);
        settle(game.stack);
        ui::Surface surface;
        game.stack.top()->draw(surface);
        const auto pixels = surface.pixels().pixels();
        return std::vector<std::uint8_t>{pixels.begin(), pixels.end()};
    };
    // A sheet with the picture's picks cleared, two others chosen and a name typed.
    const auto fill_sheet = [&](Menu& game) {
        click(game.stack, kCustomButton);
        click(game.stack, kPicture);
        const auto before = sheet_of(game).race.to_picks();
        click(game.stack, {100, 458});  // CLEAR
        click(game.stack, {120, 152});
        click(game.stack, {120, 377});
        click(game.stack, {320, 22});
        for (int n = 0; n < 16; ++n) {
            press(game.stack, ui::Key::backspace);
        }
        for (const char c : typed) {
            press(game.stack, ui::Key::character, c);
        }
        CHECK(sheet_of(game).name == typed);
        CHECK(sheet_of(game).race.to_picks() != before);
    };
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        CAPTURE(classic);
        std::vector<std::uint8_t> straight;  // the game of who never pressed Escape
        for (const bool detours : {false, true}) {
            CAPTURE(detours);
            Menu game(dir, mode);
            to_races(game, 'n');
            fill_sheet(game);
            const auto picks = sheet_of(game).race.to_picks();
            const int left = sheet_of(game).race.picks_left(app::new_game_race_rules(game.session));
            for (int round = 0; detours && round < 2; ++round) {
                CAPTURE(round);
                click(game.stack, kAcceptSheet);
                REQUIRE(game.stack.top()->name() == "ruler-name");
                if (round == 1) {  // from the banner page first back to the name
                    press(game.stack, ui::Key::enter);
                    REQUIRE(game.stack.top()->name() == "banner-select");
                    press(game.stack, ui::Key::escape);
                    REQUIRE(game.stack.top()->name() == "ruler-name");
                }
                press(game.stack, ui::Key::escape);
                CHECK(sheet_of(game).race.to_picks() == picks);
                CHECK(sheet_of(game).race.picks_left(app::new_game_race_rules(game.session)) == left);
                CHECK(sheet_of(game).name == typed);
            }
            click(game.stack, kAcceptSheet);
            press(game.stack, ui::Key::enter);
            REQUIRE(game.stack.top()->name() == "banner-select");
            click(game.stack, kBanner);
            REQUIRE(game.session.save != nullptr);
            const auto bytes = save::serialize_save(*game.session.save);
            REQUIRE(bytes.has_value());
            if (!detours) {
                straight.assign(bytes->begin(), bytes->end());
            } else {
                CHECK(std::ranges::equal(straight, *bytes));  // the same game
            }
        }

        // The last race's button leads to a sheet, too: Escape in the name box, and the sheet has the same race.
        std::array<std::int8_t, sim::kPickBytes> picks{};
        {
            Menu game(dir, mode);
            to_races(game, 'n');
            fill_sheet(game);
            picks = sheet_of(game).race.to_picks();
        }
        Menu again(dir, mode);
        again.session.last_race = sim::LastRace{.picture = 3, .picks = picks, .name = typed};
        to_races(again, 'n');
        const auto fresh = drawn(again);
        click(again.stack, kCustomButton);
        click(again.stack, kCustomButton);
        CHECK(sheet_of(again).race.to_picks() == picks);
        click(again.stack, kAcceptSheet);
        press(again.stack, ui::Key::escape);
        CHECK(sheet_of(again).race.to_picks() == picks);
        CHECK(sheet_of(again).name == typed);
        press(again.stack, ui::Key::escape);
        CHECK(again.stack.top()->name() == "race-select");  // two steps from the name box, in both modes
        CHECK(drawn(again) == fresh);                       // the last race's sheet leaves the button's own label

        // Classic: a sheet that was opened with a picture leaves the last race's label on the lowest right button, also
        // after a way through the name box; the repair of it keeps the button's own, and the Remake always does.
        for (const bool repaired : {false, true}) {
            CAPTURE(repaired);
            Menu game(dir, mode);
            to_races(game, 'n');
            game.session.new_game_rule_options.clear();
            if (repaired) {
                game.session.new_game_rule_options.emplace_back("fix.ui.race_selection_custom_button");
            }
            click(game.stack, kCustomButton);
            click(game.stack, kPicture);
            click(game.stack, kAcceptSheet);
            REQUIRE(game.stack.top()->name() == "ruler-name");
            press(game.stack, ui::Key::escape);
            CHECK(sheet_of(game).race.picks_left(app::new_game_race_rules(game.session)) >= 0);
            press(game.stack, ui::Key::escape);
            REQUIRE(game.stack.top()->name() == "race-select");
            CHECK((drawn(game) == fresh) == (repaired || !classic));
        }

        // Two people at one computer: each gets his own sheet back, and the game has the race of each.
        {
            Menu game(dir, mode);
            to_races(game, 'm');
            fill_sheet(game);
            const auto first = sheet_of(game).race.to_picks();
            click(game.stack, kAcceptSheet);
            press(game.stack, ui::Key::escape);
            CHECK(sheet_of(game).race.to_picks() == first);
            CHECK(sheet_of(game).name == typed);
            click(game.stack, kAcceptSheet);
            press(game.stack, ui::Key::enter);
            click(game.stack, kBanner);
            click(game.stack, {318, 228});  // one more human
            REQUIRE(game.stack.top()->name() == "race-select");
            click(game.stack, kCustomButton);
            click(game.stack, {400, 158});
            const auto second = sheet_of(game).race.to_picks();
            const std::string shown = sheet_of(game).name;
            CHECK(second != first);
            // Step by step back to the list of the people: what the first one chose is still there.
            click(game.stack, kAcceptSheet);
            for (const char* screen : {"ruler-name", "custom-race", "race-select"}) {
                CHECK(game.stack.top()->name() == screen);
                press(game.stack, ui::Key::escape);
            }
            REQUIRE(game.stack.top()->name() == "hotseat-setup");
            click(game.stack, {318, 228});
            REQUIRE(game.stack.top()->name() == "race-select");
            click(game.stack, kCustomButton);
            click(game.stack, {400, 158});
            CHECK(sheet_of(game).race.to_picks() == second);
            click(game.stack, kAcceptSheet);
            press(game.stack, ui::Key::enter);
            press(game.stack, ui::Key::escape);  // banner page, name box
            REQUIRE(game.stack.top()->name() == "ruler-name");
            press(game.stack, ui::Key::escape);
            CHECK(sheet_of(game).race.to_picks() == second);
            CHECK(sheet_of(game).name == shown);
            click(game.stack, kAcceptSheet);
            press(game.stack, ui::Key::enter);
            click(game.stack, {260, 180});
            click(game.stack, {318, 265});  // begin, and YES to the question
            click(game.stack, {260, 314});
            REQUIRE(game.session.save != nullptr);
            REQUIRE(game.session.save->players.size() >= 2);
            CHECK(game.session.save->players[0].race == typed);
            CHECK(game.session.save->players[1].race == shown);
        }

        // A ready-made race: back to the races, as before.
        Menu ready(dir, mode);
        to_races(ready, 'n');
        click(ready.stack, kPicture);
        REQUIRE(ready.stack.top()->name() == "ruler-name");
        press(ready.stack, ui::Key::escape);
        CHECK(ready.stack.top()->name() == "race-select");
        CHECK(drawn(ready) == fresh);
    }
}

TEST_CASE("custom race: the rule gives the sheet its picks in the Remake, never in Classic (#1887, needs MOO2_LBX_DIR)",
          "[app][newgame][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    static constexpr render::Point kPicture{400, 110};
    for (const auto mode : {save::SidecarMode::classic, save::SidecarMode::modern}) {
        const bool classic = mode == save::SidecarMode::classic;
        CAPTURE(classic);
        for (const int budget : {0, 30}) {
            CAPTURE(budget);
            Menu game(dir, mode);
            to_races(game, 'n');
            // Put in by hand, also in Classic: the sheet has to leave it alone there by itself.
            game.session.new_game_rule_options.push_back("opt.newgame.race_picks_" + std::to_string(budget));
            click(game.stack, kCustomButton);
            click(game.stack, kPicture);
            REQUIRE(game.stack.top()->name() == "custom-race");
            const auto& sheet = dynamic_cast<const ui::CustomRaceScreen&>(*game.stack.top()).state();
            CHECK(sheet.race.limits.picks == (classic ? 10 : budget));
            click(game.stack, {100, 458});  // CLEAR
            const auto& cleared = dynamic_cast<const ui::CustomRaceScreen&>(*game.stack.top()).state();
            CHECK(cleared.race.picks_left(app::new_game_race_rules(game.session)) == (classic ? 10 : budget));
        }
    }
}
