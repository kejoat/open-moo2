// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window Mods (#158): switching, moving, a mod that does not work, an empty list. No game data needed.
#include "openmoo2/ui/mods_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/assets.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

// A list that does what the program does: a click switches, a move swaps two rows.
struct Shelf {
    std::vector<ModRow> rows{};
    std::vector<std::string> calls{};

    explicit Shelf(std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            rows.push_back({.title = "Mod " + std::to_string(i), .usable = i != 1});
        }
    }
    ModsScreen screen() {
        return {nullptr,
                rows,
                "nothing",
                Language::english,
                {.toggle =
                     [this](std::size_t row) {
                         calls.push_back("toggle " + std::to_string(row));
                         rows[row].on = !rows[row].on;
                         return rows;
                     },
                 .move =
                     [this](std::size_t row, bool down) {
                         calls.push_back((down ? "down " : "up ") + std::to_string(row));
                         std::swap(rows[row], rows[down ? row + 1 : row - 1]);
                         return rows;
                     }}};
    }
};

InputEvent key(Key k, char c = 0, bool shift = false) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}
InputEvent mouse(InputEvent::Type type, render::Rect at, MouseButton button = MouseButton::left) {
    InputEvent e;
    e.type = type;
    e.button = button;
    e.pos = {at.x + at.w / 2, at.y + at.h / 2};
    return e;
}
Transition press(ModsScreen& screen, ModsButton button) {
    (void)screen.handle(mouse(InputEvent::Type::mouse_down, mods_button_rect(button)));
    return screen.handle(mouse(InputEvent::Type::mouse_up, mods_button_rect(button)));
}
using Calls = std::vector<std::string>;

}  // namespace

TEST_CASE("window Mods: keys choose, switch and move", "[ui][mods]") {
    Shelf shelf(3);
    ModsScreen screen = shelf.screen();
    CHECK(screen.chosen() == 0U);
    (void)screen.handle(key(Key::up));
    CHECK(screen.chosen() == 0U);
    (void)screen.handle(key(Key::space));
    CHECK(screen.rows()[0].on);
    (void)screen.handle(key(Key::enter));
    CHECK_FALSE(screen.rows()[0].on);
    (void)screen.handle(key(Key::down, 0, true));  // the mark stays on the mod that is moved
    CHECK(screen.chosen() == 1U);
    CHECK(screen.rows()[1].title == "Mod 0");
    (void)screen.handle(key(Key::character, '+'));
    CHECK(screen.chosen() == 2U);
    (void)screen.handle(key(Key::character, '+'));  // it is the last one
    (void)screen.handle(key(Key::character, '-'));
    CHECK(screen.chosen() == 1U);
    CHECK(shelf.calls == Calls{"toggle 0", "toggle 0", "down 0", "down 1", "up 2"});
    CHECK(screen.handle(key(Key::escape)).kind == Transition::Kind::pop);
}

TEST_CASE("window Mods: the switch in front of a mod, the rest of its line, the buttons", "[ui][mods]") {
    Shelf shelf(12);
    ModsScreen screen = shelf.screen();
    (void)screen.handle(mouse(InputEvent::Type::mouse_down, mod_row_rect(4)));
    CHECK(screen.chosen() == 4U);
    CHECK(shelf.calls.empty());
    (void)screen.handle(mouse(InputEvent::Type::mouse_down, mod_switch_rect(2)));
    CHECK(screen.chosen() == 2U);
    CHECK(screen.rows()[2].on);
    CHECK(press(screen, ModsButton::up).kind == Transition::Kind::stay);
    CHECK(screen.chosen() == 1U);
    CHECK(press(screen, ModsButton::down).kind == Transition::Kind::stay);
    CHECK(shelf.calls == Calls{"toggle 2", "up 2", "down 1"});
    CHECK(press(screen, ModsButton::back).kind == Transition::Kind::pop);
    CHECK(screen.click_sound({mod_row_rect(0).x + 40, mod_row_rect(0).y + 5}) == ClickSound::field);
    // The buttons stand inside the panel and do not touch.
    for (std::size_t b = 0; b < kModsButtons; ++b) {
        const render::Rect r = mods_button_rect(static_cast<ModsButton>(b));
        CHECK(r.x >= kModsPanel.at.x);
        CHECK(r.x + r.w <= kModsPanel.at.x + kModsPanel.rect().w);
        CHECK((b == 0 || r.x >= mods_button_rect(static_cast<ModsButton>(b - 1)).x + r.w));
    }
}

TEST_CASE("window Mods: one that does not work cannot be switched on, only off", "[ui][mods]") {
    Shelf shelf(3);
    ModsScreen screen = shelf.screen();
    (void)screen.handle(mouse(InputEvent::Type::mouse_down, mod_switch_rect(1)));
    CHECK(shelf.calls.empty());
    CHECK(screen.chosen() == 1U);
    shelf.rows[1].on = true;
    ModsScreen again = shelf.screen();
    (void)again.handle(mouse(InputEvent::Type::mouse_down, mod_switch_rect(1)));
    CHECK(shelf.calls == Calls{"toggle 1"});
}

