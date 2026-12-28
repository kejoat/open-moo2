// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Rule tables of the player's own cannot keep the generator busy for ever (#937): each loop whose end depends on a
// number of the tables has a limit and names the table. Made-up inputs. That the shipped tables still give the same
// games is shown by tests/content/new_game_digest_test.cpp over thousands of seeds.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <filesystem>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/new_game.hpp"
#include "openmoo2/sim/research_rules.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

// The shipped tables, read once.
const RuleFile& shipped() {
    static const RuleFile file = [] {
        auto set = content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
        REQUIRE(set.has_value());
        return *set;
    }();
    return file;
}

// Invented names, a font and nebula pictures.
sim::GalaxyInputs made_up_inputs() {
    sim::GalaxyInputs in;
    for (int i = 0; i < 829; ++i) {
        in.star_names.push_back("Star" + std::to_string(i));
    }
    for (auto& f : in.fonts) {
        f.spacing = 1;
        f.advance.fill(4);
    }
    in.nebula_width = 120;
    in.nebula_height = 100;
    for (auto& m : in.nebula_masks) {
        m.assign(16 + 40 * 40, 9);
        m[0] = m[2] = 40;
        m[1] = m[3] = 0;
    }
    return in;
}

using Change = std::function<void(RuleFile&)>;
std::vector<std::int32_t>& numbers(RuleFile& f, const char* table) {
    return f.tables.at(table).values;
}

// The error of one galaxy with changed tables that pass every check of the reader; "" = a galaxy.
std::string outcome(const Change& change, const sim::GalaxySettings& settings) {
    static const sim::GalaxyInputs inputs = made_up_inputs();
    RuleFile file = shipped();
    change(file);
    const auto rules = sim::GalaxyRules::from_rule_file(file);
    INFO((rules ? std::string{} : rules.error()));
    REQUIRE(rules.has_value());
    const auto g = sim::generate_galaxy(*rules, inputs, settings);
    return g ? std::string{} : g.error();
}

// Two races that ask for much: rich and poor homes, a watery one.
std::vector<sim::RaceTraits> picky(std::uint8_t players) {
    std::vector<sim::RaceTraits> out(players);
    out[0].minerals = 1;
    out[1].minerals = -1;
    out[1].water_dweller = true;
    return out;
}

}  // namespace

