// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What diplomacy asks of the rest of the game: officers, range, systems to offer, capacity, overlap.
#include "diplomacy_galaxy.hpp"

#include <algorithm>
#include <utility>

#include "diplomacy_math.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/movement.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {

namespace {
constexpr int kLeaderOwner = 0x3A, kLeaderStatus = 0x39, kLeaderSkills = 0x26;
constexpr int kStarClaim = 0x67;  // s8 per empire: the empire that gets this empire's share of the system (-1 none)
constexpr int kStarColonized = 0x38;
constexpr int kStarOrbitsOff = 0x4A;
constexpr int kPlanetColony = 0, kPlanetStar = 2, kColonyPop = 0xA, kPlayerCapital = 0x29, kPlayerRange = 0x324;

// Whether the empire's mark says it has a colony at the star.
bool has_colony(const TurnState& ts, int star, int empire) {
    return ts.stars.mask_has(star, kStarColonized, empire);
}
}  // namespace

// The best diplomacy and treaty bonus of each empire's officers.
OfficerBonuses officer_bonuses(TurnState& ts, RecordTable& players, const TurnRules& rules) {
    OfficerBonuses out;
    LeaderState& st = ts.leader_state;
    std::swap(st.leaders, ts.leaders);
    std::swap(st.players, players);
    const Leaders leaders(st, rules.leaders);
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        const int owner = st.leaders.i8(lid, kLeaderOwner);
        if (!layout_of(st.players).empire(owner)) {
            continue;
        }
        const int status = st.leaders.u8(lid, kLeaderStatus);
        const int skills_hi = st.leaders.u8(lid, kLeaderSkills);
        const int skills_treaty = st.leaders.u8(lid, kLeaderSkills + 2);
        const auto idx = static_cast<std::size_t>(owner);
        if (status <= 1 && (skills_hi & 0x30) != 0) {
            const int per = (skills_hi & 0x20) != 0 ? 15 : 10;
            out.diplomacy[idx] = std::max(out.diplomacy[idx], (leaders.officer_level(lid) + 1) * per);
        }
        if (status < 3 && (skills_treaty & 0x0C) != 0) {
            const int per = (skills_treaty & 0x08) != 0 ? 15 : 10;
            out.treaty[idx] = std::max(out.treaty[idx], (leaders.officer_level(lid) + 1) * per);
        }
    }
    std::swap(st.leaders, ts.leaders);
    std::swap(st.players, players);
    return out;
}

// Range test with the movement rules, on a lent copy of the tables.
bool star_in_range(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int player) {
    MovementState& m = ts.movement_shell;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    std::swap(m.players, players);
    m.take_stars(ts.stars, false);
    bool ok = false;
    {
        const Movement mv(m, rules.movement, rules.leaders);
        ok = mv.range_ok(star, player, static_cast<int>(dipmath::s16(m.players.u16(player, kPlayerRange))));
    }
    std::swap(m.players, players);
    return ok;
}

// The giver's systems the taker can reach, without the locked ones, least populated first.
std::vector<int> offer_star_candidates(TurnState& ts, RecordTable& players, const TurnRules& rules, int giver,
                                       int taker) {
    constexpr int kColonyFlag = 0x13F;
    std::vector<std::pair<int, int>> list;  // (star, population byte)
    int colonised = 0;
    MovementState& m = ts.movement_shell;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    std::swap(m.players, players);
    m.take_stars(ts.stars, false);
    {
        const Movement mv(m, rules.movement, rules.leaders);
        const int range = static_cast<int>(dipmath::s16(m.players.u16(taker, kPlayerRange)));
        for (int s = ts.num_stars - 1; s >= 0; --s) {
            if (!has_colony(ts, s, giver)) {
                continue;
            }
            ++colonised;
            if (!mv.range_ok(s, taker, range)) {
                continue;
            }
            bool locked = false;
            int population = 0;
            for (int k = 4; k >= 0; --k) {
                const int planet = ts.stars.i16(s, kStarOrbitsOff + 2 * k);
                if (planet == -1) {
                    continue;
                }
                const int colony = ts.planets.i16(planet, kPlanetColony);
                if (colony != -1 && ts.colonies.i8(colony, 0) == giver) {
                    population = (population + ts.colonies.u8(colony, kColonyPop)) & 0xFF;
                    locked = locked || ts.colonies.u8(colony, kColonyFlag) != 0;
                }
            }
            if (!locked) {
                list.emplace_back(s, population);
            }
        }
    }
    std::swap(m.players, players);
    if (colonised == 1) {
        list.clear();
    }
    watcom_sort<std::pair<int, int>>(list, [](const auto& x, const auto& y) { return x.second - y.second; }, true);
    std::vector<int> out;
    out.reserve(list.size());
    for (const auto& [star, population] : list) {
        out.push_back(star);
    }
    return out;
}

