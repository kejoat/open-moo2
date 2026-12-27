// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI's colony planner (docs/re/ai-colonies.md sections 1..5 and 7, model original/tools/ai_colonies.py): collect
// the empire's colonies, clear the build queues after a new technology, top up freighters, buy items outright and
// assign the jobs of every pop (blockaded colonies, unblockaded colonies, research / industry balance, farmers).
#include <algorithm>

#include "ai_internal.hpp"
#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/loop_guard.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {
using namespace aiu;

// Bits of a pop word (job, has worked, flagged) and the offset of the build queue in a colony record.
namespace {
constexpr std::uint32_t kJobMask = 0x180;
constexpr std::uint32_t kWorking = 0x200;
constexpr std::uint32_t kFlagged = 0x400;
constexpr int kColonyTableAlign = 0;  // the colony table's address modulo 4 in the running game (hypothesis)
constexpr std::uint64_t kLoopGuard =
    1'000'000;  // the original has no such guard; the only loop known to need it ends by itself (do_blockaded, #879)
constexpr int kQueue = 0x115;
}  // namespace

// Sorts `count` pop words of a colony from `start`, with the original's library sort.
// ---- the library sort on pop lists ------------------------------------------------------------------------------
void Ai::sort_pops(int c, int start, int count, const std::function<int(std::uint32_t, std::uint32_t)>& cmp) {
    if (count < 2) {
        return;
    }
    std::vector<std::uint32_t> sub(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        sub[static_cast<std::size_t>(k)] = word(c, start + k);
    }
    const bool aligned = (kColonyTableAlign + c * kColonyRecord + 0x0C + 4 * start) % 4 == 0;
    // only an aligned array of 4-byte records keeps its pivot as a copy
    watcom_sort<std::uint32_t>(
        sub, [&cmp](const std::uint32_t& a, const std::uint32_t& b) { return cmp(a, b); }, !aligned);
    for (int k = 0; k < count; ++k) {
        set_word(c, start + k, sub[static_cast<std::size_t>(k)]);
    }
}

// What a pop yields in a job (0 food, 1 industry, 2 research), by race, loyalty and gravity; food counts half.
// ---- production keys of a pop and the comparators ---------------------------------------------------------------
int Ai::prod_kind(int c, std::uint32_t w, int kind) const {
    const int race = static_cast<int>(w & 0xF);
    int v = econ_.race_base(c, kind, race);
    if (v > 0) {
        v *= (w & kFlagged) != 0 ? 3 : 4;
        v *= econ_.gravity_factor(c, race, 4);
    }
    if (kind == 0) {
        v = static_cast<int>(tdiv(s16(v), 2));
    }
    return v;
}

// Orders of pops: androids and natives first, then by what they yield more in one job than in the other.
int Ai::cmp_fixed(std::uint32_t a, std::uint32_t b) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const int fa = (EmpireLayout::kind_of(a) == lay.android() || EmpireLayout::kind_of(a) == lay.native()) ? 1 : 0;
    const int fb = (EmpireLayout::kind_of(b) == lay.android() || EmpireLayout::kind_of(b) == lay.native()) ? 1 : 0;
    return fb - fa;
}

int Ai::cmp_fi(int c, std::uint32_t a, std::uint32_t b) const {
    const int ka = s16(prod_kind(c, a, 0)) - s16(prod_kind(c, a, 1));
    const int kb = s16(prod_kind(c, b, 0)) - s16(prod_kind(c, b, 1));
    if (ka == kb) {
        return prod_kind(c, a, 0) - prod_kind(c, b, 0);
    }
    return kb - ka;
}

int Ai::cmp_ri(int c, std::uint32_t a, std::uint32_t b) const {
    const int ia = s16(prod_kind(c, a, 1));
    const int ib = s16(prod_kind(c, b, 1));
    const int da = s16(prod_kind(c, a, 2)) - ia;
    const int db = s16(prod_kind(c, b, 2)) - ib;
    if (da == db) {
        if (ia == ib) {
            return static_cast<int>(a & 0xF) - static_cast<int>(b & 0xF);
        }
        return ia - ib;
    }
    return db - da;
}

int Ai::cmp_fri(int c, std::uint32_t a, std::uint32_t b) const {
    if (s_.colonies.u8(c, 0xDD) == 0) {
        return cmp_ri(c, a, b);
    }
    const int fa = s16(prod_kind(c, a, 0));
    const int ia = s16(prod_kind(c, a, 1));
    const int ra = s16(prod_kind(c, a, 2));
    const int fb = s16(prod_kind(c, b, 0));
    const int ib = s16(prod_kind(c, b, 1));
    const int rb = s16(prod_kind(c, b, 2));
    const int ka = s16(fa + ra - 2 * ia);
    const int kb = s16(fb + rb - 2 * ib);
    if (ka == kb) {
        if (fa != fb) {
            return fb - fa;
        }
        if (ia == ib) {
            return static_cast<int>(a & 0xF) - static_cast<int>(b & 0xF);
        }
        return ia - ib;
    }
    return kb - ka;
}

