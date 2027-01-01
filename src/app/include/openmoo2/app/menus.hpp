// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The Remake's menus in the running program (#538, #539, docs/design/menus.md): the options screen behind the main
// menu's button, what F10 opens, the pages of the settings behind the buttons, and the words that explain a button.
// Classic has none of this.
#include <memory>
#include <optional>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::app {

// The language of the Remake's menus; unset in Classic, which keeps the original's.
[[nodiscard]] std::optional<Language> menu_language(const Session& session);

// The options screen. Errors name the missing data; `session` must outlive the screen.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> open_options_screen(Session& session);

// The page of the settings behind a button of the menus, over the open screen; closing it leads back there.
// `over_map`: nothing but the map lies below the menu. Only then MODS leads to the scripts of this game and their
// pages, which open over no question; else, and in a game without scripts, to the window Mods.
[[nodiscard]] ui::Transition open_menu_page(Session& session, ui::MenuWord page, bool over_map = false);

// The help box of a button that the player's own help texts do not know.
[[nodiscard]] ui::Transition explain_menu_word(Session& session, ui::MenuWord word);

// Whether the screen is one of the menus with the buttons of the settings, which take F10 themselves.
[[nodiscard]] bool is_menu_of_settings(const ui::Screen& screen) noexcept;
// Whether F10 opens a menu of the settings now. Not during a fade, a film or over a help box, not on such a menu or
// over a question it asks, and not over a page that is open further down (its rules, its keys): that one still holds
// the older values.
[[nodiscard]] bool settings_may_open(ui::ScreenStack& stack);
// Whether the galaxy map is the lowest screen of the running game and only windows of the settings lie over it. What
// lies under the map does not count: a game that was begun from the main menu stands over the windows that began it.
[[nodiscard]] bool only_map_open(const ui::ScreenStack& stack);
// What F10 opens over `top`: in a game the game menu (away from the map without saving, loading, a new game and
// quitting), else the options screen. It stays when they cannot be made: Classic, or pictures of another size (a mod).
[[nodiscard]] ui::Transition open_menu_of_settings(Session& session, const ui::Screen& top);
[[nodiscard]] ui::Transition open_menu_of_settings(Session& session, bool over_map);

// The tooltip of a button of these menus at a point of the screen; empty = none.
[[nodiscard]] std::string menu_tooltip(const ui::Screen& top, render::Point at, Language language);

}  // namespace openmoo2::app