// Not the capital, not promised twice, in range and not the last system. With fix.diplomacy.only_own_goods the giver
// also has a colony there still: a promise can be older than the loss of it (#2040).
bool may_hand_over(TurnState& ts, RecordTable& players, const TurnRules& rules, int star, int giver, int taker) {
    if (rules.diplomacy.fix_only_own_goods && !has_colony(ts, star, giver)) {
        return false;
    }
    const int capital = players.i16(giver, kPlayerCapital);
    if (capital != -1 && ts.planets.u8(capital, kPlanetStar) == star) {
        return false;
    }
    if (ts.stars.i8_of(star, kStarClaim, taker) == giver || ts.stars.i8_of(star, kStarClaim, giver) != -1) {
        return false;
    }
    if (!star_in_range(ts, players, rules, star, taker)) {
        return false;
    }
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        if (s != star && has_colony(ts, s, giver)) {
            return true;
        }
    }
    return false;
}

// Records the hand-over in the star's claim bytes; claims that led to the giver follow it.
void hand_over(TurnState& ts, int star, int giver, int taker) {
    const auto claim = [&](int k) { return ts.stars.i8_of(star, kStarClaim, k); };
    const auto set_claim = [&](int k, int to) { ts.stars.w8_of(star, kStarClaim, k, to); };
    set_claim(giver, taker);
    for (int k = ts.num_players - 1; k >= 0; --k) {
        if (claim(k) == giver) {
            set_claim(k, taker);
        }
    }
    if (claim(taker) != -1) {
        for (int k = ts.num_players - 1; k >= 0; --k) {
            if (claim(k) == taker) {
                set_claim(k, claim(taker));
            }
        }
    }
}

// Offers made in a battle are carried out here when both sides still live.
void give_up_beaten_stars(TurnState& ts, const TurnRules& rules) {
    constexpr int kPlayerDead = 0x24, kFirstWar = 4;
    const EmpireLayout& lay = layout_of(ts.players);
    for (int p = ts.num_players - 1; p >= 0; --p) {
        for (int s = ts.num_stars - 1; s >= 0; --s) {
            const int mark = ts.stars.i8_of(s, kStarClaim, p);
            if (!lay.is_handed_over(mark)) {
                continue;
            }
            ts.stars.w8_of(s, kStarClaim, p, 0xFF);
            const int taker = mark - lay.promise_base;
            // An older save can still offer a star without peace. A lock on the peace itself keeps the deal.
            if (treaty_locked(ts.players, p, taker, ts.stardate) &&
                ts.players.i8_of(p, dip::kTreaty, taker) >= kFirstWar) {
                continue;
            }
            if (taker < ts.num_players && ts.players.u8(p, kPlayerDead) == 0 &&
                ts.players.u8(taker, kPlayerDead) == 0 && may_hand_over(ts, ts.players, rules, s, p, taker)) {
                OPENMOO2_LOG_DEBUG("sim", "diplomacy: star {} handed by empire {} to {} after a battle", s, p, taker);
                hand_over(ts, s, p, taker);
            }
        }
    }
}

