// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The classic AI's empire building planner (docs/re/ai-colonies.md 6c, model original/tools/ai_planner.py): what an AI
// empire queues in its idle colonies each turn (forced items, the outpost plan, warships, freighters, spies,
// transports), with the ship design draws of its warship picks.
#include <algorithm>
#include <array>
#include <cstdint>

#include "ai_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
// Queue offset and the queue values the planner writes.
constexpr int kQueue = 0x115;
constexpr int kQNothingYet = 0xFFDA, kQTradePending = 0xFFDB, kQFreighter = 0xFFF1, kQSpy = 0xFFF9;
// Buildings built at once against enemy fleets, in this order.
constexpr std::array kForceItems{0x1A, 0x1B, 0x28, 8, 0x29, 0x1C, 0x18, 0x17};
constexpr int kOutpostItem = 0x0B, kTransportBuilding = 0x16;
// Player fields: range, ship yard technology, design slots, money.
constexpr int kPRange = 0x324, kPShipYardTech = 0x5A0, kPDesign0 = 0x326, kDesignSize = 99, kPDesign5 = 0x515,
              kPUpkeep = 0xB4, kPNet = 0xB2, kPTreasury = 0x32;
// Technologies the planner asks for.
constexpr int kTOutpost = 0x13F, kTColonyShip = 0x140, kTFreight = 0x15C, kTTransport = 0x1D4, kTGroundA = 0x1C0,
              kTGroundB = 0x132, kTGroundC = 0x1BF, kTBigA = 0x1D1, kTBigB = 0x14E;
constexpr int kShipModeQueued = 6, kShipModeFree = 5;

constexpr int u16c(std::int64_t v) noexcept {
    return static_cast<int>(v & 0xFFFF);
}
}  // namespace

namespace {
// A colony's worth for building ships: an eighth of its pops plus its net industry.
int industry_worth(const RecordTable& col, int c) {
    return (col.u8(c, 0x0A) >> 3) + col.i16(c, 0xE9) - col.u8(c, 0xF0);
}

// Has one of the orbital bases that can build large ships.
bool can_build_large_ships(const RecordTable& col, int c) {
    return col.u8(c, 0x15E) != 0 || col.u8(c, 0x13E) != 0 || col.u8(c, 0x15F) != 0;
}

// Close queue slot k: the slots behind move up, the last becomes empty; a repeat marker landing in slot k goes too.
void squish_slot(RecordTable& col, int c, int k) {
    for (;;) {
        for (int j = k; j < 6; ++j) {
            col.w16(c, kQueue + 2 * j, col.u16(c, kQueue + 2 * (j + 1)));
        }
        col.w16(c, kQueue + 12, 0xFFFF);
        if (col.u16(c, kQueue + 2 * k) != 0xFFF6) {
            return;
        }
    }
}

// Deletes queue slot k; a ship in production there is released.
void delete_slot(RecordTable& col, RecordTable& ships, int c, int k) {
    const int q = col.i16(c, kQueue + 2 * k);
    if (q < -99) {
        const int s = -(q + 100);
        ships.w8(s, 0x64, kShipModeFree);
        ships.w16(s, 0x65, 0xFFFF);
    }
    squish_slot(col, c, k);
}
}  // namespace

