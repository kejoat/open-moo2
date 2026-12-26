// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Playing without a mouse (#1412, docs/design/play-without-mouse.md): the way of the mark from place to place, and what
// the screen stack does with it on a made-up window. No game data.
#include "openmoo2/ui/field_mark.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

using namespace openmoo2;
using ui::Key;
using ui::MarkStep;

namespace {

ui::InputEvent key(Key k, bool shift = false) {
    ui::InputEvent e;
    e.key = k;
    e.shift = shift;
    return e;
}

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

// What a window was told and what it did; it lives longer than the window.
struct Seen {
    std::vector<std::string> events;
    std::vector<std::size_t> chosen;
    std::size_t keys = 0;
};

// A window with places in a grid of two columns; a click on one chooses it, at the press or at the release.
class Window final : public ui::Screen {
public:
    enum class Acts : std::uint8_t { at_press, at_release };
    Window(Seen& seen, Acts acts, std::size_t count = 6) : seen_(&seen), acts_(acts) {
        for (std::size_t i = 0; i < count; ++i) {
            fields_.places.push_back(
                {100 + 200 * static_cast<std::int32_t>(i % 2), 100 + 40 * static_cast<std::int32_t>(i / 2), 150, 20});
        }
    }
    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] bool opaque() const noexcept override { return opaque_; }
    [[nodiscard]] bool takes_text() const noexcept override { return text_; }
    [[nodiscard]] bool wide() const noexcept override { return grows_; }
    [[nodiscard]] bool shows_more(render::Size /*canvas*/, render::Size /*than*/) const override { return grows_; }
    [[nodiscard]] ui::MarkFields mark_fields() const override { return fields_; }
    ui::Transition handle(const ui::InputEvent& e) override {
        using Type = ui::InputEvent::Type;
        if (e.type == Type::key_down) {
            ++seen_->keys;
            return e.key == Key::escape ? ui::Transition::pop() : ui::Transition::stay();
        }
        const auto on = at(e.pos);
        const std::string where = on ? std::to_string(*on) : "-";
        seen_->events.push_back((e.type == Type::mouse_move   ? "move "
                                 : e.type == Type::mouse_down ? "down "
                                                              : "up ") +
                                where);
        if (on && e.type == (acts_ == Acts::at_press ? Type::mouse_down : Type::mouse_up)) {
            seen_->chosen.push_back(*on);
            return then_ ? then_() : ui::Transition::stay();
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override {
        if (opaque_) {
            s.fill(5);
        } else {
            s.pixels().fill_rect({90, 90, 370, 140}, 5);
        }
    }

    ui::MarkFields fields_{};
    std::function<ui::Transition()> then_{};
    std::string name_ = "window";
    bool opaque_ = true;
    bool text_ = false;
    bool grows_ = false;

private:
    [[nodiscard]] std::optional<std::size_t> at(render::Point p) const {
        for (std::size_t i = 0; i < fields_.places.size(); ++i) {
            if (fields_.places[i].contains(p)) {
                return i;
            }
        }
        return std::nullopt;
    }
    Seen* seen_;
    Acts acts_;
};

// A stack in the Remake or in Classic with one window.
struct Play {
    Seen seen;
    ui::ScreenStack stack;
    Window* window = nullptr;
    explicit Play(Window::Acts acts = Window::Acts::at_release, bool classic = false) {
        stack.set_original_keys([classic] { return classic; });
        auto made = std::make_unique<Window>(seen, acts);
        window = made.get();
        stack.push(std::move(made));
    }
    void press(Key k, bool shift = false) { stack.handle(key(k, shift)); }
    void wait(int ticks = ui::kMarkRestTicks) {
        for (int i = 0; i < ticks; ++i) {
            stack.tick();
        }
    }
};

}  // namespace

TEST_CASE("mark: the arrows go to the nearest place that way, and round within a row or column", "[ui][mark]") {
    // Two columns of three lines and a wide button below them.
    const std::vector<render::Rect> places{{100, 100, 150, 12}, {100, 115, 150, 12}, {100, 130, 150, 12},
                                           {300, 104, 150, 12}, {300, 119, 150, 12}, {240, 400, 90, 20}};
    const auto from = [&](std::size_t at, MarkStep step) { return ui::next_place(places, at, step); };
    CHECK(from(0, MarkStep::down) == 1);
    CHECK(from(1, MarkStep::down) == 2);
    CHECK(from(2, MarkStep::down) == 5);
    CHECK(from(5, MarkStep::up) == 2);
    CHECK(from(1, MarkStep::up) == 0);
    CHECK(from(0, MarkStep::right) == 3);
    CHECK(from(3, MarkStep::left) == 0);
    CHECK(from(4, MarkStep::left) == 1);
    CHECK(from(0, MarkStep::up) == 5);     // round: the button shares columns with the line
    CHECK(from(0, MarkStep::left) == 3);   // round in its row
    CHECK(from(5, MarkStep::right) == 4);  // nothing in its row: the nearest to the right
    CHECK(from(5, MarkStep::next) == 0);
    CHECK(from(0, MarkStep::previous) == 5);
    // Two columns with a narrow head over wide lines: sideways a head leads to the other head.
    const std::vector<render::Rect> columns{
        {100, 100, 90, 14}, {100, 130, 200, 12}, {330, 100, 90, 14}, {330, 130, 200, 12}};
    CHECK(ui::next_place(columns, 0, MarkStep::right) == 2);
    CHECK(ui::next_place(columns, 2, MarkStep::left) == 0);
    CHECK(ui::next_place(columns, 2, MarkStep::right) == 0);
    CHECK(ui::next_place(columns, 3, MarkStep::right) == 1);
    CHECK(ui::next_place(columns, 0, MarkStep::down) == 1);
    // One place alone, and a mark whose place is gone.
    CHECK(ui::next_place(std::span{places}.first(1), 0, MarkStep::down) == 0);
    CHECK(ui::next_place(std::span{places}.first(1), 0, MarkStep::next) == 0);
    CHECK(ui::next_place(std::span{places}.first(2), 4, MarkStep::up) == 0);
}

TEST_CASE("mark: among scattered stars every star is reached", "[ui][mark]") {
    std::vector<render::Rect> stars;
    for (std::int32_t i = 0; i < 40; ++i) {
        stars.push_back({(i * 137) % 600, (i * 89) % 400, 9, 9});
    }
    std::vector<bool> seen(stars.size());
    std::vector<std::size_t> open{0};
    seen[0] = true;
    while (!open.empty()) {
        const std::size_t at = open.back();
        open.pop_back();
        for (const MarkStep step : {MarkStep::left, MarkStep::right, MarkStep::up, MarkStep::down}) {
            const std::size_t to = ui::next_place(stars, at, step);
            REQUIRE(to < stars.size());
            if (!seen[to]) {
                seen[to] = true;
                open.push_back(to);
            }
        }
    }
    CHECK(std::ranges::count(seen, false) == 0);
}

TEST_CASE("mark: which keys are its own", "[ui][mark]") {
    CHECK(ui::mark_step(key(Key::tab)) == MarkStep::next);
    CHECK(ui::mark_step(key(Key::tab, true)) == MarkStep::previous);
    CHECK(ui::mark_step(key(Key::up)) == MarkStep::up);
    CHECK_FALSE(ui::mark_step(key(Key::enter)));
    CHECK_FALSE(ui::mark_step(key(Key::character)));
    CHECK(ui::mark_presses(key(Key::enter)));
    CHECK(ui::mark_presses(key(Key::space)));
    ui::InputEvent held = key(Key::enter);
    held.alt = true;  // Alt + Enter is the window's size
    CHECK_FALSE(ui::mark_presses(held));
    held = key(Key::tab);
    held.ctrl = true;
    CHECK_FALSE(ui::mark_step(held));
}

TEST_CASE("mark: the first key shows it, the next ones move it, Enter is one whole click", "[ui][mark]") {
    for (const Window::Acts acts : {Window::Acts::at_press, Window::Acts::at_release}) {
        Play play(acts);
        play.wait(50);
        CHECK_FALSE(play.stack.marked_place());
        CHECK(play.seen.events.empty());  // nothing happens for somebody with a mouse
        play.press(Key::down);
        CHECK(play.stack.marked_place() == play.window->fields_.places[0]);
        CHECK(play.seen.events == std::vector<std::string>{"move 0"});
        play.press(Key::down);
        play.press(Key::right);
        CHECK(play.stack.marked_place() == play.window->fields_.places[3]);
        CHECK(play.seen.chosen.empty());
        play.seen.events.clear();
        play.press(Key::enter);
        CHECK(play.seen.chosen == std::vector<std::size_t>{3});
        CHECK(play.seen.events == std::vector<std::string>{"move 3", "down 3", "up 3"});
        play.press(Key::space);
        CHECK(play.seen.chosen == std::vector<std::size_t>{3, 3});
        CHECK(play.seen.keys == 0);
        CHECK(play.stack.marked_place() == play.window->fields_.places[3]);  // it stays after the order
    }
}

TEST_CASE("mark: Enter meant for the window before presses nothing", "[ui][mark]") {
    Play play;
    // Without a mark it only shows it, and hammering on goes on doing nothing.
    for (int i = 0; i < 10; ++i) {
        play.press(Key::enter);
        play.wait(ui::kMarkRestTicks - 1);
    }
    CHECK(play.stack.marked_place());
    CHECK(play.seen.chosen.empty());
    play.wait();
    play.press(Key::enter);
    CHECK(play.seen.chosen == std::vector<std::size_t>{0});
    // The same for a window that comes up while the player goes by keys; an arrow shows that he has seen it.
    Seen second;
    play.window->then_ = [&] { return ui::Transition::push(std::make_unique<Window>(second, Window::Acts::at_press)); };
    play.press(Key::enter);
    REQUIRE(play.stack.size() == 2);
    CHECK(play.stack.marked_place());  // the mark is there at once
    CHECK(second.events == std::vector<std::string>{"move 0"});
    play.press(Key::enter);
    CHECK(second.chosen.empty());
    play.press(Key::down);
    play.press(Key::enter);
    CHECK(second.chosen == std::vector<std::size_t>{2});
}

TEST_CASE("mark: it is where it was when a window over it has closed", "[ui][mark]") {
    Play play;
    play.press(Key::down);
    play.press(Key::down);
    play.press(Key::down);
    Seen second;
    play.window->then_ = [&] {
        auto box = std::make_unique<Window>(second, Window::Acts::at_release, 0);  // a box without places
        box->opaque_ = false;
        return ui::Transition::push(std::move(box));
    };
    play.press(Key::enter);
    REQUIRE(play.stack.size() == 2);
    CHECK_FALSE(play.stack.marked_place());
    play.press(Key::enter);  // a box without places gets every key itself
    CHECK(second.keys == 1);
    play.seen.events.clear();
    play.press(Key::escape);
    REQUIRE(play.stack.size() == 1);
    play.wait(1);
    CHECK(play.stack.marked_place() == play.window->fields_.places[4]);
    CHECK(play.seen.events == std::vector<std::string>{"move 4"});  // its light is back too
}

TEST_CASE("mark: the mouse takes it away, a hand that rests does not", "[ui][mark]") {
    using Type = ui::InputEvent::Type;
    Play play;
    play.stack.handle(mouse(Type::mouse_move, {110, 185}));  // on place 4
    play.press(Key::down);
    CHECK(play.stack.marked_place());
    play.stack.handle(mouse(Type::mouse_move, {110, 185}));  // the system says the same place again
    ui::InputEvent told = mouse(Type::mouse_move, {200, 150});
    told.rests = true;  // only the size of the picture has changed
    play.stack.handle(told);
    CHECK(play.stack.marked_place());
    play.seen.events.clear();
    play.stack.handle(mouse(Type::mouse_move, {310, 145}));
    CHECK_FALSE(play.stack.marked_place());
    CHECK(play.seen.events == std::vector<std::string>{"move 3"});
    // Without a mark in it a window hears of the pointer that rests, and the next one has its mark all the same.
    Play plain;
    plain.window->fields_.places.clear();
    plain.press(Key::down);
    plain.stack.handle(told);
    CHECK(plain.seen.events == std::vector<std::string>{"move -"});
    CHECK(plain.stack.by_keys());
    // A click without a movement before it: the window hears where the pointer is.
    play.press(Key::down);
    play.seen.events.clear();
    play.stack.handle(mouse(Type::mouse_down, {310, 145}));
    play.stack.handle(mouse(Type::mouse_up, {310, 145}));
    CHECK_FALSE(play.stack.marked_place());
    CHECK(play.seen.events == std::vector<std::string>{"move 3", "down 3", "up 3"});
    CHECK(play.seen.chosen == std::vector<std::size_t>{3});
    // The next key begins where the mark was last.
    play.press(Key::down);
    CHECK(play.stack.marked_place() == play.window->fields_.places[0]);
}

TEST_CASE("mark: a text field, a guide and Classic get the keys themselves", "[ui][mark]") {
    Play text;
    text.window->text_ = true;
    Play guided;
    guided.stack.allow_mark(false);
    Play classic(Window::Acts::at_release, true);
    for (Play* play : {&text, &guided, &classic}) {
        for (const Key k : {Key::down, Key::tab, Key::enter, Key::space, Key::right}) {
            play->press(k);
            play->wait();
        }
        CHECK(play->seen.keys == 5);
        CHECK(play->seen.events.empty());
        CHECK_FALSE(play->stack.marked_place());
    }
    // The mark goes as soon as a guide takes the keys, or a Classic game is opened.
    bool original = false;
    Play play;
    play.stack.set_original_keys([&] { return original; });
    play.press(Key::down);
    play.stack.allow_mark(false);
    CHECK_FALSE(play.stack.marked_place());
    play.stack.allow_mark(true);
    CHECK(play.stack.marked_place());
    original = true;
    CHECK_FALSE(play.stack.marked_place());
    play.wait(1);
    original = false;
    CHECK_FALSE(play.stack.marked_place());
}

TEST_CASE("mark: Page Up and Page Down click what the window names, else it gets them", "[ui][mark]") {
    Play play(Window::Acts::at_press);
    play.press(Key::page_down);
    CHECK(play.seen.keys == 1);
    play.window->fields_.page_down = play.window->fields_.places[5];
    play.press(Key::page_down);
    CHECK(play.seen.keys == 1);
    CHECK(play.seen.chosen == std::vector<std::size_t>{5});
    play.press(Key::page_up);
    CHECK(play.seen.keys == 2);
}

TEST_CASE("mark: a window that goes on with a click anywhere does so with Enter, Space and Escape", "[ui][mark]") {
    for (const Key k : {Key::enter, Key::space, Key::escape}) {
        for (const bool classic : {false, true}) {
            Play play(Window::Acts::at_press, classic);
            play.window->fields_.places.clear();
            play.window->fields_.anywhere = true;
            play.press(Key::character);
            play.wait();
            CHECK_FALSE(play.stack.marked_place());
            CHECK(play.seen.keys == 1);
            play.press(k);
            CHECK(play.seen.keys == (classic ? 2 : 1));
            CHECK(play.seen.events.empty() == classic);
        }
    }
    // An Enter that was meant for the window before does not end it at once.
    Play play;
    Seen scene;
    play.window->then_ = [&] {
        auto next = std::make_unique<Window>(scene, Window::Acts::at_press, 0);
        next->fields_.anywhere = true;
        return ui::Transition::push(std::move(next));
    };
    play.press(Key::down);
    play.press(Key::enter);
    REQUIRE(play.stack.size() == 2);
    scene.events.clear();
    play.press(Key::enter);
    CHECK(scene.events.empty());
    play.wait();
    play.press(Key::enter);
    CHECK_FALSE(scene.events.empty());
}

TEST_CASE("mark: a list that gets shorter keeps it on the last place", "[ui][mark]") {
    Play play;
    play.press(Key::tab, true);
    play.press(Key::tab, true);
    CHECK(play.stack.marked_place() == play.window->fields_.places[5]);
    play.window->fields_.places.resize(2);
    play.wait(1);
    CHECK(play.stack.marked_place() == play.window->fields_.places[1]);
    play.window->fields_.places.clear();
    play.wait(1);
    CHECK_FALSE(play.stack.marked_place());
    play.press(Key::enter);
    CHECK(play.seen.keys == 1);
}

TEST_CASE("mark: who goes by keys in a window without places finds it in the next one", "[ui][mark]") {
    Play play;
    play.window->fields_.places.clear();
    play.press(Key::down);
    CHECK(play.seen.keys == 1);
    play.wait(1);
    CHECK(play.seen.events.empty());  // no pointer moves for it
    Seen second;
    play.stack.push(std::make_unique<Window>(second, Window::Acts::at_press));
    play.wait(1);
    CHECK(play.stack.marked_place());
    play.press(Key::enter);
    CHECK(second.chosen.empty());
}

TEST_CASE("mark: a sound for the press, at the place that is clicked", "[ui][mark]") {
    Play play;
    std::vector<render::Point> heard;
    play.stack.on_mark_press([&](render::Point at) { heard.push_back(at); });
    play.press(Key::down);
    CHECK(heard.empty());
    play.press(Key::enter);
    CHECK(heard == std::vector<render::Point>{{175, 110}});
}

TEST_CASE("mark: drawn round the place, only while the player goes by keys", "[ui][mark]") {
    Play play;
    ui::Surface surface;
    formats::Vga6Palette colours{};
    colours[5] = {20, 20, 20};
    colours[6] = {30, 30, 32};  // the same lit
    colours[7] = {5, 5, 5};
    colours[200] = {50, 55, 63};
    colours[201] = {63, 44, 14};
    surface.set_palette(colours);
    const auto drawn = [&](std::int32_t x, std::int32_t y) {
        play.stack.draw(surface);
        return int{surface.pixels().at({x, y})};
    };
    CHECK(drawn(98, 98) == 5);
    play.press(Key::down);
    CHECK(drawn(98, 98) == 200);  // the corners, outside of the place
    CHECK(drawn(251, 121) == 200);
    CHECK(drawn(97, 98) == 7);  // with a shadow
    CHECK(drawn(96, 98) == 5);
    CHECK(drawn(175, 98) == 5);   // open between them
    CHECK(drawn(175, 110) == 6);  // the place itself is lit
    play.window->fields_.light = ui::MarkLight::orange;
    play.window->fields_.own_light = true;
    CHECK(drawn(98, 98) == 201);
    CHECK(drawn(175, 110) == 5);
    play.stack.handle(mouse(ui::InputEvent::Type::mouse_move, {5, 5}));
    CHECK(drawn(98, 98) == 5);
}

TEST_CASE("mark: the click reaches a box with larger dots and an enlarged one", "[ui][mark]") {
    for (const bool enlarged : {false, true}) {
        CAPTURE(enlarged);
        AccessSettings look;
        look.large_boxes = enlarged;
        ui::set_access_look(look);
        Play play;
        play.window->fields_.places.clear();
        play.window->grows_ = true;
        play.stack.set_canvas({1280, 960}, {.now = !enlarged, .box_factor = 2});
        Seen seen;
        auto box = std::make_unique<Window>(seen, Window::Acts::at_release);
        box->opaque_ = false;
        box->name_ = "help-box";  // one of the boxes that are enlarged
        const auto places = box->fields_.places;
        play.stack.push(std::move(box));
        ui::Surface surface;
        for (std::size_t i = 0; i < places.size(); ++i) {
            play.stack.draw(surface);
            play.press(i == 0 ? Key::down : Key::tab);
            play.press(Key::enter);
            REQUIRE(seen.chosen.size() == i + 1);
            CHECK(seen.chosen.back() == i);
        }
        ui::set_access_look({});
    }
}
