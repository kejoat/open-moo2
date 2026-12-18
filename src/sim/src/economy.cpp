// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: state helpers, lookups and the per-colony step (docs/re/economy.md "Colony step").
#include "openmoo2/sim/economy.hpp"

#include <algorithm>
#include <array>
#include <ranges>

#include "economy_internal.hpp"

namespace openmoo2::sim {
using namespace econ;

// ---- state ------------------------------------------------------------------------------------------------------
void EconomyState::apply_load_fixups() {
    for (int i = 0; i < kPlayerSlotCount; ++i) {
        const int old = players.u16(i, 0x2E);
        if (old != 0) {
            players.w16(i, 0x2E, 0);
            players.w32(i, 0x1EB, old);
        }
    }
    for (int i = 0; i < num_players; ++i) {
        for (int k = 0; k < num_players; ++k) {
            players.w8(i, 0x897 + k, 0xFF);
        }
    }
}

std::uint32_t EconomyState::faults() const noexcept {
    return colonies.faults() + planets.faults() + stars.faults() + leaders.faults() + players.faults() +
           events.faults() + ships.faults();
}

// ---- lookups ----------------------------------------------------------------------------------------------------
std::vector<std::uint32_t> Economy::pops(int c) const {
    std::vector<std::uint32_t> out;
    const int n = s_.colonies.u8(c, cPops);
    out.reserve(static_cast<std::size_t>(n));
    for (int k = 0; k < n; ++k) {
        out.push_back(s_.colonies.u32(c, cPopList + 4 * k));
    }
    return out;
}

bool Economy::event_active(int rec) const {
    const int st = s_.events.u8(rec, 1);
    return st == 2 || st == 4 || st == 6;
}

bool Economy::production_blackout(int c) const {
    return event_active(eventBlackout) && star_of(c) == event_target(eventBlackout);
}

bool Economy::blockaded(int c) const {
    return ((s_.stars.u8(star_of(c), 0x2A) >> owner(c)) & 1) != 0;
}

bool Economy::research_stopped(int c) const {
    const int plague = s_.events.u8(eventPlague, 1);
    if ((plague == 2 || plague == 6) && event_target(eventPlague) == c) {
        return true;
    }
    const int stop = s_.events.u8(eventResearchStop, 1);
    return (stop == 2 || stop == 6) && event_target(eventResearchStop) == star_of(c);
}

// Leader id governing the colony's star for its owner (-1 none); a leader with +0x37 set does not count.
int Economy::colony_officer(int c) const {
    int lid = s_.stars.i8(star_of(c), 0x42 + owner(c));
    if (lid != -1 && s_.leaders.u8(lid, 0x37) != 0) {
        lid = -1;
    }
    return lid;
}

int Economy::officer_level(int leader) const {
    bool famous = false;
    if (leader != 66) {
        famous = s_.players.u8(s_.leaders.i8(leader, 0x3A), pFamous) != 0;
    }
    return std::min(leader_level(s_.leaders.u16(leader, 0x24), famous), 5);
}

// Production factor in quarters (4 = no penalty) for a pop of `race` on the colony's planet.
int Economy::gravity_factor(int c, int race, int fallback) const {
    if (has_building(c, 25) || race >= 8) {
        return 4;
    }
    const int grav = s_.planets.u8(planet_of(c), 6);
    if (grav == 0) {
        return s_.players.u8(race, pLightGravity) == 0 ? 3 : 4;
    }
    if (grav == 1) {
        return s_.players.u8(race, pLightGravity) != 0 ? 3 : 4;
    }
    if (grav == 2) {
        return s_.players.u8(race, pHeavyGravity) == 0 ? 2 : 4;
    }
    return fallback;
}

int Economy::food_per_farmer_x2(int c, int player) const {
    int v = s_.planets.u8(planet_of(c), 0x0B) * 2;
    if (v == 0 && knows(player, techFoodOnBarren)) {
        v = 2;
    }
    if (v != 0) {
        if (has_building(c, 46)) {
            v += 4;
        }
        if (has_building(c, 4)) {
            v += 2;
        }
    }
    return s16(v);
}

int Economy::industry_per_worker(int c, int player) const {
    int v = pick(r_.mineral_industry, s_.planets.u8(planet_of(c), 0x0A));
    v += (has_building(c, 4) ? 1 : 0) + (has_building(c, 7) ? 1 : 0) + (has_building(c, 36) ? 2 : 0) +
         (has_building(c, 12) ? 3 : 0);
    if (knows(player, techIndustryPlus1)) {
        v += 1;
    }
    return v;
}

int Economy::research_per_scientist(int c) const {
    int v = has_building(c, 4) ? 4 : 3;
    v += (has_building(c, 30) ? 2 : 0) + (has_building(c, 19) ? 3 : 0) + (has_building(c, 35) ? 1 : 0);
    const int special = s_.planets.u8(planet_of(c), 0x0F);
    if (special == 10) {
        v += 2;
    } else if (special == 11) {
        v += 5;
    }
    return v;
}

namespace {
// Base value of one pop's job output before the factors (food in half units): the colony's value plus the race bonus.
}  // namespace

int Economy::race_base(int c, int job, int race) const {
    JobMemory& memory = s_.job_memory;
    if (!memory.on || race < 0 || race >= 10 || (job == jobFood && s_.colonies.u8(c, cFoodPerFarmer) == 0)) {
        return fresh_race_base(c, job, race);  // a colony without farming does not touch the food set
    }
    JobMemory::Set& set = memory.sets[static_cast<std::size_t>(job)];
    if (set.colony != c || set.empire != owner(c)) {
        set = JobMemory::Set{c, owner(c), {}};
    }
    auto& value = set.value[static_cast<std::size_t>(race)];
    if (!value) {
        value = static_cast<std::int8_t>(fresh_race_base(c, job, race));
    }
    return *value;
}

int Economy::fresh_race_base(int c, int job, int race) const {
    int v = 0;
    const auto& col = s_.colonies;
    const auto& pl = s_.players;
    if (job == jobFood) {
        const int base = col.u8(c, cFoodPerFarmer);
        if (base < 1) {
            v = base;
        } else {
            int bonus = 0;
            int water_dweller = 0;
            if (race == 8) {
                bonus = 6;
            } else if (race == 9) {
                bonus = 4;
            } else if (race < 8) {
                bonus = pl.i8(race, pFoodPick);
                if (pl.u8(race, pWaterDweller) != 0) {
                    const int t = col.u8(c, cEffectiveType);
                    if (t == 4 || t == 6) {
                        water_dweller = (pick(r_.climate_food, 8) - pick(r_.climate_food, t)) * 2;
                    } else if (t == 5 || t == 8) {
                        water_dweller = (pick(r_.climate_food, 9) - pick(r_.climate_food, t)) * 2;
                    }
                }
            }
            v = base + bonus + water_dweller;
        }
    } else if (job == jobIndustry) {
        const int base = col.u8(c, cIndustryPerWorker);
        v = race < 8 ? base + pl.i8(race, pIndustryPick) : base + (race == 8 ? 3 : 0);
    } else {
        const int base = col.u8(c, cResearchPerScientist);
        if (race < 8) {
            const int extra = (race == owner(c) && knows(race, techResearchPlus1)) ? 1 : 0;
            v = base + pl.i8(race, pResearchPick) + extra;
        } else {
            v = base + (race == 8 ? 3 : 0);
        }
    }
    return s16(v);
}

int Economy::pop_base(int c, int job, int race) const {
    const int v = race_base(c, job, race);
    const int floor = (job != jobFood || s_.colonies.u8(c, cFoodPerFarmer) != 0) ? 1 : 0;
    return std::max(v, floor);
}

// Output of all pops working `job` (food in whole food from half units; industry; research).
int Economy::job_output(int c, int job) const {
    const int own = owner(c);
    const bool block = ((s_.stars.u8(star_of(c), 0x2A) >> own) & 1) != 0;
    const int gov = s_.players.i8(own, pGovernment);
    const bool morale_applies = gov / 2 != 3;
    int officer = 0;
    const int lid = colony_officer(c);
    if (lid != -1) {
        const int sa = s_.leaders.u8(lid, 0x2A);
        const int sb = s_.leaders.u8(lid, 0x2B);
        int strong = 0;
        int weak = 0;
        if (job == jobFood) {
            strong = sa & 8;
            weak = sa & 4;
        } else if (job == jobIndustry) {
            strong = sb & 2;
            weak = sb & 1;
        } else {
            strong = sb & 0x20;
            weak = sb & 0x10;
        }
        if (strong != 0) {
            officer = (officer_level(lid) + 1) * 3;
        } else if (weak != 0) {
            officer = (officer_level(lid) + 1) * 2;
        }
    }
    const int morale = s_.colonies.i8(c, cMorale);
    std::int64_t total = 0;
    const auto list = pops(c);
    for (const std::uint32_t p : std::views::reverse(list)) {
        if (((p >> 8) & 2) == 0 || ((p >> 7) & 3) != static_cast<std::uint32_t>(job)) {
            continue;
        }
        const int race = static_cast<int>(p & 0xF);
        const int grav_pen = 4 - gravity_factor(c, race, 0x256);
        const int base = s16(pop_base(c, job, race));
        std::int64_t s = static_cast<std::int64_t>(base) * 20 - static_cast<std::int64_t>(grav_pen) * base * 5 +
                         static_cast<std::int64_t>(base) * officer;
        if (((p >> 8) & 4) != 0) {
            s -= static_cast<std::int64_t>(base) * 5;
        }
        if (morale_applies && (job == jobIndustry || race != 8)) {
            s += static_cast<std::int64_t>(base) * morale;
        }
        if (job <= jobIndustry) {
            const int g = gov == 6 ? 10 : (gov == 7 ? 20 : 0);
            s += static_cast<std::int64_t>(g) * base;
            if (block) {
                s -= static_cast<std::int64_t>(base) * 10;
            }
        } else {
            int g = 0;
            switch (gov) {
                case 0:
                    g = -10;
                    break;
                case 1:
                    g = -5;
                    break;
                case 4:
                    g = 10;
                    break;
                case 5:
                    g = 15;
                    break;
                default:
                    break;
            }
            s += static_cast<std::int64_t>(g) * base;
        }
        if (is_ai(own)) {
            s += pick(r_.ai_production_bonus, s_.difficulty);
        }
        if (s > 0) {
            total += s;
        }
    }
    return job == jobFood ? td(total + 20, 40) : td(total + 10, 20);
}

// ---- the per-colony steps, in the original's order ---------------------------------------------------------------
void Economy::environment(int c) {
    int t = s_.planets.u8(planet_of(c), 8);
    if (t == 1 && (has_building(c, 23) || has_building(c, 24) || has_building(c, 28))) {
        t = 2;
    }
    s_.colonies.w8(c, cEffectiveType, t);
    s_.colonies.w8(c, cHasFood, food_per_farmer_x2(c, owner(c)) != 0 ? 0xFF : 0);
}

int Economy::mixed_race_penalty(int c) const {
    if (s_.colonies.u8(c, cPops) < 2 || has_building(c, 1)) {
        return 0;
    }
    int first = -1;
    const auto list = pops(c);
    for (const std::uint32_t word : std::views::reverse(list)) {
        const int r = static_cast<int>(word & 0xF);
        if (r >= 8) {
            continue;
        }
        if (first == -1) {
            first = r;
        } else if (r != first) {
            return -4;
        }
    }
    return 0;
}

void Economy::morale(int c) {
    const int own = owner(c);
    const int gov = s_.players.i8(own, pGovernment);
    const int cls = gov / 2;
    const int mixed = mixed_race_penalty(c);
    int m = pick(r_.government_morale, gov);
    if (cls != 3) {
        int leader = 0;
        const int lid = colony_officer(c);
        if (lid != -1) {
            const int sk = s_.leaders.u8(lid, 0x2B);
            if ((sk & 0x80) != 0) {
                leader = td(officer_level(lid) * 3 + 4, 2);
            } else if ((sk & 0x40) != 0) {
                leader = officer_level(lid) + 1;
            }
        }
        m += (has_building(c, 20) ? 4 : 0) + (knows(own, techMoralePlus4) ? 4 : 0);
        m += (has_building(c, 31) ? 6 : 0) + leader + mixed;
        if (cls <= 1 && knows(own, techMoraleLowGov)) {
            m += 2;
        }
        if (has_building(c, 22) || has_building(c, 2)) {
            m += pick(r_.barracks_morale, gov);
        }
        const int cap = s_.players.i16(own, pCapitalPlanet);
        if (cap == -1 || s_.colonies.u8(s_.planets.i16(cap, 0), cBuildings + 9) == 0) {
            m += pick(r_.no_capital_morale, cls);
        }
    }
    s_.colonies.w8(c, cMorale, m);
}

// Pop upkeep in half units: food (+0xEF, groups +0xFC..+0xFF, per race +0x104) or industry (+0xF0, groups
// +0x100..+0x103, per race +0x10C). Group order: owner race, others, others flagged, special race.
void Economy::upkeep_groups(int c, bool food) {
    auto& col = s_.colonies;
    const int grp_own = food ? 0xFC : 0x100;
    const int grp_other = food ? 0xFD : 0x102;
    const int grp_flag = food ? 0xFE : 0x103;
    const int grp_special = food ? 0xFF : 0x101;
    const int race_base = food ? cFoodByRace : cIndustryByRace;
    const int out = food ? cFoodUpkeep : cIndustryUpkeep;
    const int special_race = food ? 9 : 8;
    if (production_blackout(c)) {
        col.w8(c, out, 0);
        return;
    }
    for (int k = 0; k < 8; ++k) {
        col.w8(c, race_base + k, 0);
    }
    for (const int o : {grp_own, grp_other, grp_flag, grp_special}) {
        col.w8(c, o, 0);
    }
    const int own = owner(c);
    const auto add = [&col, c](int o, int v) { col.w8(c, o, col.u8(c, o) + v); };
    for (const std::uint32_t p : pops(c)) {
        const int race = static_cast<int>(p & 0xF);
        const bool flagged = ((p >> 10) & 1) != 0;
        if (race < 8) {
            int v = 0;
            if (s_.players.u8(race, pHalfUpkeep) != 0) {
                v = 1;
            } else if (food) {
                v = s_.players.u8(race, pNoFoodUpkeep) != 0 ? 0 : 2;
            }
            add(race == own ? grp_own : (flagged ? grp_flag : grp_other), v);
            add(race_base + race, v);
        } else if (race == special_race) {
            add(grp_special, 2);
        }
    }
    int total = 0;
    for (const int o : {grp_own, grp_other, grp_flag, grp_special}) {
        total += col.u8(c, o);
    }
    col.w8(c, out, td(total + 1, 2));
}

void Economy::industry_production(int c) {
    auto& col = s_.colonies;
    col.w8(c, cAiBonus, 0);
    const int pop = col.u8(c, cPops);
    if (pop == 0 || production_blackout(c)) {
        col.w16(c, cIndustry, 0);
        return;
    }
    const int jobs = s16(job_output(c, jobIndustry));
    const int flat = (has_building(c, 7) ? 5 : 0) + (has_building(c, 36) ? 10 : 0) + (has_building(c, 12) ? 15 : 0);
    const int deep = has_building(c, 34) ? pick(r_.deep_mining_bonus, s_.planets.u8(planet_of(c), 0x0A)) : 0;
    int extra = 0;
    if (has_building(c, 33)) {
        extra = pop;
        col.w8(c, cAiBonus, pop);
    }
    const int own = owner(c);
    if (is_ai(own)) {
        col.w8(c, cAiBonus, col.u8(c, cAiBonus) + td(static_cast<std::int64_t>(s_.difficulty) * pop + 4, 8));
    }
    int total = jobs + flat + deep + extra;
    if (has_building(c, 13)) {
        col.w16(c, cPollution, 0);
    } else {
        const int lid = colony_officer(c);
        int tol = pick(r_.pollution_tolerance, s_.planets.u8(planet_of(c), 5));
        if (knows(own, techPollutionX2)) {
            tol *= 2;
        }
        int p = jobs + deep;
        if (has_building(c, 32)) {
            p = td(p + 1, 2);
        }
        if (has_building(c, 5)) {
            p = td(p + 3, 4);
        }
        if (lid != -1) {
            const int sk = s_.leaders.u8(lid, 0x2A);
            int pct = 0;
            if ((sk & 2) != 0) {
                pct = (officer_level(lid) + 1) * 15;
            } else if ((sk & 1) != 0) {
                pct = (officer_level(lid) + 1) * 10;
            }
            p -= td(static_cast<std::int64_t>(pct) * p, 100);
        }
        p = td(p - tol + 1, 2);
        if (p > 0) {
            int pollution_proof = 0;
            for (const std::uint32_t q : pops(c)) {
                const int r = static_cast<int>(q & 0xF);
                if ((r < 8 && s_.players.u8(r, pPollutionProof) != 0) || r == 8) {
                    ++pollution_proof;
                }
            }
            if (pollution_proof != 0) {
                p = td(td(pop, 2) + static_cast<std::int64_t>(p) * (pop - pollution_proof), pop);
            }
        }
        if (p > 0) {
            total -= p;
        } else {
            p = 0;
        }
        col.w16(c, cPollution, p);
    }
    col.w16(c, cIndustry, total);
}

void Economy::food_production(int c) {
    auto& col = s_.colonies;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        col.w16(c, cFood, 0);
        return;
    }
    int v = col.u8(c, cFoodPerFarmer) != 0 ? s16(job_output(c, jobFood)) : 0;
    v += (has_building(c, 21) ? 2 : 0) + (has_building(c, 43) ? 4 : 0);
    col.w16(c, cFood, v);
}

