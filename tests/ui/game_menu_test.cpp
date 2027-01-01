// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The game menu's input with blank pictures of the right size: no game data needed (docs/re/game-menu.md).
#include "openmoo2/ui/game_menu.hpp"

#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "click_parts.hpp"
#include "field_stack.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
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

namespace {

// What lies below the menu; it remembers what reached it.
struct Below final : ui::Screen {
    std::vector<ui::InputEvent>* got;
    explicit Below(std::vector<ui::InputEvent>* to) : got(to) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        if (e.type != ui::InputEvent::Type::mouse_move) {
            got->push_back(e);
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.fill(3); }
};

// The menu over such a screen, with the switch "Epilepsy friendly".
struct Rolling {
    Log log{};
    std::vector<ui::InputEvent> below{};
    ui::ScreenStack stack{};
    Rolling() {
        ui::set_access_look({.epilepsy = true});
        stack.push(std::make_unique<Below>(&below));
        wait(200);  // no menu has moved for a while
    }
    Rolling(const Rolling&) = delete;
    Rolling& operator=(const Rolling&) = delete;
    Rolling(Rolling&&) = delete;
    Rolling& operator=(Rolling&&) = delete;
    ~Rolling() { ui::set_access_look({}); }
    void wait(int ticks) {
        for (int n = 0; n < ticks; ++n) {
            stack.tick();
        }
    }
    void open() {
        stack.push(std::make_unique<ui::GameMenuScreen>(blank_art(false), ui::GameMenuState{}, actions(log)));
    }
    [[nodiscard]] const ui::GameMenuScreen* menu() const {
        return dynamic_cast<const ui::GameMenuScreen*>(stack.find("game-menu"));
    }
    [[nodiscard]] bool still_open() const { return menu() != nullptr && !menu()->state().slide; }
    // Ticks until the menu stands still, or is gone.
    int until(bool open) {
        int n = 0;
        while ((open ? !still_open() : menu() != nullptr) && n < 400) {
            stack.tick();
            ++n;
        }
        return n;
    }
    void click_at(render::Point at) {
        ui::InputEvent e;
        e.button = ui::MouseButton::left;
        e.pos = at;
        e.type = ui::InputEvent::Type::mouse_down;
        stack.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    }
};

constexpr render::Point kBesidePanel{20, 200};
constexpr render::Point kLoad{340, 82};
constexpr int kRest = static_cast<int>(ui::kGameMenuRest);

}  // namespace

TEST_CASE("game menu: with \"Epilepsy friendly\" it rolls, and rests between two ways (#2641)", "[ui][game-menu]") {
    Rolling r;
    r.open();
    CHECK(r.until(true) == ui::kGameMenuSlideSteps);  // the first time as without the switch
    r.stack.handle(key(ui::Key::escape));
    CHECK(r.menu() != nullptr);
    const int closing = r.until(false);
    CHECK(closing >= kRest);
    CHECK(closing <= kRest + ui::kGameMenuSlideSteps);
    r.open();
    CHECK(r.until(true) >= kRest);
    r.wait(2 * kRest);
    r.stack.handle(key(ui::Key::escape));  // after a while nothing has to wait
    CHECK(r.until(false) == ui::kGameMenuSlideSteps);
    CHECK(r.below.empty());
    // Without the switch, and with "Calm pictures" alone, it never rests.
    for (const bool calm : {false, true}) {
        ui::set_access_look({.calm = calm});
        r.open();
        CHECK(r.until(true) == ui::kGameMenuSlideSteps);
        r.stack.handle(key(ui::Key::escape));
        CHECK(r.until(false) == ui::kGameMenuSlideSteps);
    }
}

TEST_CASE("game menu: while it rests or rolls the last key counts (#2641)", "[ui][game-menu]") {
    Rolling r;
    r.open();
    r.wait(3);
    r.stack.handle(key(ui::Key::escape));  // it is still coming
    CHECK(r.until(false) < 2 * (kRest + ui::kGameMenuSlideSteps));
    r.open();
    r.wait(2);
    r.stack.handle(key(ui::Key::escape));  // not seen yet: it does not come at all
    CHECK(r.until(false) == 1);
    r.open();
    r.wait(2);
    r.stack.handle(key(ui::Key::escape));
    r.stack.handle(letter('g'));
    CHECK(r.until(true) < 2 * kRest);
    r.stack.handle(key(ui::Key::escape));
    r.wait(2);
    r.stack.handle(letter('g'));  // it has not gone yet: it stays
    r.wait(2 * kRest);
    CHECK(r.still_open());
    r.stack.handle(key(ui::Key::escape));
    r.wait(3);
    r.stack.handle(letter('g'));  // it is going: it comes back
    r.wait(3 * kRest);
    CHECK(r.still_open());
    CHECK(r.below.empty());
}

