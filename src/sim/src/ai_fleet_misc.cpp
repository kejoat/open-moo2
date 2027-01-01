// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Star marks, invasion plan, transports, idle fleets, gathering and monster moves of the fleet pass
// (docs/re/ai-fleet-planner.md sections 6 and 7; model original/tools/ai_fleet_misc.py, same order and arithmetic).
#include <algorithm>
#include <cstddef>

#include "ai_internal.hpp"
#include "leader_service.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/watcom_qsort.hpp"

namespace openmoo2::sim {

namespace {

// ship record
constexpr int kShKind = 0x11, kShRoam = 0x14, kShSpecials = 0x17, kShBuilt = 0x61, kShOwner = 0x63, kShMode = 0x64;
constexpr int kShLoc = 0x65, kShX = 0x67, kShY = 0x69, kShLeft = 0x6D, kShOfficer = 0x74, kShTask = 0x7F;
// star record
constexpr int kStX = 0xF, kStY = 0x11, kStColour = 0x16, kStSpecial = 0x28, kStWormhole = 0x29, kStVisited = 0x33;
constexpr int kStColonised = 0x38, kStNebula = 0x6F, kStOrbits = 0x4A;
constexpr int kModeFree = 5;
constexpr int kTransport = 2;
constexpr int kTaskAttack = 1, kTaskIdle = 3, kTaskInvade = 6, kTaskGather = 7;
constexpr int kBreedTurns = 30, kBreedLimit = 4, kMonsterReach = 15, kMonsterPicks = 7;
constexpr int kTripBase = 500;        // star word of a ship in flight = destination star + 500
constexpr int kEventSlowFleets = 26;  // event record whose running state (2/4/6) is read by 0x234E5
// transport arrays: three neighbours on the original's stack, one entry per star slot each (A1 at 0, A6 at one row,
// the destinations at two rows)
constexpr int kA1 = 0;

// The original's integer widths; `bit` tests bit k of a mask.
[[nodiscard]] int s8(int v) {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(v));
}
[[nodiscard]] int s16(std::int64_t v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v));
}
[[nodiscard]] std::int32_t s32(std::uint32_t v) {
    return static_cast<std::int32_t>(v);
}
[[nodiscard]] bool bit(int mask, int k) {
    return ((mask >> (k & 31)) & 1) != 0;
}

}  // namespace

// ---- helpers --------------------------------------------------------------------------------------------------------

// The star a ship is at or flies to (the word holds star + 500 or + 1000 in flight).
int AiFleets::dest_star(int ship) const {  // 0x1003F2
    const auto& sh = ai_.state().ships;
    int loc = sh.u16(ship, kShLoc);
    const int mode = sh.u8(ship, kShMode);
    if (mode == 1) {
        loc -= 500;
    } else if (mode == 2) {
        loc -= 1000;
    }
    return s16(loc);
}

// Special 11 of the ship (bit 3 of the second special byte).
bool AiFleets::has_special11(int ship) const {
    return bit(ai_.state().ships.u8(ship, kShSpecials + 1), 3);
}

// The star mark byte (10 per star); indices outside the table count as a fault.
int AiFleets::mark(int idx) {
    if (idx == -1) {
        return 0;  // the byte before the table is on the planner's stack (0 in practice)
    }
    if (idx < 0 || idx >= fd_.stars * 10) {
        ++misc_faults_;
        return 0;
    }
    return star_marks_[static_cast<std::size_t>(idx)];
}

// May the fleet planner give this ship a new order: in orbit always, in flight only with the technology or a relay
// near.
bool AiFleets::can_order(int ship) const {  // 0xFF6BE
    const auto& s = ai_.state();
    const auto& sh = s.ships;
    const int owner = sh.i8(ship, kShOwner);
    if (owner >= s.num_players || ship_held(sh, ship)) {
        return false;
    }
    const int mode = sh.u8(ship, kShMode);
    if (mode == 0 || mode == 2) {
        return true;
    }
    if (mode != 1) {
        return false;
    }
    const auto& pl = s.players;
    if (pl.u8(owner, 0x172) == 3) {
        return true;
    }
    if (pl.u8(owner, 0x1CB) != 3 && pl.u8(owner, 0x1C7) != 3) {
        return false;
    }
    const int mask = (1 << (owner & 31)) & fd_.rows.all();
    for (int k = env_.num_stars - 1; k >= 0; --k) {
        const int d = Movement::parsecs_between(s.stars.i16(k, kStX), s.stars.i16(k, kStY), sh.i16(ship, kShX),
                                                sh.i16(ship, kShY));
        if (d > 5) {
            continue;
        }
        if ((s.stars.mask(k, 0x3C) & mask) != 0 || (d <= 2 && (s.stars.mask(k, 0x3B) & mask) != 0)) {
            return true;
        }
    }
    return false;
}

// The planner's ship list position of the fleet of `p` at `star`, -1 none.
int AiFleets::fleet_slot(int p, int star) {
    const int off = p * fd_.fleet_row() + star * 2;
    if (off < 0 || off + 1 >= static_cast<int>(fd_.fleet.size())) {
        ++misc_faults_;
        return -1;
    }
    return rd16(fd_.fleet, static_cast<std::size_t>(off));
}

// The ships of the fleet of `p` at `star`; outside the staging star without those under task 5.
std::vector<int> AiFleets::collect_fleet(int p, int star) {  // 0xD93F8 (shared with the attack part)
    const auto& sh = st().ships;
    int k = fleet_slot(p, star);
    std::vector<int> out{ship_at(k)};
    const int staging = econ::star_byte(st().players.u8(p_, 0x59E));
    for (;;) {
        k = s16(k + 1);
        if (k == s16(fd_.ship_list_count)) {
            break;
        }
        const int s = ship_at(k);
        if (sh.i8(s, kShOwner) != p || sh.u16(s, kShLoc) != (star & 0xFFFF)) {
            break;
        }
        if (star == staging || sh.u8(s, kShTask) != 5) {
            out.push_back(s);
        }
    }
    return out;
}

// {stop, turns} for ships that cannot fly straight to `star`: the own colony star that gives the shortest two legs.
std::pair<int, int> AiFleets::best_stop(const std::vector<int>& ships, int star) {  // 0xD7923 (shared)
    auto& s = st();
    auto& sh = s.ships;
    const int first = ships.front();
    const int loc0 = sh.u16(first, kShLoc), x0 = sh.u16(first, kShX), y0 = sh.u16(first, kShY);
    auto trip = plan_trip(ships, star);
    if (trip[5] != 0) {
        return {star, trip[4]};
    }
    int best = 0x7FFF;
    int best_stop = -1;
    for (int c = s.num_colonies - 1; c >= 0; --c) {
        if (s.colonies.i8(c, 0) != p_) {
            continue;
        }
        const int stop = s.planets.u8(s.colonies.i16(c, 2), 2);
        if (stop == loc0 || stop == (star & 0xFFFF)) {
            continue;
        }
        trip = plan_trip(ships, stop);
        // quirk: the original compares the trip's ok byte (1), not its turns, with the best sum
        if (trip[5] == 0 || trip[5] >= best) {
            continue;
        }
        const int first_leg = trip[4];
        for (const int i : ships) {
            sh.w16(i, kShLoc, stop);
            sh.w16(i, kShX, s.stars.u16(stop, kStX));
            sh.w16(i, kShY, s.stars.u16(stop, kStY));
        }
        trip = plan_trip(ships, star);
        for (auto it = ships.rbegin(); it != ships.rend(); ++it) {  // all back to the first ship's place
            sh.w16(*it, kShLoc, loc0);
            sh.w16(*it, kShX, x0);
            sh.w16(*it, kShY, y0);
        }
        if (trip[5] != 0) {
            const int total = s16(first_leg + trip[4]);
            if (total < best) {
                best = total;
                best_stop = stop;
            }
        }
    }
    if (best_stop != -1 && best < 0x7FFF) {
        return {best_stop, best};
    }
    return {-1, 0x7FFF};
}

