// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a player sees of the galaxy (sim/player_view.hpp, docs/re/galaxy-map.md) on hand-made states.
#include "openmoo2/sim/player_view.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

using namespace openmoo2;

TEST_CASE("player view: every star and nebula, in table order", "[sim][view]") {
    sim::GameState g;
    g.galaxy.width = 506;
    g.galaxy.height = 400;
    g.galaxy.stars.push_back({.name = "Sol", .x = 10, .y = 20, .size = 1, .spectral = sim::StarClass::yellow});
    g.galaxy.stars.push_back({.name = "Hole", .x = 30, .y = 40, .size = 0, .spectral = sim::StarClass::black_hole});
    g.galaxy.nebulae.push_back({.x = 5, .y = 6, .kind = 11});
    const sim::GalaxyView v = sim::galaxy_view(g, 3, {});
    CHECK(v.viewer == 3);
    CHECK(v.width == 506);
    REQUIRE(v.stars.size() == 2);
    CHECK(v.stars[0].x == 10);
    CHECK(v.stars[0].spectral == sim::StarClass::yellow);
    CHECK(v.stars[1].spectral == sim::StarClass::black_hole);
    REQUIRE(v.nebulae.size() == 1);
    CHECK(v.nebulae[0].kind == 11);
}

TEST_CASE("player view: a star name needs an explored star or a colony of a known empire", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b001}, {.colour = 6, .known = 0b010}, {.colour = 2, .known = 0b100}};
    // Colonies per empire; the owner byte of the save is given too (the original ignores it).
    const auto star = [&](std::string name, std::uint8_t owner, std::uint8_t explored,
                          sim::PerEmpire<std::uint8_t> colonies) {
        g.galaxy.stars.push_back(
            {.name = std::move(name), .owner = owner, .explored_by = explored, .colonies = colonies});
    };
    star("a", 0, 0b001, {1});             // own colony: owner colour
    star("b", 1, 0, {0, 1});              // colony of an empire we have not met, unexplored: hidden
    star("c", 1, 0b001, {0, 1});          // the same, explored: plain
    star("d", sim::kNoOwner, 0b001, {});  // explored, nobody's: plain
    star("e", sim::kNoOwner, 0b110, {});  // explored by others only: hidden
    star("f", 2, 0, {});                  // owner byte without a colony, unexplored: hidden
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    CHECK(v.stars[0].name_tone == sim::NameTone::owner);
    CHECK(v.stars[0].owner_colour == 4);
    CHECK(v.stars[0].name == "a");
    CHECK(v.stars[1].name_tone == sim::NameTone::hidden);
    CHECK(v.stars[2].name_tone == sim::NameTone::plain);
    CHECK(v.stars[3].name_tone == sim::NameTone::plain);
    CHECK(v.stars[4].name_tone == sim::NameTone::hidden);
    CHECK(v.stars[5].name_tone == sim::NameTone::hidden);
    // an empire that has met empire 1 sees its colony in its colour
    g.empires[0].known = 0b011;
    CHECK(sim::galaxy_view(g, 0, {}).stars[1].name_tone == sim::NameTone::owner);
    CHECK(sim::galaxy_view(g, 0, {}).stars[1].owner_colour == 6);
}

