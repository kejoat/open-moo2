// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: state helpers, lookups and the per-colony step (docs/re/economy.md "Colony step").
#include "openmoo2/sim/economy.hpp"

#include <algorithm>
#include <array>
#include <ranges>

#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/kept16.hpp"
#include "openmoo2/sim/rule_numbers.hpp"

namespace openmoo2::sim {
using namespace econ;

// ---- state ------------------------------------------------------------------------------------------------------
void EconomyState::apply_load_fixups() {
    OPENMOO2_LOG_TRACE("sim", "load fix-ups for {} empires", num_players);
    for (int i = 0; i < players.count(); ++i) {
        const int old = players.u16(i, 0x2E);
        if (old != 0) {
            players.w16(i, 0x2E, 0);
            players.w32(i, 0x1EB, old);
        }
    }
    for (int i = 0; i < num_players; ++i) {
        for (int k = 0; k < num_players; ++k) {
            players.w8_of(i, 0x897, k, 0xFF);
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

// Event states 2, 4 and 6 are running events.
bool Economy::event_active(int rec) const {
    const int st = s_.events.u8(rec, 1);
    return st == 2 || st == 4 || st == 6;
}

bool Economy::production_blackout(int c) const {
    return event_active(eventBlackout) && star_of(c) == event_target(eventBlackout);
}

bool Economy::blockaded(int c) const {
    return s_.stars.mask_has(star_of(c), 0x2A, owner(c));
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
    int lid = s_.stars.i8_of(star_of(c), 0x42, owner(c));
    if (lid != -1 && s_.leaders.u8(lid, 0x37) != 0) {
        lid = -1;
    }
    return lid;
}

// Level by experience (+0x24), 0..5; one leader never gets the famous bonus.
int Economy::officer_level(int leader) const {
    bool famous = false;
    if (leader != r_.no_famous_leader) {
        famous = s_.players.u8(s_.leaders.i8(leader, 0x3A), pFamous) != 0;
    }
    return leader_level(r_, s_.leaders.u16(leader, 0x24), famous);
}

// Production factor in quarters (4 = no penalty) for a pop of `race` on the colony's planet.
int Economy::gravity_factor(int c, int race, int fallback) const {
    if (has_building(c, 25) || !layout_of(s_.players).people_of_empire(race)) {
        return 4;
    }
    return gravity_quarters(s_.planets.u8(planet_of(c), 6), s_.players.u8(race, pLightGravity) != 0,
                            s_.players.u8(race, pHeavyGravity) != 0, fallback);
}

// Every reader of a building's row comes through here or building_parts: most numbers are 0, so few flags are read.
int Economy::buildings_give(int c, const BuildingRow& row) const {
    int sum = 0;
    for (std::size_t b = 0; b < row.size(); ++b) {
        if (row[b] != 0 && has_building(c, static_cast<int>(b))) {
            sum += row[b];
        }
    }
    return sum;
}

std::vector<std::pair<int, int>> Economy::building_parts(int c, const BuildingRow& row) const {
    std::vector<std::pair<int, int>> out;
    for (std::size_t b = row.size(); b-- > 0;) {
        if (row[b] != 0 && has_building(c, static_cast<int>(b))) {
            out.emplace_back(static_cast<int>(b), row[b]);
        }
    }
    return out;
}

// What one inhabitant makes before his race counts. The record has a byte for it and the job memory one with a sign, so
// a mod's numbers stop where the race still fits above them.
int Economy::each(int v) const noexcept {
    constexpr int kMostEach = 100;
    return r_.stop_sums ? std::min(v, kMostEach) : v;
}

// Planet's food plus food technology and buildings, in half units.
int Economy::food_per_farmer_x2(int c, int player) const {
    int v = s_.planets.u8(planet_of(c), 0x0B) * 2;
    if (v == 0 && knows(player, techFoodOnBarren)) {
        v = r_.tech_barren_food;
    }
    if (v != 0) {
        v += buildings_give(c, r_.building_farmer_food);
    }
    return each(s16(v));
}

int Economy::industry_per_worker(int c, int player) const {
    int v = pick(r_.mineral_industry, s_.planets.u8(planet_of(c), 0x0A));
    v += buildings_give(c, r_.building_worker_industry);
    if (knows(player, techIndustryPlus1)) {
        v += r_.tech_worker_industry;
    }
    return each(v);
}

// The basis, research buildings and the planet's special.
int Economy::research_per_scientist(int c) const {
    return each(r_.scientist_research + buildings_give(c, r_.building_scientist_research) +
                r_.research_of_special(s_.planets.u8(planet_of(c), 0x0F)));
}

// See the header.
JobMemory memory_after_all_colonies(const EconomyState& state, const EconomyRules& rules) {
    EconomyState copy = state;
    copy.job_memory = JobMemory{.on = true, .sets = {}};
    Economy economy(copy, rules);
    if (const std::vector<int> live = economy.live_colonies(); !live.empty()) {
        economy.colony_pass(live.back());
    }
    return copy.job_memory;
}

// Base value of one pop's job output before the factors (food in half units): the colony's value plus the race bonus.
int Economy::race_base(int c, int job, int race) const {
    const int fresh = fresh_race_base(c, job, race);
    if (job == jobFood && s_.colonies.u8(c, cFoodPerFarmer) == 0) {
        return fresh;  // a colony without farming does not touch the food set
    }
    return remembered_job_value(c, job, owner(c), race, fresh);
}

int Economy::remembered_job_value(int c, int job, int empire, int race, int fresh) const {
    JobMemory& memory = s_.job_memory;
    if (!memory.on || race < 0 || race >= layout_of(s_.players).people_kinds()) {
        return fresh;
    }
    JobMemory::Set& set = memory.sets[static_cast<std::size_t>(job)];
    if (set.colony != c || set.empire != empire) {
        set = JobMemory::Set{c, empire, {}};
    }
    auto& value = set.value[static_cast<std::size_t>(race)];
    if (!value) {
        value = static_cast<std::int8_t>(fresh);
    }
    return *value;
}

int Economy::fresh_race_base(int c, int job, int race) const {
    const EmpireLayout& lay = layout_of(s_.players);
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
            if (race == lay.android()) {
                bonus = r_.android_work[jobFood];
            } else if (race == lay.native()) {
                bonus = r_.native_food;
            } else if (lay.people_of_empire(race)) {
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
        v = lay.people_of_empire(race) ? base + pl.i8(race, pIndustryPick)
                                       : base + (race == lay.android() ? r_.android_work[jobIndustry] : 0);
    } else {
        const int base = col.u8(c, cResearchPerScientist);
        if (lay.people_of_empire(race)) {
            const int extra = (race == owner(c) && knows(race, techResearchPlus1)) ? r_.tech_scientist_research : 0;
            v = base + pl.i8(race, pResearchPick) + extra;
        } else {
            v = base + (race == lay.android() ? r_.android_work[jobResearch] : 0);
        }
    }
    return s16(r_.stop_sums ? std::min(v, 127) : v);
}

int Economy::pop_base(int c, int job, int race) const {
    const int v = race_base(c, job, race);
    const int floor = (job != jobFood || s_.colonies.u8(c, cFoodPerFarmer) != 0) ? 1 : 0;
    return std::max(v, floor);
}

// Output of all pops working `job` (food in whole food from half units; industry; research).
int Economy::job_output(int c, int job) const {
    const int own = owner(c);
    const bool block = s_.stars.mask_has(star_of(c), 0x2A, own);
    const int gov = s_.players.i8(own, pGovernment);
    const bool morale_applies = gov / 2 != 3;
    const int officer = job_officer_share(c, job);
    const int morale = s_.colonies.i8(c, cMorale);
    const int government = r_.government_work(job, gov);
    std::int64_t total = 0;
    const auto list = pops(c);
    // Each working pop in twentieths: base, gravity, officer, morale, government, blockade, AI bonus.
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
        if (morale_applies && (job == jobIndustry || race != layout_of(s_.players).android())) {
            s += static_cast<std::int64_t>(base) * morale;
        }
        s += static_cast<std::int64_t>(government) * base;
        if (job <= jobIndustry && block) {
            s -= static_cast<std::int64_t>(base) * 10;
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

// Less morale with colonists of different player races and no building 1.
int Economy::mixed_race_penalty(int c) const {
    if (s_.colonies.u8(c, cPops) < 2 || has_building(c, 1)) {
        return 0;
    }
    int first = -1;
    const auto list = pops(c);
    for (const std::uint32_t word : std::views::reverse(list)) {
        const int r = static_cast<int>(word & 0xF);
        if (!layout_of(s_.players).people_of_empire(r)) {
            continue;
        }
        if (first == -1) {
            first = r;
        } else if (r != first) {
            return r_.mixed_races_morale;
        }
    }
    return 0;
}

void Economy::morale(int c) {
    // One signed byte: a mod's values stop at its ends instead of turning bad morale into good (#2260).
    s_.colonies.w8(c, cMorale, morale_breakdown(c).counted());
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
    const int special_race = food ? layout_of(s_.players).native() : layout_of(s_.players).android();
    if (production_blackout(c)) {
        col.w8(c, out, 0);
        return;
    }
    for (int k = 0; k < layout_of(s_.players).slots; ++k) {
        col.w8_of(c, race_base, k, 0);
    }
    for (const int o : {grp_own, grp_other, grp_flag, grp_special}) {
        col.w8(c, o, 0);
    }
    const int own = owner(c);
    const auto add = [&col, c](int o, int v) { col.w8(c, o, col.u8(c, o) + v); };
    for (const std::uint32_t p : pops(c)) {
        const int race = static_cast<int>(p & 0xF);
        const bool flagged = ((p >> 10) & 1) != 0;
        if (layout_of(s_.players).people_of_empire(race)) {
            int v = 0;
            if (s_.players.u8(race, pHalfUpkeep) != 0) {
                v = 1;
            } else if (food) {
                v = s_.players.u8(race, pNoFoodUpkeep) != 0 ? 0 : 2;
            }
            add(race == own ? grp_own : (flagged ? grp_flag : grp_other), v);
            col.w8_of(c, race_base, race, col.u8_of(c, race_base, race) + v);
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

// Industry of the workers plus buildings, minus pollution (planet tolerance, cleaning buildings, officer).
void Economy::industry_production(int c) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    col.w8(c, cAiBonus, 0);
    const int pop = col.u8(c, cPops);
    if (pop == 0 || production_blackout(c)) {
        col.w16(c, cIndustry, 0);
        return;
    }
    const int jobs = kept16(r_.stop_sums, job_output(c, jobIndustry));
    const int flat = buildings_give(c, r_.building_industry);
    const int deep = has_building(c, 34) ? pick(r_.deep_mining_bonus, s_.planets.u8(planet_of(c), 0x0A)) : 0;
    const int extra = pop * buildings_give(c, r_.building_industry_per_person);
    const int own = owner(c);
    col.w8(c, cAiBonus,
           std::min(extra + (is_ai(own) ? td(static_cast<std::int64_t>(s_.difficulty) * pop + 4, 8) : 0), 0xFF));
    // Pollution: of what is above the planet's tolerance a part is lost (economy.pollution_loss_percent).
    int total = jobs + flat + deep + extra;
    const int lid = colony_officer(c);
    int tol = pick(r_.pollution_tolerance, s_.planets.u8(planet_of(c), 5));
    if (knows(own, techPollutionX2)) {
        tol += td(static_cast<std::int64_t>(tol) * r_.tech_tolerance_percent, 100);
    }
    // What each building leaves, rounded up; one that takes all leaves nothing, whatever else counts.
    int p = jobs + deep;
    for (std::size_t b = r_.building_clean_percent.size(); b-- > 0;) {
        if (const int away = r_.building_clean_percent[b]; away != 0 && has_building(c, static_cast<int>(b))) {
            p = td(static_cast<std::int64_t>(p) * (100 - away) + 99, 100);
        }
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
    p = td(static_cast<std::int64_t>(p - tol) * r_.pollution_loss_percent + 50, 100);
    if (p > 0) {
        int pollution_proof = 0;
        for (const std::uint32_t q : pops(c)) {
            const int r = static_cast<int>(q & 0xF);
            if ((lay.people_of_empire(r) && s_.players.u8(r, pPollutionProof) != 0) || r == lay.android()) {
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
    col.w16(c, cIndustry, kept16(r_.stop_sums, total));
}

void Economy::food_production(int c) {
    auto& col = s_.colonies;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        col.w16(c, cFood, 0);
        return;
    }
    int v = col.u8(c, cFoodPerFarmer) != 0 ? kept16(r_.stop_sums, job_output(c, jobFood)) : 0;
    v += buildings_give(c, r_.building_food);
    col.w16(c, cFood, kept16(r_.stop_sums, v));
}

// Building 16: surplus industry feeds food-short pop groups, by economy.building_replicator (16-bit arithmetic).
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
    const int each_costs = r_.replicator_industry;
    constexpr int kOriginalPrice = 2;  // with any other one a step takes off what it costs
    const bool whole_price = r_.fix_food_from_production || each_costs != kOriginalPrice;
    int ind2 = kept16(r_.stop_sums, col.i16(c, cIndustry) * 2);
    int food2 = kept16(r_.stop_sums, col.i16(c, cFood) * 2);
    int moved = 0;
    // Four steps feed the groups in order: owner race, + other races, + flagged, + special race; each step may only
    // use industry above the industry upkeep of the groups fed so far. ind2 shrinks by t / 2 per step, the original's
    // own bookkeeping (the final industry loss is the full `moved`); the last step does not update ind2 and food2. So
    // the steps can spend more than there is; fix.economy.food_from_production takes off what a step costs.
    constexpr std::array<int, 4> ind_count{1, 3, 4, 4};  // industry groups from +0x100: owner, special, other, flagged
    for (int k = 0; k < 4; ++k) {
        const int avail = td(s16(ind2 - sum(0x100, ind_count[static_cast<std::size_t>(k)])), 2);
        if (avail <= 0) {
            break;
        }
        const int need = td(s16(sum(0xFC, k + 1) - food2) + 1, 2);
        if (need > 0) {
            const int made = td(std::min(each_costs * need, avail), each_costs);
            const int t = made * each_costs;
            moved += t;
            if (k < 3) {
                food2 = s16(food2 + 2 * made);
                ind2 = s16(ind2 - (whole_price ? 2 * t : td(t, 2)));
            }
        }
    }
    moved = s16(moved);
    const int food = td(moved, each_costs);
    col.w8(c, cReplicated, food);
    col.w16(c, cIndustry, col.u16(c, cIndustry) - moved);
    col.w16(c, cFood, col.i16(c, cFood) + food);
}

void Economy::research_production(int c) {
    auto& col = s_.colonies;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        col.w16(c, cResearch, 0);
        return;
    }
    const int v = kept16(r_.stop_sums, job_output(c, jobResearch)) + buildings_give(c, r_.building_research);
    col.w16(c, cResearch, kept16(r_.stop_sums, v));
}

// The empire's tax rate turns surplus industry into BC.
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
    s_.colonies.w16(c, cBc, kept16(r_.stop_sums, money_breakdown(c).total()));
}

// Building upkeep and replicated food, with the climate's maintenance percent.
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
        const std::int64_t v =
            (s * 100 + static_cast<std::int64_t>(col.u8(c, cReplicated)) * r_.replicator_money * 100) *
            (100 + pick(r_.maintenance_percent, col.u8(c, cEffectiveType)));
        // One byte holds it; a mod's prices stop at its end instead of starting again at nothing (#1764).
        col.w8(c, cBcUpkeep, std::min<std::int64_t>(tdiv(v + 5000, 10000), 0xFF));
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
    OPENMOO2_LOG_TRACE("sim", "colony {}: food {}, industry {}, research {}, BC {}, upkeep {}", c, col.i16(c, cFood),
                       col.i16(c, cIndustry), col.i16(c, cResearch), col.u16(c, cBc), col.u8(c, cBcUpkeep));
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