// Strength of a ship against empire `foe`, from the table with or without shields (nebula).
std::uint16_t AiFleets::ship_strength(int ship, int foe, bool nebula) const {
    const std::size_t k = fd_.rows.at(ship, foe);
    if (nebula) {
        return static_cast<std::uint16_t>(rd16(fd_.strength_neb, k * 2));
    }
    const auto& t = ai_.strengths();
    return k < t.size() ? t[k] : std::uint16_t{0};
}

// The strength the planner counts for a ship at a star: the average over the enemies in reach, or a monster there.
std::uint32_t AiFleets::strength_at(int ship, int star) {  // 0xD7D53 (shared)
    const auto& s = st();
    const auto& d = ai_.data();
    const bool neb = s.stars.u8(star, kStNebula) != 0;
    int cnt = 0;
    std::uint32_t sum1 = 0, sum2 = 0, min1 = 0xFFFFFFFFU, min2 = 0xFFFFFFFFU;
    for (int i = s.num_players - 1; i >= 0; --i) {
        if (i == p_) {
            continue;
        }
        const auto si = static_cast<std::size_t>(star);
        if (bit(d.range_ext[si], i) && (bit(d.range[si], i) || s.players.u8(i, 0x28) == 100)) {
            const std::uint32_t v = ship_strength(ship, i, neb);
            ++cnt;
            sum1 += v;
            min1 = std::min(min1, v);
        }
        if (d.knows(p_, i)) {
            const std::uint32_t v = ship_strength(ship, i, neb);
            sum2 += v;
            min2 = std::min(min2, v);
        }
    }
    const int monster = monster_at_[static_cast<std::size_t>(star)];
    if (monster != 0) {
        return std::min(min1, static_cast<std::uint32_t>(ai_.strength_now(ship, monster, neb)));
    }
    if (cnt > 0) {
        const auto c = static_cast<std::uint32_t>(cnt);
        return ((min1 + 2U) * c + sum1 - 1U) / (c * 2U);
    }
    const int k = d.empire_s16(p_, 0x0C);
    if (k > 0) {
        const auto c = static_cast<std::uint32_t>(k);
        return ((min2 + 2U) * c + sum2 - 1U) / (c * 2U);
    }
    return static_cast<std::uint32_t>(s.ships.u8(ship, 0x10) + 1);
}

// Enemy strength against this empire at `star` within 0..9 turns (running sum).
std::array<std::uint32_t, 10> AiFleets::enemy_by_turn(int star) const {  // 0xD7C04 (shared)
    const auto& s = ai_.state();
    const auto& sh = s.ships;
    const bool neb = s.stars.u8(star, kStNebula) != 0;
    std::array<std::uint32_t, 10> tmp{};
    for (int i = s.num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, kShOwner) == p_ || s8(sh.u8(i, kShMode)) >= 3) {
            continue;
        }
        const int loc = sh.u16(i, kShLoc);
        if (loc == (star & 0xFFFF)) {
            tmp[0] += ship_strength(i, p_, neb);
        } else if ((s16(loc) == star + 500 || s16(loc) == star + 1000) && sh.u8(i, kShLeft) < 10) {
            tmp[static_cast<std::size_t>(sh.u8(i, kShLeft))] += ship_strength(i, p_, neb);
        }
    }
    std::array<std::uint32_t, 10> out{};
    out[0] = tmp[0];
    for (std::size_t t = 1; t < 10; ++t) {
        out[t] = out[t - 1] + tmp[t];
    }
    return out;
}