// #1780: Classic behind the windows of a turn.
TEST_CASE("player view: a held map keeps the noted owners and foreign fleets", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b0111}, {.colour = 6, .known = 0b0010}, {.colour = 2, .known = 0b0100}};
    const auto star = [&](std::uint8_t explored, sim::PerEmpire<std::uint8_t> colonies) {
        g.galaxy.stars.push_back({.name = "s",
                                  .x = static_cast<std::uint16_t>(10 * g.galaxy.stars.size()),
                                  .explored_by = explored,
                                  .colonies = colonies});
    };
    star(0b001, {0, 1});     // 0: noted without an owner, explored: plain
    star(0, {0, 1});         // 1: the same, not explored: no name
    star(0, {0, 1, 1});      // 2: noted for empire 2, two empires there: his tone and both shares
    star(0b001, {0, 1, 1});  // 3: noted without an owner, two empires there: plain, no shares
    star(0b001, {0, 0, 0});  // 4: noted for empire 1, whose colony is gone: plain
    star(0, {1});            // 5: noted for the viewer
    auto held = std::make_shared<sim::HeldMap>();
    held->owners = {sim::kNoOwner, sim::kNoOwner, 2, sim::kNoOwner, 1, 0};
    sim::ViewOptions options;
    options.held = held;
    using sim::NameTone;
    sim::GalaxyView v = sim::galaxy_view(g, 0, options);
    CHECK(v.stars[0].name_tone == NameTone::plain);
    CHECK(v.stars[1].name_tone == NameTone::hidden);
    CHECK(v.stars[2].name_tone == NameTone::owner);
    CHECK(v.stars[2].owner_colour == 2);
    CHECK(v.stars[2].shares.size() == 2);
    CHECK(v.stars[3].name_tone == NameTone::plain);
    CHECK(v.stars[3].shares.empty());
    CHECK(v.stars[4].name_tone == NameTone::plain);
    CHECK(v.stars[5].name_tone == NameTone::owner);
    CHECK(v.stars[5].owner_colour == 4);
    CHECK(sim::galaxy_view(g, 0, {}).stars[1].name_tone == NameTone::owner);  // without it: as it is
    // A contact that was lost in the turn counts at once.
    g.empires[0].known = 0b0001;
    v = sim::galaxy_view(g, 0, options);
    CHECK(v.stars[2].name_tone == NameTone::hidden);
    // Who has come to know the whole galaxy sees the names he did not have in brackets, in the plain colour.
    g.empires[0].galactic_lore = true;
    v = sim::galaxy_view(g, 0, options);
    CHECK(v.stars[1].name_tone == NameTone::plain);
    CHECK(v.stars[1].foreign_unexplored);
    CHECK(v.stars[0].name_tone == NameTone::plain);  // the colour of one empire waits ...
    CHECK(v.stars[0].shares.empty());
    CHECK(v.stars[3].shares.size() == 2);  // ... those of several do not (seen in the original)

    // Ships of others: only those noted, by their slot; the viewer's own always.
    const auto ship = [](std::uint8_t owner, std::uint16_t at, std::uint16_t slot) {
        sim::Ship s{.owner = owner, .star_or_trip = at, .x = static_cast<std::uint16_t>(10 * at)};
        s.slot = slot;
        return s;
    };
    g.ships = {ship(0, 5, 3), ship(1, 5, 7), ship(2, 5, 9)};
    CHECK(sim::galaxy_view(g, 0, options).fleets.size() == 3);  // nothing noted about ships
    held->ships = std::vector<std::uint16_t>{9};
    v = sim::galaxy_view(g, 0, options);
    REQUIRE(v.fleets.size() == 2);
    CHECK(v.fleets[0].owner == 0);
    CHECK(v.fleets[1].owner == 2);
}

// #91: the original recomputes a star's owner for the viewer before drawing, so an unset owner byte (255) does not
// hide the name of a colonised star.
TEST_CASE("player view: the star owner is derived from the colonies, not read from the owner byte", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b0111}, {.colour = 6, .known = 0b0010}, {.colour = 2, .known = 0b0100}};
    const auto star = [&](std::uint8_t owner, sim::PerEmpire<std::uint8_t> colonies) {
        g.galaxy.stars.push_back({.name = "s", .owner = owner, .colonies = colonies});
    };
    star(sim::kNoOwner, {0, 1});        // 0: unset byte, colony of a met empire: its colour
    star(sim::kNoOwner, {0, 0, 1});     // 1: the same with another empire
    star(0, {0, 1, 2});                 // 2: the most colonies win, whatever the saved byte says
    star(2, {0, 2, 2});                 // 3: a tie goes to the lower empire number
    star(2, {1, 3, 3});                 // 4: the viewer's own colony wins over larger foreign ones
    star(1, {0, 0, 0});                 // 5: owner byte without a colony: hidden
    star(sim::kNoOwner, {0, 0, 0, 5});  // 6: colony of an empire index without a record: hidden
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    const auto colour_of = [&](std::size_t i) { return v.stars[i].name_tone == sim::NameTone::owner; };
    CHECK(colour_of(0));
    CHECK(v.stars[0].owner_colour == 6);
    CHECK(colour_of(1));
    CHECK(v.stars[1].owner_colour == 2);
    CHECK(v.stars[2].owner_colour == 2);  // empire 2 has two colonies, empire 1 one
    CHECK(v.stars[3].owner_colour == 6);  // empires 1 and 2 tie: empire 1
    CHECK(v.stars[4].owner_colour == 4);
    CHECK(v.stars[5].name_tone == sim::NameTone::hidden);
    CHECK(v.stars[6].name_tone == sim::NameTone::hidden);
    // an empire the viewer has not met does not count: empire 1's colonies are ignored when the viewer knows only 2
    g.empires[0].known = 0b0101;
    CHECK(sim::galaxy_view(g, 0, {}).stars[2].owner_colour == 2);
    CHECK(sim::galaxy_view(g, 0, {}).stars[0].name_tone == sim::NameTone::hidden);
}

