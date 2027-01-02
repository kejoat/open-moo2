// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Economy: the turn step (docs/re/economy.md "Applying the turn"): pop growth, integration of foreign pops, ground
// forces and empty colonies, one colony after the other. Uses the game's random generator in the original's draw order.
#include <algorithm>
#include <array>

#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "pop_words.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {
// Fields of a colonist word: race, original empire, working flag, unintegrated flag.
constexpr std::uint32_t kPopRace = 0xF;
constexpr std::uint32_t kPopWorking = 0x200;
constexpr std::uint32_t kPopFlagged = 0x400;

// The colonist word with another original empire.
std::uint32_t with_origin(const EmpireLayout& lay, std::uint32_t word, int owner) {
    return (word & ~lay.home) | lay.home_bits(owner);
}
}  // namespace

// Remove pop k: the count shrinks and the last pop moves into its slot (the freed slot is left as it was).
void Economy::remove_pop(int c, int k) {
    auto& col = s_.colonies;
    const int n = col.u8(c, cPops) - 1;
    col.w8(c, cPops, n);
    set_pop_word(c, k, pop_word(c, n));
}

// Pop of `race` that dies of starvation: random among its non-farmers if it has any, else among its farmers (reservoir
// picks over the pops in order: the k-th candidate is kept when rnd(k) == 1). -1 when it has no pop.
int Economy::starving_pop(int c, int race) {
    int farm = 0;
    int job = 0;
    int pick_farm = -1;
    int pick_job = -1;
    for (int k = 0; k < s_.colonies.u8(c, cPops); ++k) {
        const std::uint32_t w = pop_word(c, k);
        if ((w & kPopRace) != static_cast<std::uint32_t>(race)) {
            continue;
        }
        if ((w & 0x180) == 0) {
            ++farm;
            if (s_.rng.rnd(static_cast<std::uint32_t>(farm)) == 1) {
                pick_farm = k;
            }
        } else {
            ++job;
            if (s_.rng.rnd(static_cast<std::uint32_t>(job)) == 1) {
                pick_job = k;
            }
        }
    }
    return job < 1 ? pick_farm : pick_job;
}

// Job of a newborn pop (0 farmer, 1 worker, 2 scientist): food first, then industry, then research, else a weighted
// choice among the existing workers and scientists.
int Economy::new_pop_job(int c, int race) {
    const auto& col = s_.colonies;
    const auto& pl = s_.players;
    const int own = owner(c);
    if (col.u8(c, cFoodPerFarmer) != 0) {
        const int gap = col.u8(c, 0xFE) + col.u8(c, 0xFF) + col.u8(c, 0xFC) + col.u8(c, 0xFD) - 2 * col.i16(c, cFood);
        const bool covered = gap < 1 && (gap != 0 || pl.u8(race, pNoFoodUpkeep) != 0) &&
                             (gap != -1 || pl.u8(race, pNoFoodUpkeep) != 0 || pl.u8(race, pHalfUpkeep) != 0);
        if (!covered) {
            return 0;
        }
        const int food_net = pl.i16(own, 0xB0);
        if (food_net < 0) {
            return 0;
        }
        if (food_net == 0 && pl.u8(own, pNoFoodUpkeep) == 0) {
            for (int o = c + 1; o < s_.num_colonies; ++o) {
                if (col.i8(o, cOwner) == own && col.u8(o, cInactive) == 0) {
                    return 0;
                }
            }
        }
    }
    const int ind = col.i16(c, cIndustry);
    const int upkeep = col.u8(c, cIndustryUpkeep);
    const int groups = col.u8(c, 0x102) + col.u8(c, 0x100) + col.u8(c, 0x101) + col.u8(c, 0x103);
    if (ind < upkeep || (ind == upkeep && pl.u8(race, pHalfUpkeep) != 0 && groups % 2 == 0)) {
        return 1;
    }
    if (research_stopped(c)) {
        return 2;
    }
    std::array<int, 4> jobs{};
    for (int k = 0; k < col.u8(c, cPops); ++k) {
        ++jobs[(pop_word(c, k) & 0x1FF) >> 7];
    }
    if (jobs[1] + jobs[2] == 0) {
        return 1;
    }
    // one weighted draw between workers and scientists
    const int total = jobs[1] + jobs[2];
    int r = static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(total)));
    const std::array<int, 3> weights{0, jobs[1], jobs[2]};
    int i = 0;
    while (weights[static_cast<std::size_t>(i)] < r) {
        r -= weights[static_cast<std::size_t>(i)];
        ++i;
    }
    return i;
}

