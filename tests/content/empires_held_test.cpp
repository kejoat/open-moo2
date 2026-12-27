// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How many empires a galaxy holds (#585): the measurement behind sim::most_empires, with a player's data. Hidden:
//   OPENMOO2_COUNT_DATA=<install folder> openmoo2_tests "[.empires-held]"
// 1000 seeds per size, number of stars, shape and number of empires (9 to 13, with fewer stars from 3 on); the lines go
// into the table of docs/design/more-empires.md. It fails when a galaxy the table offers is not made.
#include <algorithm>
#include <array>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/new_game_data.hpp"
#include "openmoo2/content/paths.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint32_t kSeeds = 1000;
// The maps: as they are, wide, the stars on the next smaller map, homes closer together, and mixtures.
constexpr std::array<const char*, 9> kKinds{"normal",          "wide",  "cluster", "closer",     "cluster, wide",
                                            "cluster, closer", "least", "most",    "least, wide"};

// A kind of galaxy and a number of empires, and what 1000 seeds gave.
struct Row {
    std::uint8_t size = 0;
    std::uint8_t empires = 0;
    const char* kind = "";
    sim::GalaxyOptions options{};
    int stars = 0, made = 0, first = 0, most_tries = 0, no_food = 0, twice = 0;
    double tries = 0, nearest = 0, apart = 0;
    long long colonies = 0;
};

double parsecs_between(const sim::GeneratedStar& a, const sim::GeneratedStar& b) {
    return std::hypot(a.x - b.x, a.y - b.y) / 30.0;
}

// The galaxies of 1000 seeds with the empires a new game has.
void measure(Row& row, const sim::GalaxyInputs& inputs, const std::vector<sim::PickBlock>& picks) {
    row.nearest = 1e9;
    double homes = 0;
    for (std::uint32_t i = 0; i < kSeeds; ++i) {
        sim::NewGameSettings s;
        s.galaxy_size = row.size;
        s.players = row.empires;
        s.galaxy_age = static_cast<std::uint8_t>(i % 3);
        s.difficulty = static_cast<std::uint8_t>(i % 5);
        s.tech_level = static_cast<std::uint8_t>((i / 3) % 3);
        const std::uint32_t seed = (i + 1) * 2654435761U;
        const auto start = sim::new_game_start(test::rules().new_game, s, static_cast<std::uint8_t>(i % 13),
                                               static_cast<std::uint8_t>(i % 13), seed, picks);
        std::uint32_t races = 0, banners = 0;
        for (const sim::PlayerSetup& p : start.players) {
            row.twice += (races >> p.race & 1U) != 0 || (banners >> p.banner & 1U) != 0 ? 1 : 0;
            races |= 1U << p.race;
            banners |= 1U << p.banner;
        }
        sim::GalaxySettings gs = sim::new_game_galaxy_settings(s, start, test::rules().leaders, seed);
        gs.options = row.options;
        const auto g = sim::generate_galaxy(test::rules().galaxy, inputs, gs);
        if (!g) {
            if (g.error() != sim::kNoPlaceForHomes && row.empires > 8) {
                std::printf("size %d empires %d seed %u: %s\n", row.size, row.empires, seed, g.error().c_str());
            }
            continue;
        }
        row.stars = static_cast<int>(g->stars.size());
        ++row.made;
        row.first += g->tries == 1 ? 1 : 0;
        row.tries += g->tries;
        row.most_tries = std::max(row.most_tries, g->tries);
        row.colonies += static_cast<long long>(g->colonies.size());
        for (std::size_t p = 0; p < g->food_worlds.size(); ++p) {
            row.no_food += g->food_worlds[p] < 0 && !start.traits[p].no_food ? 1 : 0;
        }
        const auto home = [&g](std::size_t p) {
            return g->stars[g->planets[static_cast<std::size_t>(g->home_planets[p])].star];
        };
        for (std::size_t a = 0; a < g->home_planets.size(); ++a) {
            double best = 1e9;
            for (std::size_t b = 0; b < g->home_planets.size(); ++b) {
                best = a == b ? best : std::min(best, parsecs_between(home(a), home(b)));
            }
            row.nearest = std::min(row.nearest, best);
            row.apart += best;
            homes += 1;
        }
    }
    row.apart /= std::max(homes, 1.0);
    row.tries /= std::max(row.made, 1);
}

}  // namespace