// #286: a hired officer with the lore skill (player +0xE75) lets the viewer see every star as the "sees everything"
// byte does: the names of unexplored stars show, in brackets. The map under the boxes of the battle step needs it.
TEST_CASE("player view: a lore officer shows the names of unexplored stars like the all-seeing byte", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b001}, {.colour = 6, .known = 0b010}};
    g.galaxy.stars.push_back({.name = "a", .colonies = {1}});
    g.galaxy.stars.push_back({.name = "b"});
    g.galaxy.stars.push_back({.name = "c", .colonies = {0, 1}});
    CHECK(sim::galaxy_view(g, 0, {}).stars[1].name_tone == sim::NameTone::hidden);
    g.empires[0].galactic_lore = true;
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    CHECK(v.stars[0].name_tone == sim::NameTone::owner);
    CHECK(v.stars[1].name_tone == sim::NameTone::plain);
    CHECK(v.stars[1].foreign_unexplored);
    // The owners show as well, met or not (seen in the original, 2026-12-24).
    CHECK(v.stars[2].name_tone == sim::NameTone::owner);
    CHECK(v.stars[2].owner_colour == 6);
    CHECK(v.stars[2].foreign_unexplored);
    CHECK_FALSE(v.stars[0].foreign_unexplored);
    g.galaxy.stars[2].explored_by = 0b001;
    const sim::GalaxyView known = sim::galaxy_view(g, 0, {});
    CHECK(known.stars[2].name_tone == sim::NameTone::owner);
    CHECK_FALSE(known.stars[2].foreign_unexplored);
}

// ---- Fleets (#108; docs/re/galaxy-map.md "Fleets") ----
namespace {

// A ship standing at a star.
sim::Ship ship_at_star(std::uint8_t owner, std::uint16_t star, std::uint16_t x, std::uint16_t y) {
    return {.owner = owner, .mode = 0, .star_or_trip = star, .x = x, .y = y};
}

// Three empires with a few ships.
sim::GameState fleet_state() {
    sim::GameState g;
    g.empires = {{.colour = 3, .known = 0b11}, {.colour = 5, .known = 0b11}, {.colour = 1, .known = 0b111}};
    g.empires[0].scanner_state = {1, 1, 1};
    for (std::uint16_t i = 0; i < 4; ++i) {
        g.galaxy.stars.push_back({.x = static_cast<std::uint16_t>(100 * i), .y = 50, .size = 1});
    }
    return g;
}

}  // namespace

TEST_CASE("fleets: ships with the same state, position and owner form one fleet, in table order",
          "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.ships = {ship_at_star(0, 1, 100, 50), ship_at_star(0, 2, 200, 50), ship_at_star(0, 1, 100, 50)};
    g.ships.push_back({.owner = 0, .mode = 2, .star_or_trip = 1002, .x = 100, .y = 50});  // ordered from star 1
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    REQUIRE(v.fleets.size() == 3);
    CHECK(v.fleets[0].star == 1);
    CHECK(v.fleets[0].ships == 2);
    CHECK(v.fleets[0].picture == 3);  // the empire's colour
    CHECK(v.fleets[0].spot == sim::FleetSpot::star_primary);
    CHECK(v.fleets[1].star == 2);
    CHECK(v.fleets[2].spot == sim::FleetSpot::star_ordered);  // 1000 + destination, at the star it leaves
    CHECK(v.fleets[2].star == 1);
}

TEST_CASE("fleets: icon slots at a star and the viewer's fleet taking the primary slot", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.empires[0].all_seeing = true;
    g.ships = {ship_at_star(1, 0, 0, 50), ship_at_star(2, 0, 0, 50), ship_at_star(1, 3, 300, 50)};
    g.ships.push_back(ship_at_star(2, 0, 0, 50));  // same fleet as the second ship
    g.ships.push_back({.owner = 9, .mode = 0, .star_or_trip = 0, .x = 0, .y = 50});
    g.ships.push_back(ship_at_star(0, 0, 0, 50));  // the viewer's fleet comes last
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    REQUIRE(v.fleets.size() == 5);
    // empire 1 arrived first and held the primary slot; the viewer displaces it, which then takes the slot the
    // counter has reached (the second foreign fleet is slot 2, the third and every later one slot 3)
    CHECK(v.fleets[0].owner == 1);
    CHECK(v.fleets[0].spot == sim::FleetSpot::star_third);  // demoted when the viewer's fleet came: counter was 3
    CHECK(v.fleets[1].owner == 2);
    CHECK(v.fleets[1].spot == sim::FleetSpot::star_second);
    CHECK(v.fleets[2].spot == sim::FleetSpot::star_primary);  // star 3, alone
    CHECK(v.fleets[3].owner == 9);
    CHECK(v.fleets[3].picture == 9);  // monsters: the owner number itself
    CHECK(v.fleets[3].spot == sim::FleetSpot::star_third);
    CHECK(v.fleets[4].owner == 0);
    CHECK(v.fleets[4].spot == sim::FleetSpot::star_primary);
}

