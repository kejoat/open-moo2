// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: boarding and raids (docs/re/combat.md section 7c). Follows original/tools/combat.py.
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ground.hpp"

namespace openmoo2::sim {

// Best boarding bonus of the side's officers, from one of two skills.
int Combat::fleet_leader_bonus(int owner, bool commando) const {
    int best = 0;
    for (int j = 0; j < s_.count; ++j) {
        const RecordTable& S = s_.ships;
        if (S.u8(j, sf::owner) == (owner & 0xFFFF) && S.u8(j, sf::departed) == 0 && S.u8(j, sf::removed) == 0 &&
            S.i16(j, sf::leader) >= 0) {
            const int leader = S.i16(j, sf::leader);
            const int bits = s_.leaders.u8(leader, commando ? lf::skills_c : lf::skills_b);
            const int lo = commando ? 4 : 0x10;
            const int hi = commando ? 8 : 0x20;
            int v = 0;
            if ((bits & lo) != 0) {
                v = (hooks.officer_level(leader) + 1) * 2;
            } else if ((bits & hi) != 0) {
                v = (hooks.officer_level(leader) + 1) * 3;
            }
            if (s16(best) < s16(v)) {
                best = v;
            }
        }
    }
    return s16(best);
}

// Crew experience bonus in boarding.
int Combat::crew_boarding_bonus(int i) const {
    const int level = s_.ships.u8(i, sf::crew_level);
    return level < 5 ? r_.crew[static_cast<std::size_t>(level)][3] : 0;
}

// The owner is a human player.
bool Combat::human_slot(int owner) const {
    return !layout_of(s_.players).special(owner) && s_.players.u8(owner, pf::control) == 0x64;
}

// Whether the boarding message waits for the player (a human side not on auto).
bool Combat::boarding_box_waits(int owner_a, int owner_t) const {
    const auto [attacker, defender, current] = hooks.auto_words();
    const int auto_t = owner_t == s_.attacker_player ? attacker : defender;
    return (auto_t == 0 && human_slot(owner_t)) || (current == 0 && human_slot(owner_a));
}

// All hits of a raid.
int RaidReport::hits() const noexcept {
    int n = drive + shield + computer;
    for (std::size_t k = 0; k < weapons.size(); ++k) {
        n += weapons[k].hits + specials[k].hits;
    }
    return n;
}

// Boarding to capture: n marines against the ship's crew, round by round until one side is gone.
void Combat::resolve_capture(int a, int t, int n, int x, int y, int side) {
    RecordTable& S = s_.ships;
    const int owner_a = side >= 0 ? side : S.u8(a, sf::owner);
    const int owner_t = S.u8(t, sf::owner);
    if (owner_a == owner_t) {
        return;
    }
    const int marines = S.u8(t, sf::marines);
    n = s16(n);
    const int crew_a = r_.fix_capture_crew ? crew_boarding_bonus(a) : 0;  // as in a raid
    const int crew_t = r_.fix_capture_crew ? crew_boarding_bonus(t) : 0;
    const int bonus_a = s16(fleet_leader_bonus(owner_a, true) + crew_a);
    const int bonus_t = s16(fleet_leader_bonus(owner_t, true) + fleet_leader_bonus(owner_t, false) +
                            has_special(t, sp::security) * 0x14 + crew_t);
    auto [sa, sb] =
        ground::board_setup(r_, s_.players, s_.ground_level, owner_a, n, bonus_a, owner_t, marines, bonus_t);
    int count_a = n;
    int count_b = marines;
    while (count_a > 0 && count_b > 0) {
        ground::fight_round(s_.rng, sa, sb);
        if (s8(sa[0x19]) > -1) {
            count_a = s16(count_a - 1);
        }
        if (s8(sb[0x19]) > -1) {
            count_b = s16(count_b - 1);
        }
    }
    const int flag = boarding_box_waits(owner_a, owner_t) ? 0 : 1;
    BoardingReport report;
    report.ship = a;
    report.target = t;
    report.side = owner_t;
    report.start_a = n;
    report.start_b = marines;
    report.left_a = count_a;
    report.left_b = count_b;
    report.wait = flag == 0;
    // The numbers shown are the class 1 strengths, less the difficulty offset (troop byte 0xf) of a computer side; with
    // fix.ui.troop_numbers the whole strength, as after a raid.
    const auto shown = [this](const ground::Block& b, int owner) {
        const int strength = s16(static_cast<int>(b[4]) | static_cast<int>(b[5]) << 8);
        return !r_.fix_troop_numbers &&
                       (layout_of(s_.players).special(owner) || s_.players.u8(owner, pf::control) != 0x64)
                   ? s16(strength - s8(b[0x33]))
                   : strength;
    };
    report.bonus_a = shown(sa, owner_a);
    report.bonus_b = shown(sb, owner_t);
    if (count_a > 0) {
        count_a = s16(count_a - count_b);
        S.w8(t, sf::marines, count_a);
        hooks.take_ship(t, x, y, flag);
        report.result = S.u8(t, sf::removed) == 0 ? 1 : 2;
    } else {
        S.w8(t, sf::marines, count_b);
    }
    OPENMOO2_LOG_DEBUG(
        "sim",
        "boarding: ship {} ({} marines, bonus {}) against ship {} ({} marines, bonus {}): {} and {} left, result {}", a,
        n, bonus_a, t, marines, bonus_t, report.left_a, report.left_b, report.result);
    hooks.boarding_report(report);
    hooks.screen_rebuild();  // after the message
}

// The internal system a raider hits; smaller systems are picked more often.
std::pair<int, int> Combat::select_raid_internal(int i) {
    const RecordTable& S = s_.ships;
    (void)rnd(100);  // one roll is drawn and thrown away
    const int space = s16(internal_space(i));
    std::array<int, 19> w{};
    w[0] = static_cast<int>(S.i16(i, sf::drive_hp) / 2);
    w[1] = S.i16(i, sf::computer_hp);
    for (int k = 0; k < 8; ++k) {
        w[static_cast<std::size_t>(2 + k)] = S.i16(i, sf::weapon_hp + 2 * k);
        w[static_cast<std::size_t>(10 + k)] = S.i16(i, sf::special_hp + 2 * k);
    }
    w[18] = S.i16(i, sf::shield_hp);
    std::array<int, 19> out{};
    for (std::size_t k = 0; k < w.size(); ++k) {
        int v = w[k] & 0xFFFF;
        if (v != 0) {
            if (space == 0) {
                fault();
                return {-1, 0};
            }
            v = static_cast<int>((100 - tdiv(static_cast<std::int64_t>(v) * 100, space)) & 0xFFFF);
            if (v == 0 && r_.fix_raid_last_system) {
                v = 1;  // the only part left can be hit as well
            }
        }
        out[k] = v;
    }
    const int c = s16(weighted_choice(out));
    if (c == 0) {
        return {5, 0};
    }
    if (c == 1) {
        return {8, 0};
    }
    if (c >= 2 && c <= 9) {
        return {3, c - 2};
    }
    if (c >= 10 && c <= 17) {
        return {9, c - 10};
    }
    if (c == 0x12) {
        return {2, 0};
    }
    return {-1, 0};
}

// Raid (boarding without capture): each raider may wreck systems, kill a marine or die; returns those left.
int Combat::resolve_raid(int a, int t, int n) {
    RecordTable& S = s_.ships;
    const int owner_a = S.u8(a, sf::owner);
    const int owner_t = S.u8(t, sf::owner);
    if (owner_a == owner_t) {
        return n;
    }
    int marines = S.u8(t, sf::marines);
    int raiders = n;
    const int bonus_a =
        static_cast<int>(within16(r_.stop_sums, fleet_leader_bonus(owner_a, true) + crew_boarding_bonus(a)) & 0xFFFF);
    const int bonus_t =
        static_cast<int>(within16(r_.stop_sums, fleet_leader_bonus(owner_t, true) + fleet_leader_bonus(owner_t, false) +
                                                    has_special(t, sp::security) * 0x14 + crew_boarding_bonus(t)) &
                         0xFFFF);
    auto [sa, sb] = ground::board_setup(r_, s_.players, s_.ground_level, owner_a, s16(n), s16(bonus_a), owner_t,
                                        marines, s16(bonus_t));
    const int strength_a = ground::word(sa, 4);
    const int strength_b = ground::word(sb, 4);
    hooks.raid_begins(a, t);
    RaidReport report;
    report.ship = a;
    report.target = t;
    // Both signed (0x375CB, 0x3763D): a green crew of a weak race is below zero.
    report.bonus_b = s16(strength_b);
    if (r_.fix_troop_numbers) {
        report.bonus_a = s16(strength_a);
    }
    for (int k = 0; k < s16(n); ++k) {
        int dmg = 0x32;
        const int roll_a = rnd(100);  // the raider's roll first, then the defence's
        const int roll_b = rnd(100);
        const int diff = s16(strength_a + roll_a - (roll_b + strength_b));
        if (diff > 0x14) {
            for (int pick = 0; pick < 2; ++pick) {
                const auto [kind, slot] = select_raid_internal(t);
                if (kind != -1) {
                    switch (kind) {
                        case 5:
                            ++report.drive;
                            break;
                        case 2:
                            ++report.shield;
                            break;
                        case 8:
                            ++report.computer;
                            break;
                        case 3:
                            ++report.weapons[static_cast<std::size_t>(slot)].hits;
                            break;
                        case 9:
                            ++report.specials[static_cast<std::size_t>(slot)].hits;
                            break;
                        default:
                            break;
                    }
                    dmg = internal_damage(t, dmg, kind, slot, 0);
                }
            }
        }
        if (diff > 0x32 && s16(marines) > 0) {
            --marines;
        }
        if (diff < -0x32) {
            --raiders;
        }
    }
    if (report.hits() > 0) {
        const int dead = is_dead(t);
        if (s16(dead) > 0) {
            hooks.destroy_ship(t, dead);
        }
    }
    // What the ship has left, for the report.
    report.shield_gone = S.i16(t, sf::shield_hp) < 1;
    report.computer_gone = S.i16(t, sf::computer_hp) < 1;
    for (int k = 0; k < 8; ++k) {
        report.weapons[static_cast<std::size_t>(k)].id = S.i16(t, sf::weapon(k, sf::w_id));
    }
    for (int id = 0, k = 0; id < 0x27 && k < 8; ++id) {
        if (bit(S, t, sf::specials, id) && !without_points(t, id)) {  // counted as internal_part counts (#1991)
            report.specials[static_cast<std::size_t>(k++)].id = id;
        }
    }
    report.lost_a = n - raiders;
    report.lost_b = S.u8(t, sf::marines) - marines;
    report.wait = boarding_box_waits(owner_a, owner_t);
    OPENMOO2_LOG_DEBUG("sim", "raid: ship {} on ship {}: {} raiders, {} lost, {} marines lost, {} hits", a, t, n,
                       report.lost_a, report.lost_b, report.hits());
    hooks.raid_report(report);
    S.w8(t, sf::marines, marines);
    hooks.screen_rebuild();  // after the message
    return raiders;
}

}  // namespace openmoo2::sim