// 0xD3576: best turns directly or through one intermediate star, cached in four bytes per (a, b, empire) (model
// ai_travel.turns_with_stop; shared with the other parts).
std::pair<int, int> AiFleets::turns_via(int a, int b, bool any_star) {
    const auto& s = st();
    const auto& d = ai_.data();
    auto& cache = fd_.stop_cache;
    const auto& table = fd_.turns;
    const std::size_t c = fd_.stop_at(a, b, p_);
    const auto tb = [&table, this](int x, int y) { return table[fd_.turns_at(x, y, p_)]; };
    if (c + 3 >= cache.size()) {
        ++misc_faults_;
        return {0xFF, -1};
    }
    if (cache[c + 1] == 0xFF) {
        const int speed = s.players.u8(p_, 0x5A0);
        if (speed != 0 && s.players.u8(p_, 0x17A) != 3 && s.players.u8(p_, 0x1C1) != 3 &&
            s8(s.stars.u8(a, kStWormhole)) == -1 && s8(s.stars.u8(b, kStWormhole)) == -1) {
            const int direct = tb(a, b);
            if (direct != 0xFF) {
                const int pc = Movement::parsecs_between(s.stars.u16(a, kStX), s.stars.u16(a, kStY),
                                                         s.stars.u16(b, kStX), s.stars.u16(b, kStY));
                const int t = (speed + pc - 1) / speed;
                if (direct <= t) {
                    if (bit(d.range[static_cast<std::size_t>(b)], p_)) {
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
        if (cache[c + 1] == 0xFF) {
            for (int k = env_.num_stars - 1; cache[c] > 1 && k >= 0; --k) {
                const auto sk = static_cast<std::size_t>(k);
                const int col = s.stars.mask(k, kStColonised);
                if (bit(d.range_ext[sk], p_) &&
                    (k == b ||
                     (s.stars.u8(k, kStColour) != 6 && s.stars.u8(k, kStSpecial) != 9 && (bit(col, p_) || col == 0)))) {
                    const int u = tb(a, k) + tb(k, b);
                    if (bit(d.range[sk], p_) && u < cache[c]) {
                        cache[c] = static_cast<std::uint8_t>(u);
                        cache[c + 1] = static_cast<std::uint8_t>(k == a ? b : k);
                    }
                    if (u < cache[c + 2]) {
                        cache[c + 2] = static_cast<std::uint8_t>(u);
                        cache[c + 3] = static_cast<std::uint8_t>(k == a ? b : k);
                    }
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
    int hop = -1;
    if (any_star && cache[c + 3] < no_stop()) {
        hop = cache[c + 3];
    } else if (!any_star && cache[c + 1] < no_stop()) {
        hop = cache[c + 1];
    }
    return {any_star ? cache[c + 2] : cache[c], hop};
}

// 0xFEB70: sign of a/b - c/d (unsigned) by a continued fraction; 0 only when a and c are both 0. The original
// divides by zero for b = 0 or d = 0 in the a >= b branch; here that counts as a fault and answers 1 (not better).
int AiFleets::frac_cmp(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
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
            const std::uint32_t q2 = d / c, q1 = b / a;
            if (q1 > q2) {
                return -1;
            }
            if (q1 < q2) {
                return 1;
            }
            const std::uint32_t na = d % c, nc = b % a;
            d = a;
            b = c;
            a = na;
            c = nc;
        } else {
            if (d > c) {
                return 1;
            }
            if (b == 0 || d == 0) {
                ++misc_faults_;
                return 1;
            }
            const std::uint32_t q1 = a / b, q2 = c / d;
            if (q2 > q1) {
                return -1;
            }
            if (q2 < q1) {
                return 1;
            }
            a %= b;
            c %= d;
        }
    }
}

// Orders the ships to `dest` (negative = a fault).
void AiFleets::move_to(const std::vector<int>& ships, int dest) {
    if (dest < 0) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet: empire {} is to move ships [{}] to no star ({})", p_, joined(ships), dest);
        ++misc_faults_;
        return;
    }
    set_destination(ships, dest, plan_trip(ships, dest));  // without looking at the plan's ok flag
    OPENMOO2_LOG_TRACE("sim", "ai fleet: empire {} moves ships [{}] to star {}", p_, joined(ships), dest);
}

// ---- 0xDB3E5 --------------------------------------------------------------------------------------------------------

// All colony stars of the empires in the war set get the full mark (10 bytes).
void AiFleets::mark_enemy_stars() {
    const auto& s = st();
    for (int k = s.num_players - 1; k >= 0; --k) {
        if (s.players.u8_of(p_, 0x80E, k) == 0) {
            continue;
        }
        for (int star = env_.num_stars - 1; star >= 0; --star) {
            const auto m = static_cast<std::size_t>(star * 10);
            if (star_marks_[m] == 0 && s.stars.mask_has(star, kStColonised, k)) {
                std::fill_n(star_marks_.begin() + static_cast<std::ptrdiff_t>(m), 10, std::uint8_t{1});
            }
        }
    }
}

// ---- 0xDB257 --------------------------------------------------------------------------------------------------------

// The invasion plan of this empire (player +0x7C7 planet): send the staging fleet, declare war when it arrives.
void AiFleets::invasion_plan() {
    auto& s = st();
    auto& pl = s.players;
    if (pl.i16(p_, 0x7C7) != -1 && ai_.war_level(p_) != 0) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet: empire {} drops its invasion plan (planet {}), it is at war", p_,
                           pl.i16(p_, 0x7C7));
        pl.w16(p_, 0x7C7, 0xFFFF);
    }
    const int t = pl.i16(p_, 0x7C7);
    if (t == -1) {
        return;
    }
    const int owner = pl.i8(p_, 0x7CA);
    const int c = s.planets.i16(t, 0);
    const bool still_owned = c != -1 && s.colonies.i8(c, 0) == owner;
    // At 0xDB257 ownership decides only whether a fleet sets out.
    if (ai_.rules().fix_plan_owner && !still_owned) {
        OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} drops its invasion plan, empire {} no longer owns planet {}", p_,
                           owner, t);
        pl.w16(p_, 0x7C7, 0xFFFF);
        return;
    }
    if (treaty_locked(pl, p_, owner, env_.stardate)) {
        return;  // Keep the plan until the campaign allows war.
    }
    if (still_owned) {
        const int staging = econ::star_byte(pl.u8(p_, 0x59E));
        if (fleet_slot(p_, staging) != -1) {
            const int dest = s.planets.u8(t, 2);
            const auto ships = collect_fleet(p_, staging);
            const auto trip = plan_trip(ships, dest);
            if (trip[5] != 0) {
                for (auto it = ships.rbegin(); it != ships.rend(); ++it) {
                    s.ships.w8(*it, kShTask, kTaskInvade);
                }
                set_destination(ships, dest, trip);
                set_fleet(p_, staging, -1);
                OPENMOO2_LOG_DEBUG("sim",
                                   "ai fleet: empire {} sends ships [{}] to invade planet {} at star {} (empire {})",
                                   p_, joined(ships), t, dest, owner);
            }
        }
    }
    // A plan of a game begun without the repair may be against nobody (-1): the original then reads the entry of
    // another empire and declares war on nobody, which breaks a treaty of its own on one side only (#1256).
    if (ai_.rules().fix_secret_attacks && (owner < 0 || owner >= s.num_players)) {
        return;
    }
    const int star = s.planets.u8(t, 2);
    const std::size_t off = 4 * fd_.rows.foe_turn(star, p_, owner, 1);
    if (off + 3 < fd_.at_star.size() && rd32(fd_.at_star, off) != 0) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet: the invasion force of empire {} is at star {}: war on empire {}", p_, star,
                           owner);
        effects.push_back({AiFleetEffectKind::war_declared, p_, owner});
        if (env_.declare_war) {
            env_.declare_war(p_, owner);
        }
    }
}

// ---- 0xDA99C --------------------------------------------------------------------------------------------------------

// Most troops the colony takes, by planet size (halved without the technology +0x8BD), at least 1.
int AiFleets::infantry_limit(int c) const {  // 0xED59D
    const auto& s = ai_.state();
    const int size = s.planets.u8(s.colonies.i16(c, 2), 5);
    const auto& base = ai_.economy_rules().ground_force_base;
    int v = size >= 0 && size < static_cast<int>(base.size()) ? base[static_cast<std::size_t>(size)] : 0;
    if (s.players.u8(s.colonies.i8(c, 0), 0x8BD) == 0) {
        v /= 2;
    }
    return v == 0 ? 1 : v;
}

// A transport of the list lands on colony `c` if it has room (4 troops); returns the ships used.
int AiFleets::land_troops(int c, int ship) {  // 0xED6B7 with a list of one ship
    auto& col = st().colonies;
    const int limit = infantry_limit(c);
    int n = 0;
    while (col.i16(c, 0x130) < limit && n < 1) {
        remove_ship(ship);
        ++n;
        col.w16(c, 0x130, col.i16(c, 0x130) + 4);
    }
    ai_.economy().player_stats(col.i8(c, 0));
    OPENMOO2_LOG_TRACE("sim", "ai fleet: {} transports land on colony {}, troops {} of {}", n, c, col.i16(c, 0x130),
                       limit);
    return n;
}