TEST_CASE("galaxy generator: numbers that never come to an end give an error that names the table (#937)",
          "[galaxy][rules]") {
    struct Case {
        const char* table;
        Change change;
        std::uint8_t size = 0;
        bool no_black_holes = false;
    };
    const std::vector<Case> cases{
        // Stars out of each other's reach, whatever the map.
        {"galaxy.lane_join_parsecs", [](RuleFile& f) { numbers(f, "galaxy.lane_join_parsecs") = {1}; }},
        {"galaxy.lane_join_parsecs", [](RuleFile& f) { numbers(f, "galaxy.lane_join_parsecs") = {1}; }, 3},
        // No two homes far enough apart.
        {"galaxy.home_min_distance_sq",
         [](RuleFile& f) { numbers(f, "galaxy.home_min_distance_sq") = {2'000'000'000}; }},
        // Labels so high that the stars find no place.
        {"galaxy.placement",
         [](RuleFile& f) {
             auto& v = numbers(f, "galaxy.placement");
             for (std::size_t row = 0; row < 4; ++row) {
                 v[3 * row] = 1000;
             }
         }},
        // A map smaller than the box of a star.
        {"galaxy.star_box",
         [](RuleFile& f) {
             auto& v = numbers(f, "galaxy.size");
             v[1] = v[2] = 1;
             v[3] = v[4] = 30;
         }},
        // Five bodies, one orbit.
        {"galaxy.orbit_weights",
         [](RuleFile& f) {
             auto& v = numbers(f, "galaxy.orbit_weights");
             std::ranges::fill(v, 0);
             v[0] = v[1] = v[2] = 1;
             std::ranges::fill(numbers(f, "galaxy.body_count"), 5);
         }},
        // Only gas giants, which the innermost orbit does not take.
        {"galaxy.body_kind", [](RuleFile& f) { std::ranges::fill(numbers(f, "galaxy.body_kind"), 2); }},
        // A planet with food is asked for, no climate has any.
        {"galaxy.food", [](RuleFile& f) { std::ranges::fill(numbers(f, "galaxy.food"), 0); }},
        // Homes for which no zone is good, and minerals no star has.
        {"galaxy.climate_weights_home",
         [](RuleFile& f) { std::ranges::fill(numbers(f, "galaxy.climate_weights_home"), 0); }},
        {"galaxy.minerals", [](RuleFile& f) { std::ranges::fill(numbers(f, "galaxy.minerals"), 2); }},
        // Fewer planets than the homes have.
        {"galaxy.planet_limit", [](RuleFile& f) { numbers(f, "galaxy.planet_limit") = {1}; }},
        // A guarded star must have something special, and there is nothing. This one drew no number: no limit at all.
        {"galaxy.special_weights",
         [](RuleFile& f) {
             std::ranges::fill(numbers(f, "galaxy.special_weights"), 0);
             std::ranges::fill(numbers(f, "galaxy.monster_chance"), 100);
         }},
        // Only black holes, and the switch that forbids them: no star class is left, and nothing is drawn.
        {"galaxy.star_class_weights",
         [](RuleFile& f) {
             auto& v = numbers(f, "galaxy.star_class_weights");
             std::ranges::fill(v, 0);
             std::fill(v.end() - 3, v.end(), 1);
         },
         0, true},
    };
    for (const Case& c : cases) {
        INFO(c.table << ", size " << static_cast<int>(c.size));
        sim::GalaxySettings s;
        s.seed = 937;
        s.size = c.size;
        s.players = 2;
        s.races = picky(s.players);
        s.options.no_black_holes = c.no_black_holes;
        const auto start = std::chrono::steady_clock::now();
        const std::string error = outcome(c.change, s);
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
        INFO(error);
        CHECK(error.find(c.table) != std::string::npos);
        CHECK(error.find("no end after") != std::string::npos);
        INFO(took.count());
        CHECK(took.count() < 60);  // seconds; a slow PC with a debug build
    }
}

// The bodies that go get their places filled by the ones behind them, so the home planets have other numbers then.
TEST_CASE("galaxy generator: a small planet limit leaves every empire on its home planet (#1261)", "[galaxy][rules]") {
    RuleFile file = shipped();
    numbers(file, "galaxy.planet_limit") = {70};
    const auto rules = sim::GalaxyRules::from_rule_file(file);
    REQUIRE(rules.has_value());
    const sim::GalaxyInputs inputs = made_up_inputs();
    int made = 0, smaller = 0;
    for (std::uint32_t i = 0; i < 12; ++i) {
        sim::GalaxySettings s;
        s.seed = (i + 1) * 2654435761U;
        s.size = 3;
        s.races = picky(5);
        s.players = 5;
        s.tech = static_cast<std::uint8_t>(i % 3);
        s.options.fix_generator_quirks = i % 2 == 0;
        s.options.fix_advanced_start_lists = true;
        const auto g = sim::generate_galaxy(*rules, inputs, s);
        INFO("seed " << s.seed << (g ? std::string{} : g.error()));
        if (!g) {
            // The original's way of choosing the bodies does not always come to an end; there is no other reason
            // (#1563).
            CHECK(g.error().find("no end after") != std::string::npos);
            continue;
        }
        ++made;
        smaller += g->planets.size() < 130 ? 1 : 0;  // 71 stars have far more bodies without the limit
        REQUIRE(g->colonies.size() >= 5);
        for (std::size_t c = 0; c < g->colonies.size(); ++c) {
            const auto [owner, planet] = g->colonies[c];
            INFO("colony " << c << " of empire " << owner << " on planet " << planet);
            REQUIRE(planet >= 0);
            REQUIRE(static_cast<std::size_t>(planet) < g->planets.size());
            CHECK(g->planets[static_cast<std::size_t>(planet)].colony == static_cast<std::int16_t>(c));
            if (c < 5) {
                CHECK(g->home_planets.at(static_cast<std::size_t>(owner)) == planet);
            }
        }
    }
    CHECK(made >= 6);
    CHECK(smaller > 0);
}

TEST_CASE("galaxy generator: a map that no save can hold is refused with the table (#1563)", "[galaxy][rules]") {
    RuleFile file = shipped();
    auto rules = sim::GalaxyRules::from_rule_file(file);
    REQUIRE(rules.has_value());
    // A table with such a map is refused when it is read (#1468); the generator does not rely on that.
    const int width = GENERATE(5801, 32'767, 100'000);  // of the smallest map
    rules->size.at(0).at(3) = width;
    numbers(file, "galaxy.size").at(3) = width;
    CHECK_FALSE(sim::GalaxyRules::from_rule_file(file).has_value());
    sim::GalaxySettings s;
    s.seed = 1;
    s.size = 0;
    s.races = picky(2);
    s.players = 2;
    const auto g = sim::generate_galaxy(*rules, made_up_inputs(), s);
    REQUIRE_FALSE(g.has_value());
    INFO(g.error());
    CHECK(g.error().find("galaxy.size") != std::string::npos);
    CHECK(g.error().find("at most 5800 x 2320") != std::string::npos);
}

TEST_CASE("new game rules: changed picks that no race has are refused (#1261)", "[newgame][rules]") {
    CHECK(sim::NewGameRules::from_rule_file(shipped()).has_value());
    struct Case {
        const char* table;
        std::size_t place;
        std::int32_t value;
    };
    for (const Case& c : std::vector<Case>{{"newgame.race_custom", 0, 9},
                                           {"newgame.race_custom", 0, -1},
                                           {"newgame.race_custom", 1, 31},
                                           {"newgame.race_custom", 1, -1},
                                           {"newgame.race_extra", 0, 3},
                                           {"newgame.race_extra", 1, 31}}) {
        RuleFile file = shipped();
        numbers(file, c.table).at(c.place) = c.value;
        const auto rules = sim::NewGameRules::from_rule_file(file);
        INFO(c.table << " " << c.place << " = " << c.value);
        REQUIRE_FALSE(rules.has_value());
        CHECK(rules.error().find(c.table) != std::string::npos);
    }
}

// Every level above the first one takes the second row of the table, as the hardest level of the shipped tables does.
TEST_CASE("new game: a rule table may change the picks from the easiest level on (#1261)", "[newgame][rules]") {
    RuleFile file = shipped();
    numbers(file, "newgame.custom_first_difficulty") = {0};
    const auto rules = sim::NewGameRules::from_rule_file(file);
    REQUIRE(rules.has_value());
    sim::NewGameRules usual = *rules;
    usual.custom_first_difficulty = 3;
    for (std::uint8_t difficulty = 1; difficulty < 5; ++difficulty) {
        for (std::uint8_t race = 0; race < sim::kRaceRows; ++race) {
            sim::Rng a(race + 1U), b(race + 1U);
            sim::PickBlock mine{}, mine_copy{}, theirs{}, theirs_copy{};
            sim::customise_race(a, *rules, race, difficulty, mine, mine_copy);
            sim::customise_race(b, usual, race, 4, theirs, theirs_copy);
            CHECK(mine == theirs);
            CHECK(mine_copy == theirs_copy);
        }
    }
}

TEST_CASE("galaxy generator: the shipped tables stay far below the limits of the loops (#937)", "[galaxy][rules]") {
    const auto rules = sim::GalaxyRules::from_rule_file(shipped());
    REQUIRE(rules.has_value());
    const sim::GalaxyInputs inputs = made_up_inputs();
    std::uint64_t homes = 0, stars = 0, reach = 0;
    for (std::uint32_t i = 0; i < 160; ++i) {
        sim::GalaxySettings s;
        s.seed = (i + 1) * 2654435761U;
        s.size = static_cast<std::uint8_t>(i % 4);
        s.age = static_cast<std::uint8_t>(i % 3);
        s.races = picky(static_cast<std::uint8_t>(i % 2 == 0 ? 8 : 2 + i % 7));
        // Every fifth map larger, every fifth narrower, some for 13 empires; every shape with every size.
        s.options.stars_percent = i % 5 == 0 ? sim::kStarPercents.at(i % 8) : 100;
        s.options.star_cluster = i % 5 == 1;
        s.options.shape = static_cast<sim::GalaxyShape>(i / 4 % 4);
        if (s.options.stars_percent == 300 && s.size > 1) {
            s.races = picky(13);
        }
        if (const int most = sim::most_empires(s.size, s.options); s.races.size() > static_cast<std::size_t>(most)) {
            s.races = picky(static_cast<std::uint8_t>(most));  // fewer stars hold fewer
        }
        s.players = static_cast<std::uint8_t>(s.races.size());
        const auto g = sim::generate_galaxy(*rules, inputs, s);
        INFO((g ? std::string{} : g.error()));
        if (!g) {
            CHECK(g.error() == sim::kNoPlaceForHomes);
            continue;
        }
        homes = std::max(homes, static_cast<std::uint64_t>(g->tries));
        stars = std::max(stars, g->star_maps);
        reach = std::max(reach, g->reach_rounds);
    }
    INFO("most maps for the homes " << homes << ", for the stars " << stars << ", rounds of reach " << reach);
    CHECK(homes * 10 <= sim::kMostMaps);
    CHECK(stars * 10 <= sim::kMostMaps);
    CHECK(reach * 10 <= sim::kMostMaps);
}

TEST_CASE("galaxy generator: any allowed numbers give a galaxy or an error (#937)", "[galaxy][rules]") {
    std::mt19937 rng(937);
    const std::vector<std::string> tables = [] {
        std::vector<std::string> out;
        for (const auto& [name, table] : shipped().tables) {
            if (name.starts_with("galaxy.")) {
                out.push_back(name);
            }
        }
        return out;
    }();
    int made = 0, refused = 0, tried = 0;
    while (tried < 60) {
        RuleFile file = shipped();
        for (std::size_t n = 1 + rng() % 12; n > 0; --n) {
            auto& v = file.tables.at(tables[rng() % tables.size()]).values;
            std::int32_t& number = v[rng() % v.size()];
            switch (rng() % 4) {
                case 0:
                    number = 0;
                    break;
                case 1:
                    number = 1;
                    break;
                case 2:
                    number = static_cast<std::int32_t>(rng() % 200);
                    break;
                default:
                    number = static_cast<std::int32_t>(std::clamp<std::int64_t>(
                        std::int64_t{number} * static_cast<std::int64_t>(rng() % 100), 0, 100'000));
                    break;
            }
        }
        if (!sim::GalaxyRules::from_rule_file(file)) {
            continue;  // the reader says no
        }
        ++tried;
        sim::GalaxySettings s;
        s.seed = static_cast<std::uint32_t>(rng());
        s.size = static_cast<std::uint8_t>(rng() % 4);
        s.age = static_cast<std::uint8_t>(rng() % 3);
        s.players = static_cast<std::uint8_t>(2 + rng() % 7);
        s.tech = static_cast<std::uint8_t>(rng() % 3);
        s.difficulty = static_cast<std::uint8_t>(rng() % 5);
        s.races = picky(s.players);
        s.options.star_cluster = rng() % 3 == 0;
        s.options.no_black_holes = rng() % 3 == 0;
        s.options.five_planet_homes = rng() % 3 == 0;
        s.options.fix_generator_quirks = rng() % 2 == 0;
        s.options.fix_advanced_start_lists = rng() % 2 == 0;
        const std::string error = outcome([&file](RuleFile& f) { f = file; }, s);
        (error.empty() ? made : refused) += 1;
    }
    INFO(made << " made, " << refused << " refused");
    CHECK(made > 0);
    CHECK(refused > 0);
}

TEST_CASE("research rules: a branch that turns back on itself is refused (#937)", "[research][rules]") {
    CHECK(sim::ResearchRules::from_rule_file(shipped()).has_value());
    RuleFile file = shipped();
    // The second field of the first branch leads back to the first.
    const auto first = static_cast<std::size_t>(numbers(file, "research.column_chain_start")[0]);
    auto& fields = numbers(file, "research.field");
    const auto second = static_cast<std::size_t>(fields[3 * first + 1]);
    fields[3 * second + 1] = static_cast<std::int32_t>(first);
    const auto bad = sim::ResearchRules::from_rule_file(file);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().find("the chain from 'research.column_chain_start.0'") != std::string::npos);
}

// A race has eight ruler names: a larger draw of a mod or of a game saved with it is among those, and nothing is
// refused that was open before (#1992).
TEST_CASE("new game rules: the draw of a ruler's name never goes beyond the race's names (#1992)", "[newgame][rules]") {
    struct Case {
        std::int32_t written;
        std::int32_t taken;
    };
    for (const Case c : {Case{1, 1}, Case{8, 8}, Case{9, 8}, Case{64, 8}}) {
        CAPTURE(c.written);
        RuleFile file = shipped();
        numbers(file, "newgame.names_per_race") = {c.written};
        const auto rules = sim::NewGameRules::from_rule_file(file);
        REQUIRE(rules.has_value());
        CHECK(rules->names_per_race == c.taken);
    }
}
