// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A screen with a text field under the screen stack, as in the program: in the Remake it gets the tools of the fields
// and a clipboard of its own, in Classic none (#1459).
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/text_edit.hpp"

namespace openmoo2::test {

// Another window: Escape closes it.
class Above final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "above"; }
    [[nodiscard]] bool opaque() const noexcept override { return false; }
    ui::Transition handle(const ui::InputEvent& event) override {
        return event.type == ui::InputEvent::Type::key_down ? ui::Transition::pop() : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}
};

struct FieldStack {
    std::string clipboard{};
    ui::TextTools tools{};
    ui::ScreenStack stack{};

    explicit FieldStack(bool classic) {
        tools.paste = [this] { return clipboard; };
        tools.copy = [this](const std::string& text) { clipboard = text; };
        stack.set_original_keys([classic] { return classic; });
        stack.set_text_tools([this] { return &tools; });
    }
    FieldStack(const FieldStack&) = delete;
    FieldStack& operator=(const FieldStack&) = delete;

    // Opens a screen and gives it back.
    template <class Screen, class... Args>
    Screen& open(Args&&... args) {
        auto made = std::make_unique<Screen>(std::forward<Args>(args)...);
        Screen& out = *made;
        stack.push(std::move(made));
        return out;
    }
    // Enter as somebody presses it who has seen the window (#1420).
    void key(ui::Key k, bool shift = false, bool ctrl = false, bool held = false) {
        for (int n = 0; k == ui::Key::enter && !shift && n < ui::kMarkRestTicks; ++n) {
            stack.tick();
        }
        ui::InputEvent e;
        e.key = k;
        e.shift = shift;
        e.ctrl = ctrl;
        e.repeat = held;
        stack.handle(e);
    }
    // Letters as the keyboard's characters come: a capital is the capital itself.
    void type(std::string_view text) {
        for (const char c : text) {
            ui::InputEvent e;
            e.key = c == ' ' ? ui::Key::space : ui::Key::character;
            e.character = c == ' ' ? '\0' : c;
            stack.handle(e);
        }
    }
    void ctrl(char letter) {
        ui::InputEvent e;
        e.key = ui::Key::character;
        e.character = letter;
        e.ctrl = true;
        stack.handle(e);
    }
    void mouse(ui::InputEvent::Type type, render::Point at, int clicks = 1) {
        ui::InputEvent e;
        e.type = type;
        e.pos = at;
        e.clicks = clicks;
        stack.handle(e);
    }
    void click(render::Point at, int clicks = 1) {
        mouse(ui::InputEvent::Type::mouse_move, at);
        mouse(ui::InputEvent::Type::mouse_down, at, clicks);
        mouse(ui::InputEvent::Type::mouse_up, at, clicks);
    }
    // The button goes down in the field, another window opens by a key, gets the release and closes; then the pointer
    // moves without a button. Nothing may be marked by that: the next letter goes in between.
    void lose_release(render::Point from, render::Point to) {
        mouse(ui::InputEvent::Type::mouse_down, from);
        stack.push(std::make_unique<Above>());
        mouse(ui::InputEvent::Type::mouse_up, to);
        key(ui::Key::escape);
        mouse(ui::InputEvent::Type::mouse_move, to);
    }
    void drag(render::Point from, render::Point to) {
        mouse(ui::InputEvent::Type::mouse_down, from);
        mouse(ui::InputEvent::Type::mouse_move, to);
        mouse(ui::InputEvent::Type::mouse_up, to);
    }
};

}  // namespace openmoo2::test
