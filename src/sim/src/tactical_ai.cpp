// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tactical battle: the computer player (docs/re/tactical-ai.md sections 3..6): weapon rules, expected damage, target
// values, side modes and retreat, roles, fire targets, the move grid and the AI move, the AI ship turn. The model is
// original/tools/tactical_model.py.
#include <algorithm>
#include <cstdlib>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

namespace {
constexpr int kSlot = 11;
constexpr SpecialOwner kControlSide = SpecialOwner::monster_2;  // takes over ships without marines
constexpr int kSlotWorks = 0xB8;  // u8 per special the ship has, in the order of their ids
int slot_off(int k, int field) {
    return sf::weapon_base + kSlot * s16(k) + field;
}
// Range a ship of role 0, 1 or 2 wants to have to its target.
int want_range(int role) {
    return role == 0 ? 3 : role == 1 ? 15 : role == 2 ? 50 : -1;
}
// C division (truncates toward zero), as the original's 32-bit arithmetic. By 0, which stops the original and which no
// shipped number leads to, but sums of a mod's numbers can (#158): 0.
std::int64_t tdiv64(std::int64_t a, std::int64_t b) {
    return b == 0 ? 0 : a / b;
}
// The low 32 bits as a signed number: the original's registers.
std::int32_t s32(std::int64_t v) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(v) & 0xFFFFFFFFULL));
}
}  // namespace

// ---- weapon rules (0x3a7aa, 0x39f1d, 0x389e8) ----------------------------------------------------------------------
// 1 = the weapon may shoot at missile / fighter stacks (beams without the bit 2 modification, some specials).
int TacticalBattle::can_fire_at_stacks(int weapon, int mods) const {
    const int w = s16(weapon);
    if (w == 0) {
        return 0;
    }
    const int kind = w_kind(w);
    if (kind == 0) {
        return (mods & 2) != 0 ? 0 : 1;
    }
    if (kind < 4 || kind > 5) {
        return 0;
    }
    if (kind == 4) {
        return w == 0x1F ? 1 : 0;
    }
    return w == 0x24 || w == 0xD || w == 0x21 ? 1 : 0;
}

// 1 = slot k of ship i reaches the target t (a stack with flag 1); rng 0 = measure it here.
int TacticalBattle::weapon_in_range(int k, int i, int t, int flag, int rng, bool here) const {
    const int mods = ships().u16(i, slot_off(k, sf::w_mods));
    const int w = ships().i16(i, slot_off(k, sf::w_id));
    if (here) {
        if (const std::optional<bool> hit = blast_reaches(w, i, t, s16(flag) == 1)) {
            return *hit ? 1 : 0;
        }
    }
    int r = s16(rng);
    if (r == 0) {
        r = s16(flag) == 1 ? range_to_stack(i, t) : range_to_ship(i, t);
    }
    // Modifications 4 (doubles the range counted) and 2 (halves it).
    if ((mods & 4) != 0) {
        r = r * 2;
    }
    if ((mods & 2) != 0) {
        r = s16(r) / 2;
    }
    r = s16(r);
    const int kind = w_kind(w);
    if (kind == 0) {
        return r > r_.reach[0] ? 0 : 1;
    }
    if (kind == 1 || kind == 2 || kind == 4) {
        if (w == 0x13 && r > r_.reach[0]) {
            return 0;
        }
        if (w != 0x28) {
            return 1;
        }
        return r > r_.reach[1] ? 0 : 1;
    }
    if (kind == 3) {
        const int ok = (c_.has_special(i, 0x23) != 0 ? r > 4 : r > 1) ? 0 : 1;
        return s16(t) != 0 ? 0 : ok;
    }
    if (kind == 5) {
        if (w == 0x26) {
            return 1;
        }
        int reach = -1;
        switch (w) {
            case 0x27:
                reach = r_.tractor_reach[0];
                break;
            case 0x20:
            case 0x24:
            case 0xD:
            case 0x2C:
                reach = 1;
                break;
            case 0x21:
            case 0x22:
            case 0x23:
            case 0x25:
            case 0x2D:
                reach = 5;
                break;
            default:
                break;
        }
        return reach >= 0 && r <= reach ? 1 : 0;
    }
    return 0;
}

// 1 = this weapon may be used against target t at all (immunities, the planet, monsters).
int TacticalBattle::target_legal(int weapon, int mods, int t, int flag) const {
    const EmpireLayout& lay = layout_of(s_.combat.players);
    const int w = weapon & 0xFFFF;
    if (s16(flag) == 1) {
        int r = can_fire_at_stacks(w, mods);
        const int mw = stacks().i16(t, mf::weapon);
        if (w_kind(mw) == 4 && w == 0x21) {
            r = 0;
        }
        if (w_kind(mw) == 2) {
            return 0;
        }
        return r;
    }
    const int kind = w_kind(s16(w));
    const int flags = w_flags(s16(w));
    const int orig_owner = ships().u8(t, sf::original_owner);
    const int owner = ships().u8(t, sf::owner);
    int r = 1;
    if (c_.in_stasis(t) ||
        ((flags & 8) != 0 && lay.special(orig_owner) && !lay.is(SpecialOwner::guardian, orig_owner)) ||
        (kind == 3 && s16(t) != 0) || w == 0x21) {
        r = 0;
    } else if (s16(t) == 0) {
        if (w == 0x1C) {
            r = 0;
        }
        if (kind == 5 && (w == 0xD || w == 0x20 || (w >= 0x22 && w <= 0x25) || w == 0x27 || w == 0x2C || w == 0x2D)) {
            r = 0;
        }
    } else if (w == 0x1C && lay.from_guardian(owner)) {
        r = 0;
    }
    if (ships().u8(t, sf::vortex_turns) != 0 && w == 0x25) {
        return 0;
    }
    return r;
}

// ---- expected damage (0xec0de, 0x290da, 0x28eae, 0x289c4) ---------------------------------------------------------
// Sum over the 100 hit rolls of the damage that passes the shield: 100 times the expected damage of one beam.
int TacticalBattle::actual_expected_damage(int dmin, int dmax, int threshold, int diff, int shield,
                                           int first) noexcept {
    std::int64_t total = 0;
    if (dmax <= shield) {
        return 0;
    }
    const std::int64_t span = static_cast<std::int64_t>(dmax) + 1 - dmin;
    const std::int64_t den = 100 - static_cast<std::int64_t>(threshold);
    for (int roll = first; roll <= 100; ++roll) {
        const std::int64_t v = roll >= 96 ? 100 : std::min<std::int64_t>(static_cast<std::int64_t>(roll) + diff, 100);
        if (v < threshold) {
            continue;
        }
        std::int64_t d = 0;
        if (v == 100) {
            d = dmax;
        } else if (dmin < dmax) {
            d = (v - threshold) * span / den + dmin;  // den > 0 here: v < 100 and v >= threshold
        } else {
            d = dmin;
        }
        d -= shield;
        if (d > 0) {
            total += d;
        }
    }
    return s32(total);
}