// Under the screen stack, where a quick second Enter counts only on a line that is switched (#1420).
TEST_CASE("window Mods: a quick second Space switches back, D opens the details", "[ui][mods][mark]") {
    Shelf shelf(3);
    shelf.rows[0].details = "about it";
    auto art = std::make_shared<MetalArt>();
    art->help = std::make_shared<HelpBoxArt>();
    const auto actions = [&shelf] {
        return ModsScreen::Actions{.toggle = [&shelf](std::size_t row) {
            shelf.rows[row].on = !shelf.rows[row].on;
            return shelf.rows;
        }};
    };
    openmoo2::test::KeyWalk walk(
        std::make_unique<ModsScreen>(art, shelf.rows, "nothing", Language::english, actions()));
    walk.wait(kMarkRestTicks + 1);  // the window has been seen
    walk.press_quickly(Key::space);
    CHECK(shelf.rows[0].on);
    walk.press_quickly(Key::space);
    CHECK_FALSE(shelf.rows[0].on);
    walk.letter('d');
    CHECK(walk.stack.size() == 2);
}

TEST_CASE("window Mods: an empty list does nothing", "[ui][mods]") {
    Shelf shelf(0);
    ModsScreen screen = shelf.screen();
    CHECK_FALSE(screen.chosen());
    for (const Key k : {Key::up, Key::down, Key::enter, Key::space}) {
        CHECK(screen.handle(key(k)).kind == Transition::Kind::stay);
    }
    for (const ModsButton b : {ModsButton::up, ModsButton::down, ModsButton::details}) {
        CHECK(press(screen, b).kind == Transition::Kind::stay);
    }
    (void)screen.handle(mouse(InputEvent::Type::mouse_down, mod_switch_rect(0)));
    CHECK(shelf.calls.empty());
    CHECK(press(screen, ModsButton::back).kind == Transition::Kind::pop);
}

TEST_CASE("lost press: window of the mods (#1507)", "[ui][lost-press]") {
    Shelf shelf(30);
    int acts = 0;
    lost_press::check<ModsScreen>(
        [&] {
            return std::make_unique<ModsScreen>(nullptr, shelf.rows, "nothing", Language::english,
                                                ModsScreen::Actions{.toggle =
                                                                        [&](std::size_t) {
                                                                            ++acts;
                                                                            return shelf.rows;
                                                                        },
                                                                    .move =
                                                                        [&](std::size_t, bool) {
                                                                            ++acts;
                                                                            return shelf.rows;
                                                                        }});
        },
        {.acts = [&acts] { return acts; }});
}

TEST_CASE("window Mods: the short check number can be clicked for the whole one", "[ui][mods]") {
    Shelf shelf(2);
    shelf.rows[0].check = "0123 4567 89ab";
    ModsScreen screen = shelf.screen();
    const render::Rect number = mods_check_rect();
    const render::Point on_it{number.x + 1, number.y + 1};
    CHECK(screen.click_sound(on_it) == ClickSound::field);
    CHECK(screen.handle(mouse(InputEvent::Type::mouse_down, number, MouseButton::right)).kind ==
          Transition::Kind::stay);
    (void)screen.handle(key(Key::down));  // no number: nothing there, a right click goes back as everywhere
    CHECK(screen.click_sound(on_it) == ClickSound::none);
    CHECK(screen.handle(mouse(InputEvent::Type::mouse_down, number, MouseButton::right)).kind == Transition::Kind::pop);
}

TEST_CASE("window Mods: a long text ends in dots and opens whole (needs MOO2_LBX_DIR)", "[ui][mods][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files(content::from_utf8(dir));
    Assets assets(files);
    const auto art = load_metal_art(assets);
    REQUIRE(art);
    std::string words;
    while (words.size() < 1000) {
        words += "another word ";
    }
    std::vector<ModRow> rows{{.title = "Long", .text = words}, {.title = "Short", .text = "Short."}};
    ModsScreen screen{*art, std::move(rows), "nothing", Language::english, {}};
    std::string read;
    screen.offer_read([&read](const std::string&, const std::string& text) {
        read = text;
        return Transition::stay();
    });
    Surface surface;
    surface.set_palette((*art)->palette);
    screen.draw(surface);
    CHECK(screen.cut());
    CHECK(screen.click_sound({mods_text_rect().x + 5, mods_text_rect().y + 5}) == ClickSound::field);
    (void)screen.handle(key(Key::character, 'r'));
    CHECK(read == words);
    read.clear();
    (void)screen.handle(mouse(InputEvent::Type::mouse_down, mods_text_rect()));
    CHECK(read == words);
    read.clear();
    (void)screen.handle(key(Key::down));
    screen.draw(surface);
    CHECK_FALSE(screen.cut());
    (void)screen.handle(key(Key::character, 'r'));
    CHECK(read.empty());
}