// One more pop of `race` with a job; the caller has looked whether there is room.
void Economy::born(int c, int race) {
    const int pops_now = s_.colonies.u8(c, cPops);
    const int job = new_pop_job(c, race);
    const std::uint32_t word = static_cast<std::uint32_t>(race) | layout_of(s_.players).home_bits(owner(c)) |
                               (static_cast<std::uint32_t>(job & 3) << 7) | kPopWorking;
    set_pop_word(c, pops_now, word);
    s_.colonies.w8(c, cPops, pops_now + 1);
    OPENMOO2_LOG_DEBUG("sim", "colony {}: a pop of race {} is born (job {}), now {}", c, race, job, pops_now + 1);
}

int Economy::room_for_own(int c) const {
    return std::max(std::min(colony_race_max_pop(c, owner(c)), kPopPlaces) - s_.colonies.u8(c, cPops), 0);
}

int Economy::change_people(int c, int people) {
    const int before = s_.colonies.u8(c, cPops);
    for (int n = std::min(people, room_for_own(c)); n > 0; --n) {
        born(c, owner(c));
        colony_pass(c);  // the next one chooses its work by what this one eats and makes
    }
    for (int n = people; n < 0 && s_.colonies.u8(c, cPops) > 1; ++n) {
        remove_pop(c, s_.colonies.u8(c, cPops) - 1);
    }
    return s_.colonies.u8(c, cPops) - before;
}

// Turn step 1: removal of one unintegrated pop, starvation deaths, then growth: each race adds its growth (thousands of
// a pop) to its accumulator and a new pop appears at 1000 while the colony has room.
void Economy::apply_pop_growth(int c) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    if (production_blackout(c) || col.u8(c, cPops) == 0) {
        return;
    }
    const int own = owner(c);
    // Without integration one pop that does not belong to the colony's people is removed, picked at random.
    if (col.u8(c, cIntegrationState) == 0) {
        std::uint32_t count = 0;
        int pick = -1;
        for (int k = col.u8(c, cPops) - 1; k >= 0; --k) {
            const std::uint32_t w = pop_word(c, k);
            const int race = static_cast<int>(w & kPopRace);
            if (race == lay.native() || (lay.people_of_empire(race) && race != own && (w & kPopFlagged) != 0)) {
                ++count;
                if (s_.rng.rnd(count) == 1) {
                    pick = k;
                }
            }
        }
        if (count == 0) {
            col.w8(c, cIntegrationState, 4);
        } else {
            if (count == 1) {
                col.w8(c, cIntegrationState, 4);
                s_.effects.push_back({EffectKind::pop_removed, c, 0});
                s_.messages.emplace_back(own, colony_message(ColonyNote::annihilated, planet_of(c))
                                                  .b(4, static_cast<int>(pop_word(c, pick) & kPopRace)));
            }
            OPENMOO2_LOG_DEBUG("sim", "colony {}: unintegrated pop {} is removed ({} candidates)", c, pick, count);
            remove_pop(c, pick);
        }
    }
    if (col.u8(c, cPops) == 0) {
        return;
    }
    const int npl = s_.num_players;
    std::array<int, 16> count{};
    for (int k = 0; k < col.u8(c, cPops); ++k) {
        ++count[pop_word(c, k) & kPopRace];
    }
    // The race whose last pop never starves: the owner, else the empire with the most pops (highest index wins ties),
    // else the special kinds.
    std::array<int, 16> keep{};
    if (count[static_cast<std::size_t>(own & 15)] < 1) {
        int best = 0;
        int sel = -1;
        for (int r = npl - 1; r >= 0; --r) {
            if (best < count[static_cast<std::size_t>(r)]) {
                best = count[static_cast<std::size_t>(r)];
                sel = r;
            }
        }
        if (sel != -1) {
            keep[static_cast<std::size_t>(sel)] = 1;
        } else if (count[static_cast<std::size_t>(lay.android())] < 1) {
            keep[static_cast<std::size_t>(lay.native())] = 1;
        } else {
            keep[static_cast<std::size_t>(lay.android())] = 1;
        }
    } else {
        empire_entry(keep, own) = 1;
    }
    // Starvation: a race with negative growth loses a pop for every 1000 its accumulator falls below 0.
    bool starved = false;
    for (int r = 0; r < lay.people_kinds(); ++r) {
        if ((r >= npl && lay.people_of_empire(r)) || col.i16_of(c, cGrowth, r) >= 0) {
            continue;
        }
        starved = true;
        int acc = s16(col.i16_of(c, cGrowthAcc, r) + col.i16_of(c, cGrowth, r));
        while (acc < 0) {
            if (keep[static_cast<std::size_t>(r)] < count[static_cast<std::size_t>(r)]) {
                remove_pop(c, starving_pop(c, r));
                --count[static_cast<std::size_t>(r)];
                acc = s16(acc + 1000);
            } else {
                acc = 0;
            }
        }
        col.w16_of(c, cGrowthAcc, r, acc);
    }
    if (starved) {
        OPENMOO2_LOG_DEBUG("sim", "colony {}: starvation, {} pops left", c, col.u8(c, cPops));
        s_.effects.push_back({EffectKind::starvation, c, 0});
        const int food = s16(col.u8(c, cFoodUpkeep) - col.i16(c, cFood) - col.i16(c, cFoodReceived));
        const int industry = s16(col.u8(c, cIndustryUpkeep) - col.i16(c, cIndustry));
        if (food > 0 || industry > 0) {
            s_.messages.emplace_back(own, colony_message(ColonyNote::starvation, planet_of(c))
                                              .b(4, std::max(food, 0))
                                              .b(5, std::max(industry, 0)));
        }
    }
    // growth order: the owner first, the other races shuffled (one draw per entry, also the last)
    std::vector<int> order(static_cast<std::size_t>(npl));
    for (int r = 0; r < npl; ++r) {
        order[static_cast<std::size_t>(r)] = r;
    }
    if (own < npl) {
        std::swap(order[0], order[static_cast<std::size_t>(own)]);
    }
    const int n = npl - 1;
    for (int i = 0; i < n; ++i) {
        const int j = static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(n - i))) + i - 1;
        std::swap(order[static_cast<std::size_t>(i) + 1], order[static_cast<std::size_t>(j) + 1]);
    }
    for (const int r : order) {
        const int grow = col.i16_of(c, cGrowth, r);
        if (grow <= 0) {
            continue;
        }
        int acc = s16(col.i16_of(c, cGrowthAcc, r) + grow);
        while (acc >= 1000) {
            const int pops_now = col.u8(c, cPops);
            if (pops_now < std::min(colony_race_max_pop(c, r), kPopPlaces)) {
                born(c, r);
                acc = s16(acc - 1000);
            } else {
                acc = 999;
            }
        }
        col.w16_of(c, cGrowthAcc, r, acc);
    }
}

