// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// New games with 9 to 13 empires (#585, docs/design/more-empires.md "What step 8 built"): races and banners, the homes,
// the owner codes of the guards, the start state in the records for 13 empires, the first 40 turns with saving and
// loading in between, and what a galaxy without room says. Made-up names, no data of the player.
#include <algorithm>
#include <array>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/empire_layout.hpp"

using namespace openmoo2;
using namespace openmoo2::test;

namespace {

// Settings of a galaxy that holds 13 empires.
sim::NewGameSettings settings(std::uint8_t empires, std::uint8_t size = 2, std::uint8_t start_level = 1) {
    sim::NewGameSettings s;
    s.players = empires;
    s.galaxy_size = size;
    s.tech_level = start_level;
    return s;
}

save::SaveFile built(const save::NewGameStateInput& in) {
    auto game = save::build_new_game_save(in, "many");
    INFO((game ? std::string{} : game.error().message));
    REQUIRE(game.has_value());
    return std::move(*game);
}

// The game after saving and loading it in the Remake's format.
save::SaveFile loaded_again(const save::SaveFile& game) {
    const auto remake = save::from_original_save(game, std::nullopt, save::kOriginNewGame, "", "many");
    INFO((remake ? std::string{} : remake.error().message));
    REQUIRE(remake.has_value());
    const auto bytes = save::serialize_remake_save(*remake, "many");
    REQUIRE(bytes.has_value());
    const auto read = save::parse_remake_save(*bytes, "many");
    REQUIRE(read.has_value());
    auto back = save::to_game_save(*read, "many");
    REQUIRE(back.has_value());
    return std::move(*back);
}

save::Bytes bytes_of(const save::SaveFile& game) {
    auto b = save::serialize_save(game, "many");
    REQUIRE(b.has_value());
    return std::move(*b);
}

}  // namespace

TEST_CASE("many empires: every race and every banner at most once, 13 of 13 too (#585)", "[newgame][wide]") {
    const auto& ng = rules().new_game;
    for (std::uint32_t seed = 1; seed <= 1000; ++seed) {
        const auto empires = static_cast<std::uint8_t>(9 + seed % 5);
        const auto humans = static_cast<std::size_t>(1 + seed % 3);
        std::vector<sim::HumanSetup> seats;
        for (std::size_t h = 0; h < humans; ++h) {
            seats.push_back({.race = static_cast<std::uint8_t>((seed + 4 * h) % 13),
                             .banner = static_cast<std::uint8_t>((seed + 5 * h) % 13)});
        }
        // The first human's race is a custom one: it stands in the place of the race whose picture it has.
        auto picks = plain_picks();
        picks[seats[0].race][12] = 1;
        const auto start = sim::new_game_start(ng, settings(empires), seats, seed * 2654435761U, picks);
        REQUIRE(start.players.size() == empires);
        std::set<int> races, banners;
        for (std::size_t p = 0; p < start.players.size(); ++p) {
            const sim::PlayerSetup& s = start.players[p];
            races.insert(s.race);
            banners.insert(s.banner);
            CHECK(s.race < 13);
            CHECK(s.banner < 13);
            CHECK(s.human == (p < humans));
        }
        REQUIRE(races.size() == empires);
        REQUIRE(banners.size() == empires);
        CHECK(start.players[0].picks[12] == 1);
        CHECK(start.traits[0].water_dweller);
    }
}

TEST_CASE("many empires: up to 8 the draws use the original's eight banners (#585)", "[newgame][wide]") {
    for (std::uint32_t seed = 1; seed <= 300; ++seed) {
        const auto start = sim::new_game_start(rules().new_game, settings(8), 3, 2, seed * 2654435761U, plain_picks());
        std::set<int> banners;
        for (const sim::PlayerSetup& s : start.players) {
            banners.insert(s.banner);
        }
        REQUIRE(banners == std::set<int>{0, 1, 2, 3, 4, 5, 6, 7});
    }
    CHECK(sim::banner_count(8) == 8);
    CHECK(sim::banner_count(9) == 13);
}

