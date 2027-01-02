// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The Remake's window SAVE (#2975, #2976): slots, names, buttons and keys with a host that knows no files. No game
// data.
#include "openmoo2/ui/save_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "key_walk.hpp"
#include "lost_press.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

// What the window asked for, and what it is told.
struct Told {
    std::vector<std::string> calls{};
    std::size_t count = 10;
    std::vector<std::size_t> empty{};  // of the slots
    std::optional<std::size_t> last{};
    bool more = false;
    bool later = false;
    bool fails = false;  // a save
    [[nodiscard]] std::string latest() const { return calls.empty() ? std::string{} : calls.back(); }
};

class Host final : public SaveHost {
public:
    explicit Host(Told& told) : told_(told) {}
    std::vector<LoadLine> slots() override {
        std::vector<LoadLine> out;
        for (std::size_t i = 0; i < told_.count; ++i) {
            const bool empty = std::ranges::find(told_.empty, i) != told_.empty.end();
            out.push_back(
                {.row = {empty ? SaveRow::State::empty : SaveRow::State::ready, empty ? "" : "old", "", "", 0},
                 .bright = told_.last == i,
                 .can_go = !empty,
                 .name = empty ? std::nullopt : std::optional<std::string>{"old"}});
        }
        return out;
    }
    bool changed() override { return std::exchange(told_.more, false); }
    Transition save(std::size_t slot, const std::string& name) override {
        told_.calls.push_back("save " + std::to_string(slot) + " '" + name + "'");
        return told_.fails ? Transition::stay() : Transition::pop();
    }
    bool saved() override { return std::exchange(told_.later, false); }
    Transition delete_slot(std::size_t slot) override {
        told_.calls.push_back("delete " + std::to_string(slot));
        return Transition::stay();
    }

private:
    Told& told_;
};

std::unique_ptr<SaveScreen> make(Told& told, Language language = Language::english) {
    return std::make_unique<SaveScreen>(nullptr, std::make_unique<Host>(told), language);
}

InputEvent key(Key k, char c = 0) {
    InputEvent e;
    e.type = InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

Transition click(SaveScreen& screen, render::Rect at, MouseButton button = MouseButton::left) {
    InputEvent e;
    e.button = button;
    e.clicks = 1;
    e.pos = {at.x + at.w / 2, at.y + at.h / 2};
    e.type = InputEvent::Type::mouse_down;
    Transition down = screen.handle(e);
    e.type = InputEvent::Type::mouse_up;
    Transition up = screen.handle(e);
    return down.kind != Transition::Kind::stay ? std::move(down) : std::move(up);
}

render::Rect row(std::size_t visible) {
    return load_row_rect(LoadPage::saves, visible);
}

}  // namespace

TEST_CASE("save window: a click on a slot types its name, Enter and SAVE write (#2975)", "[ui][save-page]") {
    Told told{.empty = {3}};
    const auto page = make(told);
    CHECK_FALSE(page->chosen());
    CHECK(click(*page, save_button_rect(SaveButton::save)).kind == Transition::Kind::stay);  // where to?
    CHECK(told.calls.empty());
    click(*page, row(2));
    REQUIRE(page->naming() == "old");
    SECTION("the name stays when nothing is typed") {
        CHECK(page->handle(key(Key::enter)).kind == Transition::Kind::pop);
        CHECK(told.latest() == "save 2 'old'");
    }
    SECTION("Backspace as the first key empties it, letters go into it and press no button") {
        page->handle(key(Key::backspace));
        for (const char c : {'s', 'd', 'c'}) {
            page->handle(key(Key::character, c));
        }
        CHECK(page->naming() == "sdc");
        CHECK(told.calls.empty());
        click(*page, save_button_rect(SaveButton::save));
        CHECK(told.latest() == "save 2 'sdc'");
    }
    SECTION("an empty slot gets the game's own name when none is typed") {
        click(*page, row(3));
        REQUIRE(page->naming() == "");
        page->handle(key(Key::enter));
        CHECK(told.latest() == "save 3 ''");
    }
    SECTION("Escape, CANCEL and the right button write nothing") {
        CHECK(page->handle(key(Key::escape)).kind == Transition::Kind::pop);
        CHECK(click(*page, save_button_rect(SaveButton::cancel)).kind == Transition::Kind::pop);
        CHECK(click(*page, row(5), MouseButton::right).kind == Transition::Kind::pop);
        CHECK(told.calls.empty());
    }
}

TEST_CASE("save window: SAVE takes the slot used last, which it opens with (#2975)", "[ui][save-page]") {
    Told told{.count = 24, .last = 17};
    const auto page = make(told);
    CHECK(page->chosen() == 17);
    CHECK(page->first_line() == 8);
    CHECK(page->handle(key(Key::character, 's')).kind == Transition::Kind::pop);
    CHECK(told.latest() == "save 17 'old'");
}

TEST_CASE("save window: ten slots have no scroll bar, more can be scrolled to and saved into (#2975)",
          "[ui][save-page]") {
    Told told;
    const auto page = make(told);
    CHECK_FALSE(page->scrolls());
    CHECK(page->scroll_list(5) == 0);
    told.count = 20;
    told.more = true;
    page->tick();
    REQUIRE(page->scrolls());
    CHECK(page->scroll_list(100) == 10);
    click(*page, row(9));
    page->handle(key(Key::enter));
    CHECK(told.latest() == "save 19 'old'");
}

