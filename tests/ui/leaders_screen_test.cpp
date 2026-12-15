// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders screen without game data: the page keys and tabs, the panel under the pointer and leaving the screen
// (docs/re/leaders-screen.md). Data-gated comparison with captures: leaders_screen_data_test.cpp.
#include "openmoo2/ui/leaders_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

sim::LeadersView two_leaders() {
    sim::LeadersView view;
    for (std::size_t kind = 0; kind < 2; ++kind) {
        for (std::size_t i = 0; i < 2 + kind; ++i) {
            sim::LeaderRow row;
            row.record = static_cast<std::uint8_t>(10 * kind + i);
            view.rows[kind].push_back(row);
        }
    }
    return view;
}

ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    e.button = ui::MouseButton::left;
    return e;
}

ui::LeadersScreen make_screen() {
    return ui::LeadersScreen(two_leaders(), std::make_shared<ui::LeadersArt>());
}

}  // namespace

TEST_CASE("leaders screen: opens on the colony page and the keys s and c switch the page", "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    CHECK(screen.state().page == 1);
    screen.handle(key('s'));
    CHECK(screen.state().page == 0);
    screen.handle(key('c'));
    CHECK(screen.state().page == 1);
}

TEST_CASE("leaders screen: the pointer on a panel scans it, only listed leaders have a panel", "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();  // the colony page lists three leaders
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 60));
    CHECK(screen.state().hover == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 34 + 109 * 2 + 5));
    CHECK(screen.state().hover == 2);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 34 + 109 * 3 + 5));  // the fourth panel is empty
    CHECK(screen.state().hover == -1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 400, 60));  // right of the panels
    CHECK(screen.state().hover == -1);
    screen.handle(key('s'));
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 100, 34 + 109 * 2 + 5));  // the officer page lists two
    CHECK(screen.state().hover == -1);
}

TEST_CASE("leaders screen: Escape leaves (Enter does nothing, as in the original), tabs need pictures to be hit",
          "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
    ui::InputEvent enter = escape;
    enter.key = ui::Key::enter;
    CHECK(screen.handle(enter).kind == ui::Transition::Kind::stay);
    // Without pictures the tabs have no size, so a click cannot hit them: the page stays.
    screen.handle(mouse(ui::InputEvent::Type::mouse_down, 200, 20));
    CHECK(screen.state().page == 1);
}

TEST_CASE("leaders screen: drawing without pictures or fonts leaves a black screen and does not fail",
          "[ui][leaders]") {
    ui::LeadersScreen screen = make_screen();
    ui::Surface surface;
    screen.draw(surface);
    CHECK(surface.pixels().at({100, 100}) == 0);
}
