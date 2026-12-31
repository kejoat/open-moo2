// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Galaxy generator and rule tables with synthetic inputs (no game data). The parity test against the original is
// data-gated: galaxy_parity_test.cpp.
#include "openmoo2/sim/galaxy_generator.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <tuple>

#include "../test_tmp.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The repository's rule tables.
fs::path rules_root() {
    return fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules";
}

// The classic galaxy tables from data/rules.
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

// Settings for one generated galaxy.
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
    CHECK(g.error().find("'galaxy.gravity.0.0': 3 is outside 0..2") != std::string::npos);
}

TEST_CASE("galaxy rules: a modern overlay changes a value, classic stays", "[galaxy][rules]") {
    const auto tmp = test::unique_root("openmoo2-rules");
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

TEST_CASE("galaxy generator: a planet made for a taken orbit leaves its first copy behind the table", "[galaxy]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    int galaxies = 0;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        const auto g = sim::generate_galaxy(rules, in, settings(seed * 7919U, 1, 7));
        REQUIRE(g.has_value());
        galaxies += g->planet_leftovers.empty() ? 0 : 1;
        for (const auto& left : g->planet_leftovers) {
            CHECK(left.kind == 3);
            CHECK(left.colony == -1);
            // The body of that orbit is this planet (an orbit's record exists once).
            const auto same = [&left](const sim::GeneratedPlanet& p) {
                return p.star == left.star && p.orbit == left.orbit;
            };
            CHECK(std::ranges::count_if(g->planets, same) == 1);
        }
    }
    CHECK(galaxies > 0);
    CHECK(galaxies < 60);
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
    CHECK_FALSE(sim::generate_galaxy(rules, in, settings(1, 0, 14)).has_value());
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

// Seeds for the tests of the map options.
constexpr std::array<std::uint32_t, 6> kOptionSeeds{0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0x6666};

// A galaxy from made-up inputs with the given options.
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

// Distance of two stars in parsecs, as the tests check it.
int parsecs_between(const sim::GeneratedStar& a, const sim::GeneratedStar& b) {
    const std::int64_t d2 =
        static_cast<std::int64_t>(a.x - b.x) * (a.x - b.x) + static_cast<std::int64_t>(a.y - b.y) * (a.y - b.y);
    int q = 0;
    while (900 * static_cast<std::int64_t>(q) * q < d2) {
        ++q;
    }
    return q;
}

// Number of orbits of a star that hold a planet (kind 3).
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
    int least = 99;
    for (std::uint32_t seed = 1; seed <= 150; ++seed) {
        const std::uint8_t size = static_cast<std::uint8_t>(seed % 4);
        const std::uint8_t players = size == 0 ? 2 : 5;
        const auto off = make(seed, {}, size, players);
        const auto on = make(seed, o, size, players);
        CHECK(min_planets(on) >= 2);
        deficient += min_planets(off) < 2 ? 1 : 0;
        least = std::min(least, min_planets(off));
        // A top-up happens during the home step; later steps may still add planets, so only some galaxies differ.
        same += (on.planets.size() == off.planets.size() && on.home_planets == off.home_planets) ? 1 : 0;
    }
    CHECK(deficient > 0);  // the 1.31 rule does leave a home system below 2 planets: the option, not the seed, fixes it
    CHECK(same > 0);       // and the rule leaves galaxies alone where the 1.31 attempts already reach 2
    // The number that the texts of the two options for home systems name (#1486).
    CHECK(least == 1);
    for (const std::string_view id : {"opt.galaxy.five_planet_homes", "opt.galaxy.richer_home_systems"}) {
        INFO(id);
        const sim::RuleOptionDef* def = sim::find_rule_option(sim::rule_option_registry(), id);
        REQUIRE(def != nullptr);
        CHECK(def->help_en.find("can end with only 1 planet.") != std::string_view::npos);
        CHECK(def->help_de.find("kann am Ende nur 1 Planeten haben.") != std::string_view::npos);
    }
    // The galaxy window says the same about the step "Original" (#1703).
    const sim::GalaxySetting* setting = sim::galaxy_setting_of("opt.galaxy.richer_home_systems");
    REQUIRE(setting != nullptr);
    CHECK(setting->help_en.find("can be only one. With the bug fix") != std::string_view::npos);
    CHECK(setting->help_de.find("kann es nur einer sein. Mit der Korrektur") != std::string_view::npos);
    // The fix it points to is named as the rules window names it.
    const sim::RuleOptionDef* fix =
        sim::find_rule_option(sim::rule_option_registry(), "fix.galaxy.home_planet_minimum");
    REQUIRE(fix != nullptr);
    CHECK(setting->help_en.find(fix->name_en) != std::string_view::npos);
    CHECK(setting->help_de.find(fix->name_de) != std::string_view::npos);
}

// ---- generator fixes (#239): off = the original's slips, on = what was meant
// ------------------------------------------

TEST_CASE("galaxy fixes: no two nebulae look the same", "[galaxy][fixes]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    int repeats = 0;
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        auto s = settings(seed * 7919U, 3, 4);
        const auto kinds_repeat = [&] {
            const auto g = sim::generate_galaxy(rules, in, s);
            REQUIRE(g.has_value());
            std::set<int> kinds;
            for (const auto& n : g->nebulae) {
                kinds.insert(n.kind);
            }
            return kinds.size() != g->nebulae.size();
        };
        repeats += kinds_repeat() ? 1 : 0;
        s.options.distinct_nebula_kinds = true;
        CHECK_FALSE(kinds_repeat());
    }
    CHECK(repeats > 0);
}

TEST_CASE("galaxy fixes: the food world of a home lies near that home", "[galaxy][fixes]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    std::array<int, 2> far{};
    for (std::uint32_t seed = 1; seed <= 80; ++seed) {
        auto s = settings(seed * 104729U, static_cast<std::uint8_t>(seed % 4), 8);
        s.age = 0;
        for (const bool fix : {false, true}) {
            s.options.fix_generator_quirks = fix;
            const auto g = sim::generate_galaxy(rules, in, s);
            if (!g) {
                FAIL(g.error());
            }
            for (std::size_t p = 0; p < g->food_worlds.size(); ++p) {
                if (g->food_worlds[p] < 0 || g->home_planets[p] < 0) {
                    continue;
                }
                const auto& food = g->stars[static_cast<std::size_t>(g->food_worlds[p])];
                const auto& home = g->stars[g->planets[static_cast<std::size_t>(g->home_planets[p])].star];
                const int dx = food.x - home.x;
                const int dy = food.y - home.y;
                const int reach = 30 * rules.home_food_parsecs;
                far[fix ? 1 : 0] += dx * dx + dy * dy > reach * reach ? 1 : 0;
            }
        }
    }
    INFO(far[0] << " / " << far[1]);
    CHECK(far[0] > 0);
    CHECK(far[1] == 0);
}

