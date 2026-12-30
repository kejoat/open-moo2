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

#include "colour_sight.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/native_look.hpp"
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
    [[nodiscard]] std::int64_t shown_page() const override { return page_; }
    [[nodiscard]] bool reads_on() const noexcept override { return reads_on_; }
    std::int64_t page_ = 0;
    bool reads_on_ = false;
    std::string name_ = "window";
    bool opaque_ = true;
    bool text_ = false;
    bool grows_ = false;
    bool ends_turn_ = false;  // each of its places would end the turn
    [[nodiscard]] bool ends_turn_at(render::Point p) const override { return ends_turn_ && at(p).has_value(); }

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
        play.wait();
        play.press(Key::enter);
        CHECK(play.seen.chosen == std::vector<std::size_t>{3});
        CHECK(play.seen.events == std::vector<std::string>{"move 3", "down 3", "up 3"});
        play.press(Key::space);  // too quick: nobody knows what stands there now
        CHECK(play.seen.chosen == std::vector<std::size_t>{3});
        play.wait();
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
    play.wait();
    play.press(Key::enter);
    REQUIRE(play.stack.size() == 2);
    CHECK(play.stack.marked_place());  // the mark is there at once
    CHECK(second.events == std::vector<std::string>{"move 0"});
    play.press(Key::enter);
    CHECK(second.chosen.empty());
    play.press(Key::down);  // no arrow makes a window old enough that has just come up
    play.press(Key::enter);
    CHECK(second.chosen.empty());
    play.press(Key::down);
    play.wait();
    play.press(Key::enter);
    CHECK(second.chosen == std::vector<std::size_t>{4});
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
    play.wait();
    play.press(Key::enter);
    REQUIRE(play.stack.size() == 2);
    CHECK_FALSE(play.stack.marked_place());
    play.press(Key::enter);  // meant for the window before
    CHECK(second.keys == 0);
    play.wait();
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
    play.wait();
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
    play.press(Key::enter);  // the places went this moment
    CHECK(play.seen.keys == 0);
    play.wait();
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
    play.wait();
    play.press(Key::enter);
    CHECK(heard == std::vector<render::Point>{{175, 110}});
}

TEST_CASE("mark: a key that presses TURN right after a window was closed is heard as well (#1917)", "[ui][mark]") {
    Play play;
    play.window->ends_turn_ = true;
    std::vector<ui::ClickSound> heard;
    play.stack.on_mark_press([&](render::Point at) { heard.push_back(play.stack.click_sound(at)); });
    play.press(Key::down);
    Seen other;
    auto over = std::make_unique<Window>(other, Window::Acts::at_press);
    over->then_ = [] { return ui::Transition::pop(); };
    const render::Rect place = over->fields_.places.at(0);
    play.stack.push(std::move(over));
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {place.x + 2, place.y + 2};
    play.stack.handle(click);
    REQUIRE(play.stack.size() == 1);
    CHECK(play.stack.click_sound(click.pos) == ui::ClickSound::none);  // the mouse: ignored and silent
    play.press(Key::down);
    play.wait();
    play.press(Key::enter);
    REQUIRE(play.seen.chosen.size() == 1);  // it counts
    CHECK(heard == std::vector{ui::ClickSound::field});
}

namespace {

// How bright an eye sees a colour of the palette, 0 to 63.
double brightness(const formats::Vga6& c) {
    return 0.30 * c.r + 0.59 * c.g + 0.11 * c.b;
}

// Greys, and the colours of the game's letterings from dark to bright.
formats::Vga6Palette lettering_colours() {
    formats::Vga6Palette out{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        out[i] = {v, v, v};
        out[64 + i] = {v, static_cast<std::uint8_t>(i * 34 / 63), 0};
        out[128 + i] = {static_cast<std::uint8_t>(i / 3), v, static_cast<std::uint8_t>(i / 4)};
    }
    return out;
}

// What changed between two pictures: the smallest rectangle round it, and how many pixels.
struct Changed {
    render::Rect area{};
    std::int32_t count = 0;
};
Changed changed(const render::Framebuffer8& before, const render::Framebuffer8& after) {
    std::int32_t x0 = before.width(), y0 = before.height(), x1 = -1, y1 = -1;
    Changed out;
    for (std::int32_t y = 0; y < before.height(); ++y) {
        for (std::int32_t x = 0; x < before.width(); ++x) {
            if (before.at({x, y}) != after.at({x, y})) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x);
                y1 = std::max(y1, y);
                ++out.count;
            }
        }
    }
    out.area = out.count > 0 ? render::Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1} : render::Rect{};
    return out;
}

}  // namespace

