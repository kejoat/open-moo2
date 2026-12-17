// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Galaxy generator and rule tables with synthetic inputs (no game data). The parity test against the original is
// data-gated: galaxy_parity_test.cpp.
#include "openmoo2/sim/galaxy_generator.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include "openmoo2/content/rule_set.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

fs::path rules_root() {
    return fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules";
}

sim::GalaxyRules classic_rules() {
    const auto r = content::load_galaxy_rules(rules_root());
    REQUIRE(r.has_value());
    return *r;
}

// Invented inputs: 829 made-up names, a made-up font, nebula masks with a filled corner.
sim::GalaxyInputs synthetic_inputs() {
    sim::GalaxyInputs in;
    for (int i = 0; i < 829; ++i) {
        std::string name = "Star" + std::to_string(i);
        if (i % 5 == 0) {
            name += "-long-name";
        }
        in.star_names.push_back(name);
    }
    for (auto& f : in.fonts) {
        f.spacing = 1;
        for (std::size_t c = 0; c < 256; ++c) {
            f.advance[c] = static_cast<std::uint8_t>(3 + (c % 4));
        }
    }
    in.nebula_width = 120;
    in.nebula_height = 100;
    for (auto& m : in.nebula_masks) {
        m.assign(16 + 40 * 40, 0);
        m[0] = 40;  // width 40, height 40 (little endian)
        m[2] = 40;
        for (std::size_t k = 16; k < m.size(); ++k) {
            m[k] = (k % 3 == 0) ? 9 : 0;
        }
    }
    return in;
}

sim::GalaxySettings settings(std::uint32_t seed, std::uint8_t size, std::uint8_t players) {
    sim::GalaxySettings s;
    s.seed = seed;
    s.size = size;
    s.players = players;
    return s;
}

}  // namespace

TEST_CASE("galaxy rules: the shipped Classic table loads and validates", "[galaxy][rules]") {
    const auto r = classic_rules();
    CHECK(r.size[0][0] == 20);
    CHECK(r.size[3][0] == 71);
    CHECK(r.special_none_limit == 64);
    CHECK(r.body_count[9][4] == 4);
    CHECK(r.climate_weights_organic[1][0] == 40);
}

TEST_CASE("galaxy rules: bad tables give errors with file and entry", "[galaxy][rules]") {
    auto set = content::load_rule_set(rules_root(), content::kClassicRuleSet);
    REQUIRE(set.has_value());
    auto broken = *set;
    broken.tables.at("galaxy.size_limits").values[4] = 9;
    const auto r = sim::GalaxyRules::from_rule_file(broken);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().find("galaxy.size_limits") != std::string::npos);
    CHECK(r.error().find("galaxy.rules:") != std::string::npos);

    auto missing = *set;
    missing.tables.erase("galaxy.zone");
    const auto m = sim::GalaxyRules::from_rule_file(missing);
    REQUIRE_FALSE(m.has_value());
    CHECK(m.error().find("'galaxy.zone' is missing") != std::string::npos);

    auto range = *set;
    range.tables.at("galaxy.gravity").values[0] = 3;
    const auto g = sim::GalaxyRules::from_rule_file(range);
    REQUIRE_FALSE(g.has_value());
    CHECK(g.error().find("row 1 column 1: 3 is outside 0..2") != std::string::npos);
}

TEST_CASE("galaxy rules: a modern overlay changes a value, classic stays", "[galaxy][rules]") {
    const auto tmp = fs::temp_directory_path() / ("openmoo2-rules-" + std::to_string(std::rand()));
    fs::create_directories(tmp / "opt-test");
    fs::copy(rules_root() / "classic-1.31", tmp / "classic-1.31", fs::copy_options::recursive);
    {
        std::ofstream o(tmp / "opt-test" / "galaxy.rules");
        o << "openmoo2-rules 1\nruleset opt-test\nextends classic-1.31\nvalue galaxy.special_none_limit 80\n";
    }
    const auto classic = content::load_galaxy_rules(tmp);
    const auto modern = content::load_galaxy_rules(tmp, content::kClassicRuleSet, {"opt-test"});
    REQUIRE(classic.has_value());
    REQUIRE(modern.has_value());
    CHECK(classic->special_none_limit == 64);
    CHECK(modern->special_none_limit == 80);
    CHECK_FALSE(content::load_galaxy_rules(tmp, content::kClassicRuleSet, {"opt-missing"}).has_value());
    fs::remove_all(tmp);
}