TEST_CASE("galaxy fixes: monsters keep their distance on a larger map", "[galaxy][fixes]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    std::array<long long, 2> nearest{};
    std::array<int, 2> count{};
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        auto s = settings(seed * 15485863U, 3, 3);
        s.difficulty = 4;
        for (const bool fix : {false, true}) {
            s.options.fix_generator_quirks = fix;
            const auto g = sim::generate_galaxy(rules, in, s);
            REQUIRE(g.has_value());
            long long best = -1;
            for (std::size_t a = 0; a < g->monster_list.size(); ++a) {
                for (std::size_t b = a + 1; b < g->monster_list.size(); ++b) {
                    if (g->monster_list[a].second == 9 || g->monster_list[b].second == 9) {
                        continue;  // the guardian has its fixed star
                    }
                    const auto& u = g->stars[static_cast<std::size_t>(g->monster_list[a].first)];
                    const auto& v = g->stars[static_cast<std::size_t>(g->monster_list[b].first)];
                    const long long d2 = 1LL * (u.x - v.x) * (u.x - v.x) + 1LL * (u.y - v.y) * (u.y - v.y);
                    best = best < 0 ? d2 : std::min(best, d2);
                }
            }
            if (best >= 0) {
                nearest[fix ? 1 : 0] += best;
                ++count[fix ? 1 : 0];
            }
        }
    }
    INFO(nearest[0] << "/" << count[0] << " " << nearest[1] << "/" << count[1]);
    REQUIRE(count[0] > 0);
    REQUIRE(count[1] > 0);
    CHECK(nearest[1] / count[1] > nearest[0] / count[0]);
}

TEST_CASE("galaxy fixes: every empire of an advanced start gets the same number of colonies", "[galaxy][fixes]") {
    auto rules = classic_rules();
    rules.advanced.reach_percent = 25;  // a short reach: empires run out of planets in the middle of a round
    rules.advanced.near_parsecs = 2;
    const auto in = synthetic_inputs();
    std::array<int, 2> uneven{};
    std::array<int, 2> failed{};
    for (std::uint32_t seed = 1; seed <= 80; ++seed) {
        auto s =
            settings(seed * 32452843U, static_cast<std::uint8_t>(seed % 4), static_cast<std::uint8_t>(2 + seed % 7));
        s.tech = 2;
        for (const bool fix : {false, true}) {
            s.options.fix_advanced_start_lists = fix;
            const auto g = sim::generate_galaxy(rules, in, s);
            if (!g) {
                ++failed[fix ? 1 : 0];
                continue;
            }
            std::array<int, 8> n{};
            std::set<int> planets;
            for (const auto& [owner, planet] : g->colonies) {
                ++n[static_cast<std::size_t>(owner)];
                planets.insert(planet);
            }
            CHECK(planets.size() == g->colonies.size());
            for (std::size_t p = 1; p < s.players; ++p) {
                if (n[p] != n[0]) {
                    ++uneven[fix ? 1 : 0];
                    break;
                }
            }
        }
    }
    INFO("uneven " << uneven[0] << " / " << uneven[1] << ", failed " << failed[0] << " / " << failed[1]);
    CHECK(uneven[0] > 0);
    CHECK(uneven[1] == 0);
    CHECK(failed[1] == 0);
}

// The stars, planets and draws are the same; `skip` clears what may differ.
template <class Skip>
bool same_but(sim::GeneratedGalaxy a, sim::GeneratedGalaxy b, Skip skip) {
    for (auto* g : {&a, &b}) {
        for (auto& s : g->stars) {
            skip(s);
        }
    }
    const auto star = [](const sim::GeneratedStar& s) {
        return std::tuple{s.name_index, s.x,        s.y,      s.size,          s.owner,   s.picture,  s.spectral,
                          s.special,    s.wormhole, s.orbits, s.blocked_lanes, s.visited, s.in_nebula};
    };
    const auto planet = [](const sim::GeneratedPlanet& p) {
        return std::tuple{p.colony,  p.star,    p.orbit,    p.kind, p.size,  p.gravity, p.zone,
                          p.climate, p.picture, p.minerals, p.food, p.farms, p.special};
    };
    return a.draws == b.draws && a.rng_after == b.rng_after && a.home_planets == b.home_planets &&
           a.monster_list == b.monster_list && a.colonies == b.colonies &&
           std::ranges::equal(a.stars, b.stars, {}, star, star) &&
           std::ranges::equal(a.planets, b.planets, {}, planet, planet);
}

TEST_CASE("galaxy fixes: no wormhole without a partner (#880)", "[galaxy][fixes]") {
    CHECK(sim::galaxy_options_from({"fix.galaxy.lone_wormhole"}).fix_lone_wormhole);
    CHECK_FALSE(sim::galaxy_options_from({}).fix_lone_wormhole);
    sim::GalaxyOptions o;
    o.fix_lone_wormhole = true;
    CHECK(o.any());
    // Stars whose wormhole goes one way: only the mark 0 of 1.31 does.
    const auto one_way = [](const sim::GeneratedGalaxy& g) {
        int n = 0;
        for (std::size_t s = 0; s < g.stars.size(); ++s) {
            const int to = g.stars[s].wormhole;
            n += to >= 0 && g.stars[static_cast<std::size_t>(to)].wormhole != static_cast<int>(s) ? 1 : 0;
        }
        return n;
    };
    int before = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed) {
        const auto off = make(seed, {}, 0, 2);
        const auto on = make(seed, o, 0, 2);
        before += one_way(off);
        CHECK(one_way(on) == 0);
        CHECK(same_but(off, on, [](sim::GeneratedStar& s) { s.wormhole = std::max<std::int16_t>(s.wormhole, 0); }));
    }
    CHECK(before > 0);
}