// Turn step 2: while the colony integrates foreign pops (+0x12F == 3) its progress grows by a rate of the government
// (economy.building_integration with building 1, doubled or halved by two race picks); every 240 one flagged pop is
// integrated.
void Economy::apply_integration(int c) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    const auto& pl = s_.players;
    if (production_blackout(c) || col.u8(c, cIntegrationState) != 3) {
        return;
    }
    const int own = owner(c);
    const int n = col.u8(c, cPops);
    int rate = pick(r_.integration_rate, s8(pl.u8(own, pGovernment)) & 7);
    for (int k = n - 1; k >= 0; --k) {
        const std::uint32_t w = pop_word(c, k);
        if (pl.u8(lay.home_of(w), pGovernment) == 0) {
            set_pop_word(c, k, with_origin(lay, w, own));
        }
    }
    if (has_building(c, 1)) {
        rate = r_.building_integration;
    }
    if (pl.u8(own, 0x8B3) != 0) {
        rate *= 2;
    } else if (pl.u8(own, 0x8B2) != 0) {
        rate /= 2;
    }
    int progress = col.u8(c, cIntegrationProgress) + rate;
    while (progress > 0xEF) {
        std::uint32_t count = 0;
        int pick_k = -1;
        for (int k = 0; k < n; ++k) {
            const std::uint32_t w = pop_word(c, k);
            if ((w & kPopFlagged) != 0 && lay.people_of_empire(EmpireLayout::kind_of(w))) {
                ++count;
                if (s_.rng.rnd(count) == 1) {
                    pick_k = k;
                }
            }
        }
        if (count != 0) {
            if (count == 1) {
                col.w8(c, cIntegrationState, 4);
                s_.effects.push_back({EffectKind::pop_integrated, c, 0});
                s_.messages.emplace_back(own, colony_message(ColonyNote::assimilated, planet_of(c))
                                                  .b(4, static_cast<int>(pop_word(c, pick_k) & kPopRace)));
            }
            OPENMOO2_LOG_DEBUG("sim", "colony {}: pop {} is integrated", c, pick_k);
            set_pop_word(c, pick_k, with_origin(lay, pop_word(c, pick_k) & ~kPopFlagged, own));
        }
        progress -= 0xF0;
    }
    col.w8(c, cIntegrationProgress, progress);
}