int Ai::worth_fir(const AiEntry& e, std::uint32_t w) const {
    const int f = s16(prod_kind(e.c, w, 0));
    if ((w & kJobMask) == 0x80) {
        int v = f - s16(prod_kind(e.c, w, 1));
        if (e.poll < s_.colonies.i16(e.c, 8)) {
            v += 1000;
        }
        return v;
    }
    return f - s16(prod_kind(e.c, w, 2));
}

int Ai::cmp_fir(const AiEntry& e, std::uint32_t a, std::uint32_t b) const {
    const int fa = s16(prod_kind(e.c, a, 0));
    const int fb = s16(prod_kind(e.c, b, 0));
    const int wa = worth_fir(e, a);
    const int wb = worth_fir(e, b);
    if (wa == wb) {
        if (fa == fb) {
            int ja = static_cast<int>((a & 0x1FF) >> 7);
            int jb = static_cast<int>((b & 0x1FF) >> 7);
            if (ja == jb) {
                ja = static_cast<int>(a & 0xF);
                jb = static_cast<int>(b & 0xF);
            }
            return ja - jb;
        }
        return fa - fb;
    }
    return wb - wa;
}

// Gives pop k of a colony a job and marks it as working.
// ---- recalculation helpers --------------------------------------------------------------------------------------
void Ai::set_job(int c, int k, int job) {
    std::uint32_t w = word(c, k) & ~kJobMask;
    w |= static_cast<std::uint32_t>(job) << 7;
    w |= kWorking;
    set_word(c, k, w);
}

// The empire's food shipping. With a colony given (the single-colony recalculation) the growth and specialty of every
// colony that was short of food are recomputed afterwards, then those of the given colony.
void Ai::pass_out_imports(int player, int colony) {
    const auto& col = s_.colonies;
    std::vector<int> needy;
    for (int c = 0; c < s_.num_colonies; ++c) {
        if (col.i8(c, 0) == player && col.u8(c, 6) == 0 && !econ_.production_blackout(c) &&
            col.i16(c, 0xE7) - col.u8(c, 0xEF) < 0 && !econ_.blockaded(c)) {
            needy.push_back(c);
        }
    }
    econ_.food_shipping(player);
    if (colony >= 0) {
        for (const int c : needy) {
            econ_.population_growth(c);
            econ_.specialty(c);
        }
        if (std::find(needy.begin(), needy.end(), colony) == needy.end()) {
            econ_.population_growth(colony);
            econ_.specialty(colony);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai colonies: food shipping of empire {} redone, {} colonies were short", player,
                       needy.size());
}

// The other recalculations of one colony, a star and an empire after jobs changed.
// Recalculate one colony: the colony step, the food shipping of its owner and the owner's sums.
void Ai::colony_calculation(int c) {
    const int owner = s_.colonies.i8(c, 0);
    if (s_.colonies.u8(c, 6) == 0) {
        colony_step_and_shipping(c);
    }
    econ_.player_stats(owner);
}

void Ai::colony_step_and_shipping(int c) {
    econ_.colony_pass(c);
    pass_out_imports(s_.colonies.i8(c, 0), c);
}

void Ai::star_calculation(int star, int p) {
    constexpr int kOrbits = 0x4A;
    for (int k = 4; k >= 0; --k) {
        const int planet = s_.stars.i16(star, kOrbits + 2 * k);
        const int c = planet == -1 ? -1 : s_.planets.i16(planet, 0);
        if (c != -1 && s_.colonies.i8(c, 0) == p && s_.colonies.u8(c, 6) == 0) {
            econ_.colony_pass(c);
            pass_out_imports(p, c);
        }
    }
    econ_.player_stats(p);
}

// Food shipping, growth rates and specialty of the empire's colonies.
void Ai::post_production(int p) {
    econ_.food_shipping(p);
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.i8(c, 0) == p && s_.colonies.u8(c, 6) == 0) {
            econ_.population_growth(c);
            econ_.specialty(c);
        }
    }
    econ_.player_stats(p);
}

void Ai::player_calculations(int p) {
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.i8(c, 0) == p && s_.colonies.u8(c, 6) == 0) {
            econ_.colony_pass(c);
        }
    }
    post_production(p);
}

