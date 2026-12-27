// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Defence moves of the fleet planner (docs/re/ai-fleet-planner.md section 5; model original/tools/ai_fleet_defence.py):
// the threatened own stars, the stars given up, the defenders' choice and their moves.
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

namespace {

// Threats are looked at over 10 turns; kTripEta is the byte of a trip plan with its turns.
constexpr int kTurns = 10;
constexpr int kMissionDefend = 5;
constexpr int kTripEta = 4;

constexpr int s8c(int v) noexcept {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(v & 0xFF));
}
constexpr int s16c(int v) noexcept {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v & 0xFFFF));
}
// Missions (+0x7F) a movable warship may have (the jump table of the original's defender list).
constexpr bool movable_mission(int m) noexcept {
    return m == 0 || m == 2 || m == 3 || m == 5 || m == 7;
}

}  // namespace

int AiFleets::compare_ratios(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
    for (;;) {
        if (a == 0) {
            return c != 0 ? -1 : 0;
        }
        if (c == 0) {
            return 1;
        }
        if (a < b) {
            if (c >= d) {
                return -1;
            }
            const std::uint32_t q1 = d / c;
            const std::uint32_t q2 = b / a;
            if (q2 != q1) {
                return q2 > q1 ? -1 : 1;
            }
            const std::uint32_t na = d % c;
            const std::uint32_t nc = b % a;
            d = a;
            b = c;
            a = na;
            c = nc;
        } else {
            if (d > c) {
                return 1;
            }
            const std::uint32_t q1 = a / b;
            const std::uint32_t q2 = c / d;
            if (q2 != q1) {
                return q2 > q1 ? -1 : 1;
            }
            a %= b;
            c %= d;
        }
    }
}

// Strength of empire `e` that is at the star (at_star) or can be there (reach) against `foe` within `turn` turns.
std::uint32_t AiFleets::at_star(int star, int e, int foe, int turn) const {
    return rd32(fd_.at_star, 4 * fd_.rows.foe_turn(star, e, foe, turn));
}

std::uint32_t AiFleets::reach(int star, int e, int foe, int turn) const {
    return rd32(fd_.reach, 4 * fd_.rows.foe_turn(star, e, foe, turn));
}

// The star a ship is at or flies to (the word holds star + 500 or + 1000 in flight).
int AiFleets::ship_destination(int ship) const {
    auto& sh = ai_.state().ships;
    int loc = sh.u16(ship, 0x65);
    const int mode = sh.u8(ship, 0x64);
    if (mode == 1) {
        loc -= 500;
    } else if (mode == 2) {
        loc -= 1000;
    }
    return s16c(loc);
}

// The ship's lowest strength against the empires and monster classes of `mask` at the star, 0x7FFF with none. The
// original also ends at 0x7FFF; with fix.ai.strong_ships a stronger ship counts in full (#1735).
int AiFleets::fleet_strength_at(int ship, std::uint32_t mask, int star) {
    const EmpireLayout& lay = layout_of(st().players);
    const bool neb = st().stars.u8(star, 0x6F) != 0;
    constexpr int kNothing = 0x7FFF, kAboveAll = 0x10000;
    const bool whole = ai_.rules().fix_strong_ships;
    int best = whole ? kAboveAll : kNothing;
    const auto lower = [whole, &best](int v) { return v < (whole ? best : s16c(best)); };
    if (lay.any_empire(mask)) {
        for (int foe = st().num_players - 1; foe >= 0; --foe) {
            if (((mask >> foe) & 1) == 0) {
                continue;
            }
            const std::size_t at = fd_.rows.at(ship, foe);
            const auto& table = ai_.strengths();
            const int plain = at < table.size() ? static_cast<int>(table[at]) : 0;
            const int v = neb ? (fd_.strength_neb[at * 2] | fd_.strength_neb[at * 2 + 1] << 8) : plain;
            if (lower(v)) {
                best = v;
            }
        }
    }
    if (lay.any_special(mask)) {
        for (int k = lay.slots; k < lay.sides(); ++k) {
            if (((mask >> k) & 1) == 0) {
                continue;
            }
            const int v = ai_.live_strength(ship, lay.side_at(k), neb) & 0xFFFF;
            if (lower(v)) {
                best = v;
            }
        }
    }
    return best == kAboveAll ? kNothing : best;
}