TEST_CASE("many empires: a rule table with too few races or banners is refused, never drawn for ever (#585)",
          "[newgame][wide]") {
    sim::NewGameRules ng = rules().new_game;
    for (std::uint8_t n = 2; n <= 13; ++n) {
        CHECK(sim::player_count_error(ng, n).empty());
    }
    CHECK(sim::player_count_error(ng, 14) == "14 players, a game has 1 to 13");
    ng.races = 12;
    CHECK(sim::player_count_error(ng, 13) == "13 players, but the rule table newgame.races has 12 races");
    CHECK(sim::player_count_error(ng, 12).empty());
    ng.banners = 4;
    CHECK(sim::player_count_error(ng, 5) == "5 players, but the rule table newgame.banners has 4 banners");
    CHECK(sim::player_count_error(ng, 9).empty());  // these have a number for each empire
}

TEST_CASE("many empires: homes far enough apart, food and guards with the codes of 13 empires (#585)",
          "[newgame][galaxy][wide]") {
    const sim::EmpireLayout& lay = sim::kLayout13;
    int guards = 0;
    for (std::uint32_t n = 0; n < 60; ++n) {
        auto s = settings(static_cast<std::uint8_t>(9 + n % 5), static_cast<std::uint8_t>(2 + n % 2),
                          static_cast<std::uint8_t>(n / 5 % 3));
        s.difficulty = 4;
        const auto in = make_input(s, (n + 1) * 2654435761U, plain_picks());
        INFO("game " << n << ", " << int{s.players} << " empires, start " << int{s.tech_level});
        const sim::GeneratedGalaxy& g = in.galaxy;
        REQUIRE(g.home_planets.size() == s.players);
        CHECK(g.tries >= 1);
        CHECK(g.tries <= sim::kMostTries);
        std::vector<const sim::GeneratedStar*> homes;
        for (const std::int32_t p : g.home_planets) {
            REQUIRE(p >= 0);
            homes.push_back(&g.stars.at(g.planets.at(static_cast<std::size_t>(p)).star));
        }
        for (std::size_t a = 0; a < homes.size(); ++a) {
            for (std::size_t b = 0; b < a; ++b) {
                const int dx = homes[a]->x - homes[b]->x, dy = homes[a]->y - homes[b]->y;
                CHECK(dx * dx + dy * dy >= rules().galaxy.home_min_distance_sq);
            }
        }
        CHECK(g.food_worlds.size() == s.players);
        // The first colonies are the homes, one per empire.
        std::set<int> owners;
        for (std::size_t k = 0; k < s.players; ++k) {
            owners.insert(g.colonies.at(k).first);
        }
        CHECK(owners.size() == s.players);
        for (const auto& [star, owner] : g.monster_list) {
            CHECK((lay.monster(owner) || lay.is(sim::SpecialOwner::guardian, owner)));
            guards += lay.monster(owner) ? 1 : 0;
        }
    }
    CHECK(guards > 60);
}

TEST_CASE("many empires: how many a galaxy holds (#585)", "[galaxy][wide]") {
    sim::GalaxyOptions plain;
    CHECK(sim::most_empires(0, plain) == 8);  // the smallest galaxy stays at eight (S59)
    CHECK(sim::most_empires(1, plain) == 13);
    CHECK(sim::most_empires(3, plain) == 13);
    sim::GalaxyOptions cluster;
    cluster.star_cluster = true;
    CHECK(sim::most_empires(1, cluster) == 11);
    // A wide galaxy has more room (#1430); the wide ones of before have none.
    CHECK(sim::most_empires(0, sim::galaxy_options_from({"opt.galaxy.shape_16_9"})) == 13);
    CHECK(sim::most_empires(1, sim::galaxy_options_from({"opt.galaxy.shape_16_9", "opt.galaxy.star_cluster"})) == 13);
    CHECK(sim::most_empires(0, sim::galaxy_options_from({"opt.galaxy.wide_32_9"})) == 8);
    // Fewer stars hold fewer (#1693), and a wide shape brings some of them back.
    CHECK(sim::most_empires(0, sim::galaxy_options_from({"opt.galaxy.half_stars"})) == 3);
    CHECK(sim::most_empires(0, sim::galaxy_options_from({"opt.galaxy.three_quarter_stars"})) == 6);
    CHECK(sim::most_empires(1, sim::galaxy_options_from({"opt.galaxy.half_stars"})) == 7);
    CHECK(sim::most_empires(3, sim::galaxy_options_from({"opt.galaxy.half_stars"})) == 13);
    CHECK(sim::most_empires(0, sim::galaxy_options_from({"opt.galaxy.half_stars", "opt.galaxy.shape_32_9"})) == 13);
}

