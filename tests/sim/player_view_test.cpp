#include "openmoo2/sim/player_view.hpp"

#include <array>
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
    // Colonies per empire; the owner byte of the save is given too (the original ignores it).
    const auto star = [&](std::string name, std::uint8_t owner, std::uint8_t explored,
                          std::array<std::uint8_t, sim::kMaxPlayers> colonies) {
        g.galaxy.stars.push_back(
            {.name = std::move(name), .owner = owner, .explored_by = explored, .colonies = colonies});
    };
    star("a", 0, 0b001, {1});             // own colony: owner colour
    star("b", 1, 0, {0, 1});              // colony of an empire we have not met, unexplored: hidden
    star("c", 1, 0b001, {0, 1});          // the same, explored: plain
    star("d", sim::kNoOwner, 0b001, {});  // explored, nobody's: plain
    star("e", sim::kNoOwner, 0b110, {});  // explored by others only: hidden
    star("f", 2, 0, {});                  // owner byte without a colony, unexplored: hidden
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

// #91: the original recomputes a star's owner for the viewer before drawing, so an unset owner byte (255) does not
// hide the name of a colonised star.
TEST_CASE("player view: the star owner is derived from the colonies, not read from the owner byte", "[sim][view]") {
    sim::GameState g;
    g.empires = {{.colour = 4, .known = 0b0111}, {.colour = 6, .known = 0b0010}, {.colour = 2, .known = 0b0100}};
    const auto star = [&](std::uint8_t owner, std::array<std::uint8_t, sim::kMaxPlayers> colonies) {
        g.galaxy.stars.push_back({.name = "s", .owner = owner, .colonies = colonies});
    };
    star(sim::kNoOwner, {0, 1});        // 0: unset byte, colony of a met empire: its colour
    star(sim::kNoOwner, {0, 0, 1});     // 1: the same with another empire
    star(0, {0, 1, 2});                 // 2: the most colonies win, whatever the saved byte says
    star(2, {0, 2, 2});                 // 3: a tie goes to the lower empire number
    star(2, {1, 3, 3});                 // 4: the viewer's own colony wins over larger foreign ones
    star(1, {0, 0, 0});                 // 5: owner byte without a colony: hidden
    star(sim::kNoOwner, {0, 0, 0, 5});  // 6: colony of an empire index without a record: hidden
    const sim::GalaxyView v = sim::galaxy_view(g, 0);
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
    CHECK(sim::galaxy_view(g, 0).stars[2].owner_colour == 2);
    CHECK(sim::galaxy_view(g, 0).stars[0].name_tone == sim::NameTone::hidden);
}