// Turns from star `a` to `b` and the first stop on the way, cached per (a, b, owner).
std::pair<int, int> AiFleets::turns_and_hop(int owner, int a, int b, bool any_star) {
    // 0xD3576 with the output word requested: (turns, first hop or 0xFFFF); cache [a][b][owner] 4 bytes.
    auto& cache = fd_.stop_cache;
    const auto& turns = fd_.turns;
    const auto& range = ai_.data().range;
    const auto& ext = ai_.data().range_ext;
    const auto& stars = st().stars;
    const auto& pl = st().players;
    const std::size_t c = fd_.stop_at(a, b, owner);
    if (cache.run(c, 4) == nullptr) {
        return {0xFF, 0xFFFF};  // a star or an empire outside the tables: nobody gets there
    }
    const auto tt = [&turns, slots = fd_.stars, rows = fd_.rows](int x, int y, int e) {
        return static_cast<int>(turns[rows.at(x * slots + y, e)]);
    };
    if (cache[c + 1] == 0xFF) {
        const int speed = pl.u8(owner, 0x5A0);
        if (speed != 0 && pl.u8(owner, 0x17A) != 3 && pl.u8(owner, 0x1C1) != 3) {
            if (stars.i8(a, 0x29) == -1 && stars.i8(b, 0x29) == -1) {
                const int direct = tt(a, b, owner);
                if (direct != 0xFF) {
                    const int pc = Movement::parsecs_between(stars.u16(a, 0xF), stars.u16(a, 0x11), stars.u16(b, 0xF),
                                                             stars.u16(b, 0x11));
                    const int t = (speed + pc - 1) / speed;
                    if (direct <= t) {
                        if (((range[static_cast<std::size_t>(b)] >> owner) & 1) != 0) {
                            cache[c] = static_cast<std::uint8_t>(t);
                            cache[c + 1] = static_cast<std::uint8_t>(b);
                        } else {
                            cache[c + 1] = no_stop();
                        }
                        cache[c + 2] = static_cast<std::uint8_t>(t);
                        cache[c + 3] = static_cast<std::uint8_t>(b);
                    }
                }
            }
        }
        if (cache[c + 1] == 0xFF) {
            for (int k = env_.num_stars - 1; cache[c] > 1 && k >= 0; --k) {
                const int col = stars.mask(k, 0x38);
                if (((ext[static_cast<std::size_t>(k)] >> owner) & 1) == 0 ||
                    !(k == b ||
                      (stars.u8(k, 0x16) != 6 && stars.u8(k, 0x28) != 9 && (((col >> owner) & 1) != 0 || col == 0)))) {
                    continue;
                }
                const int u = tt(a, k, owner) + tt(k, b, owner);
                const int hop = k == a ? b : k;
                if (((range[static_cast<std::size_t>(k)] >> owner) & 1) != 0 && u < cache[c]) {
                    cache[c] = static_cast<std::uint8_t>(u);
                    cache[c + 1] = static_cast<std::uint8_t>(hop);
                }
                if (u < cache[c + 2]) {
                    cache[c + 2] = static_cast<std::uint8_t>(u);
                    cache[c + 3] = static_cast<std::uint8_t>(hop);
                }
            }
        }
        if (cache[c + 1] == 0xFF) {
            cache[c + 1] = no_stop();
            if (cache[c + 3] == 0xFF) {
                cache[c + 3] = no_stop();
            }
        }
    }
    const int hop_byte = any_star ? cache[c + 3] : cache[c + 1];
    return {any_star ? cache[c + 2] : cache[c], hop_byte < no_stop() ? hop_byte : 0xFFFF};
}

