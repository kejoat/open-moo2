// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets list screen without game data: scroll arithmetic, the restrictions with their first-row fix, the keys and
// the thumb (docs/re/planets-list.md "Scroll bar"). Data-gated comparison with captures: planets_list_data_test.cpp.
#include "openmoo2/ui/planets_list_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

sim::PlanetsListView crowd(std::size_t n) {
    sim::PlanetsListView view;
    for (std::size_t i = 0; i < n; ++i) {
        sim::PlanetsListPlanet p;
        p.planet = static_cast<std::uint16_t>(i);
        p.star = static_cast<std::uint16_t>(i / 2);
        p.climate = static_cast<std::uint8_t>(i % 10);
        p.food = i % 5 == 0 ? 0 : 1;  // every fifth planet is hostile
        p.richness = 2;
        p.in_range = true;
        view.planets.push_back(p);
    }
    return view;
}

ui::InputEvent key(ui::Key k, char c = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = k;
    e.character = c;
    return e;
}

}  // namespace

TEST_CASE("planets list: the thumb is as tall as the visible share of the track", "[ui][planets]") {
    CHECK(ui::planets_thumb_height(0) == 407);
    CHECK(ui::planets_thumb_height(7) == 407);
    CHECK(ui::planets_thumb_height(8) == 407);
    CHECK(ui::planets_thumb_height(21) == 155);  // (8 * 407 + 7) / 21
    CHECK(ui::planets_thumb_height(50) == 65);
}

TEST_CASE("planets list: scrolling moves the thumb by a share of the track and stops at the ends", "[ui][planets]") {
    const sim::PlanetsListView view = crowd(50);
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    CHECK(s.list.order.size() == 50);
    CHECK(s.first == 0);
    const std::int32_t top = s.thumb;
    CHECK(top == 407 - 65 / 2);
    ui::planets_list_scroll(s, 1);
    CHECK(s.first == 1);
    CHECK(s.thumb == top - 407 / 50);
    ui::planets_list_scroll(s, -1);
    CHECK(s.first == 0);
    CHECK(s.thumb == top);
    ui::planets_list_scroll(s, -1);  // at the top nothing moves
    CHECK(s.first == 0);
    ui::planets_list_scroll(s, 100);
    CHECK(s.first == 42);  // 50 - 8
    CHECK(s.thumb == 65 / 2);
    ui::planets_list_scroll(s, 5);
    CHECK(s.first == 42);
}

TEST_CASE("planets list: a short list does not scroll", "[ui][planets]") {
    const sim::PlanetsListView view = crowd(6);
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    ui::planets_list_scroll(s, 3);
    CHECK(s.first == 0);
}

TEST_CASE("planets list: switching a restriction rebuilds the list and pulls the first row back", "[ui][planets]") {
    const sim::PlanetsListView view = crowd(50);
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    ui::planets_list_scroll(s, 100);
    REQUIRE(s.first == 42);
    s.scanned_star = 3;
    ui::planets_list_toggle_filter(s, view, ui::PlanetsFilter::non_hostile);  // hides 10 planets: 40 are left
    CHECK(s.list.order.size() == 40);
    CHECK(s.first == 32);
    CHECK(s.scanned_star == -1);
    // 407 - ((32 * 1000 / 40) * 407 / 1000): the original's value, not an exact "bottom"
    CHECK(s.thumb == 407 - 800 * 407 / 1000);
    ui::planets_list_toggle_filter(s, view, ui::PlanetsFilter::non_hostile);
    CHECK(s.list.order.size() == 50);
}

TEST_CASE("planets list: clicking a star scrolls to its first listed planet", "[ui][planets]") {
    const sim::PlanetsListView view = crowd(50);
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    ui::planets_list_set_sort(s, view, sim::PlanetsSort::climate);
    const std::size_t star = view.planets[s.list.order[20]].star;
    REQUIRE(ui::planets_list_show_star(s, view, star));
    // The original sets the row to the planet's place (20) and the bar position 407 - 9 * 20 = 227; the bar pass then
    // recomputes the row from the position (a jump of more than half a thumb): (407 - 32 - 227) * 10 / 81 = 18.
    CHECK(s.thumb == 227);
    CHECK(s.first == 18);
    CHECK_FALSE(ui::planets_list_show_star(s, view, 999));
}