TEST_CASE("galaxy fixes: a star lies in a nebula where the cloud is (#881)", "[galaxy][fixes]") {
    const auto rules = classic_rules();
    auto in = synthetic_inputs();
    // Pictures of 40 x 40 cells that begin at byte 20: the right half is cloud.
    for (auto& m : in.nebula_masks) {
        m.assign(20 + 40 * 40, 0);
        m[0] = m[2] = 40;
        for (std::size_t k = 0; k < 40 * 40; ++k) {
            m[20 + k] = k % 40 >= 20 ? 40 : 3;
        }
    }
    CHECK(sim::galaxy_options_from({"fix.galaxy.nebula_mark"}).fix_nebula_mark);
    int in_cloud = 0, beside = 0, wrong_before = 0;
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        auto s = settings(seed, 3, 4);
        const auto off = sim::generate_galaxy(rules, in, s);
        s.options.fix_nebula_mark = true;
        CHECK(s.options.any());
        const auto on = sim::generate_galaxy(rules, in, s);
        REQUIRE(off.has_value());
        REQUIRE(on.has_value());
        CHECK(same_but(*off, *on, [](sim::GeneratedStar& star) { star.in_nebula = 0; }));
        for (std::size_t i = 0; i < on->stars.size(); ++i) {
            const auto& star = on->stars[i];
            // Clear places only: at least 8 cells away from the edges of the cloud (60 to 120 units, 0 to 120 units).
            bool middle = false, away = true;
            for (const auto& n : on->nebulae) {
                const int dx = star.x - n.x, dy = star.y - n.y;
                middle = middle || (dx >= 84 && dx <= 96 && dy >= 24 && dy <= 96);
                away = away && (dx < 36 || dx > 144 || dy < -24 || dy > 144);
            }
            if (middle || away) {
                CHECK(star.in_nebula == (middle ? 1 : 0));
                in_cloud += middle ? 1 : 0;
                beside += away ? 1 : 0;
            }
            wrong_before += off->stars[i].in_nebula != star.in_nebula ? 1 : 0;
        }
    }
    CHECK(in_cloud > 0);
    CHECK(beside > 0);
    CHECK(wrong_before > 0);
}

TEST_CASE("galaxy fixes: every home has a planet nearby that can be settled (#882)", "[galaxy][fixes]") {
    CHECK(sim::galaxy_options_from({"fix.galaxy.neighbour_promise"}).fix_neighbour_promise);
    // Homes without a star in 4 parsecs that has a planet, no guard and no black hole on the way.
    const auto broken = [](const sim::GeneratedGalaxy& g) {
        const auto& st = g.stars;
        const int n = static_cast<int>(st.size());
        const auto at = [&](int i) -> const sim::GeneratedStar& { return st[static_cast<std::size_t>(i)]; };
        std::set<int> homes;
        for (const auto hp : g.home_planets) {
            homes.insert(g.planets[static_cast<std::size_t>(hp)].star);
        }
        return std::ranges::count_if(homes, [&](int h) {
            for (int b = 0; b < n; ++b) {
                const bool guarded = std::ranges::any_of(g.monster_list, [&](const auto& m) { return m.first == b; });
                if (homes.count(b) == 0 && !guarded && planets_at(g, at(b)) > 0 && parsecs_between(at(h), at(b)) <= 4 &&
                    !sim::lane_marked(
                        n, h, b, 45, [&](int i) { return at(i).x; }, [&](int i) { return at(i).y; },
                        [&](int i) { return at(i).spectral == sim::StarClass::black_hole; })) {
                    return false;
                }
            }
            return true;
        });
    };
    sim::GalaxyOptions o;
    o.fix_neighbour_promise = true;
    CHECK(o.any());
    long long before = 0;
    int same = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed) {
        const std::uint8_t size = static_cast<std::uint8_t>(seed % 4);
        const auto off = make(seed, {}, size, size == 0 ? 3 : 8);
        const auto on = make(seed, o, size, size == 0 ? 3 : 8);
        CHECK(broken(on) == 0);
        before += broken(off);
        if (broken(off) == 0) {  // where 1.31 keeps the promise nothing changes
            CHECK(same_but(off, on, [](sim::GeneratedStar&) {}));
            ++same;
        }
    }
    CHECK(before > 0);
    CHECK(same > 200);
}