TEST_CASE("mark: the place alone lights up, only while the player goes by keys", "[ui][mark]") {
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        Play play(Window::Acts::at_release, classic);
        ui::Surface surface;
        surface.set_palette(lettering_colours());
        play.stack.draw(surface);
        const render::Framebuffer8 plain = surface.pixels();
        const auto now = [&] {
            play.stack.draw(surface);
            return changed(plain, surface.pixels());
        };
        play.press(Key::down);
        if (classic) {  // Classic has no mark, whatever is pressed
            CHECK(now().count == 0);
            continue;
        }
        const render::Rect place = play.window->fields_.places[0];
        CHECK(now().area == place);  // no corner, no frame, no shine outside of it
        CHECK(now().count == place.w * place.h);
        play.press(Key::down);
        CHECK(now().area == play.window->fields_.places[2]);
        play.window->fields_.own_light = true;  // the window does it itself
        CHECK(now().count == 0);
        play.window->fields_.own_light = false;
        play.stack.allow_mark(false);  // a guide holds the keys
        CHECK(now().count == 0);
        play.stack.allow_mark(true);
        play.stack.handle(mouse(ui::InputEvent::Type::mouse_move, {5, 5}));
        CHECK(now().count == 0);
    }
}

TEST_CASE("mark: the light is seen on every ground and by every eye", "[ui][mark][access]") {
    formats::Vga6Palette few{};  // a picture with hardly a colour near the wanted one
    few[1] = {2, 3, 2};
    few[2] = {40, 8, 8};
    few[3] = {63, 63, 63};
    for (const auto& palette : {lettering_colours(), few}) {
        for (const auto light : {ui::MarkLight::metal, ui::MarkLight::green, ui::MarkLight::orange}) {
            for (std::size_t ground = 0; ground < 192; ++ground) {
                const formats::Vga6 old = palette[ground];
                ui::Surface surface;
                surface.set_palette(palette);
                surface.fill(static_cast<std::uint8_t>(ground));
                ui::draw_field_mark(surface, {100, 100, 40, 20}, light);
                const formats::Vga6 lit = palette[surface.pixels().at({120, 110})];
                CAPTURE(static_cast<int>(light), ground, int{old.r}, int{old.g}, int{old.b}, int{lit.r}, int{lit.g},
                        int{lit.b});
                CHECK(brightness(lit) >= brightness(old));
                if (brightness(old) > 15) {
                    continue;  // letters and pictures: the ground round them changes
                }
                CHECK(brightness(lit) >= brightness(old) + 8);
                for (const auto eye :
                     {test::Eye::normal, test::Eye::protan, test::Eye::deutan, test::Eye::tritan, test::Eye::mono}) {
                    CHECK(test::distance(old, lit, eye) > 10);
                }
            }
        }
    }
}

TEST_CASE("mark: in a list the whole line lights up to both edges, a part of it once more", "[ui][mark]") {
    Play play;
    auto& fields = play.window->fields_;
    fields.places = {{100, 100, 150, 12}, {300, 100, 20, 12}, {100, 120, 300, 12}};
    fields.lit_rows = {{80, 98, 400, 16}, {80, 118, 400, 16}};
    ui::Surface surface;
    surface.set_palette(lettering_colours());
    play.stack.draw(surface);
    const render::Framebuffer8 plain = surface.pixels();
    const auto pixel = [&](std::int32_t x, std::int32_t y) { return int{surface.pixels().at({x, y})}; };
    play.press(Key::tab);
    play.stack.draw(surface);
    CHECK(changed(plain, surface.pixels()).area == fields.lit_rows[0]);
    CHECK(changed(plain, surface.pixels()).count == 400 * 16);
    CHECK(pixel(80, 98) == pixel(479, 113));   // alike up to its corners
    CHECK(pixel(150, 105) > pixel(270, 105));  // brighter where Enter presses
    play.press(Key::tab);
    play.stack.draw(surface);
    CHECK(changed(plain, surface.pixels()).area == fields.lit_rows[0]);
    CHECK(pixel(310, 105) > pixel(150, 105));
    play.press(Key::tab);  // a place that is nearly the line: one even light
    play.stack.draw(surface);
    CHECK(changed(plain, surface.pixels()).area == fields.lit_rows[1]);
    CHECK(pixel(150, 125) == pixel(470, 125));
}