// Turn step 3: ground force buildings train one unit per 5 turns up to a limit by population, and units above the
// planet's limit disband one per turn (building 22 infantry, building 2 tanks). With more people than that limit 1.31
// trains one and disbands it again for ever; fix.colony.garrison_limit keeps what the population allows.
void Economy::produce_ground_military(int c) {
    auto& col = s_.colonies;
    const bool famous = s_.players.u8(owner(c), pFamous) != 0;
    const int n = col.u8(c, cPops);
    const int base = pick(r_.ground_force_base, s_.planets.u8(planet_of(c), 5));
    OPENMOO2_LOG_TRACE("sim", "colony {}: ground forces: {} infantry, {} tanks", c, col.i16(c, cInfantry),
                       col.i16(c, cTanks));
    if (has_building(c, 22)) {
        const int limit = std::max(famous ? n : n / 2, 1);
        if (col.i16(c, cInfantry) < limit) {
            col.w8(c, cInfantryCounter, col.u8(c, cInfantryCounter) + 1);
            if (col.u8(c, cInfantryCounter) == 5) {
                col.w8(c, cInfantryCounter, 0);
                col.w16(c, cInfantry, col.i16(c, cInfantry) + 1);
            }
        } else if (std::max(famous ? base : base / 2, 1) < col.i16(c, cInfantry) &&
                   (!r_.fix_garrison_limit || limit < col.i16(c, cInfantry))) {
            col.w16(c, cInfantry, col.i16(c, cInfantry) - 1);
        }
    }
    if (has_building(c, 2)) {
        const int limit = std::max(famous ? n / 2 : n / 4, 1);
        if (col.i16(c, cTanks) < limit) {
            col.w8(c, cTankCounter, col.u8(c, cTankCounter) + 1);
            if (col.u8(c, cTankCounter) == 5) {
                col.w8(c, cTankCounter, 0);
                col.w16(c, cTanks, col.i16(c, cTanks) + 1);
            }
        } else if (std::max(famous ? base / 2 : base / 4, 1) < col.i16(c, cTanks) &&
                   (!r_.fix_garrison_limit || limit < col.i16(c, cTanks))) {
            col.w16(c, cTanks, col.i16(c, cTanks) - 1);
        }
    }
}

// A colony without pops: every building has a 1 in 10 chance per turn to disappear; with no building left (and no
// empire ordering a settler to this planet) the colony is destroyed. Both changes belong to the owner of
// `set_abandoned_colony`; without it only the effects are listed.
void Economy::empty_colony(int c) {
    int left = 0;
    for (int bid = 0x30; bid >= 0; --bid) {
        if (has_building(c, bid)) {
            if (s_.rng.rnd(10) == 1) {
                OPENMOO2_LOG_DEBUG("sim", "abandoned colony {}: building {} decays", c, bid);
                s_.effects.push_back({EffectKind::remove_building, c, bid});
                if (abandoned_remove_) {
                    abandoned_remove_(c, bid);
                }
            } else {
                ++left;
            }
        }
    }
    if (left == 0) {
        const int planet = planet_of(c);
        const int slots = s_.planets.count();
        for (int p = s_.num_players - 1; p >= 0; --p) {
            for (int n = s_.players.i16(p, 0x40); n > 0; --n) {  // u32 list at +0x42 with the target planet
                if (cmd::transport_planet(s_.players.u32(p, 0x3E + 4 * n), slots) == planet) {
                    return;
                }
            }
        }
        OPENMOO2_LOG_DEBUG("sim", "abandoned colony {} is given up", c);
        s_.effects.push_back({EffectKind::destroy_colony, c, 0});
        if (abandoned_destroy_) {
            abandoned_destroy_(c);
        }
    }
}

// One colony's turn application, in the original's order (pop growth, integration, ground forces, production).
void Economy::apply_colony_changes(int c, bool production, bool spy_added) {
    auto& col = s_.colonies;
    if (production_blackout(c)) {
        OPENMOO2_LOG_DEBUG("sim", "colony {}: no turn changes, its star has a blackout", c);
        return;
    }
    OPENMOO2_LOG_TRACE("sim", "colony {}: turn changes, {} pops", c, col.u8(c, cPops));
    if (col.u8(c, cIntegrationState) == 4) {
        col.w8(c, cIntegrationState, 3);
    }
    if (col.u8(c, cAge) != 0xFF) {
        col.w8(c, cAge, col.u8(c, cAge) + 1);
    }
    if (col.u8(c, cPops) != 0) {
        apply_pop_growth(c);
        apply_integration(c);
        produce_ground_military(c);
        if (production) {
            apply_production(c, spy_added);
        }
    } else {
        empty_colony(c);
    }
}

// Every colony with an owner and +6 clear, lowest slot first.
void Economy::apply_all_colony_changes(bool spy_added) {
    for (int c = 0; c < s_.num_colonies; ++c) {
        if (s_.colonies.i8(c, cOwner) != -1 && s_.colonies.u8(c, cInactive) == 0) {
            apply_colony_changes(c, true, spy_added);
        }
    }
}

}  // namespace openmoo2::sim
