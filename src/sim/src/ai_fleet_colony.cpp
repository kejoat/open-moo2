// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Colony ships of the fleet planner (docs/re/ai-fleet-planner.md section 4; model original/tools/ai_fleet_colony.py):
// the colonisable list, the claimed planets and the colony ship dispatch with escorts and staging stars.
#include <algorithm>
#include <cstdint>
#include <utility>

#include "ai_internal.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
constexpr int kNoTurns = 0x7FFF;   // "no trip" turn count of the colony routines
constexpr int kEscortMission = 4;  // ship +0x7F of the escorts that go with a colony ship
constexpr int kHuman = 100;
constexpr int kClaims = 5;  // star info: claim counter of the empire (AiRows::counter)

constexpr std::uint32_t u32c(std::int64_t v) noexcept {
    return static_cast<std::uint32_t>(v & 0xFFFFFFFFU);
}
constexpr std::int32_t s32c(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFFU));
}
}  // namespace

// ---- shared helpers -------------------------------------------------------------------------------------------------
// The data pass tables: a ship's strength against `foe`, the strength `p` can bring to a star, a colony's star.
int AiFleets::table_strength(int ship, int foe, bool nebula) const {
    if (nebula) {
        const std::size_t off = 2 * fd_.rows.at(ship, foe);
        return off + 1 < fd_.strength_neb.size() ? (fd_.strength_neb[off] | fd_.strength_neb[off + 1] << 8) : 0;
    }
    const auto& t = ai_.strengths();
    const std::size_t off = fd_.rows.at(ship, foe);
    return off < t.size() ? t[off] : 0;
}

std::uint32_t AiFleets::reach_at(int star, int p, int foe, int turn) const {
    return rd32(fd_.reach, 4 * fd_.rows.foe_turn(star, p, foe, turn));
}

int AiFleets::colony_star(int c) const {
    auto& e = ai_.state();
    return e.planets.u8(e.colonies.i16(c, 2), 2);
}

// ---- the colonisable list
// --------------------------------------------------------------------------------------------
void AiFleets::colonisable_planets() {
    colonisable_ = ai_.free_planets(p_);
}

void AiFleets::drop_assigned_planets() {
    ai_.drop_claimed_planets(p_, colonisable_);
}

// ---- colony ship callees
// ---------------------------------------------------------------------------------------------
// A monster waits in orbit of the star.
bool AiFleets::monster_in_orbit(int star) const {
    auto& sh = ai_.state().ships;
    for (int i = ai_.state().num_ships - 1; i >= 0; --i) {
        if (layout_of(ai_.state().players).special(sh.i8(i, 0x63)) && sh.i16(i, 0x65) == star && sh.u8(i, 0x64) == 0) {
            return true;
        }
    }
    return false;
}

// The index in `others` of a colony ship at the star or soonest under way to it, -1 none.
int AiFleets::other_ship_to(const std::vector<int>& others, int star) const {
    const auto& sh = ai_.state().ships;
    int best = kNoTurns;
    int res = -1;
    for (int k = static_cast<int>(others.size()) - 1; k >= 0; --k) {
        const int i = others[static_cast<std::size_t>(k)];
        const int loc = sh.i16(i, 0x65);
        if ((loc & 0xFFFF) == (star & 0xFFFF)) {
            return k;
        }
        if (loc - 500 == star || loc - 1000 == star) {
            const int eta = sh.u8(i, 0x6D);
            if (eta < best) {
                best = eta;
                res = k;
            }
        }
    }
    return res;
}

