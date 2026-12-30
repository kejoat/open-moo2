// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets list screen without game data: scroll arithmetic, the restrictions with their first-row fix, the keys and
// the thumb (docs/re/planets-list.md "Scroll bar"). Data-gated comparison with captures: planets_list_data_test.cpp.
#include "openmoo2/ui/planets_list_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <vector>

#include "click_parts.hpp"
#include "held_walk.hpp"
#include "key_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// A list with `n` made-up planets.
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

// A key press.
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

TEST_CASE("planets list: a planet settled from the list leaves it and the other rows keep their planets (#313)",
          "[ui][planets]") {
    const sim::PlanetsListView before = crowd(9);
    sim::PlanetsListView now = before;
    now.planets.erase(now.planets.begin() + 4);
    const ui::PlanetsListState start = ui::planets_list_initial_state(before);
    std::vector<std::uint16_t> wanted;
    for (const std::size_t i : start.list.order) {
        if (before.planets[i].planet != 4) {
            wanted.push_back(before.planets[i].planet);
        }
    }

    SECTION("the rows") {
        ui::PlanetsListState s = start;
        s.first = 1;  // the last page of nine planets
        s.hover_row = 7;
        s.scanned_star = 2;
        s.scan_by_ship = true;
        ui::planets_list_view_changed(s, before, now);
        std::vector<std::uint16_t> rows;
        for (const std::size_t i : s.list.order) {
            REQUIRE(i < now.planets.size());
            rows.push_back(now.planets[i].planet);
        }
        CHECK(rows == wanted);
        CHECK(s.first == 0);
        CHECK(s.hover_row == -1);
        CHECK(s.scanned_star == -1);
        CHECK_FALSE(s.scan_by_ship);
    }
    SECTION("the same planets change nothing") {
        ui::PlanetsListState s = start;
        s.hover_row = 3;
        ui::planets_list_view_changed(s, before, before);
        CHECK(s.list.order == start.list.order);
        CHECK(s.hover_row == 3);
    }
    SECTION("the last planet") {
        ui::PlanetsListState s = ui::planets_list_initial_state(crowd(1));
        ui::planets_list_view_changed(s, crowd(1), sim::PlanetsListView{});
        CHECK(s.list.order.empty());
        CHECK(s.first == 0);
    }
    SECTION("the open screen goes on") {
        auto art = std::make_shared<const ui::PlanetsListArt>();
        ui::PlanetsListScreen screen(before, art);
        openmoo2::test::walk_held(screen);
        bool changed = true;
        screen.set_refresh([&]() -> std::optional<ui::PlanetsListScreen::Update> {
            if (!changed) {
                return std::nullopt;
            }
            changed = false;
            return ui::PlanetsListScreen::Update{.view = now, .art = art};
        });
        screen.tick();
        for (std::int32_t y = 0; y < 480; y += 10) {  // over every row
            ui::InputEvent move;
            move.type = ui::InputEvent::Type::mouse_move;
            move.pos = {200, y};
            screen.handle(move);
        }
        CHECK(screen.state().list.order.size() == 8);
    }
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

TEST_CASE("planets list: in the Remake a clicked star's planet is always among the rows (#1315)", "[ui][planets]") {
    int missed = 0;  // by the original's rounding, which Classic keeps
    for (const std::size_t n : {std::size_t{9}, std::size_t{50}, std::size_t{150}, std::size_t{1000}}) {
        const sim::PlanetsListView view = crowd(n);
        const ui::PlanetsListState start = ui::planets_list_initial_state(view);
        for (std::size_t row = 0; row < start.list.order.size(); ++row) {
            const std::size_t star = view.planets[start.list.order[row]].star;
            std::size_t place = 0;
            while (view.planets[start.list.order[place]].star != star) {
                ++place;
            }
            const auto shows = [&](const ui::PlanetsListState& s) {
                return place >= s.first && place < s.first + static_cast<std::size_t>(s.visible);
            };
            ui::PlanetsListState s = start;
            REQUIRE(ui::planets_list_show_star(s, view, star, true));
            INFO("planets " << n << ", row " << place << ", first row " << s.first);
            CHECK(shows(s));
            ui::planets_list_bar_frame(s);
            CHECK(shows(s));
            ui::PlanetsListState original = start;
            REQUIRE(ui::planets_list_show_star(original, view, star));
            missed += shows(original) ? 0 : 1;
        }
    }
    CHECK(missed > 0);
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
    screen.handle(key(ui::Key::character, '+'));
    CHECK(screen.state().first == 10);
    screen.handle(key(ui::Key::character, '-'));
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

TEST_CASE("planets list: the small map moves one step a pass of the original (#235)", "[ui][planets]") {
    ui::PlanetsListScreen screen(crowd(12), std::make_shared<ui::PlanetsListArt>());
    std::vector<std::int32_t> letters;
    int passes = 0;
    int t = 0;
    for (; t < 60 && passes < 10; ++t) {  // a pass is one timer tick, 18.2 a second (#277)
        const std::int32_t before = screen.state().letter_phase;
        (void)screen.tick();
        if (screen.state().letter_phase != before) {
            ++passes;
            letters.push_back(screen.state().letter_phase);
        }
    }
    CHECK(letters == std::vector<std::int32_t>{3, 1, -1, 1, 3, 1, -1, 1, 3, 1});
    CHECK(screen.state().route_phase == 2);
    CHECK(screen.state().star_frame == 0);
    // Ten seconds of the screen clock: 182 passes.
    for (; t < 600; ++t) {
        (void)screen.tick();
    }
    CHECK(screen.state().route_phase == 182 % 8);
}

TEST_CASE("planets list: a star picked on the map stays scanned until another row is touched (#235)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(12);
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
    const auto move_to = [&](render::Point at) {
        ui::InputEvent move;
        move.type = ui::InputEvent::Type::mouse_move;
        move.pos = at;
        screen.handle(move);
    };
    const auto star_of_row = [&](std::size_t r) {
        return static_cast<std::int32_t>(view.planets[screen.state().list.order[screen.state().first + r]].star);
    };
    move_to({200, 60});
    CHECK(screen.state().scanned_star == star_of_row(0));
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = ui::map_star_at(view, 7);  // a star without listed planets: the warning box
    screen.handle(click);
    CHECK(screen.state().warning_open);
    click.pos = {330, 5};  // nothing is there: it only closes the box
    screen.handle(click);
    CHECK_FALSE(screen.state().warning_open);
    move_to({200, 60});
    CHECK(screen.state().hover_row == 0);
    CHECK(screen.state().scanned_star == 7);
    // A restriction forgets the row: the row under the resting pointer is scanned at once.
    screen.handle(key(ui::Key::character, '5'));
    CHECK(screen.state().scanned_star == star_of_row(0));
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

TEST_CASE("planets list: C and O press the SEND buttons that have a ship", "[ui][planets]") {
    sim::PlanetsListView view = crowd(20);
    view.colony_ship = true;
    view.outpost_ship = true;
    ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
    CHECK(screen.state().ship_button == 0);
    screen.handle(key(ui::Key::character, 'o'));
    CHECK(screen.state().colony_button == 1);
    CHECK(screen.state().outpost_button == 2);
    CHECK(screen.state().ship_button == 1);
    screen.handle(key(ui::Key::character, 'c'));
    CHECK(screen.state().colony_button == 2);
    CHECK(screen.state().outpost_button == 1);
    screen.handle(key(ui::Key::character, 'c'));  // the chosen one again: no choice
    CHECK(screen.state().colony_button == 1);
    CHECK(screen.state().ship_button == -1);
    ui::PlanetsListScreen none(crowd(20), std::make_shared<ui::PlanetsListArt>());
    none.handle(key(ui::Key::character, 'c'));
    CHECK(none.state().colony_button == 0);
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

TEST_CASE("planets list: a click on a row's ship icon asks to undo the order", "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    sim::PlanetsListShip flying;
    flying.slot = 8;
    flying.weight = 2000;
    flying.colonise_planet = static_cast<std::int16_t>(view.planets[0].planet);
    flying.eta.assign(10, 3);
    flying.blocked.assign(10, 0);
    sim::PlanetsListShip idle = flying;
    idle.slot = 9;
    idle.weight = 0;
    idle.star = 1;
    idle.free = true;
    idle.colonise_planet = -1;
    view.ships = {flying, idle};
    view.colony_ship = true;
    auto art = std::make_shared<ui::PlanetsListArt>();
    auto icon = std::make_shared<render::Sprite>();
    icon->size = {12, 10};
    art->ship_icons[0] = icon;
    ui::PlanetsListScreen screen(view, art);
    std::vector<std::uint16_t> undone;
    std::uint16_t asked_planet = 999;
    screen.set_undo_handler([&](const sim::PlanetsListShip& ship, const sim::PlanetsListPlanet& planet) {
        undone.push_back(ship.slot);
        asked_planet = planet.planet;
        return ui::Transition::stay();
    });
    int sent = 0;
    screen.set_send_handler([&](std::uint16_t, std::uint16_t, std::uint16_t) {
        ++sent;
        return ui::Transition::stay();
    });
    std::size_t row = 0;
    while (view.planets[screen.state().list.order[row]].planet != view.planets[0].planet) {
        ++row;
    }
    const auto click = [&](std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {x, y + ui::kPlanetRowDelta[row]};
        screen.handle(e);
    };
    click(95, 78);  // Remake: the icon stands for the ship that flies to the planet
    CHECK(undone == std::vector<std::uint16_t>{8});
    CHECK(asked_planet == view.planets[0].planet);
    click(20, 78);  // no outpost ship has an order
    CHECK(undone.size() == 1);

    // Classic: no mouse field before the list asked or sent something, then the row's nearest ship is meant.
    ui::PlanetsListScreen classic(view, art);
    classic.set_original_orders(true);
    undone.clear();
    classic.set_undo_handler([&](const sim::PlanetsListShip& ship, const sim::PlanetsListPlanet&) {
        undone.push_back(ship.slot);
        return ui::Transition::stay();
    });
    classic.set_send_handler([&](std::uint16_t, std::uint16_t, std::uint16_t) {
        ++sent;
        return ui::Transition::stay();
    });
    const auto click_classic = [&](std::int32_t x, std::int32_t y) {
        ui::InputEvent e;
        e.type = ui::InputEvent::Type::mouse_down;
        e.button = ui::MouseButton::left;
        e.pos = {x, y + ui::kPlanetRowDelta[row]};
        classic.handle(e);
        classic.tick();
    };
    REQUIRE(classic.state().ship_button == 0);
    sent = 0;
    click_classic(95, 78);
    CHECK(undone.empty());
    CHECK(sent == 1);  // the row took the click
    click_classic(95, 78);
    CHECK(undone == std::vector<std::uint16_t>{9});
    CHECK(sent == 1);
}

namespace {

// A ship of the viewer that waits at star `star` and reaches every star but `not_to`.
sim::PlanetsListShip waiting(std::uint16_t slot, std::uint8_t kind, std::int16_t star, std::size_t not_to = 99) {
    sim::PlanetsListShip ship;
    ship.slot = slot;
    ship.kind = kind;
    ship.star = star;
    ship.free = true;
    ship.eta.assign(10, 3);
    ship.blocked.assign(10, 0);
    if (not_to < ship.eta.size()) {
        ship.eta[not_to] = 255;
    }
    return ship;
}

// The same ship on its way to found a colony on `planet`.
sim::PlanetsListShip ordered(sim::PlanetsListShip ship, std::uint16_t planet) {
    ship.free = false;
    ship.star = -1;
    ship.weight = 2000;
    ship.colonise_planet = static_cast<std::int16_t>(planet);
    return ship;
}

// A left click at (x, y) of the row of `planet`.
ui::InputEvent row_click(const ui::PlanetsListScreen& screen, std::uint16_t planet, std::int32_t x, std::int32_t y) {
    std::size_t row = 0;
    while (screen.view().planets[screen.state().list.order[row]].planet != planet) {
        ++row;
    }
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = ui::MouseButton::left;
    e.pos = {x, y + ui::kPlanetRowDelta[row]};
    return e;
}

}  // namespace

TEST_CASE("planets list: with both kinds of ships free the original's outpost button has no field (#1000)",
          "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    view.colony_ship = true;
    view.outpost_ship = true;
    view.ships = {waiting(8, 1, 1), waiting(9, 4, 1)};
    const auto open = [&](bool faults) {
        auto screen = std::make_unique<ui::PlanetsListScreen>(view, std::make_shared<ui::PlanetsListArt>());
        screen->set_both_kinds_faults(faults);
        screen->set_send_handler([](std::uint16_t, std::uint16_t, std::uint16_t) { return ui::Transition::stay(); });
        CHECK(screen->state().outpost_button == 1);  // lit in both
        screen->handle(key(ui::Key::character, 'o'));
        return screen;
    };
    CHECK(open(false)->state().ship_button == 1);
    const auto original = open(true);
    CHECK(original->state().ship_button == 0);
    CHECK(original->state().outpost_button == 1);
    original->handle(key(ui::Key::character, 'c'));  // the colony button works
    CHECK(original->state().ship_button == -1);
    original->handle(key(ui::Key::character, 'c'));
    // The fields are made again after a question of the list, whatever the answer was.
    original->handle(row_click(*original, 3, 200, 60));
    original->tick();
    original->handle(key(ui::Key::character, 'o'));
    CHECK(original->state().ship_button == 1);
    CHECK(original->state().outpost_button == 2);
}

TEST_CASE("planets list: the line under the map is empty once the choice is taken back (#1001)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    view.colony_ship = true;
    view.ships = {waiting(8, 1, 1)};
    ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
    ui::InputEvent move = row_click(screen, 3, 200, 60);
    move.type = ui::InputEvent::Type::mouse_move;
    screen.handle(move);
    CHECK(screen.state().scan_by_ship);
    screen.handle(key(ui::Key::character, 'c'));
    CHECK(screen.state().ship_button == -1);
    CHECK(screen.state().scan_by_ship);  // until the pointer comes to another row: its star is named again
    move = row_click(screen, 5, 200, 60);
    move.type = ui::InputEvent::Type::mouse_move;
    screen.handle(move);
    CHECK_FALSE(screen.state().scan_by_ship);
}

TEST_CASE("planets list: Classic cannot take back an order of an earlier visit (#1002)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    auto art = std::make_shared<ui::PlanetsListArt>();
    auto icon = std::make_shared<render::Sprite>();
    icon->size = {12, 10};
    art->ship_icons[0] = icon;
    std::vector<std::uint16_t> undone;
    int sent = 0;
    const auto open = [&](bool original) {
        undone.clear();
        sent = 0;
        auto screen = std::make_unique<ui::PlanetsListScreen>(view, art);
        screen->set_original_orders(original);
        screen->set_undo_handler([&](const sim::PlanetsListShip& ship, const sim::PlanetsListPlanet&) {
            undone.push_back(ship.slot);
            return ui::Transition::stay();
        });
        screen->set_send_handler([&](std::uint16_t, std::uint16_t, std::uint16_t) {
            ++sent;
            return ui::Transition::stay();
        });
        return screen;
    };
    const auto click = [](ui::PlanetsListScreen& screen, std::uint16_t planet, std::int32_t x) {
        screen.handle(row_click(screen, planet, x, x == 95 ? 78 : 60));
        screen.tick();
    };

    SECTION("the order of a colony ship, an outpost ship is free") {
        view.outpost_ship = true;
        view.ships = {ordered(waiting(8, 1, 1), 0), waiting(9, 4, 1)};
        const auto classic = open(true);
        click(*classic, 3, 200);  // a question about the outpost ship: now the icons have fields
        CHECK(sent == 1);
        click(*classic, 0, 95);
        CHECK(classic->state().warning_open);  // "cannot be undone"
        CHECK(undone.empty());
        classic->handle(key(ui::Key::escape));
        CHECK_FALSE(classic->state().warning_open);
        // Remake: the same click asks.
        const auto remake = open(false);
        click(*remake, 0, 95);
        CHECK_FALSE(remake->state().warning_open);
        CHECK(undone == std::vector<std::uint16_t>{8});
    }
    SECTION("the list looks at the colony ships again after a question about one of them") {
        view.colony_ship = true;
        view.ships = {ordered(waiting(8, 1, 1), 0), waiting(9, 1, 1, 0)};  // the free one cannot go to planet 0
        const auto classic = open(true);
        click(*classic, 0, 200);  // nobody's nearest ship: the row sends nothing
        CHECK(sent == 0);
        click(*classic, 3, 200);
        CHECK(sent == 1);
        click(*classic, 0, 95);
        CHECK_FALSE(classic->state().warning_open);
        CHECK(undone == std::vector<std::uint16_t>{8});
    }
}

TEST_CASE("planets list: during the hyperspace flux no ship is offered (#1003)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    view.colony_ship = true;
    view.outpost_ship = true;
    view.ships = {waiting(8, 1, 1), waiting(9, 4, 1)};
    view.hyperspace_flux = true;
    ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
    int sent = 0;
    screen.set_send_handler([&](std::uint16_t, std::uint16_t, std::uint16_t) {
        ++sent;
        return ui::Transition::stay();
    });
    for (const char button : {'c', 'o'}) {
        screen.handle(key(ui::Key::character, button));
        CHECK(screen.state().colony_button == 0);
        CHECK(screen.state().outpost_button == 0);
        CHECK(screen.state().ship_button == -1);
    }
    screen.handle(row_click(screen, 3, 200, 60));
    CHECK(sent == 0);
}

TEST_CASE("planets list: the route line of the original with both kinds of ships free (#1001)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 3; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(200 + i * 400);
        star.y = static_cast<std::uint16_t>(200 + (i % 2) * 200);
        view.stars.push_back(star);
    }
    view.colony_ship = true;
    view.outpost_ship = true;
    view.ships = {waiting(8, 1, 0), waiting(9, 4, 1)};
    for (sim::PlanetsListShip& ship : view.ships) {
        ship.x = view.stars[static_cast<std::size_t>(ship.star)].x;
        ship.y = view.stars[static_cast<std::size_t>(ship.star)].y;
    }
    const render::Point colony = ui::map_star_at(view, 0);
    const render::Point outpost = ui::map_star_at(view, 1);
    const auto art = std::make_shared<ui::PlanetsListArt>();
    // Whether the route line starts `right` pixels beside the place `from`.
    const auto starts_at = [&](const ui::PlanetsListState& state, render::Point from, std::int32_t right) {
        ui::Surface surface;
        ui::draw_planets_list(surface, *art, view, state);
        const auto lit = [&](std::int32_t x) {
            const std::uint8_t c = surface.pixels().at({x, from.y - 1});
            return c >= 0xE2 && c <= 0xE5;
        };
        return lit(from.x + right);
    };
    ui::PlanetsListState state = ui::planets_list_initial_state(view);
    state.scanned_star = 2;
    REQUIRE(state.ship_button == 0);
    CHECK(starts_at(state, colony, 6));
    CHECK_FALSE(starts_at(state, outpost, 7));
    // The original's line is the outpost ship's then, and it starts at the ship it looked at last.
    state.both_kinds_faults = true;
    CHECK_FALSE(starts_at(state, colony, 6));
    CHECK(starts_at(state, outpost, 7));
    state.looked_at = 0;  // after a question about a colony ship
    CHECK(starts_at(state, colony, 7));
    // Without a choice there is a line, too (both ways): the colony ship's.
    state.both_kinds_faults = false;
    state.ship_button = -1;
    state.colony_button = 1;
    state.outpost_button = 1;
    CHECK(starts_at(state, colony, 6));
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
    CHECK(screen.help().areas.empty());  // a right click closes the box, too (#1326)
    // modal: a digit does not switch a restriction, it only closes the box
    screen.handle(key(ui::Key::character, '5'));
    CHECK_FALSE(screen.state().warning_open);
    CHECK_FALSE(screen.help().areas.empty());
    CHECK(screen.state().filters.in_range);
    screen.handle(key(ui::Key::character, '5'));
    CHECK_FALSE(screen.state().filters.in_range);
}

TEST_CASE("planets list: the warning box does not hear Escape where an older box left its key (#2039)",
          "[ui][planets]") {
    sim::PlanetsListView view = crowd(12);  // stars 0..5 have planets
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    for (const bool left : {false, true}) {
        INFO("a key was left " << left);
        const auto fields = std::make_shared<ui::PlanetsFieldTable>();
        if (left) {
            fields->list_made(1);  // a longer list before: its RETURN stands where the box begins now
        }
        ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
        screen.keep_fields(fields);
        ui::InputEvent click;
        click.type = ui::InputEvent::Type::mouse_down;
        click.button = ui::MouseButton::left;
        click.pos = ui::map_star_at(view, 7);  // no planet: opens the box
        screen.handle(click);
        REQUIRE(screen.state().warning_open);
        screen.handle(key(ui::Key::escape));
        CHECK(screen.state().warning_open == left);
        screen.handle(key(ui::Key::enter));
        CHECK_FALSE(screen.state().warning_open);
    }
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

TEST_CASE("planets list: the sort order and the restrictions are kept only for who asks for it (#291)",
          "[ui][planets]") {
    const auto kept = std::make_shared<ui::PlanetsListChoices>();
    {
        ui::PlanetsListScreen screen(crowd(12), std::make_shared<ui::PlanetsListArt>());
        screen.keep_choices(kept);
        CHECK(screen.state().filters.in_range);
        screen.handle(key(ui::Key::character, '5'));
        screen.handle(key(ui::Key::character, '-'));
    }
    CHECK_FALSE(kept->filters.in_range);
    kept->sort = sim::PlanetsSort::size;
    ui::PlanetsListScreen again(crowd(12), std::make_shared<ui::PlanetsListArt>());
    CHECK(again.state().filters.in_range);  // the Remake's way: the start values
    again.keep_choices(kept);
    CHECK_FALSE(again.state().filters.in_range);
    CHECK(again.state().sort == sim::PlanetsSort::size);
    CHECK(again.state().first == 0);  // the place in the list is not kept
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

TEST_CASE("planets list: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][planets][speed]") {
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::PlanetsListScreen>(crowd(50), std::make_shared<ui::PlanetsListArt>()); });
}

TEST_CASE("planets list: with the repair the chosen kind of ship stays after an order (#896)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(20);
    view.colony_ship = true;
    view.outpost_ship = true;
    ui::PlanetsListState s = ui::planets_list_initial_state(view);
    // The check of the original and then the repair, as after a click on a row.
    const auto after_order = [&](std::int8_t chosen) {
        ui::planets_list_reset_buttons(s, view);
        ui::planets_list_keep_choice(s, view, chosen);
    };
    after_order(1);  // outpost ships were chosen, one is still free
    CHECK(s.ship_button == 1);
    CHECK(s.colony_button == 1);
    CHECK(s.outpost_button == 2);
    after_order(0);
    CHECK(s.ship_button == 0);
    view.colony_ship = false;  // the last colony ship has its order: nothing is chosen
    after_order(0);
    CHECK(s.ship_button == -1);
    CHECK(s.colony_button == 0);
    CHECK(s.outpost_button == 1);
    view.outpost_ship = false;
    s.ship_button = 1;
    after_order(1);
    CHECK(s.ship_button == 1);  // both dark: the original's way, the choice stays
    CHECK(s.outpost_button == 0);
}

TEST_CASE("planets list: every planet and button with keys alone in the Remake (#1441)", "[ui][planets][mark]") {
    using ui::Key;
    const auto picture = [](std::int32_t w, std::int32_t h) {
        return std::make_shared<const render::Sprite>(render::Sprite{.size = {w, h}});
    };
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        auto art = std::make_shared<ui::PlanetsListArt>();
        art->return_button = picture(70, 20);
        for (std::size_t i = 0; i < sim::kPlanetsSortCount; ++i) {
            art->sort_normal[i] = picture(40, 18);
        }
        for (std::size_t i = 0; i < ui::kPlanetFilterCount; ++i) {
            art->filter_off[i] = picture(100, 12);
        }
        auto made = std::make_unique<ui::PlanetsListScreen>(crowd(50), art);
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        const auto marked = [&] {
            const auto row = static_cast<std::size_t>(screen.state().hover_row);
            return screen.state().hover_row < 0
                       ? -1
                       : static_cast<int>(screen.state().list.order[screen.state().first + row]);
        };
        if (classic) {
            walk.press({Key::tab, Key::home, Key::end, Key::space, Key::down, Key::page_down});
            CHECK(screen.state().first == 0);
            walk.letter('+');  // the key of the arrow
            CHECK(screen.state().first == 1);
            walk.letter('-');
            walk.explain();
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(screen.state().first == 0);
            CHECK(marked() == -1);
            continue;
        }
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.press({Key::tab});
        const auto order = screen.state().list.order;
        for (std::size_t i = 0; i < 20; ++i) {
            CHECK(marked() == static_cast<int>(order[i]));
            walk.press({Key::down});
        }
        CHECK(screen.state().first == 13);
        walk.press({Key::end});
        CHECK(screen.state().first == 42);
        const int last = marked();
        CHECK(last == static_cast<int>(order.back()));
        // A restriction that keeps the planet keeps the mark on it.
        const bool stays = screen.view().planets[static_cast<std::size_t>(last)].food != 0;
        walk.letter('3');
        walk.wait(1);
        CHECK(screen.state().list.order.size() == 40);
        CHECK((marked() == last) == stays);
        walk.press({Key::escape});
        CHECK(walk.stack.finished());
    }
}

// The orange word of the chosen SEND button keeps its colour while its plate is lit; a dark word is lit as before.
TEST_CASE("planets list: the light leaves the word of the chosen SEND button (#2545)", "[ui][planets][mark]") {
    auto art = std::make_shared<ui::PlanetsListArt>();
    const auto plate = std::make_shared<const render::Sprite>(render::Sprite{.size = {156, 23}});
    const auto word = std::make_shared<const render::Sprite>(render::Sprite{.size = {156, 23}});
    art->colony_button.fill(plate);
    art->outpost_button.fill(plate);
    art->colony_word = word;
    art->outpost_word = word;
    for (const auto& [colony, outpost] : {std::pair{true, false}, {false, true}, {true, true}, {false, false}}) {
        CAPTURE(colony, outpost);
        sim::PlanetsListView view = crowd(5);
        view.colony_ship = colony;
        view.outpost_ship = outpost;
        const ui::PlanetsListScreen screen(view, art);
        const ui::MarkFields fields = screen.mark_fields();
        REQUIRE(fields.parts.size() == (colony || outpost ? 1 : 0));
        if (fields.parts.empty()) {
            continue;
        }
        const ui::LitPart& part = fields.parts.front();
        const render::Point at = colony ? ui::kPlanetColonyButtonAt : ui::kPlanetOutpostButtonAt;
        CHECK(part.area == render::Rect{at.x, at.y, 156, 23});
        CHECK(fields.places.at(part.place) == part.area);
        CHECK(part.keeps == word);
        CHECK_FALSE(part.only);
    }
}

TEST_CASE("lost press: planets list (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::PlanetsListScreen>([] {
        return std::make_unique<ui::PlanetsListScreen>(crowd(40), std::make_shared<const ui::PlanetsListArt>());
    });
}

