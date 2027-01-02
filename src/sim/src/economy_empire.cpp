// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: empire sums, upkeep, officers and the whole colony pass (docs/re/economy.md "Empire sums and upkeep",
// "Officer upkeep", "Where the pass sits in a turn").
#include <algorithm>

#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/kept16.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {
constexpr int kFamousA = 0x40;  // leader skill bits of the hire cost: two famous-hero skills, the cost-double skill
constexpr int kFamousB = 0x80;  // and the no-upkeep skill
constexpr int kCostDouble = 0x100;
constexpr int kNoUpkeep = 0x200;
constexpr int kFreeLeader = 0x41;  // leader id that never costs upkeep
}  // namespace

// A leader on a mission (+0x39 == 1, +0x37 == 0, +0x23 == 1) at the star of the active blackout event.
bool leader_at_blackout(const RecordTable& leaders, const RecordTable& events, int leader) {
    const int state = events.u8(eventBlackout, 1);  // 2, 4 and 6 are running events
    return leaders.u8(leader, 0x39) == 1 && leaders.u8(leader, 0x37) == 0 && leaders.u8(leader, 0x23) == 1 &&
           (state == 2 || state == 4 || state == 6) && leaders.i16(leader, 0x35) == events.u16(eventBlackout, 3);
}

// A sum of an empire for a field of 16 bits: the original's own numbers stay within it (sum_held), a mod's may not.
std::int64_t Economy::empire_sum(std::int64_t sum) const {
    return sum_held(s_.ships, within16(r_.stop_sums, sum));
}

bool Economy::leader_at_blackout(int leader) const {
    return sim::leader_at_blackout(s_.leaders, s_.events, leader);
}

// BC that player `from` pays to player `to`: (gross BC - tribute income) x setting / 20, at least 0.
int Economy::tribute(int to, int from) const {
    const auto& pl = s_.players;
    const std::int64_t v =
        tdiv((static_cast<std::int64_t>(pl.i16(from, 0xAE)) - pl.u32(from, 0xE78)) * pl.i16_of(from, 0x63F, to), 20);
    return static_cast<int>(std::max<std::int64_t>(v, 0));
}

// Hire cost reduction from the player's best famous-hero leader (employed, state 0 or 1): the larger of
// (level + 1) x 60 / x 90 over such leaders (leaders.hero_value_a, .hero_value_b, .hero_divisor).
int Economy::famous_bonus(int player) const {
    const auto& ld = s_.leaders;
    int best = 0;
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        if (ld.i8(lid, 0x3A) != player || ld.u8(lid, 0x39) > 1) {
            continue;
        }
        const std::uint32_t skills = ld.u32(lid, 0x26);
        if ((skills & kFamousA) != 0) {
            best = std::max<int>(best,
                                 kept16(r_.stop_sums, td((officer_level(lid) + 1) * r_.hero_value_a, r_.hero_divisor)));
        } else if ((skills & kFamousB) != 0) {
            best = std::max<int>(best,
                                 kept16(r_.stop_sums, td((officer_level(lid) + 1) * r_.hero_value_b, r_.hero_divisor)));
        }
    }
    return best;
}

// Hire cost of a leader for a player: stored hire value x (level + 1) x leaders.cost_scale (10) (level from experience,
// at most 5, famous option off), doubled with the cost-double or no-upkeep skill, minus the famous-hero bonus, at least
// 0.
int Economy::officer_cost(int player, int leader) const {
    const auto& ld = s_.leaders;
    const int level = leader_level(r_, ld.u16(leader, 0x24), false);
    int cost = kept16(r_.stop_sums, ld.i16(leader, 0x32) * ((level + 1) * r_.cost_scale));
    const int bonus = famous_bonus(player);
    const std::uint32_t skills = ld.u32(leader, 0x26);
    if ((skills & kCostDouble) != 0 || (skills & kNoUpkeep) != 0) {
        cost = kept16(r_.stop_sums, cost * 2);
    }
    return std::max(cost - bonus, 0);
}

// BC per turn an employed leader costs the empire: (cost + 99) / 100, at least 1; none for the free leader and for
// leaders with the cost-double or no-upkeep skill.
int Economy::officer_upkeep(int player, int leader) const {
    const std::uint32_t skills = s_.leaders.u32(leader, 0x26);
    if (leader == kFreeLeader || (skills & kCostDouble) != 0 || (skills & kNoUpkeep) != 0) {
        return 0;
    }
    return std::max(td(officer_cost(player, leader) + 99, 100), 1);
}