// {stop, turns}: the flight to `dest` directly or by way of the own colony star that is fastest; stop -1 = none.
std::pair<int, int> AiFleets::trip_via_colony(const std::vector<int>& ships, int dest) {
    auto& e = st();
    auto& sh = e.ships;
    const int s0 = ships.front();
    const int loc0 = sh.u16(s0, 0x65);
    const int x0 = sh.u16(s0, 0x67);
    const int y0 = sh.u16(s0, 0x69);
    auto tr = plan_trip(ships, dest);
    if (tr[5] != 0) {
        return {dest, tr[4]};
    }
    int best = kNoTurns;
    int best_star = -1;
    for (int c = e.num_colonies - 1; c >= 0; --c) {
        if (e.colonies.i8(c, 0) != p_) {
            continue;
        }
        const int s = colony_star(c);
        if (s == loc0 || s == (dest & 0xFFFF)) {
            continue;
        }
        tr = plan_trip(ships, s);
        if (tr[5] == 0 || tr[4] >= best) {
            continue;
        }
        const int first = tr[4];
        for (const int i : ships) {
            sh.w16(i, 0x65, s);
            sh.w16(i, 0x67, e.stars.u16(s, 0xF));
            sh.w16(i, 0x69, e.stars.u16(s, 0x11));
        }
        tr = plan_trip(ships, dest);
        for (auto it = ships.rbegin(); it != ships.rend(); ++it) {
            sh.w16(*it, 0x65, loc0);
            sh.w16(*it, 0x67, x0);
            sh.w16(*it, 0x69, y0);
        }
        if (tr[5] != 0) {
            const int tot = s16(first + tr[4]);
            if (tot < best) {
                best = tot;
                best_star = s;
            }
        }
    }
    if (best_star != -1 && best < kNoTurns) {
        return {best_star, best};
    }
    return {-1, kNoTurns};
}

// Sends the own colony ship that gets to `star` soonest, and takes it off the list.
void AiFleets::nearest_colony_ship(std::vector<int>& own, int star) {
    int best = kNoTurns;
    int best_k = -1;
    int best_dest = -1;
    for (int k = static_cast<int>(own.size()) - 1; k >= 0; --k) {
        const auto [s, t] = trip_via_colony({own[static_cast<std::size_t>(k)]}, star);
        if (s != -1 && t < best) {
            best = t;
            best_k = k;
            best_dest = s;
        }
    }
    if (best_k == -1) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet colony: empire {} has no colony ship that reaches star {}", p_, star);
        return;
    }
    const std::vector<int> ships{own[static_cast<std::size_t>(best_k)]};
    const auto tr = plan_trip(ships, best_dest);
    set_destination(ships, best_dest, tr);
    OPENMOO2_LOG_DEBUG("sim", "ai fleet colony: empire {} sends colony ship {} towards star {} by way of {} ({} turns)",
                       p_, ships.front(), star, best_dest, best);
    own[static_cast<std::size_t>(best_k)] = own.back();
    own.pop_back();
}

// Enemy strength against this empire at the star by turn: per arrival turn and summed.
void AiFleets::threat_at(int star, std::array<std::uint32_t, 10>& tmp, std::array<std::uint32_t, 10>& cum) const {
    auto& e = ai_.state();
    const bool neb = e.stars.u8(star, 0x6F) != 0;
    tmp.fill(0);
    const auto& sh = e.ships;
    for (int i = e.num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, 0x63) == p_ || sh.i8(i, 0x64) >= 3) {
            continue;
        }
        const int loc = sh.i16(i, 0x65);
        if ((loc & 0xFFFF) == (star & 0xFFFF)) {
            tmp[0] = u32c(static_cast<std::int64_t>(tmp[0]) + table_strength(i, p_, neb));
        } else if (loc == star + 500 || loc == star + 1000) {
            const int eta = sh.u8(i, 0x6D);
            if (eta < 10) {
                auto& t = tmp[static_cast<std::size_t>(eta)];
                t = u32c(static_cast<std::int64_t>(t) + table_strength(i, p_, neb));
            }
        }
    }
    cum[0] = tmp[0];
    for (std::size_t t = 1; t < 10; ++t) {
        cum[t] = u32c(static_cast<std::int64_t>(cum[t - 1]) + tmp[t]);
    }
}

