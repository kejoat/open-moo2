// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The repairs of the galaxy (#880, #881, #882) over many seeds with a player's data. Hidden; run it as
//   OPENMOO2_COUNT_DATA=<install folder> openmoo2_tests "[.galaxy-seeds]"
// 1000 galaxies per map size, number of stars and number of empires; it prints one line for each and fails when a
// galaxy is not made or a promise is broken. The time per galaxy shows that no loop runs on.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/content/data_files.hpp"
#include "openmoo2/content/galaxy_inputs.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"

using namespace openmoo2;

namespace {

// The player's data folder, empty when it is not set.
std::string data_folder() {
#ifdef _WIN32
    char* buffer = nullptr;
    std::size_t length = 0;
    std::string value;
    if (_dupenv_s(&buffer, &length, "OPENMOO2_COUNT_DATA") == 0 && buffer != nullptr) {
        value = buffer;
        std::free(buffer);  // NOLINT(cppcoreguidelines-no-malloc,cppcoreguidelines-owning-memory)
    }
    return value;
#else
    const char* v = std::getenv("OPENMOO2_COUNT_DATA");  // NOLINT(concurrency-mt-unsafe): read once in a test
    return v == nullptr ? std::string{} : std::string{v};
#endif
}

// What a run of galaxies has: stars with a one-way wormhole, homes without a planet to settle nearby, and more.
struct Counts {
    int made = 0, failed = 0, one_way = 0, no_neighbour = 0, only_rivals = 0, changed = 0, marks = 0;
    double slowest = 0;  // seconds
    Counts& operator+=(const Counts& b) {
        made += b.made;
        failed += b.failed;
        one_way += b.one_way;
        no_neighbour += b.no_neighbour;
        only_rivals += b.only_rivals;
        changed += b.changed;
        marks += b.marks;
        slowest = std::max(slowest, b.slowest);
        return *this;
    }
};

// Counts one galaxy into `c`.
void count(const sim::GeneratedGalaxy& g, Counts& c) {
    const int n = static_cast<int>(g.stars.size());
    const auto at = [&](int i) -> const sim::GeneratedStar& { return g.stars[static_cast<std::size_t>(i)]; };
    std::map<int, int> homes;  // star, empire
    for (std::size_t p = 0; p < g.home_planets.size(); ++p) {
        homes[g.planets[static_cast<std::size_t>(g.home_planets[p])].star] = static_cast<int>(p);
    }
    std::set<int> guarded;
    for (const auto& [star, owner] : g.monster_list) {
        guarded.insert(star);
    }
    for (int s = 0; s < n; ++s) {
        c.one_way += at(s).wormhole >= 0 && at(at(s).wormhole).wormhole != s ? 1 : 0;
        c.marks += at(s).in_nebula;
    }
    for (const auto& [h, owner] : homes) {
        bool open = false, free = false;
        for (int b = 0; b < n; ++b) {
            const long long dx = at(h).x - at(b).x, dy = at(h).y - at(b).y;
            if (homes.contains(b) || guarded.contains(b) || dx * dx + dy * dy > 120 * 120 ||
                sim::lane_marked(
                    n, h, b, 45, [&](int i) { return at(i).x; }, [&](int i) { return at(i).y; },
                    [&](int i) { return at(i).spectral == sim::StarClass::black_hole; })) {
                continue;
            }
            for (const auto o : at(b).orbits) {
                if (o >= 0 && g.planets[static_cast<std::size_t>(o)].kind == 3) {
                    open = true;
                    const int colony = g.planets[static_cast<std::size_t>(o)].colony;
                    free = free || colony < 0 || g.colonies[static_cast<std::size_t>(colony)].first == owner;
                }
            }
        }
        c.no_neighbour += open ? 0 : 1;
        c.only_rivals += open && !free ? 1 : 0;  // an advanced start: colonies of others on every such planet
    }
}

}  // namespace

