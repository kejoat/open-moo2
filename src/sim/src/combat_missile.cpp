// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: missiles, torpedoes and fighter stacks (docs/re/combat.md section 7). Follows original/tools/combat.py.
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

// Speed of a stack by weapon; better drives and the fast ships trait add, one modification +4.
int Combat::missile_speed(int weapon, int mods, int owner) const {
    const int w = weapon & 0xFFFF;
    owner = s16(owner);
    const bool players = !layout_of(s_.players).special(owner);
    const bool fast = players && s_.players.u8(owner, pf::fast_ships) != 0;
    bool drive = true;
    int v = 0;
    if (w >= 0xE && w <= 0x11) {
        v = 12;
    } else if (w == 0x12 || w == 0x13) {
        v = 20;
        drive = false;
    } else if (w == 0x14 || w == 0x28) {
        v = 24;
        drive = false;
    } else if (w == 0x1C) {
        v = fast ? 10 : 6;
    } else if (w == 0x1D || w == 0x1E) {
        v = fast ? 12 : 8;
    } else if (w == 0x1F) {
        v = fast ? 14 : 10;
    }
    if (drive) {
        v += (hooks.best_drive(owner) - 1) * 2;
    }
    if ((mods & 0x1000) != 0) {
        v += 4;
    }
    return v;
}

// Best skill for fighters among the side's officers.
int Combat::fleet_pilot_bonus(int owner) const {
    int best = 0;
    for (int j = 0; j < s_.count; ++j) {
        if (!on_side(j, owner)) {
            continue;
        }
        const int leader = s_.ships.i16(j, sf::leader);
        if (leader > -1) {
            const int v = leader_skill(leader, 3);
            if (s16(best) < s16(v)) {
                best = v;
            }
        }
    }
    return best;
}

// Missile defence value of a stack: speed times 5 plus the type's bonus.
int Combat::missile_dcv(int weapon, int owner, int mods) const {
    // the original asks for the speed without the stack's modifiers: a faster stack is no harder to hit
    int v = missile_speed(weapon, r_.fix_damage_quirks ? mods : 0, owner) * 5;
    int bonus = 0;
    if (r_.weapon(weapon).kind == 4) {
        bonus = fleet_pilot_bonus(owner);
        if (!layout_of(s_.players).special(s16(owner)) && s16(owner) != -1) {
            bonus += s_.players.i8(owner, pf::race_defence);
        }
    }
    const int w = weapon & 0xFFFF;
    if (w < 0x12) {
        v += w == 0xE ? -10 : w == 0xF ? 15 : w == 0x10 ? 40 : w == 0x11 ? 70 : 0;
    } else if (w >= 0x1C && w <= 0x1F) {
        v += bonus;
    }
    return s16(v);
}

// Beam attack of the owner's fighters.
int Combat::fighter_attack(int owner) const {
    int v = fleet_attack_bonus(owner);
    const int c = hooks.best_computer(owner);
    v = s16(v + (c >= 0 && c < 6 ? r_.computer_attack[static_cast<std::size_t>(c)] : 0));
    if (!layout_of(s_.players).special(s16(owner))) {
        v += s_.players.i8(owner, pf::race_attack);
    }
    return s16(v + fleet_pilot_bonus(owner) + 50);
}

// Hit points of one unit of a stack (one modification doubles them); nullopt = the weapon has no units.
std::optional<int> Combat::missile_hits(int weapon, int owner, int mods) const {
    const int w = weapon & 0xFFFF;
    int v = 0;
    if (w >= 0xE && w <= 0x11) {
        v = (w - 0xD) * 4;
    } else if ((w >= 0x12 && w <= 0x14) || w == 0x28) {
        v = 5;
    } else if (w >= 0x1C && w <= 0x1F) {
        const int k = w == 0x1C ? 6 : w == 0x1D ? 10 : w == 0x1E ? 8 : 4;
        const int armour = hooks.best_armour(owner);
        const int bonus = armour >= 0 && armour < 7 ? r_.armour_bonus[static_cast<std::size_t>(armour)] : 0;
        v = static_cast<int>((bonus + 100) * k / 200);
    } else {
        return std::nullopt;
    }
    if ((mods & 0x800) != 0) {
        v *= 2;
    }
    return v;
}

