// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The window loses the focus while a mouse button is held (#1507): the screen must order nothing, close nothing, store
// nothing and let nothing follow the pointer. Called for every screen that remembers a press; lost_press_test.cpp looks
// that none is left out.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::lost_press {

// What a check may need beside the screen.
struct More {
    std::vector<render::Point> points{};  // pressed too: places a grid may miss
    std::function<int()> acts{};          // how much was ordered, stored or told so far
    // What the player sees of it, for a screen whose made-up pictures cannot be drawn; unset = the picture.
    std::function<std::string(const ui::Screen&)> shows{};
    render::Size canvas{640, 480};
    bool grid = true;  // off: only `points`, for a screen that is dear to make
};

inline ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at, ui::MouseButton button) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    return e;
}

// For `More::shows`: a screen that keeps nothing but the press itself.
inline std::string nothing(const ui::Screen& /*screen*/) {
    return {};
}

inline std::vector<std::uint8_t> picture(ui::Screen& screen) {
    ui::Surface surface;
    surface.set_size(screen.frame_size());
    screen.draw(surface);
    const auto px = surface.pixels().pixels();
    return {px.begin(), px.end()};
}

// Another window opens while the button is held and takes its release: a screen under it must be as one that has
// forgotten the press, however the pointer moves once that window is closed again.
template <class Checked, class Make>
void covered(const Make& fresh, const More& more, render::Point at, ui::MouseButton button) {
    using Type = ui::InputEvent::Type;
    struct Below final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
        ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
        void draw(ui::Surface& s) override { s.fill(0); }
    };
    struct Other final : ui::Screen {
        [[nodiscard]] std::string_view name() const noexcept override { return "another-window"; }
        [[nodiscard]] bool opaque() const noexcept override { return false; }
        ui::Transition handle(const ui::InputEvent& event) override {
            return event.type == Type::key_down ? ui::Transition::pop() : ui::Transition::stay();
        }
        void draw(ui::Surface& /*s*/) override {}
    };
    const auto acts = [&more] { return more.acts ? more.acts() : 0; };
    // `forgets`: the screen is told in so many words, the one to compare with.
    const auto run = [&](bool forgets) -> std::optional<std::pair<int, std::string>> {
        ui::ScreenStack stack;
        stack.push(std::make_unique<Below>());
        std::unique_ptr<ui::Screen> made = fresh();
        ui::Screen* const screen = made.get();
        stack.push(std::move(made));
        const render::Point shown = screen->in_picture(at);
        stack.handle(mouse(Type::mouse_down, shown, button));
        if (stack.top() != screen || stack.fading()) {
            return std::nullopt;
        }
        stack.push(std::make_unique<Other>());
        if (forgets) {
            screen->press_lost();
        }
        stack.handle(mouse(Type::mouse_up, shown, button));
        ui::InputEvent escape;
        escape.type = Type::key_down;
        escape.key = ui::Key::escape;
        stack.handle(escape);
        REQUIRE(stack.top() == screen);
        const int before = acts();
        for (const render::Point to : {render::Point{at.x + 37, at.y + 61}, render::Point{320, 8}}) {
            stack.handle(mouse(Type::mouse_move, screen->in_picture(to), button));
        }
        std::string seen;
        if (more.shows) {
            seen = more.shows(*screen);
        } else {
            const std::vector<std::uint8_t> px = picture(*screen);
            seen.assign(px.begin(), px.end());
        }
        return std::pair{acts() - before, std::move(seen)};
    };
    INFO("another window opens while the button is held");
    const auto forgotten = run(true);
    const auto left_alone = run(false);
    REQUIRE(forgotten.has_value() == left_alone.has_value());
    if (forgotten) {
        CHECK(left_alone->first == forgotten->first);
        CHECK((left_alone->second == forgotten->second));
    }
}