// The empire's working colonies, blockaded ones first (n_block of them).
// ---- collection -------------------------------------------------------------------------------------------------
void Ai::collect(int p) {
    entries.clear();
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.i8(c, 0) == p && !econ_.production_blackout(c) && s_.colonies.u8(c, 6) == 0) {
            AiEntry e;
            e.c = c;
            entries.push_back(e);
        }
    }
    n_block = 0;
    for (const AiEntry& e : entries) {
        n_block += econ_.blockaded(e.c) ? 1 : 0;
    }
    // blockaded colonies first (the 13-byte entries sort with the pivot swapped to the front)
    watcom_sort<AiEntry>(
        entries,
        [this](const AiEntry& a, const AiEntry& b) {
            return static_cast<int>(econ_.blockaded(b.c)) - static_cast<int>(econ_.blockaded(a.c));
        },
        true);
    OPENMOO2_LOG_TRACE("sim", "ai colonies: empire {}: {} colonies, {} blockaded", p, entries.size(), n_block);
}

// ---- the steps before the jobs ----------------------------------------------------------------------------------
// Clear a colony's queue: seven times delete the first slot; a ship under construction is released (mode 5).
void Ai::clear_queue(int c) {
    auto& col = s_.colonies;
    OPENMOO2_LOG_TRACE("sim", "ai colonies: clearing the queue of colony {}", c);
    // Ship production is a queue item below -99: the ship is released.
    for (int round = 0; round < 7; ++round) {
        const int q = col.i16(c, kQueue);
        if (q < -99) {
            const int ship = -(q + 100);
            s_.ships.w8(ship, 0x64, 5);
            s_.ships.w16(ship, 0x65, 0xFFFF);
        }
        for (int k = 0; k < 6; ++k) {
            col.w16(c, kQueue + 2 * k, col.u16(c, kQueue + 2 * (k + 1)));
        }
        col.w16(c, kQueue + 12, 0xFFFF);
    }
}

// After a new technology (`gained` = the empire's flag byte +0x323) or for colonies with an empty, housing, trade goods
// or repeat item, an AI at a cheating level may drop its queue and start a building it can now build: a weighted draw
// over the buildings the empire has the technology for (weights per technology and colony), plus "nothing".
void Ai::new_tech_queues(int p, int gained) {
    auto& pl = s_.players;
    auto& col = s_.colonies;
    // Only queues that are empty or hold a standing item are changed, unless a technology is new.
    const int gov_class = static_cast<int>(tdiv(pl.i8(p, econ::pGovernment), 2));
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        const AiEntry& e = *it;
        const int c = e.c;
        const int q = col.i16(c, kQueue);
        if (gained == 0 && q != -1 && q != -3 && q != -2 && q != -10) {
            continue;
        }
        if (q < -99 && s_.ships.u8(-(q + 100), 0x64) == 4) {
            return;
        }
        const int pop = col.u8(c, 0x0A);
        const auto has = [&](int b) { return col.u8(c, 0x136 + b) != 0; };
        const auto known = [&](int t) { return pl.u8(p, econ::pTech + t) == 3; };
        // A weight per building the technology allows and the colony lacks; the group adds a condition.
        std::vector<int> w(50, 0);
        w[0x31] = r_.queue_nothing;
        for (const AiQueueRow& row : r_.queue_tech) {
            const int b = row.building;
            if (!known(row.tech) || has(b) || pop <= row.min_pop) {
                continue;
            }
            bool ok = true;
            switch (row.group) {
                case 1:
                    ok = pl.u8(p, 0x59D) == 0;
                    break;
                case 2:
                    ok = gov_class != 3;
                    break;
                case 3:
                    ok = gov_class != 3 && (gov_class == 0 || gov_class == 1) && !has(2) && !has(22);
                    break;
                case 4:
                    ok = col.i16(c, 8) > 4 && e.flag == 0;
                    break;
                default:
                    break;
            }
            if (!ok) {
                continue;
            }
            int weight = row.weight;
            if (row.pop_term == 1) {
                weight += pop;
            } else if (row.pop_term == 2) {
                weight += isqrt(col.i16(c, 8));
            }
            w[static_cast<std::size_t>(b)] = weight;
        }
        // Building 33 only where the gravity hurts the race.
        if (known(r_.queue_gravity[0]) && !has(25)) {
            const int grav = s_.planets.u8(econ_.planet_of(c), 6);
            if (grav == 0) {
                if (pl.u8(p, econ::pLightGravity) == 0) {
                    w[25] = r_.queue_gravity[1];
                }
            } else if (grav == 1) {
                if (pl.u8(p, econ::pLightGravity) != 0) {
                    w[25] = r_.queue_gravity[2];
                }
            } else if (grav == 2 && pl.u8(p, econ::pHeavyGravity) == 0) {
                w[25] = r_.queue_gravity[3];
            }
        }
        const int pick = weighted_choice(w);
        if (pick >= 0 && pick < 0x31) {
            clear_queue(c);
            col.w16(c, kQueue, pick);
            OPENMOO2_LOG_DEBUG("sim", "ai colonies: empire {} starts building {} at colony {}", p, pick, c);
        }
    }
}

