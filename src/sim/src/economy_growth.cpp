// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: food shipping, population growth per race and specialty (docs/re/economy.md "Food shipping", "Growth").
#include <algorithm>
#include <array>

#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {

// The original's integer square root (binary search; unsigned input, result capped at 0xFFFF).
int int_sqrt(std::int64_t value) {
    const auto x = static_cast<std::uint32_t>(value);
    if (x >= 0xFFFE0001U) {
        return 0xFFFF;
    }
    std::uint32_t lo = x <= 0xFFFFU ? 0U : 0x100U;
    std::uint32_t hi = x <= 0xFFFFU ? 0x100U : 0xFFFFU;
    while (lo + 1 < hi) {
        const std::uint32_t mid = (lo + hi) / 2;
        if (static_cast<std::uint64_t>(mid) * mid <= x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return static_cast<int>(lo);
}

}  // namespace

// Max population of `race` by planet size and type: pollution_proof races get +25 % climate, water_dweller races see
// tundra and swamp as terran and ocean and terran as gaia, underground races add (size + 1) x 2.
int Economy::race_max_pop(int size, int ptype, int race) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const bool pollution_proof =
        (lay.people_of_empire(race) && s_.players.u8(race, pPollutionProof) != 0) || race == lay.android();
    if (lay.people_of_empire(race) && s_.players.u8(race, pWaterDweller) != 0) {
        if (ptype == 4 || ptype == 6) {
            ptype = 8;
        } else if (ptype == 5 || ptype == 8) {
            ptype = 9;
        }
    }
    const int pct = std::min(pick(r_.climate_pop_percent, ptype) + (pollution_proof ? 25 : 0), 100);
    int v = td(static_cast<std::int64_t>(pct) * pick(r_.size_pop_base, size) + 50, 100);
    if (lay.people_of_empire(race) && s_.players.u8(race, pUnderground) != 0) {
        v += s16((size + 1) * 2);
    }
    return v;
}

// The colony's limit for a race: planet, climate and the population technology and building.
int Economy::colony_race_max_pop(int c, int race) const {
    int v = race_max_pop(s_.planets.u8(planet_of(c), 5), s_.colonies.u8(c, cEffectiveType), race);
    if (knows(owner(c), techPopPlus5)) {
        v += 5;
    }
    if (has_building(c, 15)) {
        v += 2;
    }
    return s16(v);
}