// The same from where the ship is now (cached per ship and star).
std::pair<int, int> AiFleets::ship_turns(int ship, int star) {
    // 0xD383F: cache [ship][star] (turns, hop): hop 0xFF = not computed yet, no_stop() (0x48) = none.
    auto& t2 = fd_.ship_turns2;
    auto& sh = st().ships;
    const auto e = static_cast<std::size_t>(ship * fd_.ship_row2() + star * 2);
    const bool any_star = ((sh.u8(ship, 0x17 + 1) >> 3) & 1) != 0;
    if (t2[e + 1] == 0xFF) {
        const int loc = sh.i16(ship, 0x65);
        const int owner = sh.i8(ship, 0x63);
        if (loc < fd_.stars || loc >= 1000) {
            int from = loc;
            if (loc >= fd_.stars) {
                Movement mv(ms_, mr_, lr_);
                from = mv.star_at(sh.i16(ship, 0x67), sh.i16(ship, 0x69));
            }
            if (from < 0) {
                // the original reads outside the cache; a ship with a fresh order stands at a star
                return {0xFF, 0xFFFF};
            }
            const auto [turns, hop] = turns_and_hop(owner, from, star, any_star);
            t2[e] = static_cast<std::uint8_t>(turns);
            t2[e + 1] = static_cast<std::uint8_t>(hop);
        } else {
            const int dest = loc - 500;
            const int sx = sh.i16(ship, 0x67);
            const int sy = sh.i16(ship, 0x69);
            const auto& stars = st().stars;
            const auto& range = ai_.data().range;
            const auto& ext = ai_.data().range_ext;
            Movement mv(ms_, mr_, lr_);
            for (int k = env_.num_stars - 1; t2[e] > 1 && k >= 0; --k) {
                const auto ku = static_cast<std::size_t>(k);
                const bool in = ((range[ku] >> owner) & 1) != 0 || (((ext[ku] >> owner) & 1) != 0 && any_star);
                const int col = stars.mask(k, 0x38);
                const bool allowed =
                    k == star || k == dest ||
                    (stars.u8(k, 0x16) != 6 && stars.u8(k, 0x28) != 9 && (((col >> owner) & 1) != 0 || col == 0));
                if (!in || !allowed || mv.path_near_black_hole(sx, sy, stars.i16(k, 0xF), stars.i16(k, 0x11))) {
                    continue;
                }
                const int u = fd_.ship_turns[static_cast<std::size_t>(ship * fd_.ship_row() + k)] +
                              fd_.turns[fd_.turns_at(k, star, owner)];
                if (u < t2[e]) {
                    t2[e] = static_cast<std::uint8_t>(u);
                    t2[e + 1] = static_cast<std::uint8_t>(k);
                }
            }
            if (t2[e + 1] == 0xFF) {
                t2[e + 1] = no_stop();
            }
        }
    }
    return {t2[e], t2[e + 1] < no_stop() ? t2[e + 1] : 0xFFFF};
}

// The warships that may defend: those that can be re-ordered and those already under way to a threatened star.
std::vector<int> AiFleets::defence_ships(const StarIndex& index) {
    // 0xD99D8
    std::vector<int> out;
    const auto& sh = st().ships;
    for (int k = fd_.ship_list_count - 1; k >= 0; --k) {
        const int ship = ship_at(k);
        if (sh.i8(ship, 0x63) != p_) {
            continue;
        }
        if (ai_.can_order_ship(ship)) {
            if (movable_mission(sh.u8(ship, 0x7F))) {
                out.push_back(ship);
            }
        } else {
            const int dest = ship_destination(ship);
            if (dest >= 0 && dest < fd_.stars && index[static_cast<std::size_t>(dest)] != 0xFF) {
                out.push_back(ship);
            }
        }
    }
    return out;
}

// Gives up the stars where no turn has less enemy strength than own reach (a weak empire keeps its last one).
void AiFleets::drop_hopeless(std::vector<Threat>& recs, bool weak) {
    // 0xD983F
    for (int r = static_cast<int>(recs.size()) - 1; r >= 0; --r) {
        const Threat rec = recs[static_cast<std::size_t>(r)];
        bool ok = false;
        for (int t = 0; !ok && t < kTurns; ++t) {
            std::uint32_t least = 0xFFFFFFFFU;
            std::uint32_t total = 0;
            for (int foe = st().num_players - 1; foe >= 0; --foe) {
                if (rec.foe_flag[static_cast<std::size_t>(foe)] == 0) {
                    continue;
                }
                least = std::min(least, reach(rec.star, p_, foe, t));
                total += at_star(rec.star, foe, p_, t);
            }
            ok = total < least;
        }
        if (ok || (weak && recs.size() <= 1)) {
            continue;
        }
        OPENMOO2_LOG_TRACE("sim", "ai fleet defence: empire {} gives up star {}", p_, rec.star);
        recs.erase(recs.begin() + r);
        for (int i = 0; i < kTurns; ++i) {
            star_marks_[static_cast<std::size_t>(rec.star * kTurns + i)] = 1;
        }
    }
}