TEST_CASE("mark: a window that takes the arrows itself has its line lit in the same way", "[ui][mark]") {
    for (const bool text : {false, true}) {  // also under a text field, as in the search
        for (const bool classic : {false, true}) {
            CAPTURE(text, classic);
            Play play(Window::Acts::at_release, classic);
            play.window->text_ = text;
            play.window->fields_.places.clear();
            play.window->fields_.chosen = render::Rect{100, 100, 300, 17};
            ui::Surface surface;
            surface.set_palette(lettering_colours());
            play.stack.draw(surface);
            const render::Framebuffer8 plain = surface.pixels();
            const auto now = [&] {
                play.stack.draw(surface);
                return changed(plain, surface.pixels()).area;
            };
            CHECK(now().empty());  // as long as the mouse is used
            const std::size_t keys = play.seen.keys;
            play.press(Key::down);
            CHECK(play.seen.keys == keys + 1);  // the key is still the window's
            CHECK(now() == (classic ? render::Rect{} : *play.window->fields_.chosen));
            if (!classic) {  // even up to its corners
                const auto& lit = surface.pixels();
                CHECK(lit.at({100, 100}) == lit.at({250, 108}));
                CHECK(lit.at({399, 116}) == lit.at({250, 108}));
            }
            play.stack.handle(mouse(ui::InputEvent::Type::mouse_move, {5, 5}));
            CHECK(now().empty());
            play.press(Key::page_down);
            CHECK(play.seen.keys == keys + 2);
            CHECK(now().empty() == classic);
        }
    }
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
            play.wait();
            play.press(Key::enter);
            REQUIRE(seen.chosen.size() == i + 1);
            CHECK(seen.chosen.back() == i);
        }
        ui::set_access_look({});
    }
}

namespace {

// A list of `count` lines of which five are in sight, each a name and a button, with one button below.
class LongList final : public ui::Screen {
public:
    explicit LongList(std::int64_t count) {
        for (std::int64_t i = 0; i < count; ++i) {
            order.push_back(i);
        }
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "long-list"; }
    [[nodiscard]] ui::MarkFields mark_fields() const override {
        ui::MarkFields out;
        for (std::size_t r = 0; r < kRows && first + r < order.size(); ++r) {
            const auto y = static_cast<std::int32_t>(100 + 20 * r);
            out.add({100, y, 200, 20}, 2 * order[first + r]);
            out.add({310, y + 2, 60, 15}, 2 * order[first + r] + 1);
        }
        out.lines = kRows;
        out.list = render::Rect{100, 100, 300, 100};
        out.add_button({100, 300, 80, 20});
        return out;
    }
    std::int32_t scroll_list(std::int32_t lines) override {
        const auto before = static_cast<std::int32_t>(first);
        const auto most = static_cast<std::int32_t>(order.size() - std::min(order.size(), kRows));
        first = static_cast<std::size_t>(std::clamp(before + lines, 0, most));
        return static_cast<std::int32_t>(first) - before;
    }
    bool show_entry(std::int64_t wanted) override {
        const auto it = std::ranges::find(order, wanted / 2);
        if (wanted < 0 || it == order.end()) {
            return false;
        }
        const auto at = static_cast<std::size_t>(it - order.begin());
        first = std::min(at, order.size() - std::min(order.size(), kRows));
        return true;
    }
    ui::Transition handle(const ui::InputEvent& e) override {
        const auto fields = mark_fields();
        for (std::size_t i = 0; i < fields.places.size() && e.type != ui::InputEvent::Type::key_down; ++i) {
            if (!fields.places[i].contains(e.pos)) {
                continue;
            }
            pointed = fields.names[i];
            if (e.type == ui::InputEvent::Type::mouse_down) {
                (e.button == ui::MouseButton::left ? pressed : explained).push_back(pointed);
            }
        }
        if (e.type == ui::InputEvent::Type::key_down && e.key == Key::character) {  // the other way round
            std::ranges::reverse(order);
            first = 0;
            list_sorted();
        }
        return ui::Transition::stay();
    }
    [[nodiscard]] bool left_by_right_click(render::Point /*at*/) const override { return leaves; }
    void draw(ui::Surface& /*surface*/) override {}

