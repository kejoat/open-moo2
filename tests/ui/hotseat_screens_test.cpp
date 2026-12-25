// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The console that calls a human to the computer (docs/design/battle-save.md "Whose map stands behind a window").
#include "openmoo2/ui/hotseat_screens.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <utility>

#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

ui::InputEvent mouse(ui::InputEvent::Type type, ui::MouseButton button = ui::MouseButton::left) {
    ui::InputEvent e;
    e.type = type;
    e.button = button;
    e.pos = {320, 100};
    return e;
}

// The call after `ticks` ticks on the screen.
std::unique_ptr<ui::Screen> call(int ticks = 0) {
    auto out = std::make_unique<ui::HandOverScreen>(ui::MultiplayerArt{}, "Ann", std::uint8_t{0}, "It is your turn.");
    for (int n = 0; n < ticks; ++n) {
        (void)out->tick();
    }
    return out;
}

// Closes as the end of a battle does: when the button goes down. The call to the next human takes its place.
class ClosesOnPress final : public ui::Screen {
public:
    [[nodiscard]] std::string_view name() const noexcept override { return "closes-on-press"; }
    ui::Transition handle(const ui::InputEvent& e) override {
        return e.type == ui::InputEvent::Type::mouse_down ? ui::Transition::replace(call()) : ui::Transition::stay();
    }
    void draw(ui::Surface& /*surface*/) override {}
};

}  // namespace

TEST_CASE("hotseat: only a click or key of the next human closes the call to the computer (#1168)", "[ui][hotseat]") {
    using Type = ui::InputEvent::Type;
    using Kind = ui::Transition::Kind;
    ui::InputEvent key;
    key.type = Type::key_down;
    key.key = ui::Key::enter;

    // The click that closed the window before: its release comes later, however long the button is held.
    ui::ScreenStack stack;
    stack.push(std::make_unique<ClosesOnPress>());
    stack.handle(mouse(Type::mouse_down));
    REQUIRE(stack.top()->name() == "hand-over");
    for (int n = 0; n < 2 * ui::kCallDeafTicks; ++n) {
        stack.tick();
    }
    stack.handle(mouse(Type::mouse_up));
    CHECK(stack.top()->name() == "hand-over");

    // What was pressed while the turn was calculated arrives before the call was seen.
    const auto fresh = call();
    CHECK(fresh->handle(key).kind == Kind::stay);
    CHECK(fresh->handle(mouse(Type::mouse_down)).kind == Kind::stay);
    CHECK(fresh->handle(mouse(Type::mouse_up)).kind == Kind::stay);

    // A whole click of the left button closes it, and so does a key.
    const auto shown = call(ui::kCallDeafTicks);
    CHECK(shown->handle(mouse(Type::mouse_down, ui::MouseButton::right)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_up, ui::MouseButton::right)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_down)).kind == Kind::stay);
    CHECK(shown->handle(mouse(Type::mouse_up)).kind == Kind::pop);
    CHECK(call(ui::kCallDeafTicks)->handle(key).kind == Kind::pop);
}