// Gives every defender the threatened star it helps most and moves it; repeats without stars it cannot cover.
void AiFleets::assign_defenders(std::vector<Threat>& recs, const StarIndex& index, bool weak) {
    // 0xD9A7E
    auto& sh = st().ships;
    const std::vector<int> ships = defence_ships(index);
    drop_hopeless(recs, weak);
    const auto star_slots = static_cast<std::size_t>(fd_.stars);
    ByteTable first_cover = defence_stale_;
    ByteTable need(star_slots);
    std::vector<int> str_at(star_slots, 0);
    // Until the choice stays: each round may drop the last star.
    bool done = false;
    while (!done && !recs.empty()) {
        const auto ship_slots = static_cast<std::size_t>(sh.count());
        std::vector<std::uint8_t> rec_star(ship_slots, 0xFF);
        std::vector<std::uint8_t> via(ship_slots, 0xFF);
        std::vector<std::uint8_t> best_turn(ship_slots, 0);
        std::vector<std::array<std::uint32_t, kTurns>> assigned(star_slots);
        // Each ship takes the reachable star it gets to first; ties by how far that star is covered.
        for (auto it = ships.rbegin(); it != ships.rend(); ++it) {
            const int ship = *it;
            const auto su = static_cast<std::size_t>(ship);
            const bool any_star = ((sh.u8(ship, 0x17 + 1) >> 3) & 1) != 0;
            best_turn[su] = kTurns;
            int best = -1;
            for (int r = static_cast<int>(recs.size()) - 1; r >= 0; --r) {
                const Threat& rec = recs[static_cast<std::size_t>(r)];
                const auto rs = static_cast<std::size_t>(rec.star);
                str_at[rs] = fleet_strength_at(ship, rec.mask, rec.star) & 0xFFFF;
                std::pair<int, int> th;
                if (sh.i16(ship, 0x65) < fd_.stars) {
                    th = turns_and_hop(p_, sh.i16(ship, 0x65), rec.star, any_star);
                } else {
                    th = ship_turns(ship, rec.star);
                }
                const int turns = s16c(th.first);
                if (turns >= kTurns) {
                    continue;
                }
                bool better = false;
                const int bt = best_turn[su];
                if (bt > turns) {
                    better = true;
                } else if (bt == turns) {
                    if (best == -1) {
                        better = true;
                    } else {
                        const Threat& b = recs[static_cast<std::size_t>(best)];
                        int t = bt;
                        while (t < kTurns - 1 && rec.threat[static_cast<std::size_t>(t)] == 0 &&
                               b.threat[static_cast<std::size_t>(t)] == 0) {
                            ++t;
                        }
                        const auto tu = static_cast<std::size_t>(t);
                        if (rec.threat[tu] != 0) {
                            better = b.threat[tu] == 0 ||
                                     compare_ratios(assigned[rs][tu], rec.threat[tu],
                                                    assigned[static_cast<std::size_t>(b.star)][tu], b.threat[tu]) < 0;
                        }
                    }
                }
                if (better) {
                    best = r;
                    best_turn[su] = static_cast<std::uint8_t>(turns);
                    rec_star[su] = static_cast<std::uint8_t>(rec.star);
                    via[su] = static_cast<std::uint8_t>(th.second);
                }
            }
            if (best != -1) {
                const auto bs = static_cast<std::size_t>(recs[static_cast<std::size_t>(best)].star);
                const auto add = static_cast<std::uint32_t>(ai_.planned_strength(str_at[bs]));
                for (int i = best_turn[su]; i < kTurns; ++i) {
                    assigned[bs][static_cast<std::size_t>(i)] += add;
                }
            }
        }
        // Which stars are covered, and from which turn on they have more than enough.
        bool drop = false;
        for (int r = static_cast<int>(recs.size()) - 1; r >= 0; --r) {
            const Threat& rec = recs[static_cast<std::size_t>(r)];
            const auto s = static_cast<std::size_t>(rec.star);
            bool covered = false;
            need[s] = kTurns;
            for (int t = 0; need[s] == kTurns && t < kTurns; ++t) {
                const auto tu = static_cast<std::size_t>(t);
                if ((rec.threat[tu] != 0 || rec.threat[kTurns - 1] == 0) && rec.threat[tu] <= assigned[s][tu]) {
                    if (!covered) {
                        first_cover[s] = static_cast<std::uint8_t>(t);
                    }
                    covered = true;
                    if ((rec.threat[tu] + 2U) * 4U < assigned[s][tu]) {
                        need[s] = static_cast<std::uint8_t>(t);
                    }
                }
            }
            if (!covered && !weak) {
                drop = true;
                first_cover[s] = 0xFF;
            }
        }
        if (drop) {
            OPENMOO2_LOG_TRACE("sim", "ai fleet defence: empire {} cannot cover star {}, it is left out", p_,
                               recs.back().star);
            recs.pop_back();
            continue;
        }
        done = true;
        // The moves: ships that would arrive too late stay; early ones wait.
        for (auto it = ships.rbegin(); it != ships.rend(); ++it) {
            const int ship = *it;
            const auto su = static_cast<std::size_t>(ship);
            if (via[su] == 0xFF || !ai_.can_order_ship(ship)) {
                continue;
            }
            const int dest = via[su];
            const auto trip = plan_trip({ship}, dest);
            const auto rs = static_cast<std::size_t>(rec_star[su]);
            const int eta = trip[kTripEta];
            if (s8c(need[rs]) < eta) {
                continue;
            }
            int pt = -1;
            {
                Movement mv(ms_, mr_, lr_);
                pt = mv.star_at(sh.i16(ship, 0x67), sh.i16(ship, 0x69));
            }
            sh.w8(ship, 0x7F, kMissionDefend);
            if (s8c(first_cover[rs]) > eta) {
                const int mode = sh.u8(ship, 0x64);
                if (mode == 2) {
                    sh.w16(ship, 0x65, pt);
                    sh.w8(ship, 0x64, 0);
                }
                if (mode != 1) {
                    continue;
                }
            }
            set_destination({ship}, dest, trip);
            OPENMOO2_LOG_DEBUG("sim",
                               "ai fleet defence: empire {} sends ship {} to defend star {} by way of {} ({} turns)",
                               p_, ship, static_cast<int>(rec_star[su]), dest, eta);
            // a defender between stars (pt -1) clears the previous empire's last entry; empire 0 would write in
            // front of the table (left out)
            if (p_ * fd_.fleet_row() + pt * 2 >= 0) {
                wr16(fd_.fleet, static_cast<std::size_t>(p_ * fd_.fleet_row() + pt * 2), -1);
            }
        }
    }
    defence_stale_ = first_cover;  // the next empire of the pass finds these bytes on the stack
}