TEST_CASE("fleets: a foreign ship in transit is seen within the scan range, a larger hull sees further",
          "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.colonies.push_back({.owner = 0, .star = 0});  // range 2 parsecs from (0, 50)
    const auto transit = [](std::uint16_t x, std::uint8_t hull) {
        return sim::Ship{.owner = 1, .mode = 1, .star_or_trip = 502, .x = x, .y = 50, .hull = hull};
    };
    g.ships = {transit(60, 0), transit(61, 0), transit(61, 1), transit(90, 1), transit(91, 1)};
    // 60 units = 2 parsecs: 2 - 2 = 0 >= stealth 0; 61 = 3 parsecs: -1; hull 1 in transit: stealth -1; 90: 3, 91: 4
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    REQUIRE(v.fleets.size() == 3);
    CHECK(v.fleets[0].x == 60);
    CHECK(v.fleets[1].x == 61);  // the hull 1 ship; the hull 0 ship at 61 is hidden
    CHECK(v.fleets[1].ships == 1);
    CHECK(v.fleets[2].x == 90);
    // the best scanner tech and a range building of the colony reach further
    g.empires[0].scanner_state = {3, 1, 1};                // range 4
    g.colonies[0].range_bonus = 2;                         // 6
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 4);  // the two ships at 61 are one fleet
}

TEST_CASE("fleets: a ship of the viewer scans too, a working scanner special adds 2", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    sim::Ship own{.owner = 0, .mode = 1, .star_or_trip = 501, .x = 0, .y = 50};
    sim::Ship far_foreign{.owner = 1, .mode = 1, .star_or_trip = 502, .x = 150, .y = 50};  // 5 parsecs away
    g.ships = {own, far_foreign};
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);  // range 2: hidden
    g.ships[0].specials[0] = 1U << 5;
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);  // 2 + 2 - 5 = -1 < 0: still hidden
    g.ships[1].x = 120;                                    // 4 parsecs: 4 - 4 = 0
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 2);
    g.ships[0].damaged[0] = 1U << 5;  // a damaged special does not count
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);
    g.ships[1].x = 0;  // on the same spot: always seen
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 2);
}

TEST_CASE("fleets: racial stealth, damaged cloaking bits and monsters hide ships", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.colonies.push_back({.owner = 0, .star = 0});
    g.ships = {ship_at_star(1, 0, 0, 50)};
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);  // on the colony's spot: scan value 1000
    g.ships = {sim::Ship{.owner = 1, .mode = 1, .star_or_trip = 501, .x = 30, .y = 50}};
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);
    g.empires[1].racial_stealth = true;  // 500 > 1
    CHECK(sim::galaxy_view(g, 0, {}).fleets.empty());
    g.empires[1].racial_stealth = false;
    for (const unsigned bit : {6U, 23U, 31U}) {
        g.ships[0].damaged = {};
        g.ships[0].damaged[bit / 8] = static_cast<std::uint8_t>(1U << (bit % 8));
        CHECK(sim::galaxy_view(g, 0, {})
                  .fleets.empty());  // 1.31 reads the damaged bits (the 1.40b23 fix tests the installed)
    }
    g.ships[0].damaged = {};
    g.ships[0].specials[0] = 1U << 6;  // installed but not damaged: no effect
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);
    // the viewer that sees everything also sees what stealth hides
    g.ships[0].damaged[0] = 1U << 6;
    g.empires[0].all_seeing = true;
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);
    g.empires[0].all_seeing = false;

    // opt.view.cloaked_ships_stay_hidden: a device that works hides the ship, a broken one no more (#1153); off keeps
    // 1.31, where it is the other way round
    g.ships[0].damaged = {};
    for (const unsigned bit : {6U, 23U, 31U}) {
        g.ships[0].specials = {};
        g.ships[0].specials[bit / 8] = static_cast<std::uint8_t>(1U << (bit % 8));
        CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 1);
        CHECK(sim::galaxy_view(g, 0, sim::ViewOptions{}).fleets.size() == 1);
        const auto hides = sim::view_options_from({"opt.view.cloaked_ships_stay_hidden"});
        CHECK(sim::galaxy_view(g, 0, hides).fleets.empty());
        g.ships[0].damaged = g.ships[0].specials;
        CHECK(sim::galaxy_view(g, 0, {}).fleets.empty());
        CHECK(sim::galaxy_view(g, 0, hides).fleets.size() == 1);
        // Another device that still works hides it all the same.
        const unsigned other = bit == 6U ? 23U : 6U;
        g.ships[0].specials[other / 8] = static_cast<std::uint8_t>(1U << (other % 8));
        CHECK(sim::galaxy_view(g, 0, hides).fleets.empty());
        g.ships[0].damaged = {};
    }
    CHECK_FALSE(sim::view_options_from({"fix.popup.colony_ship_count"}).cloaked_ships_stay_hidden);
    g.ships[0].specials = {};
    g.ships[0].specials[0] = 1U << 6;  // keep the earlier setup for the monster checks below

    // monsters (owner 9 and up) that stand still are seen only at a star the viewer has explored
    g.ships = {sim::Ship{.owner = 14, .mode = 0, .star_or_trip = 2, .x = 200, .y = 50},
               sim::Ship{.owner = 14, .mode = 1, .star_or_trip = 503, .x = 30, .y = 50}};
    g.colonies[0].range_bonus = 6;
    CHECK(sim::galaxy_view(g, 0, {}).fleets.empty());
    g.galaxy.stars[2].explored_by = 1;
    REQUIRE(sim::galaxy_view(g, 0, {}).fleets.size() == 1);
    CHECK(sim::galaxy_view(g, 0, {}).fleets[0].star == 2);  // the moving monster stays hidden
    g.ships[1].parsecs = 1;                                 // one that can move is on the stealth path: in range, seen
    CHECK(sim::galaxy_view(g, 0, {}).fleets.size() == 2);
}

