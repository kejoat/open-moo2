// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Counts over many galaxies per step of the generator's settings (#169), with a player's data. Hidden; run it as
//   OPENMOO2_COUNT_DATA=<install folder> openmoo2_tests "[.galaxy-counts]"
// It prints one line per step: 200 galaxies (all sizes, ages and start levels, 2 to 8 players, difficulty Impossible),
// with the means per galaxy, and fails when a galaxy is not made or a player has no home.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"

using namespace openmoo2;

namespace {

// The value of an environment variable, empty when it is not set.
std::string environment(const char* name) {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, name) == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

}  // namespace

TEST_CASE("galaxy settings: counts over 200 galaxies per step", "[.galaxy-counts]") {
    const std::string dir = environment("OPENMOO2_COUNT_DATA");
    REQUIRE_FALSE(dir.empty());
    content::DataFiles files{std::filesystem::path(dir)};
    const auto inputs = content::load_galaxy_inputs(files);
    REQUIRE(inputs.has_value());
    const auto rules = content::load_galaxy_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());

    std::vector<std::pair<std::string, std::vector<std::string>>> runs{{"original", {}}};
    std::vector<std::string> least;
    std::vector<std::string> most;
    for (const sim::GalaxySetting& s : sim::galaxy_settings()) {
        for (std::size_t k = 0; k < sim::kGalaxySettingSteps; ++k) {
            if (k != s.original()) {
                runs.push_back(
                    {std::string{s.name_en} + ": " + std::string{s.steps[k].name_en}, {std::string{s.steps[k].id}}});
            }
        }
        sim::set_galaxy_setting(least, s, 0);
        sim::set_galaxy_setting(most, s, 2);
    }
    runs.push_back({"all first steps", least});
    runs.push_back({"all last steps", most});
    std::vector<std::string> twice = most;
    twice.push_back("opt.galaxy.double_stars");
    runs.push_back({"all last steps, twice the stars", twice});

    std::printf(
        "step | made | homeless | bodies | planets | mean size | mean minerals | with food | specials | "
        "monster ships | planets at home | nearest home (parsecs)\n");
    for (const auto& [name, enabled] : runs) {
        const sim::GalaxyOptions options = sim::galaxy_options_from(enabled);
        int made = 0, homeless = 0, max_bodies = 0;
        long long bodies = 0, planets = 0, sizes = 0, minerals = 0, food = 0, specials = 0, monsters = 0, at_home = 0,
                  homes = 0, parsecs = 0;
        for (std::uint32_t i = 0; i < 200; ++i) {
            sim::GalaxySettings s;
            s.seed = (i + 1) * 2654435761U;
            s.size = static_cast<std::uint8_t>(i % 4);
            s.age = static_cast<std::uint8_t>(i % 3);
            s.players = static_cast<std::uint8_t>(2 + i % 7);
            s.tech = static_cast<std::uint8_t>((i / 4) % 3);
            s.difficulty = 4;
            s.options = options;
            const auto g = sim::generate_galaxy(*rules, *inputs, s);
            if (!g.has_value()) {
                std::printf("%s: seed %u size %d players %d tech %d: %s\n", name.c_str(), s.seed, s.size, s.players,
                            s.tech, g.error().c_str());
                continue;
            }
            ++made;
            std::set<int> home_stars;
            for (const std::int32_t hp : g->home_planets) {
                if (hp < 0) {
                    ++homeless;
                    continue;
                }
                home_stars.insert(g->planets[static_cast<std::size_t>(hp)].star);
            }
            homeless += static_cast<int>(s.players) - static_cast<int>(g->home_planets.size());
            max_bodies = std::max(max_bodies, static_cast<int>(g->planets.size()));
            bodies += static_cast<long long>(g->planets.size());
            for (const sim::GeneratedPlanet& p : g->planets) {
                if (p.kind == 3) {
                    ++planets;
                    sizes += p.size;
                    minerals += p.minerals;
                    food += p.food > 0 ? 1 : 0;
                }
            }
            for (const sim::GeneratedStar& star : g->stars) {
                specials += (star.special != 0 ? 1 : 0) + (star.wormhole > 0 ? 1 : 0);
            }
            monsters += g->monster_ships;
            for (const int a : home_stars) {
                const sim::GeneratedStar& star = g->stars[static_cast<std::size_t>(a)];
                for (const std::int16_t o : star.orbits) {
                    at_home += o >= 0 && g->planets[static_cast<std::size_t>(o)].kind == 3 ? 1 : 0;
                }
                long long nearest = -1;
                for (const int b : home_stars) {
                    const sim::GeneratedStar& other = g->stars[static_cast<std::size_t>(b)];
                    const long long dx = star.x - other.x, dy = star.y - other.y;
                    if (a != b && (nearest < 0 || dx * dx + dy * dy < nearest)) {
                        nearest = dx * dx + dy * dy;
                    }
                }
                long long q = 0;
                while (900 * q * q < nearest) {
                    ++q;
                }
                parsecs += q;
                ++homes;
            }
        }
        const auto mean = [&](long long v, long long n) {
            return n > 0 ? static_cast<double>(v) / static_cast<double>(n) : 0.0;
        };
        std::printf("%s | %d | %d | %.1f (max %d) | %.1f | %.2f | %.2f | %.1f | %.1f | %.2f | %.2f | %.2f\n",
                    name.c_str(), made, homeless, mean(bodies, made), max_bodies, mean(planets, made),
                    mean(sizes, planets), mean(minerals, planets), mean(food, made), mean(specials, made),
                    mean(monsters, made), mean(at_home, homes), mean(parsecs, homes));
        CHECK(made == 200);
        CHECK(homeless == 0);
    }
}
