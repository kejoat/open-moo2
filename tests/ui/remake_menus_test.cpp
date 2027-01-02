// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's menus without game data (#538, #539): the words have room and drawings, the buttons lie where they
// should, mouse and keys press them, dimmed ones do nothing, and the art of Classic has none of it.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "click_parts.hpp"
#include "key_walk.hpp"
#include "letter_holes.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/core/setting_places.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/game_menu.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/menu_letters.hpp"
#include "openmoo2/ui/menu_pictures.hpp"
#include "openmoo2/ui/new_game_screens.hpp"
#include "openmoo2/ui/options_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using ui::MenuWord;

namespace {

// A one-colour picture.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour = 9) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), colour);
    return s;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point p, ui::MouseButton b = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = p;
    e.button = b;
    return e;
}
ui::InputEvent key(ui::Key k, char c = '\0') {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}
ui::InputEvent f10() {
    ui::InputEvent e = key(ui::Key::function);
    e.number = 10;
    return e;
}
ui::Transition click(ui::Screen& screen, render::Point at) {
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, at));
    return screen.handle(mouse(ui::InputEvent::Type::mouse_up, at));
}

// Art of the three menus without content.
std::shared_ptr<const ui::MainMenuArt> main_art(bool remake) {
    auto art = std::make_shared<ui::MainMenuArt>();
    for (auto& faces : art->buttons) {
        faces.fill(block(153, 22));
    }
    if (remake) {
        auto own = std::make_shared<ui::RemakeMainMenu>();
        for (std::size_t row = 0; row < own->buttons.size(); ++row) {
            own->buttons[row].fill(block(153, ui::kMainMenuRows[row].height));
        }
        art->remake = std::move(own);
    }
    return art;
}
std::shared_ptr<const ui::GameMenuArt> game_art() {
    auto art = std::make_shared<ui::GameMenuArt>();
    art->panels.fill(block(279, 378));
    art->main_buttons.fill({block(91, 28), block(91, 28)});
    art->fonts = std::make_shared<render::FontSet>();
    auto own = std::make_shared<ui::RemakeGameMenu>();
    own->panel = block(279 + ui::kGameMenuWider, 378);
    for (auto& faces : own->buttons) {
        faces.fill(block(91 + ui::kGameMenuButtonWider, 28));
    }
    art->remake = std::move(own);
    return art;
}
std::shared_ptr<const ui::OptionsScreenArt> options_art() {
    auto art = std::make_shared<ui::OptionsScreenArt>();
    art->base.console = block(640, 480);
    art->console = block(482, 268);
    for (auto& faces : art->buttons) {
        faces.fill(block(155, 24));
    }
    return art;
}

render::Point middle(render::Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
// The middle of a button of the game menu's first page and of the options screen.
render::Point game_button(std::size_t b) {
    const render::Point at = ui::game_menu_button_at(b);
    return {130 + at.x + 50, 25 + at.y + 14};
}
render::Point options_button(std::size_t b) {
    const render::Point at = ui::options_button_at(b);
    return {ui::kOptionsConsoleAt.x + at.x + 60, ui::kOptionsConsoleAt.y + at.y + 12};
}

// A menu that does not move, and what its buttons called.
struct Game {
    std::vector<std::string> calls{};
    bool over_map = false;  // what the last page was told
    ui::GameMenuScreen menu{game_art(), still(), actions()};

private:
    static ui::GameMenuState still() {
        ui::GameMenuState s;
        s.options.animations = false;
        return s;
    }
    ui::GameMenuActions actions() {
        ui::GameMenuActions a;
        a.page = [this](MenuWord w, bool map) {
            over_map = map;
            return note(std::string{ui::menu_word(w).en});
        };
        a.explain = [this](MenuWord w) { return note("? " + std::string{ui::menu_word(w).en}); };
        a.new_game = [this] { return note("new"); };
        a.quit = [this] { return note("quit"); };
        return a;
    }
    ui::Transition note(std::string what) {
        calls.push_back(std::move(what));
        return ui::Transition::stay();
    }
};
const std::vector<std::string> kPages{"GRAPHICS", "SOUND", "GAMEPLAY", "CONTROLS", "INTERFACE", "ACCESSIBILITY"};

}  // namespace

TEST_CASE("main menu: during the opening the letters of Options, Campaign and Mods do what the buttons do (#913)",
          "[ui][menus]") {
    for (const auto& [letter, button] :
         {std::pair{'o', ui::MenuButton::options}, std::pair{'a', ui::MenuButton::campaign},
          std::pair{'d', ui::MenuButton::mods}}) {
        CAPTURE(letter);
        for (const bool remake : {true, false}) {
            CAPTURE(remake);
            std::vector<ui::MenuButton> pressed;
            ui::MainMenuScreen menu(main_art(remake), [&pressed](ui::MenuButton b) {
                pressed.push_back(b);
                return ui::Transition::stay();
            });
            menu.start_opening(nullptr, remake);
            menu.handle(key(ui::Key::character, letter));
            CHECK(menu.state().opening.has_value() == !remake);
            CHECK(pressed == (remake ? std::vector{button} : std::vector<ui::MenuButton>{}));
        }
    }
}

// What a letter presses on the Remake's menu with every button there, finished or while it is still opening.
std::vector<ui::MenuButton> pressed_by_letter(char letter, bool opening) {
    std::vector<ui::MenuButton> pressed;
    ui::MainMenuScreen menu(main_art(true), [&pressed](ui::MenuButton b) {
        pressed.push_back(b);
        return ui::Transition::stay();
    });
    for (std::size_t b = 0; b < ui::kAllMenuButtons; ++b) {
        menu.set_enabled(static_cast<ui::MenuButton>(b), true);
    }
    if (opening) {
        menu.start_opening(nullptr, true);
    }
    menu.handle(key(ui::Key::character, letter));
    return pressed;
}

TEST_CASE("main menu of the Remake: each letter does the same while the menu opens (#2210)", "[ui][menus]") {
    for (char c = 'a'; c <= 'z'; ++c) {
        CAPTURE(c);
        CHECK(pressed_by_letter(c, true) == pressed_by_letter(c, false));
    }
}

TEST_CASE("keys: an own key on any letter of the main menu is told (#2209)", "[ui][menus][keys]") {
    const auto row =
        static_cast<std::size_t>(std::ranges::find(kKeyActions, "quick_load", &KeyAction::id) - kKeyActions.begin());
    std::size_t letters = 0;
    for (char c = 'a'; c <= 'z'; ++c) {
        CAPTURE(c);
        if (pressed_by_letter(c, false).empty()) {
            continue;
        }
        ++letters;
        KeyBindings keys;
        keys.keys[row][0] = key_of(c);
        const auto hidden = ui::hidden_letters(keys, row, 0, Language::english);
        CHECK(std::ranges::find(hidden, "main menu") != hidden.end());
    }
    CHECK(letters == ui::kAllMenuButtons);
}

