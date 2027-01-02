// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: auto-resolve battle, "Tactical Combat off" (docs/re/combat.md section 9): volleys, round loop, colony
// damage and the record loader. Follows original/tools/combat.py.
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/minefield.hpp"

namespace openmoo2::sim {

// A random enemy still alive; the planet (0) for the attacker when no ship is left; -1 none.
int Combat::q_target(int a) {
    const RecordTable& Q = s_.q;
    const int own = Q.u8(a, qf::owner);
    std::vector<int> alive;
    for (int j = 1; j < s_.count; ++j) {
        if (Q.u8(j, qf::owner) != own && Q.u8(j, qf::state) == 0) {
            alive.push_back(j);
        }
    }
    if (alive.empty()) {
        if (own == (s_.attacker_player & 0xFFFF) && s_.colony_slot != -1 && Q.u8(0, qf::state) == 0) {
            return 0;
        }
        return -1;
    }
    return alive[static_cast<std::size_t>(rnd(static_cast<int>(alive.size())) - 1)];
}

// The enemy with the most hit points left (for the planet's fighter garrison).
int Combat::q_target_strongest(int a) const {
    const RecordTable& Q = s_.q;
    const int own = Q.u8(a, qf::owner);
    int best = -1;
    int left = 0;
    for (int j = 1; j < s_.count; ++j) {
        const int rest = s16(Q.i16(j, qf::hit_points) - Q.i16(j, qf::damage));
        if (Q.u8(j, qf::owner) != own && Q.u8(j, qf::state) == 0 && left < rest) {
            best = j;
            left = rest;
        }
    }
    return best;
}

// One hit on record t after its shield; state 1 = destroyed in this round.
void Combat::q_damage(int t, int dmg) {
    RecordTable& Q = s_.q;
    dmg = s16(dmg);
    const int shield = Q.i16(t, qf::shield);
    if (shield == 7) {
        dmg = dmg / 4;
    } else {
        dmg = s16(dmg - rule_at(r_.shield_level.data(), r_.shield_level.size(), shield));
    }
    if (dmg < 0) {
        dmg = 0;
    }
    Q.w16(t, qf::damage, Q.i16(t, qf::damage) + dmg);
    if (Q.i16(t, qf::damage) > 30000) {
        Q.w16(t, qf::damage, 30000);
    }
    if (Q.i16(t, qf::hit_points) <= Q.i16(t, qf::damage)) {
        Q.w8(t, qf::state, 1);
    }
}

// 0x3868F with flag 1 (the automatic battle): every loaded record is hit with the chance of its hull class and takes
// rnd(201) + 74 points past its shields. A destroyed one is out (state 2) and no longer counted. Quirk: the defenders
// are counted afterwards as all records less the attackers left, so each ship lost here counts as a defender (#652).
bool Combat::q_minefield() {
    RecordTable& Q = s_.q;
    bool all = true;
    for (int i = 1; i < s16(s_.count); ++i) {
        const int chance = r_.net_chance[static_cast<std::size_t>(std::min<int>(Q.u8(i, qf::hull_class), 8))];
        if (rnd(100) > chance) {
            all = false;
            continue;
        }
        const int points = rnd(kMinefieldAutomatic.range()) + kMinefieldAutomatic.base();
        const int shield = Q.i16(i, qf::shield);
        Q.w16(i, qf::shield, 0);
        q_damage(i, points);
        Q.w16(i, qf::shield, shield);
        if (Q.u8(i, qf::state) == 1) {
            --s_.attacker_count;
            Q.w8(i, qf::state, 2);
        } else {
            all = false;
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "auto-resolve: minefield, {} of {} attackers left", s_.attacker_count, s_.count - 1);
    return all;
}

// All beam shots of record a, going on to a new target when one dies; returns the last target.
std::optional<int> Combat::q_beams(int a, int t) {
    RecordTable& Q = s_.q;
    const int w = Q.i16(a, qf::beam_weapon);
    int thr = s16(40 - s16(Q.i16(a, qf::beam_attack) - Q.i16(t, qf::beam_defence)));
    if (thr > 95) {
        thr = 95;
    }
    const int hull = Q.u8(a, qf::hull_class);
    int shots = s16(hull < 9 ? r_.hull[static_cast<std::size_t>(hull)][0] : 0);
    if (!(w > 0 && shots > 0)) {
        return std::nullopt;
    }
    std::int64_t lo = r_.weapon(w).dmin;
    std::int64_t hi = r_.weapon(w).dmax;
    if (Q.i16(a, qf::beam_bonus) > 0) {
        const int k = Q.i16(a, qf::beam_bonus) + 100;
        lo = tdiv(k * lo, 100);
        hi = tdiv(hi * k, 100);
    }
    for (;;) {
        if (s16(rnd(100)) >= thr) {
            const int d = rnd(static_cast<int>(hi - lo + 1));
            q_damage(t, kept16(r_.stop_sums, d + lo - 1));
            if (Q.u8(t, qf::state) == 1) {
                t = q_target(a);
            }
        }
        --shots;
        if (shots < 1) {
            return t;
        }
        if (s16(t) == -1) {
            return -1;
        }
    }
}

// The missiles of record a, against the target's missile defence and the empire's jammer bonus.
int Combat::q_missiles(int a, int t) {
    RecordTable& Q = s_.q;
    const int w = Q.i16(a, qf::missile_weapon);
    const int ev = Q.i16(t, qf::missile_defence);
    const int hull = Q.u8(a, qf::hull_class);
    int n = s16(hull < 9 ? r_.hull[static_cast<std::size_t>(hull)][1] : 0);
    if (!(w > 0 && n > 0)) {
        return r_.fix_damage_quirks ? t : n;
    }
    int dmg = s16(r_.weapon(w).dmax);
    if (Q.i16(a, qf::missile_bonus) > 0) {
        dmg = kept16(r_.stop_sums, tdiv((Q.i16(a, qf::missile_bonus) + 100) * dmg, 100));
    }
    int v = s16(ev - 70);
    const int owner = Q.u8(a, qf::owner);
    if (!layout_of(s_.players).special(owner)) {
        if (s_.players.u8(owner, pf::scanner_70) != 3) {
            v = s_.players.u8(owner, pf::scanner_40) == 3   ? s16(ev - 40)
                : s_.players.u8(owner, pf::scanner_20) == 3 ? s16(ev - 20)
                                                            : ev;
        }
    }
    for (;;) {
        int roll = rnd(100);
        if (s16(roll) > 95) {
            roll = 1000;
        }
        if (v <= s16(roll)) {
            q_damage(t, dmg);
            if (Q.i16(t, qf::hit_points) <= Q.i16(t, qf::damage)) {
                Q.w8(t, qf::state, 1);
                t = q_target(a);
            }
        }
        --n;
        if (n < 1) {
            return t;
        }
        if (s16(t) == -1) {
            return -1;
        }
    }
}

// The special weapon of record a.
int Combat::q_specials(int a, int t) {
    RecordTable& Q = s_.q;
    const int w = Q.i16(a, qf::special_weapon);
    const int hull = Q.u8(a, qf::hull_class);
    int n = s16(hull < 9 ? r_.hull[static_cast<std::size_t>(hull)][2] : 0);
    if (w == 0x25) {
        n = static_cast<int>((n + 1) / 2);
    } else if (w == 0x26) {
        n = static_cast<int>((n + 3) / 4);
    }
    if (!(w > 0 && s16(n) > 0)) {
        return r_.fix_damage_quirks ? t : n;
    }
    for (;;) {
        const std::int64_t lo = r_.weapon(w).dmin;
        const int d = rnd(static_cast<int>(r_.weapon(w).dmax - lo + 1));
        q_damage(t, kept16(r_.stop_sums, d + lo - 1));
        if (Q.u8(t, qf::state) == 1) {
            t = q_target(a);
        }
        --n;
        if (s16(n) < 1) {
            return t;
        }
        if (s16(t) == -1) {
            return -1;
        }
    }
}

// The bombs of record a on the colony.
void Combat::q_bombs(int a) {
    RecordTable& Q = s_.q;
    const int w = Q.i16(a, qf::bomb_weapon);
    const int hull = Q.u8(a, qf::hull_class);
    int n = hull < 9 ? r_.hull[static_cast<std::size_t>(hull)][3] : 0;
    if (w > 0 && s16(n) > 0) {
        const std::int64_t lo = r_.weapon(w).dmin;
        for (;;) {
            const int d = rnd(static_cast<int>(r_.weapon(w).dmax - lo + 1));
            q_damage(0, kept16(r_.stop_sums, d + lo - 1));
            if (Q.i16(0, qf::hit_points) <= Q.i16(0, qf::damage)) {
                Q.w8(0, qf::state, 1);
            }
            --n;
            if (s16(n) <= 0) {
                return;
            }
        }
    }
}

// The defender's net weapon: four hits of weapon 38.
void Combat::q_special38(int i) {
    for (int k = 0; k < 4; ++k) {
        q_damage(i, r_.weapon(38).dmax);
    }
}

// Damage on the planet in steps of 40 costs one defence building each.
void Combat::q_colony_damage() {
    RecordTable& Q = s_.q;
    int step = 40;
    if (Q.u8(0, qf::state) <= 1 && tdiv(Q.i16(0, qf::damage), 40) > 0 && s16(s_.colony_slot) != -1) {
        static constexpr int kBits[4][2] = {{4, 0x2A}, {1, 0x1A}, {2, 0x1B}, {8, 0x2F}};
        for (const auto& bk : kBits) {
            if (tdiv(Q.i16(0, qf::damage), 40) > 0 && (s_.colony_flags & bk[0]) != 0) {
                s_.colony_flags ^= bk[0];
                step = s16(hooks.remove_building(s_.colony_slot, bk[1]));
                if (bk[0] == 2) {
                    Q.w16(0, qf::missile_defence, Q.i16(0, qf::missile_defence) - 10);
                }
                Q.w16(0, qf::damage, Q.i16(0, qf::damage) - step);
            }
        }
        Q.w16(0, qf::damage, tmod(Q.i16(0, qf::damage), step));
        if (s_.colony_flags == 0 && Q.u8(0, qf::state) == 0) {
            Q.w8(0, qf::state, 1);
        }
    }
}

// The rounds of the auto-resolve: every record fires, then the dead leave. Attackers minus defenders left, -1
// after 50 rounds.
int Combat::q_rounds(int strongest_damage) {
    RecordTable& Q = s_.q;
    s_.defender_count = s16(s_.count - s_.attacker_count);
    if (s_.colony_flags == 0) {
        s_.defender_count = s16(s_.defender_count - 1);
    }
    if (r_.fix_minefield_winner) {  // attackers the mines sank are no defenders
        for (int i = 1; i < s16(s_.count); ++i) {
            if (Q.u8(i, qf::state) == 2 && Q.u8(i, qf::owner) == (s_.attacker_player & 0xFFFF)) {
                s_.defender_count = s16(s_.defender_count - 1);
            }
        }
    }
    while (s_.attacker_count > 0 && s_.defender_count > 0 && s_.turn < 50) {
        s_.turn = s16(s_.turn + 1);
        int i = 0;
        OPENMOO2_LOG_TRACE("sim", "auto-resolve round {}: {} attackers, {} defenders", s_.turn, s_.attacker_count,
                           s_.defender_count);
        while (i < s_.count) {
            if (Q.u8(i, qf::state) != 2) {
                int t = s16(q_target(i));
                if (t != -1) {
                    if (i == 0 && (s_.colony_flags & 4) != 0) {
                        const int s = s16(q_target_strongest(i));
                        // No enemy with hit points left (every one came with more damage than this battle gives it
                        // hit points): the original damages the record before the table, so the hits are lost.
                        const int hit = s == -1 && r_.fix_out_of_range_shot ? t : s;
                        for (int k = 0; k < 4 && hit != -1; ++k) {
                            q_damage(hit, strongest_damage);
                        }
                        t = s16(q_target(0));
                    }
                    // The planet's defences fire first: four hits on the strongest enemy.
                    // The original throws the target away that a volley ends with: the next one starts at the first.
                    const auto next = [&](int target) { t = r_.fix_damage_quirks ? s16(target) : t; };
                    if (t != -1 && (s_.turn < 4 || Q.u8(i, qf::hull_class) > 5 || i == 0)) {
                        if (layout_of(s_.players).is(SpecialOwner::invaders, Q.u8(i, qf::owner))) {
                            next(q_beams(i, t).value_or(t));
                        } else {
                            next(q_missiles(i, t));
                        }
                    }
                    if (t != -1 && (s_.turn > 2 || i == 0)) {
                        next(q_specials(i, t));
                    }
                    if (t != -1 && (s_.turn > 2 || i == 0)) {
                        (void)q_beams(i, t);
                    }
                    if (s_.turn > 3 && Q.u8(i, qf::owner) == (s_.attacker_player & 0xFFFF) && Q.u8(0, qf::state) == 0 &&
                        s16(s_.colony_slot) != -1) {
                        q_bombs(i);
                    }
                }
            }
            ++i;
        }
        q_colony_damage();
        for (int j = 0; j < s_.count; ++j) {
            if (Q.u8(j, qf::state) == 1) {
                Q.w8(j, qf::state, 2);
                if (Q.u8(j, qf::owner) == (s_.attacker_player & 0xFFFF)) {
                    s_.attacker_count = s16(s_.attacker_count - 1);
                } else {
                    s_.defender_count = s16(s_.defender_count - 1);
                }
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "auto-resolve ends after round {}: {} attackers, {} defenders left", s_.turn,
                       s_.attacker_count, s_.defender_count);
    if (s_.turn < 50) {
        return s16(s_.attacker_count - s_.defender_count);
    }
    return s_.defender_count <= 0 ? 0 : -1;
}

// ---- the loader (0x42371, 0x416cf) ---------------------------------------------------------------------------------
// The planet's hit points: population, pop counters and buildings, 40 each.
int Combat::colony_hit_points() {
    const RecordTable& T = s_.colony_tab;
    const int c = s16(s_.colony_slot);
    int n = (T.u8(c, 0xA) + T.i16(c, 0x130) + T.i16(c, 0x132)) & 0xFFFF;
    for (int k = 0; k < 0x31; ++k) {
        if (T.u8(c, 0x136 + k) != 0 && k != 8 && k != 0x28 && k != 0x29) {
            n = (n + 1) & 0xFFFF;
        }
    }
    return s16(n) * 0x28;  // only the low 16 bits are defined (the upper half is the caller's register)
}

// The extra star's defence from the rule tables: ships by hull class and the fortress.
void Combat::q_load_home(const std::array<int, 9>& ships) {
    const int side = layout_of(s_.players).code(SpecialOwner::invaders);
    constexpr int kFortress = 8;  // hull class of the fortress record
    const int arm = s16(rule_at(r_.armour_bonus.data(), r_.armour_bonus.size(), hooks.best_armour(side)));
    int records = s_.count + 1;  // with the fortress
    for (int hull = 0; hull < 5; ++hull) {
        records += ships[static_cast<std::size_t>(hull)];
    }
    s_.q.grow(records);
    const auto load = [&](int hull) {
        RecordTable& Q = s_.q;
        const auto& h = r_.hull[static_cast<std::size_t>(hull)];
        const bool fortress = hull == kFortress;
        const int slot = s16(s_.count);
        Q.w8(slot, qf::owner, side);
        Q.w8(slot, qf::hull_class, hull);
        Q.w16(slot, qf::ship, -1);
        Q.w16(slot, qf::aux, -1);
        Q.w8(slot, qf::state, 0);
        Q.w16(slot, qf::leader, fortress ? 0 : -1);  // the fortress keeps the cleared word
        Q.w16(slot, qf::shield, fortress ? 7 : hooks.best_shield(side));
        Q.w16(slot, qf::missile_weapon, hooks.best_missile(side));
        Q.w16(slot, qf::beam_weapon, hooks.best_beam(side));
        Q.w16(slot, qf::bomb_weapon, fortress ? 0 : hooks.best_bomb(side));
        Q.w16(slot, qf::special_weapon, fortress ? 0 : hooks.hull_special(side, hull));
        Q.w16(slot, qf::missile_defence, 0);
        Q.w16(slot, qf::beam_defence, kept16(r_.stop_sums, h[4] + (fortress ? 45 : 95)));
        Q.w16(slot, qf::beam_attack, kept16(r_.stop_sums, hooks.best_beam_attack(side) + 45));
        Q.w16(slot, qf::beam_bonus, 105);
        Q.w16(slot, qf::missile_bonus, 0);
        Q.w16(slot, qf::hit_points, kept16(r_.stop_sums, tdiv(static_cast<std::int64_t>(arm + 100) * h[5], 100)));
        Q.w16(slot, qf::damage, 0);
        s_.count = s16(s_.count + 1);
    };
    for (int hull = 0; hull < 5; ++hull) {
        for (int k = 0; k < ships[static_cast<std::size_t>(hull)]; ++k) {
            load(hull);
        }
    }
    load(kFortress);
    OPENMOO2_LOG_TRACE("sim", "auto-resolve: {} records of the extra star's defence loaded", s_.count - 1);
}

// The records of one side from its ships (n = 0: only the planet record), with the technology of its empire.
void Combat::q_load_side(const std::vector<int>& ships, int n, int bonus_a, int bonus_b, int stack1) {
    const EmpireLayout& lay = layout_of(s_.players);
    RecordTable& Q = s_.q;
    const RecordTable& T = s_.ship_tab;
    const RecordTable& CT = s_.colony_tab;
    // The original has 500 places and writes behind them; the planet, a base and the ships at home come on top of the
    // game's ships. A record without a place would read as a living ship of empire 0.
    Q.grow(s_.count + n + 1);  // with the base
    const int b0 = n == 0 ? CT.u8(s16(s_.colony_slot), 0) : T.u8(ships.at(0), 0x63);
    const int p = s8(b0);
    int att_a = 0, att_b = 0, att_c = 0, att_d = 0, att_e = 0;
    const int best_missile = hooks.best_missile(p), best_beam = hooks.best_beam(p), best_bomb = hooks.best_bomb(p);
    const int shield = hooks.best_shield(p);
    const int comp_att = hooks.best_beam_attack(p);
    int def_base = (hooks.best_drive(p) - 1) * r_.speed_bonus[0] * 5;
    if (!lay.special(p)) {
        if (p < 0) {  // reads the record before the player table (quirk)
            fault();
            return;
        }
        def_base += s_.players.i8(p, pf::race_defence);
    }
    const int arm = s16(rule_at(r_.armour_bonus.data(), r_.armour_bonus.size(), hooks.best_armour(p)));
    for (int k = 0; k < s16(n); ++k) {
        const int idx = s16(ships.at(static_cast<std::size_t>(k)));
        if (T.u8(idx, 0x11) != 0) {
            continue;
        }
        const int hull = T.u8(idx, 0x10);
        const int special = hooks.hull_special(p, hull);
        hooks.ship_prepare(idx);
        const int slot = s16(s_.count);
        Q.w8(slot, qf::state, 0);
        Q.w16(slot, qf::aux, -1);
        Q.w8(slot, qf::owner, T.u8(idx, 0x63));
        Q.w16(slot, qf::beam_weapon, best_beam);
        Q.w16(slot, qf::ship, idx);
        Q.w8(slot, qf::hull_class, hull);
        Q.w16(slot, qf::missile_weapon, best_missile);
        Q.w16(slot, qf::bomb_weapon, best_bomb);
        Q.w16(slot, qf::special_weapon, special);
        Q.w16(slot, qf::shield, shield);
        const int hull_hp = hull < 9 ? r_.hull[static_cast<std::size_t>(hull)][5] : 0;
        Q.w16(slot, qf::hit_points,
              !lay.from_monsters(Q.u8(slot, qf::owner))
                  ? kept16(r_.stop_sums, tdiv(static_cast<std::int64_t>(arm + 100) * hull_hp, 100))
                  : hull_hp);
        Q.w16(slot, qf::missile_defence, 0);
        Q.w16(slot, qf::beam_bonus, 0);
        Q.w16(slot, qf::missile_bonus, 0);
        Q.w16(slot, qf::beam_attack, comp_att);
        Q.w16(slot, qf::beam_defence,
              kept16(r_.stop_sums, (hull < 9 ? r_.hull[static_cast<std::size_t>(hull)][4] : 0) + def_base));
        // Bonuses of the ship's specials by their kind (only the best of each counts).
        for (int c = 0; c < 0x27; ++c) {
            if (((T.u8(idx, 0x17 + (c >> 3)) >> (c & 7)) & 1) != 0 &&
                ((T.u8(idx, 0x76 + (c >> 3)) >> (c & 7)) & 1) == 0) {
                const int kind = r_.component[static_cast<std::size_t>(c)][0];
                const int val = r_.component[static_cast<std::size_t>(c)][1];
                switch (kind) {
                    case 1:
                        att_a = std::max(att_a, val);
                        break;
                    case 2:
                        att_b = std::max(att_b, val);
                        break;
                    case 3:
                        att_c = std::max(att_c, val);
                        break;
                    case 4:
                        att_e = std::max(att_e, val);
                        break;
                    case 5:
                        att_d = std::max(att_d, val);
                        break;
                    case 6:
                        att_c = std::max(att_c, val);
                        att_e = std::max(att_e, val);
                        break;
                    case 7:
                        att_d = std::max(att_d, val);
                        att_b = std::max(att_b, val);
                        break;
                    default:
                        break;
                }
            }
        }
        Q.w16(slot, qf::beam_defence, kept16(r_.stop_sums, Q.i16(slot, qf::beam_defence) + att_c + bonus_a));
        Q.w16(slot, qf::missile_bonus, kept16(r_.stop_sums, Q.i16(slot, qf::missile_bonus) + att_d + bonus_b));
        Q.w16(slot, qf::beam_attack, kept16(r_.stop_sums, Q.i16(slot, qf::beam_attack) + att_a + stack1));
        Q.w16(slot, qf::beam_bonus, kept16(r_.stop_sums, Q.i16(slot, qf::beam_bonus) + att_b + bonus_b));
        Q.w16(slot, qf::missile_defence, kept16(r_.stop_sums, Q.i16(slot, qf::missile_defence) + att_e));
        Q.w16(slot, qf::leader, T.i16(idx, 0x74));
        Q.w16(slot, qf::damage, T.i16(idx, 0x7D));
        s_.count = s16(s_.count + 1);
    }
    OPENMOO2_LOG_TRACE("sim", "auto-resolve: {} ships of side {} loaded, {} records", n, p, s_.count);
    // the colony record (slot 0)
    const int base_special = hooks.hull_special(p, 5);
    Q.w8(0, qf::hull_class, 4);
    Q.w16(0, qf::ship, -1);
    Q.w16(0, qf::aux, -1);
    Q.w16(0, qf::damage, 0);
    Q.w16(0, qf::hit_points, 0);
    Q.w16(0, qf::missile_weapon, 0);
    Q.w16(0, qf::beam_weapon, 0);
    Q.w16(0, qf::bomb_weapon, 0);
    Q.w16(0, qf::special_weapon, 0);
    Q.w16(0, qf::missile_defence, 0);
    Q.w16(0, qf::beam_defence, 0);
    const int slot = s16(s_.colony_slot);
    if (slot == -1 || p != s16(s_.defender_player)) {
        Q.w8(0, qf::state, 2);
        return;
    }
    Q.w8(0, qf::owner, CT.u8(slot, 0));
    Q.w16(0, qf::hit_points, s16(colony_hit_points()));
    Q.w16(0, qf::ship, -1);
    static constexpr int kDefence[3][2] = {{0x152, 10}, {0x14D, 30}, {0x14E, 20}};
    for (const auto& d : kDefence) {
        if (CT.u8(slot, d[0]) != 0) {
            Q.w16(0, qf::beam_defence, s16(Q.i16(0, qf::beam_defence) * d[1]));
            Q.w16(0, qf::missile_defence, s16(Q.i16(0, qf::missile_defence) + d[1]));
        }
    }
    Q.w16(0, qf::missile_weapon, 0);
    if (CT.u8(slot, 0x150) != 0) {
        s_.colony_flags = (s_.colony_flags + 1) & 0xFF;
        Q.w16(0, qf::missile_weapon, best_missile);
    }
    if (CT.u8(slot, 0x165) != 0) {
        s_.colony_flags = (s_.colony_flags + 8) & 0xFF;
        Q.w16(0, qf::special_weapon, base_special);
    }
    if (CT.u8(slot, 0x151) != 0) {
        s_.colony_flags = (s_.colony_flags + 2) & 0xFF;
        Q.w16(0, qf::beam_weapon, best_beam);
    }
    if (CT.u8(slot, 0x160) != 0) {
        s_.colony_flags = (s_.colony_flags + 4) & 0xFF;
    }
    Q.w8(0, qf::state, s_.colony_flags > 0 ? 0 : 2);
    const int cnt = s16(s_.count);
    static constexpr int kBase[3][2] = {{0x15E, 6}, {0x13E, 7}, {0x15F, 8}};
    for (const auto& bse : kBase) {
        if (CT.u8(slot, bse[0]) != 0) {
            const int hull = bse[1];
            Q.w16(cnt, qf::ship, -1);
            Q.w16(cnt, qf::aux, -1);
            Q.w8(cnt, qf::hull_class, hull);
            Q.w8(cnt, qf::state, 0);
            Q.w8(cnt, qf::owner, CT.u8(slot, 0));
            Q.w16(cnt, qf::beam_weapon, best_beam);
            Q.w16(cnt, qf::special_weapon, base_special);
            Q.w16(cnt, qf::missile_weapon, best_missile);
            Q.w16(cnt, qf::bomb_weapon, best_bomb);
            Q.w16(cnt, qf::shield, shield);
            Q.w16(cnt, qf::hit_points,
                  kept16(r_.stop_sums,
                         tdiv(static_cast<std::int64_t>(arm + 100) * r_.hull[static_cast<std::size_t>(hull)][5], 100)));
            Q.w16(cnt, qf::missile_defence, 0);
            Q.w16(cnt, qf::damage, 0);
            Q.w16(cnt, qf::beam_defence, r_.hull[static_cast<std::size_t>(hull)][4]);
            Q.w16(cnt, qf::beam_attack, comp_att);
            s_.count = s16(s_.count + 1);
            break;
        }
    }
}

// ---- leaders' fleet bonuses (0x40034 with 0x35f4d, 0x3607a)
// ----------------------------------------------------------
// The officer's bonus for missiles and bombs (5 or 7.5 percent per level).
int Combat::leader_skill_b(int officer) const {
    const int bits = s_.leaders.u8(officer, lf::skills_b);
    if ((bits & 4) != 0) {
        return s16((hooks.officer_level(officer) + 1) * 5);
    }
    if ((bits & 8) != 0) {
        return s16(((s16(hooks.officer_level(officer)) + 1) * 15) / 2);
    }
    return 0;
}

// The engineer's skill (2 or 3 percent per level).
int Combat::leader_engineer(int officer) const {
    const int bits = s_.leaders.u8(officer, lf::skills_a);
    if ((bits & 1) != 0) {
        return s16((hooks.officer_level(officer) + 1) * 2);
    }
    if ((bits & 2) != 0) {
        return s16((hooks.officer_level(officer) + 1) * 3);
    }
    return 0;
}

// The best skill of each of the five kinds among the fleet's officers.
void Combat::leader_combat_bonuses(const std::vector<int>& fleet, int n, std::array<int, 5>& best) const {
    for (int k = 0; k < s16(n); ++k) {
        const int leader = s_.ship_tab.i16(fleet.at(static_cast<std::size_t>(k)), 0x74);
        if (leader == -1 || s_.leaders.u8(leader, lf::unavailable) != 0) {
            continue;
        }
        const std::array<int, 5> got = {leader_skill(leader, 0), leader_skill_b(leader), leader_engineer(leader),
                                        leader_skill(leader, 1), leader_skill(leader, 2)};
        for (std::size_t j = 0; j < 5; ++j) {
            if (best[j] < got[j]) {
                best[j] = got[j];
            }
        }
    }
}

}  // namespace openmoo2::sim