TEST_CASE("galaxy options: the stronger neighbour planet can be settled with the repair on (#1485)",
          "[galaxy][options][fixes]") {
    // Homes without a star in 4 parsecs that is no home, has no guard and no black hole on the way, and whose first
    // planet is at least large and rich in minerals.
    const auto poor_homes = [](const sim::GeneratedGalaxy& g) {
        const int n = static_cast<int>(g.stars.size());
        const auto at = [&](int i) -> const sim::GeneratedStar& { return g.stars[static_cast<std::size_t>(i)]; };
        std::set<int> homes, guarded;
        for (const auto hp : g.home_planets) {
            homes.insert(g.planets[static_cast<std::size_t>(hp)].star);
        }
        for (const auto& m : g.monster_list) {
            guarded.insert(m.first);
        }
        const auto strong = [&](int b) {
            for (const auto o : at(b).orbits) {
                if (o >= 0 && g.planets[static_cast<std::size_t>(o)].kind == 3) {
                    const auto& p = g.planets[static_cast<std::size_t>(o)];
                    return p.size >= 3 && p.minerals >= 3;
                }
            }
            return false;
        };
        return static_cast<int>(std::ranges::count_if(homes, [&](int h) {
            for (int b = 0; b < n; ++b) {
                if (!homes.contains(b) && !guarded.contains(b) && strong(b) && parsecs_between(at(h), at(b)) <= 4 &&
                    !sim::lane_marked(
                        n, h, b, 45, [&](int i) { return at(i).x; }, [&](int i) { return at(i).y; },
                        [&](int i) { return at(i).spectral == sim::StarClass::black_hole; })) {
                    return false;
                }
            }
            return true;
        }));
    };
    // The galaxy as it was made before, which a campaign's map with a fixed seed still is.
    const auto made_before = [](std::uint32_t seed, const sim::GalaxyOptions& o, std::uint8_t size, std::uint8_t p) {
        auto s = settings(seed, size, p);
        s.difficulty = 4;
        s.options = o;
        s.rich_neighbour_any = true;
        auto g = sim::generate_galaxy(classic_rules(), synthetic_inputs(), s);
        REQUIRE(g.has_value());
        return *g;
    };
    // A number over the places of the stars and all their planets.
    const auto add = [](std::uint64_t& sum, const sim::GeneratedGalaxy& g) {
        const auto put = [&sum](int v) { sum = (sum ^ static_cast<std::uint32_t>(v)) * 1099511628211ULL; };
        for (const auto& s : g.stars) {
            put(s.x);
            put(s.y);
            put(s.special);
        }
        for (const auto& p : g.planets) {
            for (const int v : {int{p.star}, int{p.kind}, int{p.size}, int{p.minerals}, int{p.gravity}, int{p.farms}}) {
                put(v);
            }
        }
    };
    std::uint64_t sum = 14695981039346656037ULL;
    for (const bool no_orion : {false, true}) {
        INFO("without the guarded star: " << no_orion);
        sim::GalaxyOptions both;
        both.no_orion = no_orion;
        both.rich_neighbour_planet = both.fix_neighbour_promise = true;
        int poor_before = 0, homes = 0, same = 0;
        for (std::uint32_t seed = 1; seed <= 400; ++seed) {
            const std::uint8_t size = static_cast<std::uint8_t>(seed % 4);
            const std::uint8_t players = size == 0 ? 3 : 8;
            const auto old = made_before(seed, both, size, players);
            const auto now = make(seed, both, size, players);
            INFO("seed " << seed);
            CHECK(poor_homes(now) == 0);
            add(sum, old);
            poor_before += poor_homes(old);
            homes += players;
            if (poor_homes(old) == 0) {  // nothing to mend: the same galaxy
                CHECK(same_but(old, now, [](sim::GeneratedStar&) {}));
                ++same;
            }
        }
        WARN("homes without a strong planet they can settle: " << poor_before << " of " << homes << " before, " << same
                                                               << " of 400 galaxies stay the same");
        CHECK(poor_before > 0);
        CHECK(same > 0);
    }
    CHECK(sum == 0xb9deb4abc299b961ULL);  // from the program before the repair
    sim::NewGameSettings campaign;
    CHECK_FALSE(sim::make_galaxy_settings(campaign, {}, 1).rich_neighbour_any);
    CHECK_FALSE(sim::make_galaxy_settings(campaign, {}, 1).monsters_as_before);
    campaign.drawn_for = std::uint8_t{1};
    CHECK(sim::make_galaxy_settings(campaign, {}, 1).rich_neighbour_any);
    CHECK(sim::make_galaxy_settings(campaign, {}, 1).monsters_as_before);
    // One of the two alone makes the galaxy it always made.
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        for (const bool rich : {false, true}) {
            sim::GalaxyOptions one;
            (rich ? one.rich_neighbour_planet : one.fix_neighbour_promise) = true;
            CHECK(same_but(made_before(seed, one, 2, 8), make(seed, one, 2, 8), [](sim::GeneratedStar&) {}));
        }
    }
}

TEST_CASE("galaxy options: a star cluster puts the stars on the next smaller map", "[galaxy][options]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    sim::GalaxyOptions on;
    on.star_cluster = true;
    CHECK(sim::galaxy_dimensions(rules, 0, on) == sim::galaxy_dimensions(rules, 0, {}));
    for (std::uint8_t size = 1; size < 4; ++size) {
        const auto d = sim::galaxy_dimensions(rules, size, on);
        const auto smaller = sim::galaxy_dimensions(rules, static_cast<std::uint8_t>(size - 1), {});
        CHECK(d.stars == rules.size[size][0]);
        CHECK(sim::kUsualStars.at(size) == rules.size[size][0]);  // the council's own copy (#1430)
        CHECK(d.extent_x == smaller.extent_x);
        CHECK(d.extent_y == smaller.extent_y);
        CHECK(d.whole_scale == smaller.whole_scale);
        CHECK(d.scale < smaller.scale);
        for (std::uint32_t seed = 1; seed <= 12; ++seed) {
            auto s = settings(seed * 49979687U, size, 8);
            s.options = on;
            const auto g = sim::generate_galaxy(rules, in, s);
            if (!g) {
                FAIL(g.error());
            }
            CHECK(g->stars.size() == static_cast<std::size_t>(d.stars));
            std::set<std::pair<int, int>> spots;
            for (const auto& st : g->stars) {
                CHECK((st.x >= 0 && st.x <= d.extent_x && st.y >= 0 && st.y <= d.extent_y));
                spots.emplace(st.x, st.y);
            }
            CHECK(spots.size() == g->stars.size());
            CHECK(std::count(g->home_planets.begin(), g->home_planets.end(), -1) == 0);
        }
    }
    CHECK(sim::galaxy_dimensions(rules, 3, on).scale == 15);  // the values of 1.40b23's cluster
    CHECK(sim::galaxy_dimensions(rules, 3, on).whole_scale == 20);
}

// ---- the stepped settings (#169, docs/design/map-generator-options.md)
// ------------------------------------------

namespace {

// Sums over the bodies of a galaxy, to compare settings.
struct Totals {
    int bodies = 0, planets = 0, size_sum = 0, mineral_sum = 0, food = 0, specials = 0, monsters = 0, home_planets = 0;
    std::int64_t min_home_d2 = 0;
};

// The setting that has this option as a step.
const sim::GalaxySetting& setting_with(std::string_view id) {
    const sim::GalaxySetting* const found = sim::galaxy_setting_of(id);
    REQUIRE(found != nullptr);
    return *found;
}

// What one step of one setting gives over `galaxies` galaxies of 5 players (large maps); `fixed` = with the repairs of
// the generator a new game of the Remake has.
Totals totals(std::string_view setting, std::size_t step, bool fixed = false, std::uint32_t galaxies = 12) {
    std::vector<std::string> enabled;
    sim::set_galaxy_setting(enabled, setting_with(setting), step);
    if (fixed) {
        enabled.insert(enabled.end(), {"fix.galaxy.generator_quirks", "fix.galaxy.neighbour_promise"});
    }
    const sim::GalaxyOptions options = sim::galaxy_options_from(enabled);
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    Totals t;
    for (std::uint32_t seed = 1; seed <= galaxies; ++seed) {
        auto s = settings(seed * 7919, 2, 5);
        s.difficulty = 4;
        s.options = options;
        const auto g = sim::generate_galaxy(rules, in, s);
        REQUIRE(g.has_value());
        REQUIRE(g->home_planets.size() == 5);
        t.bodies += static_cast<int>(g->planets.size());
        for (const sim::GeneratedPlanet& p : g->planets) {
            if (p.kind == 3) {
                ++t.planets;
                t.size_sum += p.size;
                t.mineral_sum += p.minerals;
                t.food += p.food > 0 ? 1 : 0;
            }
        }
        for (const sim::GeneratedStar& star : g->stars) {
            t.specials += star.special != 0 ? 1 : 0;
            t.specials += star.wormhole > 0 ? 1 : 0;
        }
        t.monsters += g->monster_ships;
        std::int64_t nearest = -1;
        for (const std::int32_t a : g->home_planets) {
            const auto& star = g->stars[g->planets[static_cast<std::size_t>(a)].star];
            t.home_planets += planets_at(*g, star);
            for (const std::int32_t b : g->home_planets) {
                const auto& other = g->stars[g->planets[static_cast<std::size_t>(b)].star];
                const std::int64_t dx = star.x - other.x;
                const std::int64_t dy = star.y - other.y;
                if (a != b && (nearest < 0 || dx * dx + dy * dy < nearest)) {
                    nearest = dx * dx + dy * dy;
                }
            }
        }
        t.min_home_d2 += nearest;
    }
    return t;
}

}  // namespace

