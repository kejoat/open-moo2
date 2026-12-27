// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The combat and ground rule values, read from the rule file.
#include "openmoo2/sim/combat_rules.hpp"

#include <algorithm>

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
    // The damage is drawn between columns 4 and 5 and kept in 16 bits with a sign (#1468).
    constexpr std::int32_t kKinds = 5, kMostReload = 255, kMostDamage = 30000;
    for (std::size_t i = 0; i < r.weapons.size(); ++i) {
        const auto& w = r.weapons[i];
        if (w[0] > kKinds || w[1] > kMostReload || w[4] > kMostDamage || w[3] > w[4]) {
            return Unexpected{at(*f.find("combat.weapons"), "combat.weapons") + " row " + std::to_string(i + 1) +
                              ": the kind is 0..5, the reload 0..255, and the damage goes from column 4 (" +
                              std::to_string(w[3]) + ") up to column 5 (" + std::to_string(w[4]) + "), at most 30000"};
        }
    }
    OPENMOO2_TRY(row(f, "combat.shield_level", r.shield_level, 0, 1000));
    OPENMOO2_TRY(row(f, "combat.net_chance", r.net_chance, -32768, 32767));
    OPENMOO2_TRY(row(f, "combat.computer_attack", r.computer_attack, -1000, 1000));
    OPENMOO2_TRY(row(f, "combat.armour_bonus", r.armour_bonus, -100, 10000));
    // The damage to a planet is divided by the bonus + 100 of its owner's best armour, which is never "none".
    if (std::any_of(r.armour_bonus.begin() + 1, r.armour_bonus.end(), [](std::int32_t v) { return v <= -100; })) {
        return Unexpected{at(*f.find("combat.armour_bonus"), "combat.armour_bonus") +
                          ": only column 1 (no armour) may be -100"};
    }
    OPENMOO2_TRY(matrix(f, "combat.hull", r.hull, -1000, 30000));
    OPENMOO2_TRY(matrix(f, "combat.component", r.component, -1000, 1000));
    OPENMOO2_TRY(matrix(f, "ground.armour", r.ground_armour, -32768, 255));
    OPENMOO2_TRY(matrix(f, "ground.rifle", r.ground_rifle, -32768, 255));
    OPENMOO2_TRY(matrix(f, "ground.shield", r.ground_shield, -32768, 255));
    OPENMOO2_TRY(row(f, "ground.no_player", r.ground_no_player, 0, 255));
    return r;
}

}  // namespace openmoo2::sim
