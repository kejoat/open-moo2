#include "openmoo2/sim/player_view.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("player view: every star and nebula, in table order, without names", "[sim][view]") {
    sim::GameState g;
    g.galaxy.width = 506;
    g.galaxy.height = 400;
    g.galaxy.stars.push_back({.name = "Sol", .x = 10, .y = 20, .size = 1, .spectral = sim::StarClass::yellow});
    g.galaxy.stars.push_back({.name = "Hole", .x = 30, .y = 40, .size = 0, .spectral = sim::StarClass::black_hole});
    g.galaxy.nebulae.push_back({.x = 5, .y = 6, .kind = 11});
    const sim::GalaxyView v = sim::galaxy_view(g, 3);
    CHECK(v.viewer == 3);
    CHECK(v.width == 506);
    REQUIRE(v.stars.size() == 2);
    CHECK(v.stars[0].x == 10);
    CHECK(v.stars[0].spectral == sim::StarClass::yellow);
    CHECK(v.stars[1].spectral == sim::StarClass::black_hole);
    REQUIRE(v.nebulae.size() == 1);
    CHECK(v.nebulae[0].kind == 11);
}