    static constexpr std::size_t kRows = 5;
    std::vector<std::int64_t> order;
    std::size_t first = 0;
    std::int64_t pointed = -1;
    std::vector<std::int64_t> pressed;
    std::vector<std::int64_t> explained;
    bool leaves = false;
};

struct ListPlay {
    ui::ScreenStack stack;
    LongList* list = nullptr;
    explicit ListPlay(std::int64_t count = 12) {
        auto made = std::make_unique<LongList>(count);
        list = made.get();
        stack.push(std::move(made));
        press(Key::tab);
    }
    void press(Key k, int times = 1, bool shift = false) {
        for (int i = 0; i < times; ++i) {
            stack.handle(key(k, shift));
        }
    }
};

}  // namespace

TEST_CASE("mark: at the last line in sight a list scrolls by one line, and only its true end goes round (#1441)",
          "[ui][mark]") {
    ListPlay play;
    CHECK(play.list->pointed == 0);
    play.press(Key::down, 4);
    CHECK(play.list->pointed == 8);
    CHECK(play.list->first == 0);
    play.press(Key::down);  // the sixth entry, at the same height
    CHECK(play.list->pointed == 10);
    CHECK(play.list->first == 1);
    play.press(Key::down, 6);
    CHECK(play.list->pointed == 22);
    CHECK(play.list->first == 7);
    play.press(Key::down);  // the button below the list
    CHECK(play.list->pointed < 0);
    play.press(Key::down);  // round: the very first line, not the first one in sight
    CHECK(play.list->pointed == 0);
    CHECK(play.list->first == 0);
    // The column stays.
    play.press(Key::right);
    play.press(Key::down, 7);
    CHECK(play.list->pointed == 15);
    play.press(Key::up, 7);
    CHECK(play.list->pointed == 1);
    CHECK(play.list->first == 0);
    play.press(Key::up);  // nothing above: the other end of the column
    CHECK(play.list->pointed == 23);
    CHECK(play.list->first == 7);
}

TEST_CASE("mark: Tab goes through every line of a long list, there and back (#1441)", "[ui][mark]") {
    ListPlay play;
    std::vector<std::int64_t> met;
    for (int i = 0; i < 24; ++i) {
        met.push_back(play.list->pointed);
        play.press(Key::tab);
    }
    CHECK(play.list->pointed < 0);
    for (std::int64_t i = 0; i < 24; ++i) {
        CHECK(met[static_cast<std::size_t>(i)] == i);
    }
    play.press(Key::tab, 24, true);
    CHECK(play.list->pointed == 0);
}

TEST_CASE("mark: Page Down, End and back take the mark along (#1441)", "[ui][mark]") {
    ListPlay play;
    play.press(Key::down, 2);
    play.press(Key::page_down);
    CHECK(play.list->first == 5);
    CHECK(play.list->pointed == 14);
    play.press(Key::page_down);  // only two lines were left
    CHECK(play.list->first == 7);
    CHECK(play.list->pointed == 18);
    play.press(Key::page_down);
    CHECK(play.list->pointed == 22);
    play.press(Key::home);
    CHECK(play.list->first == 0);
    CHECK(play.list->pointed == 0);
    play.press(Key::end);
    CHECK(play.list->first == 7);
    CHECK(play.list->pointed == 22);
    // From a button the list moves and the mark stays.
    play.press(Key::down);
    REQUIRE(play.list->pointed < 0);
    play.press(Key::page_up);
    CHECK(play.list->first == 2);
    CHECK(play.stack.marked_place()->y == 300);
}

TEST_CASE("mark: it stays with its entry when the list gets another order (#1441)", "[ui][mark]") {
    ListPlay play;
    play.press(Key::down);
    REQUIRE(play.list->pointed == 2);
    ui::InputEvent sort = key(Key::character);
    sort.character = 'n';
    play.stack.handle(sort);
    play.stack.tick();
    CHECK(play.list->order.front() == 11);
    CHECK(play.list->pointed == 2);  // the second one of before, last but one now
    CHECK(play.list->first == 7);
    // Gone from the list: the mark stays at its line.
    std::erase(play.list->order, 1);
    play.list->first = 6;
    play.stack.tick();
    CHECK(play.stack.marked_place());
    CHECK(play.list->pointed != 2);
}

