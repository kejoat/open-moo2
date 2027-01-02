// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ship design screen's read-outs of one template (ship_design_screen_view.hpp): defences, attack, weapon lines.
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ship_design_screen_view.hpp"
#include "ship_design_internal.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kPlayerColour = 0x26;

// Adds the traits of the race to the numbers of a design: what the finished ship has (ship_details, combat_speed).
void add_race_traits(ShipDesignView& v, const RecordTable& players, int p, int parsecs, int fast_speed,
                     bool whole_evasion) {
    const int defence = players.i8(p, dsg::kPlAcc1);
    v.beam_attack += players.i8(p, dsg::kPlAcc2);
    v.beam_defense += defence;
    v.missile_evasion += whole_evasion ? defence : defence / 2;  // the original's ship window halves it
    if (players.u8(p, dsg::kPlOfficerFtl) != 0) {                // the fast ships trait
        v.combat_speed += fast_speed;
        v.beam_defense += 5 * fast_speed;
        v.parsecs += parsecs;
    }
}

// Ship special ids the read-outs depend on (the special's table row).
constexpr int kSpecialSpeed = 2, kSpecialTargeting = 5;
constexpr int kSpecialMissileA = 9;
constexpr int kSpecialDamageReduce = 13;
constexpr int kSpecialArmourTriple = 14;     // triples the armour points
constexpr int kSpecialStructureTriple = 27;  // triples the structure points
constexpr int kSpecialDefenceA = 0x11;
constexpr int kSpecialDefenceB = 0x12;
constexpr int kSpecialShieldBoost = 20;
constexpr int kSpecialMissileB = 0x15;
constexpr int kSpecialMissileC = 0x26;

// The weapon ids whose damage column shows a word (special weapons with their own rules).
bool word_damage(int w) {
    switch (w) {
        case 0x0D:
        case 0x19:
        case 0x1A:
        case 0x1C:
        case 0x1D:
        case 0x1E:
        case 0x1F:
        case 0x20:
        case 0x21:
        case 0x22:
        case 0x23:
        case 0x24:
        case 0x25:
        case 0x27:
            return true;
        default:
            return false;
    }
}

// Rule table cell with the row clamped.
template <typename Matrix>
int cell(const Matrix& m, int row, std::size_t col, int rows) {
    return static_cast<int>(m[static_cast<std::size_t>(std::clamp(row, 0, rows - 1))][col]);
}

}  // namespace

// Damage range with the modifications that change it, or the mark for a word instead of numbers.
DesignDamage design_weapon_damage(const CombatRules& combat, int weapon, int mods) {
    DesignDamage d;
    if (word_damage(weapon)) {
        d.text = true;
        return d;
    }
    const CombatWeapon w = combat.weapon(weapon);
    d.low = w.dmin;
    d.high = w.dmax;
    if ((mods & 0x4000) != 0) {
        d.low = d.low * 150 / 100;
        d.high = d.high * 150 / 100;
    } else if ((mods & 4) != 0) {
        d.low = (d.low * 50 + 50) / 100;
        d.high = std::max(d.low, w.dmax * 50 / 100);
    } else if ((mods & 2) != 0) {
        d.low = d.low * 150 / 100;
        d.high = d.high * 150 / 100;
    }
    return d;
}

ShipDesignView make_ship_design_view(const DesignRules& design, const CombatRules& combat, DesignState state, int p,
                                     int slot) {
    OPENMOO2_LOG_TRACE("sim", "design screen view of empire {}, slot {}", p, slot);
    state.current = p;
    state.speed_flag = 1;  // the screen starts with the augmented-engine switch on
    ShipDesign sd(design, state);
    const RecordTable t = sd.initial_template(p, slot);
    return dsg::view_of_template(design, combat, sd, state.players, p, slot, t);
}