TEST_CASE("galaxy settings: the ids of the steps map to the generator options", "[galaxy][options]") {
    REQUIRE(sim::galaxy_settings().size() == 11);
    for (const sim::GalaxySetting& s : sim::galaxy_settings()) {
        std::vector<std::string> enabled;
        CHECK_FALSE(sim::galaxy_options_from(enabled).any());
        for (std::size_t step = 0; step < s.count; ++step) {
            sim::set_galaxy_setting(enabled, s, step);
            CHECK(sim::galaxy_setting_step(s, enabled) == step);
            CHECK(enabled.size() == (step == s.original() ? 0U : 1U));
            CHECK(sim::galaxy_options_from(enabled).any() == (step != s.original()));
        }
    }
}

TEST_CASE("galaxy settings: the switches without steps reach their own option", "[galaxy][options]") {
    const sim::GalaxyOptions holes = sim::galaxy_options_from({"opt.galaxy.no_black_holes"});
    CHECK(holes.no_black_holes);
    CHECK_FALSE(holes.no_splinter_worlds);
    const sim::GalaxyOptions splinters = sim::galaxy_options_from({"opt.galaxy.no_splinter_worlds"});
    CHECK(splinters.no_splinter_worlds);
    CHECK(sim::galaxy_options_from({"opt.galaxy.no_nebulae"}).no_nebulae);
    CHECK(sim::galaxy_options_from({"opt.galaxy.no_wormholes"}).no_wormholes);
    CHECK_FALSE(holes.no_nebulae);
    CHECK_FALSE(holes.no_wormholes);
    CHECK_FALSE(splinters.no_black_holes);
}

TEST_CASE("galaxy settings: each step does what it says", "[galaxy][options]") {
    constexpr std::string_view kSize = "opt.galaxy.larger_planets", kMinerals = "opt.galaxy.richer_minerals",
                               kClimate = "opt.galaxy.friendlier_climates", kHomes = "opt.galaxy.five_planet_homes",
                               kDistance = "opt.galaxy.farther_homes", kNone = "opt.galaxy.no_space_monsters";
    const Totals original = totals(kSize, 1);
    CHECK(totals(kSize, 0).size_sum < original.size_sum);
    CHECK(totals(kSize, 2).size_sum > original.size_sum);
    CHECK(totals(kMinerals, 0).mineral_sum < original.mineral_sum);
    CHECK(totals(kMinerals, 2).mineral_sum > original.mineral_sum);
    CHECK(totals(kClimate, 0).food < original.food);
    CHECK(totals(kClimate, 2).food > original.food);
    CHECK(totals(kNone, 1).monsters == 12);  // Orion's guardian stays
    CHECK(totals(kHomes, 1).home_planets > original.home_planets);
    CHECK(totals(kHomes, 2).home_planets == 12 * 5 * 5);
    CHECK(totals(kDistance, 0).min_home_d2 < original.min_home_d2);
    CHECK(totals(kDistance, 2).min_home_d2 >= original.min_home_d2);
}

TEST_CASE("galaxy settings: very rare to abundant, every step more than the one before (#1694, #1695, #1696)",
          "[galaxy][options]") {
    // With and without the repairs: the one for the distance of the monsters must not swallow the steps.
    for (const bool fixed : {false, true}) {
        INFO("with the repairs " << fixed);
        const auto rises = [&](std::string_view id, int Totals::* what, int least, std::uint32_t galaxies) {
            int before = -1;
            for (std::size_t step = 0; step < 7; ++step) {
                const Totals t = totals(id, step, fixed, galaxies);
                INFO(id << ", step " << step << ": " << t.*what << " after " << before);
                CHECK(t.*what > before + (step == 0 ? 0 : least));
                before = t.*what;
            }
        };
        REQUIRE(setting_with("opt.galaxy.more_planets").count == 7);
        CHECK(setting_with("opt.galaxy.more_planets").original() == 3);
        rises("opt.galaxy.more_planets", &Totals::planets, 12, 12);
        rises("opt.galaxy.more_specials", &Totals::specials, 12, 12);
        rises("opt.galaxy.more_space_monsters", &Totals::monsters, 3, 80);
    }
}

TEST_CASE("galaxy settings: with no space monsters their number only waits (#1697)", "[galaxy][options]") {
    const sim::GalaxySetting& monsters = setting_with("opt.galaxy.more_space_monsters");
    std::vector<std::string> on{"opt.galaxy.abundant_space_monsters"};
    CHECK_FALSE(sim::galaxy_setting_idle(monsters, on));
    CHECK(sim::galaxy_setting_shown(monsters, on) == 6);
    on.emplace_back("opt.galaxy.no_space_monsters");
    CHECK(sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::remake, on).has_value());
    CHECK(sim::galaxy_setting_idle(monsters, on));
    CHECK(sim::galaxy_setting_shown(monsters, on) == monsters.original());
    CHECK(sim::galaxy_setting_step(monsters, on) == 6);  // and is back when the switch goes off
    for (const sim::GalaxySetting& other : sim::galaxy_settings()) {
        CHECK(sim::galaxy_setting_idle(other, on) == (&other == &monsters));
    }
    // The same galaxy whatever waits.
    const auto waiting = make(7, sim::galaxy_options_from(on), 3, 8);
    const auto none = make(7, sim::galaxy_options_from({"opt.galaxy.no_space_monsters"}), 3, 8);
    CHECK(waiting.monster_list == none.monster_list);
    CHECK(waiting.rng_after == none.rng_after);
    CHECK(none.monster_ships == 1);
}