TEST_CASE("mark: Shift and Enter explain the marked place, unless that would leave the window (#1441)", "[ui][mark]") {
    ListPlay play;
    play.press(Key::down);
    play.press(Key::enter, 1, true);
    CHECK(play.list->explained == std::vector<std::int64_t>{2});
    CHECK(play.list->pressed.empty());
    CHECK(play.stack.marked_place());
    play.list->leaves = true;
    play.press(Key::enter, 1, true);
    CHECK(play.list->explained.size() == 1);
    CHECK(play.list->pressed.empty());
}

// What may follow a press, and for every one of them: a second Enter or Space, whatever the pause up to a third of a
// second, does nothing; after that it is a press of its own (docs/design/play-without-mouse.md).
TEST_CASE("mark: no quick second press does anything the first one has not announced", "[ui][mark]") {
    enum class Next : std::uint8_t { same, window, box, inner_box, place_gone, list_changed, typing, page, closes };
    for (const Next next : {Next::same, Next::window, Next::box, Next::inner_box, Next::place_gone, Next::list_changed,
                            Next::typing, Next::page, Next::closes}) {
        for (const Key first : {Key::enter, Key::space}) {
            for (const Key again : {Key::enter, Key::space}) {
                for (int milliseconds = 0; milliseconds <= 500; milliseconds += 50) {
                    CAPTURE(static_cast<int>(next), first == Key::enter, again == Key::enter, milliseconds);
                    if (next == Next::typing && again == Key::space) {
                        continue;  // a blank in the name
                    }
                    Play play;
                    Seen other;
                    Window& w = *play.window;
                    if (next == Next::closes) {
                        play.stack.push(std::make_unique<Window>(other, Window::Acts::at_release));
                    }
                    auto* top = dynamic_cast<Window*>(play.stack.top());
                    REQUIRE(top != nullptr);
                    top->then_ = [&]() -> ui::Transition {
                        switch (next) {
                            case Next::same:
                                break;
                            case Next::window:
                            case Next::box: {
                                auto made = std::make_unique<Window>(other, Window::Acts::at_press,
                                                                     next == Next::window ? 6 : 0);
                                made->opaque_ = next == Next::window;
                                return ui::Transition::push(std::move(made));
                            }
                            case Next::inner_box:
                                w.fields_.places.clear();
                                break;
                            case Next::place_gone:
                                w.fields_.places.pop_back();
                                break;
                            case Next::list_changed:
                                w.fields_.places.front().y += 1;
                                break;
                            case Next::typing:
                                w.text_ = true;
                                break;
                            case Next::page:
                                w.page_ = 1;
                                break;
                            case Next::closes:
                                return ui::Transition::pop();
                        }
                        return ui::Transition::stay();
                    };
                    play.press(Key::tab, true);
                    play.press(Key::tab, true);  // the last place
                    play.wait();
                    play.press(first);
                    const std::size_t done =
                        play.seen.chosen.size() + play.seen.keys + other.chosen.size() + other.keys;
                    REQUIRE(done == 1);
                    const int ticks = milliseconds * ui::ScreenStack::kTicksPerSecond / 1000;
                    play.wait(ticks);
                    play.press(again);
                    const std::size_t now = play.seen.chosen.size() + play.seen.keys + other.chosen.size() + other.keys;
                    CHECK(now == (ticks < ui::kMarkRestTicks ? 1U : 2U));
                }
            }
        }
    }
}

TEST_CASE("mark: whoever goes on pressing presses once per rest time, and as fast as he likes where a place steps",
          "[ui][mark]") {
    for (const bool steps : {false, true}) {
        CAPTURE(steps);
        Play play;
        if (steps) {
            play.window->fields_.steps = {play.window->fields_.places[0]};
        }
        play.press(Key::down);
        play.wait();
        for (int n = 0; n < 60; n += 6) {  // ten times a second
            play.press(Key::enter);
            play.wait(6);
        }
        CHECK(play.seen.chosen.size() == (steps ? 10U : 3U));
    }
    // Slowly every press counts.
    Play slow;
    slow.press(Key::down);
    for (int n = 0; n < 5; ++n) {
        slow.wait();
        slow.press(Key::enter);
    }
    CHECK(slow.seen.chosen.size() == 5);
}

