// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a weapon would do to a target, for the numbers on the battle screen (#468): the rules of the shot itself
// (Combat::beam_aim), counted over all throws. Reads only, draws no random number.
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kAllSides = 0x100, kSplits = 0x200;  // modifications: hits all four sides; four parts
constexpr int kThrows = 100;

// Beams: every throw once.
ShotForecast beam_forecast(const BeamAim& aim, bool target, bool planet, bool dodges) {
    ShotForecast f{.low = aim.high, .high = aim.low, .shots = aim.shots};
    if (!target) {
        f.low = aim.low;
        f.high = aim.high;
    }
    int hits = 0;
    for (int thrown = 1; target && thrown <= kThrows; ++thrown) {
        if (const int roll = Combat::beam_roll(aim, thrown); roll >= aim.threshold) {
            const int damage = Combat::beam_damage(aim, roll);
            ++hits;
            f.low = std::min(f.low, damage);
            f.high = std::max(f.high, damage);
        }
    }
    if (target) {
        constexpr int kNotDodged = 70;
        f.chance = dodges ? (hits * kNotDodged + kThrows / 2) / kThrows : hits;
    }
    if (planet) {
        f.low /= 2;
        f.high /= 2;
    }
    const int sides = (aim.mods & kAllSides) != 0 ? 4 : 1;
    f.low *= sides;
    f.high *= sides;
    return f;
}

}  // namespace

// Arc, distance and whether the weapon may be used against the target at all.
bool TacticalBattle::slot_reaches(int ship, int k, int target, bool is_stack) const {
    if (k < 0 || k >= 8 || ship < 0 || ship >= count() || target < 0 ||
        target >= (is_stack ? kTacticalStacks : count())) {
        return false;
    }
    const RecordTable& S = ships();
    const int weapon = S.i16(ship, sf::weapon(k, sf::w_id));
    if (weapon == 0) {
        return false;
    }
    const int b =
        is_stack ? bearing_xy(ship, stacks().i16(target, mf::x), stacks().i16(target, mf::y)) : bearing(ship, target);
    const int flag = is_stack ? 1 : 0;
    return (S.u8(ship, sf::weapon(k, sf::w_arc)) & arc_of_bearing(b)) != 0 &&
           weapon_in_range(k, ship, target, flag, 0) != 0 &&
           target_legal(weapon, S.u16(ship, sf::weapon(k, sf::w_mods)), target, flag) != 0;
}

bool TacticalBattle::slot_has_shot(int k) const {
    const int cur = s_.current;
    if (k < 0 || k >= 8 || cur < 0 || cur >= count()) {
        return false;
    }
    const RecordTable& S = ships();
    const int weapon = S.i16(cur, sf::weapon(k, sf::w_id));
    const int ammo = S.i16(cur, sf::weapon(k, sf::w_ammo));
    const bool loaded = w_kind(weapon) == 2 ? ammo == 0 : ammo != 0;
    return weapon != 0 && loaded &&
           (S.u8(cur, sf::weapon(k, sf::w_shots)) != 0 ||
            (S.u8(cur, sf::weapon(k, sf::w_fired)) == 1 && S.u8(cur, sf::weapon(k, sf::w_count)) != 0));
}

bool TacticalBattle::slot_would_fire(int k, int target, bool is_stack) const {
    const int cur = s_.current;
    if (k < 0 || k >= 8 || cur < 0 || cur >= count() || target < 0 ||
        target >= (is_stack ? kTacticalStacks : count())) {
        return false;
    }
    const RecordTable& S = ships();
    const int weapon = S.i16(cur, sf::weapon(k, sf::w_id));
    if (weapon == 0 || S.i8(cur, sf::weapon(k, sf::w_state)) != 1 || !slot_has_shot(k)) {
        return false;
    }
    const int flag = is_stack ? 1 : 0;
    const int b =
        is_stack ? bearing_xy(cur, stacks().i16(target, mf::x), stacks().i16(target, mf::y)) : bearing(cur, target);
    const int arc = arc_mask_effects() == 0 ? 0xF : arc_of_bearing(b);  // Q9
    return (S.u8(cur, sf::weapon(k, sf::w_arc)) & arc) != 0 && weapon_in_range(k, cur, target, flag, 0) != 0 &&
           target_legal(weapon, S.u16(cur, sf::weapon(k, sf::w_mods)), target, flag) != 0;
}

// Damage and chance by the weapon's kind.
ShotForecast TacticalBattle::shot_forecast(int ship, int weapon, int mods, int target, bool is_stack) const {
    if (ship < 0 || ship >= count() || target >= (is_stack ? kTacticalStacks : count())) {
        return {};
    }
    const CombatWeapon w = r_.weapon(weapon);
    const int owner = ships().u8(ship, sf::owner);
    const bool planet = target == 0 && !is_stack;
    ShotForecast f;
    switch (w.kind) {
        case 0:
            f = beam_forecast(c_.beam_aim(ship, target, weapon, mods, is_stack ? 1 : 0), target >= 0, planet,
                              target >= 0 && c_.dodges_beams(target, is_stack ? 1 : 0));
            break;
        case 1:
        case 2: {
            int damage = c_.missile_start_damage(weapon, mods, owner);
            if (r_.has_own_dissipation(weapon) && target >= 0 && (mods & 0x20) == 0) {
                const int band = is_stack ? range_to_stack(ship, target) : range_to_ship(ship, target);
                // The original forecast is launch damage, the most a shot can do: so the near end of the band (#3035).
                const int cells = c_.torpedo_loss_cells(weapon, mods, owner, (3 * band - 2) * 20);
                damage = std::clamp(damage - r_.dissipation_change(weapon) * cells, 0, std::max(damage, 0));
            }
            if (planet && w.kind == 2) {
                damage /= 2;
            }
            f.low = f.high = damage * ((mods & kAllSides) != 0 ? 4 : 1);
            f.shots = (mods & kSplits) != 0 ? 4 : 1;
            break;
        }
        case 3:  // as planet_salvo
            f.low = w.dmin * ordnance(owner) / 100;
            f.high = w.dmax * ordnance(owner) / 100;
            break;
        case 4:
            if (weapon >= 0x1C && weapon <= 0x1F) {
                f.shots = r_.fighter_shots[static_cast<std::size_t>(weapon - 0x1C)];
            }
            break;
        default:  // devices have no damage of their own
            break;
    }
    OPENMOO2_LOG_TRACE("sim", "forecast: ship {} weapon {} at {} {}: {} %, damage {}..{}, {} shots", ship, weapon,
                       is_stack ? "stack" : "ship", target, f.chance, f.low, f.high, f.shots);
    return f;
}

// The side a beam from there would hit.
int TacticalBattle::shield_towards(int of, int from) const {
    if (of < 0 || of >= count() || from < 0 || from >= count()) {
        return 0;
    }
    return ships().i16(of, sf::shield_facing + 2 * Combat::facing_shield(bearing(of, from)));
}

}  // namespace openmoo2::sim