TEST_CASE("fleets: movement line and eta of own and foreign fleets (#113)", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.empires[0].all_seeing = true;
    g.ships = {
        {.owner = 0, .mode = 1, .star_or_trip = 502, .x = 120, .y = 60, .trip_turns_left = 4},  // own, in transit
        {.owner = 0, .mode = 2, .star_or_trip = 1003, .x = 100, .y = 50},                       // own, ordered
        {.owner = 2, .mode = 1, .star_or_trip = 501, .x = 130, .y = 70, .trip_turns_left = 2},  // foreign, in transit
        {.owner = 3, .mode = 1, .star_or_trip = 500, .x = 150, .y = 70, .trip_turns_left = 1},  // foreign, in transit
        {.owner = 4, .mode = 0, .star_or_trip = 0, .x = 0, .y = 50},                            // in orbit: no line
    };
    g.colonies = {{.owner = 0, .star = 1}, {.owner = 5, .star = 0, .outpost = true}};
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    REQUIRE(v.fleets.size() == 5);
    // The list is sorted by slot (transit first), so look the fleets up by owner; the ordered fleet of the viewer is
    // the one that is not in transit.
    const auto of = [&](std::uint8_t owner, bool in_transit) -> const sim::FleetSight& {
        const auto it = std::find_if(v.fleets.begin(), v.fleets.end(), [&](const sim::FleetSight& f) {
            return f.owner == owner && (f.spot == sim::FleetSpot::in_transit) == in_transit;
        });
        REQUIRE(it != v.fleets.end());
        return *it;
    };
    CHECK(of(0, true).line_to == 2);
    CHECK(of(0, true).eta == 4);
    CHECK(of(0, false).line_to == 3);
    CHECK(of(0, false).eta == -1);    // ordered, not yet moving: no text
    CHECK(of(2, true).line_to == 1);  // foreign, the viewer has a colony at the destination
    CHECK(of(2, true).eta == 2);
    CHECK(of(3, true).line_to == 0);  // foreign, an outpost at the destination
    CHECK(of(4, false).line_to == sim::kNoStar);
}

// The original draws the line of a foreign fleet to an outpost of anybody (#1615).
TEST_CASE("fleets: in the Remake no line tells of an outpost the viewer cannot know", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.colonies = {{.owner = 0, .star = 1}, {.owner = 5, .star = 0, .outpost = true}};
    // Beside the viewer's colony, so that he sees it.
    g.ships = {{.owner = 2,
                .mode = 1,
                .star_or_trip = 500,
                .x = g.galaxy.stars[1].x,
                .y = g.galaxy.stars[1].y,
                .trip_turns_left = 1}};
    g.empires[0].all_seeing = false;
    g.empires[0].known = 0b000001;
    g.galaxy.stars[0].explored_by = 0;
    const auto line = [&g](bool hidden) {
        const sim::GalaxyView v = sim::galaxy_view(g, 0, {.unmet_hidden = hidden});
        REQUIRE(v.fleets.size() == 1);
        return v.fleets.front().line_to;
    };
    CHECK(line(false) == 0);  // Classic: as the original
    CHECK(line(true) == sim::kNoStar);
    g.galaxy.stars[0].explored_by = 1;  // he has been there
    CHECK(line(true) == 0);
    g.galaxy.stars[0].explored_by = 0;
    g.empires[0].known = 0b100001;  // he has met its owner
    CHECK(line(true) == 0);
    g.empires[0].known = 0b000001;
    g.colonies[1].owner = 0;  // his own
    CHECK(line(true) == 0);
}

