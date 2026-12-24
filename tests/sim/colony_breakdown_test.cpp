// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The boxes that say what a colony's numbers consist of (docs/re/colony-screen.md "Where the numbers come from", #264):
// their parts add up to what the economy wrote into the colony.
#include "openmoo2/sim/colony_breakdown.hpp"

#include <catch2/catch_test_macros.hpp>
#include <numeric>

#include "economy_support.hpp"
#include "openmoo2/sim/colony_attack.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Sum of all parts of one job's breakdown.
int parts_total(const JobBreakdown& b, int half) {
    int sum = b.base + b.water_dwellers + b.special + b.empire_tech + b.natives + b.androids;
    sum = std::accumulate(b.races.begin(), b.races.end(), sum);
    for (const auto& [id, value] : b.techs) {
        sum += value;
    }
    for (const auto& [id, value] : b.buildings) {
        sum += value;
    }
    sum = sum * b.parts / half + b.gravity + b.conquered + b.blockade + b.morale + b.government + b.leader;
    return sum;
}

}  // namespace

TEST_CASE("colony breakdown: the parts add up to the colony's numbers on the generated cases", "[economy][colony]") {
    const EconomyRules rules = classic_economy_rules();
    int colonies = 0;
    for (const auto& c : economy_cases::all()) {
        EconomyState s = make_state(c);
        Economy econ(s, rules);
        econ.all_colony_calculations();
        for (const int col : econ.live_colonies()) {
            INFO(c.name << " colony " << col);
            if (s.colonies.u8(col, 0x0A) == 0 || econ.production_blackout(col)) {
                continue;
            }
            ++colonies;
            const MoraleBreakdown m = econ.morale_breakdown(col);
            CHECK(m.total() == s.colonies.i8(col, 7));
            CHECK(econ.money_breakdown(col).total() == s.colonies.i16(col, 0xED));
            CHECK(econ.job_breakdown(col, 0).total == s.colonies.i16(col, 0xE7));
            CHECK(econ.job_breakdown(col, 1).total == s.colonies.i16(col, 0xE9));
            CHECK(econ.job_breakdown(col, 2).total == s.colonies.i16(col, 0xEB));
        }
    }
    CHECK(colonies > 10);
}

TEST_CASE("colony breakdown: a small colony, line by line", "[economy][colony]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    s.planets.w8(s.colonies.i16(0, 2), 0x0F, 10);  // the special that helps scientists
    econ.all_colony_calculations();
    // Two farmers, two workers, one scientist; buildings 4, 7, 9; morale -4.
    const JobBreakdown food = econ.job_breakdown(0, 0);
    CHECK(food.base == 12);  // half units
    CHECK(food.buildings == std::vector<std::pair<int, int>>{{4, 4}});
    CHECK(food.morale == 2 * 8 * -4);
    const JobBreakdown industry = econ.job_breakdown(0, 1);
    CHECK(industry.base == 6);
    CHECK(industry.buildings == std::vector<std::pair<int, int>>{{7, 2}, {4, 2}});
    CHECK(industry.whole == std::vector<std::pair<int, int>>{{7, 5}});
    CHECK(industry.morale == 2 * 5 * -4);
    for (const int job : {0, 1}) {
        const JobBreakdown b = econ.job_breakdown(0, job);
        CHECK(parts_total(b, job == 0 ? 2 : 1) == 20 * (job == 0 ? 16 : 10) + b.morale);
    }
    // The original's box counts the special once more, in twentieths.
    const JobBreakdown research = econ.job_breakdown(0, 2);
    CHECK(research.special == 2);
    s.colonies.w8(0, 7, 0);
    const JobBreakdown right = econ.job_breakdown(0, 2, false);
    const JobBreakdown twice = econ.job_breakdown(0, 2, true);
    CHECK(right.special == twice.special);
    CHECK(right.total <= twice.total);
}

TEST_CASE("garrison block: the troops of a colony without an attacker", "[colony][ground]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = EconomyRules::from_rule_file(*file);
    const auto combat = CombatRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    REQUIRE(combat.has_value());
    EconomyState s = make_state(economy_cases::all().front());
    s.colonies.w16(0, 0x130, 3);
    s.colonies.w16(0, 0x132, 2);
    const Economy econ(s, *rules);
    const ground::Block block = garrison_block(s, econ, *combat, 0);
    const auto word = [&](std::size_t at) {
        return static_cast<int>(block[at]) | (static_cast<int>(block[at + 1]) << 8);
    };
    CHECK(word(0x0A) == 2);  // vehicles, infantry, militia
    CHECK(word(0x0C) == 3);
    CHECK(word(0x0E) == 1);  // a fifth of the five colonists
}

TEST_CASE("garrison block: the original forgets the governor, the repair counts and names him (#843, #855)",
          "[colony][ground]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = EconomyRules::from_rule_file(*file);
    auto combat = CombatRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    REQUIRE(combat.has_value());
    EconomyState s = make_state(economy_cases::all().front());
    s.colonies.w16(0, 0x130, 3);
    const int star = s.planets.i16(s.colonies.i16(0, 2), 2);
    constexpr int kGovernor = 5;
    s.stars.w8(star, 0x42 + s.colonies.i8(0, 0), kGovernor);
    s.leaders.w8(kGovernor, 0x37, 0);
    s.leaders.w8(kGovernor, 0x3A, static_cast<std::uint8_t>(s.colonies.i8(0, 0)));
    s.leaders.w16(kGovernor, 0x24, 0);
    s.leaders.w32(kGovernor, 0x26, 8);  // the better troop skill: 3 points a level
    const Economy econ(s, *rules);
    REQUIRE(econ.colony_officer(0) == kGovernor);
    const ground::Block original = garrison_block(s, econ, *combat, 0);
    CHECK(ground::word(original, 0x34) == 0);
    CHECK(original[0x36] == 0);
    combat->fix_troop_numbers = true;
    const ground::Block fixed = garrison_block(s, econ, *combat, 0);
    CHECK(ground::word(fixed, 0x34) == 3);
    CHECK(fixed[0x36] == kGovernor);
    CHECK(ground::word(fixed, 4) == ground::word(original, 4) + 3);  // the infantry's strength
}
