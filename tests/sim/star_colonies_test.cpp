// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The figures behind the second group of overlays (#170): growth and production per star, distances, research turns.
#include "openmoo2/sim/star_colonies.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/research.hpp"

using namespace openmoo2;
using sim::GrowthMark;

namespace {

// A colonies list row with the figures the overlays sum up.
sim::ColoniesListRow colony(std::uint16_t star, std::int16_t growth, std::uint8_t population, std::int16_t item,
                            std::int16_t turns) {
    sim::ColoniesListRow r;
    r.star = star;
    r.growth = growth;
    r.population = population;
    r.max_population = 10;
    r.item = item;
    r.turns = turns;
    return r;
}

}  // namespace

TEST_CASE("star colonies: growth, idle colonies and the first finished item per star", "[sim][overlay]") {
    sim::ColoniesListView v;
    v.rows = {colony(1, 50, 4, 12, 7),
              colony(1, 0, 10, 13, 3),
              colony(2, 20, 3, 12, sim::kNoTurns),     // no industry: never done
              colony(2, -5, 6, sim::kNoQueueItem, 1),  // shrinks and builds nothing
              colony(3, 0, 10, sim::kNoQueueItem, 1),  // full
              colony(9, 0, 1, 12, 2)};                 // outside the galaxy: ignored
    v.rows.push_back(colony(4, 0, 5, -2, 1));          // goods: the count means nothing
    v.rows.back().item_sort_type = -2;
    v.rows.push_back(colony(5, 10, 5, sim::kNoQueueItem, 1));  // automatic build: not idle
    v.rows.back().autobuild = true;
    const auto s = sim::star_colonies(v, 6);
    REQUIRE(s.size() == 6);
    CHECK(s[0] == sim::StarColonies{});
    CHECK(s[1] == sim::StarColonies{.colonies = 2, .idle = 0, .turns = 3, .growth = GrowthMark::growing});
    CHECK(s[2] == sim::StarColonies{.colonies = 2, .idle = 1, .turns = 0, .growth = GrowthMark::shrinking});
    CHECK(s[3] == sim::StarColonies{.colonies = 1, .idle = 1, .turns = 0, .growth = GrowthMark::full});
    CHECK(s[4] == sim::StarColonies{.colonies = 1, .idle = 0, .turns = 0, .growth = GrowthMark::none});
    CHECK(s[5] == sim::StarColonies{.colonies = 1, .idle = 0, .turns = 0, .growth = GrowthMark::growing});
}

TEST_CASE("star colonies: the distance to the nearest own colony in parsecs, rounded up", "[sim][overlay]") {
    const std::vector<sim::MapPoint> stars{{100, 100}, {130, 100}, {100, 161}, {400, 100}};
    CHECK(sim::own_colony_parsecs(stars, {true, false, false, false}) == std::vector<std::int16_t>{0, 1, 3, 10});
    CHECK(sim::own_colony_parsecs(stars, {true, false, false, true}) == std::vector<std::int16_t>{0, 1, 3, 0});
    CHECK(sim::own_colony_parsecs(stars, {false, false, false, false}) == std::vector<std::int16_t>(4, -1));
}

TEST_CASE("research: the expected turns of any project", "[sim][overlay]") {
    CHECK(sim::Research::expected_turns(0, 80, 0) == -1);  // no research: never
    // 0 -> 100 exceeds the cost 80 in one turn, then 150 % and more of excess: certain in the next one.
    CHECK(sim::Research::expected_turns(0, 80, 100) == 2);
    const auto slow = sim::Research::expected_turns(0, 250, 10);
    const auto fast = sim::Research::expected_turns(0, 250, 40);
    REQUIRE(slow.has_value());
    REQUIRE(fast.has_value());
    CHECK(*slow > *fast);
    CHECK(sim::Research::expected_turns(200, 250, 10) < slow);  // points collected before count
}