// See the header. Only where the original stops with a divide error or never ends, so nothing else changes.
std::optional<int> Combat::stack_hits(int m, int side) const {
    const RecordTable& K = s_.stacks;
    const int weapon = K.i16(m, mf::weapon);
    const int mods = K.u16(m, mf::mods);
    std::optional<int> hits = missile_hits(weapon, side, mods);
    if (hits && s16(*hits) == 0) {
        hits = missile_hits(weapon, K.i16(m, mf::owner), mods);
        if (s16(*hits) == 0) {  // launched by a monster's side: as if with the plainest armour
            hits = (mods & 0x800) != 0 ? 2 : 1;
        }
        OPENMOO2_LOG_TRACE("sim", "missile stack {}: side {} has no armour, a unit keeps {} hit points", m, side,
                           *hits);
    }
    return hits;
}

// Turns damage into destroyed units and keeps the rest for the next hit.
int Combat::missile_hit(int m, int dmg) {
    RecordTable& K = s_.stacks;
    const std::optional<int> unit = stack_hits(m, s_.ships.u8(K.i16(m, mf::ship), sf::owner));
    if (!unit) {
        OPENMOO2_LOG_WARN("sim", "missile stack {}: weapon {} lacks hit points for a unit, damage ignored", m,
                          K.i16(m, mf::weapon));
        fault();
        return 0;
    }
    const int hits = s16(*unit);
    dmg = s16(dmg);
    if (hits < dmg) {
        dmg = hits;
    }
    dmg = s16(dmg + K.i16(m, mf::partial));
    int kills = 0;
    while (hits <= dmg) {
        if (hits <= 0) {
            OPENMOO2_LOG_WARN("sim", "missile stack {}: units with {} hit points, counting stops", m, hits);
            fault();  // a unit with 0 hit points would never end this loop in the original
            break;
        }
        ++kills;
        dmg = s16(dmg - hits);
    }
    K.w16(m, mf::partial, dmg);
    OPENMOO2_LOG_TRACE("sim", "missile stack {}: {} units destroyed, {} damage carried", m, kills, dmg);
    return kills;
}

// The ship's missile defence against this stack, after the attacker's scanners and the modifications.
int Combat::missile_evasion(int t, int owner, int mods, int weapon) const {
    int v = s_.ships.i16(t, sf::missile_defence);
    if (!layout_of(s_.players).special(s16(owner))) {
        if (s_.players.u8(owner, pf::scanner_70) == 3) {
            v = s16(v - 70);
        } else if (s_.players.u8(owner, pf::scanner_40) == 3) {
            v = s16(v - 40);
        } else if (s_.players.u8(owner, pf::scanner_20) == 3) {
            v = s16(v - 20);
        }
    } else {
        v = s16(v - 40);
    }
    if (v < 0) {
        v = 0;
    } else if ((mods & 0x400) != 0) {
        v = v / 2;
    }
    if (weapon == 0x28) {
        v = 0;
    }
    return v;
}

// Damage of one unit when it starts: ordnance percent, more with one modification.
int Combat::missile_start_damage(int weapon, int mods, int owner) const {
    int ordn = s16(s_.ordnance_of(owner));
    if ((mods & 0x4000) != 0) {
        ordn += 50;
    }
    return static_cast<int>(tdiv(static_cast<std::int64_t>(s16(ordn)) * r_.weapon(weapon).dmax, 100));
}

// Damage of one unit at its target: two torpedoes lose strength with the distance flown; half on the planet.
int Combat::missile_damage_per_hit(int m) {
    RecordTable& K = s_.stacks;
    const int w = K.i16(m, mf::weapon);
    const int mods = K.u16(m, mf::mods);
    const int owner = K.i16(m, mf::owner);
    std::int64_t dmg = missile_start_damage(w, mods, owner);
    if ((w == 0x14 || w == 0x28) && (mods & 0x20) == 0) {
        std::int64_t cut = 0;
        if (w == 0x14) {
            const int left = s16(missile_speed(0x14, s16(mods), owner) * 20 - K.i16(m, mf::flight) - 20);
            cut = tdiv(std::max(left, 0), 20) * 5;
        } else {
            const int left = s16(10000 - K.i16(m, mf::flight) - 20);
            cut = tdiv(std::max(left, 0), 20) * 15;
        }
        dmg = s16(dmg) - cut;
        if (s16(dmg) <= 0) {
            K.w16(m, mf::count, 0);
        }
    }
    if (K.i16(m, mf::target) == 0 && r_.weapon(w).kind == 2) {
        dmg = s16(dmg) / 2;
    }
    return s16(dmg);
}

