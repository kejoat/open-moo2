// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game menu's input with blank pictures of the right size: no game data needed (docs/re/game-menu.md).
#include "openmoo2/ui/game_menu.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Art of the game menu without content.
std::shared_ptr<const render::Sprite> blank(std::int32_t w, std::int32_t h) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 1);
    return s;
}

std::shared_ptr<const ui::GameMenuArt> blank_art(bool main_menu) {
    auto art = std::make_shared<ui::GameMenuArt>();
    art->main_menu = main_menu;
    art->panels.fill(blank(279, 378));
    const ui::GameMenuArt::Button button{blank(91, 33), blank(91, 33)};
    art->main_buttons.fill(button);
    art->load_buttons.fill(ui::GameMenuArt::Button{blank(70, 24), blank(70, 24)});
    art->save_buttons = art->load_buttons;
    art->accept = button;
    art->fonts = std::make_shared<render::FontSet>();
    art->empty_slot = "empty";
    return art;
}

// Records the menu's calls, and the actions that feed it.
struct Log {
    std::vector<std::string> calls{};
    std::string last() const { return calls.empty() ? std::string{} : calls.back(); }
};

ui::GameMenuActions actions(Log& log, int lists = 1) {
    ui::GameMenuActions a;
    a.lists = [lists] {
        std::vector<ui::SaveRows> out(static_cast<std::size_t>(lists));
        for (ui::SaveRows& l : out) {
            l.rows[0] = {ui::SaveRow::State::ready, "first", "", "", 0};
            l.rows[2] = {ui::SaveRow::State::damaged, "bad", "", "", 0};
        }
        return out;
    };
    a.last_slot = [] { return 1; };
    a.load = [&log](std::size_t list, std::size_t row) {
        log.calls.push_back("load " + std::to_string(list) + " " + std::to_string(row));
        return ui::Transition::quit();
    };
    a.not_loadable = [&log](std::size_t list, std::size_t row) {
        log.calls.push_back("bad " + std::to_string(list) + " " + std::to_string(row));
        return ui::Transition::stay();
    };
    a.save = [&log](std::size_t row, const std::string& name) -> std::optional<ui::Transition> {
        log.calls.push_back("save " + std::to_string(row) + " '" + name + "'");
        return std::nullopt;
    };
    a.options = [&log](const GameOptions& o) { log.calls.push_back(o.auto_save ? "auto on" : "auto off"); };
    a.volume = [&log](bool effects, int percent, bool released) {
        log.calls.push_back(std::string{effects ? "effects " : "music "} + std::to_string(percent) +
                            (released ? " released" : ""));
    };
    a.new_game = [&log] {
        log.calls.push_back("new");
        return ui::Transition::stay();
    };
    a.quit = [&log] {
        log.calls.push_back("quit");
        return ui::Transition::stay();
    };
    return a;
}

// Input events for the screen under test.
ui::InputEvent key(ui::Key k, char c = '\0', bool shift = false) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    e.shift = shift;
    return e;
}
// Input events for the screen under test.
ui::InputEvent letter(char c, bool shift = false) {
    return key(ui::Key::character, c, shift);
}

ui::Transition click(ui::GameMenuScreen& screen, render::Point at) {
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.pos = at;
    e.type = ui::InputEvent::Type::mouse_down;
    screen.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    return screen.handle(e);
}

// A menu that does not move: its panel is there at once.
ui::GameMenuState still() {
    ui::GameMenuState s;
    s.options.animations = false;
    return s;
}

// Canvas point in a row of the save list.
constexpr render::Point row_at(int row) {
    return {200, 25 + 24 + 31 * row + 10};
}

}  // namespace

TEST_CASE("game menu: the panel comes out in 14 steps and goes back before the menu closes", "[ui][game-menu]") {
    CHECK(ui::game_menu_slide(378, 0) == 0);
    CHECK(ui::game_menu_slide(378, 1) == 3);
    CHECK(ui::game_menu_slide(378, ui::kGameMenuSlideSteps) == 378);
    Log log;
    ui::GameMenuScreen screen(blank_art(false), {}, actions(log));
    REQUIRE(screen.state().slide);
    screen.handle(letter('l'));  // too early
    CHECK(screen.state().page == ui::GameMenuPage::main);
    for (int n = 0; n < ui::kGameMenuSlideSteps; ++n) {
        CHECK(screen.tick().kind == ui::Transition::Kind::stay);
    }
    CHECK_FALSE(screen.state().slide);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::stay);
    for (int n = 1; n < ui::kGameMenuSlideSteps; ++n) {
        CHECK(screen.tick().kind == ui::Transition::Kind::stay);
    }
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("game menu: keys and buttons of the main page", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    screen.handle(letter('n'));
    CHECK(log.last() == "new");
    screen.handle(letter('q'));
    CHECK(log.last() == "quit");
    screen.handle(letter('s'));
    CHECK(screen.state().page == ui::GameMenuPage::save);
    screen.handle(letter('c'));
    CHECK(screen.state().page == ui::GameMenuPage::main);
    screen.handle(letter('o'));
    CHECK(screen.state().page == ui::GameMenuPage::settings);
    screen.handle(letter('a'));
    CHECK(screen.state().page == ui::GameMenuPage::main);
    click(screen, {340, 82});  // LOAD
    CHECK(screen.state().page == ui::GameMenuPage::load);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);  // from every page
}