TEST_CASE("empires held: 1000 galaxies per size, stars, shape and number of empires", "[.empires-held]") {
    const std::string dir = content::environment_variable("OPENMOO2_COUNT_DATA");
    REQUIRE_FALSE(dir.empty());
    content::DataFiles files{content::from_utf8(dir)};
    const auto inputs = content::load_galaxy_inputs(files);
    const auto data = content::load_new_game_data(files);
    REQUIRE(inputs.has_value());
    REQUIRE(data.has_value());
    (void)test::rules();
    const sim::GalaxyOptions fixes = sim::galaxy_options_from(
        {"fix.galaxy.home_planet_minimum", "fix.galaxy.generator_quirks", "fix.newgame.advanced_start_lists"});
    std::vector<Row> rows;
    for (std::size_t kind = 0; kind < kKinds.size(); ++kind) {
        for (std::uint8_t size = 0; size < sim::kGalaxySizes; ++size) {
            for (const int percent : sim::kStarPercents) {
                for (std::uint8_t empires = percent < 100 ? 3 : 9; empires <= sim::kMostPlayers; ++empires) {
                    Row row;
                    row.size = size;
                    row.empires = empires;
                    row.options = fixes;
                    row.kind = kKinds[kind];
                    row.options.stars_percent = percent;
                    row.options.shape =
                        kind == 1 || kind == 4 || kind == 8 ? sim::GalaxyShape::wide_16_9 : sim::GalaxyShape::original;
                    row.options.star_cluster = kind == 2 || kind == 4 || kind == 5;
                    row.options.home_distance = static_cast<std::int8_t>(kind == 3 || kind == 5 ? -1 : 0);
                    if (kind == 6 || kind == 8) {  // every other setting at its first step, then at its last
                        row.options.planet_size = row.options.minerals = row.options.climate = -1;
                        row.options.planets = row.options.specials = -3;
                        row.options.no_space_monsters = true;
                    } else if (kind == 7) {
                        row.options.planet_size = row.options.minerals = row.options.climate = 1;
                        row.options.planets = row.options.specials = row.options.space_monsters = 3;
                        row.options.home_distance = 1;
                        row.options.five_planet_homes = true;
                    }
                    rows.push_back(row);
                }
            }
        }
    }
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> workers;
    for (unsigned w = 0; w < std::max(2U, std::thread::hardware_concurrency() / 2); ++w) {
        workers.emplace_back([&] {
            for (std::size_t i = next++; i < rows.size(); i = next++) {
                measure(rows[i], *inputs, data->picks);
            }
        });
    }
    for (std::thread& w : workers) {
        w.join();
    }
    std::printf(
        "size | stars in percent | kind | stars | empires | made | at once | mean tries | most tries | "
        "smallest distance | nearest home, mean | without food world | colonies | race or banner twice\n");
    for (const Row& r : rows) {
        std::printf("%d | %d | %s | %d | %d | %d | %d | %.2f | %d | %.2f | %.2f | %d | %lld | %d\n", r.size,
                    r.options.stars_percent, r.kind, r.stars, r.empires, r.made, r.first, r.tries, r.most_tries,
                    r.made > 0 ? r.nearest : 0.0, r.apart, r.no_food, r.colonies, r.twice);
        CHECK(r.twice == 0);
        if (r.empires <= sim::most_empires(r.size, r.options)) {
            CHECK(r.made == static_cast<int>(kSeeds));
        }
    }
}
