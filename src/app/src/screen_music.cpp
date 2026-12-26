// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tells the music which screen is in front (screen_music.hpp).
#include "openmoo2/app/screen_music.hpp"

namespace openmoo2::app {
namespace {

// The screen that chooses the music. The Rules window has the menu's music; over a page of the settings (F10 in a
// battle) the music goes on.
const ui::Screen* chooser(ui::ScreenStack& stack) {
    return stack.empty() || stack.has("settings") ? nullptr : stack.top();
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