// Wormhole lines (docs/re/galaxy-map.md "Wormhole lines", #222): a star shows its wormhole when the viewer has explored
// that star or sees everything.
TEST_CASE("player view: a wormhole line needs an explored end, the lore flag or the all-seeing flag", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b001}};
    g.galaxy.stars.push_back({.name = "a", .explored_by = 0b001, .wormhole = 2});
    g.galaxy.stars.push_back({.name = "b", .explored_by = 0, .wormhole = 3});
    g.galaxy.stars.push_back({.name = "c", .explored_by = 0, .wormhole = 0});
    g.galaxy.stars.push_back({.name = "d", .explored_by = 0b001, .wormhole = 0xFF});  // no wormhole
    g.galaxy.stars.push_back({.name = "e", .explored_by = 0b001, .wormhole = 200});   // partner outside the table
    sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    CHECK(v.stars[0].wormhole_to == 2);
    CHECK(v.stars[1].wormhole_to == sim::kNoStar);  // not explored: the other end's own line is not drawn either
    CHECK(v.stars[2].wormhole_to == sim::kNoStar);
    CHECK(v.stars[3].wormhole_to == sim::kNoStar);
    CHECK(v.stars[4].wormhole_to == sim::kNoStar);
    g.empires[0].galactic_lore = true;
    v = sim::galaxy_view(g, 0, {});
    CHECK(v.stars[1].wormhole_to == 3);
    CHECK(v.stars[2].wormhole_to == 0);
    g.empires[0].galactic_lore = false;
    g.empires[0].all_seeing = true;
    CHECK(sim::galaxy_view(g, 0, {}).stars[2].wormhole_to == 0);
}

// #222: a foreign fleet's course is known to the view whether or not its line is drawn (the selected fleet shows it).
TEST_CASE("fleets: the course of a foreign fleet is kept although its line is hidden (#222)", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.empires[0].all_seeing = true;
    g.ships = {{.owner = 2, .mode = 1, .star_or_trip = 501, .x = 130, .y = 70, .trip_turns_left = 2}};
    const sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    REQUIRE(v.fleets.size() == 1);
    CHECK(v.fleets[0].line_to == sim::kNoStar);  // no colony of the viewer and no outpost at the destination
    CHECK(v.fleets[0].route_to == 1);
    CHECK(v.fleets[0].route_eta == 2);
    CHECK_FALSE(v.fleets[0].selected);
}

// #130: the original's icon list is sorted by slot with an unstable sort; this is the order it produced for 19 icons
// (ids = ship numbers) in a capture with a crowded home star.
TEST_CASE("fleets: the icon list is sorted like the original's sort (#130)", "[sim][view][fleets]") {
    const std::pair<std::uint8_t, sim::FleetSpot> input[] = {
        {6, sim::FleetSpot::star_second},  {9, sim::FleetSpot::star_primary},  {12, sim::FleetSpot::star_second},
        {22, sim::FleetSpot::star_second}, {23, sim::FleetSpot::star_third},   {24, sim::FleetSpot::star_third},
        {25, sim::FleetSpot::star_third},  {26, sim::FleetSpot::star_third},   {27, sim::FleetSpot::star_third},
        {28, sim::FleetSpot::star_third},  {29, sim::FleetSpot::star_third},   {30, sim::FleetSpot::star_third},
        {31, sim::FleetSpot::star_third},  {34, sim::FleetSpot::star_primary}, {35, sim::FleetSpot::star_primary},
        {37, sim::FleetSpot::in_transit},  {38, sim::FleetSpot::in_transit},   {40, sim::FleetSpot::in_transit},
        {41, sim::FleetSpot::in_transit}};
    std::vector<sim::FleetSight> v;
    for (const auto& [id, spot] : input) {
        v.push_back({.owner = id, .spot = spot});
    }
    sim::sort_icons(v);
    const std::vector<int> expected = {37, 38, 41, 40, 26, 27, 29, 30, 31, 28, 23, 24, 25, 22, 6, 12, 35, 34, 9};
    REQUIRE(v.size() == expected.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        CHECK(v[i].owner == expected[i]);
    }
}