TEST_CASE("galaxy settings: the steps that may be chosen (#1693)", "[galaxy][options]") {
    const sim::GalaxySetting& stars = setting_with("opt.galaxy.double_stars");
    REQUIRE(stars.count == 8);
    const auto more = [](std::string_view id) {
        return id != "opt.galaxy.half_stars" && id != "opt.galaxy.three_quarter_stars";
    };
    CHECK(sim::next_galaxy_step(stars, {}, 1, false) == 3);
    CHECK(sim::next_galaxy_step(stars, {}, -1, false) == 1);
    CHECK(sim::next_galaxy_step(stars, {}, -1, false, more) == 2);  // there is no other one
    const std::vector<std::string> most{"opt.galaxy.triple_stars"};
    CHECK(sim::next_galaxy_step(stars, most, 1, false) == 7);
    CHECK(sim::next_galaxy_step(stars, most, 1, true) == 0);
    CHECK(sim::next_galaxy_step(stars, most, 1, true, more) == 2);
}

namespace {

// Space monsters of `count` galaxies without the guardians of Orion, and how far each stands from the next one.
struct Monsters {
    int number = 0;
    double apart = 0;
};
Monsters monsters_in(const std::vector<std::string>& enabled, std::uint8_t size, std::uint8_t difficulty,
                     std::uint32_t count, bool as_before = false) {
    static const auto rules = classic_rules();
    static const auto in = synthetic_inputs();
    Monsters out;
    double sum = 0;
    int pairs = 0;
    for (std::uint32_t seed = 1; seed <= count; ++seed) {
        auto s = settings(seed * 7919, size, 3);
        s.age = static_cast<std::uint8_t>(seed % 3);
        s.difficulty = difficulty;
        s.options = sim::galaxy_options_from(enabled);
        s.monsters_as_before = as_before;
        const auto g = sim::generate_galaxy(rules, in, s);
        REQUIRE(g.has_value());
        out.number += g->monster_ships - 1;
        for (const auto& [star, who] : g->monster_list) {
            double nearest = 0;
            for (const auto& [other, its] : g->monster_list) {
                const auto &a = g->stars[static_cast<std::size_t>(star)],
                           &b = g->stars[static_cast<std::size_t>(other)];
                const double away = std::hypot(a.x - b.x, a.y - b.y);
                if (star != 0 && other != 0 && star != other && (nearest == 0 || away < nearest)) {
                    nearest = away;
                }
            }
            sum += nearest;
            pairs += nearest > 0 ? 1 : 0;
        }
    }
    out.apart = sum / std::max(pairs, 1);
    return out;
}
const std::string kRepair = "fix.galaxy.generator_quirks";

}  // namespace

TEST_CASE("space monsters: with the repair as many as in the original, and farther apart (#1760)",
          "[galaxy][options]") {
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (const std::uint8_t difficulty : {std::uint8_t{0}, std::uint8_t{4}}) {
            const std::uint32_t count = size == 0 ? 400 : 120;
            const Monsters original = monsters_in({}, size, difficulty, count);
            const Monsters repaired = monsters_in({kRepair}, size, difficulty, count);
            INFO("size " << int{size} << ", difficulty " << int{difficulty} << ": " << original.number << " monsters, "
                         << original.apart << " units apart, repaired " << repaired.number << ", " << repaired.apart);
            CHECK(std::abs(repaired.number - original.number) * 100 <= original.number * 12);
            CHECK((size == 0 || repaired.apart > original.apart));
        }
    }
}

TEST_CASE("space monsters: more stars have more of them, fewer stars fewer (#1760)", "[galaxy][options]") {
    for (const std::uint8_t size : {std::uint8_t{0}, std::uint8_t{2}}) {
        const std::uint32_t count = size == 0 ? 400 : 100;
        const auto with = [&](const std::string& id) { return monsters_in({kRepair, id}, size, 4, count).number; };
        const int usual = monsters_in({kRepair}, size, 4, count).number;
        INFO("size " << int{size} << ", usually " << usual);
        CHECK(with("opt.galaxy.half_stars") < usual * 0.75);
        CHECK(with("opt.galaxy.double_stars") > usual * 1.7);
        CHECK(with("opt.galaxy.triple_stars") > usual * 2.4);
        CHECK(with("opt.galaxy.shape_16_9") > usual * 1.2);
        CHECK(with("opt.galaxy.shape_32_9") > usual * 2.4);
    }
}

TEST_CASE("space monsters: every step is felt in every size and on every difficulty (#1760)", "[galaxy][options]") {
    const sim::GalaxySetting& setting = setting_with("opt.galaxy.more_space_monsters");
    for (const bool fixed : {false, true}) {
        for (std::uint8_t size = 0; size < 4; size += 3) {
            for (const std::uint8_t difficulty : {std::uint8_t{0}, std::uint8_t{4}}) {
                int before = 0;
                for (std::size_t step = 0; step < setting.count; ++step) {
                    std::vector<std::string> enabled;
                    sim::set_galaxy_setting(enabled, setting, step);
                    if (fixed) {
                        enabled.push_back(kRepair);
                    }
                    const int now = monsters_in(enabled, size, difficulty, size == 0 ? 500 : 60).number;
                    INFO("repair " << fixed << ", size " << int{size} << ", difficulty " << int{difficulty} << ", step "
                                   << step << ": " << now << " after " << before);
                    CHECK(now * 100 > before * 115);
                    before = now;
                }
            }
        }
    }
}

TEST_CASE("space monsters: the original's way and the maps of campaigns that exist stay as they are (#1760)",
          "[galaxy][options]") {
    // Without the repair the flag means nothing: the original places them.
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        auto s = settings(seed, static_cast<std::uint8_t>(seed % 4), 6);
        s.difficulty = 4;
        const auto a = sim::generate_galaxy(rules, in, s);
        s.monsters_as_before = true;
        const auto b = sim::generate_galaxy(rules, in, s);
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        CHECK(a->monster_list == b->monster_list);
        CHECK(a->rng_after == b->rng_after);
    }
    // A map with a fixed seed has the few of before, with "more" hardly more.
    const Monsters few = monsters_in({kRepair}, 3, 4, 60, true);
    const Monsters more = monsters_in({kRepair, "opt.galaxy.more_space_monsters"}, 3, 4, 60, true);
    CHECK(few.number < 60 * 3);
    CHECK(more.number < 60 * 3);
    CHECK(monsters_in({kRepair}, 3, 4, 60).number > 60 * 5);
}