TEST_CASE("galaxy generator: same seed gives the same galaxy, other seeds differ", "[galaxy]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    const auto a = sim::generate_galaxy(rules, in, settings(0x1234, 0, 2));
    const auto b = sim::generate_galaxy(rules, in, settings(0x1234, 0, 2));
    const auto c = sim::generate_galaxy(rules, in, settings(0x4321, 0, 2));
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    REQUIRE(c.has_value());
    CHECK(a->draws == b->draws);
    CHECK(a->draws > 800);  // the name shuffle alone is 1658 draws
    REQUIRE(a->stars.size() == b->stars.size());
    for (std::size_t i = 0; i < a->stars.size(); ++i) {
        CHECK(a->stars[i].x == b->stars[i].x);
        CHECK(a->stars[i].y == b->stars[i].y);
        CHECK(a->stars[i].orbits == b->stars[i].orbits);
    }
    bool differs = false;
    for (std::size_t i = 0; i < a->stars.size(); ++i) {
        differs = differs || a->stars[i].x != c->stars[i].x || a->stars[i].y != c->stars[i].y;
    }
    CHECK(differs);
}

TEST_CASE("galaxy generator: structure of a generated galaxy", "[galaxy]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    for (std::uint8_t size = 0; size < 4; ++size) {
        const std::uint8_t players = size == 0 ? 2 : 4;
        const auto g = sim::generate_galaxy(rules, in, settings(0xABCD00U + size, size, players));
        REQUIRE(g.has_value());
        CHECK(g->stars.size() == static_cast<std::size_t>(rules.size[size][0]));
        CHECK(g->width == rules.size[size][3]);
        std::set<int> names;
        int orion = 0;
        int homes = 0;
        for (const auto& s : g->stars) {
            CHECK(s.x >= 0);
            CHECK(s.y >= 0);
            CHECK(s.x < g->width);
            CHECK(s.y < g->height);
            CHECK(names.insert(s.name_index).second);
            orion += s.special == 11 ? 1 : 0;
            for (const auto o : s.orbits) {
                CHECK(o < static_cast<int>(g->planets.size()));
            }
        }
        CHECK(orion == 1);
        CHECK(g->stars[0].special == 11);  // Orion is always star 0
        CHECK(g->home_planets.size() == players);
        for (const auto p : g->home_planets) {
            REQUIRE(p >= 0);
            const auto& pl = g->planets[static_cast<std::size_t>(p)];
            CHECK(pl.kind == 3);
            CHECK(pl.size == 2);  // plain traits: medium home world
            CHECK((pl.climate == 8 || pl.climate == 5));
            ++homes;
        }
        CHECK(homes == players);
    }
}

TEST_CASE("galaxy generator: settings and inputs are validated", "[galaxy]") {
    const auto rules = classic_rules();
    auto in = synthetic_inputs();
    CHECK_FALSE(sim::generate_galaxy(rules, in, settings(1, 4, 2)).has_value());
    CHECK_FALSE(sim::generate_galaxy(rules, in, settings(1, 0, 9)).has_value());
    auto s = settings(1, 0, 2);
    s.races.resize(3);
    const auto r = sim::generate_galaxy(rules, in, s);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().find("races: 3 given for 2 players") != std::string::npos);
    in.star_names.resize(5);
    const auto n = sim::generate_galaxy(rules, in, settings(1, 0, 2));
    REQUIRE_FALSE(n.has_value());
    CHECK(n.error().find("at least 20 are needed") != std::string::npos);
}

TEST_CASE("galaxy generator: a changed rule value changes the galaxy", "[galaxy]") {
    auto rules = classic_rules();
    const auto in = synthetic_inputs();
    const auto classic = sim::generate_galaxy(rules, in, settings(77, 1, 3));
    rules.body_count = {};  // no star gets any body: the home step has to build everything
    const auto bare = sim::generate_galaxy(rules, in, settings(77, 1, 3));
    REQUIRE(classic.has_value());
    REQUIRE(bare.has_value());
    CHECK(bare->planets.size() < classic->planets.size());
}

// ---- map generator options (opt.galaxy.*, issue #169) --------------------------------------------------------------

