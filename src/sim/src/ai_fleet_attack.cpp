// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Attack and invasion missions of the fleet planner (docs/re/ai-fleet-planner.md section 3; model
// original/tools/ai_fleet_attack.py): per fleet the scores of the reachable colonies of hostile empires, the weighted
// draw among the best and the move with the mission set; the invasion plan's call only scores and fills its structure.
#include <algorithm>
#include <cstdint>
#include <utility>

#include "ai_internal.hpp"
#include "log_support.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai_fleets.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
constexpr int kMaxTurns = 10;     // trips of 10 turns and more are not considered
constexpr int kStageMission = 5;  // ship +0x7F of ships that wait at the staging star

constexpr std::uint32_t u32c(std::int64_t v) noexcept {
    return static_cast<std::uint32_t>(v & 0xFFFFFFFFU);
}
constexpr std::int32_t s32c(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFFU));
}
// Little endian words of the invasion plan's 10-byte structure.
int get16(const std::array<std::uint8_t, 10>& t, int off) {
    return s16(t[static_cast<std::size_t>(off)] | t[static_cast<std::size_t>(off + 1)] << 8);
}
void put16(std::array<std::uint8_t, 10>& t, int off, int v) {
    t[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v);
    t[static_cast<std::size_t>(off + 1)] = static_cast<std::uint8_t>(v >> 8);
}
}  // namespace

// `a` may attack `b`: at war (treaty 4..6) without a pact.
bool AiFleets::hostile(int a, int b) const {
    if (s16(a) == s16(b)) {
        return false;
    }
    const auto& pl = ai_.state().players;
    if (pl.u8_of(a, 0x80E, b) != 0 || pl.u8_of(a, 0x62F, b) != 0 || pl.u8_of(a, 0x637, b) != 0) {
        return false;
    }
    const int t = pl.u8_of(a, 0x627, b);
    return t >= 4 && t <= 6;
}

// 1 when p is at war with o or its personality is aggressive, else 0.
int AiFleets::attitude(int p, int o) const {
    const auto& pl = ai_.state().players;
    const int t = pl.u8_of(p, 0x627, o);
    if (t >= 4 && t <= 6) {
        return 1;
    }
    const int v = pl.u8(p, 0x27);
    return v <= 3 ? 1 : v <= 5 ? 0 : 1;
}

// What taking colony `c` is worth to p: the planet's worth to its owner and to p, weighted by the treaty.
int AiFleets::colony_value(int c, int p) const {
    const auto& e = ai_.state();
    const int o = e.colonies.i8(c, 0);
    const int planet = e.colonies.i16(c, 2);
    const int t = e.players.u8_of(p, 0x627, o);
    int wo = t == 6 ? 6 : t == 4 ? 4 : 5;
    int wp = t == 6 ? 0 : t == 4 ? 2 : 1;
    if (e.players.u8(p, 0x8B8) != 0 && e.players.u8(o, 0x8B8) == 0) {
        ++wp;
        --wo;
    }
    const auto bw = [&](int emp) {
        const auto off = static_cast<std::size_t>(emp * fd_.worth_row() + planet * 2);
        return fd_.base_worth[off] | fd_.base_worth[off + 1] << 8;
    };
    return static_cast<int>(tdiv(static_cast<std::int64_t>(bw(o)) * wo + static_cast<std::int64_t>(bw(p)) * wp, 6));
}

// Stars with colonies of `o` within p's range of `star` and not behind a black hole.
int AiFleets::rival_stars_near(int p, int o, int star) const {
    const auto& e = ai_.state();
    const auto& stt = e.stars;
    const int rng = e.players.i16(p, 0x324);
    int n = 0;
    for (int s = env_.num_stars - 1; s >= 0; --s) {
        if (!stt.mask_has(s, 0x38, o)) {
            continue;
        }
        if (parsecs_xy(stt.i16(s, 0xF), stt.i16(s, 0x11), stt.i16(star, 0xF), stt.i16(star, 0x11)) > rng) {
            continue;
        }
        if (mov::lane_blocked(stt, env_.num_stars, s, star, mr_.black_hole_radius) != 0) {
            continue;
        }
        ++n;
    }
    return n;
}