// Surplus food of unblockaded colonies goes to unblockaded colonies short of food, one unit per freighter capacity
// point, in four rounds (owner race first, then other races, flagged pops, whole upkeep). Writes colony +0xF3 (food
// received; minus the surplus for exporters) and player +0xB0 food balance, +0x3E shipped, +0x38 capacity left (or the
// shortfall). Sums are kept unwrapped and, with the original's tables, compared as 16-bit values at the same places as
// the original.
void Economy::food_shipping(int player) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    const int cap0 = s16(pl.u16(player, 0x36) - pl.i16(player, 0x40) * 5);
    int cap = cap0;
    std::vector<int> needy;
    std::int64_t need = 0;
    std::int64_t surplus = 0;
    for (int c = 0; c < s_.num_colonies; ++c) {
        if (col.i8(c, cOwner) != player || col.u8(c, cInactive) != 0 || production_blackout(c)) {
            continue;
        }
        const int d = col.u16(c, cFood) - col.u8(c, cFoodUpkeep);
        if (s16(d) < 0) {
            col.w16(c, cFoodReceived, 0);
            if (!blockaded(c)) {
                needy.push_back(c);
                need -= d;
            }
        } else {
            col.w16(c, cFoodReceived, -d);
            if (!blockaded(c)) {
                surplus += d;
            }
        }
    }
    // With the longer tables the sums leave 16 bits: compare them whole and stop at the end of a field (#1764).
    const auto amount = [this](std::int64_t value) {
        return longer_table(s_.ships) ? value : std::int64_t{s16(value)};
    };
    pl.w16(player, 0xB0, sum_held(s_.ships, surplus - need));
    OPENMOO2_LOG_TRACE("sim", "empire {}: food shipping, surplus {}, need {}, freighter capacity {}", player, surplus,
                       need, cap);
    // Enough food and freighters: every short colony is filled up.
    if (amount(surplus) >= amount(need) && cap >= amount(need)) {
        for (const int c : needy) {
            col.w16(c, cFoodReceived, col.u8(c, cFoodUpkeep) - col.u16(c, cFood));
        }
        pl.w16(player, 0x3E, need);
        pl.w16(player, 0x38, cap - need);
        return;
    }
    const std::int64_t surplus0 = surplus;
    const int n = static_cast<int>(needy.size());
    for (int round = 0; round < 4; ++round) {
        int i = 0;
        int misses = 0;
        while (s16(cap) > 0 && misses < n) {
            const int c = needy[static_cast<std::size_t>(i)];
            const int f = col.i16(c, cFoodReceived) + col.i16(c, cFood);
            bool short_of = false;
            switch (round) {
                case 0:
                    short_of = 2 * f < col.u8(c, cFoodGroup);
                    break;
                case 1:
                    short_of = 2 * f < col.u8(c, cFoodGroup) + col.u8(c, cFoodGroup + 1);
                    break;
                case 2:
                    short_of = 2 * f < col.u8(c, cFoodGroup) + col.u8(c, cFoodGroup + 1) + col.u8(c, cFoodGroup + 2);
                    break;
                default:
                    short_of = f < col.u8(c, cFoodUpkeep);
                    break;
            }
            if (amount(surplus) > 0 && short_of) {
                misses = 0;
                --surplus;
                --cap;
                col.w16(c, cFoodReceived, col.i16(c, cFoodReceived) + 1);
            } else {
                ++misses;
            }
            i = (i + 1) % n;
        }
    }
    const int shipped = s16(surplus0 - surplus);
    pl.w16(player, 0x3E, shipped);
    if (s16(cap) == 0) {
        pl.w16(player, 0x38, sum_held(s_.ships, shipped - std::min(amount(need), amount(surplus0))));
    } else {
        pl.w16(player, 0x38, cap0 - shipped);
    }
}