TEST_CASE("planets list: a star click near the top is clamped back to the first row", "[ui][planets]") {
    const sim::PlanetsListView view = crowd(21);
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    const std::size_t star = view.planets[s.list.order[3]].star;
    REQUIRE(ui::planets_list_show_star(s, view, star));
    CHECK(s.first == 0);  // position 407 - 20 * 3 = 347 lies above the track's end 330: clamped, the row follows it
    CHECK(s.thumb == 407 - 155 / 2);
}

TEST_CASE("planets list: digits switch the restrictions, arrows scroll, escape leaves", "[ui][planets]") {
    auto art = std::make_shared<ui::PlanetsListArt>();
    ui::PlanetsListScreen screen(crowd(50), art);
    CHECK(screen.state().filters.in_range);
    screen.handle(key(ui::Key::character, '5'));
    CHECK_FALSE(screen.state().filters.in_range);
    screen.handle(key(ui::Key::character, '3'));
    CHECK(screen.state().filters.non_hostile);
    CHECK(screen.state().list.order.size() == 40);
    screen.handle(key(ui::Key::down));
    CHECK(screen.state().first == 1);
    screen.handle(key(ui::Key::page_down));
    CHECK(screen.state().first == 9);
    CHECK(screen.handle(key(ui::Key::escape)).kind == ui::Transition::Kind::pop);
}

TEST_CASE("planets list: the pointer on a row selects the hover row and the scanned star", "[ui][planets]") {
    auto art = std::make_shared<ui::PlanetsListArt>();
    ui::PlanetsListScreen screen(crowd(50), art);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = {200, 60};  // row 0
    screen.handle(move);
    CHECK(screen.state().hover_row == 0);
    CHECK(screen.state().scanned_star >= 0);
    const auto scanned = screen.state().scanned_star;
    move.pos = {330, 10};  // off the rows: the scanned star stays
    screen.handle(move);
    CHECK(screen.state().hover_row == -1);
    CHECK(screen.state().scanned_star == scanned);
}

TEST_CASE("planets list: a click on a map star scans it, hovering it does not", "[ui][planets]") {
    auto art = std::make_shared<ui::PlanetsListArt>();
    sim::PlanetsListView view = crowd(50);
    sim::PlanetsMapStar far_star;
    far_star.x = 300;
    far_star.y = 200;
    sim::PlanetsMapStar near_star;
    near_star.x = 100;
    near_star.y = 100;
    view.stars.push_back(far_star);
    view.stars.push_back(near_star);
    ui::PlanetsListScreen screen(view, art);
    const render::Point at = ui::map_star_at(view, 1);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    move.pos = at;
    screen.handle(move);
    CHECK(screen.state().scanned_star == -1);
    ui::InputEvent click = move;
    click.type = ui::InputEvent::Type::mouse_down;
    screen.handle(click);
    CHECK(screen.state().scanned_star == 1);
}

TEST_CASE("planets list: the SEND buttons start as the original's ship check leaves them", "[ui][planets]") {
    sim::PlanetsListView view = crowd(10);
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    CHECK(s.colony_button == 0);
    CHECK(s.outpost_button == 0);
    CHECK(s.ship_button == -1);
    view.colony_ship = true;
    view.outpost_ship = true;
    s = ui::planets_list_initial_state(view);
    CHECK(s.colony_button == 2);
    CHECK(s.outpost_button == 1);
    CHECK(s.ship_button == 0);
    view.colony_ship = false;
    s = ui::planets_list_initial_state(view);
    CHECK(s.colony_button == 0);
    CHECK(s.outpost_button == 2);
    CHECK(s.ship_button == 1);
}

TEST_CASE("planets list: with a course for every ship the SEND buttons are dark but the choice stays (#255)",
          "[ui][planets]") {
    sim::PlanetsListView view = crowd(10);
    view.colony_ship = true;
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    REQUIRE(s.ship_button == 0);
    view.colony_ship = false;  // the last free ship got a course
    ui::planets_list_reset_buttons(s, view);
    CHECK(s.colony_button == 0);
    CHECK(s.ship_button == 0);
    view.colony_ship = true;  // the order was cancelled
    ui::planets_list_reset_buttons(s, view);
    CHECK(s.colony_button == 2);
    CHECK(ui::planets_list_initial_state(crowd(10)).ship_button == -1);  // opened again: no choice
}

