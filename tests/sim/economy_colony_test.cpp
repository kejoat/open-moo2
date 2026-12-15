// The colony step of the economy (docs/re/economy.md "Colony step") against the model: generated cases, plus
// readable hand-made checks.
#include <catch2/catch_test_macros.hpp>

#include "economy_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

TEST_CASE("economy rules: the classic set loads and every table has its shape", "[economy]") {
    const EconomyRules r = classic_economy_rules();
    CHECK(r.mineral_industry[4] == 8);
    CHECK(r.building_upkeep[16] == 10);
    CHECK(r.building_cost[48] == 800);
    CHECK(r.integration_rate[5] == 120);
}

TEST_CASE("economy rules: a damaged table is an error that names the entry", "[economy]") {
    auto parsed =
        RuleFile::parse("openmoo2-rules 1\nruleset t\ntable economy.mineral_industry 1 4\n 1 2 3 5\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = EconomyRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("economy.mineral_industry") != std::string::npos);
    CHECK(rules.error().find("1 x 5") != std::string::npos);
}

TEST_CASE("economy: the colony step reproduces the model on the generated cases", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        const EconomyState start = make_state(c);
        EconomyState s = start;
        Economy econ(s, rules);
        for (const int col : econ.live_colonies()) {
            econ.colony_pass(col);
        }
        expect_tables(start, s, c.colony, std::string(c.name) + " colony step");
        CHECK(s.faults() == 0);
    }
}

TEST_CASE("economy: a small colony works out by hand", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    const economy_cases::Case& basic = economy_cases::all().front();
    REQUIRE(std::string(basic.name) == "basic");
    EconomyState s = make_state(basic);
    Economy econ(s, rules);
    econ.colony_pass(0);
    // 5 pops of race 0 (2 farmers, 2 workers, 1 scientist) on a planet with 3 food per farmer, buildings 4, 7, 9
    CHECK(s.colonies.u8(0, 0xDD) == 8);  // 3 x 2 + 2 (building 4)
    CHECK(s.colonies.u8(0, 0xDE) == 5);  // 3 (mineral class 2) + 1 (building 4) + 1 (building 7)
    CHECK(s.colonies.u8(0, 0xDF) == 4);  // 3, 4 with building 4
    CHECK(s.colonies.u8(0, 0xEF) == 5);  // 5 pops x 2 half units, (10 + 1) / 2
    CHECK(s.colonies.u8(0, 0xF0) == 0);  // nobody eats industry
    CHECK(s.colonies.i8(0, 7) == -4);    // government 2: -4, no leader, the capital stands
    CHECK(s.colonies.i16(0, 0xE7) == 6);
    CHECK(s.colonies.i16(0, 0xE9) == 11);
    CHECK(s.colonies.i16(0, 0xEB) == 3);
    CHECK(s.colonies.i16(0, 0xED) == 11);
}
