// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The combat rules (docs/re/combat.md) against the model: generated cases, a negative control, and a few readable
// hand-made checks. Cases: tests/sim/combat_cases_*.inc from original/tools/combat_unit_cases.py.
#include <catch2/catch_test_macros.hpp>

#include "combat_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

TEST_CASE("combat rules: the classic set loads and every table has its shape", "[combat]") {
    const CombatRules r = classic_combat_rules();
    CHECK(r.range_to_hit[8] == -85);
    CHECK(r.weapon(38).dmax == 400);
    CHECK(r.shield_level[5] == 10);
    CHECK(r.crew[4][1] == 75);
}

TEST_CASE("combat rules: a damaged table is an error that names the entry", "[combat]") {
    auto parsed = RuleFile::parse(
        "openmoo2-rules 1\nruleset t\ntable combat.range_to_hit 1 8\n 0 0 -10 -20 -30 -40 -55 -70\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = CombatRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("combat.range_to_hit") != std::string::npos);
    CHECK(rules.error().find("1 x 9") != std::string::npos);
}

TEST_CASE("combat: beam shots reproduce the model on the generated cases", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kBeam, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: damage to a ship, shields and speed reproduce the model", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kDamage, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: missiles and torpedoes reproduce the model", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kMissile, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: side bonuses, initiative and turn effects reproduce the model", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kBonus, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: the auto-resolve battle (volleys, round loop, loader, leader bonuses) reproduces the model",
          "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kAuto, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: ground fights, boarding and raids reproduce the model", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kGround, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: fighters, special weapons and the energy store reproduce the model", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kFighter, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: the whole auto-resolve battle (loaders, losses, leaders, hooks) reproduces the model", "[combat]") {
    const CombatRules rules = classic_combat_rules();
    std::string failures;
    CHECK(run_group(combat_cases::kStrategic, rules, &failures) == 0);
    INFO(failures);
}

TEST_CASE("combat: negative control, a changed rule table makes the comparison fail", "[combat]") {
    const CombatRules base = classic_combat_rules();
    CombatRules shifted = base;
    shifted.range_to_hit[3] += 1;
    shifted.range_damage[2] += 1;
    shifted.shield_level[2] += 1;
    shifted.weapons[3][4] += 1;
    shifted.crew[2][2] += 1;
    CHECK(run_group(combat_cases::kBeam, shifted) > 0);
    CHECK(run_group(combat_cases::kDamage, shifted) > 0);
    CHECK(run_group(combat_cases::kBonus, shifted) > 0);
    shifted.hull[3][0] += 1;
    shifted.hull[4][5] += 3;
    shifted.component[9][1] += 4;
    CHECK(run_group(combat_cases::kAuto, shifted) > 0);
    shifted.ground_armour[2][1] += 3;
    shifted.ground_rifle[1][1] += 3;
    shifted.crew[3][3] += 2;
    CHECK(run_group(combat_cases::kGround, shifted) > 0);
    shifted.hull[2][5] += 5;
    shifted.hull[1][0] += 1;
    CHECK(run_group(combat_cases::kStrategic, shifted) > 0);
    shifted.weapons[23][4] += 2;
    shifted.weapons[5][4] += 1;
    shifted.weapons[34][4] += 3;
    CHECK(run_group(combat_cases::kFighter, shifted) > 0);
    shifted.weapons[20][4] += 1;
    shifted.weapons[16][4] += 1;
    shifted.armour_bonus[2] += 7;
    CHECK(run_group(combat_cases::kMissile, shifted) > 0);
    // a different random start state must fail every group too
    CHECK(run_group(combat_cases::kBeam, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kDamage, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kMissile, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kBonus, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kAuto, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kGround, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kFighter, base, nullptr, 1) > 0);
    CHECK(run_group(combat_cases::kStrategic, base, nullptr, 1) > 0);
}