// Expected damage (x 100) of `units` beams of slot k of ship a at t: shield, hit chance, damage limits.
int TacticalBattle::expected_beam_damage(int a, int k, int t, int units, int rng, int is_stack) {
    const RecordTable& S = ships();
    const int mods = S.u16(a, slot_off(k, sf::w_mods));
    const int w = S.i16(a, slot_off(k, sf::w_id));
    t = s16(t);
    is_stack = s16(is_stack);
    int planet = 0;
    int shield = 0;
    if (is_stack != 0) {
        shield = 0;
    } else if (c_.has_special(t, 13) == 0 && (mods & 0x40) != 0) {
        shield = 0;
    } else {
        int cx = 0;
        if (t == 0) {
            planet = 1;
            cx = S.u16(0, sf::shield_max);
        } else {
            if (S.i16(t, sf::shield_hp) > 0) {
                cx = shield_level(S.u8(t, sf::shield_type));
            }
            if (c_.has_special(t, 13) != 0) {
                cx += 3;
            }
            if ((w_flags(w) & 0x100) != 0) {
                cx = 0;
            } else if ((mods & 0x40) != 0 && (is_stack == 1 || c_.has_special(t, 13) == 0)) {
                cx = 0;
            }
        }
        shield = s16(cx);
    }
    int hit = 0;
    int diff = 0;
    int pct = 100;
    int thr = 0;
    int first = 1;
    // Range band, hit bonus and damage percent of a beam weapon, and the attacker's advantage over the defence.
    if (w_kind(w) == 0) {
        // the estimate reads the range tables up to band 12 (the words after them, see TacticalRules::range_tail)
        int band = s16(rng);
        if ((mods & 2) != 0) {
            band = band / 2;
        } else if ((mods & 4) != 0) {
            band = std::min(band * 2, 8);
        }
        const int b = c_.has_special(a, sp::range_third) == 1 ? s16(band) / 3 : s16(band);
        const bool own_reach = r_.reach[0] != battle_rule_defaults::reach.values[0];
        hit = s16(range_word(own_reach ? std::min(b, 8) : b));
        const int wflags = w_flags(w);
        if ((wflags & 2) != 0) {
            hit = s16(hit << 1);
        }
        pct = 100;
        if (c_.has_special(a, sp::beam_plus50) != 0) {
            pct += 50;
        }
        if ((mods & 0x20) == 0 && (wflags & 4) == 0) {
            pct += range_word(9 + (own_reach ? std::min(band, 8) : band));
        }
        if ((mods & 4) != 0) {
            hit = s16(hit + 25);
            pct -= 50;
        } else if ((mods & 2) != 0) {
            pct += 50;
        }
        pct = s16(pct);
        thr = c_.beam_threshold(hit);
        const int att = S.i16(a, sf::beam_attack);
        if (is_stack != 0) {
            const RecordTable& K = stacks();
            diff = att - s16(c_.missile_dcv(K.i16(t, mf::weapon), c_.stack_side(t), K.u16(t, mf::mods)));
        } else {
            diff = att - S.i16(t, sf::beam_defence);
        }
        first = c_.least_throw(diff, hit, wflags);
    }
    // The damage limits with the ordnance bonus; against the planet halved and reduced by its shield.
    const int owner = S.u8(a, sf::owner);
    const std::int64_t factor = ordnance(owner) - 100 + pct;
    std::int64_t lo = std::max<std::int64_t>(tdiv64(w_dmin(w) * factor + 50, 100), 1);
    std::int64_t hi = tdiv64(w_dmax(w) * factor + 50, 100);
    hi = std::max(hi, lo);
    if (planet != 0 && w_kind(w) == 0) {
        const int lvl = best_ship_shield(s_.combat.defender_player);
        lo = tdiv64(lo, 2);
        hi = tdiv64(hi, 2);
        if (s16(lvl) == 7) {
            lo = tdiv64(lo, 4);
            hi = tdiv64(hi, 4);
        } else {
            const int lv = shield_level(lvl);
            lo -= lv;
            hi -= lv;
        }
        lo = std::max<std::int64_t>(lo, 0);
        hi = std::max<std::int64_t>(hi, 0);
    }
    const std::int64_t e = actual_expected_damage(static_cast<int>(lo), static_cast<int>(hi), thr, diff, shield, first);
    return s32(e * s16(units));
}

// Pixels to the middle of a range band of three squares, for what a torpedo with a mod's loss loses on the way (#3035).
static int middle_of_band(int band) {
    return std::max(3 * band - 1, 0) * 20;
}

// Expected damage of `units` missiles, torpedoes or fighters of weapon w on ship t.
// Sums of damage run in 16 bits with a sign in 1.31: from 32,768 to 65,535 they are below zero (volley()).
int TacticalBattle::expected_stack_damage(int t, int w, int units, int mods, int owner, int cells) {
    const RecordTable& S = ships();
    t = s16(t);
    w = s16(w);
    owner = s16(owner);
    int s = 0;
    if (t != 0) {
        s = S.i16(t, sf::shield_hp) > 0 ? shield_level(S.u8(t, sf::shield_type)) : 0;
        if (c_.has_special(t, 13) != 0) {
            s += 3;
        }
    } else {
        s = S.i16(0, colony_defences() != 0 ? sf::shield_facing : sf::shield_facing + 2);
    }
    s = s16(s);
    if (w_kind(w) == 4) {
        int d = 0;
        if (w == 0x1C) {
            d = 100;
        } else if (w == 0x1D || w == 0x1E) {
            d = w_dmax(c_.fighter_bomb_weapon(owner));
        } else if (w == 0x1F) {
            d = w_dmax(c_.fighter_beam_weapon(owner));
        } else {
            unsupported("a fighter weapon whose damage the original leaves undefined");
            return 0;
        }
        // 1.31 counts the officer's skill here, although it does nothing for fighters; with
        // opt.combat.officers_help_fighters the percentage is the one they strike with.
        const bool strikes = r_.officers_help_fighters && w != 0x1C;  // shuttles carry troops
        const int percent = strikes ? c_.fighter_percent(owner) : ordnance(owner);
        const std::int64_t v = (tdiv64(static_cast<std::int64_t>(s16(d)) * percent, 100) - s) * s16(units);
        const auto fighter = static_cast<std::size_t>(w - 0x1C);
        const auto attacks = r_.fighter_shots[fighter];
        const auto original = battle_rule_defaults::fighter_shots.values[fighter];
        return std::max(volley((v + v) * attacks / original), 0);
    }
    // Missiles and torpedoes: modifications, the target's missile defence and cloak.
    std::int64_t d = w_dmax(w);
    if ((mods & 0x4000) != 0) {
        d = tdiv64(static_cast<std::int64_t>(s16(d)) * 3, 2);
    }
    if ((mods & 0x200) != 0) {
        d <<= 2;
    }
    d = tdiv64(static_cast<std::int64_t>(s16(d)) * ordnance(owner), 100);
    int md = S.i16(t, sf::missile_defence);
    if (!layout_of(s_.combat.players).special(owner)) {
        const RecordTable& P = s_.combat.players;
        if (P.u8(owner, pf::scanner_70) == 3) {
            md -= 70;
        } else if (P.u8(owner, pf::scanner_40) == 3) {
            md -= 40;
        } else if (P.u8(owner, pf::scanner_20) == 3) {
            md -= 20;
        }
    } else {
        md -= 40;
    }
    if (w == 0x28) {
        md = 0;
    }
    md = s16(md);
    if (md < 0) {
        md = 0;
    } else if ((mods & 0x400) != 0) {
        md = md / 2;
    }
    if (w == 0x14 || (w == 0x28 && (mods & 0x20) == 0)) {
        const auto launch = std::max<std::int64_t>(0, d);
        d = tdiv64(s16(d), 2);
        if (r_.has_own_dissipation(w) && (mods & 0x20) == 0) {
            // Adjust the original estimate by the change in loss over this leg.
            d = std::clamp(d - r_.dissipation_change(w) * cells, std::int64_t{0}, launch);
        }
    }
    d = volley((d - s) * s16(units));
    d = volley(tdiv64((100 - md) * d, 100));
    if (S.u8(t, sf::cloak_state) == 1) {
        d = tdiv64(d, 2);
    }
    return d > 0 ? static_cast<int>(d) : 0;
}

// Expected worth of a special weapon on t: fixed values for some, else its average damage by the hull.
int TacticalBattle::expected_special(int, int t, int w, int units, int r, int is_stack) {
    const RecordTable& S = ships();
    const std::int64_t avg = tdiv64(w_dmin(w) + w_dmax(w), 2);
    if (w == 0x21) {
        if (is_stack == 0) {
            return 0;
        }
        const std::int64_t pct = tdiv64((70 - (static_cast<std::int64_t>(r) - 1) * 10) * units + 50, 100);
        const auto hits = c_.stack_hits(t, c_.stack_side(t));
        if (!hits) {
            unsupported("the hit points of a stack the original leaves undefined");
            return 0;
        }
        return s32(pct * s16(*hits));
    }
    if (w == 0x20 || w == 0x25) {
        return 1000;
    }
    if (w == 0x27) {
        return S.i16(t, sf::speed) > 0 ? 50 : 0;
    }
    const std::int64_t hull1 = S.u8(t, sf::hull_class) + 1;
    const std::int64_t lvl = shield_level(S.u8(t, sf::shield_type));
    if (w == 0xD || w == 0x22) {
        return s32(units * avg * hull1);
    }
    if (w == 0x24) {
        return s32(units * (avg - lvl) * hull1);
    }
    if (w == 0x2C) {
        return s32(units * (avg - lvl) * hull1 * 4);
    }
    if (w == 0x23 || w == 0x26 || w == 0x2D) {
        return s32((avg - lvl) * units * 4);
    }
    return 0;
}