TEST_CASE("menu words: every word has letters and room, in both languages", "[ui][menus]") {
    const auto check = [](MenuWord word, ui::MenuLetters letters, render::Size button) {
        for (const Language l : {Language::english, Language::german}) {
            const std::string text{ui::menu_word(word).in(l)};
            INFO(text);
            REQUIRE_FALSE(text.empty());
            CHECK(ui::can_letter_menu(text));
            const ui::PlacedWord drawn = ui::place_menu_word(text, letters, button);
            CHECK(drawn.width <= ui::menu_word_room(letters));
            CHECK(drawn.at.x >= 0);
            CHECK(drawn.at.x + drawn.size.w <= button.w);
            CHECK(std::abs(2 * drawn.at.x + drawn.size.w - button.w) <= 2);  // in the middle, to a pixel
            CHECK(std::ranges::any_of(drawn.cover, [](std::uint8_t c) { return c == ui::kLetterFull; }));
        }
    };
    for (const ui::MainMenuRow& row : ui::kMainMenuRows) {
        check(row.word, ui::MenuLetters::monitor, {153, row.height});
    }
    for (const MenuWord word : ui::kGameMenuWords) {
        check(word, ui::MenuLetters::game_menu, {105, 28});
    }
    for (const MenuWord word : ui::kOptionsWords) {
        check(word, ui::MenuLetters::console, {155, 24});
    }
    check(MenuWord::options, ui::MenuLetters::title, {482, 39});
    CHECK_FALSE(ui::can_letter_menu("A1"));
}

TEST_CASE("menu words: every letter has a drawing unlike all others", "[ui][menus]") {
    for (const auto letters : {ui::MenuLetters::monitor, ui::MenuLetters::game_menu, ui::MenuLetters::console}) {
        std::set<std::vector<std::uint8_t>> seen;
        for (char c = 'A'; c <= 'Z'; ++c) {
            INFO("letter " << c << ", kind " << static_cast<int>(letters));
            CHECK(seen.insert(ui::place_menu_word(std::string(1, c), letters, {40, 23}).cover).second);
        }
        // The dots of an umlaut stand above the letter.
        const ui::PlacedWord u = ui::place_menu_word("U", letters, {40, 23});
        const ui::PlacedWord dotted = ui::place_menu_word("Ü", letters, {40, 23});
        CHECK(std::ranges::none_of(std::views::iota(0, u.size.w), [&](int x) { return u.cover_at(x, 1) > 0; }));
        CHECK(std::ranges::any_of(std::views::iota(0, u.size.w), [&](int x) { return dotted.cover_at(x, 1) > 0; }));
    }
}

TEST_CASE("menu words: the holes of A, B, P and R stay open on the metal buttons (#2344)", "[ui][menus]") {
    struct Row {
        std::string_view letter;
        std::int32_t least;  // pixels of plain metal inside the letter
    };
    constexpr std::array<Row, 7> kRows{{{"A", 4}, {"Ä", 4}, {"B", 6}, {"P", 3}, {"R", 2}, {"D", 6}, {"Ö", 6}}};
    for (const auto letters : {ui::MenuLetters::game_menu, ui::MenuLetters::console}) {
        for (const std::int32_t half_top : {10, 11}) {  // both places a painted word has: on a row and between two
            for (const Row& row : kRows) {
                const ui::PlacedWord w = ui::place_menu_word(row.letter, letters, {40, 28}, half_top);
                std::string drawn;
                for (std::int32_t y = 0; y < w.size.h; ++y) {
                    for (std::int32_t x = 0; x < w.size.w; ++x) {
                        drawn += "0123456789abcdefX"[w.cover_at(x, y)];
                    }
                    drawn += '\n';
                }
                INFO(row.letter << ", kind " << static_cast<int>(letters) << ", half row " << half_top << "\n"
                                << drawn);
                constexpr std::int32_t kFree = 2;  // sixteenths of a pixel
                CHECK(letter_holes::free_pixels(
                          w.size.w, w.size.h, [&](std::int32_t x, std::int32_t y) { return w.cover_at(x, y); },
                          kFree) >= row.least);
            }
        }
    }
}

TEST_CASE("menu words: on the monitor long words are as wide as the painted ones, short ones stay short",
          "[ui][menus]") {
    const auto width = [](std::string_view word) {
        return ui::place_menu_word(word, ui::MenuLetters::monitor, {153, 23}).width;
    };
    // The painted words are 127 columns wide.
    for (const std::string_view word : {"MULTIPLAYER", "CAMPAIGN", "KAMPAGNE", "OPTIONEN", "FORTSETZEN", "SPIEL LADEN",
                                        "NEUES SPIEL", "MEHRSPIELER", "RUHMESHALLE"}) {
        INFO(word);
        CHECK(width(word) >= 125);
        CHECK(width(word) <= 127);
    }
    CHECK(width("MODS") < 70);
    CHECK(width("OPTIONS") < 110);
}

TEST_CASE("menu words: a last Y stands as close as other letters do", "[ui][menus]") {
    for (const std::string_view word : {"GAMEPLAY", "ACCESSIBILITY"}) {
        INFO(word);
        const ui::PlacedWord w = ui::place_menu_word(word, ui::MenuLetters::game_menu, {105, 28});
        constexpr std::int32_t kWide = 6;  // the Y
        std::int32_t least = 100;
        for (std::int32_t y = 0; y < w.size.h; ++y) {
            // The empty pixels left of the Y's arm.
            std::int32_t x = w.width - kWide;
            while (x < w.width && w.cover_at(x, y) < 4) {
                ++x;
            }
            if (x == w.width) {
                continue;
            }
            std::int32_t gap = 0;
            for (--x; x >= 0 && w.cover_at(x, y) < 4; --x) {
                ++gap;
            }
            least = std::min(least, gap);
        }
        CHECK(least <= 1);
    }
}

namespace {

// How hard the letters on a button are: of the steps in brightness from a pixel to the one at its right, the percent
// that go from dark to the plain metal at once (#1885). `light`: brightness 0 .. 255 of a pixel. The rows and columns
// of the word only.
template <class Light>
std::int32_t hard_steps(std::int32_t width, const Light& light) {
    constexpr std::int32_t kStep = 20, kHard = 85, kTop = 8, kBottom = 21, kBeside = 14;
    std::int32_t steps = 0;
    std::int32_t hard = 0;
    for (std::int32_t y = kTop; y < kBottom; ++y) {
        for (std::int32_t x = kBeside; x + 1 < width - kBeside; ++x) {
            const std::int32_t step = std::abs(light(x + 1, y) - light(x, y));
            steps += step > kStep ? 1 : 0;
            hard += step > kHard ? 1 : 0;
        }
    }
    return steps == 0 ? 100 : 100 * hard / steps;
}
constexpr std::int32_t light_of(const formats::Vga6& c) {
    return 4 * (c.r * 30 + c.g * 59 + c.b * 11) / 100;
}

}  // namespace