// Building 16: surplus industry feeds food-short pop groups, 2 industry per food (16-bit arithmetic).
void Economy::replicators(int c) {
    auto& col = s_.colonies;
    col.w8(c, cReplicated, 0);
    if (!has_building(c, 16)) {
        return;
    }
    // Sum of `n` consecutive group bytes from `first`.
    const auto sum = [&col, c](int first, int n) {
        int t = 0;
        for (int k = 0; k < n; ++k) {
            t += col.u8(c, first + k);
        }
        return t;
    };
    int ind2 = s16(col.u16(c, cIndustry) * 2);
    int food2 = s16(col.u16(c, cFood) * 2);
    int moved = 0;
    // Four steps feed the groups in order: owner race, + other races, + flagged, + special race; each step may only
    // use industry above the industry upkeep of the groups fed so far. ind2 shrinks by t / 2 per step, the original's
    // own bookkeeping (the final industry loss is the full `moved`); the last step does not update ind2 and food2.
    constexpr std::array<int, 4> ind_count{1, 3, 4, 4};  // industry groups from +0x100: owner, special, other, flagged
    for (int k = 0; k < 4; ++k) {
        const int avail = td(s16(ind2 - sum(0x100, ind_count[static_cast<std::size_t>(k)])), 2);
        if (avail <= 0) {
            break;
        }
        const int need = td(s16(sum(0xFC, k + 1) - food2) + 1, 2);
        if (need > 0) {
            const int t = td(std::min(2 * need, avail), 2) * 2;
            moved += t;
            if (k < 3) {
                food2 = s16(food2 + t);
                ind2 = s16(ind2 - td(t, 2));
            }
        }
    }
    moved = s16(moved);
    col.w8(c, cReplicated, td(moved, 2));
    col.w16(c, cIndustry, col.u16(c, cIndustry) - moved);
    col.w16(c, cFood, col.i16(c, cFood) + td(moved, 2));
}