// Ten cases share the sizes, star numbers and kinds (#2397).
TEMPLATE_TEST_CASE_SIG("many empires: those a galaxy holds are made (#585)", "[galaxy][wide]", ((int Part), Part), 0, 1,
                       2, 3, 4, 5, 6, 7, 8, 9) {
    const sim::GalaxyInputs inputs = synthetic_inputs();
    int cell = 0;
    for (std::uint8_t size = 0; size < sim::kGalaxySizes; ++size) {
        for (const int percent : sim::kStarPercents) {
            for (int kind = 0; kind < 16; ++kind) {
                if (cell++ % 10 != Part) {
                    continue;
                }
                sim::GalaxySettings s;
                s.options.stars_percent = percent;
                s.options.shape = static_cast<sim::GalaxyShape>(kind % 4);
                s.options.star_cluster = (kind & 4) != 0;
                s.options.home_distance = static_cast<std::int8_t>((kind & 8) != 0 ? -1 : 0);
                s.size = size;
                s.seed = 585U + static_cast<std::uint32_t>(kind);
                const auto most = static_cast<std::uint8_t>(sim::most_empires(size, s.options));
                CHECK(most >= (percent < 100 ? 3 : int{sim::kMaxPlayersChoice}));
                CHECK(most <= sim::kMostPlayers);
                // The new shapes (#1083) with the original's stars, where it is tightest: every number above eight.
                const bool all = s.options.shape >= sim::GalaxyShape::wide_21_9 && percent == 100 && most > 8;
                for (std::uint8_t players = all ? std::uint8_t{9} : most; players <= most; ++players) {
                    s.players = players;
                    INFO("size " << int{size} << ", stars " << percent << ", kind " << kind << ", empires "
                                 << int{players});
                    CHECK(sim::generate_galaxy(rules().galaxy, inputs, s).has_value());
                }
            }
        }
    }
}

TEST_CASE("many empires: a galaxy without room ends with the reason after 50 maps (#585)", "[galaxy][wide]") {
    const sim::GalaxyInputs inputs = synthetic_inputs();
    sim::GalaxySettings s;
    s.seed = 0x1234;
    s.size = 0;
    s.players = 13;
    const auto none = sim::generate_galaxy(rules().galaxy, inputs, s);
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error() == sim::kNoPlaceForHomes);
    s.players = 14;
    const auto more = sim::generate_galaxy(rules().galaxy, inputs, s);
    REQUIRE_FALSE(more.has_value());
    CHECK(more.error() == "players must be 1..13, is 14");
}

TEST_CASE("many empires: the others see the colony of the thirteenth as it was before his order (#1765)",
          "[save][wide][hotseat]") {
    const save::SaveFile before = built(make_input(settings(13, 3, 1), 0x9E3779B9U, plain_picks()));
    REQUIRE(save::is_wide(before));
    const auto at = std::ranges::find_if(before.colonies, [](const save::Colony& c) { return c.owner == 12; });
    REQUIRE(at != before.colonies.end());
    const auto slot = static_cast<std::uint16_t>(at - before.colonies.begin());
    REQUIRE(at->population > 1);
    save::SaveFile next = before;
    save::Colony& colony = next.colonies[slot];
    colony.raw[save::kColonyPopulationOffset] = --colony.population;
    colony.raw[save::kColonyBuildingFlagsOffset + 15] ^= 1;
    save::note_before_orders(next, before, {.player = 12, .order = sim::SendColonists{.from = slot}});
    REQUIRE(next.before_orders.colonies.size() == 1);
    const auto lines = save::before_orders_lines(next);
    save::read_before_orders(next, lines);
    CHECK(save::before_orders_lines(next) == lines);
    const auto people = [&next, slot](sim::PlayerId viewer, bool hidden) {
        const auto state = save::to_economy_state_for(next, viewer, {.orders_of_others_hidden = hidden}, "many");
        REQUIRE(state.has_value());
        return state->colonies.u8(slot, 0x0A) + 100 * (state->colonies.u8(slot, 0x136 + 15) != 0 ? 1 : 0);
    };
    const auto live = [slot](const save::SaveFile& game) {
        const save::Colony& c = game.colonies[slot];
        return c.raw[save::kColonyPopulationOffset] + 100 * (c.raw[save::kColonyBuildingFlagsOffset + 15] != 0 ? 1 : 0);
    };
    CHECK(people(0, true) == live(before));
    CHECK(people(12, true) == live(next));  // he knows
    CHECK(people(0, false) == live(next));  // Classic
    const auto seen = save::to_economy_state(save::as_seen_by(next, 0), "many");
    const auto was = save::to_economy_state(before, "many");
    REQUIRE((seen && was));
    CHECK(std::ranges::equal(seen->colonies.bytes(), was->colonies.bytes()));
}