// Every read-out of the screen from a template.
ShipDesignView dsg::view_of_template(const DesignRules& design, const CombatRules& combat, ShipDesign& sd,
                                     const RecordTable& players, int p, int slot, const RecordTable& t) {
    ShipDesignView v;
    v.viewer = static_cast<PlayerId>(p);
    v.slot = slot;
    v.colour = empire_colour(players.u8(p, kPlayerColour));
    for (int i = 0; i < 0x40 && t.u8(0, i) != 0; ++i) {
        v.name.push_back(static_cast<char>(t.u8(0, i)));
    }
    v.hull = t.i16(0, kTHull);
    v.picture = t.i16(0, kTPicture);
    v.hull_space = static_cast<int>(t.u32(0, kTHullSpace));
    v.space_used = static_cast<int>(t.u32(0, kTSpaceUsed));
    v.cost = static_cast<int>(t.u32(0, kTCost));
    v.can_build = ShipDesign::build_button_exists(t);
    v.drive = t.i16(0, kTDrive);
    v.parsecs = cell(design.drive, v.drive, 25, kDesignDrives);
    v.combat_speed = static_cast<int>(sd.design_speed(t));
    const bool triple = ShipDesign::has_special(t, kSpecialArmourTriple);
    v.structure =
        static_cast<int>(sd.hull_structure(v.hull, ShipDesign::has_special(t, kSpecialStructureTriple) ? 1 : 0, p));
    v.armour = t.i16(0, kTArmour);
    const int hp = cell(design.hull, v.hull, 2, kDesignHulls);
    const int pct = cell(design.armour, v.armour, 1, kDesignArmours);
    v.armour_points = static_cast<int>(within16(design.stop_sums, hp + hp * pct / 100));
    if (triple) {
        v.armour_points = static_cast<int>(within16(design.stop_sums, v.armour_points * 3));
    }
    v.shield = t.i16(0, kTShield);
    const int level = cell(design.shield, v.shield, 13, kDesignShields);
    v.shield_strength =
        static_cast<int>(within16(design.stop_sums, (v.hull < 5 ? v.hull + 1 : v.hull + 2) * level * 5));
    if (ShipDesign::has_special(t, kSpecialShieldBoost)) {
        v.shield_strength = static_cast<int>(within16(design.stop_sums, v.shield_strength * 3 / 2));
    }
    v.shield_blocked = level + (ShipDesign::has_special(t, kSpecialDamageReduce) ? 3 : 0);
    v.computer = t.i16(0, kTComputer);
    v.beam_attack = cell(design.computer, v.computer, 7, kDesignComputers);
    // The combat bonuses: the original reads them from the design record built from the template, whose speed byte
    // already holds the speed special's +5, and then adds the special's 5 once more before the factor 5.
    // `fix_ship_numbers`: as the battle counts, the speed once and the targeting special in the beam attack.
    const bool fixed = combat.fix_ship_numbers;
    if (fixed && ShipDesign::has_special(t, kSpecialTargeting)) {
        v.beam_attack += 50;
    }
    int speed = v.combat_speed;
    if (!fixed && ShipDesign::has_special(t, kSpecialSpeed)) {
        speed += design.speed_bonus[2];
    }
    int defence = speed * 5;
    int missile = 0;
    if (ShipDesign::has_special(t, kSpecialMissileA)) {
        missile += 0x46;
    }
    if (ShipDesign::has_special(t, kSpecialDefenceA)) {
        defence += 100;
        missile += 50;
    }
    if (ShipDesign::has_special(t, kSpecialDefenceB)) {
        defence += 50;
        missile += 25;
    }
    if (ShipDesign::has_special(t, kSpecialMissileB)) {
        missile += 100;
    }
    if (ShipDesign::has_special(t, kSpecialMissileC)) {
        missile += 130;
    }
    v.beam_defense = defence;
    v.missile_evasion = missile;
    if (design.race_traits_shown) {
        // Without the fix the ship window of 1.31 leaves the parsecs of the trait out: the same number here (#2872).
        add_race_traits(v, players, p, fixed ? design.race_parsecs : 0, design.speed_bonus[3], fixed);
    }
    if (v.combat_speed > 0 && v.combat_speed < combat.minimum_speed[0]) {
        v.beam_defense += (combat.minimum_speed[0] - v.combat_speed) * 5;
        v.combat_speed = combat.minimum_speed[0];
    }
    // The weapon and special system lines of the filled slots.
    for (int k = 0; k < kDesignScreenWeaponSlots; ++k) {
        const int id = t.i16(0, kTWId + 2 * k);
        if (id <= 0) {
            continue;
        }
        DesignWeaponLine w;
        w.slot = k;
        w.weapon = id;
        w.count = t.i16(0, kTWCount + 2 * k);
        w.arc = t.u8(0, kTWArc + k);
        w.mods = t.u16(0, kTWMods + 2 * k);
        w.kind = cell(design.weapon, id, 1, kDesignWeapons);
        const int rack = t.u8(0, kTWAmmo + k);
        w.ammo = w.kind == 1 ? design.shots_for_rack(rack) : rack;
        const auto each = [&](std::uint32_t total) {
            const int e = w.count == 0 ? 0 : static_cast<int>(static_cast<std::int32_t>(total) / w.count);
            return e < 2 ? 1 : e;
        };
        w.cost_each = each(t.u32(0, kTWCost + 4 * k));
        w.space_each = each(t.u32(0, kTWSpace + 4 * k));
        w.cost_all = static_cast<std::int32_t>(t.u32(0, kTWCost + 4 * k));
        w.space_all = static_cast<std::int32_t>(t.u32(0, kTWSpace + 4 * k));
        const DesignDamage d = design_weapon_damage(combat, id, w.mods);
        w.damage_low = d.low;
        w.damage_high = d.high;
        w.damage_text = d.text;
        w.can_add = sd.count_increment_fits(t, k);
        v.weapons.push_back(w);
    }
    for (int k = 0; k < kDesignScreenSpecialSlots; ++k) {
        const int id = t.i16(0, kTSId + 2 * k);
        if (id > 0) {
            v.specials.push_back(id);
        }
    }
    return v;
}

}  // namespace openmoo2::sim