// The colony's planetary shield, 0..3.
int AiFleets::shield_level(int c) const {
    const auto& col = ai_.state().colonies;
    if (col.u8(c, 0x14D) != 0) {
        return 3;
    }
    if (col.u8(c, 0x14E) != 0) {
        return 2;
    }
    return col.u8(c, 0x152) != 0 ? 1 : 0;
}

// What it costs to buy the rest of item q with `prog` done.
int AiFleets::buy_cost(int c, int q, int prog) const {
    const auto u = static_cast<std::uint32_t>(q);
    if (u >= 0xFFFFFFDAU && (u <= 0xFFFFFFDBU || u >= 0xFFFFFFFDU)) {
        return 0;
    }
    const int cost = s16(ai_.economy().item_cost(c, q));
    const int half = static_cast<int>(tdiv(cost, 2));
    const int tenth = static_cast<int>(tdiv(cost, 10));
    if (cost <= prog) {
        return 0;
    }
    if (half <= prog) {
        return (cost - prog) * 2;
    }
    const int v = (cost - half) * 2;
    if (tenth <= prog) {
        return v + (half - prog) * 5;
    }
    return v + (half - tenth) * 5 + (tenth - prog) * 10;
}

// The planner's ships of the fleet at `star`, without the waiting ones away from the staging star.
std::vector<int> AiFleets::fleet_group(int star) const {
    const auto& e = ai_.state();
    int idx = fleet(p_, star);
    std::vector<int> out{ship_at(idx)};
    const int stage = econ::star_byte(e.players.u8(p_, 0x59E));
    for (;;) {
        idx = s16(idx + 1);
        if (idx == s16(fd_.ship_list_count)) {
            break;
        }
        const int j = ship_at(idx);
        if (e.ships.i8(j, 0x63) != p_ || e.ships.u16(j, 0x65) != (star & 0xFFFF)) {
            break;
        }
        if (s16(star) != stage && e.ships.u8(j, 0x7F) == kStageMission) {
            continue;
        }
        out.push_back(j);
    }
    return out;
}

