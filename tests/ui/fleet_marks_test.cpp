// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The keys that mark the ships of a fleet and send them to the last destination (#296): the rules, the fleet panel and
// the fleets screen. No game data.
#include "openmoo2/ui/fleet_marks.hpp"

#include <catch2/catch_test_macros.hpp>

#include "held_walk.hpp"
#include "openmoo2/ui/comfort_keys.hpp"
#include "openmoo2/ui/fleet_panel.hpp"
#include "openmoo2/ui/fleets_screen.hpp"

using namespace openmoo2;
using ui::FleetMark;
using Marks = std::vector<bool>;
using Slots = std::vector<std::uint16_t>;

namespace {

// A ship of the fleets screen.
sim::FleetsShip ship(std::uint16_t slot, std::uint8_t kind, std::uint8_t hull, bool armed) {
    sim::FleetsShip s;
    s.slot = slot;
    s.kind = kind;
    s.hull = hull;
    s.armed = armed;
    return s;
}

// Two battleship hulls, an unarmed scout, an armed frigate of the scout's hull, two colony ships.
std::vector<sim::FleetsShip> fleet() {
    return {ship(1, 0, 3, true), ship(2, 0, 3, true),  ship(3, 0, 0, false),
            ship(4, 0, 0, true), ship(5, 1, 0, false), ship(6, 1, 0, false)};
}

// Input events for the screen under test.
ui::InputEvent letter(char c) {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

// The pointer just inside a fleet's icon.
ui::InputEvent pointer(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {at.x + 5, at.y + 5};
    return e;
}

}  // namespace

TEST_CASE("fleet marks: all, none and the ships able to fight", "[ui][fleet-marks]") {
    const auto ships = fleet();
    const Marks now(6, false), listed(6, true);
    CHECK(ui::fleet_marks(ships, FleetMark::all, now, std::nullopt, listed) == Marks(6, true));
    CHECK(ui::fleet_marks(ships, FleetMark::none, Marks(6, true), std::nullopt, listed) == Marks(6, false));
    CHECK(ui::fleet_marks(ships, FleetMark::armed, now, std::nullopt, listed) ==
          Marks{true, true, false, true, false, false});
    // Hidden ships are never marked, and when none is left the marks stay.
    CHECK(ui::fleet_marks(ships, FleetMark::all, now, std::nullopt, {false, false, false, false, true, true}) ==
          Marks{false, false, false, false, true, true});
    CHECK_FALSE(ui::fleet_marks(ships, FleetMark::armed, now, std::nullopt, {false, false, true, false, true, true}));
}

TEST_CASE("fleet marks: one class is that of the ship pointed at, else the next one in turn", "[ui][fleet-marks]") {
    const auto ships = fleet();
    const Marks listed(6, true);
    const Marks big{true, true, false, false, false, false}, small{false, false, true, true, false, false},
        settlers{false, false, false, false, true, true};
    CHECK(ui::fleet_marks(ships, FleetMark::one_class, Marks(6, true), 5, listed) == settlers);
    CHECK(ui::fleet_marks(ships, FleetMark::one_class, Marks(6, true), std::nullopt, listed) == big);
    CHECK(ui::fleet_marks(ships, FleetMark::one_class, big, std::nullopt, listed) == small);
    CHECK(ui::fleet_marks(ships, FleetMark::one_class, small, std::nullopt, listed) == settlers);
    CHECK(ui::fleet_marks(ships, FleetMark::one_class, settlers, std::nullopt, listed) == big);
}

TEST_CASE("fleet marks: the panel marks by key and sends as a click on the star does", "[ui][fleet-marks]") {
    sim::FleetPanelView view;
    view.star = 1;
    view.ships = fleet();
    ui::FleetPanelHooks hooks;
    Slots sent;
    bool reachable = true;
    hooks.plan = [&](const Slots&, std::size_t) { return sim::MovePlan{.ok = reachable, .eta = 2}; };
    hooks.order = [&](const Slots& ships, std::size_t star, const Slots&, std::optional<std::size_t>) {
        CHECK(star == 2);
        sent = ships;
        return std::optional<sim::FleetPanelView>{};
    };
    auto art = std::make_shared<ui::FleetPanelArt>();
    ui::FleetPanel panel(view, art, {100, 100}, hooks);
    openmoo2::test::walk_held(panel);
    CHECK(panel.mark(FleetMark::none));
    CHECK(panel.marked_slots().empty());
    CHECK(panel.send_to(2).kind == ui::Transition::Kind::stay);  // nothing marked: no order
    CHECK(sent.empty());
    CHECK(panel.mark(FleetMark::armed));
    CHECK(panel.marked_slots() == Slots{1, 2, 4});
    panel.handle(pointer(panel.layout().cell(4)));
    CHECK(panel.mark(FleetMark::one_class));
    CHECK(panel.marked_slots() == Slots{5, 6});
    reachable = false;
    panel.send_to(2);
    CHECK(sent.empty());
    reachable = true;
    CHECK(panel.send_to(2).kind == ui::Transition::Kind::pop);
    CHECK(sent == Slots{5, 6});

    // Ships of another empire take no orders.
    view.owner = 3;
    ui::FleetPanel foreign(view, art, {100, 100}, hooks);
    CHECK_FALSE(foreign.mark(FleetMark::all));
}

TEST_CASE("fleet marks: the fleets screen marks what its filters list", "[ui][fleet-marks]") {
    sim::FleetsView view;
    view.viewer = 1;
    view.map_scale = 15;
    view.stars.resize(3);
    view.star_facts.resize(3);
    sim::FleetSight icon;
    icon.owner = 1;
    icon.star = 1;
    view.icons = {icon};
    view.ships = {fleet()};
    view.own_ships = 6;
    ui::FleetsHooks hooks;
    std::vector<std::string> orders;
    hooks.plan = [](const Slots&, std::size_t) { return sim::MovePlan{.ok = true, .eta = 1}; };
    hooks.order = [&](const sim::Command& c) {
        orders.push_back(sim::to_text(c));
        return sim::CommandResult{};
    };
    auto art = std::make_shared<ui::FleetsArt>();
    auto sprite = std::make_shared<render::Sprite>();
    sprite->size = {10, 9};
    for (auto& picture : art->small_icons) {
        picture[0] = sprite;
    }
    ui::FleetsScreen screen(view, art, hooks);
    openmoo2::test::walk_held(screen);
    CHECK(screen.mark(FleetMark::armed));
    CHECK(screen.selected_slots() == Slots{1, 2, 4});
    screen.handle(letter('c'));  // the warships are hidden
    CHECK_FALSE(screen.mark(FleetMark::armed));
    CHECK(screen.mark(FleetMark::one_class));
    CHECK(screen.selected_slots() == Slots{5, 6});
    screen.send_to(2);
    CHECK(orders == std::vector<std::string>{"move 1 2 -1 5 6"});
    screen.mark(FleetMark::none);
    CHECK(screen.selected_slots().empty());
}

TEST_CASE("fleet marks: the keys work where ships are marked, behind their switch", "[ui][fleet-marks][comforts]") {
    using ui::ComfortAction;
    const ComfortFeatures on;
    for (const std::string_view screen : {"fleet-panel", "fleets"}) {
        CHECK(ui::comfort_action(screen, letter('n'), on) == ComfortAction::mark_none);
        CHECK(ui::comfort_action(screen, letter('w'), on) == ComfortAction::mark_armed);
        CHECK(ui::comfort_action(screen, letter('k'), on) == ComfortAction::mark_class);
        CHECK(ui::comfort_action(screen, letter('o'), on) == ComfortAction::same_destination);
        // The keys of the screens themselves and of the map below stay.
        for (const char c : {'g', 's', 'r', 'l', 'c'}) {
            CHECK_FALSE(ui::comfort_action(screen, letter(c), on));
        }
        for (char c = 'a'; c <= 'z'; ++c) {
            CHECK_FALSE(ui::comfort_action(screen, letter(c), ComfortFeatures::none()));
        }
    }
    CHECK(ui::comfort_action("fleet-panel", letter('a'), on) == ComfortAction::mark_all);
    CHECK(ui::comfort_action("fleet-panel", letter('u'), on) == ComfortAction::undo);  // the order just given (#302)
    CHECK_FALSE(ui::comfort_action("fleets", letter('u'), on));                        // the screen's filter
    CHECK_FALSE(ui::comfort_action("fleets", letter('a'), on));                        // the original's own key
    CHECK_FALSE(ui::comfort_action("galaxy-map", letter('o'), on));
}