TEST_CASE("game menu of the Remake: our letters end softly, with light at their right and below (#1885)",
          "[ui][menus]") {
    CHECK(ui::kLetterSoftness == 2);  // two thirds of the way to soft, for all painted buttons (S176, #2344)
    // Grey values as colours; every button is plain metal.
    formats::Vga6Palette palette{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        palette[i] = {v, v, v};
    }
    constexpr std::int16_t kMetal = 28;
    const auto plain = [](std::int32_t w, std::int32_t h) { return ui::PixelImage({w, h}, kMetal); };
    ui::GameMenuSource source;
    source.panel = plain(279, 378);
    for (std::int16_t i = 0; i < 64; ++i) {
        source.panel.set(i, 0, i);
    }
    for (auto& faces : source.buttons) {
        faces.fill(plain(91, 28));
    }
    source.dimmed.fill(plain(91, 28));
    const ui::GameMenuPictures made = ui::make_game_menu_pictures(source, palette, Language::german);
    for (std::size_t b = 0; b < made.buttons.size(); ++b) {
        CAPTURE(b);
        const ui::PixelImage& button = made.buttons.at(b).at(static_cast<std::size_t>(ui::MenuLook::plain));
        const auto light = [&](std::int32_t x, std::int32_t y) { return 4 * std::int32_t{button.at(x, y)}; };
        CHECK(hard_steps(button.size.w, light) <= 50);
        std::int32_t wrong = 0;
        std::int32_t lit = 0;
        for (std::int32_t y = 1; y < button.size.h; ++y) {
            for (std::int32_t x = 1; x + 1 < button.size.w; ++x) {
                // The faint light on the other sides, one step, is what is left of the hard letters.
                const bool lighter = button.at(x, y) > kMetal + 1;
                lit += lighter ? 1 : 0;
                wrong += lighter && button.at(x - 1, y) >= kMetal && button.at(x, y - 1) >= kMetal ? 1 : 0;
            }
        }
        CHECK(lit > 20);
        CHECK(wrong == 0);  // full light only where a letter is at the left or above
    }
}

namespace {

// The greys 0 .. 63 as colours, and the orange of a held word.
constexpr std::int16_t kOrangePaint = 64;
formats::Vga6Palette greys_and_orange() {
    formats::Vga6Palette palette{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        palette[i] = {v, v, v};
    }
    palette[kOrangePaint] = {63, 34, 0};
    return palette;
}

// A made-up button: metal with light that fades from both ends into the place of the word, and hard strokes on it.
ui::PixelImage shining_button(std::int16_t metal, std::int16_t letters, std::int32_t down) {
    constexpr std::int32_t kFade = 24, kMiddle = 13;
    ui::PixelImage out({91, 28}, metal);
    for (std::int32_t y = 0; y < out.size.h; ++y) {
        for (std::int32_t x = 0; x < out.size.w; ++x) {
            const std::int32_t from_end = std::min(x, out.size.w - 1 - x);
            const std::int32_t rows = std::min(y, out.size.h - 1 - y);  // the light is strongest in the middle rows
            out.set(x, y, static_cast<std::int16_t>(metal + std::max(kFade - from_end, 0) * rows / kMiddle));
            const bool stroke = y >= 9 + down && y < 19 + down && x >= 21 && x < 70 && (x / 3) % 2 == 1;
            if (stroke) {
                out.set(x, y, letters);
            }
        }
    }
    return out;
}

// The greatest step of the brightness from a column to the next one between x0 and x1 that stands alone: how far it
// goes beyond the steps on both sides of it. Each step is the mean of the word's rows, so that single pixels do not
// count. A line down the face is one, a slope is none.
template <class Light>
std::int32_t lonely_step(const Light& light, std::int32_t x0, std::int32_t x1) {
    constexpr std::int32_t kTop = 10, kBottom = 19;
    const auto step = [&](std::int32_t x) {
        std::int32_t sum = 0;
        for (std::int32_t y = kTop; y < kBottom; ++y) {
            sum += light(x + 1, y) - light(x, y);
        }
        return sum / (kBottom - kTop);
    };
    std::int32_t most = 0;
    for (std::int32_t x = x0; x < x1; ++x) {
        most = std::max(most, std::abs(step(x)) - std::max(std::abs(step(x - 1)), std::abs(step(x + 1))));
    }
    return most;
}

// The columns beside our words on a button of 105 columns: there the place of the painted word began and ended.
constexpr std::int32_t kBesideLeft = 11, kBesideLeftEnd = 18, kBesideRight = 86, kBesideRightEnd = 95;

// The plain rows between the two groups of buttons on the Remake's panel.
constexpr std::int32_t kStrip = 124, kStripEnd = 163;

}  // namespace

TEST_CASE("game menu of the Remake: the light of a button runs on behind the word without an edge (#3033)",
          "[ui][menus]") {
    const formats::Vga6Palette palette = greys_and_orange();
    constexpr std::int16_t kMetal = 28, kDark = 2, kDimmedMetal = 15;
    ui::GameMenuSource source;
    source.panel = ui::PixelImage({279, 378}, kMetal);
    for (std::int16_t i = 0; i < 64; ++i) {
        source.panel.set(i, 0, i);
    }
    for (auto& faces : source.buttons) {
        faces = {shining_button(kMetal, kDark, 0), shining_button(kMetal, kOrangePaint, 2)};
    }
    source.dimmed.fill(shining_button(kDimmedMetal, kDark, 0));
    const ui::GameMenuPictures made = ui::make_game_menu_pictures(source, palette, Language::german);
    for (std::size_t b = 0; b < made.buttons.size(); ++b) {
        if (ui::kGameMenuWords.at(b) == ui::MenuWord::accessibility) {
            continue;  // its word is as wide as the face
        }
        for (std::size_t look = 0; look < ui::kMenuLooks; ++look) {
            CAPTURE(b, look);
            const ui::PixelImage& button = made.buttons.at(b).at(look);
            const auto light = [&](std::int32_t x, std::int32_t y) {
                return light_of(palette[static_cast<std::size_t>(std::max<std::int16_t>(button.at(x, y), 0))]);
            };
            CHECK(lonely_step(light, kBesideLeft, kBesideLeftEnd) <= 4);
            CHECK(lonely_step(light, kBesideRight, kBesideRightEnd) <= 4);
            // The ends stay as they are painted.
            const ui::PixelImage& painted =
                look == static_cast<std::size_t>(ui::MenuLook::dimmed) ? source.dimmed[0] : source.buttons[0].at(look);
            std::int32_t changed = 0;
            for (std::int32_t y = 0; y < painted.size.h; ++y) {
                for (std::int32_t x = 0; x < kBesideLeft; ++x) {
                    changed += button.at(x, y) == painted.at(x, y) ? 0 : 1;
                    changed += button.at(button.size.w - 1 - x, y) == painted.at(painted.size.w - 1 - x, y) ? 0 : 1;
                }
            }
            CHECK(changed == 0);
        }
    }
}