// Score of attacking colony `c` with `group` in `turns` turns; category 1 = ships and bombs win, 2 = only in space.
AiFleets::Score AiFleets::target_score(int c, const std::vector<int>& group, int turns, int x,
                                       std::array<std::uint8_t, 10>* target) {
    auto& e = st();
    const auto& col = e.colonies;
    const int o = col.i8(c, 0);
    const int planet = col.i16(c, 2);
    const int star = e.planets.u8(planet, 2);
    const bool neb = e.stars.u8(star, 0x6F) != 0;
    const int h = attitude(p_, o);
    // Colonies where the empire's own troops fight already are left out.
    const int n = col.u8(c, 0xA);
    if (n < x && col.u8(c, 6) == 0 && e.players.u8(p_, 0x27) != 1) {
        for (int i = n - 1; i >= 0; --i) {
            if ((col.u8(c, 0xC + 4 * i) & 0xF) == p_) {
                return {};
            }
        }
    }
    // The group's strength, bombs and size; very large groups count more.
    const int lvl = shield_level(c);
    std::uint32_t fs = 0;
    std::uint32_t bombs = 0;
    std::uint32_t size = 0;
    for (const int j : group) {
        fs += static_cast<std::uint32_t>(table_strength(j, o, neb));
        const auto off = static_cast<std::size_t>(j * 8 + lvl * 2);
        bombs += static_cast<std::uint32_t>(fd_.bomb[off] | fd_.bomb[off + 1] << 8);
        size += 1U << (e.ships.u8(j, 0x10) & 31);
    }
    if (target == nullptr && size > 0x96) {
        const std::uint32_t v = (fs / 0x96U) * size;
        if (v >= fs) {
            fs = v;
        }
    }
    // The defender's strength: what can reach the star, plus what it can build or buy in time.
    std::uint32_t reach = reach_at(star, o, p_, turns);
    std::uint32_t defsum = 0;
    int cnt = 0;
    std::int32_t money = static_cast<std::int32_t>(e.players.u32(o, 0x32));
    std::int32_t prog = col.i16(c, 0x125);
    for (int i = 0; i < 7 && s32c(static_cast<std::int64_t>(money) + prog) > 0 && turns > cnt; ++i) {
        const int q = col.i16(c, 0x115 + 2 * i);
        if (q > -100) {
            continue;
        }
        const int j = -(q + 100);
        if (e.ships.u8(j, 0x11) != 0) {
            continue;
        }
        const int cost = e.ships.i16(j, 0x5E);
        if (cost <= prog) {
            defsum += static_cast<std::uint32_t>(ai_.strength_now(j, p_, false));
            ++cnt;
            prog -= cost;
        } else {
            const int b = buy_cost(c, q, prog);
            if (b <= money) {
                money = s32c(static_cast<std::int64_t>(money) - b);
                defsum += static_cast<std::uint32_t>(ai_.strength_now(j, p_, false));
                ++cnt;
                prog = 0;
            }
        }
    }
    reach += defsum;
    // Too strong: mark the star for the later turns.
    if (bombs + fs == 0 || (reach << 2) > fs * 3U) {
        for (int t = turns; t < 10; ++t) {
            star_marks_[static_cast<std::size_t>(star * 10 + t)] = 1;
        }
        return {0, -1, true};
    }
    // Base worth, the orbital base and the ground defence.
    const auto base = static_cast<std::uint32_t>(colony_value(c, p_));
    const auto ob = static_cast<std::uint32_t>(ai_.orbital_base(c, p_) & 0xFFFF);
    const auto gd = static_cast<std::uint32_t>(ai_.planet_defence(c, p_) & 0xFFFF);
    std::uint32_t ecx = ob + reach;
    std::uint32_t score = 0;
    int cat = 0;
    const auto hu = static_cast<std::uint32_t>(h);
    // a * b / c; the original's product ends at 32 bits, which the worth of a rich colony and strong fleets on both
    // sides can pass (fix.ai.strong_ships, #1735).
    const auto portion = [whole = ai_.rules().fix_strong_ships](std::uint32_t a, std::uint32_t b, std::uint32_t d) {
        const std::uint64_t v = std::uint64_t{a} * b;
        return whole ? static_cast<std::uint32_t>(std::min<std::uint64_t>(v / d, 0xFFFFFFFFU))
                     : static_cast<std::uint32_t>(v & 0xFFFFFFFFU) / d;
    };
    // Ships and bombs win: score by both odds and the rival's stars near by.
    if (ecx < fs + hu && gd < bombs + hu) {
        cat = 1;
        if (ecx * 3U < fs) {
            fs = 3;
            ecx = 1;
        } else if (fs == 0) {
            fs = 1;
            ecx = 1;
        }
        std::uint32_t edi = gd;
        if (edi * 3U < bombs) {
            bombs = 3;
            edi = 1;
        } else if (bombs == 0) {
            bombs = 1;
            edi = 1;
        }
        if (target == nullptr && fs == 3 && ecx == 1) {
            cat = 6;
        }
        if (ecx >= 0x10000U) {
            fs >>= 8;
            ecx >>= 8;
        }
        if (edi >= 0x10000U) {
            bombs >>= 8;
            edi >>= 8;
        }
        score = portion(base, fs, ecx);
        score = portion(score, bombs, edi);
        const auto r =
            static_cast<std::uint32_t>(isqrt(u32c(static_cast<std::int64_t>(rival_stars_near(p_, o, star)) * 100)));
        score = portion(r, score, 10U);
        if (target != nullptr) {
            const std::uint32_t v = (fs * 100U / ecx) * bombs / edi;
            put16(*target, 8, static_cast<int>(v));
            if (get16(*target, 2) >= s16(static_cast<int>(v & 0xFFFF))) {
                score = 0;
            } else {
                put16(*target, 4, planet);
                put16(*target, 6, static_cast<int>(base));
            }
        }
        // Only the space battle can be won.
    } else {
        cat = 2;
        if (reach * 3U < fs) {
            fs = 3;
            reach = 1;
        } else if (fs == 0) {
            fs = 1;
            reach = 1;
        }
        score = portion(base, fs, reach * 2U);
        if (e.stars.mask_has(star, 0x2A, o)) {
            const int m = e.stars.star_mask_of(star, o);
            if ((m & ~(1 << p_)) != 0 || ((m >> p_) & 1) == 0) {
                score = 0;
            }
        }
    }
    if (s16(turns) <= 1) {
        score += score / 6U;
    }
    return {std::min<std::uint32_t>(score, 0xFFFF), cat, false};
}