// Queues something at every idle colony of a computer empire.
void Ai::plan_empire(int p) {
    if (env_ == nullptr || env_->design == nullptr) {
        return;
    }
    auto& col = s_.colonies;
    auto& pl = s_.players;
    auto& ships = s_.ships;
    AiNeeds& nm = needs_;
    const int kind = pl.u8(p, 0x28);
    int war = war_level(p);
    const std::int64_t treasury = static_cast<std::int32_t>(pl.u32(p, kPTreasury));
    const int net = pl.i16(p, kPNet);
    const std::int64_t upkeep = static_cast<std::int32_t>(pl.u32(p, kPUpkeep));
    const bool poor = treasury + net < upkeep;
    int reserve = (poor || treasury < 0x5DC) ? 0 : isqrt_of_balance(tdiv(net, 64), r_.fix_shortage_as_wealth);
    reserve = std::min(reserve, 10);
    if (pl.u8(p, 0x816) != 0 && war == 0) {
        war = (kind == 1 ? 1 : 0) + 1;
    }
    bool queue_trade = false;
    const auto star_of = [&](int c) { return static_cast<int>(s_.planets.u8(econ_.planet_of(c), 2)); };

    // 1. the colonies that need an item
    // Also the colonies that are blockaded, marked by the data pass or poor: their running item may be dropped.
    std::vector<int> lst;
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (col.i8(c, 0) != p || col.u8(c, 6) != 0 || col.u8(c, 0x0A) == 0 || econ_.production_blackout(c)) {
            continue;
        }
        if (econ_.blockaded(c) || data_.colony_rec(c)[5] != 0 || poor) {
            bool act = false;
            const int q0 = col.i16(c, kQueue);
            if (q0 < -99) {
                act = ships.u8(-(q0 + 100), 0x11) != 0;
            } else {
                const int u = q0 & 0xFFFF;
                if (u >= 0xFFF9) {
                    if (u > 0xFFFC) {
                        if (u == 0xFFFE) {
                            queue_trade = true;
                            act = true;
                        }
                    } else {
                        act = true;
                    }
                }
            }
            if (act) {
                delete_slot(col, ships, c, 0);
            }
        }
        const int u = col.u16(c, kQueue);
        if (u == 0xFFFD || u == 0xFFFF || u == 0xFFFE) {
            if (u == 0xFFFE) {
                queue_trade = true;
            }
            col.w16(c, kQueue, kQNothingYet);
            lst.push_back(c);
        }
    }
    if (queue_trade) {
        player_calculations(p);
    }
    OPENMOO2_LOG_TRACE("sim", "ai planner: empire {}: {} colonies need an item (war level {}, reserve {}, poor {})", p,
                       lst.size(), war, reserve, poor);
    if (lst.empty()) {
        return;
    }
    bool no_ships = pl.i16(p, kPRange) == 0 || pl.u8(p, kPShipYardTech) == 0;
    int spies_made = 0;
    int freighters_made = 0;
    const int best = s16(best_free_planet(p));
    bool want = false;
    std::array<std::uint8_t, kDesignSize> doom{};
    const bool kind2 = kind == 2;

    // 2. forced items against enemy fleets and for conquered colonies
    for (std::size_t i = 0; i < lst.size();) {
        const int c = lst[i];
        const bool arriving = war != 0 && data_.enroute_human[static_cast<std::size_t>(star_of(c) * 10 + 9)] != 0;
        if (!arriving && !colony_is_conquered(c)) {
            ++i;
            continue;
        }
        bool done = false;
        for (const int item : kForceItems) {
            if (can_build(c, item) != 0) {
                col.w16(c, kQueue, item);
                OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} builds defence item {}", p, c, item);
                lst.erase(lst.begin() + static_cast<std::ptrdiff_t>(i));
                done = true;
                break;
            }
        }
        if (!done) {
            ++i;
        }
    }

    // 3. outpost plan
    if (best != -1) {
        const int wanted_total = nm.i32(AiNeeds::strength(p));
        const int wanted_str = nm.i32(AiNeeds::strength(p) + 8);
        const bool go =
            data_.empire_s16(p, 10) == 0 || (war == 0 && wanted_total > 0) || wanted_str < 10 || reserve > 1;
        if (go && pl.u8(p, kTColonyShip) == 3 && !no_ships) {
            std::int64_t v = data_.planet_worth[static_cast<std::size_t>(p * data_.planet_slots + best)];
            if (war > 0) {
                v >>= 2;
            }
            const std::int64_t extra =
                std::min<std::int64_t>(v / 2, static_cast<std::int64_t>(data_.empire_s16(p, 2)) * 10);
            v += extra;
            const int base = kind2 ? 100 : 200;
            if (base + static_cast<std::int64_t>(s_.rng.rnd(700)) < (reserve + 0x40) * v) {
                want = true;
            }
        }
    }
    // Colonies sorted by industry worth, the strongest last.
    watcom_sort<int>(
        lst,
        [this](const int& a, const int& b) {
            return s16(industry_worth(s_.colonies, a)) - s16(industry_worth(s_.colonies, b));
        },
        true);
    if (pl.u8(p, kTOutpost) == 3) {
        auto idx = static_cast<std::ptrdiff_t>(lst.size());
        while (want) {
            const std::ptrdiff_t e = idx;
            --idx;
            if (e <= 0) {
                break;
            }
            const int c = lst[static_cast<std::size_t>(idx)];
            if (econ_.blockaded(c) || s16(industry_worth(col, c)) < 13) {
                continue;
            }
            if (star_of(c) != static_cast<int>(s_.planets.u8(best, 2))) {
                continue;
            }
            want = false;
            if (col.u8(c, 0x141) != 1) {
                col.w16(c, kQueue, kOutpostItem);
                OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} builds the outpost item for planet {}", p,
                                   c, best);
                lst.erase(lst.begin() + idx);
            }
        }
    }
    if (want && pl.u8(p, kTColonyShip) == 3) {
        const int flag = (kind2 && s_.rng.rnd(5) == 1) ? 1 : 0;
        if (flag >= nm.u8(AiNeeds::colony_ships(p))) {
            // The chance falls by the lead of the largest empire. The original ends at none, the fix at 5 in 100
            // (#1736).
            constexpr int kChanceEven = 0x32, kLeastChance = 5;
            const int no_order = data_.empire_s16(p, 2) + kChanceEven;
            const int above = r_.fix_settlers_when_behind ? std::min(no_order, 100 - kLeastChance) : no_order;
            auto idx = static_cast<std::ptrdiff_t>(lst.size());
            while (want) {
                const std::ptrdiff_t e = idx;
                --idx;
                if (e <= 0) {
                    break;
                }
                const int c = lst[static_cast<std::size_t>(idx)];
                if (econ_.blockaded(c) || s16(industry_worth(col, c)) < 0x14) {
                    continue;
                }
                if (static_cast<int>(s_.rng.rnd(100)) > above) {
                    load_support_design(p, 1);
                    const int s = create_ship(p, 5, c);
                    if (s == -1) {
                        no_ships = true;
                    } else {
                        ships.w8(s, 0x64, kShipModeQueued);
                        col.w16(c, kQueue, -(s + 100));
                        OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} builds colony ship {}", p, c, s);
                        lst.erase(lst.begin() + idx);
                    }
                    want = false;
                }
            }
        }
    }

    // 4. the main loop: one colony after the other
    // Offsets of this empire's entries in the needs table.
    const int freight_wanted = AiNeeds::wanted_freight(p);
    const int spies_wanted = AiNeeds::spies(p) + 1;
    const int transports_wanted = AiNeeds::transports(p) + 1;
    const int total_a = AiNeeds::strength(p);
    const int wanted_a = AiNeeds::strength(p) + 8;
    while (!lst.empty()) {
        const std::size_t n = lst.size();
        const auto idx = static_cast<std::ptrdiff_t>(n) - 1;
        const int c = lst[static_cast<std::size_t>(idx)];
        const int rec_c = data_.colony_rec(c)[5];
        const int rec_i =
            data_.colony_rec(static_cast<int>(idx))[5];  // the original reads the record of the list POSITION
        // The money test reads the player record again: the recalculations above (trade goods heads, earlier crises)
        // change the income in between.
        const std::int64_t now_treasury = static_cast<std::int32_t>(pl.u32(p, kPTreasury));
        const int now_net = pl.i16(p, kPNet);
        const std::int64_t now_upkeep = static_cast<std::int32_t>(pl.u32(p, kPUpkeep));
        if (!(now_treasury + now_net >= now_upkeep || now_net >= 0 || s16(col.i16(c, 0xE9)) <= col.u8(c, 0xF0))) {
            col.w16(c, kQueue, kQTradePending);
            OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} short of money, trade goods once done", p, c);
            lst.pop_back();
            colony_calculation(c);
            continue;
        }
        // Weights: 0 warship, 1 freighters, 3 spies, 4 transports, 5 nothing.
        std::vector<int> weights(6, 0);
        if (nm.i32(wanted_a) > 0 && pl.i16(p, kPRange) != 0 && pl.u8(p, kPShipYardTech) != 0 && !no_ships) {
            weights[0] = static_cast<int>(tdiv(static_cast<std::int64_t>(nm.i32(wanted_a)) * 1000,
                                               static_cast<std::int64_t>(nm.i32(total_a)) + nm.i32(wanted_a)));
            if (war > 0) {
                weights[0] = static_cast<int>((static_cast<std::uint32_t>(weights[0]) << 1) & 0xFFFFFFFFU);
            }
        }
        if (rec_c == 0 && nm.u8(freight_wanted) != 0 && freighters_made < 2 && pl.u8(p, kTFreight) == 3) {
            weights[1] = (nm.u8(freight_wanted) + 5) * 100 - freighters_made * 200;
            if (war > 0) {
                weights[1] /= war * war;
            }
        }
        if (rec_c == 0 && nm.u8(spies_wanted) != 0 && spies_made < 8) {
            weights[3] = (nm.u8(spies_wanted) + 10) * 100 - spies_made * 100;
            if (war > 0) {
                weights[3] /= war * war;
            }
        }
        if (rec_c == 0 && nm.u8(transports_wanted) != 0 && pl.u8(p, kTTransport) == 3 && !no_ships) {
            weights[4] = (nm.u8(transports_wanted) + 5) * 100;
            if (war > 0) {
                weights[4] = (weights[4] * 3) >> 1;
            }
        }
        weights[5] = war == 0 ? 0x14D : 0x15E - 100 * war;
        // Draws until the colony has an item or the draw says nothing.
        while (lst.size() == n) {
            const int ch = weighted_choice(weights);
            if (ch == -1 || ch == 5) {
                lst.pop_back();
                OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} draws nothing this turn", p, c);
            } else if (ch == 0) {
                no_ships =
                    build_ship_item(p, lst, c, static_cast<int>(idx), war, rec_c, rec_i, doom, weights, no_ships);
            } else if (ch == 1) {
                if (!econ_.blockaded(c) && s16(industry_worth(col, c)) > 11) {
                    col.w16(c, kQueue, kQFreighter);
                    lst.pop_back();
                    ++freighters_made;
                    nm.w8(freight_wanted, nm.u8(freight_wanted) - 1);
                } else {
                    weights[1] = 0;
                }
            } else if (ch == 3) {
                if (!econ_.blockaded(c) && s16(industry_worth(col, c)) > 14) {
                    col.w16(c, kQueue, kQSpy);
                    lst.pop_back();
                    nm.w8(spies_wanted, nm.u8(spies_wanted) - 1);
                } else {
                    weights[3] = 0;
                }
            } else if (ch == 4) {
                if (!econ_.blockaded(c) && s16(industry_worth(col, c)) > 13) {
                    if (col.u8(c, 0x14C) == 0) {
                        col.w16(c, kQueue, kTransportBuilding);
                        lst.pop_back();
                        nm.w8(transports_wanted, nm.u8(transports_wanted) - 1);
                    } else {
                        load_support_design(p, 2);
                        const int s = create_ship(p, 5, c);
                        if (s == -1) {
                            no_ships = true;
                            weights[4] = 0;
                        } else {
                            ships.w8(s, 0x64, kShipModeQueued);
                            col.w16(c, kQueue, -(s + 100));
                            lst.pop_back();
                            nm.w8(transports_wanted, nm.u8(transports_wanted) - 1);
                        }
                    }
                } else {
                    weights[4] = 0;
                }
            } else {
                // a refit (its weight is always 0) cannot be drawn
                lst.pop_back();
            }
        }
    }
    (void)spies_made;
}