TEST_CASE("game menu of the Remake: the second lettering has every letter, its height and its gaps (#2978)",
          "[ui][menus]") {
    constexpr render::Size kButton{105, 28};
    constexpr std::int32_t kAllInk = 10, kRows = 10;
    constexpr std::int32_t kAbove = 2;  // rows over the capitals
    // The widths of the chosen sample, in the order of the menu.
    constexpr std::array<std::array<std::int32_t, 12>, 2> kWidths{
        {{59, 59, 57, 58, 53, 34, 56, 54, 56, 76, 30, 42}, {57, 32, 63, 45, 38, 31, 27, 61, 43, 76, 30, 42}}};
    for (const Language language : {Language::english, Language::german}) {
        for (std::size_t b = 0; b < ui::kGameMenuWords.size(); ++b) {
            const std::string_view word = ui::menu_word(ui::kGameMenuWords.at(b)).in(language);
            INFO(word);
            const ui::PlacedWord placed = ui::place_different_word(word, kButton);
            CHECK(placed.width == kWidths.at(static_cast<std::size_t>(language)).at(b));
            CHECK(placed.at.x >= 10);
            CHECK(placed.at.x + placed.width <= 96);
            CHECK(placed.at.y + kAbove == 9);
            CHECK(placed.cover.size() == static_cast<std::size_t>(placed.size.w * placed.size.h));
            CHECK(std::ranges::max(placed.cover) == kAllInk);
            // Every sign has a drawing: one between two letters would leave a wide gap.
            std::int32_t empty = 0, widest = 0, rows = 0;
            for (std::int32_t x = 0; x < placed.size.w; ++x) {
                bool ink = false;
                for (std::int32_t y = 0; y < placed.size.h; ++y) {
                    ink = ink || placed.cover_at(x, y) > 0;
                }
                empty = ink ? 0 : empty + 1;
                widest = std::max(widest, empty);
            }
            const std::size_t space = word.find(' ');
            const bool open = space != std::string_view::npos &&
                              std::string_view{"WTS"}.find(word[space - 1]) != std::string_view::npos;
            CHECK(widest == (space == std::string_view::npos ? 1 : open ? 4 : 3));
            for (std::int32_t y = kAbove; y < kAbove + kRows; ++y) {
                bool ink = false;
                for (std::int32_t x = 0; x < placed.size.w; ++x) {
                    ink = ink || placed.cover_at(x, y) > 0;
                }
                rows += ink ? 1 : 0;
            }
            CHECK(rows == kRows);
        }
    }
}

TEST_CASE("game menu of the Remake: the second lettering on plain, held and dimmed metal (#2978)", "[ui][menus]") {
    const formats::Vga6Palette palette = greys_and_orange();
    constexpr std::int16_t kMetal = 28, kDimmedMetal = 15;
    ui::GameMenuSource source;
    source.panel = ui::PixelImage({279, 378}, kMetal);
    for (std::int16_t i = 0; i < 64; ++i) {
        source.panel.set(i, 0, i);
    }
    source.panel.set(64, 0, kOrangePaint);
    for (auto& faces : source.buttons) {
        faces.fill(ui::PixelImage({91, 28}, kMetal));
    }
    source.dimmed.fill(ui::PixelImage({91, 28}, kDimmedMetal));
    for (const Language language : {Language::english, Language::german}) {
        const ui::GameMenuPictures usual = ui::make_game_menu_pictures(source, palette, language);
        const ui::GameMenuPictures off =
            ui::make_game_menu_pictures(source, palette, language, ui::kLetterSoftness, false);
        const ui::GameMenuPictures on =
            ui::make_game_menu_pictures(source, palette, language, ui::kLetterSoftness, true);
        CHECK(off.panel.pixels == usual.panel.pixels);
        for (std::size_t b = 0; b < on.buttons.size(); ++b) {
            const std::string_view word = ui::menu_word(ui::kGameMenuWords.at(b)).in(language);
            INFO(word);
            const ui::PlacedWord placed = ui::place_different_word(word, {105, 28});
            for (std::size_t look = 0; look < ui::kMenuLooks; ++look) {
                CAPTURE(look);
                CHECK(off.buttons.at(b).at(look).pixels == usual.buttons.at(b).at(look).pixels);
                const ui::PixelImage& button = on.buttons.at(b).at(look);
                CHECK(button.pixels != usual.buttons.at(b).at(look).pixels);
                const bool held = look == static_cast<std::size_t>(ui::MenuLook::active);
                const std::int16_t metal =
                    look == static_cast<std::size_t>(ui::MenuLook::dimmed) ? kDimmedMetal : kMetal;
                std::int32_t body = 0, wrong = 0, light = 0, beside = 0;
                for (std::int32_t y = 0; y < button.size.h; ++y) {
                    for (std::int32_t x = 0; x < button.size.w; ++x) {
                        const render::Point p{x - placed.at.x - (held ? 1 : 0), y - placed.at.y - (held ? 2 : 0)};
                        const std::int16_t v = button.at(x, y);
                        const auto ink = [&](std::int32_t dx, std::int32_t dy) {
                            return placed.cover_at(p.x + dx, p.y + dy);
                        };
                        if (ink(0, 0) == 10 && ink(1, 0) == 10) {  // the middle of a stroke
                            ++body;
                            wrong += v == (held ? kOrangePaint : std::int16_t{0}) || (!held && v <= 1) ? 0 : 1;
                        } else if (ink(0, 0) == 0 && ink(1, 0) == 0 && ink(-1, 0) == 10) {
                            light += v > metal ? 1 : 0;  // the light falls on the metal at the right of a stroke
                            ++beside;
                        } else if (ink(0, 0) == 0 && ink(1, 0) == 0 && ink(-1, 0) == 0 && ink(0, -1) == 0) {
                            wrong += v == metal ? 0 : 1;  // plain metal
                        }
                    }
                }
                CHECK(body > 40);
                CHECK(wrong == 0);
                CHECK(light == beside);
            }
        }
    }
}

TEST_CASE("game menu of the Remake: the second lettering is seen as soon as the setting changes (#2978)",
          "[ui][menus]") {
    const auto art_with = [](bool different, std::uint8_t colour) {
        auto art = std::make_shared<ui::GameMenuArt>(*game_art());
        auto page = std::make_shared<ui::RemakeGameMenu>(*art->remake);
        page->different_text = different;
        page->panel = block(307, 378, colour);
        art->remake = page;
        return std::shared_ptr<const ui::GameMenuArt>{art};
    };
    constexpr std::uint8_t kUsual = 21, kDifferent = 22;
    bool setting = false;
    int made = 0;
    ui::GameMenuState still;
    still.options.animations = false;
    ui::GameMenuScreen menu(art_with(false, kUsual), still, {});
    menu.set_art_source(
        [&] {
            ++made;
            return art_with(setting, setting ? kDifferent : kUsual);
        },
        [&] { return setting; });
    const auto shown = [&] {
        ui::Surface surface;
        menu.draw(surface);
        return surface.pixels().at({ui::kGameMenuAt.x, ui::kGameMenuAt.y});
    };
    CHECK(shown() == kUsual);
    CHECK(made == 0);
    setting = true;
    CHECK(shown() == kDifferent);
    CHECK(shown() == kDifferent);
    CHECK(made == 1);  // once, not for every picture
    setting = false;
    CHECK(shown() == kUsual);
}

TEST_CASE("settings: Different text is a switch of the page Graphics, off at first and in Classic (#2978)",
          "[ui][menus][settings]") {
    CHECK_FALSE(default_comfort_settings().comforts.different_text);
    ComfortSettings on;
    on.comforts.different_text = true;
    CHECK(effective_comfort_settings(on, false).comforts.different_text);
    CHECK_FALSE(effective_comfort_settings(on, true).comforts.different_text);
    CHECK(parse_comfort_settings(format_comfort_settings(on)).settings.comforts.different_text);
    const auto place = std::ranges::find(kSettingPlaces, std::string_view{"different_text"}, &SettingPlace::key);
    REQUIRE(place != kSettingPlaces.end());
    CHECK(place->section == "graphics");
}