TEST_CASE("mark: a window that comes up by itself under the hand of somebody with a mouse rests as well",
          "[ui][mark]") {
    Play play;
    play.wait(100);
    Seen box;
    play.stack.push(std::make_unique<Window>(box, Window::Acts::at_press, 0));
    play.press(Key::enter);
    CHECK(box.keys == 0);
    play.wait();
    play.press(Key::enter);
    CHECK(box.keys == 1);
    play.press(Key::escape);  // no other key rests
    CHECK(play.stack.size() == 1);
}

TEST_CASE("mark: Enter with Shift, Ctrl or Alt is no way round the rest", "[ui][mark]") {
    for (int which = 0; which < 3; ++which) {
        CAPTURE(which);
        Play play;
        play.window->fields_.places.clear();
        ui::InputEvent e = key(Key::enter, which == 0);
        e.ctrl = which == 1;
        e.alt = which == 2;
        play.stack.handle(e);
        CHECK(play.seen.keys == 0);
        play.wait();
        play.stack.handle(e);
        CHECK(play.seen.keys == (which == 0 ? 0U : 1U));  // Shift + Enter explains or does nothing (#2557)
    }
}

TEST_CASE("mark: Shift and Enter press nothing in a window that names nothing, but reach a text field (#2557)",
          "[ui][mark]") {
    Play play;
    play.window->fields_.places.clear();
    play.wait(2 * ui::kMarkRestTicks);
    play.press(Key::enter, true);
    CHECK(play.seen.keys == 0);
    play.window->text_ = true;          // the name of a design, of a ruler: Enter keeps it, with Shift, too
    play.wait(ui::kMarkRestTicks + 1);  // the rest begins with the first tick
    play.press(Key::enter, true);
    CHECK(play.seen.keys == 1);
    // In Classic it is Enter as ever.
    Play plain(Window::Acts::at_release, true);
    Play shifted(Window::Acts::at_release, true);
    plain.press(Key::enter);
    shifted.press(Key::enter, true);
    CHECK(plain.seen.keys + plain.seen.events.size() > 0);
    CHECK(plain.seen.keys == shifted.seen.keys);
    CHECK(plain.seen.events == shifted.seen.events);
}

TEST_CASE("mark: Shift and Enter save no name that is being typed over places before the rest is over (#1420)",
          "[ui][mark]") {
    Play play;
    play.window->then_ = [&] {
        play.window->text_ = true;  // SAVE: its lines stay places while a name is typed
        return ui::Transition::stay();
    };
    play.press(Key::down);
    play.wait();
    play.press(Key::enter);
    REQUIRE(play.seen.chosen.size() == 1);
    play.press(Key::enter, true);
    CHECK(play.seen.keys == 0);
    play.wait();
    play.press(Key::enter, true);
    CHECK(play.seen.keys == 1);
}

TEST_CASE("mark: steady tapping reads news page after page, but answers no question", "[ui][mark]") {
    for (const bool reads : {true, false}) {
        CAPTURE(reads);
        Play play;
        play.window->fields_.places.clear();
        play.window->reads_on_ = reads;
        play.wait(2 * ui::kMarkRestTicks);  // its places have just gone
        for (int n = 0; n < 8; ++n) {       // four times a second
            play.press(Key::enter);
            play.wait(15);
        }
        CHECK(play.seen.keys == (reads ? 4U : 1U));
        // The same tapping goes on into a question: it waits until the tapping has stopped.
        Seen question;
        play.stack.push(std::make_unique<Window>(question, Window::Acts::at_press, 0));
        for (int n = 0; n < 8; ++n) {
            play.press(Key::enter);
            play.wait(15);
        }
        CHECK(question.keys == 0);
        play.wait();
        play.press(Key::enter);
        CHECK(question.keys == 1);
    }
}

TEST_CASE("mark: after a page or the end of a long list Enter counts at once, as after an arrow (#1441)",
          "[ui][mark]") {
    for (const Key way : {Key::down, Key::page_down, Key::end, Key::home}) {
        ListPlay play;
        for (int n = 0; n < ui::kMarkRestTicks; ++n) {
            play.stack.tick();
        }
        play.press(way);
        play.press(Key::enter);
        CHECK(play.list->pressed.size() == 1);
    }
}