// Growth per race in thousands of a pop per turn (+0xC8 + 2 x race, the androids and natives behind them): starvation
// losses of pops that got no food or industry, then logistic growth sqrt(2000 x room x pops / max) x percent / 100.
void Economy::population_growth(int c) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    const auto clear = [&](int array) {
        for (int kind = 0; kind < lay.people_kinds(); ++kind) {
            col.w16_of(c, array, kind, 0);
        }
    };
    const int pop = col.u8(c, cPops);
    if (pop == 0) {
        clear(cGrowth);
        clear(cGrowthAcc);
        return;
    }
    if (production_blackout(c)) {
        clear(cGrowth);
        return;
    }
    const bool boom = colony_event(eventBoom, c);
    const bool plague = colony_event(eventPlague, c);
    int food2 = (col.i16(c, cFood) + col.i16(c, cFoodReceived)) * 2;
    int ind2 = col.i16(c, cIndustry) * 2;
    std::array<int, 4> left{col.u8(c, 0xFC), col.u8(c, 0xFD), col.u8(c, 0xFE), col.u8(c, 0xFF)};
    // feed the food groups in order (owner, other, flagged, special); what is left over is unfed
    for (int& g : left) {
        const int take = std::min(std::max(food2, 0), g);
        g -= take;
        food2 -= take;
    }
    const int f_own = left[0];
    const int f_other = left[1];
    const int f_flag = left[2];
    const int f_special = left[3];
    int i_own = col.u8(c, 0x100);
    int i_special = col.u8(c, 0x101);
    int i_other = col.u8(c, 0x102);
    int i_flag = col.u8(c, 0x103);
    int take = std::min(std::max(ind2, 0), i_own);
    i_own -= take;
    ind2 -= take;
    while (ind2 > 1 && i_special > 1) {
        ind2 -= 2;
        i_special -= 2;
    }
    take = std::min(std::max(ind2, 0), i_other);
    i_other -= take;
    ind2 -= take;
    take = std::min(std::max(ind2, 0), i_flag);
    i_flag -= take;
    clear(cGrowth);
    // Losses of the unfed: the owner's race, the androids, the other races by their share, the natives.
    const int own = owner(c);
    const int unfed_own = i_own + f_own;
    col.w16_of(c, cGrowth, own, unfed_own > 0 ? -25 * unfed_own : 0);
    col.w16_of(c, cGrowth, lay.android(), i_special > 0 ? -500 * i_special : 0);
    const int unfed_other = f_flag + f_other + i_flag + i_other;
    if (unfed_other > 0) {
        const int div = col.u8(c, 0xFE) + col.u8(c, 0xFD) + col.u8(c, 0x103) + col.u8(c, 0x102);
        for (int r = 0; r < s_.num_players; ++r) {
            if (r != own) {
                const int share =
                    td(static_cast<std::int64_t>(col.u8_of(c, cFoodByRace, r) + col.u8_of(c, cIndustryByRace, r)) *
                           -25 * unfed_other,
                       div);
                col.w16_of(c, cGrowth, r, col.i16_of(c, cGrowth, r) + share);
            }
        }
    }
    col.w16_of(c, cGrowth, lay.native(), f_special > 0 ? -25 * f_special : 0);
    // Growth of each player race with pops here.
    std::array<int, 16> count{};
    std::array<int, 16> flagged{};
    for (const std::uint32_t p : pops(c)) {
        ++count[p & 0xF];
        if (((p >> 8) & 4) != 0) {
            ++flagged[p & 0xF];
        }
    }
    for (int r = s_.num_players - 1; r >= 0; --r) {
        if (count[static_cast<std::size_t>(r)] == 0) {
            continue;
        }
        const int n = count[static_cast<std::size_t>(r)];
        const int limit = colony_race_max_pop(c, r);
        int grow = 0;
        if (limit > pop && pop < kPopPlaces) {  // no growth towards a place that is not there (#1764)
            int pct = s_.players.i8(r, pGrowthPick) + 100;
            if (knows(own, techGrowth50)) {
                pct += 50;
            } else if (knows(own, techGrowth25)) {
                pct += 25;
            }
            const int lid = colony_officer(c);
            if (lid != -1) {
                const int sk = s_.leaders.u8(lid, 0x2B);
                if ((sk & 8) != 0) {
                    pct += (officer_level(lid) + 1) * 15;
                } else if ((sk & 4) != 0) {
                    pct += (officer_level(lid) + 1) * 10;
                }
            }
            const int extra = has_building(c, 10) ? td(static_cast<std::int64_t>(n) * 100, pop) : 0;
            if (boom) {
                pct += 100;
            }
            if (plague) {
                pct -= 200;
            }
            if (col.i16(c, cQueue0) == -3) {  // housing in the first queue slot
                pct += td(static_cast<std::int64_t>(col.i16(c, cIndustry) - col.u8(c, cIndustryUpkeep)) * 40, pop);
            }
            const int fl = flagged[static_cast<std::size_t>(r)];
            if (r != own && fl > 0) {
                if (pct > 0 && col.u8(c, cIntegrationState) == 0) {
                    pct = td(static_cast<std::int64_t>(n - fl) * pct, n);
                }
            } else if (is_ai(own)) {
                pct += s_.difficulty;
            }
            const int root = int_sqrt(tdiv(static_cast<std::int64_t>(limit - pop) * n * 2000, limit));
            grow = extra + td(static_cast<std::int64_t>(root) * pct, 100);
        }
        col.w16_of(c, cGrowth, r, col.i16_of(c, cGrowth, r) + grow);
        OPENMOO2_LOG_TRACE("sim", "colony {}: race {} grows by {}/1000 ({} of at most {})", c, r, grow, n, limit);
    }
}

// +0x0B: index (0 food, 1 industry, 2 research) of the largest of the three if it is more than half of their sum, else
// 0xFF.
void Economy::specialty(int c) {
    auto& col = s_.colonies;
    int best_i = 0;
    int best = 0;
    int total = 0;
    for (int i = 0; i < 3; ++i) {
        const int v = col.i16(c, cFood + 2 * i);
        total += v;
        if (s16(best) < v) {
            best_i = i;
            best = v;
        }
    }
    col.w8(c, cSpecialty, td(s16(total), 2) < s16(best) ? best_i : 0xFF);
}

}  // namespace openmoo2::sim