// Expected damage of slot k of ship a on t (ship or stack); rng 0 = as if all shots bear.
int TacticalBattle::expected_slot_damage(int a, int k, int t, int is_stack, int rng, bool here) {
    const RecordTable& S = ships();
    a = s16(a);
    k = s16(k);
    t = s16(t);
    is_stack = s16(is_stack);
    const int w = S.i16(a, slot_off(k, sf::w_id));
    const int mods = S.u16(a, slot_off(k, sf::w_mods));
    int units = S.u8(a, slot_off(k, sf::w_count));
    std::uint32_t total = 0;
    const int kind = w > 0 ? w_kind(w) : 0;
    if (w > 0 && target_legal(w, mods, t, is_stack) != 0) {
        int r = 1;
        if (s16(rng) != 0) {
            const int b = is_stack != 0 ? bearing_xy(a, stacks().i16(t, mf::x), stacks().i16(t, mf::y)) : bearing(a, t);
            const int arc = arc_of_bearing(b);
            r = s16(rng);
            units = 0;
            const int ammo = S.i16(a, slot_off(k, sf::w_ammo));
            if (S.u8(a, slot_off(k, sf::w_state)) == 1 && (S.u8(a, slot_off(k, sf::w_arc)) & arc) != 0 &&
                ((kind != 2 && ammo != 0) || (kind == 2 && ammo == 0)) &&
                weapon_in_range(k, a, t, is_stack, r, here) != 0) {
                units = S.u8(a, slot_off(k, sf::w_shots));
            }
        }
        if (kind == 4 && r_.fixes.fighters_reload && units > 0) {  // bays that are not full
            units = std::min(units, (c_.fighters_aboard(a, k) + 3) / 4);
        }
        if (s16(units) > 0) {
            if (kind == 1 || kind == 4 || kind == 2) {
                const int owner = S.u8(a, sf::owner);
                const int cells =
                    r_.has_own_dissipation(w) ? c_.torpedo_loss_cells(w, mods, owner, middle_of_band(r)) : 0;
                total = static_cast<std::uint32_t>(volley(expected_stack_damage(t, w, units, mods, owner, cells)));
            } else if (kind == 0 || kind == 3) {
                total = static_cast<std::uint32_t>(expected_beam_damage(a, k, t, units, r, is_stack));
            } else if (kind == 5) {
                total = static_cast<std::uint32_t>(expected_special(a, t, w, units, r, is_stack));
            }
        }
    }
    // At a stack the original reads special 7 of the ship with the stack's number (docs/re/original-bugs.md U4): the
    // record block is cleared at the set-up, so a number past the last ship reads 0 (its 210 records); beyond the block
    // it would read other memory, which no battle can know: nothing is installed there either.
    if ((is_stack == 0 || t < count()) && c_.has_special(t, 7) != 0) {
        total >>= 2U;
    }
    if (kind == 0 || kind == 3) {
        total = static_cast<std::uint32_t>((static_cast<std::uint64_t>(total) + 99U) / 100U);
    }
    return static_cast<std::int32_t>(total);
}

// ---- targets (0x293d8, 0x2a239, 0x2a46a, 0x2a4e8) ------------------------------------------------------------------
// 1 = enemy marines are on board.
int TacticalBattle::being_captured(int i) const {
    return (ships().u8(i, sf::flag_48) >> 4) & 1;
}

// 1 = the stacks already on their way to t will do more than it can take.
int TacticalBattle::overkill(int t) {
    t = s16(t);
    std::int64_t total = 0;
    for (int k = 0; k < kTacticalStacks; ++k) {
        const RecordTable& K = stacks();
        if (stack_aims_at(k, t) && K.i16(k, mf::ship) != t) {
            const int owner = c_.stack_side(k);
            const int weapon = K.i16(k, mf::weapon);
            const int mods = K.u16(k, mf::mods);
            int cells = 0;
            if (r_.has_own_dissipation(weapon)) {
                const int launcher = K.i16(k, mf::owner);
                const int spent = c_.torpedo_flight_budget(weapon, mods, launcher) - K.i16(k, mf::flight);
                cells = c_.torpedo_loss_cells(weapon, mods, launcher, spent + middle_of_band(range_to_stack(t, k)));
            }
            total += expected_stack_damage(t, weapon, K.i16(k, mf::count), mods, owner, cells);
        }
    }
    const int tot = volley(total);
    const int h = s16(total_hits(t));
    if (t != 0) {
        return tot > h ? 1 : 0;
    }
    return tot > h * 3 / 2 ? 1 : 0;
}

// The computer's worth of ship a attacking t: what a does to t times what t does to a, per hit point of t, with
// bonuses and penalties.
int TacticalBattle::target_value(int a, int t, int with_range) {
    const RecordTable& S = ships();
    a = s16(a);
    t = s16(t);
    const int h = total_hits(t);
    if (c_.in_stasis(t)) {
        return -20000;
    }
    int rng = 0;
    if (s16(with_range) > 0) {
        rng = std::max(s16(range_to_ship(a, t)), 1);
    }
    std::int64_t s_sum = 0;
    std::int64_t t_sum = 0;
    for (int k = 0; k < 8; ++k) {
        std::int64_t d = expected_slot_damage(a, k, t, 0, rng);
        if (t != 0 && w_kind(S.i16(a, slot_off(k, sf::w_id))) == 4) {
            d *= 2;
        }
        s_sum += d;
        if (S.u8(t, sf::departed) == 0) {
            t_sum += expected_slot_damage(t, k, a, 0, 0);
        }
        if (stopped()) {
            return 0;
        }
    }
    const int sv = volley(s_sum);
    const int tv = volley(t_sum);
    const int hv = s16(h);
    if (sv == 0) {
        return -10000;
    }
    std::int64_t v = 0;
    const std::int64_t product = static_cast<std::int64_t>(tv) * sv * 3;
    const auto den = static_cast<std::uint32_t>(hv);
    if (den == 0) {
        ++faults_;  // the original faults with a divide error
    } else if (r_.fixes.strong_volleys && product >= 0) {
        v = product / den;
    } else {  // also with the switch below zero: weapon 38 keeps the planet with the strongest shield as target (Q15)
        v = s32(static_cast<std::uint32_t>(product) / den);
    }
    if (s16(with_range) != 0 && t != 0 && S.i16(t, sf::shield_hp) > 0) {
        const int f = Combat::facing_shield(bearing(t, a));
        const int sh = S.i16(t, sf::shield_facing + 2 * f);
        if (sv < sh / 4) {
            v = 1;
        } else if (sv < sh) {
            v = tdiv64(v, 2);
            if (v < 2) {
                v = 2;
            }
        }
    }
    if (t == 0) {
        if (sv > hv) {
            v += static_cast<std::int64_t>(tv) * 3;
        }
    } else if (sv > hv / 3) {
        v += static_cast<std::int64_t>(tv) * 5;
    }
    if (c_.in_black_hole(t)) {
        v = tdiv64(v, 2);
    }
    if (overkill(t) == 1) {
        v -= 1000;
    }
    if (tv == 0) {
        v -= 2000;
    }
    if (being_captured(t) != 0) {
        v -= 5000;
    }
    return s32(r_.fixes.strong_volleys ? std::min<std::int64_t>(v, 0x7FFFFFFF) : v);
}

// The enemy ship with the best worth for a (above -5000), -1 if none.
int TacticalBattle::pick_ship_target(int a) {
    const RecordTable& S = ships();
    a = s16(a);
    int best = -1;
    int best_v = -5000;
    const int own = S.u8(a, sf::owner);
    for (int c = 1; c < count(); ++c) {
        if (S.u8(c, sf::removed) != 0 || S.u8(c, sf::owner) == own || S.u8(c, sf::cloak_state) == 4 ||
            c_.in_stasis(c)) {
            continue;
        }
        const int v = target_value(a, c, 0);
        if (v > best_v) {
            best = c;
            best_v = v;
        }
    }
    return best;
}

// The ship to go for in this turn: the best enemy ship, else the planet for the attacker.
int TacticalBattle::choose_target(int a) {
    ships().w8(a, 0x3F, 0);
    int t = pick_ship_target(a);
    if (t == -1 && ships().u8(0, sf::removed) == 0 &&
        ships().u8(a, sf::owner) == (s_.combat.attacker_player & 0xFFFF)) {
        t = 0;
    }
    return t;
}

