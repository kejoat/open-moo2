// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets list rules without game data: the restrictions, the sort buttons and the original's unstable sort
// (docs/re/planets-list.md "Which planets, in which order").
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <numeric>
#include <vector>

#include "openmoo2/sim/planets_list_view.hpp"
#include "openmoo2/sim/watcom_qsort.hpp"

using namespace openmoo2;

namespace {

// A planet, the order of a sorted list and a ship for the travel time column.
sim::PlanetsListPlanet planet(std::uint16_t number, std::uint8_t climate, std::int16_t minerals = 2,
                              std::int16_t max_pop = 4) {
    sim::PlanetsListPlanet p;
    p.planet = number;
    p.star = number / 3U;
    p.climate = climate;
    p.minerals = minerals;
    p.max_population = max_pop;
    p.food = 1;
    p.richness = 2;
    p.in_range = true;
    return p;
}

std::vector<std::size_t> order_of(const sim::PlanetsListOrder& list) {
    return list.order;
}

}  // namespace

TEST_CASE("watcom_qsort: sorts every size, distinct keys equal std::sort", "[sim][planets]") {
    for (std::size_t n = 0; n <= 130; ++n) {
        std::vector<int> v(n);
        for (std::size_t i = 0; i < n; ++i) {
            v[i] = static_cast<int>((i * 7919U + n * 31U) % 1009U);
        }
        std::vector<int> expected = v;
        std::sort(expected.begin(), expected.end(), std::greater<>());
        sim::watcom_qsort(v, [](int a, int b) { return b - a; });  // > 0: a goes behind b, so larger first
        // Equal values are interchangeable here, so the whole sequence equals the reference.
        CHECK(v == expected);
    }
}

TEST_CASE("watcom_qsort: records of four bytes keep the pivot in its place (a fleet of 20 ships, #247)",
          "[sim][planets]") {
    // Ship 2 has the smallest key, the others are equal; the first and the last place were read from the original.
    std::vector<int> order(20);
    std::iota(order.begin(), order.end(), 0);
    const auto key = [](int i) { return i == 2 ? -1 : 0; };
    sim::watcom_qsort(order, [&](int a, int b) { return key(b) - key(a); }, sim::QsortRecord::four_bytes);
    CHECK(order == std::vector<int>{0, 1, 19, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 2});
}