void Economy::research_production(int c) {
    auto& col = s_.colonies;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        col.w16(c, cResearch, 0);
        return;
    }
    int v = s16(job_output(c, jobResearch));
    v += (has_building(c, 35) ? 5 : 0) + (has_building(c, 30) ? 10 : 0) + (has_building(c, 19) ? 15 : 0) +
         (has_building(c, 6) ? 30 : 0);
    col.w16(c, cResearch, v);
}

void Economy::industry_to_tax(int c) {
    auto& col = s_.colonies;
    const int x = col.i16(c, cIndustry) - col.u8(c, cIndustryUpkeep);
    if (x <= 0) {
        col.w16(c, cTax, 0);
        return;
    }
    const int tax = td(static_cast<std::int64_t>(s_.players.u8(owner(c), pTaxPercent)) * x, 100);
    col.w16(c, cTax, tax);
    col.w16(c, cIndustry, col.u16(c, cIndustry) - tax);
}

void Economy::bc_production(int c) {
    auto& col = s_.colonies;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        col.w16(c, cBc, 0);
        return;
    }
    const int own = owner(c);
    const int lid = colony_officer(c);
    int rate = s_.players.i8(own, pTaxPick) * 2 + 4;
    int taxpayers = 0;
    for (const std::uint32_t p : pops(c)) {
        if ((p & 0xF) < 8) {
            ++taxpayers;
        }
    }
    if (is_ai(own)) {
        rate += pick(r_.ai_tax_bonus, s_.difficulty);
    }
    const int tax = td(static_cast<std::int64_t>(taxpayers) * rate + 2, 4);
    int mor = 0;
    if (taxpayers > 0 && s_.players.i8(own, pGovernment) / 2 != 3) {
        const int m = col.i8(c, cMorale) * tax;
        mor = m >= 0 ? td(m + 10, 20) : -td(10 - m, 20);
    }
    const int sp = s_.planets.u8(planet_of(c), 0x0F);
    const int special = sp == 4 ? 5 : (sp == 5 ? 10 : 0);
    int trade = 0;
    const int q0 = col.u16(c, cQueue0);
    if (q0 == 0xFFDB || q0 == 0xFFFE || q0 == 0xFFFF) {
        const int surplus = col.i16(c, cIndustry) - col.u8(c, cIndustryUpkeep);
        if (surplus > 0) {
            trade = s_.players.u8(own, pTradePick) != 0 ? surplus : td(surplus + 1, 2);
        }
    }
    const int b = tax + special;
    const int tech = knows(own, techTaxHalf) ? td(b, 2) : 0;
    const int b29 = has_building(c, 29) ? b : 0;
    const int b39 = has_building(c, 39) ? td(b, 2) : 0;
    const int gov = s_.players.u8(own, pGovernment);
    const int govb = gov == 4 ? td(b, 2) : (gov == 5 ? td(static_cast<std::int64_t>(b) * 3, 4) : 0);
    int off = 0;
    if (lid != -1) {
        const int sk = s_.leaders.u8(lid, 0x2A);
        if ((sk & 0x20) != 0) {
            off = td(static_cast<std::int64_t>(b) * (officer_level(lid) + 1) * 3 + 10, 20);
        } else if ((sk & 0x10) != 0) {
            off = td(static_cast<std::int64_t>(officer_level(lid) + 1) * b + 5, 10);
        }
    }
    const int total = tax + mor + special + trade + tech + b29 + b39 + govb + off + col.u16(c, cTax);
    col.w16(c, cBc, total);
}