// The own stars under threat with the strength against them by turn.
std::vector<AiFleets::Threat> AiFleets::defence_threats(StarIndex& index) {
    const EmpireLayout& lay = layout_of(st().players);
    const AiRows rows = fd_.rows;
    std::vector<Threat> recs;
    index.assign(static_cast<std::size_t>(fd_.stars), 0xFF);
    const auto& stars = st().stars;
    const auto& enroute = ai_.data().enroute;
    const int np = st().num_players;
    for (int s = env_.num_stars - 1; s >= 0; --s) {
        if (!stars.mask_has(s, 0x38, p_)) {
            continue;
        }
        // Fleets on the way that the empire sees.
        const auto su = static_cast<std::size_t>(s);
        for (int foe = np - 1; foe >= 0; --foe) {
            if (foe == p_) {
                continue;
            }
            const std::size_t base = rows.turn(s, foe, 0);
            if (enroute[base + 9] == 0 || (enroute[base] == 0 && fd_.visible[rows.at(s, foe)] == 0)) {
                continue;
            }
            int t = 0;
            while (enroute[base + static_cast<std::size_t>(t)] == 0) {
                ++t;
            }
            if (index[su] == 0xFF) {
                index[su] = static_cast<std::uint8_t>(recs.size());
                recs.push_back(Threat{});
                recs.back().star = s;
            }
            Threat& rec = recs[index[su]];
            rec.mask |= lay.side_bit(foe);
            rec.first = std::min(rec.first, t);
            for (int i = t; i < kTurns; ++i) {
                rec.threat[static_cast<std::size_t>(i)] += at_star(s, foe, p_, i);
            }
            rec.foe_flag[static_cast<std::size_t>(foe)] = 1;
            rec.foe_turn[static_cast<std::size_t>(foe)] = static_cast<std::uint8_t>(t);
        }
        if (index[su] != 0xFF) {
            Threat& rec = recs[index[su]];
            for (int i = rec.first; i < kTurns; ++i) {
                if (rec.threat[static_cast<std::size_t>(i)] == 0) {
                    rec.threat[static_cast<std::size_t>(i)] = 1;
                }
            }
        }
    }
    // Monsters in orbit of or under way to own stars.
    // monsters in orbit of or flying to own colonised stars: [star][class] turn and strength
    struct Mon {
        int turn = 0;
        std::uint32_t strength = 0;
    };
    std::vector<std::array<Mon, kSpecialOwners>> mon(static_cast<std::size_t>(fd_.stars));
    bool seen = false;
    auto& sh = st().ships;
    for (int i = st().num_ships - 1; i >= 0; --i) {
        const int owner = sh.i8(i, 0x63);
        if (!lay.special(owner) || lay.special_index(owner) >= kSpecialOwners || sh.u8(i, 0x14) == 0) {
            continue;
        }
        const int mode = sh.u8(i, 0x64);
        int s = 0;
        if (mode == 0) {
            s = sh.i16(i, 0x65);
        } else if (mode == 1 || mode == 2) {
            s = s16c(sh.i16(i, 0x65) - (mode == 1 ? 500 : 1000));
        } else {
            continue;
        }
        if (s < 0 || s >= fd_.stars || !stars.mask_has(s, 0x38, p_)) {
            continue;
        }
        Mon& e = mon[static_cast<std::size_t>(s)][static_cast<std::size_t>(lay.special_index(owner))];
        e.strength += static_cast<std::uint32_t>(ai_.live_strength(i, p_, false) & 0xFFFF);
        if (e.strength == 0) {
            e.strength = 1;
        }
        if (mode == 0) {
            e.turn = 0;
        } else {
            e.turn = std::min(e.turn, sh.u8(i, 0x6D));
        }
        seen = true;
    }
    // They join the star's record, one bit per monster class.
    if (seen) {
        for (int cls = kSpecialOwners - 1; cls >= 0; --cls) {
            const std::uint32_t bit = 1U << (lay.slots + cls);
            for (int s = env_.num_stars - 1; s >= 0; --s) {
                const Mon& e = mon[static_cast<std::size_t>(s)][static_cast<std::size_t>(cls)];
                if (e.strength == 0) {
                    continue;
                }
                const auto su = static_cast<std::size_t>(s);
                if (index[su] == 0xFF) {
                    index[su] = static_cast<std::uint8_t>(recs.size());
                    recs.push_back(Threat{});
                    recs.back().star = s;
                }
                Threat& rec = recs[index[su]];
                rec.mask |= bit;
                rec.first = std::min(rec.first, e.turn);
                for (int k = rec.first; k < kTurns; ++k) {
                    rec.threat[static_cast<std::size_t>(k)] += e.strength;
                }
            }
        }
    }
    return recs;
}

// Defence part of one empire's planner.
void AiFleets::defence() {
    // 0xD9F85
    StarIndex index(static_cast<std::size_t>(fd_.stars), 0);
    std::vector<Threat> recs = defence_threats(index);
    OPENMOO2_LOG_TRACE("sim", "ai fleet defence: empire {} has {} threatened stars", p_, recs.size());
    if (!recs.empty()) {
        assign_defenders(recs, index, ai_.data().empire_s16(p_, 6) <= 3);
    }
}

}  // namespace openmoo2::sim
