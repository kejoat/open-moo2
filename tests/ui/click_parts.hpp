// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A click taken apart (#2437): in Classic it counts where the button is let go, wherever that went down, as in the
// original (docs/re/input-fields.md "How a click works"); the Remake acts at the press.
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <string>
#include <string_view>

#include "openmoo2/ui/screen_stack.hpp"

namespace openmoo2::test {

using MouseType = ui::InputEvent::Type;

inline void mouse_part(ui::ScreenStack& stack, MouseType type, render::Point at,
                       ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    e.button = button;
    stack.handle(e);
}

// Types letters, one after the other.
inline void type_letters(ui::ScreenStack& stack, std::string_view letters) {
    for (const char c : letters) {
        ui::InputEvent e;
        e.type = MouseType::key_down;
        e.key = ui::Key::character;
        e.character = c;
        stack.handle(e);
    }
}

// Opens the window anew on the stack and gives back what it shows or has done so far, as a text that changes when the
// click at the place counts.
using ClickWindow = std::function<std::function<std::string()>(ui::ScreenStack&)>;

// `at` does something when clicked, `beside` nothing. Held; slid off; slid on.
inline void counts_at_release(const std::string& what, const ClickWindow& open, render::Point at, render::Point beside,
                              ui::MouseButton button = ui::MouseButton::left) {
    for (const bool classic : {true, false}) {
        INFO(what << (classic ? ", Classic" : ", Remake"));
        const auto part = [&](const auto& act) {
            ui::ScreenStack stack;
            stack.set_original_keys([classic] { return classic; });
            const auto now = open(stack);
            mouse_part(stack, MouseType::mouse_move, at, button);
            mouse_part(stack, MouseType::mouse_move, beside, button);
            act(stack, now, now());
        };
        part([&](ui::ScreenStack& stack, const auto& now, const std::string& before) {
            mouse_part(stack, MouseType::mouse_down, at, button);
            INFO("held");
            CHECK((now() == before) == classic);
            mouse_part(stack, MouseType::mouse_up, at, button);
            INFO("let go");
            CHECK(now() != before);
        });
        part([&](ui::ScreenStack& stack, const auto& now, const std::string& before) {
            mouse_part(stack, MouseType::mouse_down, at, button);
            mouse_part(stack, MouseType::mouse_move, beside, button);
            mouse_part(stack, MouseType::mouse_up, beside, button);
            INFO("slid off");
            CHECK((now() == before) == classic);
        });
        part([&](ui::ScreenStack& stack, const auto& now, const std::string& before) {
            mouse_part(stack, MouseType::mouse_down, beside, button);
            mouse_part(stack, MouseType::mouse_move, at, button);
            CHECK(now() == before);
            mouse_part(stack, MouseType::mouse_up, at, button);
            INFO("slid on");
            CHECK((now() != before) == classic);
        });
    }
}

// A bar takes hold of a button that went down `beside` it, in Classic only.
inline void bar_takes_hold(const std::string& what, const ClickWindow& open, render::Point beside, render::Point bar) {
    for (const bool classic : {true, false}) {
        INFO(what << (classic ? ", Classic" : ", Remake"));
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        const auto now = open(stack);
        const std::string before = now();
        mouse_part(stack, MouseType::mouse_move, beside);
        mouse_part(stack, MouseType::mouse_down, beside);
        CHECK(now() == before);
        mouse_part(stack, MouseType::mouse_move, bar);
        CHECK((now() != before) == classic);
    }
}

// The lowest screen of a test: does nothing.
class Ground final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "ground"; }
    ui::Transition handle(const ui::InputEvent& /*event*/) override { return ui::Transition::stay(); }
    void draw(ui::Surface& surface) override { surface.fill(0); }
};

}  // namespace openmoo2::test
