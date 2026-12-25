// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where an exploring ship flies to (#301, docs/design/scouts.md). No game data.
#include "openmoo2/sim/explore.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

// Six stars in a row, 10 apart; star 0 is explored.
sim::GalaxyView row() {
    sim::GalaxyView view;
    view.stars.resize(6);
    for (std::size_t i = 0; i < view.stars.size(); ++i) {
        view.stars[i].x = static_cast<std::uint16_t>(i * 10);
    }
    view.stars[0].explored = true;
    return view;
}

// The trip takes a turn per two stars, rounded up; star 5 is out of range.
std::optional<sim::MovePlan> plan(std::size_t star) {
    sim::MovePlan p;
    p.ok = star != 5;
    p.eta = static_cast<std::uint8_t>((star + 1) / 2);
    return p;
}

const std::vector<bool> kNone(6, false);

}  // namespace

TEST_CASE("explore: the nearest unexplored star that no one else takes", "[sim][explore]") {
    auto view = row();
    CHECK(sim::choose_explore_star(view, 0, kNone, kNone, plan).star == 1);  // same eta as star 2, but nearer
    std::vector<bool> taken = kNone;
    taken[1] = true;
    CHECK(sim::choose_explore_star(view, 0, kNone, taken, plan).star == 2);
    view.stars[2].explored = true;
    view.stars[3].spectral = sim::StarClass::black_hole;
    CHECK(sim::choose_explore_star(view, 0, kNone, taken, plan).star == 4);
    view.stars[4].explored = true;
    const auto none = sim::choose_explore_star(view, 0, kNone, taken, plan);
    CHECK_FALSE(none.star);  // star 5 is out of range
    CHECK(none.guarded == 0);
}

// The hyperspace flux refuses every trip for some turns.
TEST_CASE("explore: while nobody can travel the ship waits", "[sim][explore]") {
    auto view = row();
    const auto flux = [](std::size_t) { return std::optional{sim::MovePlan{.refused = true}}; };
    const auto choice = sim::choose_explore_star(view, 0, kNone, kNone, flux);
    CHECK_FALSE(choice.star);
    CHECK(choice.wait);
    CHECK_FALSE(sim::choose_explore_star(view, 0, kNone, kNone, plan).wait);
    for (sim::StarSight& star : view.stars) {
        star.explored = true;
    }
    CHECK_FALSE(sim::choose_explore_star(view, 0, kNone, kNone, flux).wait);  // nothing is left to wait for
}

TEST_CASE("explore: a dangerous star is left out and counted", "[sim][explore]") {
    auto view = row();
    std::vector<bool> danger = kNone;
    danger[1] = true;
    danger[5] = true;  // out of range: not counted
    const auto choice = sim::choose_explore_star(view, 0, danger, kNone, plan);
    CHECK(choice.star == 2);
    CHECK(choice.guarded == 1);
}

TEST_CASE("explore: danger is what the view shows: monsters and empires at war", "[sim][explore]") {
    auto view = row();
    view.fleets.resize(4);
    view.fleets[0] = {.owner = 9, .spot = sim::FleetSpot::star_primary, .star = 1};
    view.fleets[1] = {.owner = 2, .spot = sim::FleetSpot::star_primary, .star = 2};  // at war
    view.fleets[2] = {.owner = 3, .spot = sim::FleetSpot::star_primary, .star = 3};  // at peace
    view.fleets[3] = {.owner = 9, .spot = sim::FleetSpot::in_transit, .star = 4};
    view.stars[5].shares = {{.colour = 6}};
    sim::PerEmpire<bool> owners{};
    sim::PerEmpire<bool> colours{};
    owners[2] = true;
    colours[6] = true;
    const std::vector<bool> danger = sim::known_danger(view, owners, colours);
    CHECK(danger == std::vector<bool>{false, true, true, false, false, true});
}
