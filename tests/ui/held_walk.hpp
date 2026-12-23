// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once

// Every held button of a screen as it stands, clicked through a screen stack in every way (#227): press and release on
// it, press and let go beside all, press beside all and let go on it. The screen itself sees none of the events.

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::test {

// A screen that only offers the given held buttons and records the events that reach it.
class HeldProbe final : public ui::Screen {
public:
    HeldProbe(std::vector<ui::HeldButton> buttons, std::vector<ui::InputEvent>& events)
        : buttons_(std::move(buttons)), events_(&events) {}
    [[nodiscard]] std::string_view name() const noexcept override { return "held-probe"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        events_->push_back(e);
        return ui::Transition::stay();
    }
    void draw(ui::Surface& s) override { s.fill(0); }
    [[nodiscard]] std::vector<ui::HeldButton> held_buttons() const override { return buttons_; }

private:
    std::vector<ui::HeldButton> buttons_;
    std::vector<ui::InputEvent>* events_;
};

// Returns how many buttons were walked.
inline int walk_held(const ui::Screen& screen) {
    const std::vector<ui::HeldButton> buttons = screen.held_buttons();
    const auto first_at = [&buttons](render::Point p) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < buttons.size(); ++i) {
            if (buttons[i].field.contains(p)) {
                return i;
            }
        }
        return std::nullopt;
    };
    // A point of the 640 x 480 picture that belongs to `which` (none = to no button).
    const auto point = [&first_at](std::optional<std::size_t> which) -> std::optional<render::Point> {
        for (std::int32_t y = 1; y < 480; y += 3) {
            for (std::int32_t x = 1; x < 640; x += 3) {
                if (first_at({x, y}) == which) {
                    return render::Point{x, y};
                }
            }
        }
        return std::nullopt;
    };
    const std::optional<render::Point> off = point(std::nullopt);
    int walked = 0;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        const auto on = buttons[i].field.w > 0 ? point(i) : std::nullopt;
        if (!on || buttons[i].own) {
            continue;
        }
        ++walked;
        std::vector<ui::InputEvent> events;
        ui::ScreenStack stack;
        stack.push(std::make_unique<HeldProbe>(buttons, events));
        const auto mouse = [&stack](ui::InputEvent::Type type, render::Point at) {
            ui::InputEvent e;
            e.type = type;
            e.button = ui::MouseButton::left;
            e.pos = at;
            stack.handle(e);
        };
        // The presses and releases that reached the screen at the button.
        const auto count = [&events, &on](ui::InputEvent::Type type) {
            int n = 0;
            for (const ui::InputEvent& e : events) {
                n += e.type == type && e.pos == *on ? 1 : 0;
            }
            return n;
        };
        using Type = ui::InputEvent::Type;
        CAPTURE(screen.name(), i, on->x, on->y);
        mouse(Type::mouse_down, *on);
        CHECK(count(Type::mouse_down) == 0);  // nothing at the press
        mouse(Type::mouse_up, *on);
        CHECK(count(Type::mouse_down) == 1);
        CHECK(count(Type::mouse_up) == 1);
        if (!off) {
            continue;
        }
        events.clear();
        mouse(Type::mouse_down, *on);
        mouse(Type::mouse_move, *off);
        mouse(Type::mouse_up, *off);
        CHECK(count(Type::mouse_down) == (buttons[i].stays ? 1 : 0));  // a group keeps its choice
        events.clear();
        mouse(Type::mouse_down, *off);
        mouse(Type::mouse_move, *on);
        mouse(Type::mouse_up, *on);
        CHECK(count(Type::mouse_down) == 1);
    }
    return walked;
}

}  // namespace openmoo2::test
