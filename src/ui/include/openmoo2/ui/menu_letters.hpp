// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The words on the buttons of the Remake's menus (#538, #539, docs/design/menus.md): what they say, how their letters
// are drawn and where they stand. Everything about them is in this file and menu_letters.cpp (the second lettering of
// the game menu: menu_different_text.cpp) and nowhere else, so a stroke, a width, a word or a place is changed in one
// spot. The letters are our own drawing from measures taken of the original's painted words; nothing of its pictures is
// in here.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/settings_pages.hpp"

namespace openmoo2::ui {

// ---- the words --------------------------------------------------------------------------------------------------

// Every word of the three menus. The six groups of settings stand in the order of their pages.
enum class MenuWord : std::uint8_t {
    continue_game,
    load_game,
    new_game,
    campaign,
    multi_player,
    options,
    mods,
    hall_of_fame,
    quit_game,
    save,
    load,
    graphics,
    sound,
    gameplay,
    controls,
    interface_word,
    accessibility,
    back,
    cancel,
};
inline constexpr std::size_t kMenuWords = 19;
[[nodiscard]] Bilingual menu_word(MenuWord word) noexcept;
// The page of the settings behind a word, none for the others.
[[nodiscard]] std::optional<SettingsPage> menu_page(MenuWord word) noexcept;
// One or two sentences for the pointer and the right button, and the heading above them; empty for the words that need
// none. Those of the pages are the pages' own (settings_pages.hpp).
[[nodiscard]] Bilingual menu_word_about(MenuWord word) noexcept;
[[nodiscard]] Bilingual menu_word_title(MenuWord word) noexcept;

// ---- places -----------------------------------------------------------------------------------------------------

// Main menu: the nine rows of the monitor on the 640 x 480 picture, top to bottom. `height`: of the row's picture.
struct MainMenuRow {
    MenuWord word{};
    std::int32_t y = 0;
    std::int32_t height = 0;
};
inline constexpr std::array<MainMenuRow, 9> kMainMenuRows{{{MenuWord::continue_game, 138, 23},
                                                           {MenuWord::load_game, 161, 22},
                                                           {MenuWord::new_game, 183, 23},
                                                           {MenuWord::campaign, 206, 23},
                                                           {MenuWord::multi_player, 229, 22},
                                                           {MenuWord::options, 251, 23},
                                                           {MenuWord::mods, 274, 23},
                                                           {MenuWord::hall_of_fame, 297, 23},
                                                           {MenuWord::quit_game, 320, 22}}};

// Game menu: the wider panel on the 640 x 480 picture and its buttons two by two, counted from the panel's corner.
inline constexpr std::int32_t kGameMenuWider = 28;        // the panel
inline constexpr std::int32_t kGameMenuButtonWider = 14;  // a button
inline constexpr std::array<MenuWord, 12> kGameMenuWords{
    MenuWord::save,           MenuWord::load,          MenuWord::new_game, MenuWord::quit_game,
    MenuWord::graphics,       MenuWord::sound,         MenuWord::gameplay, MenuWord::controls,
    MenuWord::interface_word, MenuWord::accessibility, MenuWord::mods,     MenuWord::back};
[[nodiscard]] render::Point game_menu_button_at(std::size_t index) noexcept;

// Options screen: the console on the 640 x 480 picture; the six buttons and the lower one, counted from its corner.
inline constexpr render::Point kOptionsConsoleAt{79, 106};
inline constexpr std::array<MenuWord, 7> kOptionsWords{
    MenuWord::graphics,       MenuWord::sound,         MenuWord::gameplay, MenuWord::controls,
    MenuWord::interface_word, MenuWord::accessibility, MenuWord::cancel};
[[nodiscard]] render::Point options_button_at(std::size_t index) noexcept;

// ---- the letters ------------------------------------------------------------------------------------------------

// The four kinds of painted words the letters follow.
enum class MenuLetters : std::uint8_t {
    monitor,    // the main menu: heavy and wide
    game_menu,  // narrow and upright
    console,    // the buttons of the options screen
    title,      // its title plate
};

// A word on its button: how much of each pixel is letter (0 .. kLetterFull), row by row. `at` = the first pixel from
// the button's corner.
struct PlacedWord {
    render::Point at{};
    render::Size size{};
    std::vector<std::uint8_t> cover{};
    std::int32_t width = 0;  // of the word itself, rounded up
    [[nodiscard]] std::int32_t cover_at(std::int32_t x, std::int32_t y) const noexcept {
        return x < 0 || y < 0 || x >= size.w || y >= size.h
                   ? 0
                   : cover[static_cast<std::size_t>(y) * static_cast<std::size_t>(size.w) +
                           static_cast<std::size_t>(x)];
    }
};

// Whether every letter of the word has a drawing: capitals A to Z, the umlauts, space and hyphen.
[[nodiscard]] bool can_letter_menu(std::string_view utf8) noexcept;
// The word (capitals, UTF-8) in the middle of a button of this size. `half_top` = where its capitals begin, in half
// pixels; unset = in the middle of the height too.
[[nodiscard]] PlacedWord place_menu_word(std::string_view utf8, MenuLetters letters, render::Size button,
                                         std::optional<std::int32_t> half_top = std::nullopt);
// A word of the game menu in the second lettering (#2978, setting `different_text`, menu_different_text.cpp) on a
// button of this size that is not held. Its cover counts in tenths.
[[nodiscard]] PlacedWord place_different_word(std::string_view utf8, render::Size button);
// Columns a word of this kind may take on its button.
[[nodiscard]] std::int32_t menu_word_room(MenuLetters letters) noexcept;

}  // namespace openmoo2::ui
