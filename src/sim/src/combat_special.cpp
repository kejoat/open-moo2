// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: fighters (bombs, beams), special weapons and the energy store (docs/re/combat.md section 7b). Follows
// original/tools/combat.py; the effects switched off (the drawing parts are not rules).
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

constexpr int kFacing = 0x23;  // facing 0..15 of a ship record

// The beam weapon of the owner's fighters; unwritten words behind the table read as 0.
int Combat::fighter_beam_weapon(int owner) const {
    constexpr int kUnused = 16;  // words behind the table that nothing writes
    const EmpireLayout& lay = layout_of(s_.players);
    const int n = lay.slots + 1;
    const int place = lay.side_place(owner);
    if (place < 0 || place >= n + kUnused) {
        fault();
        return 0;
    }
    return place < n ? s16(s_.fighter_beam_weapon[static_cast<std::size_t>(place)]) : 0;
}

// The bomb weapon of the owner's fighters. The guardian and the monsters have no entry: the original reads on into the
// beam weapons, so they get those of the first empires.
int Combat::fighter_bomb_weapon(int owner) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const int n = lay.slots + 1;
    const int place = lay.side_place(owner);
    if (place >= n) {
        return fighter_beam_weapon(place - n);
    }
    if (place < 0) {
        fault();
        return 0;
    }
    return s16(s_.fighter_bomb_weapon[static_cast<std::size_t>(place)]);
}

// opt.combat.officers_help_fighters: the skill that raises the damage of the side's ships. Asked at every attack, like
// the skills for the aim (fleet_pilot_bonus): lost, taken or gone home, the officer's ship helps this side no more.
int Combat::fighter_percent(int owner) const {
    int best = 0;
    for (int j = 0; j < s_.count && r_.officers_help_fighters; ++j) {
        if (on_side(j, owner) && s_.ships.i16(j, sf::leader) > -1) {
            best = std::max(best, leader_skill_b(s_.ships.i16(j, sf::leader)));
        }
    }
    return 100 + best;
}

// Rounded as the beams of a ship (beam_aim); at 100 percent the weapon's own numbers.
std::pair<int, int> Combat::fighter_damage(int weapon, int owner) const {
    const CombatWeapon w = r_.weapon(weapon);
    const int percent = fighter_percent(owner);
    if (percent == 100) {
        return {w.dmin, w.dmax};
    }
    const int low = std::max((percent * w.dmin + 50) / 100, 1);
    return {low, std::max((percent * w.dmax + 50) / 100, low)};
}

