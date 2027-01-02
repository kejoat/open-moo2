// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The parts of a colony's output (the original's calculations with a text buffer: 0xDDB25 morale, 0xE03F1 money,
// 0xDE664 food, 0xDEE1B industry, 0xDFF74 research, 0xDE280 the colonists of a job). The morale and money fields are
// the totals of these parts; the jobs' fields come from economy.cpp, and a test compares the two.
#include "openmoo2/sim/colony_breakdown.hpp"

#include <algorithm>
#include <initializer_list>
#include <ranges>

#include "economy_internal.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace econ;

// The colony's morale by source; governments of class 3 have none.
MoraleBreakdown Economy::morale_breakdown(int c) const {
    const int own = owner(c);
    const int gov = s_.players.i8(own, pGovernment);
    const int cls = gov / 2;
    MoraleBreakdown m;
    m.government = pick(r_.government_morale, gov);
    if (cls == 3) {
        m.none = true;
        return m;
    }
    if (const int lid = colony_officer(c); lid != -1) {
        const int sk = s_.leaders.u8(lid, 0x2B);
        if ((sk & 0x80) != 0) {
            m.leader = td(officer_level(lid) * 3 + 4, 2);
        } else if ((sk & 0x40) != 0) {
            m.leader = officer_level(lid) + 1;
        }
    }
    m.mixed_races = mixed_race_penalty(c);
    m.buildings = buildings_give(c, r_.building_morale);
    m.tech = knows(own, techMoralePlus4) ? r_.tech_morale : 0;
    m.low_government_tech = cls <= 1 && knows(own, techMoraleLowGov) ? r_.tech_low_government_morale : 0;
    if (has_building(c, 22)) {
        m.building22 = pick(r_.barracks_morale, gov);
    } else if (has_building(c, 2)) {
        m.building2 = pick(r_.barracks_morale, gov);
    } else {
        m.no_barracks = cls <= 1;
    }
    const int cap = s_.players.i16(own, pCapitalPlanet);
    if (cap == -1 || s_.colonies.u8(s_.planets.i16(cap, 0), cBuildings + 9) == 0) {
        m.no_capital = pick(r_.no_capital_morale, cls);
    }
    return m;
}

// The colony's BC: head tax, morale, planet special, trade goods, bonuses on top and the industry tax.
MoneyBreakdown Economy::money_breakdown(int c) const {
    const auto& col = s_.colonies;
    MoneyBreakdown m;
    m.stops = r_.stop_sums;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        return m;
    }
    const int own = owner(c);
    const int lid = colony_officer(c);
    int rate = s_.players.i8(own, pTaxPick) * 2 + r_.head_tax;
    int taxpayers = 0;
    for (const std::uint32_t p : pops(c)) {
        if (layout_of(s_.players).people_of_empire(EmpireLayout::kind_of(p))) {
            ++taxpayers;
        }
    }
    if (is_ai(own)) {
        rate += pick(r_.ai_tax_bonus, s_.difficulty);
    }
    // A mod's head tax can be less than what the race takes off: then nobody pays. A tax below nothing would turn every
    // bonus into a loss.
    if (r_.stop_sums) {
        rate = std::max(rate, 0);
    }
    m.tax = td(static_cast<std::int64_t>(taxpayers) * rate + 2, 4);
    if (taxpayers > 0 && s_.players.i8(own, pGovernment) / 2 != 3) {
        const int v = col.i8(c, cMorale) * m.tax;
        m.morale = v >= 0 ? td(v + 10, 20) : -td(10 - v, 20);
        if (r_.stop_sums) {  // morale worse than -100 percent takes the taxes, not more
            m.morale = std::max(m.morale, -m.tax);
        }
    }
    m.special = r_.money_of_special(s_.planets.u8(planet_of(c), 0x0F));
    const int q0 = col.u16(c, cQueue0);
    if (q0 == 0xFFDB || q0 == 0xFFFE || q0 == 0xFFFF) {
        const int surplus = col.i16(c, cIndustry) - col.u8(c, cIndustryUpkeep);
        if (surplus > 0) {
            const int percent = r_.trade_goods_percent[s_.players.u8(own, pTradePick) != 0 ? 1 : 0];
            m.trade = td(static_cast<std::int64_t>(surplus) * percent + 99, 100);
        }
    }
    const int b = m.tax + m.special;
    m.tech = knows(own, techTaxHalf) ? money_percent(b, r_.tech_money_percent) : 0;
    for (std::size_t id = 0; id < r_.building_money_percent.size(); ++id) {
        if (const int percent = r_.building_money_percent[id]; percent != 0 && has_building(c, static_cast<int>(id))) {
            m.buildings += money_percent(b, percent);
        }
    }
    m.government = money_percent(b, r_.government_money(s_.players.u8(own, pGovernment)));
    if (lid != -1) {
        const int sk = s_.leaders.u8(lid, 0x2A);
        if ((sk & 0x20) != 0) {
            m.leader = td(static_cast<std::int64_t>(b) * (officer_level(lid) + 1) * 3 + 10, 20);
        } else if ((sk & 0x10) != 0) {
            m.leader = td(static_cast<std::int64_t>(officer_level(lid) + 1) * b + 5, 10);
        }
    }
    if (r_.stop_sums) {  // nor does a government take more than there is: a colony never pays for its people
        m.government = std::max(m.government, -(m.tax + m.morale + m.special + m.tech + m.buildings + m.leader));
    }
    m.industry_tax = col.u16(c, cTax);
    return m;
}