TEST_CASE("mark: a press during a fade and right after it does nothing in the new window", "[ui][mark]") {
    Play play;
    Seen second;
    play.window->then_ = [&] {
        return ui::Transition::push(std::make_unique<Window>(second, Window::Acts::at_press, 0)).fading(true, true);
    };
    play.press(Key::down);
    play.wait();
    play.press(Key::enter);
    int ticks = 0;
    for (; play.stack.fading() && ticks < 200; ++ticks) {
        play.press(Key::enter);
        play.wait(1);
    }
    REQUIRE(play.stack.size() == 2);
    play.press(Key::enter);
    CHECK(second.keys == 0);
    play.wait();
    play.press(Key::enter);
    CHECK(second.keys == 1);
}

TEST_CASE("mark: a line of a list in the metal look is lit from edge to edge of its field", "[ui][mark]") {
    const ui::MetalPanel panel{{62, 22}, {236, 58}};
    const render::Rect field = panel.list();
    const render::Rect line{field.x + 6, 100, 200, ui::kMetalRowPitch};
    CHECK(ui::metal_line(panel, line) == render::Rect{field.x, 100, field.w, ui::kMetalRowPitch});
    ui::ListScroller scroller({500, 60, 14, 300}, 10);
    scroller.set_total(10);  // no bar is drawn
    CHECK(ui::metal_line(panel, line, &scroller).w == field.w);
    scroller.set_total(11);
    CHECK(ui::metal_line(panel, line, &scroller) == render::Rect{field.x, 100, 500 - field.x, ui::kMetalRowPitch});
    const render::Rect upper{line.x, scroller.arrow(0).y, line.w, ui::kMetalRowPitch};  // the arrows are narrower
    CHECK(ui::metal_line(panel, upper, &scroller).w == 501 - field.x);
    // Beside the column of the switches.
    CHECK(ui::metal_line(panel, line, &scroller, 24).x == field.x + 24);
    CHECK(ui::metal_line(panel, line, &scroller, 24).w == 500 - field.x - 24);
}

TEST_CASE("mark: a strong colour of a single place gets paler where it cannot get brighter", "[ui][mark][access]") {
    formats::Vga6Palette colours = lettering_colours();
    for (std::size_t i = 0; i < 16; ++i) {  // from full red, yellow and blue towards white
        const auto v = static_cast<std::uint8_t>(i * 4);
        colours[192 + i] = {63, v, v};
        colours[208 + i] = {63, 60, v};
        colours[224 + i] = {v, v, 63};
    }
    for (const std::uint8_t ground : {std::uint8_t{192}, std::uint8_t{208}, std::uint8_t{224}}) {
        ui::Surface surface;
        surface.set_palette(colours);
        surface.fill(ground);
        ui::draw_field_mark(surface, {100, 100, 60, 60}, ui::MarkLight::metal);
        const formats::Vga6 lit = colours[surface.pixels().at({130, 130})];
        CAPTURE(int{ground}, int{lit.r}, int{lit.g}, int{lit.b});
        CHECK(test::distance(colours[ground], lit, test::Eye::normal) > 15);
    }
}

TEST_CASE("mark: of a place with parts only these light up, and a picture in them keeps its colours", "[ui][mark]") {
    Play play;
    auto& fields = play.window->fields_;
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {10, 10};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(100, 7);
    picture->bytes[0] = 0;  // a hole: the ground shows
    fields.places = {{100, 100, 60, 60}, {300, 100, 60, 60}};
    fields.parts = {{.place = 0, .area = {100, 100, 60, 20}, .keeps = nullptr},
                    {.place = 0, .area = {100, 140, 60, 20}, .keeps = nullptr},
                    {.place = 1, .area = {290, 90, 80, 80}, .keeps = picture, .keeps_at = {320, 120}}};
    ui::Surface surface;
    surface.set_palette(lettering_colours());
    play.stack.draw(surface);
    const render::Framebuffer8 plain = surface.pixels();
    play.press(Key::tab);
    play.stack.draw(surface);
    CHECK(changed(plain, surface.pixels()).area == fields.places[0]);
    CHECK(changed(plain, surface.pixels()).count == 2 * 60 * 20);
    play.press(Key::tab);
    play.stack.draw(surface);
    CHECK(changed(plain, surface.pixels()).area == fields.parts[2].area);
    CHECK(changed(plain, surface.pixels()).count == 80 * 80 - 99);
    CHECK(plain.at({325, 125}) == surface.pixels().at({325, 125}));
}