TEST_CASE("planets list: Classic takes only the keys of the original (#1482)", "[ui][planets][classic]") {
    for (const bool classic : {true, false}) {
        INFO("Classic " << classic);
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.set_original_keys([classic] { return classic; });
        stack.allow_mark(false);  // the window's own keys: with places the first key shows the mark (#1441)
        auto made = std::make_unique<ui::PlanetsListScreen>(crowd(12), std::make_shared<ui::PlanetsListArt>());
        const ui::PlanetsListScreen& list = *made;
        stack.push(std::move(made));
        stack.handle(key(ui::Key::down));
        CHECK(list.state().first == (classic ? 0U : 1U));
        stack.handle(key(ui::Key::page_down));
        CHECK(list.state().first == (classic ? 0U : 4U));
        stack.handle(key(ui::Key::up));
        stack.handle(key(ui::Key::page_up));
        CHECK(list.state().first == 0U);
        stack.handle(key(ui::Key::character, '+'));
        CHECK(list.state().first == 1U);
    }
}

// Enlarged, the warning covers the list (#1603); small, the click goes on to it as in the original (above).
TEST_CASE("planets list: with larger boxes the click that closes a warning does nothing else",
          "[ui][planets][access]") {
    sim::PlanetsListView view = crowd(12);  // stars 0..5 have planets
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    ui::set_access_look({.large_boxes = true});
    ui::ScreenStack stack;
    auto art = std::make_shared<ui::PlanetsListArt>();
    art->warning_box = std::make_shared<ui::WarningBoxArt>();
    art->fonts = std::make_shared<render::FontSet>();
    stack.push(std::make_unique<ui::PlanetsListScreen>(view, art));
    const auto& screen = dynamic_cast<const ui::PlanetsListScreen&>(*stack.top());
    const auto click = [&](render::Point at) {
        ui::InputEvent e;
        e.button = ui::MouseButton::left;
        e.pos = at;
        for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
            e.type = type;
            stack.handle(e);
        }
    };
    click(ui::map_star_at(view, 7));
    REQUIRE(screen.state().warning_open);  // the click that opens it does not close it
    const auto sort = screen.state().sort;
    const std::int32_t star = screen.state().scanned_star;
    click(ui::map_star_at(view, 6));
    CHECK_FALSE(screen.state().warning_open);
    CHECK(screen.state().scanned_star == star);
    CHECK(screen.state().sort == sort);
    ui::set_access_look({});
}