// Where one transport goes: to the fleet that needs it, else back to the staging star or a safe colony.
void AiFleets::transport_order(int ship, ByteTable& buf) {
    const int a6_row = fd_.stars;
    const int dst_row = 2 * fd_.stars;
    const int buf_size = 3 * fd_.stars;
    auto& s = st();
    const auto& sh = s.ships;
    const auto at = [this, buf_size](int base, int star) {
        const int k = base + star;
        if (k < 0 || k >= buf_size) {
            ++misc_faults_;
            return 0;
        }
        return k;
    };
    const auto b = [&buf, &at](int base, int star) {
        return static_cast<int>(buf[static_cast<std::size_t>(at(base, star))]);
    };
    const int loc = sh.i16(ship, kShLoc);
    if (loc >= fd_.stars) {
        return;
    }
    const std::vector<int> one{ship};
    const int dst_byte = b(dst_row, loc);  // a star number, 0xFF none (unsigned: stars from 128 on in a larger galaxy)
    const int d = dst_byte == 0xFF ? -1 : dst_byte;
    if (d != -1) {
        const auto [stop, turns] = best_stop(one, d);
        if (stop != -1) {
            if (b(a6_row, d) - 1 > turns) {
                if (b(kA1, d) - 1 == turns) {
                    OPENMOO2_LOG_DEBUG(
                        "sim", "ai fleet: empire {} transport {} follows the fleet for star {} by way of {} ({} turns)",
                        p_, ship, d, stop, turns);
                    move_to(one, stop);
                }
            } else {
                OPENMOO2_LOG_DEBUG(
                    "sim", "ai fleet: empire {} transport {} follows the fleet for star {} by way of {} ({} turns)", p_,
                    ship, d, stop, turns);
                move_to(one, stop);
            }
            return;
        }
    }
    // The fleet (attack or invasion) that the transport can reach in time soonest.
    int best = 0x7FFF, flag = 0, pick = -1;
    for (int star = env_.num_stars - 1; star >= 0; --star) {
        const int a1 = b(kA1, star), a6 = b(a6_row, star);
        if (a1 == 0 && a6 == 0) {
            continue;
        }
        if (!(a1 >= 11 || b(kA1, loc) < 2 || mark(star * 10 + a1 - 1) == 0)) {
            continue;
        }
        if (!(a6 >= 11 || b(a6_row, loc) < 2 || mark(star * 10 + a6 - 1) == 0)) {
            continue;
        }
        const auto [stop, t] = best_stop(one, star);
        if (stop == -1) {
            continue;
        }
        int cl = 0, val = t;
        bool skip = false;
        if (t < a6 - 1 || t < a1 - 1) {
            val = s16(a1 - 1);
            cl = 1;
        } else if (t > a1 - 1 && a6 == 0) {
            skip = true;
        } else if (t >= 10 || mark(star * 10 + t) != 0) {
            skip = true;
        }
        if (!skip && val < best) {
            best = val;
            flag = cl;
            pick = stop;
        }
    }
    if (pick != -1) {
        if (flag == 0) {
            OPENMOO2_LOG_TRACE("sim",
                               "ai fleet: empire {} transport {} goes with the fleet by way of star {}, waits={}", p_,
                               ship, pick, flag);
            move_to(one, pick);
        }
        return;
    }
    // No fleet: back to the staging star, else (from a marked star) to the nearest own colony.
    const int staging = econ::star_byte(s.players.u8(p_, 0x59E));
    if (staging < 0) {
        ++misc_faults_;
        return;
    }
    if (mark(staging * 10 + 9) == 0 && !s.stars.mask_has(staging, 0x2A, p_) && loc != staging) {
        const auto trip = plan_trip(one, staging);
        if (trip[5] != 0) {
            set_destination(one, staging, trip);
            OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} transport {} returns to the staging star {}", p_, ship,
                               staging);
            return;
        }
    }
    if (mark(loc * 10 + 1) == 0) {
        return;
    }
    const auto& d_info = ai_.data();
    best = 0x7FFF;
    pick = -1;
    for (int star = env_.num_stars - 1; star >= 0; --star) {
        if (mark(star * 10 + 9) != 0 || !s.stars.mask_has(star, kStColonised, p_)) {
            continue;
        }
        const auto trip = plan_trip(one, star);
        if (trip[5] == 0) {
            continue;
        }
        int eta = trip[4];
        if (d_info.star[d_info.rows.counter(star, p_, 5)] != 0) {
            eta = (eta - 24) & 0xFF;  // quirk: a byte, so the bonus wraps for trips below 24 turns
        }
        if (eta < best) {
            best = eta;
            pick = star;
        }
    }
    if (pick != -1) {
        move_to(one, pick);
        OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} transport {} goes to colony star {}", p_, ship, pick);
    }
}

// Notes where the fighting fleets are, lands transports on thin garrisons, then moves the others.
void AiFleets::transports() {
    auto& s = st();
    auto& sh = s.ships;
    const int a6_row = fd_.stars;
    const int dst_row = 2 * fd_.stars;
    const int buf_size = 3 * fd_.stars;
    ByteTable buf(static_cast<std::size_t>(buf_size), 0);
    std::fill(buf.begin() + dst_row, buf.end(), std::uint8_t{0xFF});
    const auto at = [this, buf_size](int base, int star) {
        const int k = base + star;
        if (k < 0 || k >= buf_size) {
            ++misc_faults_;
            return std::size_t{0};
        }
        return static_cast<std::size_t>(k);
    };
    const auto& cinfo = ai_.data().colony;
    std::vector<int> list;
    // Fighting ships set the distances (turns + 1) to their targets; transports are collected.
    for (int i = s.num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, kShOwner) != p_ || s8(sh.u8(i, kShMode)) > 2) {
            continue;
        }
        const int kind = sh.u8(i, kShKind);
        if (kind == 0) {
            const int task = sh.u8(i, kShTask);
            int base = 0;
            if (task == kTaskAttack) {
                base = kA1;
            } else if (task == kTaskInvade) {
                base = a6_row;
            } else {
                continue;
            }
            const int loc = sh.i16(i, kShLoc);
            if (loc < fd_.stars) {
                buf[at(base, loc)] = 1;
                buf[at(dst_row, loc)] = static_cast<std::uint8_t>(loc);
            } else {
                const auto k = at(base, dest_star(i));
                const int left = sh.u8(i, kShLeft);
                if (buf[k] == 0 || left + 1 < buf[k]) {
                    buf[k] = static_cast<std::uint8_t>(left + 1);
                }
            }
            continue;
        }
        if (kind != kTransport || ship_held(sh, i)) {
            continue;
        }
        // From level 1 up a transport in orbit of an own star fills the garrison of a colony there.
        const int loc = sh.i16(i, kShLoc);
        if (loc < fd_.stars && env_.difficulty >= 1 && s.stars.mask_has(loc, kStColonised, p_) &&
            (env_.difficulty >= 2 || s.players.u8(p_, 0x28) == 1)) {
            for (int k = 4; k >= 0; --k) {
                const int planet = s.stars.i16(loc, kStOrbits + 2 * k);
                if (planet == -1) {
                    continue;
                }
                const int c = s.planets.i16(planet, 0);
                if (c == -1 || s.colonies.i8(c, 0) != p_ || s.colonies.u8(c, 6) != 0) {
                    continue;
                }
                const auto ci = static_cast<std::size_t>(c * kAiColonyInfo);
                if (cinfo[ci + 5] == 0 && !(cinfo[ci + 6] * 2 > s.colonies.i16(c, 0x130))) {
                    continue;
                }
                if (land_troops(c, i) == 1) {
                    break;
                }
            }
        }
        if (sh.u8(i, kShMode) != kModeFree) {
            list.push_back(i);
        }
    }
    while (!list.empty()) {
        const int ship = list.back();
        list.pop_back();
        transport_order(ship, buf);
    }
}

// ---- 0xDA485 --------------------------------------------------------------------------------------------------------

// Sends every free ship that can reach `dest` toward it (`slowed`: only one turn trips).
void AiFleets::idle_one(int dest, std::vector<int>& free, bool slowed) {
    auto& sh = st().ships;
    for (auto j = static_cast<std::ptrdiff_t>(free.size()) - 1; j >= 0; --j) {
        const int ship = free[static_cast<std::size_t>(j)];
        const int loc = sh.i16(ship, kShLoc);
        const int stop =
            loc < fd_.stars ? turns_via(loc, dest, has_special11(ship)).second : best_stop({ship}, dest).first;
        if (stop == -1) {
            continue;
        }
        sh.w8(ship, kShTask, kTaskIdle);
        const auto trip = plan_trip({ship}, stop);
        if (trip[4] <= 1 || !slowed) {
            set_destination({ship}, stop, trip);
            OPENMOO2_LOG_TRACE("sim",
                               "ai fleet: empire {} idle ship {} towards star {} by way of {} ({} turns, ordered={})",
                               p_, ship, dest, stop, trip[4], trip[4] <= 1 || !slowed);
        }
    }
}