TEST_CASE("game menu of the Remake: no row between the groups of buttons comes twice or upside down (#3032)",
          "[ui][menus]") {
    const formats::Vga6Palette palette = greys_and_orange();
    constexpr std::int16_t kLeast = 16, kLine = 40;
    constexpr std::int32_t kGreys = 8, kShadow = 6, kLeftLine = 30, kRightLine = 245;
    // A panel of noise, darker round the volumes, with an upright line at each side.
    ui::GameMenuSource source;
    source.panel = ui::PixelImage({279, 378});
    std::uint32_t seed = 3032;
    for (std::int32_t y = 0; y < source.panel.size.h; ++y) {
        const bool shadow = y >= 142 && y < 283;
        for (std::int32_t x = 0; x < source.panel.size.w; ++x) {
            seed = seed * 1103515245U + 12345U;
            const auto grey = static_cast<std::int32_t>((seed >> 16U) % static_cast<std::uint32_t>(kGreys));
            const bool line = x == kLeftLine || x == kRightLine;
            source.panel.set(x, y, line ? kLine : static_cast<std::int16_t>(kLeast + grey - (shadow ? kShadow : 0)));
        }
    }
    for (auto& faces : source.buttons) {
        faces.fill(ui::PixelImage({91, 28}, kLeast));
    }
    source.dimmed.fill(ui::PixelImage({91, 28}, kLeast));
    const ui::PixelImage panel = ui::make_game_menu_pictures(source, palette, Language::german).panel;
    constexpr std::int32_t kFrom = 32, kTo = 270;
    for (std::int32_t a = kStrip; a < kStripEnd; ++a) {
        CAPTURE(a);
        std::int32_t sum = 0;
        for (std::int32_t x = kFrom; x < kTo; ++x) {
            sum += panel.at(x, a);
        }
        // No dark row of the shadow is left: in the mean at most one grey darker than the others.
        CHECK(sum >= (kLeast + kGreys / 2 - 2) * (kTo - kFrom));
        CHECK(panel.at(kLeftLine, a) >= kLine);
        CHECK(panel.at(kRightLine + ui::kGameMenuWider, a) >= kLine);
        for (std::int32_t b = a + 1; b < kStripEnd; ++b) {
            std::int32_t same = 0;
            for (std::int32_t x = kFrom; x < kTo; ++x) {
                same += panel.at(x, a) == panel.at(x, b) ? 1 : 0;
            }
            CAPTURE(b);
            CHECK(same < (kTo - kFrom) / 2);
        }
    }
}

TEST_CASE("game menu of the Remake: metal without a mirror and without an edge beside the words (needs MOO2_LBX_DIR)",
          "[ui][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_game_menu_art(assets, false, Language::german);
    REQUIRE(art);
    REQUIRE((*art)->remake);
    const formats::Vga6Palette& palette = (*art)->made_for ? *(*art)->made_for : (*art)->palette;
    // #3032: two neighbours may be nearly alike, as painted; rows further apart are not.
    const ui::PixelImage panel = ui::to_pixels(*(*art)->remake->panel);
    for (std::int32_t a = kStrip; a < kStripEnd; ++a) {
        for (std::int32_t b = a + 2; b < kStripEnd; ++b) {
            constexpr std::int32_t kFrom = 23, kTo = 284;
            std::int32_t same = 0;
            for (std::int32_t x = kFrom; x < kTo; ++x) {
                same += panel.at(x, a) == panel.at(x, b) ? 1 : 0;
            }
            CAPTURE(a, b);
            CHECK(100 * same / (kTo - kFrom) < 95);
        }
    }
    // #3033: no line down the face where the painted word began and ended.
    for (std::size_t b = 0; b < (*art)->remake->buttons.size(); ++b) {
        if (ui::kGameMenuWords.at(b) == ui::MenuWord::accessibility) {
            continue;  // its word is as wide as the face
        }
        for (std::size_t look = 0; look < ui::kMenuLooks; ++look) {
            CAPTURE(b, look);
            const ui::PixelImage button = ui::to_pixels(*(*art)->remake->buttons.at(b).at(look));
            const auto light = [&](std::int32_t x, std::int32_t y) {
                return light_of(palette[static_cast<std::size_t>(std::max<std::int16_t>(button.at(x, y), 0))]);
            };
            CHECK(lonely_step(light, kBesideLeft, kBesideLeftEnd) <= 10);
            CHECK(lonely_step(light, kBesideRight, kBesideRightEnd) <= 10);
        }
    }
}