TEST_CASE(
    "planets list: with the repair a restriction keeps the kind of ship, and no button lights without one "
    "(#1830, #1831)",
    "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    for (sim::PlanetsListPlanet& p : view.planets) {
        p.food = 0;  // every planet is hostile
    }
    view.colony_ship = true;
    view.outpost_ship = true;
    view.ships = {waiting(8, 1, 1), waiting(9, 4, 1)};
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        auto screen = std::make_unique<ui::PlanetsListScreen>(view, std::make_shared<ui::PlanetsListArt>());
        screen->set_keep_send_choice(repaired);
        screen->handle(key(ui::Key::character, 'o'));
        REQUIRE(screen->state().ship_button == 1);
        screen->handle(key(ui::Key::character, '3'));  // without hostile ones: none is left
        REQUIRE(screen->state().list.order.empty());
        screen->handle(key(ui::Key::character, '3'));
        REQUIRE_FALSE(screen->state().list.order.empty());
        CHECK(screen->state().ship_button == (repaired ? 1 : 0));

        sim::PlanetsListView only = view;
        only.colony_ship = false;
        auto lone = std::make_unique<ui::PlanetsListScreen>(only, std::make_shared<ui::PlanetsListArt>());
        lone->set_keep_send_choice(repaired);
        lone->handle(key(ui::Key::character, 'o'));  // the choice taken back
        lone->handle(key(ui::Key::character, 'o'));  // and chosen again
        CHECK(lone->state().colony_button == (repaired ? 0 : 1));
    }
}