// BC upkeep of an empire: +0xB8 buildings, +0xBA freighters, +0xBC ships over the command points, +0xBE spies, +0xC0
// tribute paid, +0xC2 officers; +0xB4 (u32) the sum; +0x3A command points, +0x3C used.
void Economy::player_upkeep(int player) {
    auto& pl = s_.players;
    const auto& col = s_.colonies;
    const auto& ld = s_.leaders;
    pl.w16(player, 0x3A, 0);
    pl.w16(player, 0x3C, 0);
    for (int o = 0xB8; o < 0xC4; ++o) {
        pl.w8(player, o, 0);
    }
    int best = 0;
    for (int lid = kLeaderSlotCount - 1; lid >= 0; --lid) {
        if (ld.i8(lid, 0x3A) != player || ld.u8(lid, 0x39) >= 3 || leader_at_blackout(lid)) {
            continue;
        }
        pl.w16(player, 0xC2, pl.u16(player, 0xC2) + officer_upkeep(player, lid));
        const int sk = ld.u8(lid, 0x27);
        int v = 0;
        if ((sk & 8) != 0) {
            v = (officer_level(lid) + 1) * 3;
        } else if ((sk & 4) != 0) {
            v = officer_level(lid) * 2 + 2;
        }
        best = std::max(best, v);
    }
    int n40 = 0;
    int n8 = 0;
    int n41 = 0;
    int per_colony = 0;
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (col.i8(c, cOwner) != player || col.u8(c, cInactive) != 0) {
            continue;
        }
        pl.w16(player, 0xB8, empire_sum(pl.u16(player, 0xB8) + col.u8(c, cBcUpkeep)));
        if (pl.u8(player, pFamous) != 0) {
            per_colony += 2;
        }
        if (has_building(c, 40)) {
            ++n40;
        } else if (has_building(c, 8)) {
            ++n8;
        } else if (has_building(c, 41)) {
            ++n41;
        }
    }
    const int tech =
        knows(player, techCommand3) ? 3 : (knows(player, techCommand2) ? 2 : (knows(player, techCommand1) ? 1 : 0));
    int cp = s16(per_colony + n41 * 3 + n40 + 5 + n8 * 2 + tech * (n8 + n40 + n41) + best);
    if (pl.u8(player, pGovernment) == 3) {
        cp = s16(cp + td(cp, 2));
    }
    pl.w16(player, 0x3A, cp);
    const int left = pl.i16(player, 0x38);
    pl.w16(player, 0xBA, td(pl.i16(player, 0x36) - (left > 0 ? left : 0), 2));
    const auto& sh = s_.ships;
    for (int s = 0; s < s_.num_ships; ++s) {
        if (sh.i8(s, 0x63) == player && sh.i8(s, 0x64) <= 2 && sh.u8(s, 0x80) == 0) {
            pl.w16(player, 0x3C, pl.u16(player, 0x3C) + sh.u8(s, 0x10) + 1);
        }
    }
    const int used = pl.i16(player, 0x3C);
    if (used == 0 || used <= cp) {
        pl.w16(player, 0xBC, 0);
    } else {
        const int rate = pl.u8(player, pKind) == 100 ? 10 : 12 - s_.difficulty;
        pl.w16(player, 0xBC, empire_sum(std::int64_t{rate} * (used - cp)));
    }
    for (int r = 0; r < s_.num_players; ++r) {
        pl.w16(player, 0xBE, pl.u16(player, 0xBE) + (pl.u8_of(player, 0xE57, r) & 0x3F));
    }
    pl.w16(player, 0xC0, 0);
    for (int r = s_.num_players - 1; r >= 0; --r) {
        if (pl.i16_of(player, 0x63F, r) != 0) {
            pl.w16(player, 0xC0, empire_sum(pl.u16(player, 0xC0) + tribute(r, player)));
        }
    }
    std::int64_t total = 0;
    for (int k = 0; k < 6; ++k) {
        total += pl.i16(player, 0xB8 + 2 * k);
    }
    pl.w32(player, 0xB4, total);
    OPENMOO2_LOG_TRACE("sim", "empire {}: upkeep {} BC, {} of {} command points used", player, total, used, cp);
}