// ---- side modes and retreat (0x42a61, 0x2ba5e, 0x2be25, 0x2b1fd, 0x2bba1, 0x2c43a) ---------------------------------
// 1 = an enemy of the side carries the device that forbids retreat.
int TacticalBattle::dissipator_present(int side) const {
    const RecordTable& S = ships();
    int r = 0;
    for (int j = 0; j < count(); ++j) {
        if (c_.has_special(j, sp::no_retreat) != 0 && !c_.devices_rest(j) && S.u8(j, sf::departed) == 0 &&
            S.u8(j, sf::removed) == 0 && S.u8(j, sf::owner) != (side & 0xFFFF)) {
            r = 1;
        }
    }
    return r;
}

// Whether a campaign holds the ship of record i: it fights to the end.
bool TacticalBattle::held(int i) const {
    constexpr int kCampaignShip = 0x1E;
    return ship_held(s_.combat.ship_tab, ships().i16(i, kCampaignShip));
}

namespace {
bool side_ship(const RecordTable& S, int i, int side) {
    return S.u8(i, sf::removed) == 0 && S.u8(i, sf::departed) == 0 && S.u8(i, sf::owner) == (side & 0xFFFF);
}
}  // namespace

// Beam (and weapon 0x13) barrels of a side.
int TacticalBattle::beam_strength(int side) const {
    const RecordTable& S = ships();
    std::int64_t v = 0;
    for (int i = 0; i < count(); ++i) {
        if (!side_ship(S, i, side)) {
            continue;
        }
        for (int k = 0; k < 8; ++k) {
            const int w = S.i16(i, slot_off(k, sf::w_id));
            if (w_kind(w) == 0 || w == 0x13) {
                v += S.u8(i, slot_off(k, sf::w_count));
            }
        }
    }
    return s32(v);
}

// The part of them that fights well from afar.
int TacticalBattle::long_beam_strength(int side) const {
    const RecordTable& S = ships();
    std::int64_t v = 0;
    for (int i = 0; i < count(); ++i) {
        if (!side_ship(S, i, side)) {
            continue;
        }
        for (int k = 0; k < 8; ++k) {
            const int w = S.i16(i, slot_off(k, sf::w_id));
            if (!(w_kind(w) == 0 || w == 0x13)) {
                continue;
            }
            const int mods = S.u16(i, slot_off(k, sf::w_mods));
            const bool long_range =
                (w_flags(w) & 4) != 0 || c_.has_special(i, sp::beam_plus50) != 0 || (mods & 0x20) != 0;
            if ((long_range && c_.has_special(i, sp::range_third) != 0) || (mods & 2) != 0 || w == 0x13) {
                v += S.u8(i, slot_off(k, sf::w_count));
            }
        }
    }
    return s32(v);
}

namespace {
// 0x2b191: the order of the stack types the missile strength counts (missiles 14..17, fighters 29..31, torpedoes 18
// and 20, and weapon 38, which is never counted)
constexpr std::array<int, 10> kStackOrder = {0xE, 0xF, 0x10, 0x11, 0x1D, 0x1E, 0x1F, 0x12, 0x14, 0x26};
int stack_order_index(int w) {
    for (int o = 0; o < 7; ++o) {  // not an empire's number
        if (kStackOrder[static_cast<std::size_t>(o)] == w) {
            return o;
        }
    }
    return -1;
}
}  // namespace

// {what the side's missiles, torpedoes and fighters can do against the enemy's shields, the beam damage the side has
// left after shooting down the enemy's stacks}.
std::pair<int, int> TacticalBattle::stack_strength(int side) {
    const RecordTable& S = ships();
    side = s16(side);
    const int enemy = side == s_.combat.attacker_player ? s_.combat.defender_player : s_.combat.attacker_player;
    const int best = s16(best_ship_shield(enemy));
    const int shield = best == 7 ? 100 : s16(shield_level(best));
    std::array<int, 11> units{};
    int n = 0;
    for (int i = 0; i < count(); ++i) {
        if (!side_ship(S, i, side)) {
            continue;
        }
        // The units of each stack type the side still has, on the ships and in flight.
        for (int k = 0; k < 8; ++k) {
            const int w = S.i16(i, slot_off(k, sf::w_id));
            const int kind = w_kind(w);
            int c = S.u8(i, slot_off(k, sf::w_count));
            if (kind == 4 && r_.fixes.fighters_reload) {  // bays that are not full (#1245)
                c = std::min(c, (c_.fighters_aboard(i, k) + 3) / 4);
            }
            if (w <= 0 || c == 0 || (kind != 1 && kind != 2 && kind != 4)) {
                continue;
            }
            if (!(((kind == 1 || kind == 4) && S.i16(i, slot_off(k, sf::w_ammo)) > 0) || kind == 2)) {
                continue;
            }
            const int o = stack_order_index(w);
            if (o >= 0) {
                units[static_cast<std::size_t>(o)] = s16(units[static_cast<std::size_t>(o)] + (o >= 4 ? c * 4 : c));
                n = s16(n + c);
            } else if (w == 0x12) {
                units[7] = s16(units[7] + c);
            } else if (w == 0x14) {
                units[8] = s16(units[8] + c);
            }
        }
    }
    for (int k = 0; k < kTacticalStacks; ++k) {
        const int w = stacks().i16(k, mf::weapon);
        if (w > 0 && w_kind(w) == 4 && c_.stack_side(k) == (side & 0xFFFF) && w >= 0x1D && w <= 0x1F) {
            const auto o = static_cast<std::size_t>(stack_order_index(w));
            units[o] = s16(units[o] + stacks().i16(k, mf::count));
            n = s16(n + stacks().i16(k, mf::count));
        }
    }
    // Without any: only the enemy's beams count. Else the enemy's point defence eats them type by type.
    int out = 0;
    if (n < 1) {
        out = s16(beam_strength(enemy));
    } else {
        int o = 0;
        while (units[static_cast<std::size_t>(o)] == 0 && o <= 6) {
            ++o;
        }
        int typ = kStackOrder[static_cast<std::size_t>(o)];
        for (int e = 0; e < count() && o <= 6; ++e) {
            if (S.u8(e, sf::removed) != 0 || S.u8(e, sf::departed) != 0 || S.u8(e, sf::owner) == (side & 0xFFFF)) {
                continue;
            }
            for (int c = 0; c < 8 && o <= 6; ++c) {
                const int w = S.i16(e, slot_off(c, sf::w_id));
                int left = 0;
                if (can_fire_at_stacks(w, S.i16(e, slot_off(c, sf::w_mods))) != 0 && w_kind(w) == 0) {
                    left = S.u8(e, slot_off(c, sf::w_count));
                    for (;;) {
                        auto& u = units[static_cast<std::size_t>(o)];
                        const int units_before = u, left_before = left;
                        u = s16(u - avg_kills(e, c, u, typ, left, -1));
                        if (u == units_before && left == left_before) {
                            break;  // a stack type that a mod made a torpedo: nothing shoots at it, for ever (#158)
                        }
                        while (units[static_cast<std::size_t>(o)] == 0 && o <= 6) {
                            ++o;
                        }
                        typ = kStackOrder[static_cast<std::size_t>(o)];
                        if (!(units[static_cast<std::size_t>(o)] != 0 && o <= 6 && s16(left) > 0)) {
                            break;
                        }
                    }
                }
                if (w_kind(w) == 0) {
                    out = s16(out + s16(left) * w_dmax(w));
                }
            }
        }
    }
    std::int64_t v = 0;
    for (std::size_t o = 0; o < kStackOrder.size(); ++o) {
        const int dmax = s16(w_dmax(kStackOrder[o]));
        const std::int64_t d = shield == 100 ? tdiv64(dmax, 4) : std::max(dmax - shield, 0);
        v = s32(volley(v) + d * units[o]);
    }
    return {s32(v), out};
}