TEST_CASE("planets list: a list opened empty chooses a kind of ship when it first fills (#1830)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(6);
    view.colony_ship = true;
    for (sim::PlanetsListPlanet& p : view.planets) {
        p.food = 0;  // every planet is hostile
    }
    auto screen = std::make_unique<ui::PlanetsListScreen>(view, std::make_shared<ui::PlanetsListArt>());
    screen->set_keep_send_choice(true);
    screen->handle(key(ui::Key::character, '3'));  // none is left
    REQUIRE(screen->state().list.order.empty());
    auto opened = std::make_unique<ui::PlanetsListScreen>(view, std::make_shared<ui::PlanetsListArt>());
    auto choices = std::make_shared<ui::PlanetsListChoices>();
    choices->filters = screen->state().filters;
    opened->set_keep_send_choice(true);
    opened->keep_choices(choices);
    REQUIRE(opened->state().list.order.empty());
    REQUIRE(opened->state().ship_button == -1);
    opened->handle(key(ui::Key::character, '3'));
    REQUIRE_FALSE(opened->state().list.order.empty());
    CHECK(opened->state().ship_button == 0);
}

TEST_CASE("planets list: the warning of an unexplored star is in the language of now (#1920)", "[ui][planets]") {
    sim::PlanetsListView view = crowd(12);
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    ui::PlanetsListScreen screen(view, std::make_shared<ui::PlanetsListArt>());
    screen.set_unexplored_text("unknown", "unbekannt");
    ui::set_access_look({}, Language::german);
    ui::InputEvent click;
    click.type = ui::InputEvent::Type::mouse_down;
    click.button = ui::MouseButton::left;
    click.pos = ui::map_star_at(view, 7);
    screen.handle(click);
    ui::set_access_look({});
    CHECK(screen.state().warning == "unbekannt");
}