TEST_CASE("game menu: a rest costs no click and no letter (#2641)", "[ui][game-menu]") {
    SECTION("before the panel comes the click is for what is seen: the screen below") {
        Rolling r;
        r.open();
        (void)r.until(true);
        r.stack.handle(key(ui::Key::escape));
        (void)r.until(false);
        r.open();
        r.wait(20);
        r.click_at(kLoad);
        CHECK(r.menu() == nullptr);
        REQUIRE(r.below.size() == 2);
        CHECK(r.below[0].type == ui::InputEvent::Type::mouse_down);
        CHECK(r.below[1].type == ui::InputEvent::Type::mouse_up);
        CHECK(r.below[1].pos == kLoad);
    }
    SECTION("a letter for the menu waits until it is open, a click while it rolls as well") {
        Rolling r;
        r.open();
        (void)r.until(true);
        r.stack.handle(key(ui::Key::escape));
        (void)r.until(false);
        r.open();
        r.wait(20);
        r.stack.handle(letter('l'));
        (void)r.until(true);
        REQUIRE(r.menu() != nullptr);
        CHECK(r.menu()->state().page == ui::GameMenuPage::load);
        r.stack.handle(key(ui::Key::escape));
        (void)r.until(false);
        r.open();
        r.wait(kRest + 3);
        REQUIRE(r.menu() != nullptr);
        CHECK(r.menu()->state().slide);
        r.click_at(kLoad);
        (void)r.until(true);
        REQUIRE(r.menu() != nullptr);
        CHECK(r.menu()->state().page == ui::GameMenuPage::load);
        CHECK(r.below.empty());
    }
    SECTION("before the panel goes a click on it is its own, and one beside it goes to the screen below at once") {
        Rolling r;
        r.open();
        (void)r.until(true);
        r.stack.handle(key(ui::Key::escape));
        r.wait(20);
        r.click_at(kLoad);
        r.wait(2 * kRest);
        REQUIRE(r.still_open());
        CHECK(r.menu()->state().page == ui::GameMenuPage::load);
        r.stack.handle(key(ui::Key::escape));
        (void)r.until(false);
        r.open();
        (void)r.until(true);
        r.stack.handle(key(ui::Key::escape));
        r.wait(20);
        CHECK(r.below.empty());
        r.click_at(kBesidePanel);
        CHECK(r.menu() == nullptr);
        CHECK(r.below.size() == 2);
    }
    SECTION("without a rest it is as without the switch: nothing counts while it moves") {
        Rolling r;
        r.open();
        r.wait(3);
        r.click_at(kLoad);
        r.stack.handle(letter('l'));
        (void)r.until(true);
        REQUIRE(r.menu() != nullptr);
        CHECK(r.menu()->state().page == ui::GameMenuPage::main);
        CHECK(r.below.empty());
    }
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
    for (const std::int32_t bar : {198, 220}) {  // the volume bars: silent (#1656)
        CHECK(screen.click_sound({panel.x + 70, panel.y + bar}) == ui::ClickSound::none);
    }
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

TEST_CASE(
    "game menu: the box of a switch sounds as a button, its text as a field, between two lines is nothing (#1977)",
    "[ui][game-menu]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(false), still(), actions(log));
    screen.handle(letter('o'));
    // The original's fields: the box at 170,66, 23 x 13, its text beside it 195 x 13, the lines 17 apart.
    CHECK(screen.click_sound({175, 70}) == ui::ClickSound::button);
    CHECK(screen.click_sound({300, 70}) == ui::ClickSound::field);
    CHECK(screen.click_sound({300, 81}) == ui::ClickSound::none);
    CHECK(screen.click_sound({390, 70}) == ui::ClickSound::none);
    const bool before = screen.state().options.*(kGameOptionFields[0].field);
    click(screen, {300, 81});
    CHECK(screen.state().options.*(kGameOptionFields[0].field) == before);
    click(screen, {300, 78});
    CHECK(screen.state().options.*(kGameOptionFields[0].field) == !before);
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
    SECTION("Ctrl and Backspace empty the name at any time (#1398)") {
        click(screen, row_at(4));
        screen.handle(letter('z'));
        screen.handle(key(ui::Key::left));
        ui::InputEvent all = key(ui::Key::backspace);
        all.ctrl = true;
        screen.handle(all);
        CHECK(screen.state().edit->text.empty());
        screen.handle(letter('q'));
        CHECK(screen.state().edit->text == "q");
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
    SECTION("a damaged slot: Classic goes on with its mark, as the original; the Remake starts anew (#597)") {
        click(screen, row_at(2));
        CHECK(screen.state().edit->text == "bad");
        screen.handle(letter('z'));
        screen.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 2 'badz'");
        ui::GameMenuState remake = still();
        remake.fresh_names = true;
        ui::GameMenuScreen own(blank_art(false), remake, actions(log));
        own.handle(letter('s'));
        click(own, row_at(2));
        CHECK(own.state().edit->text.empty());
        own.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 2 ''");  // the default name
        ui::GameMenuScreen again(blank_art(false), remake, actions(log));
        again.handle(letter('s'));
        click(again, row_at(2));
        again.handle(letter('z'));
        again.handle(key(ui::Key::enter));
        CHECK(log.last() == "save 2 'z'");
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

TEST_CASE("game menu: a save that is written after the question of a box closes the menu, too (#1122)",
          "[ui][game-menu]") {
    Log log;
    bool written = false;
    ui::GameMenuActions a = actions(log);
    a.save = [](std::size_t, const std::string&) -> std::optional<ui::Transition> {
        return ui::Transition::push(std::make_unique<ui::ConfirmBoxScreen>(nullptr, nullptr, "?", [](bool) {}));
    };
    a.saved_later = [&written] { return std::exchange(written, false); };
    ui::GameMenuScreen screen(blank_art(false), still(), std::move(a));
    screen.handle(letter('s'));
    click(screen, row_at(0));
    CHECK(screen.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::push);
    CHECK(screen.tick().kind == ui::Transition::Kind::stay);  // NO: the list stays open
    written = true;
    CHECK(screen.tick().kind == ui::Transition::Kind::pop);
}

TEST_CASE("question box: ENTER is no YES where it may still belong to something else (#1122)", "[ui][game-menu]") {
    for (const bool counts : {true, false}) {
        ui::ConfirmBoxScreen box(nullptr, nullptr, "?", [](bool) {});
        std::optional<bool> answer;
        box.set_enter_counts(counts);
        box.set_follow_up([&answer](bool yes) {
            answer = yes;
            return ui::Transition::pop();
        });
        CHECK((box.handle(key(ui::Key::enter)).kind == ui::Transition::Kind::pop) == counts);
        CHECK(answer.has_value() == counts);
        answer.reset();
        CHECK(box.handle(letter('y')).kind == ui::Transition::Kind::pop);
        CHECK(answer == true);
        CHECK(box.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
        CHECK(answer == false);
    }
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

namespace {

// Two palettes with the same colours at other numbers, as the map's and a battle's: number i of the second holds what
// number 255 - i of the first holds.
std::pair<formats::Vga6Palette, formats::Vga6Palette> map_and_foreign_palette() {
    formats::Vga6Palette map{};
    // Full of colours as the game's palettes: the original's colour search looks at runs of red values.
    for (std::size_t i = 1; i < 255; ++i) {
        map[i] = {static_cast<std::uint8_t>(i % 64), static_cast<std::uint8_t>(i * 5 % 64),
                  static_cast<std::uint8_t>(i * 9 % 64)};
    }
    map[1] = {18, 18, 20};    // the panel's ground
    map[0x7E] = {63, 32, 0};  // the body of a row's text
    map[0x5B] = {50, 24, 0};
    formats::Vga6Palette foreign{};
    for (std::size_t i = 1; i < 255; ++i) {
        foreign[i] = map[255 - i];
    }
    return {map, foreign};
}

}  // namespace

TEST_CASE("menu colours: over another palette the menu keeps its colours", "[ui][game-menu][native]") {
    const auto [map, foreign] = map_and_foreign_palette();
    auto art = std::make_shared<ui::GameMenuArt>(*blank_art(false));
    art->made_for = map;
    ui::MenuColours colours(map);
    // On the map's own palette every number stays.
    colours.follow(map);
    CHECK(colours.colour(1) == 1);
    CHECK(colours.colour(0x7E) == 0x7E);
    CHECK(colours.tables() == 0);
    // Over the foreign one: ground and text are found again and differ clearly.
    colours.follow(foreign);
    colours.follow(foreign);
    CHECK(colours.tables() == 1);  // made once for one palette
    CHECK(foreign[colours.colour(1)] == map[1]);
    CHECK(foreign[colours.colour(0x7E)] == map[0x7E]);
    CHECK(ui::colour_distance(foreign[colours.colour(0x7E)], foreign[colours.colour(1)]) > 1000);
    render::TextStyle style;
    style.colours = {0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E};
    style.outline_colour = 1;
    CHECK(foreign[colours.style(style).colours[1]] == map[0x7E]);
    CHECK(foreign[colours.style(style).outline_colour] == map[1]);  // converted once: twice is another colour
    // The drawn panel shows the map's colour; on the map its number does not change.
    ui::Surface surface;
    surface.set_palette(foreign);
    ui::draw_game_menu(surface, *art, {}, nullptr, &colours);
    const render::Point inside{ui::kGameMenuAt.x + 5, ui::kGameMenuAt.y + 5};
    CHECK(foreign[surface.pixels().at(inside)] == map[1]);
    CHECK(surface.pixels().at({0, 0}) == 0);  // nothing outside the panel
    surface.set_palette(map);
    ui::draw_game_menu(surface, *art, {}, nullptr, &colours);
    CHECK(surface.pixels().at(inside) == 1);
    CHECK(colours.tables() == 2);
}

TEST_CASE("menu colours: over a battle the menu looks as on the map (needs MOO2_LBX_DIR)",
          "[ui][game-menu][native][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    content::DataFiles files{content::from_utf8(dir)};
    ui::Assets assets(files);
    const auto art = ui::load_game_menu_art(assets, false);
    REQUIRE(art);
    REQUIRE((*art)->made_for);
    const auto battle = ui::load_tactical_art(assets, ui::TacticalSetup{});
    REQUIRE(battle);
    const formats::Vga6Palette& map = *(*art)->made_for;
    const formats::Vga6Palette& other = (*battle)->palette;
    REQUIRE(map != other);
    ui::GameMenuArt plain = **art;  // as before #546: the numbers as they are
    plain.made_for.reset();
    for (const ui::GameMenuPage page :
         {ui::GameMenuPage::main, ui::GameMenuPage::settings, ui::GameMenuPage::load, ui::GameMenuPage::save}) {
        CAPTURE(static_cast<int>(page));
        ui::GameMenuState state;
        state.page = page;
        state.lists = std::vector<ui::SaveRows>(1);
        state.lists[0].rows[0] = {ui::SaveRow::State::ready, "a name", "3500.0", "today", 0};
        state.edit = ui::SaveNameEdit{.row = 2, .text = "typed", .cursor = 5, .cursor_lit = true};
        ui::Surface on_map;
        on_map.set_palette(map);
        ui::draw_game_menu(on_map, **art, state);
        ui::Surface unchanged;
        unchanged.set_palette(map);
        ui::draw_game_menu(unchanged, plain, state);
        ui::Surface fought;
        fought.set_palette(other);
        ui::draw_game_menu(fought, **art, state);
        ui::Surface raw;
        raw.set_palette(other);
        ui::draw_game_menu(raw, plain, state);
        std::int64_t pixels = 0;
        std::int64_t off = 0;      // the sum of the squared distances to the look on the map
        std::int64_t off_raw = 0;  // the same without the recolouring
        std::int32_t changed_on_map = 0;
        const render::Rect panel{ui::kGameMenuAt.x, ui::kGameMenuAt.y, 279, 378};
        for (std::int32_t y = panel.y; y < panel.y + panel.h; ++y) {
            for (std::int32_t x = panel.x; x < panel.x + panel.w; ++x) {
                const std::uint8_t at = on_map.pixels().at({x, y});
                changed_on_map += at != unchanged.pixels().at({x, y}) ? 1 : 0;
                if (at == 0) {
                    continue;
                }
                ++pixels;
                off += ui::colour_distance(other[fought.pixels().at({x, y})], map[at]);
                off_raw += ui::colour_distance(other[raw.pixels().at({x, y})], map[at]);
            }
        }
        CHECK(changed_on_map == 0);
        REQUIRE(pixels > 10000);
        INFO("mean squared distance " << off / pixels << ", without recolouring " << off_raw / pixels);
        CHECK(off / pixels < 60);  // under 8 of 63 steps on the average
        CHECK(off * 4 < off_raw);
    }
}

TEST_CASE("game menu: a slider that is dragged stays where it is when a box opens over it (#911)", "[ui][game-menu]") {
    Log log;
    ui::GameMenuActions a = actions(log);
    a.levels = [] { return std::pair{50, 100}; };
    a.quit = [] { return ui::Transition::push(std::make_unique<ui::WarningBoxScreen>(nullptr, nullptr, "?")); };
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    auto owned = std::make_unique<ui::GameMenuScreen>(blank_art(false), still(), std::move(a));
    const ui::GameMenuScreen& menu = *owned;
    stack.push(std::move(owned));
    const auto mouse = [&stack](ui::InputEvent::Type type, render::Point at) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.button = ui::MouseButton::left;
        stack.handle(e);
    };
    const render::Point slider{144 + 62 + 100, 25 + 194 + 5};
    mouse(ui::InputEvent::Type::mouse_down, slider);
    CHECK(menu.state().music == 100);
    stack.handle(letter('q'));
    REQUIRE(stack.top()->name() == "warning-box");
    mouse(ui::InputEvent::Type::mouse_up, slider);
    stack.handle(key(ui::Key::escape));
    REQUIRE(stack.top()->name() == "game-menu");
    mouse(ui::InputEvent::Type::mouse_move, {144 + 62 + 20, 300});
    CHECK(menu.state().music == 100);
    CHECK(log.last() == "music 64 released");  // what was chosen is written down
}

TEST_CASE("game menu: no help box opens while the left button drags a slider (#911)", "[ui][game-menu]") {
    Log log;
    ui::ScreenStack stack;
    stack.set_fade_speed(0);
    int boxes = 0;
    stack.set_help_opener([&boxes](std::size_t, ui::HelpLook) {
        ++boxes;
        return std::make_unique<ui::WarningBoxScreen>(nullptr, nullptr, "?");
    });
    stack.push(std::make_unique<ui::GameMenuScreen>(blank_art(false), still(), actions(log)));
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {144 + 62 + 100, 25 + 194 + 5};
    e.button = ui::MouseButton::left;
    stack.handle(e);
    ui::InputEvent right = e;
    right.button = ui::MouseButton::right;
    right.pos = {144 + 50, 25 + 50};  // SAVE GAME, which has a help text
    stack.handle(right);
    CHECK(boxes == 0);
    e.type = ui::InputEvent::Type::mouse_up;
    stack.handle(e);
    stack.handle(right);
    CHECK(boxes == 1);
}

TEST_CASE("game menu: the name of a save is a text field in the Remake, in Classic as before (#1459)",
          "[ui][game-menu][text-edit]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Log log;
        ui::GameMenuState start = still();
        start.fresh_names = !classic;
        test::FieldStack f(classic);
        auto& menu = f.open<ui::GameMenuScreen>(blank_art(false), start, actions(log));
        f.type("s");
        f.click(row_at(0));
        REQUIRE(menu.state().edit);
        CHECK(menu.state().edit->field.has_value() == !classic);
        f.key(ui::Key::left);
        f.type("x");
        CHECK(menu.state().edit->text == "firsxt");  // both know Left
        f.key(ui::Key::home, true);
        f.type("y");
        CHECK(menu.state().edit->text == (classic ? "firsxyt" : "yt"));
        f.clipboard = "Who? „Me“";
        f.ctrl('v');
        CHECK((menu.state().edit->text == "yWho? \"Me\"t") == !classic);
        CHECK(menu.state().page == ui::GameMenuPage::save);
        f.key(ui::Key::enter);
        CHECK(log.calls.size() == 1);
    }
}

TEST_CASE("game menu: Backspace as the first key empties the name in the Remake too, a click in it does not start anew",
          "[ui][game-menu][text-edit]") {
    Log log;
    test::FieldStack f(false);
    auto& menu = f.open<ui::GameMenuScreen>(blank_art(false), still(), actions(log));
    f.type("s");
    f.click(row_at(0));
    f.key(ui::Key::backspace);
    CHECK(menu.state().edit->text.empty());
    f.type("ab");
    f.click(row_at(0));
    CHECK(menu.state().edit->text == "ab");
    f.key(ui::Key::enter);
    CHECK(log.last() == "save 0 'ab'");
}

TEST_CASE("game menu: marking letters of a name ends when another window opens", "[ui][game-menu][text-edit]") {
    Log log;
    auto art = std::make_shared<ui::GameMenuArt>(*blank_art(false));
    auto fonts = std::make_shared<render::FontSet>();
    fonts->faces[2].advance.fill(8);
    art->fonts = fonts;
    test::FieldStack f(false);
    auto& menu = f.open<ui::GameMenuScreen>(art, still(), actions(log));
    f.type("s");
    f.click(row_at(0));
    REQUIRE(menu.state().edit);
    const render::Point in = row_at(0);
    f.lose_release(in, {in.x - 60, in.y});
    f.type("x");
    CHECK(menu.state().edit->text.size() == 6);  // "first" and the x: no letter was replaced
}

TEST_CASE("game menu: a saved game is chosen, named and loaded with keys alone in the Remake (#1420)",
          "[ui][game-menu][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Log log;
        ui::GameMenuState start = still();
        start.fresh_names = true;
        auto made = std::make_unique<ui::GameMenuScreen>(blank_art(false), start, actions(log, 3));
        const auto& state = made->state();
        test::KeyWalk walk(std::move(made), classic);
        walk.letter('l');
        if (classic) {
            walk.press({Key::down, Key::tab, Key::space, Key::page_down});
            CHECK(log.calls.empty());
            CHECK(state.list == 0);    // the original has one list and no such key (#1560)
            walk.press({Key::enter});  // a click where the pointer is, here beside the menu: it closes
            CHECK(log.calls.empty());
            continue;
        }
        walk.press({Key::down});  // on the slot used last
        CHECK(walk.stack.top()->marked() == 0);
        walk.press({Key::down, Key::down, Key::enter});
        CHECK(log.last() == "bad 0 2");
        // The two halves of the switch between the lists; Page Down does the same.
        walk.choose(ui::kSaveRows + 3);
        CHECK(state.list == 1);
        walk.press({Key::page_down});
        CHECK(state.list == 2);
        walk.choose(ui::kSaveRows + 2);
        CHECK(state.list == 1);
        walk.choose(ui::kSaveRows + 1);  // CANCEL
        CHECK(state.page == ui::GameMenuPage::main);
        // SAVE into the fifth slot with a name.
        walk.letter('s');
        walk.choose(4);
        REQUIRE(state.edit);
        CHECK(state.edit->row == 4);
        walk.letter('a');
        walk.press({Key::space});
        walk.letter('b');
        CHECK(state.edit->text == "a b");
        walk.press({Key::enter});
        CHECK(log.last() == "save 4 'a b'");
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("game menu: the mark waits until the panel stands (#1420)", "[ui][game-menu][mark]") {
    Log log;
    ui::GameMenuScreen screen(blank_art(true), {}, actions(log));
    CHECK(screen.mark_fields().places.size() == ui::kSaveRows + 2);  // the load list of the main menu
    CHECK(screen.mark_fields().first == 0);
    ui::GameMenuState moving;
    moving.options.animations = true;
    moving.page = ui::GameMenuPage::load;
    const ui::GameMenuScreen slides(blank_art(false), moving, actions(log));
    REQUIRE(slides.state().slide);
    CHECK(slides.mark_fields().places.empty());
}

TEST_CASE("game menu: Enter pressed several times quickly loads and saves nothing (#1420)", "[ui][game-menu][mark]") {
    using ui::Key;
    for (const bool save : {false, true}) {
        CAPTURE(save);
        Log log;
        ui::GameMenuState start = still();
        start.fresh_names = true;
        auto made = std::make_unique<ui::GameMenuScreen>(blank_art(false), start, actions(log, 3));
        const auto& state = made->state();
        test::KeyWalk walk(std::move(made));
        walk.press({Key::down});  // the player goes by keys already
        walk.wait(30);
        walk.letter(save ? 's' : 'l');
        const auto wanted = save ? ui::GameMenuPage::save : ui::GameMenuPage::load;
        REQUIRE(state.page == wanted);
        for (int n = 0; n < 4; ++n) {  // the hand goes on, five times a second
            walk.wait(12);
            walk.press_quickly(Key::enter);
        }
        CHECK(log.calls.empty());
        CHECK_FALSE(state.edit);
        CHECK(walk.stack.marked_place());
        walk.wait(ui::kMarkRestTicks);  // the player has looked: now it counts
        walk.press({Key::enter});
        CHECK((state.edit.has_value() || !log.calls.empty()));
    }
}

TEST_CASE("game menu: LOAD and SAVE each begin on the slot used last (#1420)", "[ui][game-menu][mark]") {
    using ui::Key;
    Log log;
    ui::GameMenuState start = still();
    start.fresh_names = true;
    auto made = std::make_unique<ui::GameMenuScreen>(blank_art(false), start, actions(log, 3));
    const auto& state = made->state();
    test::KeyWalk walk(std::move(made));
    walk.letter('l');
    walk.choose(ui::kSaveRows + 1);  // CANCEL
    REQUIRE(state.page == ui::GameMenuPage::main);
    walk.wait(30);
    walk.letter('s');
    REQUIRE(state.page == ui::GameMenuPage::save);
    walk.wait(30);
    CHECK(walk.stack.top()->marked() == 0);
}

TEST_CASE("lost press: GAME menu and warning box (#1507)", "[ui][lost-press]") {
    // A volume bar tells its last place once more, and nothing else is called.
    for (const bool main_menu : {false, true}) {
        INFO("over the main menu " << main_menu);
        Log log;
        lost_press::check<ui::GameMenuScreen>(
            [&] { return std::make_unique<ui::GameMenuScreen>(blank_art(main_menu), still(), actions(log)); },
            {.points = {{130 + 100, 25 + 205}, {130 + 100, 25 + 255}, {30, 240}},
             .acts = [&log] { return static_cast<int>(log.calls.size()); }});
    }
    Log log;
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::GameMenuScreen>(blank_art(false), still(), actions(log)));
    std::optional<render::Point> bar;
    for (std::int32_t y = 26; y < 400 && !bar; ++y) {
        ui::GameMenuScreen probe(blank_art(false), still(), actions(log));
        log.calls.clear();
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.pos = {300, y};
        (void)probe.handle(e);
        if (!log.calls.empty()) {
            bar = e.pos;
        }
    }
    REQUIRE(bar);
    log.calls.clear();
    ui::InputEvent down;
    down.type = ui::InputEvent::Type::mouse_down;
    down.pos = *bar;
    stack.handle(down);
    REQUIRE(log.calls.size() == 1);
    stack.forget_press();
    REQUIRE(log.calls.size() == 2);
    CHECK(log.calls[1] == log.calls[0] + " released");  // stored where the bar stands, not at 0
    CHECK(log.calls[0] != "music 0");
    lost_press::check<ui::WarningBoxScreen>(
        [] { return std::make_unique<ui::WarningBoxScreen>(nullptr, nullptr, "?"); });
}

TEST_CASE("game menu: a key that turns the page takes a held press with it in the Remake", "[ui][game-menu]") {
    Log log;
    auto owned = std::make_unique<ui::GameMenuScreen>(blank_art(false), still(), actions(log, 3));
    const ui::GameMenuScreen& menu = *owned;
    ui::ScreenStack stack;
    stack.push(std::move(owned));
    const auto send = [&stack](ui::InputEvent::Type type) {
        ui::InputEvent e;
        e.type = type;
        e.pos = row_at(0);
        e.button = ui::MouseButton::left;
        stack.handle(e);
    };
    send(ui::InputEvent::Type::mouse_down);
    ui::InputEvent load;
    load.type = ui::InputEvent::Type::key_down;
    load.key = ui::Key::character;
    load.character = 'l';
    stack.handle(load);
    for (int k = 0; k < 60; ++k) {
        stack.tick();
    }
    REQUIRE(menu.state().page == ui::GameMenuPage::load);
    send(ui::InputEvent::Type::mouse_up);
    CHECK(log.calls.empty());
}

// Every step seen in the original (2026-12-28, English 1.31).
TEST_CASE("game menu: a volume bar follows the pointer only while it lies under it (#2064)", "[ui][game-menu]") {
    constexpr render::Point kMusic{144 + 62 + 100, 25 + 194 + 5}, kEffects{144 + 62 + 60, 25 + 216 + 5},
        kPanel{144 + 62 + 20, 25 + 170}, kBeside{600, 300};
    Log log;
    int kept = 0;
    const auto open = [&](ui::ScreenStack& stack) -> const ui::GameMenuScreen& {
        log.calls.clear();
        kept = 0;
        ui::GameMenuActions a = actions(log);
        a.levels = [] { return std::pair{50, 100}; };
        a.keep_volumes = [&kept] { ++kept; };
        stack.set_fade_speed(0);
        stack.set_original_keys([] { return true; });
        auto owned = std::make_unique<ui::GameMenuScreen>(blank_art(false), still(), std::move(a));
        const ui::GameMenuScreen& menu = *owned;
        stack.push(std::move(owned));
        return menu;
    };
    const auto drag = [](ui::ScreenStack& stack, std::initializer_list<render::Point> way) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        for (const render::Point at : way) {
            e.pos = at;
            stack.handle(e);
            e.type = ui::InputEvent::Type::mouse_move;
        }
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
    };
    {  // off the bar its value stays, let go there nothing more happens
        ui::ScreenStack stack;
        const auto& menu = open(stack);
        drag(stack, {kMusic, kPanel});
        CHECK(menu.state().music == 100);
        CHECK(log.calls == std::vector<std::string>{"music 64"});
        CHECK(kept == 1);  // written down all the same
        CHECK(stack.size() == 1);
    }
    {  // the other bar follows then
        ui::ScreenStack stack;
        const auto& menu = open(stack);
        drag(stack, {kMusic, kEffects});
        CHECK(menu.state().music == 100);
        CHECK(menu.state().effects == 60);
        CHECK(log.last() == "effects 38 released");
        CHECK(kept == 0);
    }
    {  // from beside onto it
        ui::ScreenStack stack;
        const auto& menu = open(stack);
        drag(stack, {kPanel, kMusic, kPanel});
        CHECK(menu.state().music == 100);
        CHECK(kept == 1);
    }
    {  // let go beside the panel the menu closes, on SETTINGS its page opens
        ui::ScreenStack stack;
        open(stack);
        drag(stack, {kMusic, kBeside});
        CHECK(stack.finished());
        ui::ScreenStack other;
        const auto& menu = open(other);
        drag(other, {kMusic, {144 + 40 + 20, 25 + 307 + 10}});
        REQUIRE_FALSE(other.finished());
        CHECK(menu.state().page == ui::GameMenuPage::settings);
    }
}

// Seen in the original on 2026-12-31: a letter pressed while the panel moves, or while RETURN is held, counts
// afterwards in the window that is open then (docs/re/input-fields.md). In the Remake it does nothing.
TEST_CASE("game menu: Classic keeps a letter pressed while the panel moves (#2603)",
          "[ui][game-menu][classic][clicks]") {
    // The map: it writes down its keys.
    struct Map final : ui::Screen {
        explicit Map(std::string& to) : keys(&to) {}
        [[nodiscard]] std::string_view name() const noexcept override { return "map"; }
        ui::Transition handle(const ui::InputEvent& e) override {
            if (e.type == ui::InputEvent::Type::key_down) {
                *keys += e.character;
            }
            return ui::Transition::stay();
        }
        void draw(ui::Surface& /*surface*/) override {}
        std::string* keys;
    };
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        std::string keys;
        Log log;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<Map>(keys));
        auto made = std::make_unique<ui::GameMenuScreen>(blank_art(false), ui::GameMenuState{}, actions(log));
        const ui::GameMenuScreen& menu = *made;
        stack.push(std::move(made));
        // Pressed while it opens.
        stack.tick();
        test::type_letters(stack, "l");
        for (int n = 0; n < 2 * ui::kGameMenuSlideSteps; ++n) {
            stack.tick();
        }
        REQUIRE(stack.size() == 2);
        CHECK(menu.state().page == (classic ? ui::GameMenuPage::load : ui::GameMenuPage::main));
        CHECK(keys.empty());
    }
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        std::string keys;
        Log log;
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<Map>(keys));
        stack.push(std::make_unique<ui::GameMenuScreen>(blank_art(false), ui::GameMenuState{}, actions(log)));
        for (int n = 0; n < 2 * ui::kGameMenuSlideSteps; ++n) {
            stack.tick();
        }
        const render::Point back{295 + 40, 332 + 10};  // RETURN
        test::mouse_part(stack, test::MouseType::mouse_down, back);
        if (classic) {
            test::type_letters(stack, "p");
        }
        test::mouse_part(stack, test::MouseType::mouse_up, back);
        CHECK(stack.size() == 2);  // it slides away
        test::type_letters(stack, "t");
        for (int n = 0; n < 2 * ui::kGameMenuSlideSteps; ++n) {
            stack.tick();
        }
        CHECK(stack.size() == 1);
        CHECK(keys == (classic ? "pt" : ""));  // in their order
    }
}
