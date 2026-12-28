// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: beam shots and damage to a ship (docs/re/combat.md sections 4, 5). Follows original/tools/combat.py.
#include <algorithm>
#include <cstdlib>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {
// Internal-system kinds chosen for a hit.
constexpr int kStructure = 0, kShield = 2, kWeapon = 3, kDrive = 5, kArmour = 7, kComputer = 8, kSpecial = 9;
constexpr int kMissed = -1000;  // a roll below every threshold
}  // namespace

// ---- beam to-hit and damage (0x39406, 0x39434, 0x394f7) ------------------------------------------------------------
// Base to-hit of a beam at a range band.
int Combat::range_to_hit(int i, int band) const {
    const int b = has_special(i, sp::range_third) == 1 ? static_cast<int>(s16(band) / 3) : s16(band);
    if (b < 0 || b >= 9) {
        return 0;  // the model would raise here; a valid state never gets here
    }
    return r_.range_to_hit[static_cast<std::size_t>(b)];
}

// To-hit and damage percent of a beam: range band with the modifications, weapon bits and the range special.
std::pair<int, int> Combat::beam_modifiers(int i, int band, int mods, int weapon) const {
    band = s16(band);
    if ((mods & 2) != 0) {
        band = band / 2;
    } else if ((mods & 4) != 0) {
        band = std::min(band * 2, 8);
    }
    int hit = s16(range_to_hit(i, band));
    const int wflags = r_.weapon(weapon).flags;
    if ((wflags & 2) != 0) {
        hit = s16(hit * 2);
    }
    int pct = 100;
    if (has_special(i, sp::beam_plus50) != 0) {
        pct += 50;
    }
    if ((mods & 0x20) == 0 && (wflags & 4) == 0 && band >= 0 && band < 9) {
        pct += r_.range_damage[static_cast<std::size_t>(band)];
    }
    if ((mods & 4) != 0) {
        hit = s16(hit + 25);
        pct -= 50;
    } else if ((mods & 2) != 0) {
        pct += 50;
    }
    return {hit, s16(pct)};
}

// What a mount brings to a shot: modifications, distance, attack against defence, the limits of the damage.
BeamAim Combat::beam_aim(int a, int t, int weapon, int mods, int at_missile) const {
    const RecordTable& S = s_.ships;
    const CombatWeapon w = r_.weapon(weapon);
    BeamAim aim{.mods = mods & 0xFFFF, .flags = w.flags};
    // Weapon bits that act like modifications: shield piercing, enveloping, accurate.
    if ((aim.flags & 0x100) != 0) {
        aim.mods |= 0x40;
    }
    if ((aim.flags & 0x200) != 0) {
        aim.mods |= 0x100;
    }
    if ((aim.flags & 0x40) != 0) {
        aim.mods |= 0x10;
    }
    int band = 0;
    if (t >= 0 && at_missile == 0) {
        aim.facing = facing_shield(hooks.bearing(t, a));
        band = hooks.range_to_ship(a, t);
    } else if (t >= 0) {
        band = hooks.range_to_missile(a, t);
    }
    const auto [to_hit, pct] = beam_modifiers(a, band, aim.mods, weapon);
    if (t >= 0 && at_missile == 0) {
        aim.diff = s16(S.i16(a, sf::beam_attack) - S.i16(t, sf::beam_defence));
    } else if (t >= 0) {
        const int mw = s_.stacks.i16(t, mf::weapon);
        const int owner = stack_side(t);
        aim.diff = s16(S.i16(a, sf::beam_attack) - hooks.missile_defence(mw, owner, s_.stacks.u16(t, mf::mods)));
    }
    if ((aim.mods & 0x80) != 0) {  // auto fire: three shots at -20
        aim.shots = 3;
        aim.diff = s16(aim.diff - 20);
    }
    if ((aim.mods & 0x10) != 0) {
        aim.diff = s16(aim.diff + 25);
    }
    const std::int64_t factor = static_cast<std::int64_t>(s_.ordnance_of(S.u8(a, sf::owner))) - 100 + pct;
    const std::int64_t lo = std::max<std::int64_t>(tdiv(factor * w.dmin + 50, 100), 1);
    std::int64_t hi = tdiv(factor * w.dmax + 50, 100);
    if (hi < s16(lo)) {
        hi = s16(lo);
    }
    aim.low = s16(lo);
    aim.high = static_cast<int>(hi);
    aim.threshold = beam_threshold(to_hit);
    aim.least_throw = least_throw(aim.diff, to_hit, aim.flags);
    return aim;
}