// Case 0 of the main loop: the nine-way weighted draw of a warship design (slots 0..4, the hull class 5 design) or a
// ground item (0x28, 8, 0x29); returns the new "no ships" flag and zeroes weights[0] on a failed ship creation.
bool Ai::build_ship_item(int p, std::vector<int>& lst, int c, int idx, int war, int rec_c, int rec_i,
                         std::array<std::uint8_t, kDesignRecord>& doom, std::vector<int>& weights, bool no_ships) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    auto& ships = s_.ships;
    AiNeeds& nm = needs_;
    // The original asks the costs at colony 0 and takes the priority mark of the colony whose number is the list
    // position. Fix: both of the colony that builds.
    const int cost_at = r_.fix_colony_worth_flags ? c : 0;
    if (r_.fix_colony_worth_flags) {
        rec_i = rec_c;
    }
    const int star = s_.planets.u8(econ_.planet_of(c), 2);
    const std::uint8_t* cnt = data_.counts(star, p);
    const int s0 = cnt[0];
    const int s1 = cnt[1];
    const int s2 = cnt[2];
    int v = s16(industry_worth(col, c));
    const int net = pl.i16(p, kPNet);
    const std::int64_t treasury = static_cast<std::int32_t>(pl.u32(p, kPTreasury));
    if (net > 5 && treasury > 0x32) {
        v += isqrt(net) + isqrt(isqrt(treasury));
    }
    bool f28 = false;
    bool f8 = false;
    bool f29 = false;
    std::vector<int> w(9, 0);
    const int w2 = 2 * war;
    // Ground items and ship hulls are weighted by what the colony can pay with its industry `v`.
    const auto cost = [&](int slot) {
        return static_cast<std::int64_t>(pl.i16(p, kPDesign0 + slot * kDesignSize + 0x5E));
    };
    const auto prod_cost = [&](int item) { return static_cast<std::int64_t>(s16(econ_.item_cost(cost_at, item))); };
    const auto bonus = [&]() {
        const int d = pl.i16(p, 0x3C) - pl.i16(p, 0x3A);
        return pl.i16(p, 0x3A) < pl.i16(p, 0x3C) ? 2 * d : 0;
    };
    if (cost(0) <= static_cast<std::int64_t>(w2 + 0x1E) * v) {
        w[0] = 2;
        if (cost(1) <= static_cast<std::int64_t>(w2 + 0x21) * v) {
            w[1] = 16;
            w[0] = 1;
            if (col.u8(c, 0x15F) == 0) {
                if (pl.u8(p, kTGroundA) == 3 && prod_cost(0x29) <= static_cast<std::int64_t>(w2 + 0x1F) * v) {
                    w[8] = u16c(2 * s0 + 8 + 4 * s1 + 8 * s2 + 8 * rec_i);
                    f29 = true;
                    w[8] = u16c(w[8] + bonus());
                }
                if (col.u8(c, 0x13E) == 0) {
                    if (pl.u8(p, kTGroundB) == 3 && prod_cost(8) <= static_cast<std::int64_t>(w2 + 0x21) * v) {
                        w[7] = u16c(3 * s0 + 10 + 5 * s1 + 10 * s2 + 10 * rec_i);
                        f8 = true;
                        w[7] = u16c(w[7] + bonus());
                    }
                    if (col.u8(c, 0x15E) == 0 && pl.u8(p, kTGroundC) == 3 &&
                        prod_cost(0x28) <= static_cast<std::int64_t>(w2 + 0x23) * v) {
                        w[6] = u16c(4 * s0 + 0xC + 6 * s1 + 10 * s2 + 10 * rec_i);
                        f28 = true;
                        w[6] = u16c(w[6] + bonus());
                    }
                }
            }
        }
    }
    if (!can_build_large_ships(col, c)) {
        // Without a large base the ground items get more weight, with one the larger hulls.
        if (f28) {
            w[6] = u16c(w[6] + rec_c * 7 + 2);
        }
        if (f8) {
            w[7] = u16c(w[7] + rec_c * 6 + 2);
        }
        if (f29) {
            w[8] = u16c(w[8] + rec_c * 5 + 2);
        }
    } else {
        const int hull = nm.i32(AiNeeds::ships(p) + 0x24);
        if (hull >= 2 && static_cast<std::int64_t>(w2 + 0x2D) * v >= cost(2)) {
            w[2] = 0x20;
            w[1] /= 5;
            if (hull >= 3 && static_cast<std::int64_t>(w2 + 0x37) * v >= cost(3)) {
                w[3] = 0x40;
                w[2] = 5;
                if (pl.u8(p, kTBigA) == 3 && hull >= 4 && cost(4) <= static_cast<std::int64_t>(w2 + 0x30) * v) {
                    w[4] = 100;
                }
                if (pl.u8(p, kTBigB) == 3 && hull >= 5) {
                    if (s16(doom[0x5E] | (doom[0x5F] << 8)) == 0) {
                        top_class_design(p, doom);
                    }
                    if (s16(doom[0x5E] | (doom[0x5F] << 8)) <= static_cast<std::int64_t>(w2 + 0x30) * v) {
                        w[5] = 0x96;
                    }
                }
            }
        }
    }
    if (nm.i32(AiNeeds::strength(p)) != 0 && s_.rng.rnd(5) == 1) {
        w[0] = 0;
    }
    const int ch = s16(weighted_choice(w));
    const int wanted = AiNeeds::strength(p) + 8;
    if (ch == -1) {
        weights[0] = 0;
    } else if (ch >= 0 && ch <= 5) {
        if (ch == 5) {
            for (int i = 0; i < kDesignSize; ++i) {
                pl.w8(p, kPDesign5 + i, doom[static_cast<std::size_t>(i)]);
            }
        }
        const int s = create_ship(p, ch, c);
        OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} draws warship choice {}", p, c, ch);
        if (s == -1) {
            no_ships = true;
            weights[0] = 0;
        } else {
            ships.w8(s, 0x64, kShipModeQueued);
            col.w16(c, kQueue, -(s + 100));
            lst.erase(lst.begin() + idx);
            // The new ship has no strength in the table, so the original takes off 0 (#1737).
            // Only the original's number is read as a signed word: a strength above 32,767 taken off as one below zero
            // would raise the need with every order.
            const int covered =
                r_.fix_ships_on_order ? ordered_ship_strength(s) : planned_strength(mean_ship_strength(strengths_, s));
            nm.w32(wanted, static_cast<std::int64_t>(nm.i32(wanted)) - covered);
            OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} builds warship {} from design {}", p, c, s, ch);
        }
    } else if (ch >= 6 && ch <= 8) {
        int item = 0;
        int sub = 0;
        if (ch == 6) {
            item = 0x28;
            sub = s0 + s1 + 2 * s2;
        } else if (ch == 7) {
            item = 8;
            sub = s0 + 2 * s1 + 3 * s2;
        } else {
            item = 0x29;
            sub = s0 + 4 * s1 + 6 * s2;
        }
        col.w16(c, kQueue, item);
        OPENMOO2_LOG_DEBUG("sim", "ai planner: empire {}: colony {} builds ground item {}", p, c, item);
        lst.erase(lst.begin() + idx);
        nm.w32(wanted, static_cast<std::int64_t>(nm.i32(wanted)) - sub);
    }
    return no_ships;
}
// A new ship of design slot `slot` at colony c, named by the ship name option.

