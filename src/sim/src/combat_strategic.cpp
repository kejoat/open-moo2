// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: the auto-resolve battle as a whole, 0x40148 (docs/re/combat.md section 7f). Follows original/tools/combat.py;
// everything outside the round loop is a hook (StrategicHooks).
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

// Auto-resolves a battle: loads both sides, runs the rounds, writes damage, losses, officers and relations back.
// Returns above 0 when the attacker won, below 0 when the defender did.
int Combat::strategic_combat(const std::vector<int>& fa, int na, const std::vector<int>& fd, int nd, int star,
                             int colony, int arg3, int arg4) {
    const EmpireLayout& lay = layout_of(s_.players);
    RecordTable& SB = s_.ship_tab;
    RecordTable& Q = s_.q;
    std::array<int, kMostSides> cnt{};
    std::vector<int> pending;
    std::int64_t losses = 0;
    int result = 0;
    int artemis = 0;
    int saved_flags = 0;
    const auto counter = [this, &cnt, &lay](int owner) -> int& {
        const int place = lay.side_place(owner);  // with 13 empires the other sides have higher numbers (#3013)
        if (place < 0 || place >= static_cast<int>(cnt.size())) {
            fault();
            static int dummy = 0;
            dummy = 0;
            return dummy;
        }
        return cnt[static_cast<std::size_t>(place)];
    };
    s_.colony_slot = s16(colony);
    s_.turn = 0;
    std::fill(Q.bytes().begin(), Q.bytes().end(), std::uint8_t{0});  // 0x127776 clears the block of the records first
    s_.attacker_player = SB.i8(fa.at(0), 0x63);
    if (s16(star) == s_.num_stars) {
        s_.defender_player = layout_of(s_.players).code(SpecialOwner::invaders);
    } else if (nd == 0) {
        s_.defender_player = s_.colony_tab.i8(s_.colony_slot, 0);
    } else {
        s_.defender_player = SB.i8(fd.at(0), 0x63);
    }
    // What a raid of the story does is no matter of the game's own monster events (#2928). Asked before ships are lost.
    const bool own_attackers = some_not_raiding(SB, fa), own_defenders = some_not_raiding(SB, fd);
    // fix.events.monster_news: a wandering monster beaten by a side that is no empire is told as gone (#2115).
    const auto roams = [&SB, &lay](int side, const std::vector<int>& fleet) {
        return lay.from_monsters(side) && !fleet.empty() && SB.u8(fleet.at(0), 0x13) != 0;
    };
    const auto tell_gone = [this, &roams, &lay](int side, const std::vector<int>& fleet, int by, bool own) {
        if (r_.fix_monster_news && own && lay.special(by) && roams(side, fleet)) {
            strategic.monster(side, -1, -1);
        }
    };
    // Owner 9 against another computer-only side: the other side's ships just go.
    if (lay.is(SpecialOwner::guardian, s_.attacker_player) && lay.special(s_.defender_player)) {
        for (int k = 0; k < nd; ++k) {
            strategic.kill_ship(fd.at(static_cast<std::size_t>(k)));
        }
        tell_gone(s_.defender_player, fd, s_.attacker_player, own_defenders);
        return 1;
    }
    if (lay.is(SpecialOwner::guardian, s_.defender_player) && lay.special(s_.attacker_player)) {
        for (int k = 0; k < na; ++k) {
            strategic.kill_ship(fa.at(static_cast<std::size_t>(k)));
        }
        tell_gone(s_.attacker_player, fa, s_.defender_player, own_attackers);
        return -1;
    }
    OPENMOO2_LOG_TRACE("sim",
                       "auto-resolve: attacker {} ({} ships) against defender {} ({} ships) at star {}, colony {}",
                       s_.attacker_player, na, s_.defender_player, nd, star, colony);
    s_.count = 1;
    s_.colony_flags = 0;
    // The attacker's records.
    std::array<int, 5> bon = strategic.bonuses(fa, na, s_.attacker_player);
    counter(s_.attacker_player) = bon[4];
    strategic.load(SideKind::attacker, fa, na, bon);
    s_.attacker_count = s16(s_.count - 1);
    // A player's star defence may decide the battle before it starts.
    if (!lay.special(s_.defender_player) && s16(star) < s_.num_stars) {
        if ((strategic.has_artemis(s_.defender_player, star) & 0xFF) != 0) {
            artemis = strategic.apply_artemis(1) & 0xFF;
            if (artemis != 0) {
                result = -1;
            }
        }
    }
    if (artemis == 0) {
        if (s16(star) == s_.num_stars) {
            strategic.load(SideKind::antaran_home, {}, 0, std::array<int, 5>{});
        } else {
            bon = strategic.bonuses(fd, nd, s_.defender_player);
            counter(s_.defender_player) = bon[4];
            strategic.load(SideKind::defender, fd, nd, bon);
        }
        s_.defender_count = s16(s_.count - s_.attacker_count);
        if (s_.colony_flags == 0) {
            s_.defender_count = s16(s_.defender_count - 1);
        }
        saved_flags = s_.colony_flags;
        result = s16(q_rounds(r_.weapon(38).dmax));
    }
    // Back into the game: lost planet buildings, remaining damage, officers of lost ships.
    for (int i = 0; i < s16(s_.count); ++i) {
        const int hull = Q.u8(i, qf::hull_class);
        if (Q.u8(i, qf::state) > 0 && hull > 4 && s16(star) != s_.num_stars) {
            const int kind = hull == 6 ? 0x28 : hull == 7 ? 8 : hull == 8 ? 0x29 : -1;
            if (kind != -1) {
                (void)hooks.remove_building(s_.colony_slot, kind);
            }
        }
        if (Q.i16(i, qf::ship) != -1) {
            const int ship = Q.i16(i, qf::ship);
            const int o = Q.u8(i, qf::owner);
            if (counter(o) > 0 ||
                (!lay.special(o) && (s_.players.u8(o, pf::f11b) == 3 || s_.players.u8(o, pf::f8b0) != 0))) {
                Q.w16(i, qf::damage, 0);
                SB.w16(ship, 0x7D, 0);
            } else if (s_.ship_damage_mode == 1) {
                SB.w16(ship, 0x7D, Q.i16(i, qf::damage));
            } else {
                const int pct = static_cast<int>(
                    tdiv(static_cast<std::int64_t>(Q.i16(i, qf::damage)) * 100, Q.i16(i, qf::hit_points)));
                const int ax = strategic.ship_structure(ship, pct);
                SB.w16(ship, 0x7D, tdiv(static_cast<std::int64_t>(s16(ax)) * pct, 100));
            }
        }
        // Destroyed ships: count the loss and decide the officer's fate.
        if (Q.u8(i, qf::state) > 0 && Q.i16(i, qf::ship) != -1) {
            const int ship = Q.i16(i, qf::ship);
            if (Q.u8(i, qf::owner) != (s_.attacker_player & 0xFFFF)) {
                losses = static_cast<std::int32_t>(losses + Q.u8(i, qf::hull_class) + 1);
            }
            const int off = Q.i16(i, qf::leader);
            if (off > -1) {
                if (s8(s_.leaders.u8(off, lf::unavailable)) > 0) {
                    strategic.officer_pool(off);
                    SB.w16(ship, 0x74, 0xFFFF);
                } else if (Q.u8(i, qf::owner) >= s_.players.count()) {
                    fault();  // the original reads past the player table here
                } else if (s_.players.u8(Q.u8(i, qf::owner), pf::f1ca) == 3) {
                    pending.push_back(off);  // the original's list has no bound
                } else {
                    strategic.officer_kill(off);
                }
            }
        }
    }
    // A battle between two players harms their relations.
    if (!lay.special(s_.attacker_player) && !lay.special(s_.defender_player)) {
        if (s_.colony_slot != -1) {
            strategic.relations(-10000, s_.attacker_player, s_.defender_player, 0xA, s16(star), 1);
        }
        strategic.relations(static_cast<std::int32_t>(losses * -15), s_.attacker_player, s_.defender_player, 0xB,
                            s16(star), 0);
    }
    // Officers who got away move to a surviving ship of their side.
    for (const int off : pending) {
        int found = 0;
        int moved = 0;
        int j = 1;
        while (j < s16(s_.count) && found == 0) {
            if (Q.u8(j, qf::state) == 0 && Q.i16(j, qf::ship) != -1) {
                if (s_.leaders.i8(off, lf::owner) == Q.u8(j, qf::owner)) {
                    if (Q.i16(j, qf::leader) == -1) {
                        SB.w16(Q.i16(j, qf::ship), 0x74, off);
                        Q.w16(j, qf::leader, off);
                        SB.w16(s_.leaders.i16(off, lf::ship), 0x74, 0xFFFF);
                        found = 1;
                        s_.leaders.w16(off, lf::ship, Q.i16(j, qf::ship));
                    }
                    moved = 1;
                }
            }
            ++j;
        }
        if (found == 0) {
            if (moved != 0) {
                strategic.officer_pool(off);
            } else {
                strategic.officer_kill(off);
            }
        }
    }
    // Remove the destroyed ships.
    for (int i = 0; i < s16(s_.count); ++i) {
        const int hull = Q.u8(i, qf::hull_class);
        if (s16(star) == s_.num_stars && lay.is(SpecialOwner::invaders, Q.u8(i, qf::owner)) &&
            Q.u8(i, qf::state) != 0 && hull < 6) {
            strategic.kill_antaran_defence(hull);
        } else if (Q.u8(i, qf::state) != 0 && Q.i16(i, qf::ship) != -1) {
            const int ship = Q.i16(i, qf::ship);
            if (lay.is(SpecialOwner::invaders, Q.u8(i, qf::owner)) && !ship_raids(SB, ship)) {
                strategic.kill_antaran_offence(hull);
            }
            if (SB.i16(ship, 0x74) > -1) {
                strategic.officer_pool(SB.i16(ship, 0x74));
            }
            strategic.kill_ship(ship);
        }
    }
    // A lost side of owner 10 or higher (a monster) is told to the game.
    const auto lives = [this, &Q](int side) {
        for (int i = 0; i < s16(s_.count); ++i) {
            if (Q.u8(i, qf::owner) == side && Q.u8(i, qf::state) == 0 && Q.i16(i, qf::ship) != -1) {
                return true;
            }
        }
        return false;
    };
    if (result >= 1 && !lay.special(s_.attacker_player) && lay.from_monsters(s_.defender_player) &&
        SB.u8(fd.at(0), 0x13) != 0) {
        result = 1;
        if (own_defenders) {
            strategic.monster(s_.defender_player, -1, s_.attacker_player);
        }
    }
    if (result <= -1 && !lay.special(s_.defender_player) && lay.from_monsters(s_.attacker_player) &&
        SB.u8(fa.at(0), 0x13) != 0) {
        result = -1;
        // The original tells it as beaten also when the rounds ran out and it is still there (#2113).
        if (own_attackers && (!r_.fix_monster_news || !lives(s_.attacker_player))) {
            strategic.monster(s_.attacker_player, -1, s_.defender_player);
        }
    }
    if (r_.fix_monster_news) {
        // A monster that falls together with the last defender is told as beaten, too (#825).
        if (result == 0 && own_attackers && !lay.special(s_.defender_player) && roams(s_.attacker_player, fa) &&
            !lives(s_.attacker_player)) {
            strategic.monster(s_.attacker_player, -1, s_.defender_player);
        }
        if (result == 0 && own_defenders && !lay.special(s_.attacker_player) && roams(s_.defender_player, fd) &&
            !lives(s_.defender_player)) {
            strategic.monster(s_.defender_player, -1, s_.attacker_player);
        }
        // Destroyed by the invaders or by another monster (#2115).
        if (!lives(s_.attacker_player)) {
            tell_gone(s_.attacker_player, fa, s_.defender_player, own_attackers);
        }
        if (!lives(s_.defender_player)) {
            tell_gone(s_.defender_player, fd, s_.attacker_player, own_defenders);
        }
    }
    // The guardian fell in the very last round: the original counts it as undecided, by hand the attacker has won it
    // (fix.combat.guardian_must_fall, #2111, #2588). The report, the prize and the counts all take it from here. Ships
    // without weapons are no part of the battle but are left behind it, as BattleSearch::one_battle looks at it.
    const auto ships_left = [&SB](const std::vector<int>& fleet) {
        constexpr int kMode = 0x64;  // 0: at its star
        return std::ranges::any_of(fleet, [&SB](int ship) { return SB.u8(ship, kMode) == 0; });
    };
    if (r_.fix_guardian_must_fall && result == 0 && lay.is(SpecialOwner::guardian, s_.defender_player) &&
        ships_left(fa) && !ships_left(fd)) {
        result = 1;
    }
    // The summary of the battle.
    {
        CombatSummary sum;
        sum.attacker = s_.attacker_player;
        sum.defender = s_.defender_player;
        sum.star = s16(star);
        sum.colony = s_.colony_slot;
        if (sum.colony != -1) {
            constexpr int kColonyPlanet = 2;
            sum.planet = s_.colony_tab.i16(sum.colony, kColonyPlanet);
        }
        sum.result = s16(result);
        sum.flags_start = saved_flags;
        sum.flags_end = s_.colony_flags;
        for (int i = 1; i < s16(s_.count); ++i) {
            const int hull = Q.u8(i, qf::hull_class);
            const bool mine = Q.u8(i, qf::owner) == s_.attacker_player;
            const bool alive = Q.u8(i, qf::state) == 0;
            if (hull < 6) {
                auto& start = mine ? sum.attacker_start : sum.defender_start;
                auto& killed = mine ? sum.attacker_killed : sum.defender_killed;
                ++start[static_cast<std::size_t>(hull)];
                if (!alive) {
                    ++killed[static_cast<std::size_t>(hull)];
                }
            } else {
                sum.extra_class = hull;  // the last such record wins, as in the original's loop
                sum.extra_alive = alive;
            }
        }
        strategic.summary(sum);
    }
    // The message; a colony with nothing left is destroyed.
    strategic.message(arg3, arg4, s16(star), saved_flags, s16(result));
    if (s_.colony_slot != -1) {
        const RecordTable& CT = s_.colony_tab;
        if (CT.u8(s_.colony_slot, 0xA) == 0) {
            int k = 0;
            int v = 0;
            while (k < 0x31 && v == 0) {
                v = CT.u8(s_.colony_slot, 0x136 + k);
                ++k;
            }
            if (v == 0) {
                strategic.destroy_colony(s_.colony_slot);
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "auto-resolve: result {}", s16(result));
    return s16(result);
}

}  // namespace openmoo2::sim