void Economy::bc_upkeep(int c) {
    auto& col = s_.colonies;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        col.w8(c, cBcUpkeep, 0);
    } else {
        std::int64_t s = 0;
        for (std::size_t b = 0; b < kEconomyBuildingIds; ++b) {
            if (has_building(c, static_cast<int>(b))) {
                s += r_.building_upkeep[b];
            }
        }
        const std::int64_t v = (s * 100 + static_cast<std::int64_t>(col.u8(c, cReplicated)) * 100) *
                               (100 + pick(r_.maintenance_percent, col.u8(c, cEffectiveType)));
        col.w8(c, cBcUpkeep, tdiv(v + 5000, 10000));
    }
    col.w16(c, cBcNetNegated, col.u8(c, cBcUpkeep) - col.u16(c, cBc));
}

// The original's per-colony step before imports (food, industry, research, BC and upkeep fields).
void Economy::colony_pass(int c) {
    auto& col = s_.colonies;
    for (int o = 0xEF; o < 0xF3; ++o) {
        col.w8(c, o, 0);
    }
    col.w8(c, cFoodPerFarmer, food_per_farmer_x2(c, owner(c)));
    environment(c);
    col.w8(c, cIndustryPerWorker, industry_per_worker(c, owner(c)));
    col.w8(c, cResearchPerScientist, research_per_scientist(c));
    morale(c);
    upkeep_groups(c, false);
    industry_production(c);
    food_production(c);
    upkeep_groups(c, true);
    replicators(c);
    const int f0 = col.u8(c, cIndustryUpkeep);
    const int e9 = col.i16(c, cIndustry);
    col.w16(c, cIndustryUsed, f0 < e9 ? f0 : e9);
    research_production(c);
    industry_to_tax(c);
    bc_production(c);
    bc_upkeep(c);
}

std::vector<int> Economy::live_colonies() const {
    std::vector<int> out;
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.u8(c, cOwner) != 0xFF && s_.colonies.u8(c, cInactive) == 0) {
            out.push_back(c);
        }
    }
    return out;
}

}  // namespace openmoo2::sim
