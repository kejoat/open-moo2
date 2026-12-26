// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The computer empires' assignment of their idle leaders at the end of turn step 11 (docs/re/leaders.md section 11,
// issue #211). Read statically; the travel times are those of the turn (no route table of the leaders screen).
#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai_rows.hpp"
#include "openmoo2/sim/leaders.hpp"

namespace openmoo2::sim {
namespace {

using econ::s16;

// Ship record (docs/re/formats/save.md): the four design bytes and the word the officer choice compares, the owner,
// mode and position.
constexpr int shDesignA = 0x10, shKind = 0x11, shDesignB = 0x12, shDesignC = 0x15, shDesignD = 0x16, shOwner = 0x63,
              shMode = 0x64, shX = 0x67, shY = 0x69, shValue = 0x72, shLeader = 0x74;
// Leader record.
constexpr int lKind = 0x23, lSpecial = 0x2A, lAssigned = 0x35, lStatus = 0x39, lEmployer = 0x3A;
// Colony, planet, star and player records.
constexpr int cOwner = 0, cPlanet = 2, cInactive = 6, cPollution = 8, cPop = 0xA, cFoodFlag = 0xDD, cFood = 0xE7,
              cIndustry = 0xE9, cResearch = 0xEB;
constexpr int plStar = 2, sLeader = 0x42, oCapital = 0x29, oGovernment = 0x89F;
// The leader travel time when it is not already there.
constexpr int kTravel = 5;

}  // namespace

// The officer choice keeps the first ship of the scan unless a later one is at least as good in all four design bytes
// and has a larger value word (0xD6FDA / 0xD7078).
bool Leaders::better_ship(int best, int ship) const {
    const auto& sh = s_.ships;
    for (const int off : {shDesignA, shDesignB, shDesignD, shDesignC}) {
        if (sh.u8(best, off) > sh.u8(ship, off)) {
            return false;
        }
    }
    return sh.i16(best, shValue) < sh.i16(ship, shValue);
}

// Travel time of an officer to a ship (0x98E4B without a route table): 0 when the ship it is on (its place word read
// as a ship number, star codes 500.. and 1000.. reduced first) is at the new ship's position, otherwise 5. A post is a
// plain ship number, so with more than the original's 500 ships nothing is reduced.
int Leaders::ship_travel(int lid, int ship) const {
    int at = s16(s_.leaders.u16(lid, lAssigned));
    if (s_.ships.count() > kShipSlotCount) {
        // a ship number as it stands
    } else if (at >= 500 && at < 1000) {
        at -= 500;
    } else if (at >= 1000 && at < 1000 + s_.stars.count()) {
        at -= 1000;
    }
    if (at >= 0 && at < s_.ships.count() && s_.ships.u16(at, shX) == s_.ships.u16(ship, shX) &&
        s_.ships.u16(at, shY) == s_.ships.u16(ship, shY)) {
        return 0;
    }
    return kTravel;
}

// 0xD6FDA: an idle officer goes to the best ship of the empire (mode 0..2, kind 0) that has no officer.
void Leaders::ai_assign_officer(int player, int lid, const LeaderAssignTables& t) {
    const auto& sh = s_.ships;
    int best = -1;
    for (int s = t.num_ships - 1; s >= 0; --s) {
        if (sh.i8(s, shOwner) != player || sh.i8(s, shMode) > 2 || sh.u8(s, shKind) != 0 || sh.i16(s, shLeader) != -1) {
            continue;
        }
        if (best == -1 || better_ship(best, s)) {
            best = s;
        }
    }
    if (best != -1) {
        OPENMOO2_LOG_DEBUG("sim", "computer empire {}: officer {} takes ship {}", player, lid, best);
        assign_ship(lid, best, ship_travel(lid, best));
    }
}

// 0xD7078: an officer on a ship moves to a better ship without an officer at the same position.
void Leaders::ai_move_officer(int player, int lid, const LeaderAssignTables& t) {
    const auto& sh = s_.ships;
    const int cur = assigned(lid);
    if (cur < 0 || cur >= sh.count()) {
        return;  // an officer on a ship always names it
    }
    int best = cur;
    for (int s = t.num_ships - 1; s >= 0; --s) {
        if (sh.i8(s, shOwner) != player || sh.i8(s, shMode) > 2 || sh.u8(s, shKind) != 0 || sh.i16(s, shLeader) != -1) {
            continue;
        }
        const bool same_place = sh.u16(s, shX) == sh.u16(cur, shX) && sh.u16(s, shY) == sh.u16(cur, shY);
        if (same_place && better_ship(best, s)) {
            best = s;
        }
    }
    if (best != cur) {
        OPENMOO2_LOG_DEBUG("sim", "computer empire {}: officer {} moves from ship {} to ship {}", player, lid, cur,
                           best);
        assign_ship(lid, best, ship_travel(lid, best));
    }
}

// 0xD7171: an idle colony leader goes to the star without a leader of the empire where its skills weigh most: per
// skill pair the colony's pollution (with the AI's flag), food (when it has farmers), population, industry, research,
// population again (morale, not under the governments 6 and 7), the room to grow to the AI's target and two AI star
// counters. Ties keep the higher star; a sum of 0 sends nobody.
void Leaders::ai_assign_colony_leader(int player, int lid, const LeaderAssignTables& t) {
    if (t.colonies == nullptr || t.planets == nullptr || s_.num_stars <= 0) {
        return;
    }
    const auto& col = *t.colonies;
    const std::uint32_t sk = s_.leaders.u32(lid, lSpecial);
    const auto has = [sk](std::uint32_t mask) { return (sk & mask) != 0; };
    const auto info = [&t](int c, int k) -> int {
        const auto i = static_cast<std::size_t>(c * 7 + k);
        return i < t.colony_info.size() ? t.colony_info[i] : 0;
    };
    const auto counts = [&t, player, rows = AiRows{layout_of(s_.players).slots}](int star, int k) -> int {
        const std::size_t i = rows.counter(star, player, k);
        return i < t.star_counts.size() ? t.star_counts[i] : 0;
    };
    std::vector<std::int32_t> weight(static_cast<std::size_t>(s_.stars.count()), 0);
    for (int c = t.num_colonies - 1; c >= 0; --c) {
        if (col.i8(c, cOwner) != player || col.u8(c, cInactive) != 0) {
            continue;
        }
        const int star = t.planets->u8(col.i16(c, cPlanet), plStar);
        if (star >= static_cast<int>(weight.size()) || s_.stars.i8_of(star, sLeader, player) != -1) {
            continue;
        }
        std::int32_t& w = weight[static_cast<std::size_t>(star)];
        if (has(0x3) && info(c, 4) != 0) {
            w += col.i16(c, cPollution);
        }
        if (has(0xC) && col.u8(c, cFoodFlag) != 0) {
            w += col.i16(c, cFood);
        }
        if (has(0x30)) {
            w += col.u8(c, cPop);
        }
        if (has(0x300)) {
            w += col.i16(c, cIndustry);
        }
        if (has(0x3000)) {
            w += col.i16(c, cResearch);
        }
        if (has(0xC000) && s_.players.i8(player, oGovernment) / 2 != 3) {
            w += col.u8(c, cPop);
        }
        if (has(0xC00)) {
            const int room = info(c, 1) - col.u8(c, cPop);
            if (room > 0) {
                w += room;
            }
        }
        if (has(0x30000)) {
            w += counts(star, 1) + counts(star, 2);
        }
    }
    const int n = std::min(s_.num_stars, static_cast<int>(weight.size()));
    int best = n - 1;
    for (int i = n - 2; i >= 0; --i) {
        if (weight[static_cast<std::size_t>(best)] < weight[static_cast<std::size_t>(i)]) {
            best = i;
        }
    }
    if (weight[static_cast<std::size_t>(best)] == 0) {
        return;
    }
    // 0x98F42 without a route table: 0 when the star is the capital's and the leader is idle, otherwise 5.
    const int capital = t.planets->u8(s_.players.i16(player, oCapital), plStar);
    const int travel = best == capital && status(lid) == 0 ? 0 : kTravel;
    OPENMOO2_LOG_DEBUG("sim", "computer empire {}: leader {} goes to star {} (weight {})", player, lid, best,
                       weight[static_cast<std::size_t>(best)]);
    assign_colony(player, lid, best, travel);
}

// 0xD73D4: leader records from the highest down; idle officers and colony leaders and officers on a ship.
void Leaders::ai_assign(int player, const LeaderAssignTables& t) {
    OPENMOO2_LOG_TRACE("sim", "computer empire {}: leader assignment", player);
    for (int lid = kLeaderSlotCount - 1; lid >= 0; --lid) {
        if (s_.leaders.i8(lid, lEmployer) != player) {
            continue;
        }
        const int st = s_.leaders.u8(lid, lStatus);
        const int kd = s_.leaders.u8(lid, lKind);
        if (st == 0) {
            if (kd == 0) {
                ai_assign_officer(player, lid, t);
            } else {
                ai_assign_colony_leader(player, lid, t);
            }
        } else if (st == 1 && kd == 0) {
            ai_move_officer(player, lid, t);
        }
    }
}

}  // namespace openmoo2::sim
