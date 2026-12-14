#include "openmoo2/sim/player_view.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("player view: every star and nebula, in table order", "[sim][view]") {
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

TEST_CASE("player view: a star name needs an explored star or a colony of a known empire", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b001}, {.colour = 6, .known = 0b010}, {.colour = 2, .known = 0b100}};
    const auto star = [&](std::string name, std::uint8_t owner, std::uint8_t explored, std::uint8_t colonies) {
        g.galaxy.stars.push_back(
            {.name = std::move(name), .owner = owner, .explored_by = explored, .colony_owners = colonies});
    };
    star("a", 0, 0b001, 0b001);          // own colony: owner colour
    star("b", 1, 0, 0b010);              // colony of an empire we have not met, unexplored: hidden
    star("c", 1, 0b001, 0b010);          // the same, explored: plain
    star("d", sim::kNoOwner, 0b001, 0);  // explored, nobody's: plain
    star("e", sim::kNoOwner, 0b110, 0);  // explored by others only: hidden
    star("f", 2, 0, 0);                  // owner byte without a colony, unexplored: hidden
    const sim::GalaxyView v = sim::galaxy_view(g, 0);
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
    CHECK(sim::galaxy_view(g, 0).stars[1].name_tone == sim::NameTone::owner);
    CHECK(sim::galaxy_view(g, 0).stars[1].owner_colour == 6);
}