// The leader's share of a job in parts of 20 (0 without a leader for it).
int Economy::job_officer_share(int c, int job) const {
    const int lid = colony_officer(c);
    if (lid == -1) {
        return 0;
    }
    const int skills = s_.leaders.u8(lid, 0x2A) | (s_.leaders.u8(lid, 0x2B) << 8);
    const int strong = job == jobFood ? 8 : (job == jobIndustry ? 0x200 : 0x2000);
    if ((skills & strong) != 0) {
        return (officer_level(lid) + 1) * 3;
    }
    return (skills & (strong >> 1)) != 0 ? (officer_level(lid) + 1) * 2 : 0;
}

// What one colonist's base value is made of, added to the sums (0xDE03E, 0xDEC95, 0xDFDC6 and the race parts).
void Economy::add_base_parts(JobBreakdown& out, int c, int job, int race) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const int own = owner(c);
    const auto add = [](std::vector<std::pair<int, int>>& list, int id, int value) {
        for (auto& [known, sum] : list) {
            if (known == id) {
                sum += value;
                return;
            }
        }
        list.emplace_back(id, value);
    };
    const int planet = planet_of(c);
    const int pick_value = lay.people_of_empire(race) ? s_.players.i8(race, job == jobFood       ? pFoodPick
                                                                            : job == jobIndustry ? pIndustryPick
                                                                                                 : pResearchPick)
                                                      : 0;
    if (lay.people_of_empire(race)) {
        out.races[static_cast<std::size_t>(race)] += pick_value;
    } else if (race == lay.android()) {
        out.androids += r_.android_work[static_cast<std::size_t>(job)];
    } else if (race == lay.native() && job == jobFood) {
        out.natives += r_.native_food;
    }
    const auto add_buildings = [&](const BuildingRow& row) {
        for (const auto& [id, value] : building_parts(c, row)) {
            add(out.buildings, id, value);
        }
    };
    if (job == jobFood) {
        const int ground = s_.planets.u8(planet, 0x0B) * 2;
        out.base += ground;
        if (ground == 0) {
            add(out.techs, techFoodOnBarren, r_.tech_barren_food);
        }
        add_buildings(r_.building_farmer_food);
        out.water_dwellers +=
            lay.people_of_empire(race) ? race_base(c, job, race) - s_.colonies.u8(c, cFoodPerFarmer) - pick_value : 0;
    } else if (job == jobIndustry) {
        out.base += pick(r_.mineral_industry, s_.planets.u8(planet, 0x0A));
        add_buildings(r_.building_worker_industry);
        if (knows(own, techIndustryPlus1)) {
            add(out.techs, techIndustryPlus1, r_.tech_worker_industry);
        }
    } else {
        out.base += r_.scientist_research;
        add_buildings(r_.building_scientist_research);
        out.special += r_.research_of_special(s_.planets.u8(planet, 0x0F));
        out.empire_tech += race == own && knows(race, techResearchPlus1) ? r_.tech_scientist_research : 0;
    }
}