TEST_CASE("system strip: fleets orbiting the star, sorted by icon slot when a fleet is travelling",
          "[sim][view][fleets]") {
    sim::GalaxyView galaxy;
    const auto fleet = [](std::uint8_t owner, sim::FleetSpot spot, std::uint16_t star) {
        return sim::FleetSight{.owner = owner, .picture = owner, .spot = spot, .star = star};
    };
    galaxy.fleets = {fleet(1, sim::FleetSpot::star_primary, 7), fleet(2, sim::FleetSpot::star_second, 7),
                     fleet(3, sim::FleetSpot::star_ordered, 7), fleet(4, sim::FleetSpot::star_primary, 8),
                     fleet(5, sim::FleetSpot::star_primary, 7)};
    sim::StarSystemView view;
    view.star = 7;
    sim::fill_system_fleets(view, galaxy);
    REQUIRE(view.fleets.size() == 3);  // ordered and other-star fleets are not in the strip
    CHECK(view.fleets[0].owner == 1);
    CHECK(view.fleets[1].owner == 2);
    CHECK(view.fleets[2].owner == 5);
    galaxy.fleets.push_back(fleet(6, sim::FleetSpot::in_transit, sim::kNoStar));
    sim::fill_system_fleets(view, galaxy);  // a travelling fleet sorts the list by slot, highest first
    REQUIRE(view.fleets.size() == 3);
    CHECK(view.fleets[0].owner == 2);
    CHECK(view.fleets[1].owner == 1);
    CHECK(view.fleets[2].owner == 5);
}

TEST_CASE("player view: a fleet is found again by one of its ships after the view was rebuilt (#222)", "[sim]") {
    sim::GalaxyView before;
    before.fleets.resize(2);
    before.fleets[0].members = {3};
    before.fleets[1].members = {5, 7};
    sim::GalaxyView after;  // ship 7 was sent away and forms a fleet of its own in front of the others
    after.fleets.resize(3);
    after.fleets[0].members = {7};
    after.fleets[1].members = {3};
    after.fleets[2].members = {5};
    CHECK(sim::fleet_of_ship(before, 5) == std::optional<std::size_t>{1});
    CHECK(sim::fleet_of_ship(after, 5) == std::optional<std::size_t>{2});
    CHECK_FALSE(sim::fleet_of_ship(after, 9));
}

// The original counts the colonies of everybody for the small letters of a star with outposts alone (#1614).
TEST_CASE("player view: in the Remake the letters of a name tell of no empire the viewer has not met", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b011}, {.colour = 6, .known = 0b001}, {.colour = 2}};
    const auto small = [&g](bool hidden) {
        return sim::galaxy_view(g, 0, {.unmet_hidden = hidden}).stars.front().outposts_only;
    };
    // An outpost of an empire he knows, and a colony of one nobody has met.
    g.galaxy.stars = {{.name = "Aa", .colonies = {0, 1}, .outposts_only = true, .outposts = {0, 1}}};
    CHECK(small(false));
    CHECK(small(true));
    g.galaxy.stars.front().colonies[2] = 1;
    g.galaxy.stars.front().outposts_only = false;
    CHECK_FALSE(small(false));  // Classic: as the original
    CHECK(small(true));
    g.galaxy.stars.front().explored_by = 1;  // the window of a star he has explored shows him the colony
    CHECK_FALSE(small(true));
    // Only an outpost of the unmet one: nothing is told either, unless he has been there.
    g.galaxy.stars.front() = {.name = "Aa", .colonies = {0, 0, 1}, .outposts_only = true, .outposts = {0, 0, 1}};
    CHECK(small(false));
    CHECK_FALSE(small(true));
    g.galaxy.stars.front().explored_by = 1;
    CHECK(small(true));
    g.galaxy.stars.front().explored_by = 0;
    // Who sees everything knows of it.
    g.empires[0].all_seeing = true;
    CHECK(small(true));
}