// 40 near by, one more for each percent the distance takes, at most 95: the distance never costs more than 55. The
// weaker steps let two thirds or one third of that count. The hits are spread over the damage of the weapon as before.
int Combat::beam_threshold(int to_hit) const noexcept {
    constexpr int kNearBy = 40;
    const int full = std::min(kNearBy - to_hit, 95);
    const int thirds = r_.distance == DistanceWeight::very_weak ? 1 : (r_.distance == DistanceWeight::weak ? 2 : 3);
    return full <= kNearBy ? full : kNearBy + (full - kNearBy) * thirds / 3;
}

// 1.31 lets the whole advantage over the defence make up for the distance, and its threshold ends at 95: 94 points more
// hit at every distance. With the stronger steps, what is above a sure hit near by counts half against the distance,
// and with the strongest one the distance takes a quarter more. The chance is never above the original's, so only
// throws that hit there become misses here; the others keep their roll, and with it the damage they do in the original.
int Combat::least_throw(int diff, int to_hit, int flags) const noexcept {
    constexpr int kAlwaysHits = 0x400;
    const bool most = r_.distance == DistanceWeight::very_strong;
    if ((!most && r_.distance != DistanceWeight::strong) || (flags & kAlwaysHits) != 0) {
        return 1;
    }
    if (most && to_hit < 0) {
        to_hit = to_hit * 5 / 4;
    }
    const int near_by = 61 + diff;  // percent
    const int chance = std::min(near_by, 100) + std::max(near_by - 100, 0) / 2 + to_hit;
    return 101 - std::clamp(chance, 5, 100);
}

// The original tests the ship record with the target's number even for a missile target. Behind the last ship the
// record block is cleared (it holds kRecordBlock records), so nothing is installed there.
bool Combat::dodges_beams(int t, int at_missile) const {
    const bool no_record = at_missile != 0 && t >= s_.ships.count() && t < kRecordBlock;
    return !no_record && (at_missile == 0 || !r_.fix_damage_quirks) && has_special(t, sp::miss_chance) != 0;
}

// The last five throws always count as 100; one weapon always rolls 100.
int Combat::beam_roll(const BeamAim& aim, int thrown) noexcept {
    if (thrown < aim.least_throw) {
        return kMissed;
    }
    if ((aim.flags & 0x400) != 0 || s16(thrown) > 95) {
        return 100;
    }
    const int roll = s16(thrown + aim.diff);
    return std::min(roll, 100);
}

// The better the roll, the more of the range between the limits.
int Combat::beam_damage(const BeamAim& aim, int roll) noexcept {
    std::int64_t dmg = aim.low;
    if (const int spread = s16(aim.high - aim.low); spread > 0) {
        // the threshold is at most 95
        dmg = static_cast<std::int64_t>(spread + 1) * (s16(roll) - aim.threshold) / (100 - aim.threshold) + aim.low;
    }
    return s16(dmg) > s16(aim.high) ? s16(aim.high) : s16(dmg);
}