// Empire sums: +0xA6 population, +0xA8 food, +0xAA industry, +0xAC research (at most 0x7FFF), +0xAE gross BC, +0xB0
// food balance of unblockaded colonies, +0xE78 tribute received, +0xB2 net BC after player_upkeep.
void Economy::player_stats(int player) {
    auto& pl = s_.players;
    const auto& col = s_.colonies;
    const auto& ld = s_.leaders;
    const auto& sh = s_.ships;
    std::int64_t pop = 0;
    std::int64_t food = 0;
    std::int64_t food_free = 0;
    std::int64_t upkeep_free = 0;
    std::int64_t industry = 0;
    std::int64_t research = 0;
    std::int64_t bc = 0;
    // The empire's colonies, then research ships, officers and what the treaties and tributes pay.
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (col.i8(c, cOwner) != player || col.u8(c, cInactive) != 0) {
            continue;
        }
        pop += col.u8(c, cPops);
        food += col.i16(c, cFood);
        if (!blockaded(c)) {
            food_free += col.i16(c, cFood);
            upkeep_free += col.u8(c, cFoodUpkeep);
        }
        industry += col.i16(c, cIndustry);
        if (!research_stopped(c)) {
            research += col.i16(c, cResearch);
        }
        bc += col.i16(c, cBc);
    }
    for (int s = s_.num_ships - 1; s >= 0; --s) {
        if (sh.i8(s, 0x63) == player && ((sh.u8(s, 0x17 + 3) >> 4) & 1) != 0 && sh.i8(s, 0x64) < 4) {
            research += std::int64_t{1} << (sh.u8(s, 0x10) & 0x1F);
        }
    }
    for (int lid = kLeaderSlotCount - 1; lid >= 0; --lid) {
        const int state = ld.u8(lid, 0x39);
        if (ld.i8(lid, 0x3A) != player || (state != 0 && state != 1) || leader_at_blackout(lid)) {
            continue;
        }
        const int sk = ld.u8(lid, 0x27);
        if ((sk & 2) != 0) {
            bc += 15;
        } else if ((sk & 1) != 0) {
            bc += 10;
        }
        if ((sk & 0x20) != 0) {
            research += td((officer_level(lid) + 1) * 75, 10);
        } else if ((sk & 0x10) != 0) {
            research += static_cast<std::int64_t>(officer_level(lid) + 1) * 5;
        }
    }
    std::int64_t received = 0;
    pl.w32(player, 0xE78, 0);
    for (int r = s_.num_players - 1; r >= 0; --r) {
        if (pl.u8_of(player, 0x62F, r) != 0) {
            bc += pl.i16_of(player, 0x5A4, r);
        }
        if (pl.u8_of(player, 0x637, r) != 0) {
            const int v = pl.i16_of(player, 0x5C6, r);
            if (v >= 0) {
                research += v;
            } else {
                bc += v;
            }
        }
        if (pl.i16_of(r, 0x63F, player) != 0) {
            received += tribute(player, r);
            pl.w32(player, 0xE78, received);
        }
    }
    pl.w16(player, 0xA6, empire_sum(pop));
    pl.w16(player, 0xA8, empire_sum(food));
    bc += received;
    pl.w16(player, 0xAA, empire_sum(industry));
    pl.w16(player, 0xAC, std::min<std::int64_t>(research, 0x7FFF));
    const int net = s16(empire_sum(food_free - upkeep_free));
    pl.w16(player, 0xB0, net);
    if (net > 0) {
        bc += pl.u8(player, pTradePick) != 0 ? net : td(net, 2);
    }
    bc = std::min<std::int64_t>(within16(r_.stop_sums, bc), 0x7FFF);  // treaties can cost more than 16 bits hold
    pl.w16(player, 0xAE, bc);
    player_upkeep(player);
    const auto upkeep = static_cast<std::int32_t>(pl.u32(player, 0xB4));
    pl.w16(player, 0xB2,
           empire_sum(bc - (longer_table(s_.ships) || r_.stop_sums ? upkeep : std::int64_t{pl.u16(player, 0xB4)})));
    OPENMOO2_LOG_TRACE("sim", "empire {}: population {}, food balance {}, research {}, gross {} BC, net {} BC", player,
                       pop, net, research, bc, pl.i16(player, 0xB2));
}

// The original's whole colony pass (run at every turn end, after loading and after changes on the screens).
void Economy::all_colony_calculations() {
    OPENMOO2_LOG_TRACE("sim", "colony pass: {} colony slots, {} empires", s_.num_colonies, s_.num_players);
    for (const int c : live_colonies()) {
        colony_pass(c);
    }
    for (int p = 0; p < s_.num_players; ++p) {
        food_shipping(p);
    }
    for (const int c : live_colonies()) {
        population_growth(c);
        specialty(c);
    }
    for (int p = 0; p < s_.num_players; ++p) {
        player_stats(p);
    }
    // Counters per empire: known technologies, colonies above 4 pops, size sum of its ships.
    auto& pl = s_.players;
    const auto& col = s_.colonies;
    const auto& sh = s_.ships;
    for (int p = 0; p < s_.num_players; ++p) {
        int fields = 0;
        for (int i = 1; i < 0x54; ++i) {
            if (pl.u8(p, 0xC3 + i) == 3) {
                ++fields;
            }
        }
        pl.w16(p, 0x5E8, fields);
        pl.w16(p, 0x5EA, 0);
        pl.w16(p, 0x60C, 0);
    }
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (col.i8(c, cOwner) >= 0 && col.u8(c, cPops) > 4) {
            const int o = col.i8(c, cOwner);
            pl.w16(o, 0x60C, pl.u16(o, 0x60C) + 1);
        }
    }
    for (int s = s_.num_ships - 1; s >= 0; --s) {
        const int o = sh.i8(s, 0x63);
        if (!layout_of(s_.players).special(o) && sh.i8(s, 0x64) < 5 && sh.u8(s, 0x11) == 0) {
            if (o < 0) {  // the original would write before the player table; never seen
                s_.notes.push_back("ship " + std::to_string(s) + ": owner " + std::to_string(o) +
                                   " counted for a player before the table");
                continue;
            }
            pl.w16(o, 0x5EA, sum_held(s_.ships, pl.u16(o, 0x5EA) + (std::int64_t{1} << (sh.u8(s, 0x10) & 0x1F))));
        }
    }
}

}  // namespace openmoo2::sim