TEST_CASE("player view: names of outposts, of shared, promised and foreign stars, gates (#254)", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b011}, {.colour = 6, .known = 0b010}, {.colour = 2, .known = 0b100}};
    g.galaxy.stars.push_back({.name = "Aa", .explored_by = 1, .colonies = {1}, .outposts_only = true});
    g.galaxy.stars.push_back({.name = "Bb", .explored_by = 1, .colonies = {1, 2, 1}});
    g.galaxy.stars.push_back({.name = "Cc", .explored_by = 2, .colonies = {0, 1}});
    g.galaxy.stars.push_back({.name = "Dd", .explored_by = 2});
    g.galaxy.stars[1].promised_to[0] = 2;
    g.galaxy.stars[1].gate_first_empires = 0b001;
    g.galaxy.stars[1].gate_second_empires = 0b010;
    g.galaxy.stars[3].gate_first_empires = 0b001;

    sim::GalaxyView v = sim::galaxy_view(g, 0, {});
    CHECK(v.stars[0].outposts_only);
    CHECK(v.stars[0].shares.empty());  // one empire only
    CHECK(v.stars[0].promised_to_colour == 0xFF);
    REQUIRE(v.stars[1].shares.size() == 2);  // the third empire is not known
    CHECK(v.stars[1].shares[0].colour == 4);
    CHECK(v.stars[1].shares[1].colour == 6);
    CHECK(v.stars[1].shares[1].colonies == 2);
    CHECK(v.stars[1].promised_to_colour == 2);
    CHECK(v.stars[1].gate_first);
    CHECK_FALSE(v.stars[1].gate_second);  // another empire's
    CHECK_FALSE(v.stars[2].foreign_unexplored);
    CHECK(v.stars[3].name_tone == sim::NameTone::hidden);
    CHECK_FALSE(v.stars[3].gate_first);  // never explored

    g.empires[0].all_seeing = true;
    v = sim::galaxy_view(g, 0, {});
    CHECK(v.stars[1].shares.size() == 3);
    CHECK_FALSE(v.stars[1].foreign_unexplored);
    CHECK(v.stars[2].foreign_unexplored);
    CHECK(v.stars[3].foreign_unexplored);
    CHECK(v.stars[3].name_tone == sim::NameTone::plain);
}

TEST_CASE("fleets: only the original counts ships the viewer does not see (#845)", "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    g.colonies.push_back({.owner = 0, .star = 0});
    sim::Ship seen{.owner = 1, .mode = 1, .star_or_trip = 501, .x = 30, .y = 50};
    sim::Ship hidden = seen;
    hidden.hull = 2;
    hidden.damaged[0] = 1U << 6;
    g.ships = {seen, hidden, hidden};
    const sim::GalaxyView original = sim::galaxy_view(g, 0, {});
    REQUIRE(original.fleets.size() == 1);
    CHECK(original.fleets[0].ships == 1);
    CHECK(original.fleets[0].counts.by_hull[0] == 1);
    CHECK(original.fleets[0].counts.by_hull[2] == 2);
    const sim::GalaxyView fixed = sim::galaxy_view(g, 0, sim::view_options_from({"fix.ui.hidden_ship_counts"}));
    REQUIRE(fixed.fleets.size() == 1);
    CHECK(fixed.fleets[0].counts.by_hull[0] == 1);
    CHECK(fixed.fleets[0].counts.by_hull[2] == 0);
}

TEST_CASE("fleets: ships with orders count at their star, own ones and foreign ones that are seen (#845)",
          "[sim][view][fleets]") {
    sim::GameState g = fleet_state();
    const auto ship = [](std::uint8_t owner, std::uint16_t star, bool ordered, bool hidden = false) {
        // A ship with orders stands at its star until the turn ends; its number is the goal's.
        sim::Ship s = ship_at_star(owner, ordered ? static_cast<std::uint16_t>(1000 + star + 1) : star,
                                   static_cast<std::uint16_t>(100 * star), 50);
        s.hull = 1;
        if (hidden) {
            s.damaged[0] = 1U << 6;
        }
        return s;
    };
    // Five own destroyers at star 0, two with orders; one step beside the range, at star 1, three foreign ones, one
    // with orders and one of the other two not seen.
    g.colonies.push_back({.owner = 0, .star = 0});
    g.colonies.back().range_bonus = 6;
    g.ships = {ship(0, 0, false), ship(0, 0, false), ship(0, 0, false),       ship(0, 0, true),
               ship(0, 0, true),  ship(1, 1, false), ship(1, 1, false, true), ship(1, 1, true)};
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        const auto options = sim::view_options_from(fixed ? std::vector<std::string>{"fix.ui.hidden_ship_counts"}
                                                          : std::vector<std::string>{});
        const sim::GalaxyView v = sim::galaxy_view(g, 0, options);
        int own = 0;
        int foreign = 0;
        for (const sim::FleetSight& f : v.fleets) {
            CHECK(f.counts.by_hull[1] == (f.owner == 0 ? 5 : fixed ? 2 : 3));
            ++(f.owner == 0 ? own : foreign);
        }
        CHECK(own == 2);  // two icons, each tells of all five
        CHECK(foreign == 2);
        g.empires[0].all_seeing = true;  // who sees all counts all
        for (const sim::FleetSight& f : sim::galaxy_view(g, 0, options).fleets) {
            CHECK(f.counts.by_hull[1] == (f.owner == 0 ? 5 : 3));
        }
        g.empires[0].all_seeing = false;
    }
}