TEST_CASE("game menu: a button acts only when the mouse is let go on it", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    ui::InputEvent e;
    e.button = ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {340, 82};
    screen.handle(e);
    CHECK(screen.state().pressed == ui::GameMenuButton::load);
    e.type = ui::InputEvent::Type::mouse_up;
    e.pos = {300, 250};
    screen.handle(e);
    CHECK(screen.state().page == ui::GameMenuPage::main);
    CHECK_FALSE(screen.state().pressed);
    // The field under the pointer is the held one, wherever the button went down.
    e.pos = {284, 330};
    e.type = ui::InputEvent::Type::mouse_down;
    screen.handle(e);
    CHECK_FALSE(screen.state().pressed);
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {340, 82};
    screen.handle(e);
    CHECK(screen.state().pressed == ui::GameMenuButton::load);
    e.type = ui::InputEvent::Type::mouse_up;
    e.pos = {20, 200};  // let go beside the panel: it closes
    CHECK(screen.handle(e).kind == ui::Transition::Kind::pop);
}

TEST_CASE("game menu: a click beside the panel closes it", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    CHECK(click(screen, {20, 200}).kind == ui::Transition::Kind::pop);
}

TEST_CASE("game menu: the sound of a click tells buttons, fields and plain metal apart", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    const render::Point panel{144, 25};
    CHECK(screen.click_sound({panel.x + 45, panel.y + 50}) == ui::ClickSound::button);
    CHECK(screen.click_sound({panel.x + 70, panel.y + 198}) == ui::ClickSound::field);
    CHECK(screen.click_sound({panel.x + 5, panel.y + 5}) == ui::ClickSound::none);
    CHECK(screen.click_sound({10, 300}) == ui::ClickSound::field);  // leaves the menu
    screen.handle(letter('l'));
    CHECK(screen.click_sound(row_at(3)) == ui::ClickSound::field);
}

TEST_CASE("game menu: only the slider that moves reports a volume", "[ui][game-menu]") {
    Log log;
    ui::GameMenuActions a = actions(log);
    a.levels = [] { return std::pair{50, 100}; };
    ui::GameMenuScreen screen(blank_art(false), still(), std::move(a));
    CHECK(screen.state().music == 77);
    CHECK(screen.state().effects == 155);
    click(screen, {144 + 62 + 100, 25 + 194 + 5});
    CHECK(screen.state().music == 100);
    CHECK(log.calls == std::vector<std::string>{"music 64", "music 64 released"});
    click(screen, {144 + 62 + 7, 25 + 216 + 5});
    CHECK(log.last() == "effects 0 released");  // the lowest steps are off
    CHECK(screen.state().effects == 7);
}

TEST_CASE("game menu: the settings change with a click on the line or its key", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    screen.handle(letter('o'));
    const bool before = screen.state().options.auto_save;
    click(screen, {300, 25 + 41 + 10 * 17 + 8});
    CHECK(screen.state().options.auto_save == !before);
    CHECK(log.last() == (before ? "auto off" : "auto on"));
    auto f1 = key(ui::Key::function);
    f1.number = 1;
    const bool summary = screen.state().options.*(kGameOptionFields[0].field);
    screen.handle(f1);  // without ALT: nothing
    CHECK(screen.state().options.*(kGameOptionFields[0].field) == summary);
    f1.alt = true;
    screen.handle(f1);
    CHECK(screen.state().options.*(kGameOptionFields[0].field) == !summary);
}