// Strength the planner counts for a ship at the star: the average over the enemies in reach, or a monster there.
std::uint32_t AiFleets::ship_strength_at(int ship, int star) {
    auto& e = st();
    const bool neb = e.stars.u8(star, 0x6F) != 0;
    const AiData& d = ai_.data();
    const int ext = d.range_ext[static_cast<std::size_t>(star)];
    const int rng = d.range[static_cast<std::size_t>(star)];
    std::uint32_t min1 = 0xFFFFFFFFU;
    std::uint32_t sum1 = 0;
    std::uint32_t cnt1 = 0;
    std::uint32_t min2 = 0xFFFFFFFFU;
    std::uint32_t sum2 = 0;
    for (int q = e.num_players - 1; q >= 0; --q) {
        if (q == p_) {
            continue;
        }
        if (((ext >> q) & 1) != 0 && (((rng >> q) & 1) != 0 || e.players.u8(q, 0x28) == kHuman)) {
            const auto v = static_cast<std::uint32_t>(table_strength(ship, q, neb));
            ++cnt1;
            sum1 += v;
            min1 = std::min(min1, v);
        }
        if (d.knows(p_, q)) {
            const auto v = static_cast<std::uint32_t>(table_strength(ship, q, neb));
            sum2 += v;
            min2 = std::min(min2, v);
        }
    }
    const int mon = monster_at_[static_cast<std::size_t>(star)];
    if (mon != 0) {
        return std::min(min1, static_cast<std::uint32_t>(ai_.strength_now(ship, mon, neb)));
    }
    if (cnt1 > 0) {
        return (((min1 + 2U) * cnt1) + sum1 - 1U) / (2U * cnt1);
    }
    const int c = d.empire_s16(p_, 0xC);
    if (c > 0) {
        const auto cu = static_cast<std::uint32_t>(c);
        return (((min2 + 2U) * cu) + sum2 - 1U) / (2U * cu);
    }
    return static_cast<std::uint32_t>(e.ships.u8(ship, 0x10) + 1);
}

// Both ships are at the same place in space, and `a` may leave it.
bool AiFleets::same_place(int a, int b) const {
    const auto& sh = ai_.state().ships;
    return sh.u16(a, 0x65) == sh.u16(b, 0x65) && sh.i8(a, 0x64) < 3 && sh.u16(a, 0x67) == sh.u16(b, 0x67) &&
           sh.u16(a, 0x69) == sh.u16(b, 0x69) && !ship_held(sh, a);
}