TEST_CASE("galaxy fixes: 1000 galaxies per size, more stars and 13 empires", "[.galaxy-seeds]") {
    const std::string dir = data_folder();
    REQUIRE_FALSE(dir.empty());
    content::DataFiles files{std::filesystem::path(dir)};
    const auto inputs = content::load_galaxy_inputs(files);
    REQUIRE(inputs.has_value());
    const auto rules = content::load_galaxy_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    // A new Remake game has the other repairs of the generator, too.
    const std::vector<std::string> others{"fix.galaxy.generator_quirks", "fix.newgame.advanced_start_lists",
                                          "fix.galaxy.home_planet_minimum", "fix.galaxy.nebula_kind_repeat"};
    const std::vector<std::string> ours{"fix.galaxy.lone_wormhole", "fix.galaxy.nebula_mark",
                                        "fix.galaxy.neighbour_promise"};
    struct Run {
        const char* name;
        std::vector<std::string> options;
        int most;  // empires: 0 = 2 to 8 in turn
    };
    const std::vector<Run> runs{{"normal", {}, 0},
                                {"1.5x", {"opt.galaxy.half_more_stars"}, 0},
                                {"2x", {"opt.galaxy.double_stars"}, 0},
                                {"3x", {"opt.galaxy.triple_stars"}, 0},
                                {"2x, 13 empires", {"opt.galaxy.double_stars"}, 13},
                                {"3x, 13 empires", {"opt.galaxy.triple_stars"}, 13}};
    std::printf(
        "| Size | Map | Fixes | Made | Not made | One-way wormholes | Homes without a neighbour | only rivals' | "
        "Galaxies changed | Stars in nebulae | Slowest (s) |\n");
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (const Run& run : runs) {
            if (run.most == 13 && size < 2) {
                continue;  // no room
            }
            // Eight parts side by side; each makes every galaxy without and with the three repairs.
            std::vector<std::future<std::array<Counts, 2>>> parts;
            for (std::uint32_t part = 0; part < 8; ++part) {
                parts.push_back(std::async(std::launch::async, [&, part] {
                    std::array<Counts, 2> out{};
                    for (std::uint32_t i = part; i < 1000; i += 8) {
                        sim::GalaxySettings s;
                        s.seed = (i + 1) * 2654435761U;
                        s.size = size;
                        s.age = static_cast<std::uint8_t>(i % 3);
                        s.players = static_cast<std::uint8_t>(run.most > 0 ? static_cast<std::uint32_t>(run.most)
                                                                           : 2U + i % (size == 0 ? 4U : 7U));
                        s.tech = static_cast<std::uint8_t>((i / 4) % 3);
                        s.difficulty = static_cast<std::uint8_t>(i % 5);
                        std::uint64_t draws = 0;
                        for (std::size_t on = 0; on < 2; ++on) {
                            std::vector<std::string> ids = run.options;
                            ids.insert(ids.end(), others.begin(), others.end());
                            if (on == 1) {
                                ids.insert(ids.end(), ours.begin(), ours.end());
                            }
                            s.options = sim::galaxy_options_from(ids);
                            const auto start = std::chrono::steady_clock::now();
                            const auto g = sim::generate_galaxy(*rules, *inputs, s);
                            const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
                            out[on].slowest = std::max(out[on].slowest, took.count());
                            if (!g.has_value()) {
                                ++out[on].failed;
                                continue;
                            }
                            ++out[on].made;
                            count(*g, out[on]);
                            out[on].changed += on == 1 && g->draws != draws ? 1 : 0;
                            draws = g->draws;
                        }
                    }
                    return out;
                }));
            }
            std::array<Counts, 2> all{};
            for (auto& part : parts) {
                const auto got = part.get();
                all[0] += got[0];
                all[1] += got[1];
            }
            for (std::size_t on = 0; on < 2; ++on) {
                const Counts& c = all[on];
                std::printf("| %d | %s | %s | %d | %d | %d | %d | %d | %d | %d | %.2f |\n", size, run.name,
                            on == 1 ? "on" : "off", c.made, c.failed, c.one_way, c.no_neighbour, c.only_rivals,
                            c.changed, c.marks, c.slowest);
            }
            CHECK(all[1].failed == all[0].failed);
            CHECK(all[1].one_way == 0);
            CHECK(all[1].no_neighbour == 0);
        }
    }
}