// Looked up in the original (2026-12-28) with a sort button, a restriction and RETURN below the box.
TEST_CASE("planets list: the click that closes the red box presses nothing below it (#2054)", "[ui][planets]") {
    const auto picture = [](std::int32_t w, std::int32_t h) {
        return std::make_shared<const render::Sprite>(render::Sprite{.size = {w, h}});
    };
    sim::PlanetsListView view = crowd(12);  // stars 0..5 have planets
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 8; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    auto art = std::make_shared<ui::PlanetsListArt>();
    art->return_button = art->return_pressed = picture(156, 25);
    art->sort_normal.fill(picture(57, 24));
    art->sort_held = art->sort_normal;
    art->filter_on.fill(picture(183, 20));
    art->filter_off = art->filter_on;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        stack.push(std::make_unique<ui::PlanetsListScreen>(view, art));
        const auto& screen = dynamic_cast<const ui::PlanetsListScreen&>(*stack.top());
        const auto click = [&](render::Point at) {
            ui::InputEvent e;
            e.button = ui::MouseButton::left;
            e.pos = at;
            for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                e.type = type;
                stack.handle(e);
            }
        };
        const auto sort = screen.state().sort;
        const auto filters = screen.state().filters;
        for (const render::Point below : {render::Point{580, 210}, {500, 300}, {500, 370}, {530, 450}}) {
            CAPTURE(below.x, below.y);
            click(ui::map_star_at(view, 7));
            REQUIRE(screen.state().warning_open);
            click(below);
            REQUIRE_FALSE(stack.finished());
            CHECK_FALSE(screen.state().warning_open);
            CHECK(screen.state().sort == sort);
            CHECK(screen.state().filters.in_range == filters.in_range);
            CHECK(screen.state().filters.no_enemy == filters.no_enemy);
        }
        // What lies under the pointer is scanned at once, with either button (seen in the original): a row and a star.
        for (const ui::MouseButton button : {ui::MouseButton::left, ui::MouseButton::right}) {
            for (const bool row : {true, false}) {
                CAPTURE(static_cast<int>(button), row);
                click(ui::map_star_at(view, 7));
                REQUIRE(screen.state().warning_open);
                ui::InputEvent e;
                e.button = button;
                e.pos =
                    row ? render::Point{200, button == ui::MouseButton::left ? 170 : 280} : ui::map_star_at(view, 6);
                for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                    e.type = type;
                    stack.handle(e);
                }
                CHECK_FALSE(screen.state().warning_open);
                const ui::PlanetsListState& now = screen.state();
                REQUIRE((now.hover_row >= 0) == row);  // another row for each button: the same one is not scanned twice
                const std::size_t at = now.first + static_cast<std::size_t>(row ? now.hover_row : 0);
                CHECK(now.scanned_star == (row ? view.planets[now.list.order[at]].star : 6));
            }
        }
        // F1 closes it, too (#2055); a letter only in the Remake.
        click(ui::map_star_at(view, 7));
        stack.handle(key(ui::Key::character, 'x'));
        CHECK(screen.state().warning_open == classic);
        ui::InputEvent f1 = key(ui::Key::function);
        f1.number = 1;
        stack.handle(f1);
        CHECK_FALSE(screen.state().warning_open);
        click({580, 210});  // the next click counts again
        CHECK(screen.state().sort != sort);
    }
}