TEST_CASE("game menu: a click on a save loads it, the button the one used last", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log, 3));
    screen.handle(letter('l'));
    CHECK(click(screen, row_at(0)).kind == ui::Transition::Kind::quit);
    CHECK(log.last() == "load 0 0");
    click(screen, row_at(1));
    CHECK(log.last() == "bad 0 1");
    click(screen, row_at(2));
    CHECK(log.last() == "bad 0 2");
    log.calls.clear();
    screen.handle(letter('l'));
    CHECK(log.last() == "load 0 0");
    // Further lists: the keys and the two halves of the switch between the buttons.
    screen.handle(key(ui::Key::page_down));
    CHECK(screen.state().list == 1);
    click(screen, row_at(0));
    CHECK(log.last() == "load 1 0");
    log.calls.clear();
    screen.handle(letter('l'));  // the last used slot is one of the first list
    CHECK(log.calls.empty());
    click(screen, {144 + 105 + 50, 25 + 336 + 10});
    CHECK(screen.state().list == 2);
    click(screen, {144 + 105 + 5, 25 + 336 + 10});
    CHECK(screen.state().list == 1);
}

TEST_CASE("game menu: typing the name of a save", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    screen.handle(letter('s'));
    SECTION("an untouched empty slot gets the default name") {
        click(screen, row_at(4));
        REQUIRE(screen.state().edit);
        CHECK(screen.state().edit->text == "empty");
        CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
        CHECK(log.last() == "save 4 ''");
    }
    SECTION("Classic types behind the text of an empty slot, as the original") {
        click(screen, row_at(4));
        screen.handle(letter('z'));
        screen.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 4 'emptyz'");
    }
    SECTION("the Remake starts an empty slot with an empty line, an old name stays (#453)") {
        ui::GameMenuState remake = still();
        remake.fresh_names = true;
        ui::GameMenuScreen own(blank_art(false), remake, actions(log));
        own.handle(letter('s'));
        click(own, row_at(4));
        CHECK(own.state().edit->text.empty());
        CHECK(own.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop);
        CHECK(log.last() == "save 4 ''");  // the default name
        ui::GameMenuScreen again(blank_art(false), remake, actions(log));
        again.handle(letter('s'));
        click(again, row_at(4));
        again.handle(letter('z'));
        again.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 4 'z'");
        ui::GameMenuScreen used(blank_art(false), remake, actions(log));
        used.handle(letter('s'));
        click(used, row_at(0));
        CHECK(used.state().edit->text == "first");
    }
    SECTION("the first backspace clears the old name, typing then builds a new one") {
        click(screen, row_at(0));
        screen.handle(key(ui::Key::backspace));
        CHECK(screen.state().edit->text.empty());
        screen.handle(letter('a', true));
        screen.handle(letter('b'));
        screen.handle(key(ui::Key::space));
        screen.handle(letter('s'));  // a letter, not the button
        screen.handle(key(ui::Key::left));
        screen.handle(key(ui::Key::backspace));
        CHECK(screen.state().edit->text == "Abs");
        screen.handle(key(ui::Key::left));
        screen.handle(key(ui::Key::del));
        CHECK(screen.state().edit->text == "As");
        screen.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 0 'As'");
    }
    SECTION("typing goes on behind the old name") {
        click(screen, row_at(0));
        screen.handle(letter('2'));
        screen.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 0 'first2'");
    }
    SECTION("30 characters at most") {
        click(screen, row_at(0));
        for (int n = 0; n < 40; ++n) {
            screen.handle(letter('x'));
        }
        CHECK(screen.state().edit->text.size() == ui::kSaveNameKeys);
    }
    SECTION("Escape leaves the list without saving") {
        click(screen, row_at(0));
        screen.handle(key(ui::Key::escape));
        CHECK(screen.state().page == ui::GameMenuPage::main);
        CHECK(log.calls.empty());
    }
    SECTION("the button saves to the last used slot under its old name") {
        screen.handle(letter('s'));
        CHECK(log.last() == "save 0 'first'");
    }
}

TEST_CASE("game menu: a failed save shows its box and keeps the list open", "[ui][game-menu]") {
    Log log;
    ui::GameMenuActions a = actions(log);
    a.save = [](std::size_t, const std::string&) -> std::optional<ui::Transition> {
        return ui::Transition::push(std::make_unique<ui::WarningBoxScreen>(nullptr, nullptr, "no"));
    };
    ui::GameMenuScreen screen(blank_art(false), still(), std::move(a));
    screen.handle(letter('s'));
    click(screen, row_at(0));
    CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::push);
    CHECK(screen.state().page == ui::GameMenuPage::save);
}

TEST_CASE("load list of the main menu: no other page, cancel and Escape close it", "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(true), {}, actions(log));
    CHECK(screen.opaque());
    CHECK(screen.state().page == ui::GameMenuPage::load);
    CHECK_FALSE(screen.state().slide);
    CHECK(screen.handle(letter('c')).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
    CHECK(click(screen, {20, 200}).kind == ui::Transition::Kind::stay);  // beside the panel: nothing
}

TEST_CASE("game menu: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][game-menu][speed]") {
    static Log log;
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::GameMenuScreen>(blank_art(false), still(), actions(log)); });
}