TEST_CASE("options screen of the Remake: the pixel before a stroke is a little dark, its last one not full (#2344)",
          "[ui][menus]") {
    // Grey values as colours; every button is plain metal, with all greys in its topmost row.
    formats::Vga6Palette palette{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        palette[i] = {v, v, v};
    }
    constexpr std::int16_t kMetal = 28;
    ui::PixelImage face({155, 24}, kMetal);
    for (std::int16_t i = 0; i < 64; ++i) {
        face.set(i, 0, i);
    }
    ui::OptionsSource source;
    source.console = ui::PixelImage({482, 335}, kMetal);
    for (auto& faces : source.buttons) {
        faces.fill(face);
    }
    for (const Language language : {Language::english, Language::german}) {
        const ui::OptionsPictures hard = ui::make_options_pictures(source, palette, language, 0);
        const ui::OptionsPictures made = ui::make_options_pictures(source, palette, language);
        for (std::size_t b = 0; b + 1 < made.buttons.size(); ++b) {  // the last one, CANCEL, is painted in English
            CAPTURE(b);
            const auto look = static_cast<std::size_t>(ui::MenuLook::plain);
            const ui::PixelImage& before = hard.buttons.at(b).at(look);
            const ui::PixelImage& now = made.buttons.at(b).at(look);
            std::int16_t body = kMetal;
            for (std::int32_t x = 1; x < before.size.w; ++x) {
                body = std::min(body, before.at(x, 12));
            }
            std::int32_t starts = 0, ends = 0, wrong = 0;
            for (std::int32_t y = 5; y < before.size.h - 3; ++y) {
                for (std::int32_t x = 1; x + 1 < before.size.w; ++x) {
                    const std::int16_t left = before.at(x - 1, y), own = before.at(x, y), right = before.at(x + 1, y);
                    if (left >= kMetal && own >= kMetal && right == body) {
                        ++starts;
                        wrong += now.at(x, y) < kMetal - 1 ? 0 : 1;
                    } else if (left == body && own == body && right >= kMetal) {
                        ++ends;
                        wrong += now.at(x, y) > body + 2 ? 0 : 1;
                    }
                }
            }
            CHECK(starts > 5);
            CHECK(ends > 5);
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("game menu of the Remake: our letters are as soft as the painted ones (needs MOO2_LBX_DIR)",
          "[ui][menus][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_game_menu_art(assets, false, Language::english);
    REQUIRE(art);
    REQUIRE((*art)->remake);
    const formats::Vga6Palette& palette = (*art)->made_for ? *(*art)->made_for : (*art)->palette;
    const auto hard = [&](std::size_t button) {
        const auto& sprite = (*art)->remake->buttons.at(button).at(static_cast<std::size_t>(ui::MenuLook::plain));
        ui::Surface surface;
        surface.draw(*sprite, {0, 0});
        return hard_steps(sprite->size.w, [&](std::int32_t x, std::int32_t y) {
            return light_of(palette[surface.pixels().at({x, y})]);
        });
    };
    // SAVE, LOAD, NEW, QUIT and RETURN keep the player's painted words, the others have our letters.
    std::int32_t painted = 0;
    for (const std::size_t b : {0U, 1U, 2U, 3U, 11U}) {
        painted = std::max(painted, hard(b));
    }
    for (std::size_t b = 4; b < 11; ++b) {
        CAPTURE(b, painted);
        CHECK(hard(b) <= painted + 20);  // a short word has few steps; before #1885 it was twice the painted share
    }
}

TEST_CASE("menu places: rows without a gap, buttons that do not touch", "[ui][menus]") {
    for (std::size_t row = 1; row < ui::kMainMenuRows.size(); ++row) {
        const ui::MainMenuRow& above = ui::kMainMenuRows[row - 1];
        CHECK(above.y + above.height == ui::kMainMenuRows[row].y);
    }
    CHECK(ui::kMainMenuRows.front().y == ui::kMenuButtonY.front() - 34);
    const auto apart = [](render::Point (*at)(std::size_t), std::size_t n, render::Size size) {
        for (std::size_t a = 0; a < n; ++a) {
            for (std::size_t b = a + 1; b < n; ++b) {
                const render::Point p = at(a);
                const render::Point q = at(b);
                CHECK((std::abs(p.x - q.x) >= size.w || std::abs(p.y - q.y) >= size.h));
            }
        }
    };
    apart([](std::size_t i) { return ui::game_menu_button_at(i); }, ui::kGameMenuWords.size(), {105, 28});
    apart([](std::size_t i) { return ui::options_button_at(i); }, ui::kOptionsWords.size(), {155, 24});
}

TEST_CASE("menu keys: every button of a menu has a letter of its own", "[ui][menus]") {
    std::set<char> seen;
    for (const MenuWord word : ui::kGameMenuWords) {
        CHECK(ui::menu_key(word) != '\0');
        CHECK(seen.insert(ui::menu_key(word)).second);
    }
}

TEST_CASE("menu arrows: rows of two, round at the ends, past buttons without use", "[ui][menus]") {
    const auto next = [](std::optional<std::size_t> from, ui::Key k, bool alone, std::size_t n) {
        return ui::next_menu_button(from, k, n, alone, [](std::size_t) { return true; });
    };
    CHECK(next(std::nullopt, ui::Key::down, false, 12) == 0U);
    CHECK(next(std::nullopt, ui::Key::up, false, 12) == 11U);
    CHECK(next(0, ui::Key::right, false, 12) == 1U);
    CHECK(next(0, ui::Key::left, false, 12) == 11U);
    CHECK(next(3, ui::Key::down, false, 12) == 5U);
    CHECK(next(10, ui::Key::down, false, 12) == 0U);
    CHECK(next(1, ui::Key::up, false, 12) == 11U);
    // The options screen: CANCEL alone below.
    CHECK(next(5, ui::Key::down, true, 7) == 6U);
    CHECK(next(4, ui::Key::down, true, 7) == 6U);
    CHECK(next(6, ui::Key::down, true, 7) == 0U);
    CHECK(next(6, ui::Key::up, true, 7) == 4U);
    CHECK(next(1, ui::Key::up, true, 7) == 6U);
    CHECK(next(2, ui::Key::down, true, 7) == 4U);
    // The first four and the eleventh without use: only the others are reached.
    const auto pages = [](std::size_t b) { return b >= 4 && b != 10; };
    CHECK(ui::next_menu_button(std::nullopt, ui::Key::down, 12, false, pages) == 4U);
    CHECK(ui::next_menu_button(8, ui::Key::down, 12, false, pages) == 4U);
    CHECK(ui::next_menu_button(3, ui::Key::down, 12, false, [](std::size_t) { return false; }) == 3U);
}

TEST_CASE("main menu of the Remake: nine buttons, and the new ones act", "[ui][menus]") {
    using B = ui::MenuButton;
    std::vector<B> pressed;
    std::vector<MenuWord> explained;
    ui::MainMenuScreen menu(main_art(true), [&](B b) {
        pressed.push_back(b);
        return ui::Transition::stay();
    });
    menu.set_explain([&](MenuWord w) {
        explained.push_back(w);
        return ui::Transition::stay();
    });
    const auto art = main_art(true);
    const auto places = ui::main_menu_buttons(*art);
    REQUIRE(places.size() == 9);
    menu.set_enabled(B::continue_game, true);
    menu.set_enabled(B::load_game, true);
    const std::vector<B> order{B::continue_game, B::load_game, B::new_game,     B::campaign, B::multi_player,
                               B::options,       B::mods,      B::hall_of_fame, B::quit_game};
    for (std::size_t row = 0; row < places.size(); ++row) {
        CHECK(places[row].button == order[row]);
        pressed.clear();
        click(menu, middle(places[row].rect));
        CHECK(pressed == std::vector<B>{order[row]});
    }
    // Lit under the pointer, a dimmed one never.
    menu.set_enabled(B::continue_game, false);
    menu.handle(mouse(ui::InputEvent::Type::mouse_move, middle(places[5].rect)));
    CHECK(menu.state().hover == B::options);
    menu.handle(mouse(ui::InputEvent::Type::mouse_move, middle(places[0].rect)));
    CHECK_FALSE(menu.state().hover);
    // The new buttons explain themselves, the original's keep the player's help texts at their new places.
    for (const std::size_t row : {3U, 5U, 6U}) {
        const render::Point at = middle(places[row].rect);
        CHECK_FALSE(menu.help().record_at(at));
        menu.handle(mouse(ui::InputEvent::Type::mouse_down, at, ui::MouseButton::right));
    }
    CHECK(explained == std::vector<MenuWord>{MenuWord::campaign, MenuWord::options, MenuWord::mods});
    CHECK(menu.help().record_at(middle(places[2].rect)) == 647U);
    CHECK(menu.help().record_at(middle(places[8].rect)) == 650U);
    CHECK(menu.word_at(middle(places[6].rect)) == MenuWord::mods);
}

TEST_CASE("main menu of the Remake: keys", "[ui][menus]") {
    using B = ui::MenuButton;
    std::vector<B> pressed;
    ui::MainMenuScreen menu(main_art(true), [&](B b) {
        pressed.push_back(b);
        return ui::Transition::stay();
    });
    for (const char c : {'o', 'a', 'm', 'd'}) {
        menu.handle(key(ui::Key::character, c));
    }
    menu.handle(key(ui::Key::escape));
    CHECK(pressed == std::vector<B>{B::options, B::campaign, B::multi_player, B::mods, B::quit_game});
    pressed.clear();
    // Without a saved game the first button with a use is New Game; the arrows go past the others.
    menu.handle(key(ui::Key::enter));
    CHECK(pressed.empty());
    menu.handle(key(ui::Key::down));
    CHECK(menu.state().hover == B::new_game);
    menu.handle(key(ui::Key::up));
    CHECK(menu.state().hover == B::quit_game);
    menu.handle(key(ui::Key::up));
    menu.handle(key(ui::Key::up));
    CHECK(menu.state().hover == B::mods);
    menu.handle(key(ui::Key::up));
    CHECK(menu.state().hover == B::options);
    menu.handle(key(ui::Key::enter));
    CHECK(pressed == std::vector<B>{B::options});
}

TEST_CASE("main menu of Classic: the original's six buttons, no new key", "[ui][menus]") {
    std::vector<ui::MenuButton> pressed;
    const auto art = main_art(false);
    ui::MainMenuScreen menu(art, [&](ui::MenuButton b) {
        pressed.push_back(b);
        return ui::Transition::stay();
    });
    const auto places = ui::main_menu_buttons(*art);
    REQUIRE(places.size() == ui::kMenuButtons);
    for (std::size_t b = 0; b < places.size(); ++b) {
        CHECK(places[b].button == static_cast<ui::MenuButton>(b));
        CHECK(places[b].rect.y == ui::kMenuButtonY[b]);
    }
    menu.handle(key(ui::Key::character, 'o'));
    menu.handle(key(ui::Key::character, 'a'));
    menu.handle(key(ui::Key::character, 'd'));
    menu.handle(key(ui::Key::down));
    menu.handle(key(ui::Key::enter));
    CHECK(pressed.empty());
    CHECK_FALSE(menu.state().hover);
    CHECK_FALSE(menu.word_at({450, 220}));
    CHECK(menu.help().areas == ui::help::main_menu().areas);
}

TEST_CASE("game menu of the Remake: twelve buttons", "[ui][menus]") {
    Game g;
    for (std::size_t b = 2; b < 11; ++b) {
        click(g.menu, game_button(b));
    }
    std::vector<std::string> expected{"new", "quit"};
    expected.insert(expected.end(), kPages.begin(), kPages.end());
    expected.emplace_back("MODS");
    CHECK(g.calls == expected);
    CHECK(click(g.menu, game_button(11)).kind == ui::Transition::Kind::pop);
    // A held button shows it; beside the buttons nothing is held; there is no volume bar any more.
    g.menu.handle(mouse(ui::InputEvent::Type::mouse_down, game_button(5)));
    CHECK(g.menu.state().active == 5U);
    g.menu.handle(mouse(ui::InputEvent::Type::mouse_move, {283, 165}));
    CHECK_FALSE(g.menu.state().active);
    g.menu.handle(mouse(ui::InputEvent::Type::mouse_up, {283, 165}));
    CHECK(g.menu.click_sound({283, 165}) == ui::ClickSound::none);
    CHECK(g.menu.click_sound(game_button(4)) == ui::ClickSound::button);
    CHECK(g.menu.click_sound(game_button(10)) == ui::ClickSound::button);
    // SAVE opens the original's page.
    click(g.menu, game_button(0));
    CHECK(g.menu.state().page == ui::GameMenuPage::save);
}

TEST_CASE("game menu of the Remake: keys and help", "[ui][menus]") {
    Game g;
    for (const char c : {'g', 'u', 'p', 'c', 'i', 'a', 'm'}) {
        g.menu.handle(key(ui::Key::character, c));
    }
    std::vector<std::string> expected = kPages;
    expected.emplace_back("MODS");
    CHECK(g.calls == expected);
    g.calls.clear();
    g.menu.handle(key(ui::Key::character, 'o'));  // the original's letter for its settings
    CHECK(g.calls == std::vector<std::string>{"GAMEPLAY"});
    g.calls.clear();
    g.menu.handle(key(ui::Key::up));
    CHECK(g.menu.state().active == 11U);
    g.menu.handle(key(ui::Key::up));
    CHECK(g.menu.state().active == 9U);
    g.menu.handle(key(ui::Key::enter));
    CHECK(g.calls == std::vector<std::string>{"ACCESSIBILITY"});
    g.calls.clear();
    g.menu.handle(mouse(ui::InputEvent::Type::mouse_down, game_button(10), ui::MouseButton::right));
    CHECK(g.calls == std::vector<std::string>{"? MODS"});
    CHECK(g.menu.help().record_at(game_button(0)) == 416U);
    CHECK(g.menu.help().record_at(game_button(11)) == 423U);
    CHECK_FALSE(g.menu.help().record_at(game_button(7)));
    CHECK(g.menu.help().record_at({10, 10}) == 415U);
    CHECK(g.menu.handle(f10()).kind == ui::Transition::Kind::pop);
}

TEST_CASE("game menu of the Remake away from the map: only the pages", "[ui][menus]") {
    Game g;
    g.menu.handle(key(ui::Key::character, 'm'));
    CHECK(g.over_map);
    g.calls.clear();
    g.menu.set_only_pages(true);
    g.menu.handle(key(ui::Key::character, 'm'));  // over something else: no page of a mod from there (#2804)
    CHECK_FALSE(g.over_map);
    CHECK(g.calls == std::vector<std::string>{"MODS"});
    g.calls.clear();
    for (std::size_t b = 0; b < 5; ++b) {
        click(g.menu, game_button(b));
    }
    g.menu.handle(key(ui::Key::character, 'q'));
    g.menu.handle(key(ui::Key::character, 's'));
    CHECK(g.calls == std::vector<std::string>{"GRAPHICS"});
    CHECK(g.menu.state().page == ui::GameMenuPage::main);
}

TEST_CASE("options screen: six pages and CANCEL", "[ui][menus]") {
    std::vector<std::string> calls;
    const auto note = [&calls](std::string what) {
        calls.push_back(std::move(what));
        return ui::Transition::stay();
    };
    ui::OptionsScreen screen(
        options_art(), [&](MenuWord w) { return note(std::string{ui::menu_word(w).en}); },
        [&](MenuWord w) { return note("? " + std::string{ui::menu_word(w).en}); });
    for (std::size_t b = 0; b < 6; ++b) {
        CHECK(click(screen, options_button(b)).kind == ui::Transition::Kind::stay);
    }
    CHECK(calls == kPages);
    CHECK(click(screen, options_button(6)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(f10()).kind == ui::Transition::Kind::pop);
    calls.clear();
    // Let go beside the buttons: nothing.
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, options_button(2)));
    CHECK(screen.active() == 2U);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {320, 20}));
    CHECK_FALSE(screen.active());
    screen.handle(mouse(ui::InputEvent::Type::mouse_up, {320, 20}));
    CHECK(calls.empty());
    screen.handle(key(ui::Key::down));
    screen.handle(key(ui::Key::right));
    CHECK(screen.active() == 1U);
    screen.handle(key(ui::Key::enter));
    screen.handle(key(ui::Key::character, 'a'));
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, options_button(3), ui::MouseButton::right));
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, options_button(6), ui::MouseButton::right));
    CHECK(calls == std::vector<std::string>{"SOUND", "ACCESSIBILITY", "? CONTROLS"});
    CHECK(screen.click_sound(options_button(1)) == ui::ClickSound::button);
    CHECK(screen.click_sound({320, 20}) == ui::ClickSound::none);
}