// The shield facing with the fewest points.
int Combat::weakest_shield(int t) const {
    int low = 200;
    int best = 0;
    for (int f = 0; f < 4; ++f) {
        const int v = s_.ships.i16(t, sf::shield_facing + 2 * f);
        if (!(low <= v)) {
            best = f;
            low = v;
        }
    }
    return best;
}

// A stack arrives at its target: final fire, rolls and damage, or the fighters' attack.
void Combat::resolve_missile(int m, int x, int y) {
    RecordTable& K = s_.stacks;
    RecordTable& S = s_.ships;
    if (K.u8(m, mf::state) != 1) {
        return;
    }
    const int t = K.i16(m, mf::target);
    if (K.i16(m, mf::ship) == t && K.u8(m, mf::target_is_stack) == 0) {
        // reload: a stack aimed at its own launcher gives its units back
        int units = static_cast<int>(K.i16(m, mf::count) / 4);
        int k = 0;
        while (units != 0 && k < 8) {
            const int sh = K.i16(m, mf::ship);
            if (S.i16(sh, sf::weapon(k, sf::w_id)) == K.i16(m, mf::weapon) &&
                S.i16(sh, sf::weapon(k, sf::w_ammo)) == 0) {
                S.w16(sh, sf::weapon(k, sf::w_ammo), 1);
                S.w8(sh, sf::weapon(k, sf::w_shots), 0);
                if (units < S.u8(sh, sf::weapon(k, sf::w_count))) {
                    S.w8(sh, sf::weapon(k, sf::w_count), units);
                    units = 0;
                } else {
                    units = s16(units - S.u8(sh, sf::weapon(k, sf::w_count)));
                }
            }
            ++k;
        }
        OPENMOO2_LOG_DEBUG("sim", "missile stack {} returns to its launcher, ship {}", m, K.i16(m, mf::ship));
        hooks.kill_missile(m);
        return;
    }
    if (hooks.target_alive(m) == 0) {
        return;
    }
    int ev = 0;
    int facing = 0;
    const bool fighter = r_.weapon(s16(K.i16(m, mf::weapon))).kind == 4;
    // Against a ship: the missile field takes units, then final fire, then the side that is hit.
    if (K.u8(m, mf::target_is_stack) == 0) {
        if (has_special(t, sp::missile_field) != 0) {
            int i = 0;
            while (i < K.i16(m, mf::count)) {
                if (rnd(100) < 50) {
                    K.w16(m, mf::count, K.i16(m, mf::count) - 1);
                }
                ++i;
            }
        }
        hooks.final_fire(t, x, y, m);
        (void)hooks.bearing_xy(t, K.i16(m, mf::x), K.i16(m, mf::y));
        if (fighter) {
            facing = weakest_shield(t);
        } else {
            facing = facing_shield(hooks.bearing_xy(t, K.i16(m, mf::x), K.i16(m, mf::y)));
            ev = missile_evasion(t, K.i16(m, mf::owner), K.u16(m, mf::mods), K.i16(m, mf::weapon));
        }
    }
    if (K.i16(m, mf::count) <= 0) {
        hooks.kill_missile(m);
        return;
    }
    // One modification splits each missile into four.
    const int mods_u = K.u16(m, mf::mods);
    if ((mods_u & 0x200) != 0) {
        K.w16(m, mf::count, K.i16(m, mf::count) * 4);
    }
    OPENMOO2_LOG_DEBUG("sim", "missile stack {} (weapon {}) reaches target {}: {} units, evasion {}, facing {}", m,
                       K.i16(m, mf::weapon), t, K.i16(m, mf::count), ev, facing);
    if (fighter) {
        fighter_attack_stack(m, t, x, y, facing);
        return;
    }
    const int dmg = missile_damage_per_hit(m);
    const int mods = s16(mods_u);
    const int drive_first = mods_u & 0x2000;
    // One roll per unit; devices and the cloak can turn a hit into a miss.
    int i = 0;
    while (i < K.i16(m, mf::count)) {
        int roll = rnd(100);
        if (has_special(t, sp::miss_chance) != 0 && rnd(100) < 30) {
            roll = -1000;
        }
        if (S.u8(t, sf::cloak_state) == 1 && rnd(100) < 50) {
            roll = -1000;
        }
        if (s16(roll) > ev) {
            if ((mods_u & 0x100) != 0) {
                for (int f = 0; f < 4; ++f) {
                    (void)ship_damage(t, dmg, f, mods, 0, 0, 0, drive_first);
                }
            } else {
                (void)ship_damage(t, dmg, facing, mods, 0, 0, 0, drive_first);
            }
        }
        ++i;
    }
    OPENMOO2_LOG_TRACE("sim", "missile stack {}: hits on target {} applied, {} damage each", m, t, dmg);
    hooks.kill_missile(m);
    if (K.u8(m, mf::target_is_stack) == 0) {
        const int dead = is_dead(t);
        if (dead != 0) {
            hooks.destroy_ship(t, dead);
        }
    }
}