// How many of n stacks of type w the slot c of ship e shoots down with the `left` shots; `left` is reduced.
int TacticalBattle::avg_kills(int e, int c, int n, int w, int& left, int k) {
    const RecordTable& S = ships();
    e = s16(e);
    c = s16(c);
    n = s16(n);
    w = s16(w);
    const int sw = S.i16(e, slot_off(c, sf::w_id));
    const int smods = S.u16(e, slot_off(c, sf::w_mods));
    const int rng = k > -1 ? s16(range_to_xy(e, stacks().i16(k, mf::x), stacks().i16(k, mf::y))) : 2;
    const int enemy = S.u8(e, sf::owner) == (s_.combat.attacker_player & 0xFFFF) ? s_.combat.defender_player
                                                                                 : s_.combat.attacker_player;
    const int u = s16(left);
    if (w_kind(w) == 2) {
        return 0;
    }
    std::int64_t x = 40 - range_word(rng) + s16(c_.missile_dcv(w, enemy, k > -1 ? stacks().u16(k, mf::mods) : 0)) -
                     S.i16(e, sf::beam_attack);
    if (x >= 95) {
        x = 95;
    }
    int dmg = s16((w_dmin(sw) + w_dmax(sw)) * 5);
    if ((smods & 0x20) == 0 && (w_flags(sw) & 4) == 0 && c_.has_special(e, 0xF) == 0) {
        const std::int64_t p = std::abs(range_word(9 + rng));
        dmg = s16(dmg - tdiv64(p * dmg, 100));
    }
    const bool own_fighter_hp = w >= 0x1C && w <= 0x1F &&
                                r_.fighter_hp[static_cast<std::size_t>(w - 0x1C)] !=
                                    battle_rule_defaults::fighter_hp.values[static_cast<std::size_t>(w - 0x1C)];
    auto hits = c_.missile_hits(w, own_fighter_hp ? enemy : 0, 0);
    if (own_fighter_hp) {
        if (k >= 0) {
            hits = c_.stack_hits(k, c_.stack_side(k));
        } else if (hits == 0) {
            hits = 1;
        }
    }
    if (!hits) {
        unsupported("the hit points of a stack the original leaves undefined");
        return 0;
    }
    const int hits10 = own_fighter_hp ? *hits * 10 : s16(*hits * 10);
    const int eff = s16(tdiv64(static_cast<std::int64_t>(dmg) * (100 - s16(x)), 100));
    std::int64_t per = 0;
    if (eff > hits10) {
        per = 1;
    } else if (eff == 0) {
        per = 1000;
    } else {
        per = tdiv64(hits10 + eff - 1, eff);
    }
    const int kills = s16(tdiv64(u, s16(per)));
    if (kills > n) {
        left = s16(u - per * n);
        return n;
    }
    left = 0;
    return kills;
}

// A computer player with another colony (word 0x1918c8). The original never asks for a person's side; the Remake's rule
// does while that side is on AUTO and has another colony, too (#707).
bool TacticalBattle::may_give_up(int side) const {
    if (layout_of(s_.combat.players).special(side)) {
        return false;
    }
    if (s_.combat.players.u8(side, pf::control) != 0x64) {
        return s_.ai_retreat == 1;
    }
    const bool attacker = side == s_.combat.attacker_player;
    return options_.auto_may_retreat && (attacker ? s_.auto_attacker : s_.auto_defender) == 1 &&
           s_.refuge[attacker ? 0 : 1];
}

// 1 = the computer gives up: it would lose more than five times what it can destroy, comparing one volley of all.
int TacticalBattle::retreat_check(int side) {
    const RecordTable& S = ships();
    side = s16(side);
    if (!may_give_up(side)) {
        return 0;
    }
    if (dissipator_present(side) != 0) {
        return 0;
    }
    const int n = count();
    std::vector<int> h(static_cast<std::size_t>(std::max(n, 0)), 0);
    std::int64_t own = 0;
    std::int64_t enemy = 0;
    for (int i = 0; i < n; ++i) {
        if (i == 0 && colony_defences() == 0) {
            continue;
        }
        if (S.u8(i, sf::removed) != 0 || S.u8(i, sf::departed) != 0) {
            continue;
        }
        h[static_cast<std::size_t>(i)] = s16(total_hits(i));
        const int v = i == 0 ? s16(h[0] * 3) : h[static_cast<std::size_t>(i)];
        if (S.u8(i, sf::owner) == (side & 0xFFFF)) {
            own += v;
        } else {
            enemy += v;
        }
    }
    std::int64_t ours = 0;
    std::int64_t theirs = 0;
    for (int i = 0; i < n; ++i) {
        if (S.u8(i, sf::removed) != 0 || S.u8(i, sf::departed) != 0) {
            continue;
        }
        std::int64_t best = 0;
        int bt = -1;
        for (int j = 0; j < n; ++j) {
            if (j == 0 && colony_defences() == 0) {
                continue;
            }
            if (S.u8(j, sf::removed) != 0 || S.u8(j, sf::departed) != 0 || S.u8(j, sf::owner) == S.u8(i, sf::owner)) {
                continue;
            }
            std::int64_t d = 0;
            for (int k = 0; k < 8; ++k) {
                d += expected_slot_damage(i, k, j, 0, 0);
            }
            d = volley(d);
            if (d > h[static_cast<std::size_t>(j)]) {
                d = h[static_cast<std::size_t>(j)];
            }
            if (s16(d) > s16(best)) {
                best = d;
                bt = j;
            }
        }
        if (s16(best) > 0 && bt >= 0) {
            h[static_cast<std::size_t>(bt)] = s16(h[static_cast<std::size_t>(bt)] - s16(best));
            if (S.u8(i, sf::owner) == (side & 0xFFFF)) {
                ours += s16(best);
            } else {
                theirs += s16(best);
            }
        }
    }
    const std::int64_t a = enemy == 0 ? 3000000000LL : tdiv64(ours * 100, enemy);
    const std::int64_t b = own == 0 ? 3000000000LL : tdiv64(theirs * 100, own);
    OPENMOO2_LOG_DEBUG("sim", "retreat check: side {}: ours {} theirs {}, hit points {} against {}", side, ours, theirs,
                       own, enemy);
    return (static_cast<std::uint64_t>(b) & 0xFFFFFFFFULL) > (static_cast<std::uint64_t>(a * 5) & 0xFFFFFFFFULL) ? 1
                                                                                                                 : 0;
}

// The side's plan for this turn: 0xFF retreat, 0..3 how close it wants to fight (side_mode in the state).
int TacticalBattle::side_mode(int side) {
    side = s16(side);
    const int enemy = side == s_.combat.attacker_player ? s_.combat.defender_player : s_.combat.attacker_player;
    if (retreat_check(side) != 0) {
        return 0xFF;
    }
    const auto [ms_own, unused] = stack_strength(side);
    (void)unused;
    const int lr_own = long_beam_strength(side);
    const auto [ms_enemy, other] = stack_strength(enemy);
    const int beam_own = beam_strength(side);
    const int beam_enemy = beam_strength(enemy);
    const int lr_enemy = long_beam_strength(enemy);
    const int prev = mode_of(side);
    OPENMOO2_LOG_DEBUG("sim", "side mode: side {}: stacks {}/{}, long beams {}/{}, beams {}/{}, mode before {}", side,
                       ms_own, ms_enemy, lr_own, lr_enemy, beam_own, beam_enemy, prev);
    if (s16(lr_enemy) + volley(ms_enemy) < volley(ms_own) + s16(lr_own) && prev != 0 && prev != 1) {
        if (s16(other) <= s16(beam_enemy) * 3 / 4) {
            return 3;
        }
        if (side == s_.combat.attacker_player && s16(other) > 50) {
            return 0;
        }
        return 2;
    }
    return s16(beam_own) <= s16(beam_enemy) * 3 / 2 ? 1 : 0;
}