// Draws an index by the weights (a draw from the game's stream), -1 when all are 0.
int AiFleets::weighted_choice(const std::vector<int>& weights) {
    std::uint32_t total = 0;
    for (const int w : weights) {
        total += static_cast<std::uint32_t>(w & 0xFFFF);
    }
    if (total == 0) {
        return -1;
    }
    std::uint32_t r = st().rng.rnd(total);
    std::size_t i = 0;
    while (static_cast<std::uint32_t>(weights[i] & 0xFFFF) < r) {
        r -= static_cast<std::uint32_t>(weights[i] & 0xFFFF);
        ++i;
    }
    return static_cast<int>(i);
}

// Scores every colony a fleet at `star` could reach and sends it to a drawn one of the best; with `target` only fills
// it.
void AiFleets::attack_from(int star, std::array<std::uint8_t, 10>* target, int kind, int x) {
    auto& e = st();
    const AiData& d = ai_.data();
    std::array<std::uint8_t, 10> local{};
    if (target != nullptr) {
        local = *target;
    }
    std::vector<bool> weak(static_cast<std::size_t>(fd_.stars), false);
    // One entry per colony slot.
    std::vector<int> scores(static_cast<std::size_t>(e.colonies.count()), 0);
    std::vector<int> cats(scores.size(), -1);
    const std::vector<int> group = fleet_group(star);
    bool found = false;
    int best = 0;
    // All colonies the empire may attack (or those of the target's owner).
    for (int c = e.num_colonies - 1; c >= 0; --c) {
        const int o = e.colonies.i8(c, 0);
        if (o == -1) {
            continue;
        }
        if (target == nullptr) {
            if (!hostile(p_, o)) {
                continue;
            }
        } else if (get16(*target, 0) != o) {
            continue;
        }
        const int s = colony_star(c);
        if (weak[static_cast<std::size_t>(s)] || ((d.range[static_cast<std::size_t>(s)] >> p_) & 1) == 0) {
            continue;
        }
        const auto tr = plan_trip(group, s);
        if (tr[5] == 0 || tr[4] >= kMaxTurns) {
            continue;
        }
        const Score sc = target_score(c, group, tr[4], x, target != nullptr ? &local : nullptr);
        if (sc.category >= 0) {
            cats[static_cast<std::size_t>(c)] = sc.category;
        }
        if (sc.weak) {
            weak[static_cast<std::size_t>(s)] = true;
        }
        const auto v = static_cast<int>(sc.score);
        scores[static_cast<std::size_t>(c)] = v;
        if (v == 0) {
            continue;
        }
        const int cat = cats[static_cast<std::size_t>(c)];
        if (cat == 1) {
            if (kind == 1) {
                if (best < v) {
                    best = v;
                    if (target != nullptr && get16(local, 4) != -1) {
                        std::copy(local.begin() + 4, local.end(), target->begin() + 4);
                    }
                }
                found = true;
            } else {
                scores[static_cast<std::size_t>(c)] = 0;
            }
        } else if (cat == 2 || cat == 6) {
            if (kind == cat) {
                best = std::max(best, v);
                found = true;
            } else {
                scores[static_cast<std::size_t>(c)] = 0;
            }
        }
        // other categories keep their score without counting as found (a quirk of the original; not reached)
    }
    if (!found || target != nullptr) {
        return;
    }
    // Only scores within a third of the best take part.
    for (int& score : scores) {
        score = score * 3 < best * 2 ? 0 : score;
    }
    const int pick = weighted_choice(scores);
    const int cat = cats[static_cast<std::size_t>(pick)];
    const int s = colony_star(pick);
    set_fleet(p_, star, -1);
    const auto tr = plan_trip(group, s);
    set_destination(group, s, tr);
    OPENMOO2_LOG_DEBUG("sim",
                       "ai fleet attack: empire {} sends the fleet at star {} (ships [{}]) against colony {} at star "
                       "{} (category {}, score {}, best {})",
                       p_, star, joined(group), pick, s, cat, scores[static_cast<std::size_t>(pick)], best);
    for (auto it = group.rbegin(); it != group.rend(); ++it) {
        e.ships.w8(*it, 0x7F, cat);
    }
}

