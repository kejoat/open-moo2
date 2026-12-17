// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen without game data: the keys that switch the design slot, leaving the screen and the text
// lookups of a missing table (docs/re/ship-design-screen.md). Data-gated comparison with captures:
// ship_design_data_test.cpp.
#include "openmoo2/ui/ship_design_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

std::vector<sim::ShipDesignView> six_views() {
    std::vector<sim::ShipDesignView> views(6);
    for (std::size_t k = 0; k < views.size(); ++k) {
        views[k].slot = static_cast<int>(k);
    }
    return views;
}

ui::InputEvent key(char c) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

ui::InputEvent click(std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {x, y};
    e.button = ui::MouseButton::left;
    return e;
}

}  // namespace

TEST_CASE("ship design screen: opens on the requested slot, clamped to the slots it has", "[ui][ship_design]") {
    ui::ShipDesignScreen first(six_views(), std::make_shared<ui::ShipDesignArt>());
    CHECK(first.state().shown == 0);
    ui::ShipDesignScreen third(six_views(), std::make_shared<ui::ShipDesignArt>(), 2);
    CHECK(third.state().shown == 2);
    ui::ShipDesignScreen far(six_views(), std::make_shared<ui::ShipDesignArt>(), 40);
    CHECK(far.state().shown == 5);
}

TEST_CASE("ship design screen: the keys 1 to 5 show that design slot, 6 does nothing, other keys change nothing",
          "[ui][ship_design]") {
    ui::ShipDesignScreen screen(six_views(), std::make_shared<ui::ShipDesignArt>());
    screen.handle(key('4'));
    CHECK(screen.state().shown == 3);
    screen.handle(key('x'));
    CHECK(screen.state().shown == 3);
    screen.handle(key('6'));
    CHECK(screen.state().shown == 3);
    screen.handle(key('7'));
    CHECK(screen.state().shown == 3);
    screen.handle(key('1'));
    CHECK(screen.state().shown == 0);
}

TEST_CASE("ship design screen: a view list with fewer slots ignores the keys beyond it", "[ui][ship_design]") {
    std::vector<sim::ShipDesignView> two(2);
    ui::ShipDesignScreen screen(two, std::make_shared<ui::ShipDesignArt>());
    screen.handle(key('2'));
    CHECK(screen.state().shown == 1);
    screen.handle(key('5'));
    CHECK(screen.state().shown == 1);
}

TEST_CASE("ship design screen: escape and a click on CANCEL leave, a click elsewhere stays", "[ui][ship_design]") {
    ui::ShipDesignScreen screen(six_views(), std::make_shared<ui::ShipDesignArt>());
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(click(480, 455)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(click(100, 300)).kind == ui::Transition::Kind::stay);
}

TEST_CASE("ship design screen: a missing name table or string gives an empty text, not a crash", "[ui][ship_design]") {
    const ui::ShipDesignTexts none;
    CHECK(none.h_string(5).empty());
    CHECK(none.name(500).empty());
    CHECK(none.description(3).empty());
}
