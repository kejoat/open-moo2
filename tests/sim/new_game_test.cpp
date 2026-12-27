// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The new-game settings: cycling, race traits from the pick bytes, race assignment, generator settings and the view of
// a generated galaxy (docs/re/new-game.md).
#include "openmoo2/sim/new_game.hpp"

#include <algorithm>
#include <array>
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
    CHECK(sim::race_traits_from_picks(picks).water_dweller == false);
    picks[12] = 1;
    picks[14] = 1;
    picks[15] = -1;
    picks[18] = 1;
    const sim::RaceTraits t = sim::race_traits_from_picks(picks);
    CHECK(t.water_dweller);
    CHECK(t.large_home);
    CHECK(t.minerals == -1);
    CHECK(t.no_food);
    CHECK_FALSE(t.light_gravity);
    CHECK_FALSE(t.artifacts);
}

TEST_CASE("new game: the generator settings carry the choices and the race traits", "[sim][newgame]") {
    sim::NewGameSettings s;
    s.galaxy_size = 3;
    s.galaxy_age = 2;
    s.players = 3;
    s.difficulty = 4;
    std::vector<sim::RaceTraits> traits(3);
    traits[0].water_dweller = true;
    const sim::GalaxySettings g = sim::make_galaxy_settings(s, traits, 0xABCD);
    CHECK(g.seed == 0xABCD);
    CHECK(g.size == 3);
    CHECK(g.age == 2);
    CHECK(g.players == 3);
    CHECK(g.difficulty == 4);
    REQUIRE(g.races.size() == 3);
    CHECK(g.races[0].water_dweller);
    CHECK_FALSE(g.races[1].water_dweller);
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

TEST_CASE("new game: the number of empires follows the room of the galaxy (#647)", "[sim][newgame]") {
    sim::EmpireRoom room;
    CHECK(room.players() == 5);  // the original's default
    CHECK(room.most == 8);       // without a galaxy the original's end
    const sim::GalaxyOptions plain;
    room.wanted = 13;
    for (const auto& [size, most] : {std::pair{0, 8}, {1, 13}, {2, 13}, {3, 13}}) {
        room.fit(static_cast<std::uint8_t>(size), plain);
        CHECK(room.players() == most);
        CHECK(room.lowered() == (most == 8));
        CHECK(room.full() == (most == 8));
        CHECK(room.wanted == 13);  // the wish stays
    }
    sim::GalaxyOptions stars;
    stars.stars_percent = 150;
    room.fit(0, stars);
    CHECK(room.players() == 13);
    sim::GalaxyOptions cluster;
    cluster.star_cluster = true;
    room.fit(1, cluster);
    CHECK(room.players() == 11);
    // A step counts from the number that is shown and ends at 2 and at what fits.
    room.step(1);
    CHECK(room.wanted == 11);
    CHECK_FALSE(room.lowered());
    CHECK(room.full());
    room.step(-1);
    CHECK(room.players() == 10);
    CHECK_FALSE(room.full());
    room.step(-100);
    CHECK(room.players() == 2);
    CHECK_FALSE(room.random);
    // The click goes round at the end that fits.
    sim::NewGameSettings s;
    std::vector<int> seen;
    for (int i = 0; i < 10; ++i) {
        sim::cycle_option(s, OptionKind::players, 13);
        seen.push_back(s.players);
    }
    CHECK(seen == std::vector<int>{6, 7, 8, 9, 10, 11, 12, 13, 2, 3});
    CHECK(sim::option_value_count(OptionKind::players, 13) == 12);
}

TEST_CASE("new game: a random number of empires stands between the last number and the first (#705)",
          "[sim][newgame]") {
    sim::EmpireRoom room;
    CHECK_FALSE(room.random);  // not the default
    CHECK_FALSE(sim::NewGameSettings{}.random_players);
    room.fit(1, sim::GalaxyOptions{});
    room.wanted = 12;
    room.cycle();
    CHECK(room.players() == 13);
    room.cycle();
    CHECK(room.random);
    CHECK(room.players() == 13);  // as many as it can be
    CHECK_FALSE(room.full());
    room.fit(0, sim::GalaxyOptions{});
    CHECK(room.players() == 8);
    CHECK_FALSE(room.lowered());
    room.step(-1);
    CHECK(room.random);
    room.cycle();
    CHECK_FALSE(room.random);
    CHECK(room.players() == 2);
    room.step(-1);
    CHECK(room.random);
    room.step(1);
    CHECK_FALSE(room.random);
    CHECK(room.players() == 2);
}

TEST_CASE("new game: every number of empires that has room is drawn about as often (#705)", "[sim][newgame]") {
    for (const auto& [least, most] : {std::pair{2, 13}, {2, 8}, {5, 8}}) {
        CAPTURE(least, most);
        const int numbers = most - least + 1;
        constexpr int kEach = 1000;
        std::array<int, 14> seen{};
        for (int k = 0; k < kEach * numbers; ++k) {  // seeds that follow each other, as a clock gives them
            const auto seed = 0x70500000U + static_cast<std::uint32_t>(k);
            const int players =
                sim::draw_players(seed, static_cast<std::uint8_t>(least), static_cast<std::uint8_t>(most));
            REQUIRE(players >= least);
            REQUIRE(players <= most);
            ++seen.at(static_cast<std::size_t>(players));
        }
        for (int n = least; n <= most; ++n) {
            CAPTURE(n);
            CHECK(seen.at(static_cast<std::size_t>(n)) > kEach * 8 / 10);
            CHECK(seen.at(static_cast<std::size_t>(n)) < kEach * 12 / 10);
        }
    }
    CHECK(sim::draw_players(1, 8, 8) == 8);
    CHECK(sim::draw_players(77, 2, 13) == sim::draw_players(77, 2, 13));
}