// Short of freighters (or food): above Tutor level a draw of 1 in 50 (more with the shortage) adds 5 freighters; an
// empire without any gets 5.
void Ai::freighter_cheat(int p) {
    auto& pl = s_.players;
    if (pl.i16(p, 0x38) < 0 || pl.i16(p, 0xB0) < 0) {
        const int hint = empire_entry(freighter_hint, p);
        const bool top_up = hint == 0 ? static_cast<std::int64_t>(s_.rng.rnd(50)) <=
                                            1 - static_cast<std::int64_t>(s_.difficulty) * pl.i16(p, 0x38)
                                      : hint == 1;
        if (top_up) {
            pl.w16(p, 0x36, econ::sum_held(s_.ships, pl.u16(p, 0x36) + 5));
            OPENMOO2_LOG_DEBUG("sim", "ai colonies: empire {} gets freighters, now {}", p, pl.u16(p, 0x36));
        } else if (pl.u16(p, 0x36) == 0 && s_.difficulty != 0) {
            pl.w16(p, 0x36, 5);
        }
    }
}

// Lets the design routine refit a waiting ship with the generator of this pass.
void Ai::ship_upgrade_cheat(int p) {
    const std::size_t block = refit_block(s_.ships.count());
    if (env_ == nullptr || env_->design == nullptr || env_->refit_list == nullptr ||
        env_->refit_list->size() < static_cast<std::size_t>(p + 1) * block) {
        return;
    }
    sync_design(true, p);
    dstate_.rng = s_.rng;
    ShipDesign sd = design_routines();
    auto& list = *env_->refit_list;
    const auto base = static_cast<std::size_t>(p) * block;
    RecordTable queue(static_cast<int>(block), 1);
    for (std::size_t i = 0; i < block; ++i) {
        queue.w8(0, static_cast<int>(i), list[base + i]);
    }
    RecordTable enroute(data_.star_slots * 10, 1);
    for (std::size_t i = 0; i < data_.enroute_human.size(); ++i) {
        enroute.w8(0, static_cast<int>(i), data_.enroute_human[i]);
    }
    (void)sd.ai_ship_upgrade_cheat(p, queue, s_.stars, enroute, data_.empire_s16(p, 0), s_.difficulty, env_->stardate,
                                   env_->no_design_global, env_->hull_names);
    s_.rng = dstate_.rng;
    design_ships_back();
    for (std::size_t i = 0; i < block; ++i) {
        list[base + i] = static_cast<std::uint8_t>(queue.u8(0, static_cast<int>(i)));
    }
    OPENMOO2_LOG_TRACE("sim", "ai colonies: empire {}: refit check done", p);
}

// ---- buying -----------------------------------------------------------------------------------------------------
int Ai::treasury(int p) const {
    return static_cast<std::int32_t>(s_.players.u32(p, 0x32));
}

// BC to buy the rest of the first queue item (the routine the human's BUY uses as well, Economy::cost_to_buy).
int Ai::cost_to_buy(int c) const {
    return econ_.cost_to_buy(c);
}

int Ai::turns_to_produce(int c) const {
    const auto& col = s_.colonies;
    const int cost = s16(econ_.item_cost(c, col.i16(c, kQueue)));
    const int prog = col.i16(c, 0x125);
    if (cost <= prog) {
        return 1;
    }
    const int net = s16(col.i16(c, 0xE9) - col.u8(c, 0xF0));
    if (net < 1) {
        return -1;
    }
    const int n = s16(tdiv(cost - prog + net - 1, net));
    return n < 1 ? 1 : n;
}