// ---- role and fire target (0x2a545, 0x2acf9, 0x2afa9, 0x2b09e) -----------------------------------------------------
// Ship a's role against t: 0 close in, 1 middle range, 2 keep away, by where its weapons do most.
int TacticalBattle::role(int a, int t) {
    const RecordTable& S = ships();
    a = s16(a);
    t = s16(t);
    std::int64_t close = 0;
    std::int64_t mid = 0;
    std::int64_t far = 0;
    const auto esd = [&](int k, int r) -> std::int64_t { return expected_slot_damage(a, k, t, 0, r, false); };
    for (int k = 0; k < 8; ++k) {
        const int w = S.i16(a, slot_off(k, sf::w_id));
        if (w == 0) {
            continue;
        }
        const int kind = w_kind(w);
        if (kind == 0) {
            const int r1 = volley(esd(k, 1));
            const int r5 = volley(esd(k, 5));
            const int r12 = volley(esd(k, 12));
            if (r12 > r5 / 2) {
                far += r12;
            } else if (r1 / 2 < r5) {
                mid += r5;
            } else {
                close += r1;
            }
        } else if (kind == 1) {
            if (s_.round == 1) {
                mid += esd(k, 5);
            } else {
                far += esd(k, 12);
            }
        } else if (kind == 2) {
            if (w == 0x14 || w == 0x28) {
                close += esd(k, 1);
            } else if (w == 0x13) {
                mid += esd(k, 5);
            } else {
                far += esd(k, 12);
            }
        } else if (kind == 3) {
            if (t == 0) {
                close += esd(k, 0);
            }
        } else if (kind == 4) {
            close += esd(k, 1);
        } else if (kind == 5) {
            if (w == 0x24 || w == 0x2C || w == 0x20 || w == 0xD || w == 0x27) {
                close += esd(k, 1);
            } else if (w == 0x22 || w == 0x2D || w == 0x25 || w == 0x23) {
                mid += esd(k, 1);
            } else if (w == 0x26) {
                far += esd(k, 12);
            }
        }
    }
    const int cur_owner = S.u8(s_.current, sf::owner);
    const int mode = mode_of(cur_owner);
    if (mode == 0 || mode == 1) {
        close = close << 1;
    }
    const int x = volley(close) * 3 / 2;
    if (volley(far) < x) {
        return volley(mid) >= x ? 1 : 0;
    }
    return volley(far) >= volley(mid) * 3 / 2 ? 2 : 1;
}

