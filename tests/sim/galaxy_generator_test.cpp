// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Galaxy generator and rule tables with synthetic inputs (no game data). The parity test against the original is
// data-gated: galaxy_parity_test.cpp.
#include "openmoo2/sim/galaxy_generator.hpp"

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