// Seen in the original on 2026-12-29 (#2437); the bar follows a button that went down elsewhere.
TEST_CASE("planets list: Classic's stars and bar with the button held", "[ui][planets][classic][clicks]") {
    sim::PlanetsListView view = crowd(20);
    view.map_scale = 15;
    for (std::uint16_t i = 0; i < 10; ++i) {
        sim::PlanetsMapStar star;
        star.x = static_cast<std::uint16_t>(100 + i * 700);
        star.y = static_cast<std::uint16_t>(100 + i * 300);
        view.stars.push_back(star);
    }
    const auto art = std::make_shared<ui::PlanetsListArt>();
    const auto open = [&](ui::ScreenStack& stack) {
        auto made = std::make_unique<ui::PlanetsListScreen>(view, art);
        const ui::PlanetsListScreen& s = *made;
        stack.push(std::move(made));
        return [&s] { return std::to_string(s.state().first); };
    };
    test::counts_at_release("star of the small map", open, ui::map_star_at(view, 3), {500, 420});
    // A key waits over these only (the table of the original, read on 2026-12-30, #2473).
    const ui::PlanetsListScreen list(view, art);
    CHECK(list.has_field_at(ui::map_star_at(view, 3)));
    CHECK(list.has_field_at({18, 36}));
    CHECK(list.has_field_at({425, 200}));
    CHECK_FALSE(list.has_field_at({437, 120}));
    CHECK_FALSE(list.has_field_at({200, 88}));
    for (const bool classic : {true, false}) {
        CAPTURE(classic);
        ui::ScreenStack stack;
        stack.set_original_keys([classic] { return classic; });
        const auto first = open(stack);
        const std::string before = first();
        test::mouse_part(stack, test::MouseType::mouse_down, {500, 420});
        test::mouse_part(stack, test::MouseType::mouse_move, {425, 340});
        CHECK((first() != before) == classic);
    }
}