int Ai::create_ship(int p, int slot, int c) {
    econ_.set_ship_name_formats(env_->ship_name_format, env_->ship_name_format_short);
    OPENMOO2_LOG_TRACE("sim", "ai planner: empire {}: ship of design {} at colony {}", p, slot, c);
    return econ_.create_ship(p, slot, c, env_->tactical_off != 0);
}

void Ai::refit_target_ship(int p, int ship, int slot) {
    remember_refit(s_.players, s_.ships, ship);
    sync_design(false, p);
    ShipDesign sd = design_routines();
    const RecordTable design = sd.slot_copy(p, slot);
    const int old_cost = s_.ships.i16(ship, 0x5E);
    const std::int64_t new_cost = sd.cost_of_design(p, design);
    for (int k = 0; k < kDesignSize; ++k) {  // the popup copies the chosen design into the scratch slot first
        s_.players.w8(p, kPDesign5 + k, design.u8(0, k));
    }
    for (int k = 0; k < kDesignSize; ++k) {
        s_.ships.w8(ship, k, design.u8(0, k));
    }
    s_.ships.w8(ship, 0x64, 4);
    s_.ships.w16(ship, 0x5E,
                 static_cast<int>(sd.refit_price(s_.ships.u8(ship, 0x10), static_cast<int>(new_cost), old_cost)));
    OPENMOO2_LOG_TRACE("sim", "ai planner: empire {}: ship {} refits to design {} (old cost {}, new cost {})", p, ship,
                       slot, old_cost, new_cost);
}