// While some colony's first item can be bought without the treasury falling below a reserve (3/4 of it, 50..1500;
// priority colonies ignore the reserve), pick one at random weighted by 1 + 1000 x (turns / cost)^2 among the best
// quarter and buy it: the treasury pays, the colony gets the missing cost as carry for the colony step.
void Ai::buy_outright(int p) {
    auto& pl = s_.players;
    auto& col = s_.colonies;
    const int ncol = s_.num_colonies;
    // With the longer tables the sum of the upkeep does not fit 16 bits (#1764).
    const int upkeep = econ::longer_table(s_.ships) ? static_cast<std::int32_t>(pl.u32(p, 0xB4)) : pl.i16(p, 0xB4);
    OPENMOO2_LOG_TRACE("sim", "ai colonies: empire {} may buy outright: treasury {}, upkeep {}", p, treasury(p),
                       upkeep);
    int reserve = static_cast<int>(tdiv(static_cast<std::int64_t>(treasury(p)) * 3, 4));
    reserve = reserve < 0x32 ? 0x32 : (reserve > 0x5DC ? 0x5DC : reserve);
    for (core::LoopGuard guard{"ai.colonies", kLoopGuard}; guard.step();) {
        const int cash = treasury(p);
        std::vector<int> w(static_cast<std::size_t>(ncol), 0);
        bool any_flag = false;
        int best_plain = 0;
        int best_flag = 0;
        // The colonies where the rest of the item can be paid; priority colonies may go below the reserve.
        for (int c = ncol - 1; c >= 0; --c) {
            if (col.i8(c, 0) != p || col.u16(c, 0x12C) != 0 || econ_.blockaded(c) || col.u16(c, kQueue) >= 0xFFFD) {
                continue;
            }
            const int cost = cost_to_buy(c);
            if (cost <= 0 || !(cost + upkeep < cash)) {
                continue;
            }
            const bool flagged = priority[static_cast<std::size_t>(c)] != 0;
            if (!(flagged || reserve <= cash - cost - upkeep)) {
                continue;
            }
            int n = turns_to_produce(c);
            n = (n < 0 || n > 50) ? 50 : n;
            const std::int64_t v = std::min<std::int64_t>(
                static_cast<std::int64_t>(n) * n * 1000 / (static_cast<std::int64_t>(cost) * cost) + 1, 0xFFFF);
            w[static_cast<std::size_t>(c)] = static_cast<int>(v);
            if (flagged) {
                any_flag = true;
                best_flag = std::max(best_flag, static_cast<int>(v));
            } else {
                best_plain = std::max(best_plain, static_cast<int>(v));
            }
        }
        // Only candidates within three quarters of the best weight stay.
        if (best_plain != 0 || best_flag != 0) {
            for (int c = ncol - 1; c >= 0; --c) {
                int& wc = w[static_cast<std::size_t>(c)];
                if (wc == 0) {
                    continue;
                }
                if (!any_flag) {
                    if ((wc << 2) < best_plain * 3) {
                        wc = 0;
                    }
                } else if (priority[static_cast<std::size_t>(c)] == 0 || (wc << 2) < best_flag * 3) {
                    wc = 0;
                }
            }
        }
        const int pick = weighted_choice(w);
        if (pick == -1) {
            return;
        }
        const std::int64_t paid = static_cast<std::int64_t>(cash) - cost_to_buy(pick);
        pl.w32(p, 0x32, paid);
        OPENMOO2_LOG_DEBUG("sim", "ai colonies: empire {} buys the item of colony {}: treasury now {}", p, pick, paid);
        const int cost = s16(econ_.item_cost(pick, col.i16(pick, kQueue)));
        col.w16(pick, 0x12C, cost - col.i16(pick, 0x125));
    }
}

// The empire's steps before jobs are set.
void Ai::before_jobs(int p) {
    OPENMOO2_LOG_TRACE("sim", "ai colonies: empire {}: steps before the jobs", p);
    if (s_.difficulty >= 1 && war_level(p) < 3) {
        new_tech_queues(p, s_.players.u8(p, 0x323));
    }
    refresh_queued_designs(p);
    freighter_cheat(p);
    ship_upgrade_cheat(p);
    buy_outright(p);
}

// ---- the job steps ----------------------------------------------------------------------------------------------
// Research minus industry of the first unassigned and the last pop.
void Ai::min_max_ri(AiEntry& e) {
    const int c = e.c;
    if (e.first < e.end) {
        const std::uint32_t f = word(c, e.first);
        const std::uint32_t l = word(c, e.end - 1);
        e.hi = s16(prod_kind(c, f, 2) - prod_kind(c, f, 1));
        e.lo = s16(prod_kind(c, l, 2) - prod_kind(c, l, 1));
    } else {
        e.hi = -0x7FFF;
        e.lo = 0x7FFF;
    }
}