// The enemy ship a shoots at now: the best worth among those in arc and range, preferring the last and the fleet's
// target. {record, worth}; -1 when none.
std::pair<int, int> TacticalBattle::ship_fire_target(int a, int prev) {
    const RecordTable& S = ships();
    a = s16(a);
    prev = s16(prev);
    int best = -1;
    std::int64_t best_v = -5000;
    const int own = S.u8(a, sf::owner);
    const int start = colony_defences() == 0 ? 1 : 0;
    for (int c = start; c < count(); ++c) {
        if (S.u8(c, sf::removed) != 0 || S.u8(c, sf::owner) == own || S.u8(c, sf::cloak_state) == 4 ||
            c_.in_stasis(c)) {
            continue;
        }
        bool found = false;
        for (int k = 0; k < 8; ++k) {
            const int w = S.i16(a, slot_off(k, sf::w_id));
            if (w == 0) {
                continue;
            }
            const int arc = arc_of_bearing(bearing(a, c));
            const int kind = w_kind(w);
            const int ammo = S.i16(a, slot_off(k, sf::w_ammo));
            if (S.u8(a, slot_off(k, sf::w_state)) == 1 && S.u8(a, slot_off(k, sf::w_shots)) > 0 &&
                (S.u8(a, slot_off(k, sf::w_arc)) & arc) != 0 &&
                ((kind != 2 && ammo != 0) || (kind == 2 && ammo == 0)) && weapon_in_range(k, a, c, 0, 0) != 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            continue;
        }
        std::int64_t v = target_value(a, c, 1);
        if (c == prev) {
            v = favoured(v, 10);
        }
        if (c == s_.fleet_aim) {  // 1.31 never sets a target of the fleet
            v = favoured(v, 5);
        }
        if (v > best_v) {
            best = c;
            best_v = v;
        }
    }
    return {best, best == -1 ? -20000 : s32(std::min<std::int64_t>(best_v, 0x7FFFFFFF))};
}

// The damage of one unit of a stack weapon (fighters: of what they carry).
int TacticalBattle::stack_damage_value(int w, int owner, int side) const {
    w = s16(w);
    if (w_kind(w) != 4) {
        return w_dmax(w);
    }
    const int p = owner & 0xFF;
    if (w == 0x1C) {
        return 100;
    }
    if (w == 0x1D || w == 0x1E) {
        return c_.fighter_damage(c_.fighter_bomb_weapon(p), side).second;
    }
    if (w == 0x1F) {
        return c_.fighter_damage(c_.fighter_beam_weapon(p), side).second;
    }
    return 0;
}

// 1 = stack k does more than ship i's shield stops.
int TacticalBattle::will_damage(int i, int k) const {
    const RecordTable& S = ships();
    const RecordTable& K = stacks();
    const int d = s16(stack_damage_value(K.i16(k, mf::weapon), c_.stack_side(k), c_.stack_side(k)));
    const int sh = S.i16(i, sf::shield_hp) > 0 ? s16(shield_level(S.u8(i, sf::shield_type))) : 0;
    return d > sh ? 1 : 0;
}

// 0x27f26: an enemy stack that can harm ship i is on its way to it (a sphere weapon is kept for the point defence
// then).
bool TacticalBattle::stacks_incoming(int i) const {
    const RecordTable& K = stacks();
    for (int k = 0; k < kTacticalStacks; ++k) {
        if (K.i16(k, mf::target) == s16(i) && K.i16(k, mf::weapon) > 0 && K.u8(k, mf::target_is_stack) == 0 &&
            will_damage(i, k) != 0 && (K.i16(k, mf::owner) & 0xFFFF) != ships().u8(i, sf::owner)) {
            return true;
        }
    }
    return false;
}

// 0x27f9f: whether a sphere round ship a hurts the enemy at least as much as the own side: ships within range 2 (twice
// at range 1) and the units of the stacks within range 2 (not torpedoes) are weighed against each other.
bool TacticalBattle::sphere_safe(int a, int weapon) const {
    const RecordTable& S = ships();
    const RecordTable& K = stacks();
    a = s16(a);
    int own = 0;
    int foes = 0;
    const auto blast = static_cast<std::size_t>(weapon == 0x24 ? 1 : 2);
    for (int i = 1; i < count(); ++i) {
        if (S.u8(i, sf::removed) != 0 || i == a || c_.in_stasis(i) || out_of_reach(i)) {
            continue;
        }
        const int r = s16(range_to_ship(a, i));
        const bool reached = r_.blast_ships[blast] != 0 ? blast_reaches(weapon, a, i, false).value_or(false) : r <= 2;
        const int near = reached ? (r <= 1 ? 2 : 1) : 0;
        (S.u8(i, sf::owner) == S.u8(a, sf::owner) ? own : foes) += near;
    }
    std::int64_t v = 15LL * foes - 10LL * own;
    for (int k = 0; k < kTacticalStacks; ++k) {
        const int w = K.i16(k, mf::weapon);
        if (w <= 0 || w_kind(w) == 2) {
            continue;
        }
        const bool reached = r_.blast_stacks[blast] != 0 ? blast_reaches(weapon, a, k, true).value_or(false)
                                                         : s16(range_to_stack(a, k)) <= 2;
        if (!reached) {
            continue;
        }
        const bool fighters = w_kind(w) == 4;
        const int units = K.i16(k, mf::count);
        if ((K.i16(k, mf::owner) & 0xFFFF) == S.u8(a, sf::owner)) {
            v -= static_cast<std::int64_t>(units) * (fighters ? 8 : 1);
        } else {
            v += static_cast<std::int64_t>(units) * (fighters ? 5 : 1);
        }
    }
    return s16(v) >= 0;
}

// The worth of shooting at stack k: the damage it would still do that ship a can prevent.
int TacticalBattle::stack_target_value(int a, int k, int with_range) {
    const RecordTable& S = ships();
    const RecordTable& K = stacks();
    a = s16(a);
    k = s16(k);
    int rng = 0;
    if (s16(with_range) > 0) {
        rng = std::max(s16(range_to_xy(a, K.i16(k, mf::x), K.i16(k, mf::y))), 1);
    }
    std::int64_t total = 0;
    for (int j = 0; j < 8; ++j) {
        total = s32(total + expected_slot_damage(a, j, k, 1, rng));
    }
    const auto hits = c_.stack_hits(k, c_.stack_side(k));
    if (!hits) {
        unsupported("the hit points of a stack the original leaves undefined");
        return -10000;
    }
    int units = volley(tdiv64(volley(total), s16(*hits)));
    units = std::min(units, static_cast<int>(K.i16(k, mf::count)));
    const int w = K.i16(k, mf::weapon);
    // 1.31 asks for the fighters' weapon of the ship's own side; the officer is the stack's
    int d = stack_damage_value(w, S.u8(a, sf::owner), c_.stack_side(k));
    d = a == 0 ? s16(d - S.i16(0, sf::shield_facing)) : s16(d - shield_level(S.u8(a, sf::shield_type)));
    if (c_.has_special(a, 7) != 0) {
        units = static_cast<int>(tdiv64(s16(units), 4));
    }
    std::int64_t v = volley(static_cast<std::int64_t>(units) * d);
    if (w_kind(w) != 4) {
        v = tdiv64(v, 2);
    }
    if (v < 1) {
        v = -10000;
    }
    if (will_damage(K.i16(k, mf::target), k) == 0) {
        v = -10000;
    }
    return s32(v);
}

// The stack ship a shoots at: {stack, worth}, -1 when none.
std::pair<int, int> TacticalBattle::stack_fire_target(int a) {
    a = s16(a);
    ships().w8(a, 0x3F, 0);
    int best = -1;
    std::int64_t best_v = -5000;
    const int own = ships().u8(a, sf::owner);
    for (int k = 0; k < kTacticalStacks && !stopped(); ++k) {
        const int w = stacks().i16(k, mf::weapon);
        if (w > 0 && stacks().i16(k, mf::count) > 0 && c_.stack_side(k) != own && will_damage(a, k) != 0 &&
            (w_kind(w) == 1 || w_kind(w) == 4)) {
            const int v = stack_target_value(a, k, 1);
            if (v > best_v) {
                best = k;
                best_v = v;
            }
        }
    }
    return {best, best == -1 ? -20000 : s32(best_v)};
}

// What ship a fires at next, a ship or a stack; field 0x3F of its record says which (1 = stack).
int TacticalBattle::fire_target(int a, int prev) {
    const int owner = ships().u8(a, sf::owner);
    const int mode = mode_of(owner);
    if (mode == 1 || mode == 3) {
        const auto [st, vs] = ship_fire_target(a, prev);
        const auto [mt, vm] = stack_fire_target(a);
        if (vm / 2 > vs) {
            ships().w8(a, 0x3F, 1);
            return mt;
        }
        ships().w8(a, 0x3F, 0);
        return st;
    }
    const auto [mt, vm] = stack_fire_target(a);
    const auto [st, vs] = ship_fire_target(a, -1);
    if (vs / 2 > vm) {
        ships().w8(a, 0x3F, 0);
        return st;
    }
    ships().w8(a, 0x3F, 1);
    return mt;
}

// ---- the grid and legal moves (0x46cc8, 0x4752f) -------------------------------------------------------------------
// The move grid: the cells taken by ships (if the option holds them), then the legal cells of the current ship.
void TacticalBattle::fill_grid(int ship) {
    const RecordTable& S = ships();
    ship = s16(ship);
    s_.grid.fill(kGridEmpty);
    if (s_.grid_ships == 1) {
        // How many cells each way a ship covers: the planet slot by the planet's size, ships by their hull.
        for (int b = 0; b < count(); ++b) {
            if (S.u8(b, sf::removed) != 0) {
                continue;
            }
            const int x = S.u8(b, sf::grid_x);
            const int y = S.u8(b, sf::grid_y);
            set_grid(x, y, b);
            if (b == ship && s_.scan != 1 && s_.boarding != 1) {
                continue;
            }
            int n = 0;
            if (b == 0) {
                n = 6;
                if (s_.combat.colony_slot != -1) {
                    static constexpr std::array<int, 5> kCells = {3, 4, 6, 7, 8};
                    const int size = planet_size();
                    n = size < 5 ? kCells[static_cast<std::size_t>(size)] : 6;
                }
            } else {
                const int h2 = (S.u8(b, sf::hull_class) + 1) / 2;
                n = h2 == 1 ? 2 : (h2 >= 2 && h2 <= 3) ? 3 : 0;
            }
            for (int dx = 0; dx < n; ++dx) {
                for (int dy = 0; dy < n; ++dy) {
                    set_grid(x + dx, y + dy, b);
                }
            }
        }
    }
    if (ship == s_.current) {
        legal_moves(ship, S.i16(ship, sf::moves_left), 1);
    }
}

// The ship has the special and the special's own slot works (0x3b004): the slots follow the order of the special bits.
bool TacticalBattle::special_turned_on(int i, int special) const {
    const RecordTable& S = ships();
    int slot = 0;
    for (int id = 0; id < 0x27; ++id) {
        if (id == special && S.u8(i, kSlotWorks + slot) == 1) {
            return true;
        }
        slot += (S.u8(i, sf::specials + (id >> 3)) >> (id & 7)) & 1;
    }
    return false;
}

// Marks the empty cells the ship can reach with `points` (flag 1: paid with its move points).
void TacticalBattle::legal_moves(int ship, int points, int flag) {
    const RecordTable& S = ships();
    ship = s16(ship);
    points = s16(points);
    if ((c_.has_special(ship, 0x21) != 0 || c_.has_special(ship, 0x16) != 0) && flag48(ship, 0) == 0 && points < 20) {
        points = 20;
    }
    const int h2 = std::min((S.u8(ship, sf::hull_class) + 1) / 2, 2);
    const int sx = S.u8(ship, sf::grid_x);
    const int sy = S.u8(ship, sf::grid_y);
    for (int x = 0; x < kTacticalGridW; ++x) {
        for (int y = 0; y < kTacticalGridH; ++y) {
            if (grid(x, y) != kGridEmpty || std::abs(sx - x) > points || std::abs(sy - y) > points) {
                continue;
            }
            set_grid(x, y, kGridLegal);
            if (h2 != 0) {
                const int n = h2 == 1 ? 2 : 3;
                for (int dx = 0; dx < n; ++dx) {
                    for (int dy = 0; dy < n; ++dy) {
                        if (x + dx >= kTacticalGridW || y + dy >= kTacticalGridH) {
                            set_grid(x, y, kGridEmpty);
                            continue;
                        }
                        const int c = grid(x + dx, y + dy);
                        if (c != kGridEmpty && c != kGridLegal && c != ship) {
                            set_grid(x, y, kGridEmpty);
                        }
                    }
                }
            }
            if (kTacticalGridW - h2 < x || kTacticalGridH - h2 < y) {
                set_grid(x, y, kGridEmpty);
            }
            if (grid(x, y) == kGridLegal && s16(flag) == 1) {
                if (s16(move_cost(ship, x, y)) > S.i16(ship, sf::moves_left)) {
                    set_grid(x, y, kGridEmpty);
                }
                if (c_.has_special(ship, 0x21) != 0 && grid(x, y) == kGridEmpty && flag48(ship, 0) == 0 &&
                    special_turned_on(ship, 0x21) && s16(range_to_xy(ship, x * 20, y * 20)) <= 0x14 &&
                    jump_reaches(ship, x, y)) {
                    set_grid(x, y, kGridLegal);
                }
            }
        }
    }
}

// ---- the computer player's move (0x2a9a5 with 0x2a77d) -------------------------------------------------------------
// Moves the current ship towards `target` to the range its role wants; a random one of the best cells. 1 = moved.
int TacticalBattle::ai_move(int ship, int target) {
    RecordTable& S = ships();
    ship = s16(ship);
    target = s16(target);
    const int cur = s_.current;
    int moved = 0;
    const int owner = S.u8(cur, sf::owner);
    const int mode = mode_of(owner);
    if (mode == 0xFF && !held(cur)) {
        S.w8(cur, sf::defence_range, 2);
    }
    // Modes 2 and 3 hold their place when the target is a ship (except missile ships in the first round).
    bool skip = false;
    if (S.u8(cur, 0x3F) == 0 && (mode == 2 || mode == 3)) {
        skip = !(s_.round == 1 && w_kind(S.i16(cur, sf::weapon_base)) == 1);
    }
    s_.move_c2 = 0;
    int tx = 0;
    int ty = 0;
    if (S.u8(cur, 0x3F) == 1) {
        tx = stacks().i16(target, mf::x) / 20;
        ty = stacks().i16(target, mf::y) / 20;
    } else {
        tx = S.u8(target, sf::grid_x);
        ty = S.u8(target, sf::grid_y);
    }
    if (!skip) {
        const int d = Combat::grid_distance(S.u8(cur, sf::grid_x), S.u8(cur, sf::grid_y), tx, ty);
        const int want = want_range(S.u8(cur, sf::defence_range));
        if (want < 0) {
            unsupported("a role outside 0..2 (the original leaves a register undefined)");
            return 0;
        }
        int best = s16(d - want);
        if (best > 0) {
            // the legal cells whose range to the target minus the wanted range is the smallest non-negative value
            const int want_ship = want_range(S.u8(ship, sf::defence_range));
            if (want_ship < 0) {
                unsupported("a role outside 0..2 (the original leaves a register undefined)");
                return 0;
            }
            std::vector<std::pair<int, int>> cells;
            for (int x = 0; x < kTacticalGridW; ++x) {
                for (int y = 0; y < kTacticalGridH; ++y) {
                    if (grid(x, y) != kGridLegal) {
                        continue;
                    }
                    const int dd = s16(Combat::grid_distance(x, y, tx, ty) - want_ship);
                    if (dd < 0) {
                        continue;
                    }
                    if (dd < best) {
                        cells.assign(1, {x, y});
                        best = dd;
                    } else if (dd == best && cells.size() < 20) {
                        cells.emplace_back(x, y);
                    }
                }
            }
            if (!cells.empty()) {
                const int k = rnd(static_cast<int>(cells.size())) - 1;
                const auto [x, y] = cells[static_cast<std::size_t>(k)];
                const int used = s16(move_ship(cur, x, y));
                if (used > 0) {
                    moved = 1;
                    S.w16(cur, sf::moves_left, S.i16(cur, sf::moves_left) - used);
                }
            }
        }
    }
    turn_to_face(cur, tx, ty);
    s_.move_c2 = 0;
    OPENMOO2_LOG_TRACE("sim", "ai move: ship {} towards {},{} (target {}), mode {}, moved {}", cur, tx, ty, target,
                       mode, moved);
    return moved;
}

// ---- the computer player's ship turn (0x29837) ---------------------------------------------------------------------
// The computer player's turn of the current ship: retreat, then move and fire as long as it gets on, board, and
// perhaps blow itself up.
void TacticalBattle::ai_ship_turn() {
    RecordTable& S = ships();
    const int cur = s_.current;
    if (c_.in_stasis(cur)) {
        return;
    }
    if (completely_on_screen(cur) == 0) {
        snap_view(S.u8(cur, sf::grid_x), S.u8(cur, sf::grid_y));
        tell_drawn();
    }
    const int owner = S.u8(cur, sf::owner);
    const int mode = mode_of(owner);
    OPENMOO2_LOG_DEBUG("sim", "ai turn: ship {} of side {}, mode {}", cur, owner, mode);
    // A ship without ammunition asks in the original whether the computer player has another colony, also when it is a
    // person's; with opt.combat.auto_may_retreat his own colonies count, as in a hopeless battle (#1244).
    const bool empire = !layout_of(s_.combat.players).special(owner);  // monsters have no player record
    const bool own_colonies = options_.auto_may_retreat && empire && s_.combat.players.u8(owner, pf::control) == 0x64;
    const bool may_leave = empire && (own_colonies ? may_give_up(owner) : s_.ai_retreat == 1);
    if ((out_of_ammo(cur) != 0 || mode == 0xFF) && (S.u8(cur, sf::drive) != 0 || c_.drifts(cur)) &&
        dissipator_present(owner) == 0 && may_leave && !held(cur)) {
        S.w8(cur, sf::retreating, 1);
        S.w8(cur, 0x47, 0xFF);
        OPENMOO2_LOG_DEBUG("sim", "ai turn: ship {} will retreat (mode {}, out of ammunition {})", cur, mode,
                           mode != 0xFF);
    }
    (void)stasis_count(owner);
    fill_grid(cur);
    int toggle = 0;
    // Move, then fire slot by slot; again while the ship still has move points and something happened.
    for (int guard = 0;; ++guard) {
        if (stopped()) {
            return;
        }
        if (guard > 10000) {
            unsupported("an endless ship turn");
            return;
        }
        int acted = 0;
        const int t = choose_target(cur);
        if (t == -1) {
            toggle = 0;
        } else {
            S.w8(cur, sf::defence_range, role(cur, t));
            OPENMOO2_LOG_DEBUG("sim", "ai turn: ship {} goes for ship {}, role {}", cur, t,
                               S.u8(cur, sf::defence_range));
            acted = ai_move(cur, t);
            if (acted != 0) {
                toggle = 0;
            } else {
                toggle = 1 - toggle;
                s_.step_word = 2;
            }
        }
        if (stopped()) {
            return;
        }
        // The fire loop: one slot at a time switched on, its target chosen; the computer boards when it can.
        if (S.u8(cur, sf::removed) == 0 && S.u8(cur, sf::departed) == 0) {
            for (int k = 0; k < 8; ++k) {
                S.w8(cur, slot_off(k, sf::w_state), 0xFF);
            }
            int prev = -1;
            int k = 0;
            for (int passes = 0;; ++passes) {
                if (passes > 10000) {  // the original never leaves the loop (a target that is dead but not removed)
                    unsupported("an endless fire loop of a ship turn");
                    return;
                }
                const int w = S.i16(cur, slot_off(k, sf::w_id));
                int tgt = -1;
                if ((w == 0xD && stacks_incoming(cur)) || ((w == 0x24 || w == 0xD) && !sphere_safe(cur, w)) ||
                    (w == 0x20 && s16(stasis_count(owner)) < 2)) {
                    tgt = -1;
                } else {
                    S.w8(cur, slot_off(k, sf::w_state), 1);
                    tgt = fire_target(cur, prev);
                    OPENMOO2_LOG_TRACE("sim", "ai turn: ship {} slot {}: fire target {} (stack {})", cur, k, tgt,
                                       S.u8(cur, 0x3F));
                    if (S.u8(cur, 0x3F) == 0) {
                        if (tgt != -1) {
                            prev = tgt;
                        }
                        const int bk = s16(board_kind(cur, tgt));
                        if (bk != 0) {
                            ai_board(cur, tgt, bk);
                            tgt = fire_target(cur, tgt);
                        }
                    }
                }
                if (stopped()) {
                    return;
                }
                if (tgt == -1) {
                    S.w8(cur, slot_off(k, sf::w_state), 0xFF);
                    ++k;
                } else if (S.u8(cur, 0x3F) == 1) {
                    acted = fire_ship(cur, S.u8(cur, sf::grid_x) * 20, S.u8(cur, sf::grid_y) * 20, tgt,
                                      stacks().i16(tgt, mf::x), stacks().i16(tgt, mf::y), 1);
                } else {
                    acted = fire_ship(cur, S.u8(cur, sf::grid_x) * 20, S.u8(cur, sf::grid_y) * 20, tgt,
                                      S.u8(tgt, sf::grid_x) * 20, S.u8(tgt, sf::grid_y) * 20, 0);
                    if (layout_of(s_.combat.players).is(kControlSide, S.u8(cur, sf::owner)) && !stopped()) {
                        monster_control(tgt);
                    }
                }
                tell_drawn();
                (void)stasis_count(owner);
                if (stopped()) {
                    return;
                }
                if (k >= 8 || c_.is_dead(cur) != 0) {
                    break;
                }
            }
            for (int j = 0; j < 8; ++j) {
                S.w8(cur, slot_off(j, sf::w_state), 1);
            }
        }
        if (!(S.i16(cur, sf::moves_left) > 0 && (s16(acted) != 0 || toggle != 0))) {
            break;
        }
    }
    // Boarding after the fire.
    if (c_.functional(cur) != 0) {
        for (int c = 0; c < count(); ++c) {
            const int bk = s16(board_kind(cur, c));
            if (bk != 0) {
                ai_board(cur, c, bk);
            }
        }
    }
    // Self-destruct: the drive is taken away for the death test, so that the ship dies.
    if ((self_destruct(cur) & 0xFF) != 0) {
        OPENMOO2_LOG_DEBUG("sim", "ai turn: ship {} blows itself up", cur);
        const int drive = S.u8(cur, sf::drive);
        S.w16(cur, sf::drive_hp, 0);
        S.w8(cur, sf::drive, 1);
        const int how = s16(c_.is_dead(cur));
        destroy_ship(cur, S.u8(cur, sf::grid_x) * 20, S.u8(cur, sf::grid_y) * 20, how);
        S.w8(cur, sf::drive, drive);
        set_turn_entry(s_.turn_ptr, -1);
    }
}

}  // namespace openmoo2::sim
