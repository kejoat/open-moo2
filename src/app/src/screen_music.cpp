// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tells the music which screen is in front (screen_music.hpp).
#include "openmoo2/app/screen_music.hpp"

#include <algorithm>
#include <string_view>

namespace openmoo2::app {
namespace {

// The screen that chooses the music. The Rules window has the menu's music; over a page of the settings (F10 in a
// battle) the music goes on. So it does over a room in which somebody of a campaign speaks: help, a question.
const ui::Screen* chooser(ui::ScreenStack& stack) {
    if (stack.empty() || stack.has("settings")) {
        return nullptr;
    }
    const auto names = stack.names();
    const bool over_room =
        std::any_of(names.begin(), names.end() - 1, [](std::string_view name) { return name.starts_with("room-"); });
    return over_room ? nullptr : stack.top();
}

}  // namespace

void tick_screens(ui::ScreenStack& stack, audio::GameAudio& music) {
    if (const ui::Screen* top = chooser(stack)) {
        music.pass_screen(top->name(), top->music_theme());
    }
    stack.tick();
}

void music_of_screens(ui::ScreenStack& stack, audio::GameAudio& music) {
    if (const ui::Screen* top = chooser(stack)) {
        music.follow_screen(top->name(), top->music_theme());
    }
}

}  // namespace openmoo2::app