// Spreads the idle warships over the stars that need guards, the weakest against its threat first.
void AiFleets::idle_fleets() {
    auto& s = st();
    auto& sh = s.ships;
    const auto ev = s.events.u8(kEventSlowFleets, 1);
    // The random event that slows fleets (state 2, 4, 6), unless the empire is immune (+0x8B9).
    const bool slowed = (ev == 2 || ev == 4 || ev == 6) && s.players.u8(p_, 0x8B9) == 0;
    ByteTable index_of(static_cast<std::size_t>(fd_.stars), 0xFF);
    struct Entry {
        int star = 0;
        std::uint32_t value = 0;
    };
    std::vector<Entry> entries;
    std::uint64_t total = 0;
    const auto threat_off = [this](int star) { return 4 * fd_.rows.at(star, p_); };
    // The stars to guard and their threat.
    for (int star = env_.num_stars - 1; star >= 0; --star) {
        if (mark(star * 10 + 9) == 0 && s.stars.mask_has(star, 0x41, p_)) {
            index_of[static_cast<std::size_t>(star)] = static_cast<std::uint8_t>(entries.size());
            entries.push_back({star, 0});
            total += rd32(fd_.star_threat, threat_off(star));
        }
    }
    // a star number byte, 0xFF = none (read unsigned: a larger galaxy has stars from 128 on)
    const int staging_byte = s.players.u8(p_, 0x59E);
    const int staging = staging_byte == 0xFF ? -1 : staging_byte;
    if (staging < 0 || staging >= fd_.stars) {
        ++misc_faults_;
        return;
    }
    // The staging star counts the threat of all stars on top of its own.
    wr32(fd_.star_threat, threat_off(staging),
         kept_threat(rd32(fd_.star_threat, threat_off(staging)) +
                     total * static_cast<std::uint32_t>(ai_.war_level(p_) + 1)));
    // The free warships; ships already on the way count for their target.
    std::vector<int> free;
    for (int i = s.num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, kShOwner) != p_ || s8(sh.u8(i, kShMode)) > 2 || sh.u8(i, kShKind) != 0) {
            continue;
        }
        const int task = sh.u8(i, kShTask);
        if (task == 1 || task == 2 || task == 4 || task == 5 || task == 6 || task == 7) {
            continue;
        }
        if (can_order(i)) {
            free.push_back(i);
            continue;
        }
        const int d = dest_star(i);
        if (d < 0 || d >= fd_.stars) {
            ++misc_faults_;
            continue;
        }
        const std::size_t k = index_of[static_cast<std::size_t>(d)];
        if (k != 0xFF) {
            auto& e = entries[k];
            e.value += static_cast<std::uint32_t>(ai_.planned_strength(static_cast<int>(strength_at(i, d) & 0xFFFFU)));
        }
    }
    auto n = static_cast<int>(entries.size());
    OPENMOO2_LOG_TRACE("sim", "ai fleet: empire {} has {} idle ships for {} stars to guard", p_, free.size(),
                       entries.size());
    if (n == 0) {
        return;
    }
    if (n == 1) {
        idle_one(entries[0].star, free, slowed);
        return;
    }
    // Random order of the free ships.
    for (std::size_t i = 0; i < free.size(); ++i) {  // util_shuffle16
        const std::size_t j = static_cast<std::size_t>(s.rng.rnd(static_cast<std::uint32_t>(free.size() - i))) + i - 1;
        std::swap(free[i], free[j]);
    }
    while (!free.empty() && n > 0) {
        int best_k = -1;
        std::uint32_t best_val = 0xFFFFFFFFU, best_threat = 1;
        for (int k = n - 1; k >= 0; --k) {
            const auto& e = entries[static_cast<std::size_t>(k)];
            const std::uint32_t threat = rd32(fd_.star_threat, threat_off(e.star));
            bool sel = best_k == -1;
            if (!sel) {
                const int r = frac_cmp(e.value, threat, best_val, best_threat);
                sel = r == -1 || (r == 0 && best_threat < threat);
            }
            if (sel) {
                best_k = k;
                best_val = e.value;
                best_threat = threat;
            }
        }
        OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} guards star {} (strength {} against threat {})", p_,
                           entries[static_cast<std::size_t>(best_k)].star, best_val, best_threat);
        const int dest = entries[static_cast<std::size_t>(best_k)].star;
        int limit = slowed ? 2 : 0xFF;
        int pick = -1, pick_stop = -1;
        for (auto j = static_cast<std::ptrdiff_t>(free.size()) - 1; j >= 0; --j) {
            const int ship = free[static_cast<std::size_t>(j)];
            const int loc = sh.i16(ship, kShLoc);
            if (loc == dest) {
                limit = 0;
                pick_stop = dest;
                pick = static_cast<int>(j);
            } else if (loc < fd_.stars) {
                const auto [t, stop] = turns_via(loc, dest, has_special11(ship));
                if (t < limit) {
                    pick = static_cast<int>(j);
                    pick_stop = stop;
                    limit = t;
                }
            } else {
                const auto [stop, t] = best_stop({ship}, dest);
                if (t < limit) {
                    pick = static_cast<int>(j);
                    pick_stop = stop;
                    limit = t;
                }
            }
        }
        if (pick == -1) {
            OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} finds no ship for star {}", p_, dest);
            // quirk: meant to drop the chosen star, the original drops the last entry
            --n;
            continue;
        }
        const int ship = free[static_cast<std::size_t>(pick)];
        sh.w8(ship, kShTask, kTaskIdle);
        move_to({ship}, pick_stop);
        OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} sends idle ship {} to guard star {} by way of {}", p_, ship,
                           dest, pick_stop);
        auto& e = entries[static_cast<std::size_t>(best_k)];
        e.value +=
            static_cast<std::uint32_t>(ai_.planned_strength(static_cast<int>(strength_at(ship, dest) & 0xFFFFU)));
        free[static_cast<std::size_t>(pick)] = free.back();
        free.pop_back();
    }
}

// ---- 0xDAFD4 --------------------------------------------------------------------------------------------------------

// Sends one waiting warship to each star in scanner range that the empire has not visited and nobody holds.
void AiFleets::gather_fleets() {
    auto& s = st();
    auto& sh = s.ships;
    const auto& d = ai_.data();
    ByteTable occupied(static_cast<std::size_t>(fd_.stars), 0);
    const auto occ = [&occupied, this](int star) {
        if (star < 0 || star >= fd_.stars) {
            ++misc_faults_;
            return;
        }
        occupied[static_cast<std::size_t>(star)] = 1;
    };
    // Waiting ships are candidates; stars with an own ship or one on the way are left out.
    std::vector<int> cands;
    for (int i = s.num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, kShOwner) != p_) {
            continue;
        }
        const int mode = sh.u8(i, kShMode);
        const int loc = sh.i16(i, kShLoc);
        if (mode == 0) {
            const int task = sh.u8(i, kShTask);
            if ((task == 0 || task == kTaskIdle) && sh.u8(i, kShKind) == 0 && !ship_held(sh, i)) {
                cands.push_back(i);
            }
            occ(loc);
        } else if (mode == 1) {
            occ(loc - 500);
        } else if (mode == 2) {
            occ(loc - 1000);
        }
    }
    for (int star = env_.num_stars - 1; star >= 0; --star) {
        const auto si = static_cast<std::size_t>(star);
        if (!bit(d.range_ext[si], p_) || s.stars.mask_has(star, kStVisited, p_) || occupied[si] != 0) {
            continue;
        }
        if (env_.difficulty == 0 && s.stars.mask(star, kStColonised) != 0) {
            continue;
        }
        const auto arr = enemy_by_turn(star);
        if (cands.empty()) {
            return;
        }
        int best_t = 0xFF, best_k = -1;
        for (auto k = static_cast<std::ptrdiff_t>(cands.size()) - 1; k >= 0; --k) {
            const int ship = cands[static_cast<std::size_t>(k)];
            if (!has_special11(ship) && !bit(d.range[si], p_)) {
                continue;
            }
            const std::size_t off = fd_.turns_at(sh.i16(ship, kShLoc), star, p_);
            const int t = off < fd_.turns.size() ? fd_.turns[off] : 0xFF;
            if (t < best_t && t < 10 && arr[static_cast<std::size_t>(t)] == 0) {
                best_t = t;
                best_k = static_cast<int>(k);
            }
        }
        if (best_k != -1) {
            const int ship = cands[static_cast<std::size_t>(best_k)];
            cands[static_cast<std::size_t>(best_k)] = cands.back();
            cands.pop_back();
            const auto trip = plan_trip({ship}, star);
            sh.w8(ship, kShTask, kTaskGather);
            set_destination({ship}, star, trip);  // also when the trip plan failed
            OPENMOO2_LOG_DEBUG("sim", "ai fleet: empire {} sends ship {} to look at star {} ({} turns, plan ok={})", p_,
                               ship, star, best_t, trip[5] != 0);
        }
    }
}