// `make` gives the same screen every time.
template <class Checked, class Make>
void check(const Make& make, const More& more = {}) {
    using Type = ui::InputEvent::Type;
    using Kind = ui::Transition::Kind;
    const auto acts = [&more] { return more.acts ? more.acts() : 0; };
    const auto fresh = [&make]() -> std::unique_ptr<ui::Screen> {
        std::unique_ptr<ui::Screen> out = make();
        REQUIRE(dynamic_cast<Checked*>(out.get()) != nullptr);
        return out;
    };
    std::vector<render::Point> points = more.points;
    {
        const auto screen = fresh();
        for (const ui::HeldButton& b : screen->held_buttons()) {
            points.push_back({b.field.x + b.field.w / 2, b.field.y + b.field.h / 2});
        }
        for (const render::Rect& place : screen->mark_fields().places) {
            points.push_back({place.x + place.w / 2, place.y + place.h / 2});
        }
    }
    for (std::int32_t y = 12; more.grid && y < more.canvas.h; y += 41) {
        for (std::int32_t x = 9; x < more.canvas.w; x += 53) {
            points.push_back({x, y});
        }
    }
    int remembered = 0;  // presses that did not act at once: only they can be lost
    for (const ui::MouseButton button : {ui::MouseButton::left, ui::MouseButton::right}) {
        for (const render::Point at : points) {
            INFO("button " << static_cast<int>(button) << " pressed at " << at.x << "," << at.y);
            // The screen alone. `first` gets a release after all, which must find nothing left to do; so `second`,
            // which gets none, has nothing left that could follow the pointer when both show the same afterwards.
            const auto first = fresh();
            const auto second = fresh();
            INFO("screen " << first->name());
            bool acted = false;
            for (ui::Screen* s : {first.get(), second.get()}) {
                (void)s->handle(mouse(Type::mouse_move, at, button));
                acted = s->handle(mouse(Type::mouse_down, at, button)).kind != Kind::stay;
            }
            if (acted) {
                continue;
            }
            ++remembered;
            for (ui::Screen* s : {first.get(), second.get()}) {
                s->press_lost();
            }
            const int before = acts();
            CHECK(first->handle(mouse(Type::mouse_up, at, button)).kind == Kind::stay);
            CHECK_FALSE(second->holds_map());
            for (const render::Point to : {render::Point{at.x + 37, at.y + 61}, render::Point{320, 8}}) {
                CHECK(first->handle(mouse(Type::mouse_move, to, button)).kind == Kind::stay);
                CHECK(second->handle(mouse(Type::mouse_move, to, button)).kind == Kind::stay);
                if (more.shows) {
                    CHECK(more.shows(*first) == more.shows(*second));
                } else {
                    CHECK(picture(*first) == picture(*second));
                }
            }
            CHECK(acts() == before);
            // On the stack, as the main loop does it, in both modes; the system tells of the release much later.
            for (const bool original : {false, true}) {
                INFO("original keys " << original);
                struct Below final : ui::Screen {
                    [[nodiscard]] std::string_view name() const noexcept override { return "below"; }
                    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
                    void draw(ui::Surface& s) override { s.fill(0); }
                };
                ui::ScreenStack stack;
                stack.set_original_keys([original] { return original; });
                stack.push(std::make_unique<Below>());
                stack.push(fresh());
                const ui::Screen* const top = stack.top();
                const render::Point shown = top->in_picture(at);
                stack.handle(mouse(Type::mouse_down, shown, button));
                if (stack.top() != top || stack.fading()) {
                    continue;
                }
                stack.pointer_left();
                stack.forget_press();
                const int told = acts();
                stack.handle(mouse(Type::mouse_move, shown, button));
                stack.handle(mouse(Type::mouse_up, shown, button));
                CHECK(stack.size() == 2);
                CHECK(stack.top() == top);
                CHECK_FALSE(stack.fading());
                CHECK(acts() == told);
            }
            covered<Checked>(fresh, more, at, button);
        }
    }
    CHECK(remembered > 0);
}

}  // namespace openmoo2::lost_press