TEST_CASE("many empires: the start state of every start level, difficulty and kind of battles (#585)",
          "[newgame][save][wide]") {
    const sim::EmpireLayout& lay = sim::kLayout13;
    int offers_high = 0;
    for (int n = 0; n < 30; ++n) {
        sim::NewGameSettings s = settings(static_cast<std::uint8_t>(9 + n % 5), static_cast<std::uint8_t>(2 + n % 2),
                                          static_cast<std::uint8_t>(n % 3));
        s.difficulty = static_cast<std::uint8_t>(n / 3 % 5);
        s.tactical_combat = n >= 15;
        s.galaxy_age = static_cast<std::uint8_t>(n / 2 % 3);
        INFO("empires " << int{s.players} << ", start " << int{s.tech_level} << ", difficulty " << int{s.difficulty}
                        << ", tactical " << s.tactical_combat);
        const auto in = make_input(s, 0x9E3779B9U * static_cast<std::uint32_t>(n + 1), plain_picks());
        const save::SaveFile game = built(in);
        REQUIRE(save::is_wide(game));
        CHECK(game.player_count == s.players);
        CHECK(save::check_original_layout(game, "many").has_value());  // never a file of the original
        const auto state = save::to_economy_state(game, "many");
        REQUIRE(state.has_value());
        std::vector<int> colonies(13), ships(13);
        for (const save::Colony& c : game.colonies) {
            if (!c.used()) {
                continue;
            }
            REQUIRE(c.owner < s.players);
            ++colonies[c.owner];
            for (std::size_t k = 0; k < std::min<std::size_t>(c.population, c.pop_job.size()); ++k) {
                CHECK(sim::EmpireLayout::kind_of(c.pop_job[k]) == c.owner);
                CHECK(lay.home_of(c.pop_job[k]) == c.owner);
            }
            const int star = game.planets.at(c.planet).star;
            CHECK(state->stars.mask_has(star, 0x38, c.owner));  // colonised
            CHECK(state->stars.mask_has(star, 0x33, c.owner));  // explored
        }
        int guardians = 0;
        for (const save::Ship& ship : game.ships) {
            if (!ship.used()) {
                continue;
            }
            CHECK(ship.raw[0x5D] == ship.owner);
            if (lay.empire(ship.owner)) {
                REQUIRE(ship.owner < s.players);
                ++ships[ship.owner];
            } else {
                CHECK((lay.monster(ship.owner) || lay.is(sim::SpecialOwner::guardian, ship.owner)));
                guardians += lay.is(sim::SpecialOwner::guardian, ship.owner) ? 1 : 0;
            }
        }
        CHECK(guardians == 1);
        for (int e = 0; e < s.players; ++e) {
            const auto p = static_cast<std::size_t>(e);
            CHECK(colonies[p] >= 1);
            CHECK(colonies[p] == colonies[0]);  // the same number for everybody
            CHECK((ships[p] == 0) == (s.tech_level == 0));
            CHECK(ships[p] == ships[0]);
            const auto& home =
                game.colonies.at(game.planets.at(static_cast<std::size_t>(in.galaxy.home_planets[p])).colony);
            CHECK(home.owner == e);
            CHECK(home.population >= 8);
            const auto& raw = game.players[p].raw;
            CHECK(raw[0x26] == in.start.players[p].banner);
            CHECK(std::count(raw.begin() + 0xC5, raw.begin() + 0xC4 + 83, std::uint8_t{3}) ==
                  rules().new_game.start_field_counts[s.tech_level]);
            // It knows itself, and has the attitude of its race to every other.
            CHECK(state->players.u8_of(e, 0x595, e) == 1);
        }
        // Every empire has its share of the longer message list already.
        save::SaveFile shared = game;
        save::share_message_queue(shared, game);
        CHECK((bytes_of(shared) == bytes_of(game)));
        CHECK(std::ranges::count(game.wide_tail, 0) < std::ssize(game.wide_tail));
        for (std::size_t p = s.players; p < game.players.size(); ++p) {  // the unused places are empty
            CHECK(std::ranges::all_of(game.players[p].raw, [](std::uint8_t b) { return b == 0; }));
        }
        for (int k = 0; k < game.star_count; ++k) {
            for (int e = 0; e < 13; ++e) {
                REQUIRE(state->stars.u8_of(k, 0x42, e) == 0xFF);
                REQUIRE(state->stars.u8_of(k, 0x67, e) == 0xFF);
                REQUIRE(state->stars.u16_of(k, 0x54, e) == 0xFFFF);
            }
            if (state->stars.u8(k, 0x16) == 6) {  // a black hole counts as visited by all
                CHECK(state->stars.mask(k, 0x33) == static_cast<int>(lay.all_empires()));
            }
        }
        for (const auto& [leader, empire] : in.galaxy.offers) {
            CHECK(state->leaders.u8(leader, 0x3A) == empire);
            offers_high += empire > 7 ? 1 : 0;
        }
        CHECK((bytes_of(loaded_again(game)) == bytes_of(game)));
    }
    CHECK(offers_high > 0);
}