// One job's output by source: the colonists' parts, then the flat amounts of buildings and what is taken off.
JobBreakdown Economy::job_breakdown(int c, int job, bool special_counts_twice) const {
    const auto& col = s_.colonies;
    JobBreakdown out;
    out.parts = job == jobFood ? 40 : 20;
    if (col.u8(c, cPops) == 0 || production_blackout(c)) {
        return out;
    }
    const int own = owner(c);
    const int gov = s_.players.i8(own, pGovernment);
    const int officer = job_officer_share(c, job);
    const int gov_share = r_.government_work(job, gov);
    std::int64_t sum = 0;
    const auto list = pops(c);
    const bool idle_job = job == jobFood && col.u8(c, cFoodPerFarmer) == 0;
    for (const std::uint32_t p : std::views::reverse(list)) {
        if (idle_job || ((p >> 8) & 2) == 0 || ((p >> 7) & 3) != static_cast<std::uint32_t>(job)) {
            continue;
        }
        const int race = static_cast<int>(p & 0xF);
        const int special_before = out.special;
        add_base_parts(out, c, job, race);
        const int base = s16(pop_base(c, job, race));
        const int gravity = (gravity_factor(c, race, 0x256) - 4) * base * 5;
        const int conquered = ((p >> 8) & 4) != 0 ? -5 * base : 0;
        const int morale = gov / 2 != 3 && (job == jobIndustry || race != layout_of(s_.players).android())
                               ? base * col.i8(c, cMorale)
                               : 0;
        const int blockade = job != jobResearch && blockaded(c) ? -10 * base : 0;
        out.gravity += gravity;
        out.conquered += conquered;
        out.morale += morale;
        out.blockade += blockade;
        out.government += gov_share * base;
        out.leader += officer * base;
        const int parts = 20 * base + gravity + conquered + morale + blockade + (gov_share + officer) * base +
                          (is_ai(own) ? pick(r_.ai_production_bonus, s_.difficulty) : 0) +
                          (special_counts_twice ? out.special - special_before : 0);
        sum += parts > 0 ? parts : 0;
    }
    // The stops are those of the colony's fields, at the same places (Economy::food_production and the others).
    const auto stop = [&] { out.total = static_cast<int>(within16(r_.stop_sums, out.total)); };
    out.total = kept16(r_.stop_sums, td(sum + out.parts / 2, out.parts));

    // What does not depend on the colonists: first the buildings the original knows, in its order, then a mod's others.
    const auto whole = [&](const BuildingRow& row, std::initializer_list<int> order, const BuildingRow* per_person) {
        const auto line = [&](int id) {
            const auto at = static_cast<std::size_t>(id);
            const int value = row[at] + (per_person != nullptr ? (*per_person)[at] * col.u8(c, cPops) : 0);
            if (value != 0 && has_building(c, id)) {
                out.whole.emplace_back(id, value);
                out.total += value;
            }
        };
        std::ranges::for_each(order, line);
        for (int id = 0; id < static_cast<int>(row.size()); ++id) {
            if (std::ranges::find(order, id) == order.end()) {
                line(id);
            }
        }
    };
    out.replicated_industry = col.u8(c, cReplicated) * r_.replicator_industry;
    if (job == jobFood) {
        whole(r_.building_food, {21, 43}, nullptr);
        stop();
        out.replicated = col.u8(c, cReplicated);
        out.total += out.replicated;
    } else if (job == jobIndustry) {
        whole(r_.building_industry, {33, 7, 36, 12}, &r_.building_industry_per_person);
        out.deep_mining = has_building(c, 34) ? pick(r_.deep_mining_bonus, s_.planets.u8(planet_of(c), 0x0A)) : 0;
        out.pollution = col.u16(c, cPollution);
        out.replicated = col.u8(c, cReplicated);
        out.taxed = col.u16(c, cTax);
        out.total += out.deep_mining - out.pollution;
        stop();
        out.total -= out.replicated_industry + out.taxed;
    } else {
        whole(r_.building_research, {35, 30, 19, 6}, nullptr);
        stop();
    }
    return out;
}

}  // namespace openmoo2::sim
