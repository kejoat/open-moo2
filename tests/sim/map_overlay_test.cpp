// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the galaxy map overlays (#170): own colonies per star, the scanner range, arrivals of own fleets.
#include "openmoo2/sim/map_overlay.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/fleets_view.hpp"

using namespace openmoo2;

TEST_CASE("map overlay: own colonies and outposts per star and the scanner range of the best colony",
          "[sim][overlay]") {
    sim::GameState g;
    g.empires = {{.colour = 3}, {.colour = 5}};
    g.empires[0].scanner_state = {3, 0, 0};  // base range 4 parsecs
    g.galaxy.stars.push_back({.name = "A", .x = 10, .y = 10});
    g.galaxy.stars.push_back({.name = "B", .x = 90, .y = 10});
    g.colonies = {{.owner = 0, .star = 0, .range_bonus = 2},
                  {.owner = 0, .star = 0, .range_bonus = 0},
                  {.owner = 0, .star = 0, .outpost = true},
                  {.owner = 1, .star = 1}};
    const sim::GalaxyView view = sim::galaxy_view(g, 0, {});
    const sim::MapOverlayView o = sim::map_overlay_view(g, view);
    CHECK(o.viewer_colour == 3);
    REQUIRE(o.stars.size() == 2);
    CHECK(o.stars[0].own_colonies == 2);
    CHECK(o.stars[0].own_outposts == 1);
    CHECK(o.stars[0].scan_units == (4 + 2) * 30);  // the best colony: base range plus its building bonus
    CHECK(o.stars[1].own_colonies == 0);           // the colony of another empire is not shown
    CHECK(o.stars[1].scan_units == 0);
    CHECK(sim::scan_range_parsecs(g.empires[1]) == 2);
}

TEST_CASE("map overlay: arrivals group the viewer's fleets in transit by destination, first arrival wins",
          "[sim][overlay]") {
    sim::GalaxyView v;
    v.viewer = 1;
    v.stars.resize(4);
    v.fleets.push_back({.owner = 1, .ships = 2, .line_to = 3, .eta = 5});
    v.fleets.push_back({.owner = 1, .ships = 1, .line_to = 3, .eta = 2});
    v.fleets.push_back({.owner = 1, .ships = 4, .line_to = 1, .eta = 7});
    v.fleets.push_back({.owner = 2, .ships = 9, .line_to = 1, .eta = 1});   // a foreign fleet: never shown
    v.fleets.push_back({.owner = 1, .ships = 1, .line_to = 2, .eta = -1});  // ordered, not yet moving
    v.fleets.push_back({.owner = 1, .ships = 1, .line_to = sim::kNoStar, .eta = 3});
    const std::vector<sim::Arrival> a = sim::own_arrivals(v);
    REQUIRE(a.size() == 2);
    CHECK(a[0].star == 1);
    CHECK(a[0].turns == 7);
    CHECK(a[0].ships == 4);
    CHECK(a[1].star == 3);
    CHECK(a[1].turns == 2);
    CHECK(a[1].ships == 3);
}

TEST_CASE("map overlay: the range of the own ships and the stars it counts from", "[sim][overlay]") {
    sim::GameState g;
    g.empires = {{.colour = 3}, {.colour = 5}, {.colour = 1}};
    g.empires[0].fuel_range = 5;
    g.empires[0].allies = 0x04;  // empire 2
    for (std::uint8_t owner = 0; owner < 3; ++owner) {
        sim::Star star{.name = "A", .x = static_cast<std::uint16_t>(owner * 90), .y = 10};
        star.colonies[owner] = 1;
        g.galaxy.stars.push_back(star);
    }
    sim::Ship plain{.owner = 0, .mode = 2, .star_or_trip = 1001, .x = 0, .y = 10, .trip_turns_left = 3};
    sim::Ship tanks = plain;
    tanks.specials[1] = 0x08;  // special 11
    g.ships = {tanks};
    const sim::GalaxyView far = sim::galaxy_view(g, 0, {});
    REQUIRE(far.fleets.size() == 1);
    CHECK(far.fleets[0].range == 8);  // (5 * 3 + 1) / 2
    CHECK(far.fleets[0].order_eta == 3);
    CHECK(far.fleets[0].eta == -1);  // the original shows no turns before the fleet leaves
    g.ships.push_back(plain);
    CHECK(sim::galaxy_view(g, 0, {}).fleets[0].range == 5);  // the shortest one counts
    const sim::MapOverlayView o = sim::map_overlay_view(g, far);
    CHECK(o.ship_range == 5);
    CHECK(o.supply == std::vector<std::uint16_t>{0, 2});  // the own star and the ally's
    // Another empire's fleet tells neither its orders nor its range.
    g.empires[1].known = 0xFF;
    g.empires[1].all_seeing = true;
    const sim::GalaxyView other = sim::galaxy_view(g, 1, {});
    for (const sim::FleetSight& f : other.fleets) {
        CHECK(f.order_eta == -1);
        CHECK(f.range == 0);
    }
}

TEST_CASE("fleet figures: the planner's speed, the shortest range, the sum of the command points", "[sim][overlay]") {
    std::vector<sim::FleetsShip> ships(4);
    CHECK_FALSE(sim::fleet_figures({}, {}));
    CHECK_FALSE(sim::fleet_figures(ships, {}));  // not the viewer's: nothing is known
    ships[0].travel = sim::ShipTravel{.speed = 3, .navigator = 0, .range = 9, .command = 4};
    ships[1].travel = sim::ShipTravel{.speed = 3, .navigator = 2, .range = 6, .command = 1};
    ships[2].travel = sim::ShipTravel{.speed = 3, .navigator = 1, .range = 9, .command = 2};
    CHECK(sim::fleet_figures(ships, {}) == sim::FleetFigures{.speed = 5, .range = 6, .command = 7});
    CHECK(sim::fleet_figures(ships, {false, false, false, false}) ==
          sim::FleetFigures{.speed = 5, .range = 6, .command = 7});
    CHECK(sim::fleet_figures(ships, {true, false, true}) == sim::FleetFigures{.speed = 4, .range = 9, .command = 6});
    ships[1].travel->speed = ships[0].travel->speed = 0;
    CHECK(sim::fleet_figures(ships, {true, true})->speed == 0);  // no drive: the navigator cannot help
}