TEST_CASE("galaxy settings: the scarce steps keep what a home is promised, whatever repairs are on (#1693)",
          "[galaxy][options]") {
    // Fewer stars, few planets and many monsters, alone and together, with every combination of the switches that have
    // a say in it: a neighbour nobody guards and no black hole cuts off, a world with food, and the strong neighbour.
    using Ids = std::vector<std::string>;
    const std::vector<Ids> scarce{
        {"opt.galaxy.half_stars"},
        {"opt.galaxy.three_quarter_stars", "opt.galaxy.shape_16_9"},
        {"opt.galaxy.very_rare_planets"},
        {"opt.galaxy.abundant_space_monsters"},
        {"opt.galaxy.half_stars", "opt.galaxy.very_rare_planets", "opt.galaxy.abundant_space_monsters",
         "opt.galaxy.closer_homes", "opt.galaxy.very_rare_specials"},
        {"opt.galaxy.triple_stars", "opt.galaxy.abundant_planets", "opt.galaxy.abundant_specials",
         "opt.galaxy.abundant_space_monsters", "opt.galaxy.farther_homes"}};
    constexpr std::array<std::string_view, 5> kSwitches{
        "fix.galaxy.generator_quirks", "fix.galaxy.home_planet_minimum", "fix.galaxy.neighbour_promise",
        "fix.newgame.advanced_start_lists", "opt.galaxy.rich_neighbour_planet"};
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    for (const Ids& steps : scarce) {
        for (unsigned on = 0; on < 32; ++on) {
            Ids enabled = steps;
            for (std::size_t k = 0; k < kSwitches.size(); ++k) {
                if ((on >> k & 1U) != 0) {
                    enabled.emplace_back(kSwitches[k]);
                }
            }
            const sim::GalaxyOptions options = sim::galaxy_options_from(enabled);
            for (std::uint8_t size = 0; size < 4; ++size) {
                for (std::uint32_t n = 0; n < 4; ++n) {
                    auto set = settings((on * 16U + size * 4U + n + 1U) * 2654435761U, size,
                                        static_cast<std::uint8_t>(std::min(sim::most_empires(size, options), 8)));
                    set.age = static_cast<std::uint8_t>(n % 3);
                    set.tech = static_cast<std::uint8_t>((n + on) % 3);
                    set.difficulty = 4;
                    set.options = options;
                    INFO(steps.front() << " and " << steps.size() - 1 << " more, switches " << on << ", size "
                                       << int{size} << ", seed " << set.seed);
                    const auto made = sim::generate_galaxy(rules, in, set);
                    INFO((made ? std::string{} : made.error()));
                    REQUIRE(made.has_value());
                    const sim::GeneratedGalaxy& g = *made;
                    REQUIRE(g.home_planets.size() == set.players);
                    std::set<int> closed;  // homes and guarded systems
                    for (const std::int32_t home : g.home_planets) {
                        REQUIRE(home >= 0);
                        closed.insert(g.planets[static_cast<std::size_t>(home)].star);
                    }
                    for (const auto& [star, guard] : g.monster_list) {
                        closed.insert(star);
                    }
                    for (const std::int32_t home : g.home_planets) {
                        const int from = g.planets[static_cast<std::size_t>(home)].star;
                        const auto& at = g.stars[static_cast<std::size_t>(from)];
                        CHECK(planets_at(g, at) >= (options.planets < 0 || (on & 2U) != 0 ? 2 : 1));
                        bool neighbour = false, food = false, strong = false;
                        for (int b = 0; b < static_cast<int>(g.stars.size()); ++b) {
                            const auto& star = g.stars[static_cast<std::size_t>(b)];
                            const std::int64_t dx = star.x - at.x, dy = star.y - at.y, away = dx * dx + dy * dy;
                            const bool cut = b < sim::kOriginalStarSlots &&
                                             (at.blocked_lanes[static_cast<std::size_t>(b >> 3)] >> (b & 7) & 1) != 0;
                            if (closed.contains(b) || cut || away > 180 * 180) {
                                continue;
                            }
                            bool first = true;
                            for (const std::int16_t o : star.orbits) {
                                if (o < 0 || g.planets[static_cast<std::size_t>(o)].kind != 3) {
                                    continue;
                                }
                                const auto& planet = g.planets[static_cast<std::size_t>(o)];
                                food = food || planet.food > 0;
                                neighbour = neighbour || away <= 120 * 120;
                                strong =
                                    strong || (first && away <= 120 * 120 && planet.size >= 3 && planet.minerals >= 3);
                                first = false;
                            }
                        }
                        CHECK(neighbour);
                        CHECK(food);
                        CHECK((strong || !options.rich_neighbour_planet));
                    }
                }
            }
        }
    }
}

TEST_CASE("galaxy shapes: a choice kept from before becomes a shape of today (#1430)", "[galaxy][options][wide]") {
    const sim::GalaxySetting& shape = setting_with("opt.galaxy.shape_16_9");
    REQUIRE(shape.count == 4);  // the original's, 16:9, 21:9, 32:9 and no "Window"
    using Ids = std::vector<std::string>;
    const std::vector<std::pair<std::string, std::string>> before{{"opt.galaxy.wide", "opt.galaxy.shape_16_9"},
                                                                  {"opt.galaxy.wide_21_9", "opt.galaxy.shape_21_9"},
                                                                  {"opt.galaxy.wide_32_9", "opt.galaxy.shape_32_9"},
                                                                  {"opt.galaxy.fit_window", "opt.galaxy.shape_16_9"}};
    for (const auto& [old, now] : before) {
        Ids kept{"fix.galaxy.nebula_mark", old, "opt.newgame.post_warp_start"};
        CHECK(sim::renew_shapes(kept));
        CHECK(kept == Ids{"fix.galaxy.nebula_mark", now, "opt.newgame.post_warp_start"});
        CHECK_FALSE(sim::renew_shapes(kept));
    }
    // A window that shows a shape of before names its step, and every step takes its place.
    Ids shown{"opt.galaxy.wide_21_9"};
    CHECK(sim::galaxy_setting_step(shape, shown) == 2);
    sim::set_galaxy_setting(shown, shape, 3);
    CHECK(shown == Ids{"opt.galaxy.shape_32_9"});
    // Several at once, which only a file can say: the widest, as always.
    CHECK(sim::galaxy_options_from({"opt.galaxy.wide", "opt.galaxy.wide_32_9"}).shape == sim::GalaxyShape::wide_32_9);
}