TEST_CASE("menu monitor: the higher one covers its old place, the painting stays around it", "[ui][menus]") {
    const render::Framebuffer8 bare(ui::kScreenSize, 3);
    render::Framebuffer8 picture = bare;
    picture.fill_rect({390, 138, 250, 204}, 9);
    const render::Framebuffer8 grown = ui::grow_monitor(bare, picture);
    CHECK(grown.at({400, 103}) == 3);
    CHECK(grown.at({400, 104}) == 9);
    CHECK(grown.at({400, 376}) == 9);
    CHECK(grown.at({400, 377}) == 3);
    CHECK(grown.at({389, 240}) == 3);
    // Nothing of it in sight: nothing changes.
    CHECK(std::ranges::equal(ui::grow_monitor(bare, bare).pixels(), bare.pixels()));
}

TEST_CASE("lost press: GAME menu and options of the Remake (#1507)", "[ui][lost-press]") {
    int acts = 0;
    const lost_press::More more{.acts = [&acts] { return acts; }};
    const auto act = [&acts](MenuWord) {
        ++acts;
        return ui::Transition::stay();
    };
    lost_press::check<ui::GameMenuScreen>(
        [&] {
            ui::GameMenuState state;
            state.options.animations = false;
            ui::GameMenuActions a;
            a.page = [act](MenuWord w, bool /*over_map*/) { return act(w); };
            a.new_game = a.quit = [&acts] {
                ++acts;
                return ui::Transition::stay();
            };
            return std::make_unique<ui::GameMenuScreen>(game_art(), std::move(state), std::move(a));
        },
        more);
    lost_press::check<ui::OptionsScreen>([&] { return std::make_unique<ui::OptionsScreen>(options_art(), act, act); },
                                         more);
}

