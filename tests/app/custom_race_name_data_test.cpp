// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Data-gated: the name typed for a custom race is the race's name in the game (#801). The windows of a new game are
// played with clicks and keys, alone and with two humans at one computer, in both modes. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// Enough passes of the screen clock for every fade.
void settle(ui::ScreenStack& stack) {
    for (int n = 0; n < 60; ++n) {
        stack.tick();
    }
}

// A key; a letter in upper case comes with shift.
void press(ui::ScreenStack& stack, ui::Key key, char c = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    e.shift = c >= 'A' && c <= 'Z';
    e.character = e.shift ? static_cast<char>(c - 'A' + 'a') : c;
    stack.handle(e);
    settle(stack);
}

// A click with the left button.
void click(ui::ScreenStack& stack, render::Point at) {
    UNSCOPED_INFO("click " << at.x << "," << at.y << " on " << stack.top()->name());
    ui::InputEvent e;
    e.pos = at;
    e.type = ui::InputEvent::Type::mouse_move;
    stack.handle(e);
    e.button = ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    stack.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    stack.handle(e);
    settle(stack);
}

// From the choice of the race to the banner: a custom race with the picture at `picture`, its name typed over the shown
// one (kept as shown when `name` is null), the ruler's name as shown.
void choose_custom_race(ui::ScreenStack& stack, render::Point picture, const std::string* name, render::Point banner) {
    click(stack, {537, 398});  // the custom race
    click(stack, picture);
    INFO("screen " << stack.top()->name());
    if (name != nullptr) {
        click(stack, {320, 22});
        for (int n = 0; n < 16; ++n) {
            press(stack, ui::Key::backspace);
        }
        for (const char c : *name) {
            press(stack, ui::Key::character, c);
        }
    }
    click(stack, {540, 458});  // ACCEPT
    press(stack, ui::Key::enter);
    click(stack, banner);
}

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

// The main menu of a session in one mode.
struct Menu {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};

    Menu(const std::string& dir, save::SidecarMode mode) {
        options.data_dir = dir;
        options.seed = 7;
        auto rules = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        session.rules = std::make_shared<content::GameRules>(std::move(*rules));
        session.game_mode = mode;
        session.program_mode = mode;
        auto menu = app::open_main_menu(options, session);
        REQUIRE(menu.has_value());
        stack.push(std::move(*menu));
        settle(stack);
    }
};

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
