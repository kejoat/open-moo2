// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The invaders' room (docs/re/turn-reports.md section 3): the animation's clock and loop, and what closes it.
#include "openmoo2/ui/invader_room_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>

#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

TEST_CASE("invaders' room: the animation repeats from its loop picture, a key or a click closes", "[ui][messages]") {
    auto art = std::make_shared<ui::InvaderRoomArt>();
    art->frames.resize(5);
    art->loop = 3;
    ui::InvaderRoomScreen screen(art);
    CHECK(screen.frame() == 0);
    std::vector<std::size_t> seen{0};
    int ticks = 0;
    while (seen.size() < 9) {
        (void)screen.tick();
        ++ticks;
        if (screen.frame() != seen.back()) {
            seen.push_back(screen.frame());
        }
    }
    CHECK(seen == std::vector<std::size_t>{0, 1, 2, 3, 4, 3, 4, 3, 4});
    CHECK(ticks == 53);                       // eight pictures of 2 / 18.2 seconds at 60 ticks per second
    ui::InvaderRoomScreen still(art, false);  // the settings' animations are off (#259)
    for (int t = 0; t < 60; ++t) {
        (void)still.tick();
    }
    CHECK(still.frame() == 0);
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::stay);
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::pop);
    e.type = ui::InputEvent::Type::key_down;
    CHECK(screen.handle(e).kind == ui::Transition::Kind::pop);
}

TEST_CASE("invaders' room: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][messages][speed]") {
    speed_test::check_screen_speed([] {
        auto art = std::make_shared<ui::InvaderRoomArt>();
        art->frames.resize(5);
        art->loop = 3;
        return std::make_unique<ui::InvaderRoomScreen>(art);
    });
}

// Seen in the original (2026-12-29, #2406): held on the room the button does nothing until it is let go.
TEST_CASE("invaders' room: Classic closes when the button is let go", "[ui][messages][classic]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    auto art = std::make_shared<ui::InvaderRoomArt>();
    art->frames.resize(5);
    art->loop = 3;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::make_unique<ui::InvaderRoomScreen>(art));
    const auto over = [&stack] {
        for (int n = 0; n < 90 && !stack.finished(); ++n) {
            stack.tick();
        }
        return stack.finished();
    };
    ui::InputEvent e;
    e.pos = {320, 240};
    e.button = ui::MouseButton::left;
    e.type = ui::InputEvent::Type::mouse_down;
    stack.handle(e);
    CHECK(over() == !original);
    e.type = ui::InputEvent::Type::mouse_up;
    stack.handle(e);
    CHECK(over());
}
