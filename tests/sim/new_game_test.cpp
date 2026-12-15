// The new-game settings: cycling, race traits from the pick bytes, race assignment, generator settings and the view of
// a generated galaxy (docs/re/new-game.md).
#include "openmoo2/sim/new_game.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <set>

using namespace openmoo2;
using sim::OptionKind;

TEST_CASE("new game: the defaults are the original's", "[sim][newgame]") {
    const sim::NewGameSettings s;
    CHECK(s.difficulty == 0);
    CHECK(s.galaxy_size == 1);
    CHECK(s.galaxy_age == 1);
    CHECK(s.players == 5);
    CHECK(s.tech_level == 1);
    CHECK_FALSE(s.tactical_combat);
    CHECK(s.random_events);
    CHECK(s.antarans);
}

TEST_CASE("new game: every option cycles through its values and wraps", "[sim][newgame]") {
    struct Case {
        OptionKind kind;
        std::uint8_t count;
    };
    for (const Case c :
         {Case{OptionKind::difficulty, 5}, Case{OptionKind::galaxy_size, 4}, Case{OptionKind::galaxy_age, 3},
          Case{OptionKind::players, 7}, Case{OptionKind::tech_level, 3}}) {
        sim::NewGameSettings s;
        CHECK(sim::option_value_count(c.kind) == c.count);
        const std::uint8_t start = sim::option_index(s, c.kind);
        std::set<std::uint8_t> seen{start};
        for (std::uint8_t i = 0; i < c.count; ++i) {
            sim::cycle_option(s, c.kind);
            seen.insert(sim::option_index(s, c.kind));
        }
        CHECK(seen.size() == c.count);
        CHECK(sim::option_index(s, c.kind) == start);  // count clicks = back where it started
    }
}

TEST_CASE("new game: players go 5, 6, 7, 8, then wrap to 2", "[sim][newgame]") {
    sim::NewGameSettings s;
    std::vector<int> seen;
    for (int i = 0; i < 5; ++i) {
        sim::cycle_option(s, OptionKind::players);
        seen.push_back(s.players);
    }
    CHECK(seen == std::vector<int>{6, 7, 8, 2, 3});
    // difficulty: five clicks are a full circle (verified in the original)
    sim::NewGameSettings d;
    for (int i = 0; i < 5; ++i) {
        sim::cycle_option(d, OptionKind::difficulty);
    }
    CHECK(d.difficulty == 0);
}

TEST_CASE("new game: race traits come from the pick bytes", "[sim][newgame]") {
    std::array<std::int8_t, 31> picks{};
    CHECK(sim::race_traits_from_picks(picks).aquatic == false);
    picks[12] = 1;
    picks[14] = 1;
    picks[15] = -1;
    picks[18] = 1;
    const sim::RaceTraits t = sim::race_traits_from_picks(picks);
    CHECK(t.aquatic);
    CHECK(t.large_home);
    CHECK(t.minerals == -1);
    CHECK(t.no_food);
    CHECK_FALSE(t.low_gravity);
    CHECK_FALSE(t.artifacts);
}

TEST_CASE("new game: the other empires get different races, the same on every run", "[sim][newgame]") {
    const auto a = sim::assign_races(6, 8, 1234);
    const auto b = sim::assign_races(6, 8, 1234);
    REQUIRE(a.size() == 8);
    CHECK(a == b);
    CHECK(a.front() == 6);
    CHECK(std::set<std::uint8_t>(a.begin(), a.end()).size() == 8);
    CHECK(*std::max_element(a.begin(), a.end()) < sim::kRaceCount);
    CHECK(sim::assign_races(3, 2, 99).size() == 2);
    CHECK(sim::assign_races(200, 2, 99).front() == 0);  // a race number out of range counts as race 0
}

TEST_CASE("new game: the generator settings carry the choices and the race traits", "[sim][newgame]") {
    sim::NewGameSettings s;
    s.galaxy_size = 3;
    s.galaxy_age = 2;
    s.players = 3;
    s.difficulty = 4;
    std::vector<sim::RaceTraits> traits(sim::kRaceCount);
    traits[1].aquatic = true;
    const sim::GalaxySettings g = sim::make_galaxy_settings(s, {1, 0, 2}, traits, 0xABCD);
    CHECK(g.seed == 0xABCD);
    CHECK(g.size == 3);
    CHECK(g.age == 2);
    CHECK(g.players == 3);
    CHECK(g.difficulty == 4);
    REQUIRE(g.races.size() == 3);
    CHECK(g.races[0].aquatic);
    CHECK_FALSE(g.races[1].aquatic);
}

TEST_CASE("new game: the map view names only the player's own home star", "[sim][newgame]") {
    sim::GeneratedGalaxy gal;
    gal.width = 506;
    gal.height = 400;
    gal.stars.resize(3);
    gal.stars[0].name_index = 1;
    gal.stars[1].name_index = 0;
    gal.stars[2].name_index = 2;
    gal.stars[1].x = 100;
    gal.planets.resize(2);
    gal.planets[0].star = 1;  // player 0's home world
    gal.planets[1].star = 2;  // player 1's
    gal.home_planets = {0, 1};
    const sim::GalaxyView v = sim::new_game_galaxy_view(gal, {"A", "B", "C"}, {"HomeOne", "HomeTwo"}, 3);
    REQUIRE(v.stars.size() == 3);
    CHECK(v.stars[0].name == "B");
    CHECK(v.stars[0].name_tone == sim::NameTone::hidden);
    CHECK(v.stars[1].name == "HomeOne");
    CHECK(v.stars[1].name_tone == sim::NameTone::owner);
    CHECK(v.stars[1].owner_colour == 3);
    CHECK(v.stars[1].x == 100);
    CHECK(v.stars[2].name == "HomeTwo");
    CHECK(v.stars[2].name_tone == sim::NameTone::hidden);
    CHECK(v.width == 506);
    REQUIRE(v.fleets.size() == 1);  // the start fleet at the player's home star, in the empire's colour
    CHECK(v.fleets[0].star == 1);
    CHECK(v.fleets[0].picture == 3);
    CHECK(v.fleets[0].owner == 0);
}