TEST_CASE("mark: Tab that leads out of a text field into a list lights its line at once", "[ui][mark]") {
    Play play;
    play.window->text_ = true;
    play.window->fields_.places.clear();
    ui::Surface surface;
    surface.set_palette(lettering_colours());
    play.stack.draw(surface);
    const render::Framebuffer8 plain = surface.pixels();
    play.press(Key::tab);
    play.window->fields_.chosen = render::Rect{100, 100, 300, 17};  // the window has taken the key
    play.stack.draw(surface);
    CHECK(changed(plain, surface.pixels()).area == *play.window->fields_.chosen);
}

namespace {

// Two columns of a list with a button below each; the test takes away what it likes.
class Changing final : public ui::Screen {
public:
    explicit Changing(std::vector<std::int64_t>& pressed) : pressed_(&pressed) {
        for (std::int32_t row = 0; row < 3; ++row) {
            fields.add({100, 100 + 40 * row, 80, 20}, 10 * row);
            fields.add({200, 100 + 40 * row, 80, 20}, 10 * row + 1);
        }
        fields.list = render::Rect{100, 100, 200, 100};
        fields.lines = 3;
        fields.add_button({100, 300, 80, 20});
        fields.add_button({200, 300, 80, 20});
        fields.add_button({300, 300, 80, 20});
        fields.first = 6;
    }
    [[nodiscard]] std::string_view name() const noexcept override { return "changing"; }
    [[nodiscard]] ui::MarkFields mark_fields() const override { return fields; }
    ui::Transition handle(const ui::InputEvent& e) override {
        for (std::size_t i = 0; e.type == ui::InputEvent::Type::mouse_down && i < fields.places.size(); ++i) {
            if (fields.places[i].contains(e.pos)) {
                pressed_->push_back(fields.names[i]);
            }
        }
        return ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}
    void take_away(std::size_t place) {
        fields.places.erase(fields.places.begin() + static_cast<std::ptrdiff_t>(place));
        fields.names.erase(fields.names.begin() + static_cast<std::ptrdiff_t>(place));
    }
    ui::MarkFields fields{};

private:
    std::vector<std::int64_t>* pressed_;
};

}  // namespace

TEST_CASE("field mark: what is marked goes away: never on another button by itself, in a list the same column (#1788)",
          "[ui][mark]") {
    std::vector<std::int64_t> pressed;
    auto made = std::make_unique<Changing>(pressed);
    Changing& window = *made;
    ui::ScreenStack stack;
    stack.push(std::move(made));
    const auto wait = [&stack](int ticks) {
        for (int n = 0; n < ticks; ++n) {
            stack.tick();
        }
    };
    wait(1);
    stack.handle(key(Key::tab));
    REQUIRE(window.marked() == std::size_t{6});
    SECTION("a button") {
        const std::int64_t first = window.fields.names[6];
        stack.handle(key(Key::tab));
        window.take_away(7);  // the third button has its number now
        wait(1);
        CHECK(window.marked_name() == first);
        stack.handle(key(Key::enter));
        CHECK(pressed.empty());  // it stands there for a moment only
        wait(ui::kMarkRestTicks);
        stack.handle(key(Key::enter));
        CHECK(pressed == std::vector<std::int64_t>{first});
    }
    SECTION("a button, and Enter before the next step of the clock") {
        stack.handle(key(Key::tab));
        wait(2 * ui::kMarkRestTicks);
        window.take_away(7);
        stack.handle(key(Key::enter));
        CHECK(pressed.empty());
    }
    SECTION("an entry of a list") {
        for (int n = 0; n < 6; ++n) {
            stack.handle(key(Key::tab));  // over the two other buttons to the second line, its second column
        }
        REQUIRE(window.marked_name() == std::int64_t{11});
        window.take_away(2);  // the whole line
        window.take_away(2);
        wait(1);
        const auto name = window.marked_name();
        CHECK((name == std::int64_t{1} || name == std::int64_t{21}));
    }
}