TEST_CASE("save window: DELETE asks for the chosen slot, and never for an empty one (#2976)", "[ui][save-page]") {
    Told told{.empty = {3}, .last = 1};
    const auto page = make(told);
    const render::Rect remove = save_button_rect(SaveButton::remove);
    click(*page, remove);
    CHECK(told.latest() == "delete 1");
    click(*page, row(6));
    click(*page, remove);  // also while its name is typed
    CHECK(told.latest() == "delete 6");
    CHECK_FALSE(page->naming());
    page->handle(key(Key::del));
    CHECK(told.calls.size() == 3);
    click(*page, row(3));
    click(*page, remove);
    CHECK(told.calls.size() == 3);
}

TEST_CASE("save window: when the last of the further slots goes nothing is chosen that is not there (#2976)",
          "[ui][save-page]") {
    Told told{.count = 21, .last = 20};
    const auto page = make(told);
    REQUIRE(page->chosen() == 20);
    told.count = 10;
    told.last.reset();
    told.more = true;
    page->tick();
    CHECK_FALSE(page->chosen());
    CHECK(page->first_line() == 0);
    CHECK(click(*page, save_button_rect(SaveButton::save)).kind == Transition::Kind::stay);
    CHECK(told.calls.empty());
}

TEST_CASE("save window: a box that has saved after all closes it", "[ui][save-page]") {
    Told told;
    const auto page = make(told);
    CHECK(page->tick().kind == Transition::Kind::stay);
    told.later = true;
    CHECK(page->tick().kind == Transition::Kind::pop);
}

TEST_CASE("save window: a typed name stays when the game could not be saved (#2975)", "[ui][save-page]") {
    Told told{.empty = {3}, .fails = true};
    const auto page = make(told);
    click(*page, row(3));
    for (const char c : {'s', 'd', 'c'}) {
        page->handle(key(Key::character, c));
    }
    CHECK(page->handle(key(Key::enter)).kind == Transition::Kind::stay);
    CHECK(page->naming() == "sdc");
    CHECK(click(*page, save_button_rect(SaveButton::save)).kind == Transition::Kind::stay);
    CHECK(page->naming() == "sdc");
    told.fails = false;
    CHECK(page->handle(key(Key::enter)).kind == Transition::Kind::pop);
    CHECK(told.calls == std::vector<std::string>{"save 3 'sdc'", "save 3 'sdc'", "save 3 'sdc'"});
}

TEST_CASE("save window: with keys alone, in both languages (#2975)", "[ui][save-page][marks]") {
    Told told{.count = 20, .last = 0};
    auto made = make(told);
    SaveScreen& page = *made;
    test::KeyWalk walk(std::move(made));
    CHECK(test::arrows_reach_all(page.mark_fields()));
    walk.press({Key::down});  // shows the mark
    for (int n = 0; n < 11; ++n) {
        walk.press({Key::down});
    }
    CHECK(page.first_line() == 2);
    walk.press({Key::enter});
    CHECK(page.chosen() == 11);
    CHECK(page.naming());
    Told german{.last = 4};
    const auto de = make(german, Language::german);
    de->handle(key(Key::character, 'l'));  // LÖSCHEN
    CHECK(german.latest() == "delete 4");
    de->handle(key(Key::character, 's'));  // SPEICHERN
    CHECK(german.latest() == "save 4 'old'");
    CHECK(de->handle(key(Key::character, 'a')).kind == Transition::Kind::pop);
}

TEST_CASE("save window: no more than 30 signs", "[ui][save-page][text-edit]") {
    Told told{.empty = {0}};
    const auto page = make(told);
    click(*page, row(0));
    for (int n = 0; n < 50; ++n) {
        page->handle(key(Key::character, 'x'));
    }
    REQUIRE(page->naming());
    CHECK(page->naming()->size() == kSaveNameKeys);
}

TEST_CASE("lost press: window SAVE (#1507, #2975)", "[ui][lost-press]") {
    Told told{.count = 30, .last = 2};
    lost_press::check<SaveScreen>([&told] { return make(told); },
                                  {.acts = [&told] { return static_cast<int>(told.calls.size()); }});
}

TEST_CASE("save window: SAVE and DELETE mean the slot the arrow keys have gone to, also within one tick (#2975)",
          "[ui][save-page][marks]") {
    for (const bool remove : {false, true}) {
        Told told{.count = 20, .last = 0};
        auto made = make(told);
        SaveScreen& page = *made;
        test::KeyWalk walk(std::move(made));
        for (int n = 0; n < 4; ++n) {  // the first one shows the mark
            walk.press_quickly(Key::down);
        }
        if (remove) {
            walk.press_quickly(Key::del);
        } else {
            walk.letter('s');
        }
        CHECK(told.calls == std::vector<std::string>{remove ? "delete 3" : "save 3 'old'"});
        CHECK((remove ? page.chosen() == 3 : walk.stack.finished()));
    }
}

TEST_CASE("save window: the list stands still while a name is typed (#2975)", "[ui][save-page]") {
    Told told{.count = 20};
    const auto page = make(told);
    click(*page, row(0));
    REQUIRE(page->naming());
    InputEvent wheel;
    wheel.type = InputEvent::Type::mouse_wheel;
    wheel.wheel = -1;
    wheel.pos = {300, 200};
    page->handle(wheel);
    CHECK(page->scroll_list(4) == 0);
    const render::Rect list = kLoadPanel.list();
    click(*page, {list.x + list.w - 12, list.y + 280, 4, 4});  // in the track of the bar
    CHECK(page->first_line() == 0);
    page->handle(key(Key::enter));
    CHECK(told.latest() == "save 0 'old'");
}

TEST_CASE("save window: a slot without a name to go on with begins empty (#572)", "[ui][save-page]") {
    Told told{.empty = {3}};
    const auto page = make(told);
    click(*page, row(3));
    CHECK(page->naming() == "");
}