// Count the fixed pops (kinds 8 and 9), free the rest, put the fixed first.
void Ai::required(AiEntry& e) {
    const EmpireLayout& lay = layout_of(s_.players);
    const int c = e.c;
    const auto& col = s_.colonies;
    const auto& pl = s_.players;
    const int n = col.u8(c, 0x0A);
    const int owner = col.i8(c, 0);
    const bool fallback = pl.u8(owner, 0x59D) != 0;
    e.fixed = e.farm_fixed = e.work_fixed = 0;
    int counted = 0;
    for (int k = n - 1; k >= 0; --k) {
        std::uint32_t w = word(c, k);
        bool clear = true;
        if (EmpireLayout::kind_of(w) == lay.android() || EmpireLayout::kind_of(w) == lay.native()) {
            ++e.fixed;
            const int job = static_cast<int>((w & 0x1FF) >> 7);
            clear = false;
            if (job == 0) {
                ++e.farm_fixed;
            } else if (job < 2) {
                ++e.work_fixed;
            } else if (job == 2 && fallback) {
                clear = true;
            }
        }
        if (clear) {
            w &= ~kWorking;
            set_word(c, k, w);
        }
        if (lay.people_of_empire(EmpireLayout::kind_of(w)) && pl.u8(static_cast<int>(w & 0xF), 0x8B6) == 0 &&
            ((w & kFlagged) == 0 || (col.u8(c, 0x12F) > 1 && col.u8(c, 0x12F) < 4))) {
            ++counted;
        }
    }
    if (counted * 2 < n && pl.u8(owner, 0x8B1) != 0 && pl.i16(owner, 0xB0) >= 0) {
        e.flag = 1;
    }
    sort_pops(c, 0, n, [this](std::uint32_t a, std::uint32_t b) { return cmp_fixed(a, b); });
    e.first = e.fixed;
    e.end = n;
    e.limit = n;
}

// Jobs of a blockaded colony: it must feed itself, the others work or research.
void Ai::do_blockaded(AiEntry& e) {
    const int c = e.c;
    const auto& col = s_.colonies;
    required(e);
    const int n = col.u8(c, 0x0A);
    sort_pops(c, e.fixed, n - e.fixed, [this, c](std::uint32_t a, std::uint32_t b) { return cmp_fi(c, a, b); });
    if (col.u8(c, 0xDD) == 0) {
        const int job = econ_.research_stopped(c) ? 2 : 1;
        while (e.first < e.end) {
            set_job(c, e.first, job);
            ++e.first;
        }
    } else {
        for (core::LoopGuard guard{"ai.colonies", kLoopGuard}; guard.step();) {
            econ_.colony_pass(c);
            if (e.end <= e.first) {
                break;
            }
            const int upkeep = col.u8(c, 0xFF) + col.u8(c, 0xFC) + col.u8(c, 0xFD) + col.u8(c, 0xFE);
            if (col.i16(c, 0xE7) * 2 < upkeep) {
                if (e.farm_fixed >= col.u8(c, 0xE0)) {
                    // No field left, so nobody more can farm: the original looks on for ever (original-bugs.md L5,
                    // #879). The rest works as in a colony without food.
                    const int job = econ_.research_stopped(c) ? 2 : 1;
                    for (; e.first < e.end; ++e.first) {
                        set_job(c, e.first, job);
                    }
                    OPENMOO2_LOG_DEBUG("sim", "ai colonies: blockaded colony {} is short of food and has no field left",
                                       c);
                    break;
                }
                set_job(c, e.first, 0);
                ++e.farm_fixed;
                ++e.first;
            } else {
                --e.end;
                set_job(c, e.end, 1);
            }
        }
    }
    econ_.colony_pass(c);
    OPENMOO2_LOG_TRACE("sim", "ai colonies: blockaded colony {}: {} pops, {} farmers fixed", c, n, e.farm_fixed);
}

// Jobs of a free colony: a fifth of the pops and enough for the upkeep as workers, the rest left for research_industry.
void Ai::do_unblockaded(AiEntry& e) {
    const int c = e.c;
    const auto& col = s_.colonies;
    const int n = col.u8(c, 0x0A);
    int want = (n + 4) / 5;
    required(e);
    sort_pops(c, e.fixed, n - e.fixed, [this, c](std::uint32_t a, std::uint32_t b) { return cmp_fri(c, a, b); });
    if (econ_.research_stopped(c)) {
        want = 0;
    }
    for (core::LoopGuard guard{"ai.colonies", kLoopGuard}; guard.step();) {
        econ_.colony_pass(c);
        const int upkeep = col.u8(c, 0x101) + col.u8(c, 0x100) + col.u8(c, 0x102) + col.u8(c, 0x103);
        if (!(e.first < e.limit && (e.work_fixed < want || col.i16(c, 0xE9) * 2 < upkeep))) {
            break;
        }
        --e.limit;
        set_job(c, e.limit, 1);
        ++e.work_fixed;
    }
    e.end = e.limit;
    e.poll = col.u8(c, 8);
    sort_pops(c, e.fixed, e.end - e.first, [this, c](std::uint32_t a, std::uint32_t b) { return cmp_ri(c, a, b); });
    min_max_ri(e);
    OPENMOO2_LOG_TRACE("sim", "ai colonies: colony {}: {} workers, {} pops left to divide", c, e.work_fixed,
                       e.end - e.first);
}