TEST_CASE("watcom_qsort: the order of equal keys is the original's (captured list of 25 planets)", "[sim][planets]") {
    // Keys (planet type) of the 25 listed planets in planet order, and the order the original's list showed after
    // sorting by climate (as indices into the input); verified against the running game 2026-12-15.
    const std::vector<int> keys{2, 2, 2, 0, 1, 2, 1, 1, 4, 2, 1, 3, 1, 6, 4, 0, 3, 1, 0, 0, 1, 6, 2, 0, 4};
    const std::vector<std::size_t> expected{13, 21, 14, 24, 8,  16, 11, 22, 5,  2,  9,  1, 0,
                                            12, 4,  6,  7,  10, 17, 20, 3,  18, 15, 23, 19};
    std::vector<std::size_t> order(keys.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    sim::watcom_qsort(order, [&](std::size_t a, std::size_t b) { return keys[b] - keys[a]; });
    CHECK(order == expected);
}

TEST_CASE("planets list: each restriction hides what it names", "[sim][planets]") {
    sim::PlanetsListPlanet p = planet(0, 3);
    sim::PlanetsFilters none{
        .no_enemy = false, .normal_gravity = false, .non_hostile = false, .mineral_rich = false, .in_range = false};
    CHECK(sim::planet_passes(p, none));

    sim::PlanetsFilters f = none;
    f.in_range = true;
    p.in_range = false;
    CHECK_FALSE(sim::planet_passes(p, f));
    p.in_range = true;
    CHECK(sim::planet_passes(p, f));

    f = none;
    f.no_enemy = true;
    p.enemy_present = true;
    CHECK_FALSE(sim::planet_passes(p, f));
    p.enemy_present = false;

    f = none;
    f.normal_gravity = true;
    p.gravity_penalty = 25;
    CHECK_FALSE(sim::planet_passes(p, f));
    p.gravity_penalty = 0;
    CHECK(sim::planet_passes(p, f));

    f = none;
    f.non_hostile = true;
    p.food = 0;
    CHECK_FALSE(sim::planet_passes(p, f));
    p.food = 1;

    f = none;
    f.mineral_rich = true;
    p.richness = 1;
    CHECK_FALSE(sim::planet_passes(p, f));
    p.richness = 2;
    CHECK(sim::planet_passes(p, f));
}

TEST_CASE("planets list: a restriction that keeps the count keeps the list as it is", "[sim][planets]") {
    sim::PlanetsListView view;
    view.planets = {planet(0, 1), planet(1, 5), planet(2, 3)};
    view.planets[1].in_range = false;
    sim::PlanetsListOrder list;
    sim::PlanetsFilters filters;  // in range on
    CHECK(list.refilter(view, filters, sim::PlanetsSort::climate));
    CHECK(order_of(list) == std::vector<std::size_t>{2, 0});  // climate 3 before 1

    // Switching on a restriction that hides nothing new: same count, same list, nothing replaced.
    filters.non_hostile = true;
    CHECK_FALSE(list.refilter(view, filters, sim::PlanetsSort::minerals));
    CHECK(order_of(list) == std::vector<std::size_t>{2, 0});

    // A restriction that changes the count rebuilds from the planet order and sorts by the sort button in force.
    filters.in_range = false;
    CHECK(list.refilter(view, filters, sim::PlanetsSort::climate));
    CHECK(order_of(list) == std::vector<std::size_t>{1, 2, 0});
}

TEST_CASE("planets list: the same count with other planets is a new list (#1318)", "[sim][planets]") {
    sim::PlanetsListView view;
    view.planets = {planet(0, 1), planet(1, 5), planet(2, 3)};
    view.planets[1].in_range = false;
    view.planets[0].richness = 0;
    sim::PlanetsListOrder list;
    sim::PlanetsFilters filters;
    REQUIRE(list.refilter(view, filters, sim::PlanetsSort::climate));
    REQUIRE(order_of(list) == std::vector<std::size_t>{2, 0});
    // A colony founded from the list brings planet 1 into range; the restriction to rich planets hides planet 0.
    view.planets[1].in_range = true;
    filters.mineral_rich = true;
    CHECK(list.refilter(view, filters, sim::PlanetsSort::climate));
    CHECK(order_of(list) == std::vector<std::size_t>{1, 2});
}

TEST_CASE("planets list: the sort buttons use climate, mineral value and population, largest first", "[sim][planets]") {
    sim::PlanetsListView view;
    view.planets = {planet(0, 1, 5, 9), planet(1, 7, 2, 3), planet(2, 4, 8, 6)};
    sim::PlanetsListOrder list;
    list.refilter(view, sim::PlanetsFilters{}, sim::PlanetsSort::climate);
    CHECK(order_of(list) == std::vector<std::size_t>{1, 2, 0});
    list.resort(view, sim::PlanetsSort::minerals);
    CHECK(order_of(list) == std::vector<std::size_t>{2, 0, 1});
    list.resort(view, sim::PlanetsSort::size);
    CHECK(order_of(list) == std::vector<std::size_t>{0, 2, 1});
}

namespace {

// A ship with kind, weight and travel times.
sim::PlanetsListShip ship(std::uint8_t kind, std::int16_t weight, std::vector<std::uint8_t> eta) {
    sim::PlanetsListShip s;
    s.kind = kind;
    s.weight = weight;
    s.blocked.assign(eta.size(), 0);
    s.eta = std::move(eta);
    return s;
}

}  // namespace

TEST_CASE("planets list: the nearest ship is the smallest trip time plus weight, first of equals", "[sim][planets]") {
    sim::PlanetsListView view;
    view.ships = {ship(1, 1000, {2, 255}),  // has a move order: weight 1000
                  ship(1, 0, {5, 255}),     // free, 5 turns to star 0
                  ship(4, 0, {1, 3}),       // an outpost ship
                  ship(1, 0, {5, 255})};    // same cost as the second: loses the tie
    CHECK(sim::nearest_ship(view, 1, 0) == 1);
    CHECK(sim::nearest_ship(view, 4, 0) == 2);
    CHECK(sim::nearest_ship(view, 1, 1) == -1);  // 255 = the planner refuses
    CHECK_FALSE(sim::star_reachable(view, 1, 1));
    CHECK(sim::star_reachable(view, 4, 1));
    CHECK(sim::nearest_ship(view, 1, 7) == -1);  // a star beyond the table
}

TEST_CASE("planets list: a black hole on the lane is reported only when no ship can go there", "[sim][planets]") {
    sim::PlanetsListView view;
    view.ships = {ship(1, 0, {255, 3})};
    view.ships[0].blocked = {1, 0};
    CHECK(sim::star_blocked_by_black_hole(view, 1, 0));
    CHECK_FALSE(sim::star_blocked_by_black_hole(view, 1, 1));  // reachable
    CHECK_FALSE(sim::star_blocked_by_black_hole(view, 4, 0));  // no outpost ship at all
}

TEST_CASE("planets list: the guard of a planet is the monster its row names", "[sim][planets]") {
    sim::PlanetsListView view;
    view.planets.resize(3);
    view.planets[0].star = 4;
    view.planets[0].planet = 10;
    view.planets[0].guarded = true;
    view.planets[0].colony_label = "Beast";
    view.planets[1].star = 4;
    view.planets[1].planet = 11;
    view.planets[1].colony_label = "Race";  // a colony of an empire: not a guard
    view.planets[2].star = 5;
    view.planets[2].planet = 12;
    CHECK(sim::planet_guard(view, 4, 10) == "Beast");
    CHECK(sim::planet_guard(view, 4, 11).empty());
    CHECK(sim::planet_guard(view, 5, 12).empty());
    CHECK(sim::planet_guard(view, 9, 9).empty());
}