// Systems of b where a has warships.
int systems_with_fleet(const TurnState& ts, int a, int b) {
    constexpr int kKind = 0x11, kOwner = 0x63, kMode = 0x64, kPlace = 0x65;
    constexpr int kModeOffset = 500, kModes = 3;  // mode 0 at the star, 1 and 2 on the way (+500 and +1000)
    std::vector<bool> found(static_cast<std::size_t>(ts.num_stars), false);
    for (int i = 0; i < ts.num_ships; ++i) {
        if (ts.ships.i8(i, kOwner) != a || ts.ships.u8(i, kKind) != 0 || ts.ships.u8(i, kMode) >= kModes) {
            continue;
        }
        const int star = ts.ships.i16(i, kPlace) - kModeOffset * ts.ships.u8(i, kMode);
        if (star >= 0 && star < ts.num_stars && has_colony(ts, star, b)) {
            found[static_cast<std::size_t>(star)] = true;
        }
    }
    return static_cast<int>(std::ranges::count(found, true));
}

// The sum of the maximum populations of an empire's colonies.
int colony_capacity(TurnState& ts, RecordTable& players, const TurnRules& rules, int empire) {
    constexpr int kOwner = 0, kOutpost = 6;
    EconomyState& st = ts.economy_shell;
    const auto swap_tables = [&] {
        std::swap(st.players, players);
        std::swap(st.colonies, ts.colonies);
        std::swap(st.planets, ts.planets);
    };
    swap_tables();
    int sum = 0;
    {
        const Economy e(st, rules.economy);
        for (int c = 0; c < ts.num_colonies; ++c) {
            if (st.colonies.i8(c, kOwner) == empire && st.colonies.u8(c, kOutpost) == 0) {
                sum += e.colony_race_max_pop(c, empire);
            }
        }
    }
    swap_tables();
    return std::min(sum, 0x7FFF);  // the caller keeps 16 bits; only a game with longer tables gets there (#1764)
}

// How much the two empires' systems touch: shared stars count 5, stars of b in a's range 1.
int star_overlap(TurnState& ts, RecordTable& players, const TurnRules& rules, int a, int b) {
    constexpr int kBothColonised = 5;
    int sum = 0;
    for (int s = 0; s < ts.num_stars; ++s) {
        if (!has_colony(ts, s, b)) {
            continue;
        }
        if (has_colony(ts, s, a)) {
            sum += kBothColonised;
        } else if (star_in_range(ts, players, rules, s, a)) {
            ++sum;
        }
    }
    return sum;
}

// Fills every hook diplomacy left empty.
void set_galaxy_lookups(DiplomacyHooks& hooks, TurnState& ts, const TurnRules& rules) {
    const auto set = [](auto& hook, auto fn) {
        if (!hook) {
            hook = std::move(fn);
        }
    };
    set(hooks.leader_bonus, [&ts, &rules](int p) {
        return layout_of(ts.diplomacy.core.players).empire(p)
                   ? officer_bonuses(ts, ts.diplomacy.core.players, rules).diplomacy[static_cast<std::size_t>(p)]
                   : 0;
    });
    set(hooks.seen_systems, [&ts](int a, int b) { return systems_with_fleet(ts, a, b); });
    set(hooks.star_candidates, [&ts, &rules](int giver, int taker) {
        return offer_star_candidates(ts, ts.diplomacy.core.players, rules, giver, taker);
    });
    set(hooks.star_offer_ok, [&ts, &rules](int star, int giver, int taker) {
        return may_hand_over(ts, ts.diplomacy.core.players, rules, star, giver, taker);
    });
    set(hooks.colony_total, [&ts, &rules](int p) { return colony_capacity(ts, ts.diplomacy.core.players, rules, p); });
    set(hooks.star_overlap,
        [&ts, &rules](int a, int b) { return star_overlap(ts, ts.diplomacy.core.players, rules, a, b); });
}

}  // namespace openmoo2::sim