namespace {

// Orion without its planet, and stars whose find none of their planets has.
bool orion_lost(const sim::GeneratedGalaxy& g) {
    return g.stars[0].special == 11 && std::ranges::none_of(g.planets, [](const sim::GeneratedPlanet& p) {
               return p.star == 0 && p.kind == 3 && p.special == 11;
           });
}
int finds_lost(const sim::GeneratedGalaxy& g) {
    int lost = 0;
    for (std::size_t s = 0; s < g.stars.size(); ++s) {
        const int find = g.stars[s].special;
        if ((find >= 4 && find <= 7) || find == 10) {
            const bool there = std::ranges::any_of(
                g.planets, [&](const sim::GeneratedPlanet& p) { return p.star == s && p.special == find; });
            lost += there ? 0 : 1;
        }
    }
    return lost;
}

}  // namespace

TEST_CASE("planet limit: Orion's planet and every find a star reports stay (#2634, #2635)", "[galaxy][options]") {
    const auto rules = classic_rules();
    const auto in = synthetic_inputs();
    int orions = 0, finds = 0, changed = 0, same = 0;
    for (std::uint32_t n = 0; n < 240; ++n) {
        auto s = settings((n + 1) * 2654435761U, 3, static_cast<std::uint8_t>(2 + n % 7));
        s.age = static_cast<std::uint8_t>(n % 3);
        s.tech = static_cast<std::uint8_t>(n / 3 % 3);
        s.options.planets = 3;
        s.options.fix_generator_quirks = n % 2 == 0;
        s.options.stars_percent = n % 24 == 0 ? 300 : 100;
        const auto now = sim::generate_galaxy(rules, in, s);
        s.limit_as_before = true;
        const auto before = sim::generate_galaxy(rules, in, s);
        INFO("seed " << s.seed << ", age " << int{s.age} << ", repaired " << s.options.fix_generator_quirks
                     << ", stars " << s.options.stars_percent << " %");
        REQUIRE(now.has_value());
        REQUIRE(before.has_value());
        CHECK_FALSE(orion_lost(*now));
        CHECK(finds_lost(*now) == 0);
        orions += orion_lost(*before) ? 1 : 0;
        finds += finds_lost(*before);
        if (same_but(*before, *now, [](sim::GeneratedStar&) {})) {
            ++same;
        } else {
            ++changed;
        }
    }
    WARN("240 galaxies with planets in abundance: before, " << orions << " without Orion's planet and " << finds
                                                            << " finds without a planet; " << changed
                                                            << " are others now, " << same << " the same");
    CHECK(orions > 0);
    CHECK(finds > 0);
    CHECK(changed > 0);
    CHECK(same > 0);
}

TEST_CASE("planet limit: the original's choice and the maps of campaigns that exist stay as they are (#2634)",
          "[galaxy][options]") {
    auto rules = classic_rules();
    const auto in = synthetic_inputs();
    // The usual galaxies never reach the limit: the same with every repair of the generator.
    for (std::uint32_t seed = 1; seed <= 24; ++seed) {
        auto s = settings(seed, static_cast<std::uint8_t>(seed % 4), 2);
        s.options.fix_generator_quirks = seed % 8 < 4;
        const auto now = sim::generate_galaxy(rules, in, s);
        s.limit_as_before = true;
        const auto before = sim::generate_galaxy(rules, in, s);
        REQUIRE(now.has_value());
        REQUIRE(before.has_value());
        CHECK(same_but(*before, *now, [](sim::GeneratedStar&) {}));
    }
    // Even with a table that makes them reach it, the original's way draws and takes away what it did.
    rules.planet_limit = 90;
    int made = 0;
    for (std::uint32_t seed = 1; seed <= 24; ++seed) {
        auto s = settings(seed, 3, 5);
        const auto now = sim::generate_galaxy(rules, in, s);
        s.limit_as_before = true;
        const auto before = sim::generate_galaxy(rules, in, s);
        REQUIRE(now.has_value() == before.has_value());
        if (now) {  // the original's choice does not always end (#1563)
            CHECK(same_but(*before, *now, [](sim::GeneratedStar&) {}));
            ++made;
        }
    }
    CHECK(made > 0);
    // A table with room for little more than the homes: finds may go then, and a game begins as before.
    int begun = 0;
    using Table = std::tuple<int, std::uint32_t, bool>;  // limit, seed, with the repairs of the generator
    for (const auto& [limit, seed, repaired] :
         {Table{42, 14, true}, Table{48, 17, true}, Table{52, 39, true}, Table{44, 15, true}, Table{54, 20, true},
          Table{60, 23, true}, Table{70, 5, false}, Table{70, 6, false}}) {
        rules.planet_limit = limit;
        auto s = settings(seed, 3, 5);
        s.options.fix_generator_quirks = repaired;
        s.options.planets = repaired ? 0 : 3;
        const auto now = sim::generate_galaxy(rules, in, s);
        s.limit_as_before = true;
        const auto before = sim::generate_galaxy(rules, in, s);
        const auto refused = [](const auto& g) { return !g && g.error().find("planet_limit") != std::string::npos; };
        INFO("limit " << limit << ", seed " << seed << ", repaired " << repaired);
        CHECK((!refused(now) || refused(before)));
        if (now) {  // there is room for the homes and Orion: a find may go, but then its star tells of none
            CHECK_FALSE(orion_lost(*now));
            CHECK(finds_lost(*now) == 0);
            ++begun;
        }
    }
    CHECK(begun > 0);
    sim::NewGameSettings campaign;
    CHECK_FALSE(sim::make_galaxy_settings(campaign, {}, 1).limit_as_before);
    campaign.drawn_for = std::uint8_t{1};
    CHECK(sim::make_galaxy_settings(campaign, {}, 1).limit_as_before);
}