// The colony ship (kind 1) or transport (kind 2) design the planner builds goes into the empire's design slot 5.
void Ai::load_support_design(int p, int kind) {
    auto& pl = s_.players;
    const DesignRules& dr = *env_->design;
    sync_design(false, p);
    ShipDesign sd = design_routines();
    std::array<std::uint8_t, kDesignSize> d{};
    const std::string& name = kind == 1   ? env_->colony_ship_name
                              : kind == 4 ? env_->outpost_ship_name
                                          : env_->transport_name;
    for (std::size_t i = 0; i < name.size() && i < 16; ++i) {
        d[i] = static_cast<std::uint8_t>(name[i]);
    }
    d[0x10] = 0;
    d[0x11] = static_cast<std::uint8_t>(kind);
    d[0x12] = 0;
    const int drive = sd.look_drive(p);
    d[0x13] = static_cast<std::uint8_t>(drive);
    d[0x15] = 0;
    const int arm = sd.look_armour(p);
    d[0x16] = static_cast<std::uint8_t>(arm > 1 ? arm - 1 : arm);
    int cost_base = 0;
    if (kind == 1 || kind == 4) {
        d[0x17 + (0xB >> 3)] = static_cast<std::uint8_t>(d[0x17 + (0xB >> 3)] | (1 << (0xB & 7)));
        d[0x5C] = kind == 1 ? 0x2D : 0x2E;
        cost_base = kind == 1 ? 500 : 100;
    } else {
        d[0x5C] = 0x2F;
        cost_base = 100;
    }
    const auto& row = dr.drive[static_cast<std::size_t>(std::clamp(drive, 0, kDesignDrives - 1))];
    d[0x14] = static_cast<std::uint8_t>(row[25] & 0xFF);
    const int cost = econ_.govt_cost_reduction(p, cost_base);
    d[0x5E] = static_cast<std::uint8_t>(cost & 0xFF);
    d[0x5F] = static_cast<std::uint8_t>((cost >> 8) & 0xFF);
    d[0x60] = static_cast<std::uint8_t>(row[static_cast<std::size_t>(13 + d[0x10])] & 0xFF);
    for (int i = 0; i < kDesignSize; ++i) {
        pl.w8(p, kPDesign5 + i, d[static_cast<std::size_t>(i)]);
    }
    OPENMOO2_LOG_TRACE("sim", "ai planner: empire {}: support design of kind {} loaded, cost {}", p, kind, cost);
}