// One weapon mount fires at ship t (or missile stack t): roll, damage, shields, reflection, damage to the systems.
BeamResult Combat::beam_fire(int a, int t, int weapon, int mods, int at_missile) {
    const BeamAim aim = beam_aim(a, t, weapon, mods, at_missile);
    const int wflags = aim.flags;
    const int facing = aim.facing;
    mods = aim.mods;
    BeamResult res;
    bool go = true;
    // One pass per shot: three with auto fire.
    for (int shot = 0; shot < aim.shots && go; ++shot) {
        int roll = beam_roll(aim, rnd(100));
        if (dodges_beams(t, at_missile) && rnd(100) <= 30) {
            roll = kMissed;
        }
        if (s16(roll) < aim.threshold) {
            continue;
        }
        int d = beam_damage(aim, roll);
        if (at_missile == 0) {
            if (t == 0) {
                d = static_cast<int>(d / 2);  // the planet slot takes half
            }
            if (has_special(t, sp::reflect) != 0) {
                if (rnd(s16(d + 15)) > d) {
                    res.reflected = s16(res.reflected + d);
                    d = 0;
                }
            }
            if (d > 0) {
                // the attacker's specials are read again before every hit (a ship can hit itself)
                if ((mods & 0x100) != 0) {  // enveloping: the full damage on all four facings
                    for (int f = 0; f < 4; ++f) {
                        const int dbl = has_special(a, sp::damage_x2);
                        const int byp = has_special(a, sp::armour_bypass);
                        const ShipDamageResult r = ship_damage(t, d, f, mods, wflags, dbl, byp, 0);
                        res.flags |= r.flags;
                        res.total = s16(res.total + r.damage);
                        res.shield = s16(res.shield + r.absorbed);
                    }
                } else {
                    const int dbl = has_special(a, sp::damage_x2);
                    const int byp = has_special(a, sp::armour_bypass);
                    const ShipDamageResult r = ship_damage(t, d, facing, mods, wflags, dbl, byp, 0);
                    res.flags |= r.flags;
                    res.total = s16(res.total + r.damage);
                    res.shield = s16(res.shield + r.absorbed);
                }
            }
        } else {
            res.flags = 2;
            for (int k = 0; k < ((mods & 0x100) != 0 ? 4 : 1); ++k) {
                const int dd = hooks.missile_damage(t, d, mods, wflags);
                if (s_.stacks.i16(t, mf::count) <= 0 || s_.stacks.i16(t, mf::weapon) == 0) {
                    go = false;
                }
                res.total = s16(res.total + dd);
            }
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "beam: ship {} weapon {} at {} {}: hit {}, damage {}, shields took {}, reflected {}", a,
                       weapon, at_missile != 0 ? "stack" : "ship", t, res.flags != 0, res.total, res.shield,
                       res.reflected);
    return res;
}

// ---- damage to a ship (0x494a8, 0x39985 and the internal-damage routines) ----------------------------------------
// The strength of one shield facing from the hull class and the shield type (0 in a nebula unless the ship's special
// keeps them up).
int Combat::shield_strength(int i) const {
    const RecordTable& S = s_.ships;
    if (S.u8(i, sf::shield_type) == 0) {
        return 0;
    }
    const int hull = S.u8(i, sf::hull_class);
    const int k = hull + (hull < 5 ? 1 : 2);
    const int level = S.u8(i, sf::shield_type);
    int v = static_cast<int>(
        within16(r_.stop_sums, k * ((level < 6 ? r_.shield_level[static_cast<std::size_t>(level)] * 5 : 0) & 0xFFFF)));
    if (s_.nebula != 0 && has_special(i, sp::shield_hard) == 0) {
        v = 0;
    }
    if (has_special(i, sp::shield_x15) != 0) {
        v = static_cast<int>(within16(r_.stop_sums, s16(v) * 3 / 2));
    }
    return v;
}

// Takes marines (at most all).
void Combat::kill_crew(int i, int n) {
    RecordTable& S = s_.ships;
    const int marines = S.u8(i, sf::marines);
    S.w8(i, sf::marines, marines < s16(n) ? 0 : marines - n);
}

// Points left in drive (half), computer, weapons, specials and shield generator.
int Combat::internal_space(int i) const {
    const RecordTable& S = s_.ships;
    std::int64_t v = S.i16(i, sf::drive_hp) / 2 + S.i16(i, sf::computer_hp);
    for (int k = 0; k < 8; ++k) {
        v += S.i16(i, sf::weapon_hp + 2 * k);
    }
    for (int k = 0; k < 8; ++k) {
        v += S.i16(i, sf::special_hp + 2 * k);
    }
    v += S.i16(i, sf::shield_hp);
    return s16(v);
}

// 0 alive, 1 structure gone, 3 drive gone, 4 gone with the death blast special.
int Combat::is_dead(int i) const {
    if (i == 0) {
        return 0;
    }
    const RecordTable& S = s_.ships;
    int r = 0;
    if (S.i16(i, sf::structure_damage) < S.i16(i, sf::structure_max)) {
        if (S.i16(i, sf::drive_hp) == 0 && !layout_of(s_.players).from_monsters(S.u8(i, sf::owner)) &&
            S.u8(i, sf::drive) != 0) {
            r = 3;
        }
    } else {
        r = 1;
    }
    if (r != 0 && has_special(i, sp::death_blast) != 0) {
        r = 4;
    }
    return r;
}

// A random index weighted by the given points, -1 when all are 0.
int Combat::weighted_choice(const std::array<int, 19>& weights) {
    std::int64_t total = 0;
    for (const int w : weights) {
        total += w & 0xFFFF;
    }
    if (total == 0) {
        return -1;
    }
    int r = rnd(static_cast<int>(total));
    int i = 0;
    while (i < 19 && (weights[static_cast<std::size_t>(i)] & 0xFFFF) < r) {
        r -= weights[static_cast<std::size_t>(i)] & 0xFFFF;
        ++i;
    }
    if (i >= 19) {
        fault();
        return -1;
    }
    return i;
}

// Which system a hit point goes to: {kind, slot}; armour first, then structure or an internal system.
std::pair<int, int> Combat::select_internal(int i, int bypass, int ion, int ap_pass, int drive_first) {
    const RecordTable& S = s_.ships;
    const int roll = rnd(100);
    if (drive_first != 0) {
        return {kDrive, 0};
    }
    if (ap_pass == 0 && S.i16(i, sf::armour) > 0 && ion == 0) {
        return {kArmour, 0};
    }
    const int space = internal_space(i);
    std::int64_t chance = 0;
    if (ion == 0) {
        chance = tdiv(static_cast<std::int64_t>(space) * 100,
                      s16(S.i16(i, sf::structure_max) - S.i16(i, sf::structure_damage)) + space);
    } else {
        chance = 100;
    }
    if (layout_of(s_.players).from_monsters(S.u8(i, sf::owner)) && s16(chance) > 25) {
        chance = 25;
    }
    if (s16(chance) < s16(roll)) {
        return {kStructure, 0};
    }
    const int k3 = bypass != 0 ? 3 : 1;
    std::array<int, 19> weights{};
    weights[0] = S.i16(i, sf::drive_hp);
    weights[1] = S.i16(i, sf::computer_hp);
    for (int j = 0; j < 8; ++j) {
        weights[static_cast<std::size_t>(2 + j)] = s16(S.i16(i, sf::weapon_hp + 2 * j) * k3);
        weights[static_cast<std::size_t>(10 + j)] = S.i16(i, sf::special_hp + 2 * j);
    }
    weights[18] = s16(S.i16(i, sf::shield_hp) * k3);
    const int c = weighted_choice(weights);
    if (c == 0) {
        return {kDrive, 0};
    }
    if (c == 1) {
        return {kComputer, 0};
    }
    if (c >= 2 && c <= 9) {
        return {kWeapon, c - 2};
    }
    if (c >= 10 && c <= 17) {
        return {kSpecial, c - 10};
    }
    if (c == 18) {
        return {kShield, 0};
    }
    return {-1, 0};
}

// Damage to the armour or to one system; returns what is left over. Internal damage can kill marines.
int Combat::internal_damage(int i, int dmg, int kind, int slot, int crew_loss) {
    RecordTable& S = s_.ships;
    dmg = s16(dmg);
    if (kind == kArmour) {
        if (S.i16(i, sf::armour) < dmg) {
            dmg = s16(dmg - S.i16(i, sf::armour));
            kind = -1;
            S.w16(i, sf::armour, 0);
        } else {
            S.w16(i, sf::armour, S.i16(i, sf::armour) - dmg);
            dmg = 0;
        }
    }
    int taken = dmg;
    if (taken > 0) {
        dmg = internal_part(i, dmg, kind, slot);
    }
    taken = s16(taken - dmg);
    if (crew_loss == 1 && S.u8(i, sf::marines) != 0xFF) {
        for (int k = 0; k < taken; ++k) {
            if (rnd(100) <= 1) {
                const int m = S.u8(i, sf::marines);
                S.w8(i, sf::marines, m < 1 ? 0 : m - 1);
            }
        }
    }
    return dmg;
}

// Damage to one system: what it cannot take is returned (the drive passes it to the structure).
int Combat::internal_part(int i, int dmg, int kind, int slot) {
    RecordTable& S = s_.ships;
    if (kind == kShield) {
        S.w16(i, sf::shield_hp, S.i16(i, sf::shield_hp) - dmg);
        if (S.i16(i, sf::shield_hp) < 1) {
            dmg = std::abs(S.i16(i, sf::shield_hp));
            S.w16(i, sf::shield_hp, 0);
            for (int f = 0; f < 4; ++f) {
                S.w16(i, sf::shield_facing + 2 * f, 0);
            }
            S.w16(i, sf::shield_max, 0);
            return dmg;
        }
        const int m = s16(shield_strength(i));
        for (int f = 0; f < 4; ++f) {
            if (m < S.i16(i, sf::shield_facing + 2 * f)) {
                S.w16(i, sf::shield_facing + 2 * f, m);
            }
        }
        return 0;
    }
    // A weapon loses one mount per unit of points; lost stasis or vortex mounts let their victims go.
    if (kind == kWeapon) {
        const int unit = S.i16(i, sf::weapon_unit_hp + 2 * slot);
        const int hp = S.i16(i, sf::weapon_hp + 2 * slot);
        int part = s16(tmod(hp, unit));
        if (part == 0) {
            part = unit;
        }
        if (part < dmg) {
            S.w16(i, sf::weapon_hp + 2 * slot, S.i16(i, sf::weapon_hp + 2 * slot) - part);
            dmg = s16(dmg - part);
        } else {
            S.w16(i, sf::weapon_hp + 2 * slot, S.i16(i, sf::weapon_hp + 2 * slot) - dmg);
            dmg = 0;
        }
        const int old = S.u8(i, sf::weapon(slot, sf::w_count));
        S.w8(i, sf::weapon(slot, sf::w_count), tdiv(S.i16(i, sf::weapon_hp + 2 * slot) + unit - 1, unit));
        const int now = S.u8(i, sf::weapon(slot, sf::w_count));
        if (r_.fix_broken_weapon_fires && now < S.u8(i, sf::weapon(slot, sf::w_shots))) {
            S.w8(i, sf::weapon(slot, sf::w_shots), now);  // what a broken weapon had loaded is lost
        }
        const int wid = S.i16(i, sf::weapon(slot, sf::w_id));
        if (wid == kWeaponFreeze && now != old) {
            int left = holders_left(i, slot);
            for (int j = 1; j < s_.count; ++j) {
                if (S.u8(j, sf::stasis_by) == i) {
                    if (left == 0) {
                        release_stasis(j);
                    } else {
                        --left;
                    }
                }
            }
        }
        if (wid == kWeaponVortex && now != old) {
            int left = holders_left(i, slot);
            for (int j = 1; j < s_.count; ++j) {
                if (S.u8(j, sf::black_hole_by) == i) {
                    if (left == 0) {
                        S.w8(j, sf::vortex_turns, 0);
                        S.w8(j, sf::black_hole_by, 0xFF);
                    } else {
                        --left;
                    }
                }
            }
        }
        return dmg;
    }
    if (kind == kDrive) {
        S.w16(i, sf::drive_hp, S.i16(i, sf::drive_hp) - dmg);
        if (S.i16(i, sf::drive_hp) < 0) {
            dmg = std::abs(S.i16(i, sf::drive_hp));
            S.w16(i, sf::drive_hp, 0);
        } else {
            dmg = 0;
        }
        S.w16(i, sf::speed, current_speed(i));
        if (dmg < 1) {
            return dmg;
        }
        S.w16(i, sf::structure_damage,
              std::min(s16(S.i16(i, sf::structure_damage) + dmg), S.i16(i, sf::structure_max)));
        return 0;
    }
    if (kind == kComputer) {
        S.w16(i, sf::computer_hp, S.i16(i, sf::computer_hp) - dmg);
        if (S.i16(i, sf::computer_hp) < 0) {
            dmg = std::abs(S.i16(i, sf::computer_hp));
            S.w16(i, sf::computer_hp, 0);
            return dmg;
        }
        return 0;
    }
    if (kind == kSpecial) {
        const int off = sf::special_hp + 2 * slot;
        S.w16(i, off, S.i16(i, off) - dmg);
        const int broken = r_.fix_system_exact_damage ? 0 : -1;  // 1.31: with 0 points left it goes on working
        if (S.i16(i, off) <= broken) {
            dmg = std::abs(S.i16(i, off));
            S.w16(i, off, 0);
            int n = 0;
            for (int b = 0; b < 0x27; ++b) {
                if (bit(S, i, sf::specials, b) && !without_points(i, b)) {  // 1.31 counts broken ones as well
                    if (n == slot) {
                        OPENMOO2_LOG_DEBUG("sim", "ship {}: special {} is destroyed", i, b);
                        set_bit(S, i, sf::damaged_specials, b);
                        device_broken(i, b);
                        if (b == sp::shield_hard && s_.nebula == 1) {
                            for (int f = 0; f < 4; ++f) {
                                S.w16(i, sf::shield_facing + 2 * f, 0);
                            }
                            S.w16(i, sf::shield_max, 0);
                        }
                        break;
                    }
                    ++n;
                }
            }
            return dmg;
        }
        return 0;
    }
    if (kind == kArmour || kind == kStructure) {
        S.w16(i, sf::structure_damage,
              std::min(s16(S.i16(i, sf::structure_damage) + dmg), S.i16(i, sf::structure_max)));
        return 0;
    }
    return dmg;
}

void Combat::release_stasis(int i) {
    for (int k = 0; k < 8; ++k) {
        s_.ships.w8(i, sf::weapon(k, sf::w_shots), 0);
    }
    s_.ships.w8(i, sf::stasis_by, 0xFF);
    OPENMOO2_LOG_DEBUG("sim", "ship {} is released from stasis", i);
}

// Damage to ship t from one side (facing): shields, then armour and the systems. The planet slot goes to the
// planet's routine.
ShipDamageResult Combat::ship_damage(int t, int dmg, int facing, int mods, int wflags, int doubler, int bypass,
                                     int drive_first) {
    RecordTable& S = s_.ships;
    dmg = s16(dmg);
    int absorbed = 0;
    int extra = 0;
    int result = 0;
    if (t == 0) {
        const auto [d, flags] = hooks.planet_damage(dmg, s16(mods), s16(wflags));
        return {flags, s16(d + extra), absorbed};
    }
    // Specials take their part first.
    if (has_special(t, sp::energy_store) != 0) {
        int q = static_cast<int>(dmg / 4);
        if (q <= 1) {
            q = 1;
        }
        dmg = s16(dmg - q);
        S.w16(t, sf::absorbed_energy, S.i16(t, sf::absorbed_energy) + q);
    }
    if (has_special(t, sp::damage_quarter) == 1) {
        dmg = dmg / 4;
    }
    // The shield facing takes what it has, after the shield's reduction per hit.
    int pool = S.i16(t, sf::shield_facing + 2 * facing);
    if ((mods & 0x40) != 0 && has_special(t, sp::shield_hard) == 0) {
        pool = 0;  // shield piercing
    }
    if (S.u8(t, sf::shield_type) > 0 && S.i16(t, sf::shield_hp) > 0) {
        const int hard = has_special(t, sp::shield_hard);
        if (hard != 0 && (mods & 0x40) != 0) {
            mods ^= 0x40;
        }
        if ((mods & 0x40) == 0 && (s_.nebula == 0 || has_special(t, sp::shield_hard) != 0)) {
            const int level = S.u8(t, sf::shield_type);
            dmg = s16(dmg - (level < 6 ? r_.shield_level[static_cast<std::size_t>(level)] : 0));
            if (has_special(t, sp::shield_hard) != 0) {
                dmg = s16(dmg - 3);
            }
        }
        if (dmg < 0) {
            dmg = 0;
        }
        if (dmg > 0 && (s_.nebula == 0 || has_special(t, sp::shield_hard) != 0)) {
            result = 1;
        }
        const int foff = sf::shield_facing + 2 * facing;
        if (s16(pool) > dmg) {
            S.w16(t, foff, S.i16(t, foff) - dmg);
            absorbed = dmg;
            dmg = 0;
        } else {
            dmg = s16(dmg - pool);
            absorbed = s16(pool);
            S.w16(t, foff, S.i16(t, foff) - pool);
        }
    }
    if ((wflags & 1) != 0) {
        dmg = 0;
    }
    if ((wflags & 0x10) != 0 && has_special(t, sp::damage_quarter) == 0 && S.u8(t, sf::marines) < 0xFF) {
        kill_crew(t, static_cast<int>(dmg / 5));
    }
    if (doubler != 0) {
        dmg = s16(dmg * 2);
    }
    int ap = 0;
    if (bypass != 0) {
        ap = 1;
    } else {
        ap = (mods & 8) != 0 ? 1 : 0;
        if (has_special(t, sp::pierce_immune) != 0 || S.u8(t, sf::armour_type) == 6) {
            ap = 0;
        }
    }
    // Monsters and the structure-only weapons.
    const int ion = wflags & 8;
    if (ion != 0 && layout_of(s_.players).from_monsters(S.u8(t, sf::owner))) {
        dmg = dmg / 4;  // monsters take a quarter from these weapons
    }
    if (dmg > 0) {
        result |= 2;
        if ((wflags & 0x20) != 0) {  // extra structure damage of half the hit
            const int half = dmg / 2;
            S.w16(t, sf::structure_damage, S.i16(t, sf::structure_damage) + half);
            if (S.i16(t, sf::structure_max) > S.i16(t, sf::structure_damage)) {
                S.w16(t, sf::structure_damage,
                      S.i16(t, sf::structure_damage) + (r_.fix_damage_quirks ? 0 : half));  // the second time (quirk)
            } else {
                S.w16(t, sf::structure_damage, S.i16(t, sf::structure_max));
            }
            extra = half;
        }
        int done = 0;
        // With armour piercing the hit goes past the armour, system by system.
        if (ap != 0) {
            int left = dmg;
            done = dmg;
            while (s16(left) > 0 && is_dead(t) == 0) {
                const auto [kind, slot] = select_internal(t, bypass, ion, 1, drive_first);
                if (kind == -1) {
                    left = 0;
                }
                left = internal_damage(t, left, kind, slot, 1);
            }
        }
        int left = s16(dmg - done);
        while (left > 0 && is_dead(t) == 0) {
            const auto [kind, slot] = select_internal(t, bypass, ion, 0, drive_first);
            if (kind == -1) {
                left = 0;
            }
            left = s16(internal_damage(t, left, kind, slot, 1));
        }
    }
    OPENMOO2_LOG_TRACE("sim", "damage: ship {} facing {}: {} to the ship, shields took {}, structure damage {} of {}",
                       t, facing, dmg + extra, absorbed, S.i16(t, sf::structure_damage), S.i16(t, sf::structure_max));
    return {result, s16(dmg + extra), absorbed};
}

}  // namespace openmoo2::sim
