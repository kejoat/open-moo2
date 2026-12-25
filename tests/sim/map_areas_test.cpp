// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whose stars the areas of the galaxy map are made of (#698): only what the viewer's own map says already.
#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

#include "openmoo2/sim/map_overlay.hpp"

using namespace openmoo2;

namespace {

// Star and colour of every held star, as pairs that compare.
std::vector<std::pair<int, int>> held(const sim::GameState& state, sim::PlayerId viewer) {
    std::vector<std::pair<int, int>> out;
    for (const sim::HeldStar& h : sim::held_stars(sim::galaxy_view(state, viewer))) {
        out.emplace_back(h.star, h.colour);
    }
    return out;
}

// Three empires in a row, each with one star; a fourth star of nobody. Empires 0 and 1 have met, nobody knows 2.
sim::GameState three_empires() {
    sim::GameState g;
    g.empires = {{.colour = 3}, {.colour = 5}, {.colour = 1}};
    g.empires[0].known = 0x02;
    g.empires[1].known = 0x01;
    for (std::uint8_t i = 0; i < 4; ++i) {
        sim::Star star{.name = "A", .x = static_cast<std::uint16_t>(100 + i * 90), .y = 100};
        if (i < 3) {
            star.colonies[i] = 1;
            star.explored_by = static_cast<decltype(star.explored_by)>(1U << i);
        }
        g.galaxy.stars.push_back(star);
    }
    return g;
}

}  // namespace

TEST_CASE("map areas: a star counts for the empire whose colour its name has on the viewer's map", "[sim][overlay]") {
    sim::GameState g = three_empires();
    using Held = std::vector<std::pair<int, int>>;
    CHECK(held(g, 0) == Held{{0, 3}, {1, 5}});
    // Every player at the same computer sees their own knowledge.
    CHECK(held(g, 2) == Held{{2, 1}});
    g.empires[0].known |= 0x04;  // the first contact with empire 2
    CHECK(held(g, 0) == Held{{0, 3}, {1, 5}, {2, 1}});
    CHECK(held(g, 1) == Held{{0, 3}, {1, 5}});
    // An outpost counts like a colony; a star given up is nobody's again.
    g.galaxy.stars[1].outposts_only = true;
    CHECK(held(g, 0).size() == 3);
    g.galaxy.stars[1].colonies[1] = 0;
    CHECK(held(g, 0) == Held{{0, 3}, {2, 1}});
    // Whoever is no empire (a game that is only watched) sees none of its own.
    CHECK(sim::held_stars(sim::GalaxyView{}).empty());
}

TEST_CASE("map areas: colonies of unknown empires change nothing, wherever they are", "[sim][overlay]") {
    const sim::GameState before = three_empires();
    sim::GameState after = before;
    // Empire 2, which empire 0 has never met, settles beside empire 0's star, on a star empire 0 explored and at the
    // star of empire 1, where it has the most colonies.
    after.galaxy.stars[3].colonies[2] = 5;
    after.galaxy.stars[3].explored_by = 0x05;
    after.galaxy.stars[1].colonies[2] = 4;
    CHECK(held(after, 0) == held(before, 0));
    CHECK(held(after, 1) == held(before, 1));
    CHECK(held(after, 2).size() == 3);  // it knows its own
}