// Balance research and industry of the empire: move pops between research and industry until the empire's ratio of
// research to industry fits.
void Ai::research_industry(int p) {
    const auto& pl = s_.players;
    int a = 10;  // industry factor
    int b = 18;  // research factor
    const int net = pl.i16(p, 0xB2);
    if (net < 0) {
        b += isqrt(-net);
    }
    if (pl.u8(p, 0x59D) != 0) {
        a = 0;
    } else if (pl.u8(p, 0x28) == 3) {
        a = 12;
    } else if (pl.u8(p, 0x28) == 4) {
        b += 2;
    }
    player_calculations(p);
    for (core::LoopGuard guard{"ai.colonies", kLoopGuard}; guard.step();) {
        const std::int64_t research = pl.i16(p, 0xAC);
        const std::int64_t industry = pl.i16(p, 0xAA);
        AiEntry* best = nullptr;
        if (static_cast<std::uint32_t>(research * b) < static_cast<std::uint32_t>(industry * a)) {
            int v = -0x7FFF;
            for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
                if (it - entries.rbegin() < static_cast<std::ptrdiff_t>(entries.size()) - n_block && v < it->hi) {
                    best = &*it;
                    v = it->hi;
                }
            }
            if (best == nullptr) {
                return;
            }
            set_job(best->c, best->first, 2);
            ++best->first;
        } else {
            int v = 0x7FFF;
            for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
                if (it - entries.rbegin() < static_cast<std::ptrdiff_t>(entries.size()) - n_block && it->lo < v) {
                    best = &*it;
                    v = it->lo;
                }
            }
            if (best == nullptr) {
                return;
            }
            --best->end;
            set_job(best->c, best->end, 1);
        }
        min_max_ri(*best);
        colony_calculation(best->c);
    }
}

// Make the first unassigned pop a farmer and refresh the entry's worth value.
void Ai::first_to_farmer(AiEntry& e) {
    const int c = e.c;
    const auto& col = s_.colonies;
    const int poll_before = col.i16(c, 8);
    set_job(c, e.first, 0);
    ++e.first;
    ++e.farm_fixed;
    econ_.colony_pass(c);
    if (col.i16(c, 8) < poll_before) {
        sort_pops(c, e.first, e.end - e.first,
                  [this, &e](std::uint32_t a, std::uint32_t b) { return cmp_fir(e, a, b); });
    }
    if (e.farm_fixed < col.u8(c, 0xE0) && e.first < col.u8(c, 0x0A)) {
        e.hi = worth_fir(e, word(c, e.first));
    } else {
        e.hi = -0x7FFF;
    }
}

