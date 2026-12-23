// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen's weapon damage column (docs/re/ship-design-screen.md "Weapon lines"): the modifier rules on
// the weapon's damage range and the weapons that show a word. Numbers only.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules.
content::GameRules classic_rules() {
    const auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(rules.has_value());
    return *rules;
}

// A beam with a plain range: the first weapon id whose range is wider than one point.
int ranged_beam(const CombatRules& combat) {
    int found = 0;
    for (int id = 1; id < static_cast<int>(kCombatWeaponCount) && found == 0; ++id) {
        const CombatWeapon w = combat.weapon(id);
        if (w.kind == 0 && w.dmin >= 1 && w.dmax >= 2 * w.dmin + 2 && w.dmax < 100) {
            found = id;
        }
    }
    REQUIRE(found != 0);  // a suitable beam exists in the rule table
    return found;
}

}  // namespace

TEST_CASE("ship design screen damage: heavy mount and overload raise the range by half, point defence halves it",
          "[sim][ship_design]") {
    const auto rules = classic_rules();
    const int id = ranged_beam(rules.combat);
    const CombatWeapon w = rules.combat.weapon(id);
    const DesignDamage plain = design_weapon_damage(rules.combat, id, 0);
    CHECK(plain.low == w.dmin);
    CHECK(plain.high == w.dmax);
    CHECK_FALSE(plain.text);
    const DesignDamage heavy = design_weapon_damage(rules.combat, id, 2);
    CHECK(heavy.low == w.dmin * 150 / 100);
    CHECK(heavy.high == w.dmax * 150 / 100);
    const DesignDamage overloaded = design_weapon_damage(rules.combat, id, 0x4000);
    CHECK(overloaded.low == heavy.low);
    CHECK(overloaded.high == heavy.high);
    const DesignDamage defence = design_weapon_damage(rules.combat, id, 4);
    CHECK(defence.low == (w.dmin * 50 + 50) / 100);
    CHECK(defence.high == std::max(defence.low, w.dmax * 50 / 100));
    // The overload bit wins over the point defence bit, as the original tests it first.
    const DesignDamage both = design_weapon_damage(rules.combat, id, 0x4004);
    CHECK(both.low == heavy.low);
}

TEST_CASE("ship design screen damage: the special weapons show a word instead of numbers", "[sim][ship_design]") {
    const auto rules = classic_rules();
    for (const int id : {0x0D, 0x19, 0x1A, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x27}) {
        CHECK(design_weapon_damage(rules.combat, id, 0).text);
    }
    CHECK_FALSE(design_weapon_damage(rules.combat, 3, 0).text);
}