TEST_CASE("planets list: after a row click the SEND buttons are set as on opening (#255)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(20);
    view.colony_ship = true;
    view.outpost_ship = true;
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    view.colony_ship = false;  // the last free colony ship got a course: the outpost ships are next
    ui::planets_list_reset_buttons(s, view);
    CHECK(s.colony_button == 0);
    CHECK(s.outpost_button == 2);
    CHECK(s.ship_button == 1);
    view.colony_ship = true;  // a free colony ship takes the choice back from the outpost ships
    ui::planets_list_reset_buttons(s, view);
    CHECK(s.colony_button == 2);
    CHECK(s.outpost_button == 1);
    CHECK(s.ship_button == 0);
}

TEST_CASE("planets list: a ship with a course is re-routed until a restriction replaces the list (#255)",
          "[ui][planets]") {
    sim::PlanetsListView view = crowd(20);
    view.stars.resize(10);
    view.colony_ship = true;
    sim::PlanetsListShip ship;
    ship.slot = 8;
    ship.weight = 1000;
    ship.eta.assign(10, 3);
    ship.blocked.assign(10, 0);
    view.ships.push_back(ship);  // has a course already (not free)
    int sent = 0;
    ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
    screen.set_send_handler([&](std::uint16_t slot, std::uint16_t, std::uint16_t) {
        sent += slot == 8 ? 1 : 100;
        return ui::Transition::stay();
    });
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = {200, 60};  // row 0
    screen.handle(click);
    CHECK(sent == 1);
    screen.handle(key(ui::Key::character, '3'));
    screen.handle(click);
    CHECK(sent == 1);
}

TEST_CASE("planets list: a map star without listed planets opens a modal warning box", "[ui][planets]") {
    sim::PlanetsListView view = crowd(12);  // stars 0..5 have planets
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    auto art = std::make_shared<ui::PlanetsListArt>();
    ui::PlanetsListScreen screen(view, art);
    const render::Point at = ui::map_star_at(view, 7);  // star 7 has no planet
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = at;
    screen.handle(click);
    CHECK(screen.state().warning_open);
    // modal: a digit does not switch a restriction, it only closes the box
    screen.handle(key(ui::Key::character, '5'));
    CHECK_FALSE(screen.state().warning_open);
    CHECK(screen.state().filters.in_range);
    screen.handle(key(ui::Key::character, '5'));
    CHECK_FALSE(screen.state().filters.in_range);
}

TEST_CASE("planets list: the click that closes a warning box scans the star under it and opens no new box (#231)",
          "[ui][planets]") {
    sim::PlanetsListView view = crowd(12);  // stars 0..5 have planets
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    auto art = std::make_shared<ui::PlanetsListArt>();
    ui::PlanetsListScreen screen(view, art);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = ui::map_star_at(view, 7);  // no planet: opens the box
    screen.handle(click);
    REQUIRE(screen.state().warning_open);
    click.pos = ui::map_star_at(view, 6);  // another star without planets: closes the box
    screen.handle(click);
    CHECK_FALSE(screen.state().warning_open);
    CHECK(screen.state().scanned_star == 6);
    // the next click on such a star opens the box again
    click.pos = ui::map_star_at(view, 7);
    screen.handle(click);
    CHECK(screen.state().warning_open);
    CHECK(screen.state().scanned_star == 7);
}

TEST_CASE("planets list: the wheel scrolls by rows and stops at the ends (#234)", "[ui][planets][comforts]") {
    ui::PlanetsListScreen screen(crowd(12), std::make_shared<ui::PlanetsListArt>());
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.pos = {300, 200};
    wheel.wheel = 100;
    screen.handle(wheel);
    CHECK(screen.state().first == 0);
    wheel.wheel = -2;
    screen.handle(wheel);
    CHECK(screen.state().first == 2);
    wheel.wheel = -100;
    screen.handle(wheel);
    CHECK(screen.state().first == 12 - ui::kPlanetRows);
}