// The fighter branch of the stack resolver (0x3d2df): weapon 28 boards, 29 and 31 fire the beam (31 uses a shot), 30
// only bombs, bombs fall while shots are left (not for 31); afterwards the stack flies on, retargets, returns or is
// removed.
void Combat::fighter_attack_stack(int m, int t, int x, int y, int facing) {
    RecordTable& K = s_.stacks;
    const int at_missile = K.u8(m, mf::target_is_stack);
    const int w = s16(K.i16(m, mf::weapon));
    K.w8(m, mf::state, 0);
    OPENMOO2_LOG_DEBUG("sim", "fighter stack {} (weapon {}) attacks target {}", m, w, t);
    if (w == 28) {
        hooks.capture(K.i16(m, mf::ship), t, s16(K.i16(m, mf::count)), x, y);
        K.w8(m, mf::shots, K.u8(m, mf::shots) - 1);
    } else {
        if (w != 30) {
            (void)fighter_beam(m, facing, at_missile);
            if (w != 29) {
                K.w8(m, mf::shots, K.u8(m, mf::shots) - 1);
            }
        }
        if (K.u8(m, mf::shots) != 0 && w != 31) {
            (void)fighter_bomb(m, facing);
            K.w8(m, mf::shots, K.u8(m, mf::shots) - 1);
        }
    }
    if (at_missile == 0) {
        const int dead = is_dead(t);
        if (dead != 0) {
            hooks.destroy_ship(t, dead);
        }
    }
    if (K.u8(m, mf::shots) != 0) {
        if (K.i16(m, mf::target) == 0 && K.u8(m, mf::target_is_stack) == 0 && s16(hooks.planet_defences()) == 0) {
            hooks.retarget_missile(m);
        }
        return;
    }
    const int ship = K.i16(m, mf::ship);
    if (s_.ships.u8(ship, sf::owner) == (K.i16(m, mf::owner) & 0xFFFF) && functional(ship) != 0 && w != 28) {
        K.w8(m, mf::target_is_stack, 0);
        K.w8(m, mf::state, 1);
        K.w16(m, mf::target, ship);
        OPENMOO2_LOG_DEBUG("sim", "fighter stack {} returns to ship {}", m, ship);
        return;
    }
    OPENMOO2_LOG_DEBUG("sim", "fighter stack {} is used up", m);
    hooks.kill_missile(m);
}

// Point defence shoots down units of a stack, one roll per shot.
int Combat::missile_killer(int i, int slot, int m, int range_units) {
    RecordTable& S = s_.ships;
    RecordTable& K = s_.stacks;
    const int chance = s16(70 - (s16(tdiv((range_units + 2) * 10, 3)) - 1));
    const int shots = S.u8(i, sf::weapon(slot, sf::w_shots));
    int kills = 0;
    for (int n = 0; n < shots; ++n) {
        if (K.i16(m, mf::weapon) == 0) {
            break;
        }
        const int roll = rnd(100);
        S.w8(i, sf::weapon(slot, sf::w_shots), S.u8(i, sf::weapon(slot, sf::w_shots)) - 1);
        S.w16(i, sf::weapon(slot, sf::w_ammo), S.i16(i, sf::weapon(slot, sf::w_ammo)) - 1);
        if (s16(roll) < chance) {
            K.w16(m, mf::count, K.i16(m, mf::count) - 1);
            if (K.i16(m, mf::count) < 1) {
                hooks.kill_missile(m);
            }
            ++kills;
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "ship {} weapon slot {} shoots down {} units of missile stack {} (chance {})", i, slot,
                       kills, m, chance);
    return kills;
}

}  // namespace openmoo2::sim