// Picks the colony ship and escorts that reach `star` with enough strength soonest and sends them; false = none.
bool AiFleets::escort(std::vector<int>& own, int star, int eta_limit) {
    auto& e = st();
    auto& sh = e.ships;
    std::array<std::uint32_t, 10> tmp{};
    std::array<std::uint32_t, 10> threat{};
    threat_at(star, tmp, threat);
    // What hostile and computer empires can bring there by turn.
    std::array<std::uint32_t, 10> foe_reach{};
    for (int q = e.num_players - 1; q >= 0; --q) {
        if (q == p_) {
            continue;
        }
        const int t = e.players.u8_of(p_, 0x627, q);
        if (t >= 1 && t <= 3 && e.players.u8(q, 0x28) != kHuman) {
            continue;
        }
        for (int turn = 9; turn >= 0; --turn) {
            auto& r = foe_reach[static_cast<std::size_t>(turn)];
            r = u32c(static_cast<std::int64_t>(r) + reach_at(star, q, p_, turn));
        }
    }
    int best_eta = kNoTurns;
    int best_k = -1;
    int kind = 0xFF;
    int best_dest = -1;
    int esc = -1;
    int cnt_at = -1;
    const int n_list = s16(fd_.ship_list_count);
    // the arrivals of every later turn stay below the group's strength (`strict`: strictly below)
    const auto later_ok = [&tmp](std::uint32_t sum, int from, bool strict) {
        for (int u = from + 1; u < 10; ++u) {
            const std::uint32_t t = tmp[static_cast<std::size_t>(u)];
            if (strict ? !(sum > t) : sum < t) {
                return false;
            }
        }
        return true;
    };
    // What a ship adds to the group; the original takes the low word signed (fix.ai.strong_ships, #1735).
    const auto escort_strength = [this, star](int ship) {
        return ai_.planned_strength(static_cast<int>(ship_strength_at(ship, star) & 0xFFFFU));
    };
    // Per colony ship: with a fleet at its star, with the ships at its place, or already on the way.
    for (int k = static_cast<int>(own.size()) - 1; k >= 0; --k) {
        const int cs = own[static_cast<std::size_t>(k)];
        int cnt1 = 0;
        const int loc = sh.i16(cs, 0x65);
        if (loc < fd_.stars) {
            const int s = loc;
            const int fidx = fleet(p_, s);
            if (fidx == -1) {
                continue;
            }
            std::int32_t sum_a = 0;
            std::int32_t sum_b = 0;
            const bool need = eta_limit < 10 || threat[9] > 0;
            for (int i = fidx; s16(i) < n_list; ++i) {
                const int j = ship_at(i);
                if (sh.i8(j, 0x63) != p_ || sh.u16(j, 0x65) != (s & 0xFFFF)) {
                    break;
                }
                sum_b = s32c(static_cast<std::int64_t>(sum_b) + escort_strength(j));
                ++cnt1;
            }
            std::vector<int> group{cs};
            for (int idx = fidx; n_list > s16(idx); ++idx) {
                const int j = ship_at(idx);
                if (sh.i8(j, 0x63) != p_ || sh.u16(j, 0x65) != (s & 0xFFFF)) {
                    break;
                }
                sum_a = s32c(static_cast<std::int64_t>(sum_a) + escort_strength(j));
                group.push_back(j);
                const auto [os, ot] = trip_via_colony(group, star);
                if (os == -1 || ot > eta_limit) {
                    break;
                }
                const bool weaker = s32c(2LL * sum_a) < sum_b;
                if (!need && weaker) {
                    continue;
                }
                if (ot >= 10 || ot >= best_eta) {
                    break;
                }
                const auto ua = static_cast<std::uint32_t>(sum_a);
                if (!(threat[static_cast<std::size_t>(std::min(ot + 2, 9))] >= ua)) {
                    bool ok = !(ua < foe_reach[static_cast<std::size_t>(ot)] && sum_a < sum_b);
                    ok = ok && later_ok(ua, ot, false);
                    if (ok) {
                        best_eta = ot;
                        best_k = k;
                        best_dest = os;
                        esc = static_cast<int>(group.size()) - 1;
                        kind = 2;
                        cnt_at = cnt1;
                    }
                }
                if (!need && !weaker) {
                    break;
                }
            }
        } else {
            std::int32_t sum_t = 0;
            std::vector<int> group{cs};
            for (int j = e.num_ships - 1; j >= 0; --j) {
                if (sh.i8(j, 0x63) == p_ && same_place(j, cs)) {
                    sum_t = s32c(static_cast<std::int64_t>(sum_t) + escort_strength(j));
                    group.push_back(j);
                }
            }
            const auto ut = static_cast<std::uint32_t>(sum_t);
            if (loc - 500 == star) {
                const int eta = sh.u8(cs, 0x6D);
                if (eta >= 10 || eta > eta_limit || eta >= best_eta || threat[static_cast<std::size_t>(eta)] >= ut) {
                    continue;
                }
                if (later_ok(ut, eta, true)) {
                    best_eta = eta;
                    best_k = k;
                    kind = 0;
                    best_dest = star;
                    esc = cnt_at = static_cast<int>(group.size()) - 1;
                }
            } else {
                const auto [os, ot] = trip_via_colony(group, star);
                if (os == -1 || ot >= 10 || ot > eta_limit || ot >= best_eta ||
                    threat[static_cast<std::size_t>(ot)] >= ut) {
                    continue;
                }
                if (later_ok(ut, ot, true)) {
                    best_eta = ot;
                    best_k = k;
                    best_dest = os;
                    kind = 1;
                    esc = cnt_at = static_cast<int>(group.size()) - 1;
                }
            }
        }
    }
    // Kind 0: already under way, 1: with the ships at its place, 2: with part of the star's fleet.
    if (best_k == -1) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet colony: empire {} finds no escort for star {}", p_, star);
        return false;
    }
    const int cs = own[static_cast<std::size_t>(best_k)];
    std::vector<int> group{cs};
    if (kind == 1) {
        for (int j = e.num_ships - 1; j >= 0; --j) {
            if (sh.i8(j, 0x63) == p_ && same_place(j, cs)) {
                sh.w8(j, 0x7F, kEscortMission);
                group.push_back(j);
            }
        }
    } else if (kind == 2) {
        const int s = sh.i16(cs, 0x65);
        const int fidx = fleet(p_, s);
        for (int jj = 0; jj < esc; ++jj) {
            const int j = ship_at(fidx + jj);
            sh.w8(j, 0x7F, kEscortMission);
            group.push_back(j);
        }
        set_fleet(p_, s, esc < cnt_at ? s16(fidx + esc) : -1);
    }
    if (kind != 0) {
        const auto tr = plan_trip(group, best_dest);
        set_destination(group, best_dest, tr);
    }
    OPENMOO2_LOG_DEBUG("sim",
                       "ai fleet colony: empire {} sends colony ship {} to star {} with {} escorts (kind {}, {} turns)",
                       p_, cs, star, group.size() - 1, kind, best_eta);
    own[static_cast<std::size_t>(best_k)] = own.back();
    own.pop_back();
    return true;
}

