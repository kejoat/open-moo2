// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the galaxy map overlays (#170): own colonies per star, the scanner range, arrivals of own fleets.
#include "openmoo2/sim/map_overlay.hpp"

#include <catch2/catch_test_macros.hpp>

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
    const sim::GalaxyView view = sim::galaxy_view(g, 0);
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
