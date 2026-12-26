// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Whose stars the areas of the galaxy map are made of (#698): only what the viewer's own map says already.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <utility>
#include <vector>

#include "openmoo2/sim/map_overlay.hpp"

using namespace openmoo2;

namespace {

// Star and colour of every held star, as pairs that compare.
std::vector<std::pair<int, int>> held(const sim::GameState& state, sim::PlayerId viewer) {
    std::vector<std::pair<int, int>> out;
    for (const sim::HeldStar& h : sim::held_stars(sim::galaxy_view(state, viewer, {}))) {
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

// ---- the net of the corridors
// ----------------------------------------------------------------------------------------

namespace {

sim::StarSight sight(std::uint16_t x, std::uint16_t y, std::uint8_t colour) {
    return {
        .x = x, .y = y, .spectral = sim::StarClass::yellow, .name_tone = sim::NameTone::owner, .owner_colour = colour};
}
using Links = std::vector<std::pair<int, int>>;
Links links(const sim::GalaxyView& view) {
    Links out;
    for (const sim::StarLink& l : sim::star_links(view, sim::held_stars(view))) {
        out.emplace_back(l.from, l.to);
    }
    return out;
}

}  // namespace

TEST_CASE("map areas: bands join neighbours, not every pair of an empire's stars (#698)", "[sim][overlay]") {
    sim::GalaxyView view;
    // Three in a row: the outer two have the middle one between them. The fourth is too far.
    view.stars = {sight(100, 100, 2), sight(200, 100, 2), sight(300, 100, 2), sight(300, 341, 2)};
    CHECK(links(view) == Links{{0, 1}, {1, 2}});
    view.stars[3].y = 340;  // eight parsecs
    CHECK(links(view) == Links{{0, 1}, {1, 2}, {2, 3}});
    // Another empire's star on the way: no band over it.
    view.stars = {sight(100, 100, 2), sight(200, 100, 2), sight(150, 120, 4)};
    CHECK(links(view).empty());
    view.stars[2].y = 131;
    CHECK(links(view) == Links{{0, 1}});
    // Bands of two empires that would cross: the shorter one stays.
    view.stars = {sight(100, 200, 2), sight(300, 200, 2), sight(200, 120, 4), sight(200, 270, 4)};
    CHECK(links(view) == Links{{2, 3}});
}

TEST_CASE("map areas: a wormhole between two stars of an empire is a band as far as the map shows it (#698)",
          "[sim][overlay]") {
    sim::GalaxyView view;
    view.stars = {sight(100, 100, 2), sight(900, 100, 2), sight(900, 600, 4)};
    CHECK(links(view).empty());
    view.stars[0].wormhole_to = 1;
    CHECK(links(view) == Links{{0, 1}});
    view.stars[1].wormhole_to = 0;  // shown from both ends: one band
    CHECK(links(view).size() == 1);
    view.stars[0].wormhole_to = 2;  // to another empire
    view.stars[1].wormhole_to = sim::kNoStar;
    CHECK(links(view).empty());
}

TEST_CASE("map areas: no two bands cross, whatever the stars (#698)", "[sim][overlay]") {
    sim::GalaxyView view;
    std::uint32_t n = 11;
    const auto next = [&](std::uint32_t most) {
        n = n * 1103515245U + 12345U;
        return static_cast<std::uint16_t>((n >> 16U) % most);
    };
    for (int i = 0; i < 213; ++i) {
        const std::uint16_t x = next(1500);
        const std::uint16_t y = next(1200);
        view.stars.push_back(sight(x, y, static_cast<std::uint8_t>(next(4))));
    }
    const std::vector<sim::StarLink> all = sim::star_links(view, sim::held_stars(view));
    REQUIRE(all.size() > 50);
    // On which side of the line from star a to star b star p is.
    const auto side = [&](std::uint16_t a, std::uint16_t b, std::uint16_t p) {
        const auto x = [&](std::uint16_t i) { return static_cast<std::int64_t>(view.stars[i].x); };
        const auto y = [&](std::uint16_t i) { return static_cast<std::int64_t>(view.stars[i].y); };
        const std::int64_t s = (x(b) - x(a)) * (y(p) - y(a)) - (y(b) - y(a)) * (x(p) - x(a));
        return s > 0 ? 1 : s < 0 ? -1 : 0;
    };
    int crossing = 0;
    for (const sim::StarLink& a : all) {
        CHECK(view.stars[a.from].owner_colour == view.stars[a.to].owner_colour);
        for (const sim::StarLink& b : all) {
            const bool x = side(a.from, a.to, b.from) * side(a.from, a.to, b.to) < 0 &&
                           side(b.from, b.to, a.from) * side(b.from, b.to, a.to) < 0;
            crossing += x ? 1 : 0;
        }
    }
    CHECK(crossing == 0);
}