// Orders staging stars by the own strength that can be there at once.
int AiFleets::staging_compare(int a, int b) const {
    const auto& e = ai_.state();
    const AiData& d = ai_.data();
    std::uint32_t ma = 0xFFFFFFFFU;
    std::uint32_t mb = 0xFFFFFFFFU;
    for (int q = e.num_players - 1; q >= 0; --q) {
        if (q == p_ || ((d.range[static_cast<std::size_t>(a)] >> q) & 1) == 0) {
            continue;
        }
        ma = std::min(ma, reach_at(a, p_, q, 0));
        mb = std::min(mb, reach_at(b, p_, q, 0));
    }
    ma = ma == 0xFFFFFFFFU ? 0 : ma;
    mb = mb == 0xFFFFFFFFU ? 0 : mb;
    return ma < mb ? -1 : mb < ma ? 1 : 0;
}

// ---- the dispatch ---------------------------------------------------------------------------------------------------
// Gives each claimed planet a colony ship, alone or escorted; ships left over go to the staging stars.
void AiFleets::colony_ships() {
    auto& e = st();
    auto& sh = e.ships;
    const AiData& d = ai_.data();
    // Own colony ships that can be ordered, and the other ones that are about.
    std::vector<int> own;
    std::vector<int> others;  // in ship order (the original pushes them downwards)
    for (int i = e.num_ships - 1; i >= 0; --i) {
        if (sh.u8(i, 0x11) != 1) {
            continue;
        }
        if (sh.i8(i, 0x63) == p_ && ai_.can_order_ship(i)) {
            own.push_back(i);
            continue;
        }
        if (sh.i8(i, 0x64) < 3) {
            others.insert(others.begin(), i);
        }
    }
    // The list's last planet first (the list is sorted worst to best).
    auto& lst = colonisable_;
    while (!lst.empty() && !own.empty()) {
        const int star = e.planets.u8(lst.back().planet, 2);
        const bool alone = (d.range_ext[static_cast<std::size_t>(star)] & ~(1 << p_)) == 0 &&
                           d.star[d.rows.counter(star, p_, kClaims)] == 0;
        if (alone && !monster_in_orbit(star)) {
            if (env_.difficulty >= 2 || (env_.difficulty >= 1 && e.players.u8(p_, 0x28) == 2) ||
                ((d.range[static_cast<std::size_t>(star)] >> p_) & 1) != 0) {
                nearest_colony_ship(own, star);
            }
        } else {
            const int k = other_ship_to(others, star);
            const int eta = k == -1 ? kNoTurns : sh.u8(others[static_cast<std::size_t>(k)], 0x6D);
            if (!escort(own, star, eta) && k != -1) {
                others[static_cast<std::size_t>(k)] = others.front();
                others.erase(others.begin());
            }
        }
        lst.pop_back();
    }
    if (own.empty()) {
        return;
    }
    // Staging stars without an enemy blockade.
    std::vector<int> cand;
    for (int s = env_.num_stars - 1; s >= 0; --s) {
        if (e.stars.mask_has(s, 0x41, p_) && !e.stars.mask_has(s, 0x2A, p_)) {
            cand.push_back(s);
        }
    }
    for (auto m = static_cast<int>(own.size()); m > 0;) {
        const auto n = static_cast<int>(cand.size());
        for (int i = 0; i < n; ++i) {  // the byte shuffle (0xFE9B5)
            const int j = static_cast<int>(e.rng.rnd(static_cast<std::uint32_t>(n - i))) + i - 1;
            std::swap(cand[static_cast<std::size_t>(i)], cand[static_cast<std::size_t>(j)]);
        }
        --m;
        watcom_sort<int>(cand, [this](const int& a, const int& b) { return staging_compare(a, b); }, true);
        for (int i = static_cast<int>(cand.size()) - 1; i >= 0; --i) {
            const std::vector<int> ships{own[static_cast<std::size_t>(m)]};
            const auto tr = plan_trip(ships, cand[static_cast<std::size_t>(i)]);
            if (tr[5] != 0) {
                set_destination(ships, cand[static_cast<std::size_t>(i)], tr);
                OPENMOO2_LOG_DEBUG("sim", "ai fleet colony: empire {} sends spare colony ship {} to staging star {}",
                                   p_, ships.front(), cand[static_cast<std::size_t>(i)]);
                cand[static_cast<std::size_t>(i)] = cand.back();
                cand.pop_back();
                break;
            }
        }
    }
}

}  // namespace openmoo2::sim