void Ai::store_top_class_design(int p) {
    if (env_ == nullptr || env_->design == nullptr) {
        return;
    }
    std::array<std::uint8_t, kDesignRecord> buf{};
    for (int i = 0; i < kDesignRecord; ++i) {
        buf[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(s_.players.u8(p, kPDesign5 + i));
    }
    top_class_design(p, buf);
    for (int i = 0; i < kDesignRecord; ++i) {
        s_.players.w8(p, kPDesign5 + i, buf[static_cast<std::size_t>(i)]);
    }
}

void Ai::load_largest_design(int p) {
    if (env_ == nullptr || env_->design == nullptr || env_->tactical_off == 0 ||
        !env_->design->fix_largest_class_simple) {
        return;
    }
    store_simple_class_design(p);
}

void Ai::store_simple_class_design(int p) {
    if (env_ == nullptr || env_->design == nullptr) {
        return;
    }
    sync_design(false, p);
    RecordTable rec(kDesignRecord, 1);
    design_routines().strategic_design(rec, p, 5, env_->hull_names);
    for (int i = 0; i < kDesignRecord; ++i) {
        s_.players.w8(p, kPDesign5 + i, rec.u8(0, i));
    }
}

// The hull class 5 design on the empire's technology (the AI design routine; it draws), the class name over the name.
void Ai::top_class_design(int p, std::array<std::uint8_t, kDesignRecord>& buf) {
    sync_design(false, p);
    dstate_.rng = s_.rng;
    ShipDesign sd = design_routines();
    RecordTable rec(kDesignRecord, 1);
    for (int i = 0; i < kDesignRecord; ++i) {
        rec.w8(0, i, buf[static_cast<std::size_t>(i)]);
    }
    if (dstate_.tactical_off != 0 && env_->design != nullptr && env_->design->fix_largest_class_simple) {
        sd.strategic_design(rec, p, 5, env_->hull_names);  // as the other five classes; this draws nothing
    } else {
        sd.ai_design_ship(p, rec, 5, env_->no_design_global, s_.difficulty, env_->hull_names);
    }
    s_.rng = dstate_.rng;
    for (int i = 0; i < kDesignRecord; ++i) {
        buf[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(rec.u8(0, i));
    }
    if (env_->hull_names.size() > 5) {
        const std::string name = env_->hull_names[5];
        for (std::size_t i = 0; i < name.size() && i < kDesignRecord - 1; ++i) {
            buf[i] = static_cast<std::uint8_t>(name[i]);
        }
        if (name.size() < kDesignRecord) {
            buf[name.size()] = 0;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai planner: empire {}: hull class 5 design made", p);
}

// Warships (kind 0) at the head of a colony's queue take the empire's current design of their hull class (hull class 5
// takes a fresh hull class 5 design, made again while its cost field is 0).
void Ai::refresh_queued_designs(int p) {
    if (env_ == nullptr || env_->design == nullptr) {
        return;
    }
    auto& col = s_.colonies;
    auto& pl = s_.players;
    auto& ships = s_.ships;
    std::array<std::uint8_t, kDesignRecord> buf{};
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        const int c = it->c;
        const int q = col.i16(c, kQueue);
        if (q > -100) {
            continue;
        }
        const int s = -(q + 100);
        if (ships.u8(s, 0x11) != 0) {
            continue;
        }
        const int hull = ships.u8(s, 0x10);
        std::array<std::uint8_t, kDesignRecord> src{};
        if (hull < 5) {
            for (int i = 0; i < kDesignRecord; ++i) {
                src[static_cast<std::size_t>(i)] =
                    static_cast<std::uint8_t>(pl.u8(p, kPDesign0 + hull * kDesignRecord + i));
            }
        } else {
            if (s16(buf[0x5E] | (buf[0x5F] << 8)) == 0) {
                top_class_design(p, buf);
            }
            src = buf;
        }
        for (int i = 0; i < kDesignRecord; ++i) {
            ships.w8(s, i, src[static_cast<std::size_t>(i)]);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai planner: empire {}: queued warships take the current designs", p);
}

}  // namespace openmoo2::sim