namespace {

constexpr std::array<std::uint32_t, 6> kOptionSeeds{0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666};

sim::GeneratedGalaxy make(std::uint32_t seed, const sim::GalaxyOptions& opts, std::uint8_t size = 3,
                          std::uint8_t players = 4, std::uint8_t difficulty = 4) {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    auto s = settings(seed, size, players);
    s.difficulty = difficulty;
    s.options = opts;
    auto g = sim::generate_galaxy(rules, in, s);
    REQUIRE(g.has_value());
    return *g;
}

// Runs `check` on every seed with the option on; `seen_off` must be true for at least one seed with it off, so the
// test proves that the option, not the seed, removed the feature.
template <class Set, class Seen, class Check>
void option_case(Set set, Seen seen_off, Check check) {
    bool baseline_has_feature = false;
    for (const auto seed : kOptionSeeds) {
        baseline_has_feature = baseline_has_feature || seen_off(make(seed, {}));
        sim::GalaxyOptions o;
        set(o);
        check(make(seed, o));
    }
    CHECK(baseline_has_feature);
}

int parsecs_between(const sim::GeneratedStar& a, const sim::GeneratedStar& b) {
    const std::int64_t d2 =
        static_cast<std::int64_t>(a.x - b.x) * (a.x - b.x) + static_cast<std::int64_t>(a.y - b.y) * (a.y - b.y);
    int q = 0;
    while (900 * static_cast<std::int64_t>(q) * q < d2) {
        ++q;
    }
    return q;
}

int planets_at(const sim::GeneratedGalaxy& g, const sim::GeneratedStar& s) {
    int n = 0;
    for (const auto o : s.orbits) {
        n += (o >= 0 && g.planets[static_cast<std::size_t>(o)].kind == 3) ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST_CASE("galaxy options: all off is the original generator", "[galaxy][options]") {
    CHECK_FALSE(sim::GalaxyOptions{}.any());
    CHECK_FALSE(sim::galaxy_options_from({"fix.popup.colony_ship_count", "opt.view.cloaked_ships_stay_hidden"}).any());
    const auto on = sim::galaxy_options_from({"opt.galaxy.no_orion"});
    CHECK(on.no_orion);
    CHECK_FALSE(on.no_wormholes);
    const auto a = make(0x1111, {});
    const auto b = make(0x1111, sim::galaxy_options_from({}));
    CHECK(a.draws == b.draws);
    CHECK(a.stars.size() == b.stars.size());
}

TEST_CASE("galaxy options: no black holes", "[galaxy][options]") {
    const auto has = [](const sim::GeneratedGalaxy& g) {
        return std::any_of(g.stars.begin(), g.stars.end(),
                           [](const auto& s) { return s.spectral == sim::StarClass::black_hole; });
    };
    option_case([](auto& o) { o.no_black_holes = true; }, has, [&](const auto& g) { CHECK_FALSE(has(g)); });
}

TEST_CASE("galaxy options: no nebulae", "[galaxy][options]") {
    option_case([](auto& o) { o.no_nebulae = true; }, [](const auto& g) { return !g.nebulae.empty(); },
                [](const auto& g) {
                    CHECK(g.nebulae.empty());
                    for (const auto& s : g.stars) {
                        CHECK(s.in_nebula == 0);
                    }
                });
}

TEST_CASE("galaxy options: no Orion system", "[galaxy][options]") {
    const auto count = [](const sim::GeneratedGalaxy& g) {
        return std::count_if(g.stars.begin(), g.stars.end(), [](const auto& s) { return s.special == 11; });
    };
    option_case([](auto& o) { o.no_orion = true; }, [&](const auto& g) { return count(g) == 1; },
                [&](const auto& g) {
                    CHECK(count(g) == 0);
                    CHECK(g.stars.size() == 71);
                    CHECK(g.home_planets.size() == 4);
                    for (const auto& m : g.monster_list) {
                        CHECK(m.second != 9);  // no guardian ship
                    }
                });
}

TEST_CASE("galaxy options: no wormholes", "[galaxy][options]") {
    const auto count = [](const sim::GeneratedGalaxy& g) {
        return std::count_if(g.stars.begin(), g.stars.end(), [](const auto& s) { return s.wormhole >= 0; });
    };
    option_case([](auto& o) { o.no_wormholes = true; }, [&](const auto& g) { return count(g) > 0; },
                [&](const auto& g) { CHECK(count(g) == 0); });
}

TEST_CASE("galaxy options: no splinter worlds", "[galaxy][options]") {
    const auto count = [](const sim::GeneratedGalaxy& g) {
        return std::count_if(g.planets.begin(), g.planets.end(), [](const auto& p) { return p.special == 7; });
    };
    option_case([](auto& o) { o.no_splinter_worlds = true; }, [&](const auto& g) { return count(g) > 0; },
                [&](const auto& g) {
                    CHECK(count(g) == 0);
                    for (const auto& s : g.stars) {
                        CHECK(s.special != 7);
                    }
                });
}

TEST_CASE("galaxy options: no space monsters", "[galaxy][options]") {
    const auto count = [](const sim::GeneratedGalaxy& g) {
        return std::count_if(g.monster_list.begin(), g.monster_list.end(),
                             [](const auto& m) { return m.second >= 10 && m.second <= 14; });
    };
    option_case([](auto& o) { o.no_space_monsters = true; }, [&](const auto& g) { return count(g) > 0; },
                [&](const auto& g) {
                    CHECK(count(g) == 0);
                    CHECK(g.monster_list.size() <= 1);  // at most the Orion guardian
                });
}

TEST_CASE("galaxy options: stronger neighbour planet", "[galaxy][options]") {
    // Every home has a non-home star within 4 parsecs whose first planet is at least large and mineral rich.
    const auto strong_homes = [](const sim::GeneratedGalaxy& g) {
        int n = 0;
        for (const auto hp : g.home_planets) {
            const auto& home = g.stars[g.planets[static_cast<std::size_t>(hp)].star];
            bool found = false;
            for (std::size_t i = 1; i < g.stars.size(); ++i) {
                const auto& s = g.stars[i];
                if (&s == &home || s.owner >= 0 || parsecs_between(home, s) > 4) {
                    continue;
                }
                for (const auto o : s.orbits) {
                    if (o >= 0) {
                        const auto& p = g.planets[static_cast<std::size_t>(o)];
                        found = found || (p.kind == 3 && p.size >= 3 && p.minerals >= 3);
                    }
                }
            }
            n += found ? 1 : 0;
        }
        return n;
    };
    int off = 0;
    int on = 0;
    int homes = 0;
    for (const auto seed : kOptionSeeds) {
        sim::GalaxyOptions o;
        o.rich_neighbour_planet = true;
        off += strong_homes(make(seed, {}));
        const auto g = make(seed, o);
        on += strong_homes(g);
        homes += static_cast<int>(g.home_planets.size());
    }
    CHECK(on > off);
    CHECK(on * 4 >= homes * 3);  // a later home or the food world step may still change a neighbour
}

TEST_CASE("galaxy options: richer home systems", "[galaxy][options]") {
    const auto min_planets = [](const sim::GeneratedGalaxy& g) {
        int m = 99;
        for (const auto hp : g.home_planets) {
            m = std::min(m, planets_at(g, g.stars[g.planets[static_cast<std::size_t>(hp)].star]));
        }
        return m;
    };
    int off_min = 99;
    for (const auto seed : kOptionSeeds) {
        sim::GalaxyOptions o;
        o.richer_home_systems = true;
        off_min = std::min(off_min, min_planets(make(seed, {}, 1, 5)));
        CHECK(min_planets(make(seed, o, 1, 5)) >= 4);
    }
    CHECK(off_min < 4);
}

TEST_CASE("galaxy options: several together keep a valid galaxy", "[galaxy][options]") {
    sim::GalaxyOptions o;
    o.no_black_holes = o.no_nebulae = o.no_orion = o.no_wormholes = o.no_splinter_worlds = o.no_space_monsters = true;
    o.rich_neighbour_planet = o.richer_home_systems = true;
    CHECK(o.any());
    for (const auto seed : kOptionSeeds) {
        for (std::uint8_t size = 0; size < 4; ++size) {
            const auto g = make(seed, o, size, size == 0 ? 2 : 5);
            CHECK(g.home_planets.size() == (size == 0 ? 2U : 5U));
        }
    }
}

TEST_CASE("fix.galaxy.home_planet_minimum: every home system gets at least 2 planets", "[galaxy][options]") {
    const auto min_planets = [](const sim::GeneratedGalaxy& g) {
        int m = 99;
        for (const auto hp : g.home_planets) {
            m = std::min(m, planets_at(g, g.stars[g.planets[static_cast<std::size_t>(hp)].star]));
        }
        return m;
    };
    CHECK(sim::galaxy_options_from({"fix.galaxy.home_planet_minimum"}).home_planet_minimum);
    CHECK_FALSE(sim::galaxy_options_from({}).home_planet_minimum);
    sim::GalaxyOptions o;
    o.home_planet_minimum = true;
    int deficient = 0;
    int same = 0;
    for (std::uint32_t seed = 1; seed <= 150; ++seed) {
        const std::uint8_t size = static_cast<std::uint8_t>(seed % 4);
        const std::uint8_t players = size == 0 ? 2 : 5;
        const auto off = make(seed, {}, size, players);
        const auto on = make(seed, o, size, players);
        CHECK(min_planets(on) >= 2);
        deficient += min_planets(off) < 2 ? 1 : 0;
        // A top-up happens during the home step; later steps may still add planets, so only some galaxies differ.
        same += (on.planets.size() == off.planets.size() && on.home_planets == off.home_planets) ? 1 : 0;
    }
    CHECK(deficient > 0);  // the 1.31 rule does leave a home system below 2 planets: the option, not the seed, fixes it
    CHECK(same > 0);       // and the rule leaves galaxies alone where the 1.31 attempts already reach 2
}