// ---- 0xDB8D8 --------------------------------------------------------------------------------------------------------

// Where a roaming monster goes next: a near colony star, drawn among the first 7 of the sorted list; -1 none.
int AiFleets::monster_target(int ship, const ByteTable& marked) {  // 0xDB6D2
    auto& s = st();
    const auto& pl = s.players;
    const int loc = s.ships.i16(ship, kShLoc);
    // A value per living empire.
    std::array<std::int64_t, wide::kSlots> val{};
    std::array<bool, wide::kSlots> alive{};
    for (int i = s.num_players - 1; i >= 0; --i) {
        if (pl.u8(i, 0x24) != 0) {
            continue;
        }
        // A debt is a very large number for the original, so it draws monsters more than any treasury (#1741).
        const auto treasury = static_cast<std::int32_t>(pl.u32(i, 0x32));
        const int rich = aiu::isqrt(aiu::isqrt_of_balance(treasury, ai_.rules().fix_shortage_as_wealth));
        const std::int64_t v =
            rich + pl.i16(i, 0x5EA) + pl.i16(i, 0x5E8) / 4 + static_cast<std::int64_t>(pl.i16(i, 0x60C)) * 4;
        val[static_cast<std::size_t>(i)] = v & 0xFFFFFFFF;
        alive[static_cast<std::size_t>(i)] = true;
    }
    struct Rec {
        int star = 0;
        int parsecs = 0;
        int seen_a = 0;  // a colony of an empire with +0x8B9 set
        int seen_b = 0;
        std::uint32_t val_a = 0;
        std::uint32_t val_b = 0;
    };
    std::vector<Rec> rec(static_cast<std::size_t>(fd_.stars));
    // Per star the highest owner value and the distance.
    for (int c = s.num_colonies - 1; c >= 0; --c) {
        const int owner = s.colonies.i8(c, 0);
        if (owner == -1) {
            continue;
        }
        const int star = s.planets.u8(s.colonies.i16(c, 2), 2);
        if (star == loc || marked[static_cast<std::size_t>(star)] != 0) {
            continue;
        }
        if (!layout_of(s.players).empire(owner) || !alive[static_cast<std::size_t>(owner)]) {
            ++misc_faults_;  // the original reads an unset value of a dead empire
            continue;
        }
        const auto v = static_cast<std::uint32_t>(val[static_cast<std::size_t>(owner)]);
        auto& e = rec[static_cast<std::size_t>(star)];
        if (pl.u8(owner, 0x8B9) != 0) {
            e.seen_a = 1;
            e.val_a = std::max(e.val_a, v);
        } else {
            e.seen_b = 1;
            e.val_b = std::max(e.val_b, v);
        }
        e.star = star;
        e.parsecs = Movement::parsecs_between(s.stars.u16(loc, kStX), s.stars.u16(loc, kStY), s.stars.u16(star, kStX),
                                              s.stars.u16(star, kStY)) &
                    0xFF;
    }
    rec.resize(static_cast<std::size_t>(std::clamp(env_.num_stars, 0, fd_.stars)));
    watcom_qsort(rec, [](const Rec& a, const Rec& b) {
        int r = (a.seen_a - a.seen_b) - (b.seen_a - b.seen_b);
        if (r != 0) {
            return r;
        }
        r = a.parsecs / 8 - b.parsecs / 8;
        if (r != 0) {
            return r;
        }
        r = s32(b.val_b - a.val_b);
        if (r != 0) {
            return r;
        }
        r = s32(b.val_a - a.val_a);
        if (r != 0) {
            return r;
        }
        return a.parsecs - b.parsecs;
    });
    // One of the first picks within reach.
    int best = -1;
    int k = 0;
    for (const auto& e : rec) {
        if (k >= kMonsterPicks) {
            break;
        }
        if (e.parsecs != 0 && e.parsecs < kMonsterReach) {
            ++k;
            if (s.rng.rnd(static_cast<std::uint32_t>(k)) == 1) {
                best = e.star;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "monster {}: next target star {} ({} candidates)", ship, best, k);
    return best;
}

// The roaming variants of the monster designs (0x57C0B, 0x57E1B, 0x57A02, 0x57D14, 0x57B1C for the owners 10..14). The
// guard variants of a new game are in the save module (`new_game_state.cpp`).
// Builds the 99 design bytes of the roaming monster of owner `type` (0 for others).
std::array<std::uint8_t, 0x63> AiFleets::monster_design(int type) const {
    struct Weapon {
        int id = 0;
        int count = 0;
        int mods = 0;
        int ammo = 0;
    };
    struct Design {
        int hull = 0;
        int computer = 0;  // +0x15
        int drive = 0;     // the fixed drive of the owner (0x56726)
        int special = -1;
        int extra_speed = 0;
        int picture = 0;
        std::array<Weapon, 2> weapons{};
    };
    static const std::array<Design, 5> kDesigns{{
        {3, 2, 2, 0x27, 0, 0x08, {{{0x2D, 2, 0, 0}, {0x17, 5, 0, 10}}}},
        {4, 5, 4, -1, 0, 0x09, {{{0x2A, 1, 2, 0}, {0x1A, 5, 0, 10}}}},
        {4, 5, 6, -1, 4, 0x0A, {{{0x29, 20, 4, 0}, {0x28, 1, 0x4000, 0}}}},
        {3, 4, 6, 0x13, 8, 0x0B, {{{0x2C, 2, 0, 0}, {}}}},
        {4, 2, 2, 0x0A, 0, 0x0C, {{{0x2B, 5, 2, 0}, {}}}},
    }};
    std::array<std::uint8_t, 0x63> d{};
    const auto k = static_cast<std::size_t>(layout_of(ai_.state().players).monster_kind(type));
    if (k >= kDesigns.size()) {
        return d;
    }
    const Design& m = kDesigns[k];
    const std::string& name = env_.monster_names[k];
    for (std::size_t i = 0; i < std::min<std::size_t>(name.size(), 0x62) && name[i] != '\0'; ++i) {
        d[i] = static_cast<std::uint8_t>(name[i]);
    }
    d[0x10] = static_cast<std::uint8_t>(m.hull);
    d[0x13] = static_cast<std::uint8_t>(m.drive);
    d[0x14] = 1;  // roaming
    d[0x15] = static_cast<std::uint8_t>(m.computer);
    if (m.special >= 0) {
        d[static_cast<std::size_t>(0x17 + (m.special >> 3))] |= static_cast<std::uint8_t>(1 << (m.special & 7));
    }
    for (std::size_t w = 0; w < m.weapons.size(); ++w) {
        const Weapon& x = m.weapons[w];
        if (x.id == 0) {
            continue;
        }
        const std::size_t at = 0x1C + 8 * w;
        d[at] = static_cast<std::uint8_t>(x.id);
        d[at + 2] = static_cast<std::uint8_t>(x.count);
        d[at + 3] = static_cast<std::uint8_t>(x.count);
        d[at + 4] = 0x0F;  // all-round arc
        d[at + 5] = static_cast<std::uint8_t>(x.mods & 0xFF);
        d[at + 6] = static_cast<std::uint8_t>(x.mods >> 8);
        d[at + 7] = static_cast<std::uint8_t>(x.ammo);
    }
    d[0x5C] = static_cast<std::uint8_t>(m.picture);
    d[0x5D] = static_cast<std::uint8_t>(type);
    const int speed = env_.design != nullptr
                          ? env_.design->drive[static_cast<std::size_t>(m.drive)][static_cast<std::size_t>(13 + m.hull)]
                          : 0;
    d[0x60] = static_cast<std::uint8_t>(speed + m.extra_speed);
    return d;
}

// Takes a free ship slot and writes the design to it at position (x, y); returns the slot or -1.
int AiFleets::create_ship(int owner, const std::array<std::uint8_t, 0x63>& design, int x, int y) {  // 0x100010
    auto& s = st();
    auto& sh = s.ships;
    int slot = -1;
    for (int i = 0; i < sh.count(); ++i) {
        if (layout_of(s.players).is(SpecialOwner::invaders, sh.u8(i, kShOwner)) &&  // the owner of a free slot
            (sh.u8(i, kShMode) == kModeFree || s.num_ships <= i)) {
            slot = i;
            break;
        }
    }
    if (slot == -1) {
        OPENMOO2_LOG_WARN("sim", "no free ship slot for a ship of owner {}", owner);
        return -1;
    }
    if (s.num_ships <= slot) {
        s.num_ships = slot + 1;
    }
    for (int k = 0; k < kShipRecord; ++k) {
        sh.w8(slot, k, k < 0x63 ? design[static_cast<std::size_t>(k)] : 0);
    }
    sh.set_mark(slot, 0);
    sh.w8(slot, kShMode, 0);
    sh.w8(slot, kShOwner, owner);
    sh.w8(slot, 0x5D, owner);
    int star = -1;
    for (int k = 0; k <= env_.num_stars; ++k) {  // 0x7A3E3 (the extra map point included)
        if (ms_.stars.u16(k, kStX) == (x & 0xFFFF) && ms_.stars.u16(k, kStY) == (y & 0xFFFF)) {
            star = k;
            break;
        }
    }
    sh.w16(slot, kShOfficer, 0xFFFF);
    sh.w16(slot, kShLoc, star);
    sh.w16(slot, kShX, x);
    sh.w16(slot, kShY, y);
    sh.w16(slot, kShBuilt, env_.stardate);
    OPENMOO2_LOG_TRACE("sim", "ship {} of owner {} appears at star {} ({}, {})", slot, owner, star, x, y);
    return slot;
}

// Roaming monsters in orbit choose their next star; breeders count turns and breed.
void AiFleets::monster_moves() {
    auto& s = st();
    auto& sh = s.ships;
    ByteTable seen(static_cast<std::size_t>(fd_.stars), 0);
    ByteTable marked(static_cast<std::size_t>(fd_.stars), 0);
    const auto idx = [this](int v) {
        if (v < 0 || v >= fd_.stars) {
            ++misc_faults_;
            return -1;
        }
        return v;
    };
    const int breeder = layout_of(s.players).code(SpecialOwner::monster_4);  // the kind that breeds
    int breeders = -1;
    // Stars that monsters are already flying to are left out.
    for (int i = s.num_ships - 1; i >= 0; --i) {
        if (!layout_of(s.players).special(sh.i8(i, kShOwner)) || sh.u8(i, kShRoam) == 0 || ship_raids(sh, i)) {
            continue;  // a raid of the story goes nowhere by itself
        }
        const int mode = sh.u8(i, kShMode);
        if (mode == 1) {
            const int k = idx(sh.i16(i, kShLoc) - 500);
            if (k >= 0) {
                marked[static_cast<std::size_t>(k)] = 1;
            }
            continue;
        }
        if (mode != 0) {
            continue;
        }
        bool retarget = true;
        if (sh.i8(i, kShOwner) == breeder) {
            const int loc = idx(sh.i16(i, kShLoc));
            if (loc < 0) {
                continue;
            }
            const auto li = static_cast<std::size_t>(loc);
            retarget = seen[li] != 0;
            seen[li] = 1;
            marked[li] = 1;
            // Every 30 turns a new one, up to 4.
            sh.w16(i, kShBuilt, sh.u16(i, kShBuilt) + 1);
            if (sh.u16(i, kShBuilt) == kBreedTurns) {
                const int dest = monster_target(i, marked);
                sh.w16(i, kShBuilt, 0);
                if (dest != -1 && breeders == -1) {
                    breeders = 0;
                    for (int j = s.num_ships - 1; j >= 0; --j) {
                        if (sh.i8(j, kShOwner) == breeder && sh.u8(j, kShRoam) != 0 && s8(sh.u8(j, kShMode)) < 5 &&
                            !ship_raids(sh, j)) {
                            ++breeders;
                        }
                    }
                }
                // quirk: without a target the count stays -1, so a breeder is born anyway and the count is not redone
                if (breeders < kBreedLimit) {
                    const int star = sh.i16(i, kShLoc);
                    const int born =
                        create_ship(breeder, monster_design(breeder), s.stars.i16(star, kStX), s.stars.i16(star, kStY));
                    if (born != -1) {
                        effects.push_back({AiFleetEffectKind::monster_born, sh.u8(i, kShLoc), 0});
                        OPENMOO2_LOG_DEBUG("sim", "monster {} at star {} breeds monster {}", i, star, born);
                        sh.w16(born, kShBuilt, 0);
                    }
                    ++breeders;
                }
            }
        }
        if (!retarget) {
            continue;
        }
        const int dest = monster_target(i, marked);
        if (dest == -1) {
            effects.push_back({AiFleetEffectKind::monster_left, sh.u8(i, kShLoc), 0});
            OPENMOO2_LOG_DEBUG("sim", "monster {} finds no target and leaves the galaxy at star {}", i,
                               static_cast<int>(sh.u8(i, kShLoc)));
            remove_ship(i);
            continue;
        }
        move_to({i}, dest);
        OPENMOO2_LOG_DEBUG("sim", "monster {} flies on to star {}", i, dest);
    }
}

// ---- random events (#210)
// ---------------------------------------------------------------------------------------------

// Creates a ship some way from `star`, on the side of the map that has room.
int AiFleets::create_ship_near(int owner, const std::array<std::uint8_t, 0x63>& design, int star) {
    auto& s = st();
    // The original computes the position in pixels of the galaxy map at its current zoom, so the zoom the player left
    // the map at changes where the monster appears (quirk). Classic does the same, the Remake always has the whole
    // galaxy here (TurnState::map_scale).
    // `kIcon` is the size of the largest star icon a loaded game
    // sets (a session that generated a new galaxy keeps 37 until the program ends).
    constexpr int kIcon = 33, kRight = 0x20E, kBottom = 0x1A4, kMargin = 0x15;
    const int scale = env_.map_scale > 0 ? env_.map_scale : std::max(env_.galaxy_height / 40, 10);
    const auto down = [scale](int v) { return s16(v * 10 / scale); };
    const auto up = [scale](int v) { return s16(v * scale / 10); };
    const auto rnd = [&s](int n) { return static_cast<int>(s.rng.rnd(static_cast<std::uint32_t>(n))); };
    const int step = down(30);
    const int steps = rnd(5) + 1;
    const int x = down(s.stars.i16(star, kStX));
    const int y = down(s.stars.i16(star, kStY));
    const int reach = s16(step * steps + 10);
    const auto side = [&rnd](bool more, bool less) {
        if (more && less) {
            return rnd(2) == 1 ? -1 : 1;
        }
        return more ? 1 : less ? -1 : 0;
    };
    const int dx = side(x + reach<kRight, x - reach> kMargin);
    const int dy = side(y + reach<kBottom, y - reach> kMargin);
    int ox = step * dx;
    int oy = step * dy;
    for (int k = 1; k < steps; ++k) {
        ox += rnd(step) * dx;
        oy += rnd(step) * dy;
    }
    int px = s16(x + ox);
    int py = s16(y + oy);
    if (px < kIcon / 2 + kMargin + 1) {
        px = kIcon / 2 + kMargin + 1;
    } else if (px > down(env_.galaxy_width) - kIcon / 2) {
        px = down(env_.galaxy_width) - kIcon / 2;
    }
    if (py < kIcon / 2 + kMargin + 1) {
        py = kIcon / 2 + kMargin + 1;
    } else if (py > down(env_.galaxy_height) - kIcon) {  // the whole icon here, half of it above (as in the original)
        py = down(env_.galaxy_height) - kIcon;
    }
    return create_ship(owner, design, up(px), up(py));
}

// A monster of kind `type` appears near `star` and flies there.
int AiFleets::monster_arrives(int type, int star) {
    auto& s = st();
    const int slot = create_ship_near(type, monster_design(type), star);
    if (slot == -1) {
        OPENMOO2_LOG_DEBUG("sim", "monster of owner {} for star {}: no free ship slot", type, star);
        return -1;
    }
    const auto trip = plan_trip({slot}, star);
    if (trip[5] != 0) {
        set_destination({slot}, star, trip);
    }
    s.ships.w8(slot, kShMode, 1);
    s.ships.w16(slot, kShLoc, star + kTripBase);
    OPENMOO2_LOG_DEBUG("sim", "monster of owner {} appears as ship {} and flies to star {}", type, slot, star);
    return slot;
}

// One ship of an invader wave; the others start where the first (`leader`) is.
int AiFleets::invader_arrives(const std::array<std::uint8_t, 0x63>& design, int leader, int star, int crew_level,
                              int crew_experience) {
    constexpr int kCrewLevel = 0x71, kCrewExperience = 0x72;
    auto& s = st();
    const int invaders = layout_of(s.players).code(SpecialOwner::invaders);
    const int slot = leader == -1 ? create_ship_near(invaders, design, star)
                                  : create_ship(invaders, design, s.ships.i16(leader, kShX), s.ships.i16(leader, kShY));
    if (slot == -1) {
        return -1;
    }
    const auto trip = plan_trip({slot}, star);
    if (trip[5] != 0) {
        set_destination({slot}, star, trip);
        s.ships.w8(slot, kShMode, 1);
        s.ships.w16(slot, kShLoc, star + kTripBase);
        s.ships.w8(slot, kCrewLevel, crew_level);
        s.ships.w16(slot, kCrewExperience, crew_experience);
    }
    OPENMOO2_LOG_DEBUG("sim", "invader ship {} flies to star {} (crew level {}, trip ok={})", slot, star, crew_level,
                       trip[5] != 0);
    return slot;
}

// One of the empire's ships in flight is lost, drawn evenly.
int AiFleets::lose_ship_in_flight(int empire) {
    auto& s = st();
    auto& sh = s.ships;
    int lost = -1;
    int count = 0;
    flight_loss_ = {};
    for (int i = s.num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, kShOwner) == empire && sh.u8(i, kShMode) == 1) {
            ++count;
            if (s.rng.rnd(static_cast<std::uint32_t>(count)) == 1) {
                lost = i;
            }
        }
    }
    if (lost == -1) {
        OPENMOO2_LOG_TRACE("sim", "ai fleet: empire {} has no ship in flight to lose", empire);
        return -1;
    }
    // What the turn summary needs; the ship's officer is saved if possible.
    int officer = sh.i16(lost, kShOfficer);
    if (officer != -1 && lr_.fix_gone_stays_gone && stays_gone(s.leaders, sh, officer)) {
        officer = -1;  // he serves nobody: no other ship takes him, and the news does not name him (#2072)
    }
    flight_loss_.ship = lost;
    flight_loss_.star = (sh.u16(lost, kShLoc) + 12) & 0xFF;
    flight_loss_.leader = officer;
    flight_loss_.fate = 1;
    if (officer != -1) {
        constexpr int kLeaderShip = 0x35, kLeaderTravel = 0x37, kLeaderState = 0x39, kPlLeaderRescue = 0x1CA;
        // The original asks for the travel time after the pool has cleared it, so nobody ever counts as on the way.
        const bool on_the_way = lr_.fix_traveller_survives && s.leaders.i8(officer, kLeaderTravel) > 0;
        officer_to_pool(officer);
        if (!on_the_way && s.leaders.i8(officer, kLeaderTravel) <= 0) {
            bool fleet = false;
            int heir = -1;
            if (s.players.u8(empire, kPlLeaderRescue) == 3) {
                for (int i = s.num_ships - 1; i >= 0; --i) {
                    if (i == lost || sh.u8(i, kShOwner) != sh.u8(lost, kShOwner) ||
                        sh.u8(i, kShMode) != sh.u8(lost, kShMode) || sh.u16(i, kShX) != sh.u16(lost, kShX) ||
                        sh.u16(i, kShY) != sh.u16(lost, kShY) || sh.u16(i, kShLoc) != sh.u16(lost, kShLoc) ||
                        sh.u8(i, 0x6C) != sh.u8(lost, 0x6C)) {
                        continue;
                    }
                    fleet = true;
                    if (sh.i16(i, kShOfficer) == -1 && sh.u8(i, kShKind) == 0 &&
                        (heir == -1 || sh.u8(heir, 0x10) < sh.u8(i, 0x10))) {
                        heir = i;
                    }
                }
            }
            if (heir != -1) {
                sh.w16(heir, kShOfficer, officer);
                s.leaders.w8(officer, kLeaderState, 1);
                s.leaders.w16(officer, kLeaderShip, heir);
                flight_loss_.fate = 2;
            } else if (!fleet) {
                officer_dismiss(officer);
                flight_loss_.fate = 0;
            }
        }
    }
    sh.w8(lost, kShMode, 8);  // the clean-up of the next turn removes it
    OPENMOO2_LOG_DEBUG("sim", "empire {} loses ship {} in flight: officer {}, fate {}", empire, lost, officer,
                       flight_loss_.fate);
    return lost;
}

}  // namespace openmoo2::sim
