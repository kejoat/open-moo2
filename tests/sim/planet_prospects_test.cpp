// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The facts box of a planet (#250): the numbers the original shows for planets of a test game (English 1.31,
// 2026-12-19), and the parts that game does not have (traits, technologies).
#include "openmoo2/sim/planet_prospects.hpp"

#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"

using namespace openmoo2;
using sim::PlanetProspectInput;
using sim::PlanetProspects;

namespace {

// The facts with the classic rules.
PlanetProspects facts(const PlanetProspectInput& in) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return sim::planet_prospects(*rules, in);
}

}  // namespace

TEST_CASE("planet facts: the numbers of the original's box (#250)", "[sim][popup]") {
    CHECK(facts({.climate = 8, .gravity = 1, .mineral = 2, .food = 2}) ==
          PlanetProspects{.maintenance = 0, .worker = 0, .food_x2 = 4, .industry = 3, .research = 3});
    CHECK(facts({.climate = 1, .gravity = 1, .mineral = 1}) ==
          PlanetProspects{.maintenance = 25, .worker = 0, .food_x2 = 0, .industry = 2, .research = 3});
    CHECK(facts({.climate = 3, .gravity = 0, .mineral = 1, .food = 1}) ==
          PlanetProspects{.maintenance = 25, .worker = -25, .food_x2 = 2, .industry = 2, .research = 3});
    CHECK(facts({.climate = 1, .gravity = 2, .mineral = 3}) ==
          PlanetProspects{.maintenance = 25, .worker = -50, .food_x2 = 0, .industry = 5, .research = 3});
    CHECK(facts({.climate = 9, .gravity = 1, .mineral = 4, .food = 3, .special = 11}) ==
          PlanetProspects{.maintenance = 0, .worker = 0, .food_x2 = 6, .industry = 8, .research = 8});
}

TEST_CASE("planet facts: traits and technologies (#250)", "[sim][popup]") {
    CHECK(facts({.climate = 0, .gravity = 0, .no_climate_upkeep = true}).maintenance == 0);
    CHECK(facts({.climate = 0}).maintenance == 50);
    CHECK(facts({.gravity = 0, .light_gravity = true}).worker == 0);
    CHECK(facts({.gravity = 1, .light_gravity = true}).worker == -25);
    CHECK(facts({.gravity = 2, .heavy_gravity = true}).worker == 0);
    CHECK(facts({.gravity = 0, .heavy_gravity = true}).worker == -25);  // the box's own rule
    CHECK(facts({.food = 0, .food_pick = 2}).food_x2 == 0);             // no farming: the bonus does not count
    CHECK(facts({.food = 0, .food_pick = 2, .food_anywhere = true}).food_x2 == 4);
    CHECK(facts({.food = 1, .food_pick = -2}).food_x2 == 1);
    CHECK(facts({.climate = 4, .food = 1, .water_dweller = true}).food_x2 == 4);  // as a planet of climate 8
    CHECK(facts({.climate = 5, .food = 2, .water_dweller = true}).food_x2 == 6);  // as climate 9
    CHECK(facts({.mineral = 0, .industry_pick = -1}).industry == 1);
    CHECK(facts({.mineral = 0, .industry_plus_one = true}).industry == 2);
    CHECK(facts({.special = 10, .research_pick = 1, .research_plus_one = true}).research == 7);
}