// Every fleet of the planner's ship list, for one kind of attack (x = how populous a colony must be).
void AiFleets::attack_fleets(int kind, int x) {
    for (int star = env_.num_stars - 1; star >= 0; --star) {
        if (fleet(p_, star) != -1) {
            attack_from(star, nullptr, kind, x);
        }
    }
}

// The best colony of `victim` a fleet at `star` could take, without changing anything.
AiFleets::WarTarget AiFleets::war_target(int empire, int victim, int min_ratio, int star) {
    constexpr int kMinDifficulty = 2, kPopLimit = 2;
    WarTarget best;
    // Without a star the original reads the slot before the empire's row: the unused last one of the row before, -1.
    if (star < 0 || fleet(empire, star) == -1 || env_.difficulty < kMinDifficulty) {
        return best;
    }
    std::array<std::uint8_t, 10> found{};  // victim, minimum ratio, planet, value, ratio
    put16(found, 0, victim);
    put16(found, 2, min_ratio);
    put16(found, 4, -1);
    const int planner_empire = std::exchange(p_, empire);
    const ByteTable marks = star_marks_;  // the original gives the search a scratch table
    attack_from(star, &found, 1, kPopLimit);
    star_marks_ = marks;
    p_ = planner_empire;
    if (get16(found, 4) != -1) {
        best = {get16(found, 4), get16(found, 6), get16(found, 8)};
    }
    OPENMOO2_LOG_TRACE("sim", "ai war target: empire {} against empire {} from star {}: planet {}, value {}, ratio {}",
                       empire, victim, star, best.planet, best.value, best.ratio);
    return best;
}

AiFleets::NearTarget AiFleets::near_target(int empire, int rival) {
    constexpr int kIgnoresFlux = 0x8BC, kReachDivisor = 10, kMinRatio = 150;
    if (st().players.u8(empire, kIgnoresFlux) == 0 && env_.event9_running) {
        return {};
    }
    const int sum = AiRows::strength(rival);
    const std::uint32_t strength = static_cast<std::uint32_t>(ai_.data().empire_u8(empire, sum)) |
                                   static_cast<std::uint32_t>(ai_.data().empire_u8(empire, sum + 1)) << 8U |
                                   static_cast<std::uint32_t>(ai_.data().empire_u8(empire, sum + 2)) << 16U |
                                   static_cast<std::uint32_t>(ai_.data().empire_u8(empire, sum + 3)) << 24U;
    for (int star = env_.num_stars - 1; star >= 0; --star) {
        if (reach(star, empire, rival, 0) / kReachDivisor < strength / 4) {
            continue;
        }
        const WarTarget t = war_target(empire, rival, kMinRatio, star);
        if (t.planet != -1) {
            OPENMOO2_LOG_TRACE("sim", "ai near target: empire {} against empire {}: star {}, planet {}", empire, rival,
                               star, t.planet);
            return {star, t};
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai near target: empire {} against empire {}: none", empire, rival);
    return {};
}

void AiFleets::note_war_targets() {
    constexpr int kEliminated = 0x24, kControl = 0x28, kHuman = 100, kContact = 0x584, kInRange = 0x595;
    constexpr int kStaging = 0x59E, kTarget = 0x837, kValue = 0x847, kRatio = 0x857, kMinRatio = 100;
    auto& pl = st().players;
    const int n = st().num_players;
    for (int a = 0; a < n; ++a) {
        const bool plans = pl.u8(a, kEliminated) == 0 && pl.u8(a, kControl) != kHuman && !env_.event9_running;
        for (int h = 0; h < n; ++h) {
            WarTarget t;
            if (plans && h != a && pl.u8(h, kControl) == kHuman && pl.u8(h, kEliminated) == 0 &&
                pl.u8_of(a, kContact, h) == 1 && pl.u8_of(a, kInRange, h) == 1) {
                t = war_target(a, h, kMinRatio, econ::star_byte(pl.u8(a, kStaging)));
            }
            pl.w16_of(a, kTarget, h, t.planet);
            pl.w16_of(a, kValue, h, t.value);
            pl.w32_of(a, kRatio, h, static_cast<std::uint32_t>(t.ratio));
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai war targets noted for {} empires", n);
}

}  // namespace openmoo2::sim