// Extra farmers on unblockaded colonies while food is short; returns the "short of freighters" flag that drew the
// random top-up.
bool Ai::farmers(int p) {
    auto& pl = s_.players;
    const auto& col = s_.colonies;
    bool is_short = false;
    bool done = false;
    std::vector<AiEntry*> cand;
    const auto first_un = static_cast<std::ptrdiff_t>(n_block);
    if (static_cast<std::ptrdiff_t>(entries.size()) > first_un) {
        for (auto i = static_cast<std::ptrdiff_t>(entries.size()) - 1; i >= first_un; --i) {
            AiEntry& e = entries[static_cast<std::size_t>(i)];
            const int c = e.c;
            e.first = e.fixed;
            e.end = e.limit;
            if (e.first < e.end && e.farm_fixed < col.u8(c, 0xE0) && col.u8(c, 0xDD) > 0) {
                sort_pops(c, e.first, e.end - e.first,
                          [this, &e](std::uint32_t a, std::uint32_t b) { return cmp_fir(e, a, b); });
                e.hi = worth_fir(e, word(c, e.first));
                cand.push_back(&e);
            }
        }
        post_production(p);
        for (core::LoopGuard guard{"ai.colonies", kLoopGuard}; guard.step();) {
            if (!((pl.i16(p, 0xB0) < 0 || pl.i16(p, 0x38) < 0) && !cand.empty() && !done)) {
                break;
            }
            int best = 0;
            if (pl.i16(p, 0x38) > 0) {
                for (int i = static_cast<int>(cand.size()) - 1; i > 0; --i) {
                    if (cand[static_cast<std::size_t>(best)]->hi < cand[static_cast<std::size_t>(i)]->hi) {
                        best = i;
                    }
                }
            } else {
                is_short = true;
                best = -1;
                for (int i = static_cast<int>(cand.size()) - 1; i >= 0; --i) {
                    const int c = cand[static_cast<std::size_t>(i)]->c;
                    const int need = col.u8(c, 0xFC) + col.u8(c, 0xFD) + col.u8(c, 0xFE) + col.u8(c, 0xFF);
                    if (col.i16(c, 0xE7) * 2 < need && (best == -1 || cand[static_cast<std::size_t>(best)]->hi <
                                                                          cand[static_cast<std::size_t>(i)]->hi)) {
                        best = i;
                    }
                }
            }
            if (best == -1) {
                done = true;
                continue;
            }
            AiEntry& e = *cand[static_cast<std::size_t>(best)];
            first_to_farmer(e);
            colony_calculation(e.c);
            if (e.first >= e.end || e.farm_fixed >= col.u8(e.c, 0xE0)) {
                cand.erase(cand.begin() + best);
            }
        }
    }
    if (is_short && static_cast<int>(s_.rng.rnd(10)) <= s_.difficulty) {
        pl.w16(p, 0x36, econ::sum_held(s_.ships, pl.u16(p, 0x36) + 5));
    }
    return is_short;
}

// Workers at the end of the pop list become scientists when production goes to trade goods (or the colony's research
// would otherwise be stopped by an event).
void Ai::sanity(int p) {
    const auto& col = s_.colonies;
    for (auto i = static_cast<std::ptrdiff_t>(entries.size()) - 1; i >= static_cast<std::ptrdiff_t>(n_block); --i) {
        const AiEntry& e = entries[static_cast<std::size_t>(i)];
        const int c = e.c;
        if (!(col.u16(c, kQueue) == 0xFFFE && s_.players.u8(p, 0x59D) == 0) && !econ_.research_stopped(c)) {
            continue;
        }
        int k = e.limit - 1;
        while (e.fixed <= k && (word(c, k) & kJobMask) == 0x80) {
            set_word(c, k, (word(c, k) & ~kJobMask) | 0x100);
            --k;
        }
        colony_calculation(c);
    }
}

// All job steps of one empire; with `buildings` also the building planners.
void Ai::jobs(int p, bool buildings) {
    for (auto i = static_cast<std::ptrdiff_t>(n_block) - 1; i >= 0; --i) {
        do_blockaded(entries[static_cast<std::size_t>(i)]);
    }
    for (auto i = static_cast<std::ptrdiff_t>(entries.size()) - 1; i >= static_cast<std::ptrdiff_t>(n_block); --i) {
        do_unblockaded(entries[static_cast<std::size_t>(i)]);
    }
    research_industry(p);
    if (buildings) {
        // the empire building planner, then the colony choice for each entry
        plan_empire(p);
        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            assign_colony_building(it->c);
        }
    }
    sanity(p);
    OPENMOO2_LOG_TRACE("sim", "ai colonies: empire {}: jobs set, buildings {}", p, buildings);
    if (static_cast<std::ptrdiff_t>(entries.size()) > static_cast<std::ptrdiff_t>(n_block)) {
        farmers(p);
    } else {
        post_production(p);
    }
}

// The whole colony planner for every computer empire.
void Ai::run_planners(int num_stars, int black_hole_radius, bool buildings) {
    data_pass(num_stars, black_hole_radius);
    planner_pass(buildings);
}

void Ai::planner_pass(bool buildings) {
    for (int p = s_.num_players - 1; p >= 0; --p) {
        if (!econ_.is_ai(p)) {
            continue;
        }
        priority.assign(static_cast<std::size_t>(data_.colony_slots), 0);
        for (int c = 0; c < data_.colony_slots; ++c) {
            priority[static_cast<std::size_t>(c)] = data_.colony[static_cast<std::size_t>(c * kAiColonyInfo + 5)];
        }
        collect(p);
        OPENMOO2_LOG_DEBUG("sim", "ai colonies: planning empire {}", p);
        before_jobs(p);
        jobs(p, buildings);
    }
}

// Turns the marker 0xFFDB of the pass back into the trade goods item.
void Ai::trade_goods_after_pass() {
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.u16(c, kQueue) == 0xFFDB) {
            s_.colonies.w16(c, kQueue, 0xFFFE);
        }
    }
}

}  // namespace openmoo2::sim