TEST_CASE("game menu of the Remake: a window that opens keeps the choice of the arrows", "[ui][menus]") {
    ui::GameMenuState state;
    state.options.animations = false;
    auto owned = std::make_unique<ui::GameMenuScreen>(game_art(), std::move(state), ui::GameMenuActions{});
    ui::GameMenuScreen& menu = *owned;
    ui::ScreenStack stack;
    stack.push(std::move(owned));
    (void)menu.handle(key(ui::Key::up));
    (void)menu.handle(key(ui::Key::up));
    REQUIRE(menu.state().active == 9U);
    stack.push(std::make_unique<ui::OptionsScreen>(options_art(), nullptr, nullptr));
    stack.request(ui::Transition::pop());
    CHECK(menu.state().active == 9U);
}

TEST_CASE("main menu: Shift + Enter explains the lit button and does not press it (#1970)", "[ui][menus][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        int pressed = 0;
        std::vector<MenuWord> explained;
        auto made = std::make_unique<ui::MainMenuScreen>(main_art(!classic), [&](ui::MenuButton) {
            ++pressed;
            return ui::Transition::stay();
        });
        made->set_explain([&](MenuWord w) {
            explained.push_back(w);
            return ui::Transition::stay();
        });
        const auto& menu = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        while (!classic && menu.state().hover != ui::MenuButton::options) {
            walk.press({Key::down});
        }
        walk.explain();
        CHECK(pressed == 0);
        CHECK(explained.size() == (classic ? 0U : 1U));
        if (!classic) {
            CHECK(menu.state().hover == ui::MenuButton::options);
            walk.press({Key::enter});
            CHECK(pressed == 1);
        }
    }
}

TEST_CASE("game menu and options screen: Shift + Enter explains the lit button and does not press it (#2557)",
          "[ui][menus][mark]") {
    using ui::Key;
    std::vector<std::string> calls;
    const auto page = [&calls](MenuWord w) {
        calls.emplace_back(ui::menu_word(w).en);
        return ui::Transition::stay();
    };
    const auto explain = [&calls](MenuWord w) {
        calls.push_back("? " + std::string{ui::menu_word(w).en});
        return ui::Transition::stay();
    };
    const auto game = [&]() -> std::unique_ptr<ui::Screen> {
        ui::GameMenuState state;
        state.options.animations = false;
        ui::GameMenuActions actions;
        actions.page = [&page](MenuWord w, bool /*over_map*/) { return page(w); };
        actions.explain = explain;
        return std::make_unique<ui::GameMenuScreen>(game_art(), std::move(state), std::move(actions));
    };
    const auto options = [&]() -> std::unique_ptr<ui::Screen> {
        return std::make_unique<ui::OptionsScreen>(options_art(), page, explain);
    };
    for (const bool menu : {true, false}) {
        CAPTURE(menu);
        openmoo2::test::KeyWalk walk(menu ? game() : options());
        walk.explain();  // nothing is lit yet
        CHECK(calls.empty());
        CHECK_FALSE(walk.stack.top()->lit_point());
        if (menu) {
            walk.press({Key::up, Key::up});  // from RETURN to the button above it
        } else {
            walk.press({Key::down});
        }
        CHECK(walk.stack.top()->lit_point());
        walk.wait(ui::kMarkRestTicks);
        walk.explain();
        CHECK(calls == std::vector<std::string>{menu ? "? ACCESSIBILITY" : "? GRAPHICS"});
        walk.press({Key::enter});  // the light has stayed where it was
        REQUIRE(calls.size() == 2);
        CHECK(calls.back() == (menu ? "ACCESSIBILITY" : "GRAPHICS"));
        calls.clear();
        walk.point({5, 5});  // the mouse puts the light out: nothing is explained or pressed
        CHECK_FALSE(walk.stack.top()->lit_point());
        walk.explain();
        walk.press({Key::enter});
        CHECK(calls.empty());
        // While a mouse button is held on the lit one the key neither explains nor presses (#2687).
        openmoo2::test::KeyWalk held(menu ? game() : options());
        if (menu) {
            held.press({Key::up, Key::up});  // not RETURN, whose press nobody writes down
        } else {
            held.press({Key::down});
        }
        const render::Point lit = held.stack.top()->lit_point().value();
        openmoo2::test::mouse_part(held.stack, openmoo2::test::MouseType::mouse_down, lit);
        held.wait(ui::kMarkRestTicks);
        held.explain();
        CHECK(calls.empty());
    }
}

TEST_CASE("main menu: a button held across the end of the opening presses nothing in the Remake", "[ui][menus]") {
    const bool remake = GENERATE(false, true);
    CAPTURE(remake);
    int actions = 0;
    ui::MainMenuScreen menu(main_art(remake), [&actions](ui::MenuButton) {
        ++actions;
        return ui::Transition::stay();
    });
    menu.start_opening([](const audio::EffectOrder&) {});
    (void)menu.handle(mouse(ui::InputEvent::Type::mouse_down, {450, 220}));
    for (int ticks = 0; menu.state().opening && ticks < 1000; ++ticks) {
        (void)menu.tick();
    }
    REQUIRE_FALSE(menu.state().opening);
    (void)menu.handle(mouse(ui::InputEvent::Type::mouse_up, {450, 220}));
    CHECK(actions == (remake ? 0 : 1));
}
