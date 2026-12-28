// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The combat and ground rule values, read from the rule file.
#include "openmoo2/sim/combat_rules.hpp"

#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// Reads every table; fails on a missing row or a value out of range.
Expected<CombatRules, std::string> CombatRules::from_rule_file(const RuleFile& f) {
    CombatRules r;
    OPENMOO2_TRY(row(f, "combat.range_to_hit", r.range_to_hit, -200, 200));
    OPENMOO2_TRY(row(f, "combat.range_damage", r.range_damage, -200, 200));
    OPENMOO2_TRY(matrix(f, "combat.crew", r.crew, 0, 30000));
    OPENMOO2_TRY(matrix(f, "combat.weapons", r.weapons, 0, 65535));
    // The damage is drawn between the last two columns and kept in 16 bits with a sign (#1468).
    constexpr std::int32_t kKinds = 5, kMostReload = 255, kMostDamage = 30000;
    for (std::size_t i = 0; i < r.weapons.size(); ++i) {
        const auto& w = r.weapons[i];
        constexpr std::string_view kName = "combat.weapons";
        if (w[0] > kKinds) {
            return rule_outside(f, kName, i, 0, w[0], 0, kKinds);
        }
        if (w[1] > kMostReload) {
            return rule_outside(f, kName, i, 1, w[1], 0, kMostReload);
        }
        if (w[4] > kMostDamage) {
            return rule_outside(f, kName, i, 4, w[4], 0, kMostDamage);
        }
        if (w[3] > w[4]) {
            return Unexpected{rule_at(f, kName, i, 3) + ": the lowest damage (" + std::to_string(w[3]) +
                              ") is above the highest one, " + rule_number(f, kName, i, 4) + " (" +
                              std::to_string(w[4]) + ")"};
        }
    }
    OPENMOO2_TRY(row(f, "combat.shield_level", r.shield_level, 0, 1000));
    OPENMOO2_TRY(row(f, "combat.net_chance", r.net_chance, -32768, 32767));
    OPENMOO2_TRY(row(f, "combat.computer_attack", r.computer_attack, -1000, 1000));
    OPENMOO2_TRY(row(f, "combat.armour_bonus", r.armour_bonus, -100, 10000));
    // The damage to a planet is divided by the bonus + 100 of its owner's best armour, which is never "none".
    for (std::size_t i = 1; i < r.armour_bonus.size(); ++i) {
        if (r.armour_bonus[i] <= -100) {
            return Unexpected{rule_at(f, "combat.armour_bonus", 0, i) +
                              ": only the first number (no armour) may be -100"};
        }
    }
    OPENMOO2_TRY(matrix(f, "combat.hull", r.hull, -1000, 30000));
    OPENMOO2_TRY(matrix(f, "combat.component", r.component, -1000, 1000));
    OPENMOO2_TRY(matrix(f, "ground.armour", r.ground_armour, -32768, 255));
    OPENMOO2_TRY(matrix(f, "ground.rifle", r.ground_rifle, -32768, 255));
    OPENMOO2_TRY(matrix(f, "ground.shield", r.ground_shield, -32768, 255));
    OPENMOO2_TRY(technologies(f, "ground.armour", r.ground_armour));
    OPENMOO2_TRY(technologies(f, "ground.rifle", r.ground_rifle));
    OPENMOO2_TRY(technologies(f, "ground.shield", r.ground_shield));
    OPENMOO2_TRY(row(f, "ground.no_player", r.ground_no_player, 0, 255));
    return r;
}

}  // namespace openmoo2::sim