TEST_CASE("many empires: 40 turns of new games, straight through and saved and loaded (#585)",
          "[newgame][save][wide]") {
    const sim::TurnRules tr = turn_rules();
    for (int n = 0; n < 5; ++n) {
        const auto s = settings(static_cast<std::uint8_t>(9 + n), static_cast<std::uint8_t>(n % 2 + 2),
                                static_cast<std::uint8_t>(n % 3));
        INFO("empires " << int{s.players} << ", start " << int{s.tech_level});
        save::SaveFile game = built(make_input(s, 0xABCDEF01U * static_cast<std::uint32_t>(n + 1), plain_picks()));
        game.players[0].raw[0x28] = 0;  // no human: nobody has to answer
        auto through = save::to_turn_state(game, "through");
        auto left = save::to_turn_state(game, "left");
        REQUIRE(through.has_value());
        REQUIRE(left.has_value());
        for (int turn = 1; turn <= 40; ++turn) {
            INFO("turn " << turn);
            const auto report = sim::run_turn(*through, tr);
            INFO(report.error);
            REQUIRE(report.ok);
            REQUIRE(sim::run_turn(*left, tr).ok);
            if (turn % 8 == 0) {
                REQUIRE_FALSE(save::apply_turn_state(game, *left, "left"));
                game = loaded_again(game);
                const auto prices = left->invaders.prices;  // stay in the program's memory
                left = save::to_turn_state(game, "left");
                REQUIRE(left.has_value());
                left->invaders.prices = prices;
            }
            REQUIRE((left->players.bytes() == through->players.bytes()));
            REQUIRE((left->colonies.bytes() == through->colonies.bytes()));
            REQUIRE((left->stars.bytes() == through->stars.bytes()));
            REQUIRE((left->ships.bytes() == through->ships.bytes()));
            REQUIRE(left->rng.seed() == through->rng.seed());
        }
        CHECK(through->stars.faults() == 0);
        CHECK(through->colonies.faults() == 0);
        // The empires from 8 on live as the others do.
        const int lived = s.players - 8;
        int high = 0;
        for (int e = 8; e < s.players; ++e) {
            for (int c = 0; c < through->num_colonies; ++c) {
                if (through->colonies.u8(c, 0) == e) {
                    ++high;
                    break;
                }
            }
        }
        CHECK(high == lived);
    }
}
