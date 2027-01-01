// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A new game whose draws each have a number of their own (sim::DrawSource, #2595), with made-up data: empires, galaxy
// and state keep the rules of every new game, no seed decides anything, and one part tells nothing about another.
// Without a source the tests of the galaxy and the new game watch over every byte.
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "../counted_draws.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/new_game.hpp"

using namespace openmoo2;
using test::CountedDraws;

namespace {

sim::NewGameSettings settings_of(std::uint8_t players, std::uint8_t size, std::uint8_t tech) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = size;
    s.tech_level = tech;
    s.difficulty = 4;
    return s;
}

// As the program makes a game for two people; `seed` stands wherever a game with a seed has it.
save::NewGameStateInput made_with(CountedDraws& draws, const sim::NewGameSettings& s, std::uint32_t seed) {
    static const sim::GalaxyInputs inputs = test::synthetic_inputs();
    static const std::vector<sim::PickBlock> picks = test::plain_picks();
    const std::vector<sim::HumanSetup> people{{.race = 5, .banner = 0}, {.race = 2, .banner = 3}};
    save::NewGameStateInput in = test::make_input(s, 1, picks, people);
    in.start = sim::new_game_start(test::rules().new_game, s, people, seed, picks, &draws);
    sim::GalaxySettings gs = sim::new_game_galaxy_settings(s, in.start, test::rules().leaders, seed);
    gs.draws = &draws;
    auto galaxy = sim::generate_galaxy(test::rules().galaxy, inputs, gs);
    REQUIRE(galaxy.has_value());
    in.galaxy = std::move(*galaxy);
    in.draws = &draws;
    return in;
}

std::vector<std::uint8_t> bytes_of(const save::NewGameStateInput& in) {
    const auto built = save::build_new_game_save(in, "draws");
    REQUIRE(built.has_value());
    const auto bytes = save::serialize_save(*built, "draws");
    REQUIRE(bytes.has_value());
    return *bytes;
}

// What everybody sees of a star on the map.
auto on_map(const sim::GeneratedStar& s) {
    return std::tuple{s.name_index, s.x, s.y, s.size, s.picture, s.spectral};
}

// The bodies of a star: kind, size, climate, minerals, find.
std::vector<std::vector<int>> bodies_of(const sim::GeneratedGalaxy& g, std::size_t star) {
    std::vector<std::vector<int>> out;
    for (const std::int16_t p : g.stars[star].orbits) {
        if (p < 0) {
            out.emplace_back();
            continue;
        }
        const sim::GeneratedPlanet& b = g.planets.at(static_cast<std::size_t>(p));
        out.push_back({b.kind, b.size, b.climate, b.minerals, b.special});
    }
    return out;
}

}  // namespace

TEST_CASE("new game draws: with a source of draws no seed decides anything (#2595)", "[newgame][save][galaxy]") {
    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        INFO("start level " << int{tech});
        const auto s = settings_of(5, 1, tech);
        CountedDraws first(41), again(41), other(42);
        save::NewGameStateInput a = made_with(first, s, 0x1234);
        save::NewGameStateInput b = made_with(again, s, 0xFEDCBA98U);
        a.seed = b.seed = 99;
        CHECK(first.given() == again.given());
        // Nor do the numbers that stand behind each part in a game with a seed.
        b.start.rng_after = ~a.start.rng_after;
        b.galaxy.rng_after = ~a.galaxy.rng_after;
        const auto bytes = bytes_of(a);
        CHECK(bytes == bytes_of(b));
        save::NewGameStateInput c = made_with(other, s, 0x1234);
        c.seed = 99;
        CHECK(bytes != bytes_of(c));
        // The first turn starts on the number that was given for it, whatever was drawn before.
        const auto built = save::build_new_game_save(a, "draws");
        REQUIRE(built.has_value());
        CHECK(built->header.rng_seed == 99);
    }
}

TEST_CASE("new game draws: other numbers for the monsters change nothing that was made before (#2595)",
          "[newgame][galaxy]") {
    const auto s = settings_of(4, 2, 1);
    CountedDraws whole(7);
    const sim::GeneratedGalaxy a = made_with(whole, s, 1).galaxy;
    REQUIRE_FALSE(a.monster_list.empty());
    // From the last draw back to the first one that belongs to the monsters.
    std::size_t from = whole.given().size();
    sim::GeneratedGalaxy b = a;
    while (b.monster_list == a.monster_list && from > 0) {
        --from;
        CountedDraws draws(7, from);
        b = made_with(draws, s, 1).galaxy;
    }
    REQUIRE(b.monster_list != a.monster_list);
    REQUIRE(a.stars.size() == b.stars.size());
    CHECK(a.home_planets == b.home_planets);
    std::set<std::size_t> guarded;
    for (const auto& list : {a.monster_list, b.monster_list}) {
        for (const auto& [star, owner] : list) {
            guarded.insert(static_cast<std::size_t>(star));
        }
    }
    for (std::size_t n = 0; n < a.stars.size(); ++n) {
        INFO("star " << n);
        CHECK(on_map(a.stars[n]) == on_map(b.stars[n]));
        if (!guarded.contains(n)) {
            CHECK(bodies_of(a, n) == bodies_of(b, n));
        }
    }
}

TEST_CASE("new game draws: the rules of every new game hold (#2595)", "[newgame][save][galaxy]") {
    std::uint32_t start = 100;
    for (const std::uint8_t size : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{3}}) {
        for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
            for (const std::uint8_t players : {std::uint8_t{2}, std::uint8_t{5}, std::uint8_t{8}}) {
                INFO("size " << int{size} << ", start level " << int{tech} << ", " << int{players} << " empires");
                CountedDraws draws(++start);
                save::NewGameStateInput in = made_with(draws, settings_of(players, size, tech), 0);
                in.seed = draws.next();
                std::set<int> races, banners, names, homes;
                for (const sim::PlayerSetup& p : in.start.players) {
                    races.insert(p.race);
                    banners.insert(p.banner);
                }
                CHECK(races.size() == players);
                CHECK(banners.size() == players);
                for (const sim::GeneratedStar& star : in.galaxy.stars) {
                    names.insert(star.name_index);
                }
                CHECK(names.size() == in.galaxy.stars.size());
                REQUIRE(in.galaxy.home_planets.size() == players);
                for (const std::int32_t p : in.galaxy.home_planets) {
                    REQUIRE(p >= 0);
                    const sim::GeneratedPlanet& home = in.galaxy.planets.at(static_cast<std::size_t>(p));
                    CHECK(home.kind == 3);
                    CHECK(home.colony >= 0);
                    homes.insert(home.star);
                }
                CHECK(homes.size() == players);
                const auto built = save::build_new_game_save(in, "draws");
                REQUIRE(built.has_value());
                CHECK_FALSE(save::check_original_layout(*built, "draws").has_value());
                CHECK(built->header.rng_seed == in.seed);
            }
        }
    }
}
