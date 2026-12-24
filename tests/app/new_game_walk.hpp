// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// For data-gated tests that play the windows of a new game with clicks and keys.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "openmoo2/app/app.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace new_game_walk {

using namespace openmoo2;

// Enough passes of the screen clock for every fade.
inline void settle(ui::ScreenStack& stack) {
    for (int n = 0; n < 60; ++n) {
        stack.tick();
    }
}

// A key; a letter in upper case comes with shift.
inline void press(ui::ScreenStack& stack, ui::Key key, char c = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = key;
    e.shift = c >= 'A' && c <= 'Z';
    e.character = e.shift ? static_cast<char>(c - 'A' + 'a') : c;
    stack.handle(e);
    settle(stack);
}

// A click with the left button.
inline void click(ui::ScreenStack& stack, render::Point at) {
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
inline void choose_custom_race(ui::ScreenStack& stack, render::Point picture, const std::string* name,
                               render::Point banner) {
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

// The main menu of a session in one mode.
struct Menu {
    app::Options options{};
    app::Session session{};
    ui::ScreenStack stack{};

    Menu(const std::string& dir, save::SidecarMode mode) {
        options.data_dir = dir;
        options.seed = 7;
        auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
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

}  // namespace new_game_walk