// The bombs of a fighter stack on its target: {damage, shields took}.
std::pair<int, int> Combat::fighter_bomb(int m, int facing) {
    RecordTable& K = s_.stacks;
    const int t = K.i16(m, mf::target);
    const int owner = stack_side(m);
    const int type = fighter_bomb_weapon(owner);
    const CombatWeapon w = r_.weapon(s16(type));
    const int flags = s16(w.flags);
    const int mods = (w.flags & 0x100) != 0 ? 0x40 : 0;
    const auto [least, most] = fighter_damage(s16(type), owner);
    const int lo = least & 0xFFFF;
    const int span = s16(most - lo);
    int tot1 = 0;
    int tot2 = 0;
    for (int i = 0; s16(i) < K.i16(m, mf::count); ++i) {
        const int roll = rnd(100);
        if (s16(roll) > 0) {
            std::int64_t dmg = lo;
            if (span > 0) {
                dmg = tdiv((tdiv(100, static_cast<std::int64_t>(span) * 2) + s16(roll)) * span, 100) + s16(lo);
            }
            const ShipDamageResult res = ship_damage(t, static_cast<int>(dmg), facing, mods, flags, 0, 0, 0);
            tot1 = s16(tot1 + res.damage);
            tot2 = s16(tot2 + res.absorbed);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "fighter bombs of stack {} on ship {}: damage {}, shields took {}", m, t, tot1, tot2);
    return {tot1, tot2};
}

// The beams of a fighter stack on a ship or a stack: {damage or units destroyed, shields took}.
std::pair<int, int> Combat::fighter_beam(int m, int facing, int at_missile) {
    RecordTable& K = s_.stacks;
    const int t = K.i16(m, mf::target);
    const int owner = stack_side(m);
    const int type = fighter_beam_weapon(owner);
    const CombatWeapon w = r_.weapon(s16(type));
    const int flags = s16(w.flags);
    const int mods = (w.flags & 0x100) != 0 ? 0x40 : 0;
    const auto [least, most] = fighter_damage(s16(type), owner);
    const int lo = least & 0xFFFF;
    const int span = s16(most - lo);
    // To hit: the fighters' attack minus the target's defence.
    int base = 0;
    if (at_missile == 0) {
        base = s16(fighter_attack(owner) - s_.ships.i16(t, sf::beam_defence));
    } else {
        base =
            s16(fighter_attack(owner) - hooks.missile_defence(K.i16(t, mf::weapon), stack_side(t), K.u16(t, mf::mods)));
    }
    int tot1 = 0;
    int tot2 = 0;
    for (int i = 0; s16(i) < K.i16(m, mf::count) && hooks.target_alive(m) != 0; ++i) {
        const int roll = rnd(100);
        const int v = (s16(roll) > 0x5F || s16(roll + base) > 100) ? 100 : s16(roll + base);
        if (v >= 0x28) {
            std::int64_t dmg = lo;
            if (span > 0) {
                dmg = tdiv(static_cast<std::int64_t>(v - 0x28) * (span + 1), 0x3C) + s16(lo);
                if (r_.fixes.fighter_beam_maximum) {  // 1.31: a full hit does one point more
                    dmg = std::min<std::int64_t>(dmg, lo + span);
                }
            }
            if (at_missile == 0) {
                if (t == 0) {
                    dmg = s16(dmg) / 2;
                }
                const ShipDamageResult res = ship_damage(t, static_cast<int>(dmg), facing, mods, flags, 0, 0, 0);
                tot1 = s16(tot1 + res.damage);
                tot2 = s16(tot2 + res.absorbed);
            } else {
                const int kills = missile_hit(t, static_cast<int>(dmg));
                K.w16(t, mf::count, K.i16(t, mf::count) - kills);
                tot1 = s16(tot1 + kills);
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "fighter beams of stack {} on {}: {} damage or units, shields took {}", m, t, tot1, tot2);
    if (hooks.target_alive(m) == 0 && at_missile == 1) {
        hooks.retarget_missile(m);
        hooks.kill_missile(t);
    }
    return {tot1, tot2};
}

// The first part of 0xAC136, only with the effects on: the target turns one facing step per frame of the beam's second
// half (0xABC5D, 8 frames, 4 at the faster flight), then by 19 rolls of 1..13 steps and by further rolls while their
// sum is within one step of a full turn. The new facing stays.
int Combat::gyro_spin() {
    int spin = 0;
    for (int k = 0; k < 19; ++k) {
        spin += rnd(13);
    }
    while (spin % 16 == 15 || spin % 16 < 2) {
        spin += rnd(13);
    }
    return spin;
}

// The spinning weapon: structure damage by hull class, at most what is left.
int Combat::special_gyro(int a, int t, int shots) {
    RecordTable& S = s_.ships;
    const CombatWeapon w = r_.weapon(0x22);
    const int span = s16(w.dmax - w.dmin) + 1;
    std::int64_t total = 0;
    const int mult = S.u8(t, sf::hull_class) + 1;
    for (int k = 0; k < s16(shots); ++k) {
        total = static_cast<std::int32_t>(total + static_cast<std::int32_t>((rnd(span) + w.dmin - 1) * mult));
    }
    int dmg = s16(tdiv(static_cast<std::int64_t>(s16(total)) * s16(s_.ordnance_of(S.u8(a, sf::owner))), 100));
    if (s16(S.i16(t, sf::structure_damage)) + dmg > s16(S.i16(t, sf::structure_max))) {
        dmg = s16(S.i16(t, sf::structure_max) - S.i16(t, sf::structure_damage));
    }
    S.w16(t, sf::structure_damage, S.i16(t, sf::structure_damage) + dmg);
    OPENMOO2_LOG_DEBUG("sim", "ship {} spins ship {}: structure damage {}", a, t, dmg);
    return dmg;
}

// Web weapon: adds web damage to the target.
void Combat::special_web(int a, int t, int slot) {
    RecordTable& S = s_.ships;
    const CombatWeapon w = r_.weapon(s16(S.i16(a, sf::weapon(slot, sf::w_id))));
    const int shots = S.u8(a, sf::weapon(slot, sf::w_shots));
    const int pct = s16(s_.ordnance_of(S.u8(a, sf::owner)));
    const int lo = s16(tdiv(static_cast<std::int64_t>(w.dmin) * pct, 100));
    const int hi = s16(tdiv(static_cast<std::int64_t>(w.dmax) * pct, 100));
    const int span = s16(hi - lo);
    std::int64_t total = 0;
    for (int k = 0; k < shots; ++k) {
        total = static_cast<std::int32_t>(total + lo + tdiv(static_cast<std::int64_t>(s16(rnd(100))) * span, 100));
    }
    OPENMOO2_LOG_DEBUG("sim", "ship {} webs ship {}: web damage +{}", a, t, total);
    S.w16(t, sf::web_damage, S.i16(t, sf::web_damage) + total);
}

// The device that hits all four facings (weapon 38).
ShipDamageResult Combat::special_all_facings(int a, int t, int shots) {
    RecordTable& S = s_.ships;
    const std::int64_t d = static_cast<std::int32_t>(
        static_cast<std::int32_t>(s16(r_.weapon(38).dmax) * static_cast<std::int64_t>(s16(shots))) *
        static_cast<std::int64_t>(s16(s_.ordnance_of(S.u8(a, sf::owner)))));
    const int dmg = static_cast<int>(tdiv(d, 100));
    ShipDamageResult all{};
    for (int f = 0; f < 4; ++f) {
        const ShipDamageResult r =
            ship_damage(t, dmg, f, 0, 0, has_special(a, sp::damage_x2), has_special(a, sp::armour_bypass), 0);
        all.damage += r.damage;
        all.absorbed += r.absorbed;
    }
    OPENMOO2_LOG_DEBUG("sim", "ship {} hits all facings of ship {}: damage {}, shields took {}", a, t, all.damage,
                       all.absorbed);
    return all;
}

// Slowing beam: holds the target and slows it.
void Combat::special_hold(int a, int t) {
    s_.ships.w8(a, sf::tractor_target, t);
    s_.ships.w16(t, sf::speed, current_speed(t));
    OPENMOO2_LOG_DEBUG("sim", "ship {} holds ship {} with a beam", a, t);
    hooks.screen_rebuild();
}

// Uses the special weapon of `slot` on target t (at_missile: a stack). draw_effects: 0 not drawn, 1 or 2 drawn.
void Combat::special_weapon(int a, int x, int y, int t, int slot, int at_missile, int draw_effects) {
    RecordTable& S = s_.ships;
    RecordTable& K = s_.stacks;
    a = s16(a);
    t = s16(t);
    slot = s16(slot);
    const auto [ox, oy] = hooks.center_offsets(a);
    // Range to the ship, or to the stack's position.
    int range_units = 0;
    if (at_missile == 0) {
        range_units = hooks.range_to_ship(a, t);
    } else {
        const int d = grid_distance(s16(x + ox), s16(y + oy), s16(K.i16(t, mf::x)), s16(K.i16(t, mf::y)));
        range_units = static_cast<int>(tdiv(tdiv(s16(d) + 0x13, 0x14) + 2, 3));
    }
    const int w = S.i16(a, sf::weapon(slot, sf::w_id)) & 0xFFFF;
    const auto clear = [&] { S.w8(a, sf::weapon(slot, sf::w_shots), 0); };
    const int shots = S.u8(a, sf::weapon(slot, sf::w_shots));
    // opt.combat.one_shot_each: the trap and the strongest weapon use one unit of the slot, as the freezing weapon
    // does.
    const bool one = r_.fixes.one_shot_each && shots > 0;
    const auto use_up = [&] { S.w8(a, sf::weapon(slot, sf::w_shots), one ? shots - 1 : 0); };
    OPENMOO2_LOG_DEBUG("sim", "ship {} uses special weapon {} on {} {} (range {}, {} shots)", a, w,
                       at_missile != 0 ? "stack" : "ship", t, range_units, shots);
    DeviceUse use{.weapon = w, .ship = a, .target = t};
    const auto done = [&](int damage, int absorbed) {
        use.done = true;
        use.damage = damage;
        use.absorbed = absorbed;
        hooks.device_used(use);
    };
    // Weapons that are only used up here.
    if (w == 0xD || w == 0x24 || w == 0x2C) {
        clear();
    } else if (w == kWeaponFreeze) {
        // Stasis: freezes the ship and turns its missiles away.
        if (t != 0 && at_missile == 0) {
            hooks.show_ship(t, true);
            hooks.device_used(use);
            S.w8(t, sf::stasis_by, a);
            hooks.retarget_missiles_at(t);
            S.w8(a, sf::weapon(slot, sf::w_shots), S.u8(a, sf::weapon(slot, sf::w_shots)) - 1);
        }
    } else if (w == kWeaponMissileKiller) {
        // Point defence against missiles and fighters of other sides.
        if (at_missile != 0) {
            const int kind = r_.weapon(s16(K.i16(t, mf::weapon))).kind;
            if ((kind == 1 || kind == 4) && s16(K.i16(t, mf::owner)) != S.u8(a, sf::owner)) {
                (void)missile_killer(a, slot, t, range_units);
            }
        }
    } else if (w == 0x22) {
        // Spin: the new facing is rolled only when drawn, then the damage.
        if (t != 0 && at_missile == 0) {
            hooks.show_ship(t, false);
            if (draw_effects != 0) {
                use.spin = gyro_spin();
                hooks.device_used(use);
                const int steps = draw_effects == 2 ? 4 : 8;
                S.w8(t, kFacing, (S.u8(t, kFacing) + steps + use.spin) % 16);
            }
            done(special_gyro(a, t, shots), 0);
            clear();
        }
    } else if (w == 0x23 || w == 0x2D) {
        if (t != 0) {
            hooks.show_ship(t, false);
            hooks.device_used(use);
            special_web(a, t, slot);
            clear();
        } else if (draw_effects == 0) {
            clear();
        }
    } else if (w == kWeaponVortex) {
        if (t != 0 && at_missile == 0) {
            hooks.show_ship(t, false);
            hooks.device_used(use);
            vortex_hit(a, t);
            use_up();
        }
    } else if (w == 0x26) {
        if (at_missile == 0) {
            hooks.device_used(use);
            const ShipDamageResult all = special_all_facings(a, t, one ? 1 : shots);
            done(all.damage, all.absorbed);
            use_up();
        }
    } else if (w == kWeaponSlowing) {
        if (t != 0 && at_missile == 0 && S.u8(a, sf::tractor_target) != t &&
            S.u8(a, sf::weapon(slot, sf::w_shots)) > 0) {
            hooks.device_used(use);
            special_hold(a, t);
            done(0, 0);
            clear();
        }
        if ((t != 0 || draw_effects != 0) && S.u8(a, sf::tractor_target) == 0xFF) {
            return;
        }
        clear();
    }
}

// Releases the ship's stored energy at target t.
void Combat::energy_discharge(int a, int t) {
    RecordTable& S = s_.ships;
    const int energy = s16(S.i16(a, sf::absorbed_energy));
    const int facing = facing_shield(hooks.bearing(t, a));
    const int band = hooks.range_to_ship(a, t);
    const auto [hit, pct] = beam_modifiers(a, band, 0, 3);
    (void)hit;
    std::int64_t dmg =
        tdiv(static_cast<std::int64_t>(energy) * (s16(s_.ordnance_of(S.u8(a, sf::owner))) - 100 + pct) + 50, 100);
    if (has_special(t, sp::miss_chance) != 0 && rnd(100) > 30) {
        dmg = 0;
    }
    if (t == 0) {
        dmg = s16(dmg) / 2;
    }
    ShipDamageResult done{};
    if (s16(dmg) > 0) {
        done = ship_damage(t, static_cast<int>(dmg), facing, 0, 0, has_special(a, sp::damage_x2),
                           has_special(a, sp::armour_bypass), 0);
    }
    OPENMOO2_LOG_DEBUG("sim", "ship {} releases {} stored energy at ship {}: damage {}", a, energy, t, dmg);
    const int dead = is_dead(t);
    hooks.show_ship(t, false);
    hooks.energy_released(a, t, done);
    if (dead != 0) {
        hooks.destroy_ship(t, dead);
    }
    S.w16(a, sf::absorbed_energy, 0);
}

}  // namespace openmoo2::sim
