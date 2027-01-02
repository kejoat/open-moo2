// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battles of turn step 25 (docs/re/turn-sequence.md section 9). Checked against the original's step in the
// routine oracle (original/tools/oracle/battle_search_ref.py, tests/sim/battles_played_test.cpp).
#include "openmoo2/sim/battles.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/turn_windows.hpp"

namespace openmoo2::sim {

namespace {

constexpr int kHuman = 100;
// player record
constexpr int kPlControl = 0x28, kPlPersonality = 0x27, kPlEliminated = 0x24, kPlTreaty = 0x627, kPlTrade = 0x62F,
              kPlResearch = 0x637, kPlPeaceWish = 0x80E, kPlLastAttacker = 0x204, kPlNoWar = 0x717,
              kPlRevengePlanet = 0x7C7, kPlPlanReason = 0x7C9, kPlRevengeEmpire = 0x7CA, kPlRevengeFlag = 0x816,
              kPlConquer = 0x8B8, kPlMonsterShy = 0x8B9, kPlFastShips = 0x8BC, kPlOrion = 0x1EF, kPlAntares = 0x1F0,
              kPlTechKnown = 0x117, kPlRaceAttack = 0x8A6, kPlReserve = 0x32;
// ship record
constexpr int kShHull = 0x10, kShKind = 0x11, kShOwner = 0x63, kShMode = 0x64, kShTrip = 0x65, kShLeft = 0x6D,
              kShOfficer = 0x74;
// star record
constexpr int kStOrbit = 0x4A, kStDeclined = 0x36, kStVisited = 0x33, kStColonised = 0x38, kStNet = 0x3F;
// colony record
constexpr int kCoOwner = 0, kCoPlanet = 2, kCoOutpost = 6, kCoPopulation = 0xA, kCoFirstPop = 0xC, kCoBuildings = 0x136;
constexpr int kLdLevel = 0x37;
constexpr int kEventAnomaly = 25;  // event slot of the space anomaly (+1 state, +3 star)
constexpr int kPresenceSpare = 4;  // the original's per-star arrays have 76 rows for its 72 star slots

// The low 16 bits as a signed number: the original's word arithmetic.
int s16v(int v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v & 0xFFFF));
}

}  // namespace

// ---- presence and the battle list -------------------------------------------------------------------------------
BattleSearch::BattleSearch(EconomyState& state, int num_stars, int tactical_off, int game_mode, BattleEnv env)
    : s_(state), num_stars_(num_stars), tactical_off_(tactical_off), game_mode_(game_mode), env_(std::move(env)) {}

int BattleSearch::presence_rows() const {
    return s_.stars.count() + kPresenceSpare;
}

bool BattleSearch::human(int p) const {
    return layout_of(s_.players).empire(p) && s_.players.u8(p, kPlControl) == kHuman;
}

bool BattleSearch::anomaly_at(int star) const {
    const int st = s_.events.u8(kEventAnomaly, 1);
    return (st == 2 || st == 4 || st == 6) && star == s16v(s_.events.u16(kEventAnomaly, 3));
}

// Who has what at each star: colonies and ships per empire, the sides that are not empires, and the list of stars
// that may see a battle (not under the anomaly).
void BattleSearch::build_presence() {
    const int rows = presence_rows();
    presence.player.assign(static_cast<std::size_t>(rows), {});
    presence.nonplayer.assign(static_cast<std::size_t>(rows), 0);
    presence.needs.assign(static_cast<std::size_t>(rows), 0);
    // The original indexes one flat array (star x 0x58 + empire x 11 + k with 8 empires); an index outside it is
    // dropped here.
    // With more empires a number that is no empire has no entry: it would fall into that of a real one.
    const EmpireLayout& lay = layout_of(s_.players);
    const long row = static_cast<long>(lay.slots) * kBattlePresenceBytes;
    const bool original = lay.slots == kLayout8.slots;  // not an empire's
    const auto flat = [this, rows, row, &lay, original](int star, int e, int k) -> std::uint8_t* {
        if (!original && !lay.empire(e)) {
            return nullptr;
        }
        const long idx = star * row + e * kBattlePresenceBytes + k;
        if (idx < 0 || idx >= rows * row) {
            return nullptr;
        }
        return &presence.player[static_cast<std::size_t>(idx / row)][static_cast<std::size_t>(idx % row)];
    };
    // Colonies per empire and star.
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        const int owner = s_.colonies.i8(c, kCoOwner);
        if (owner != -1) {
            const int star = s_.planets.u8(s_.colonies.i16(c, kCoPlanet), 2);
            if (auto* b = flat(star, owner, 7)) {
                *b = static_cast<std::uint8_t>(*b + 1);
            }
        }
    }
    if (num_stars_ >= 0 && num_stars_ < rows) {
        presence.nonplayer[static_cast<std::size_t>(num_stars_)] |= 1;
    }
    // Ships in orbit (trip below the star slots, 72 in the original); ships under way that have arrived at a star's
    // marker (500 + star).
    for (int i = 0; i < s_.num_ships; ++i) {
        const int trip = s_.ships.i16(i, kShTrip);
        const int owner = s_.ships.i8(i, kShOwner);
        const int kind = s_.ships.u8(i, kShKind);
        if (trip < s_.stars.count()) {
            if (s_.ships.u8(i, kShMode) != 0 || trip < 0) {
                continue;
            }
            const auto t = static_cast<std::size_t>(trip);
            if (!layout_of(s_.players).special(owner)) {
                if (auto* b = flat(trip, owner, 6)) {
                    *b = 1;
                }
                if (auto* b = flat(trip, owner, kind)) {
                    *b = 1;
                }
                if (kind == 2) {
                    if (auto* b = flat(trip, owner, 5)) {
                        *b = 1;
                    }
                    continue;
                }
                if (kind != 0) {
                    continue;
                }
            } else {
                presence.nonplayer[t] = static_cast<std::uint8_t>(
                    presence.nonplayer[t] | ((1U << (layout_of(s_.players).special_index(owner) & 31)) & 0xFF));
            }
            presence.needs[t] |= layout_of(s_.players).side_bit(owner);
        } else if (kind == 2 && s_.ships.u8(i, kShMode) == 1) {
            const int star = trip - 500;
            if (s_.ships.u8(i, kShLeft) == 1) {
                std::uint8_t* lo = flat(star, owner, 8);
                std::uint8_t* hi = flat(star, owner, 9);
                if (lo != nullptr && hi != nullptr) {
                    const int v = (*lo | *hi << 8) + 1;
                    *lo = static_cast<std::uint8_t>(v);
                    *hi = static_cast<std::uint8_t>(v >> 8);
                }
            } else if (auto* b = flat(star, owner, 10)) {
                *b = 1;
            }
        }
    }
    list_.clear();
    for (int s = 0; s <= num_stars_ + 1 && s < rows; ++s) {
        if (presence.needs[static_cast<std::size_t>(s)] != 0 && !anomaly_at(s)) {
            list_.push_back(static_cast<std::uint8_t>(s));
        }
    }
    OPENMOO2_LOG_TRACE("sim", "battles: ships or colonies at {} stars may fight", list_.size());
}

// ---- targets ------------------------------------------------------------------------------------------------------
// Whether a attacks b: computer empires by their treaty, pacts and personality; all others always.
bool BattleSearch::may_attack(int a, int b) {
    if (a == b) {
        return false;
    }
    if (!layout_of(s_.players).special(a) && !human(a)) {
        const int t = s_.players.u8_of(a, kPlTreaty, b);
        if (t != 0) {
            return t >= 4 && t <= 6;
        }
        if (s_.players.u8_of(a, kPlPeaceWish, b) != 0 || s_.players.u8_of(a, kPlTrade, b) != 0 ||
            s_.players.u8_of(a, kPlResearch, b) != 0) {
            return false;
        }
        const int pers = s_.players.u8(a, kPlPersonality);
        if (pers != 0) {
            return pers == 3 && rnd(10) == 1;
        }
    }
    return true;
}

// What the attacker can go for at the star: enemy colonies, then fleets of empires without a colony there, then the
// other sides.
void BattleSearch::collect_targets(int star, int attacker) {
    target_colonies_.clear();
    if (star < num_stars_) {
        for (int slot = 4; slot >= 0; --slot) {
            const int planet = s_.stars.i16(star, kStOrbit + 2 * slot);
            if (planet < 0) {
                continue;
            }
            const int c = s_.planets.i16(planet, 0);
            if (c >= 0 && may_attack(attacker, s_.colonies.i8(c, kCoOwner))) {
                target_colonies_.push_back(c);
            }
        }
    }
    target_sides_.clear();
    for (int p = s_.num_players - 1; p >= 0; --p) {
        if (p != attacker && presence.at(star, p, 6) != 0 && presence.at(star, p, 7) == 0 && may_attack(attacker, p)) {
            target_sides_.push_back(p);
        }
    }
    const int np = presence.nonplayer.at(static_cast<std::size_t>(star));
    if (np != 0) {
        for (int k = 6; k >= 0; --k) {
            const int other = layout_of(s_.players).special_base + k;
            if (attacker != other && ((np >> k) & 1) != 0) {
                target_sides_.push_back(other);
            }
        }
    }
}

// A random one of the sides that still have to decide at the star, empires before the others.
int BattleSearch::pick_attacker(int star) {
    const EmpireLayout& lay = layout_of(s_.players);
    const std::uint32_t mask = presence.needs.at(static_cast<std::size_t>(star));
    int pick = -1;
    if (mask == 0) {
        return -1;
    }
    int k = 0;
    if (!lay.any_special(mask)) {
        for (int i = 0; i < s_.num_players; ++i) {
            if (((mask >> i) & 1) != 0 && rnd(++k) == 1) {
                pick = i;
            }
        }
    } else {
        for (int i = lay.slots; i < lay.sides(); ++i) {
            if (((mask >> i) & 1) != 0 && rnd(++k) == 1) {
                pick = lay.side_at(i);
            }
        }
    }
    return pick;
}

// The next star and attacker with something to attack; stars without are dropped from the list.
std::pair<int, int> BattleSearch::pick_star_and_attacker() {
    int star = -1;
    int attacker = -1;
    int k = static_cast<int>(list_.size()) - 1;
    while (star == -1 && k >= 0) {
        star = list_[static_cast<std::size_t>(k)];
        do {
            attacker = pick_attacker(star);
            if (attacker == -1) {
                list_[static_cast<std::size_t>(k)] = list_.back();
                list_.pop_back();
                star = -1;
                --k;
            } else {
                auto& needs = presence.needs.at(static_cast<std::size_t>(star));
                needs &= ~layout_of(s_.players).side_bit(attacker);
                collect_targets(star, attacker);
                if (target_sides_.empty() && target_colonies_.empty()) {
                    attacker = -1;
                }
            }
        } while (attacker == -1 && star != -1);
    }
    OPENMOO2_LOG_DEBUG("sim", "battle search: star {}, attacker {}: {} enemy colonies, {} enemy fleets", star, attacker,
                       target_colonies_.size(), target_sides_.size());
    return {star, attacker};
}

// The attacker's and the enemies' strengths at the star per opponent, and the attacker's bombs per planetary shield.
BattleSearch::Strengths BattleSearch::strength_info(int star, int player) {
    const EmpireLayout& lay = layout_of(s_.players);
    Strengths s;
    std::uint32_t hulls = 0;
    const int np = presence.nonplayer.at(static_cast<std::size_t>(star));
    const std::uint32_t needs = presence.needs.at(static_cast<std::size_t>(star));
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        if (s_.ships.u16(i, kShTrip) != (star & 0xFFFF) || s_.ships.u8(i, kShMode) != 0) {
            continue;
        }
        const int owner = s_.ships.i8(i, kShOwner);
        if (owner == player) {
            hulls += 1U << (s_.ships.u8(i, kShHull) & 31);
            for (int c = s_.num_players - 1; c >= 0; --c) {
                if (c != player && (presence.at(star, c, 6) != 0 || presence.at(star, c, 7) != 0)) {
                    s.own[static_cast<std::size_t>(c)] += static_cast<std::uint32_t>(env_.strength(i, c) & 0xFFFF);
                }
            }
            for (int k = 0; k < kSpecialOwners; ++k) {
                const int place = lay.slots + k;
                if (((np >> k) & 1) != 0 && ((needs >> place) & 1) == 0) {
                    s.own[static_cast<std::size_t>(place)] +=
                        static_cast<std::uint32_t>(env_.strength(i, lay.side_at(place)) & 0xFFFF);
                }
            }
            const std::array<int, 4> b = env_.bomb_strengths(i);
            for (std::size_t k = 0; k < 4; ++k) {
                s.bombs[k] += static_cast<std::uint32_t>(b[k] & 0xFFFF);
            }
        } else if (const int place = lay.side_index(owner); place >= 0) {
            s.enemy[static_cast<std::size_t>(place)] += static_cast<std::uint32_t>(env_.strength(i, player) & 0xFFFF);
        }
    }
    // Large fleets count more.
    if (hulls > 150) {
        for (auto& v : s.own) {
            const std::uint32_t old = v;
            v = (old / 150) * hulls;
            if (old > v) {
                v = old;
            }
        }
    }
    return s;
}

// The colony the computer would attack and its worth: only where it is stronger and can break the ground defence.
std::pair<std::uint32_t, int> BattleSearch::best_colony_target(const Strengths& s, int star, int player, int prev) {
    std::uint32_t value = 0, prev_value = 0;
    int best = -1, prev_best = -1;
    for (int k = static_cast<int>(target_colonies_.size()) - 1; k >= 0; --k) {
        const int c = target_colonies_[static_cast<std::size_t>(k)];
        const int shield = s_.colonies.u8(c, 0x14D) != 0   ? 3
                           : s_.colonies.u8(c, 0x14E) != 0 ? 2
                           : s_.colonies.u8(c, 0x152) != 0 ? 1
                                                           : 0;
        const int o = s_.colonies.i8(c, kCoOwner);
        if (!layout_of(s_.players).empire(o)) {
            continue;  // (an owner outside the side arrays: not reachable from the target list)
        }
        std::uint32_t own = s.own[static_cast<std::size_t>(o)];
        std::uint32_t enemy = s.enemy[static_cast<std::size_t>(o)];
        std::uint32_t bombs = s.bombs[static_cast<std::size_t>(shield)];
        const auto base = static_cast<std::uint32_t>(env_.orbital_base(c, player) & 0xFFFF);
        enemy += base;
        auto ground = static_cast<std::uint32_t>(env_.ground_defence(c, player) & 0xFFFF);
        const bool conquer = s_.players.u8(player, kPlConquer) != 0 && s_.players.u8(o, kPlConquer) == 0;
        bool take = false;
        const bool go = own != 0 || bombs != 0 || presence.at(star, player, 5) != 0 || conquer ||
                        s_.colonies.u8(c, kCoOutpost) != 0;
        if (go && enemy < own && bombs > ground) {
            if (presence.at(star, o, 7) >= 2 && bombs == 0 && presence.at(star, player, 5) == 0 && !conquer &&
                base == 0) {
                take = false;
            } else if (s_.colonies.u8(c, kCoPopulation) == 1 &&
                       static_cast<int>(s_.colonies.u32(c, kCoFirstPop) & 0xF) == player) {
                take = presence.at(star, player, 2) != 0 || s_.players.u8(player, kPlPersonality) == 1;
            } else {
                take = true;
            }
        }
        if (!take) {
            continue;
        }
        // Worth times the odds in space (at least 3:1 counts the same) times the odds on the ground.
        const auto w = static_cast<std::uint32_t>(env_.colony_value(c, player));
        std::uint32_t num = own, den = enemy;
        if (den * 3 < num) {
            num = 3;
            den = 1;
        } else if (num == 0) {
            num = 1;
            den = 1;
        }
        if (ground * 3 < bombs) {
            bombs = 3;
            ground = 1;
        } else if (bombs == 0) {
            bombs = 1;
            ground = 1;
        }
        if (den >= 0x10000) {
            num >>= 8;
            den >>= 8;
        }
        if (ground >= 0x10000) {
            ground >>= 8;
            bombs >>= 8;
        }
        // The original cuts both products at 32 bits, so a colony of great worth counts less than a poor one
        // (fix.ai.strong_ships, as in AiFleets::target_score).
        const std::uint64_t whole = std::uint64_t{w} * num / den * bombs / ground;
        const std::uint32_t v = fix_strong_ships
                                    ? static_cast<std::uint32_t>(std::min<std::uint64_t>(whole, 0xFFFFFFFFU))
                                    : (w * num / den * bombs) / ground;
        if (v > value) {
            value = v;
            best = c;
        }
        if (o == prev && v > prev_value) {
            prev_value = v;
            prev_best = c;
        }
    }
    // A colony of the empire it takes revenge on wins over the others.
    if (prev != -1 && prev_best != -1) {
        value = prev_value;
        best = prev_best;
    }
    OPENMOO2_LOG_DEBUG("sim", "battle search: empire {} at star {}: best colony {} worth {}", player, star, best,
                       value);
    return {value, best};
}

// The computer empire's choice: {side, colony, revenge flag}; a fleet only where it is not weaker.
std::array<int, 3> BattleSearch::ai_target(int star, int player) {
    std::array<int, 3> out{-1, -1, 0};  // side, colony, flag
    if (star == num_stars_) {
        out[0] = layout_of(s_.players).code(SpecialOwner::invaders);
        return out;
    }
    if (target_colonies_.empty() && target_sides_.empty()) {
        return out;
    }
    int prev = -1;
    const int rp = s_.players.i16(player, kPlRevengePlanet);
    const int target = rp == -1 ? -1 : s_.planets.i16(rp, 0);
    const bool lost = target == -1 || s_.colonies.i8(target, kCoOwner) != s_.players.i8(player, kPlRevengeEmpire);
    if (rp != -1 && s_.planets.u8(rp, 2) == (star & 0xFFFF) && fix_plan_owner && lost) {
        OPENMOO2_LOG_DEBUG("sim", "battle search: empire {} drops its plan at star {}, planet {} has changed hands",
                           player, star, rp);
        s_.players.w16(player, kPlRevengePlanet, 0xFFFF);  // the fleet chooses as any other
    } else if (rp != -1 && s_.planets.u8(rp, 2) == (star & 0xFFFF)) {
        s_.players.w16(player, kPlRevengePlanet, 0xFFFF);
        prev = s_.players.i8(player, kPlRevengeEmpire);
        s_.players.w8(player, kPlRevengeFlag, 0);
        s_.players.w8(player, kPlRevengeEmpire, 0xFF);
    }
    const Strengths s = strength_info(star, player);
    const auto [colony_value, colony] = best_colony_target(s, star, player, prev);
    std::uint32_t best = 0;
    int best_side = -1;
    if (prev == -1 || colony == -1) {
        for (int k = static_cast<int>(target_sides_.size()) - 1; k >= 0; --k) {
            const int d = target_sides_[static_cast<std::size_t>(k)];
            const auto place = static_cast<std::size_t>(layout_of(s_.players).side_index(d));
            std::uint32_t own = s.own[place];
            std::uint32_t enemy = s.enemy[place];
            if (enemy > own) {
                continue;
            }
            bool go = false;
            if (enemy < own) {
                go = true;
            } else {
                const int pers = s_.players.u8(player, kPlPersonality);
                if ((s_.stars.mask_has(star, kStColonised, player) &&
                     ((s_.stars.star_mask_of(star, player) >> d) & 1) != 0) ||
                    d == prev || pers <= 1) {
                    go = true;
                } else if (pers <= 3) {
                    go = (rnd(2) - 1) != 0;
                }
            }
            if (!go) {
                continue;
            }
            if (enemy * 3 < own) {
                own = 3;
                enemy = 1;
            } else if (own == 0) {
                enemy = 1;
            }
            const std::uint32_t v = d == prev ? 0xFFFFFFFFU : (own << 4) / enemy;
            if (v > best) {
                best = v;
                best_side = d;
            }
        }
    }
    if (colony_value < best) {
        out[0] = best_side;
        if (best_side == prev) {
            out[2] = 1;
        }
    } else if (colony_value > 0) {
        out[1] = colony;
        if (s_.colonies.i8(colony, kCoOwner) == prev) {
            out[2] = 1;
        }
    }
    OPENMOO2_LOG_DEBUG(
        "sim", "battle search: computer empire {} at star {}: side {} (worth {}), colony {} (worth {}), revenge {}",
        player, star, out[0], best, out[1], colony_value, out[2]);
    return out;
}

// The choice of a monster or the invaders: a random colony, else a random fleet; empires that monsters shy away from
// only when there is no other.
std::pair<int, int> BattleSearch::npc_target(int star, int side) {
    const EmpireLayout& lay = layout_of(s_.players);
    if (lay.is(SpecialOwner::monster_4, side)) {
        return {-1, -1};
    }
    if (star == num_stars_) {
        return {lay.code(SpecialOwner::invaders), -1};
    }
    if (!target_colonies_.empty()) {
        int shy = -1, free = -1;
        int n_shy = 0, n_free = 0;
        for (int k = static_cast<int>(target_colonies_.size()) - 1; k >= 0; --k) {
            const int c = target_colonies_[static_cast<std::size_t>(k)];
            if (s_.players.u8(s_.colonies.i8(c, kCoOwner), kPlMonsterShy) != 0) {
                if (rnd(++n_shy) == 1) {
                    shy = c;
                }
            } else if (rnd(++n_free) == 1) {
                free = c;
            }
        }
        return {-1, free != -1 ? free : shy};
    }
    if (!target_sides_.empty()) {
        int shy = -1, free = -1;
        int n_shy = 0, n_free = 0;
        for (int k = static_cast<int>(target_sides_.size()) - 1; k >= 0; --k) {
            const int d = target_sides_[static_cast<std::size_t>(k)];
            if (lay.special(d) || s_.players.u8(d, kPlMonsterShy) != 0) {
                if (rnd(++n_shy) == 1) {
                    shy = d;
                }
            } else if (rnd(++n_free) == 1) {
                free = d;
            }
        }
        return {free != -1 ? free : shy, -1};
    }
    return {-1, -1};
}

// ---- one battle ----------------------------------------------------------------------------------------------------
// The ships of both sides in orbit at the star.
void BattleSearch::collect_ships(int star, int attacker, int defender, std::vector<int>& fa,
                                 std::vector<int>& fd) const {
    fa.clear();
    fd.clear();
    for (int i = 0; i < s_.num_ships; ++i) {
        if (s_.ships.u16(i, kShTrip) != (star & 0xFFFF) || s_.ships.u8(i, kShMode) != 0) {
            continue;
        }
        const int owner = s_.ships.i8(i, kShOwner);
        if (owner == attacker) {
            fa.push_back(i);
        } else if (owner == defender) {
            fd.push_back(i);
        }
    }
    std::reverse(fd.begin(), fd.end());  // the original fills the defenders from the end of its buffer
}

// A computer empire may retreat in a tactical battle only if it has another colony to go to.
bool BattleSearch::ai_can_retreat(int p, int colony) const {
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.i8(c, kCoOwner) == p && c != colony) {
            return true;
        }
    }
    return false;
}

// Fights one battle: auto-resolve, or tactical if a human takes part and tactical combat is on. -1, 0 or 1 = the
// winner (1 the attacker).
int BattleSearch::dispatch(int attacker, std::vector<int>& fa, int defender, std::vector<int>& fd, int star, int colony,
                           int flag) {
    const EmpireLayout& lay = layout_of(s_.players);
    if ((fa.empty() || (fd.empty() && colony == -1)) && star != num_stars_) {
        return 0;
    }
    if (interesting != nullptr) {
        if (!lay.special(attacker)) {
            (*interesting)[static_cast<std::size_t>(attacker)] = 1;
        }
        if (lay.empire(defender)) {
            (*interesting)[static_cast<std::size_t>(defender)] = 1;
        }
    }
    BattleFight f;
    f.attacker = attacker;
    f.defender = defender;
    f.star = star;
    f.colony = colony;
    f.fa = fa;
    f.fd = fd;
    ++battles;
    env_.begins(f);
    if (game_mode_ < 2 && human(defender)) {
        if (flag != 0) {
            speech(attacker, defender);
        }
        env_.attacked(attacker, defender, colony, star);
    }
    int res = 0;
    if (tactical_off_ != 0 || (!human(attacker) && !human(defender)) ||
        (env_.force_strategic && env_.force_strategic(f))) {
        res = s16v(env_.strategic(f));
        env_.fought(f);
        if (human(attacker) || human(defender)) {
            env_.auto_battle_done(f, res);
        }
    } else {
        f.ai_retreat = 1;
        if (lay.special(attacker) || lay.special(defender)) {
            f.ai_retreat = 0;
        } else if (human(attacker)) {
            if (!human(defender)) {
                f.ai_retreat = ai_can_retreat(defender, colony) ? 1 : 0;
            }
        } else {
            f.ai_retreat = ai_can_retreat(attacker, -1) ? 1 : 0;
        }
        const auto refuge = [&](int side, int fought_for) {
            return lay.empire(side) && ai_can_retreat(side, fought_for) &&
                   (star >= num_stars_ || !flux_takes(side) || keeps_colony(star, side, fought_for));
        };
        f.refuge = {refuge(attacker, -1), refuge(defender, colony)};
        res = s16v(env_.tactical(f));
        env_.fought(f);
        fa = f.fa;
        fd = f.fd;
    }
    OPENMOO2_LOG_INFO("sim", "battle at star {}: side {} ({} ships) against side {} ({} ships), colony {}: result {}",
                      star, attacker, fa.size(), defender, fd.size(), colony, res);
    return res < 0 ? -1 : (res > 0 ? 1 : 0);
}

// 0x1AFA0: the leader of a computer empire that attacks as it had planned speaks to the human. Only his reason is said;
// the war was declared when the fleet was one turn away. The scene draws its tune and its wording.
void BattleSearch::speech(int attacker, int defender) {
    if (!layout_of(s_.players).empire(attacker) || s_.players.u8(attacker, kPlEliminated) == 1) {
        return;
    }
    const int message = s_.players.u8(attacker, kPlPlanReason);
    const int wordings = std::clamp(env_.speech(attacker, defender, message), 0, 255);
    (void)draw_message_scene(s_.rng, static_cast<std::uint8_t>(wordings));
    OPENMOO2_LOG_INFO("sim", "empire {} tells empire {} why it attacks: message {:#x}, {} wordings", attacker, defender,
                      message, wordings);
}

// The side's "has warships here" mark again, from its ship kinds.
void BattleSearch::reset_presence(int star, int side) {
    presence.at(star, side, 0) = 0;
    presence.at(star, side, 6) = 0;
    for (int k = 4; k >= 0; --k) {
        if (presence.at(star, side, k) != 0) {
            presence.at(star, side, 6) = 1;
        }
    }
}

bool BattleSearch::keeps_colony(int star, int side, int colony) {
    const int here = presence.at(star, side, 7);
    return (colony == -1 && here != 0) || here >= 2;
}

bool BattleSearch::flux_takes(int side) const {
    return !layout_of(s_.players).special(side) && s_.players.u8(side, kPlFastShips) == 0 && env_.flux_running();
}

// The losing side's ships: they stay with a colony, are lost in a hyperspace flux, or withdraw.
void BattleSearch::determine_retreat(int star, int side, int colony) {
    const auto here = [this, star, side](int i) {
        return s_.ships.i8(i, kShOwner) == side && s_.ships.u16(i, kShTrip) == (star & 0xFFFF) &&
               s_.ships.u8(i, kShMode) == 0;
    };
    if (keeps_colony(star, side, colony)) {
        // the side keeps a colony here: its ships stay
        for (int i = s_.num_ships - 1; i >= 0; --i) {
            if (here(i)) {
                return;
            }
        }
        presence.at(star, side, 6) = 0;
        return;
    }
    if (flux_takes(side)) {
        // the hyperspace flux: the ships that would withdraw are lost with their officers
        for (int i = s_.num_ships - 1; i >= 0; --i) {
            if (!here(i) || ship_held(s_.ships, i)) {
                continue;
            }
            const int lid = s_.ships.i16(i, kShOfficer);
            if (lid != -1) {
                if (s_.leaders.i8(lid, kLdLevel) > 0) {
                    env_.officer_pool(lid);
                } else {
                    env_.officer_remove(lid);
                }
            }
            env_.remove_ship(i);
        }
        presence.at(star, side, 6) = 0;
        OPENMOO2_LOG_DEBUG("sim", "battle at star {}: hyperspace flux, the ships of side {} are lost", star, side);
        return;
    }
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        if (here(i) && !ship_held(s_.ships, i)) {
            s_.ships.w8(i, kShMode, 9);  // withdraws (the retreat pass moves it)
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "battle at star {}: the ships of side {} withdraw", star, side);
    presence.at(star, side, 6) = 0;
}

// A beaten side without warships loses its other ships there.
void BattleSearch::kill_noncombat(const std::vector<int>& fleet) {
    if (fleet.empty()) {
        return;
    }
    const int owner = s_.ships.i8(fleet.front(), kShOwner);
    if (game_mode_ < 2 && human(owner)) {
        env_.noncombat_lost(owner);
    }
    for (auto it = fleet.rbegin(); it != fleet.rend(); ++it) {
        env_.remove_ship(*it);
    }
    OPENMOO2_LOG_DEBUG("sim", "battle at star {}: {} ships of empire {} without weapons are lost", current_,
                       fleet.size(), owner);
    presence.at(current_, owner, 6) = 0;
}

// A side with nothing left at the star takes no further part.
void BattleSearch::update_needs(int star, int a, int b) {
    auto& needs = presence.needs.at(static_cast<std::size_t>(star));
    const int np = presence.nonplayer.at(static_cast<std::size_t>(star));
    for (const int x : {a, b}) {
        // A monster side is tested with a shift by its side number (not side - 8), so its bit always goes.
        const bool stays =
            layout_of(s_.players).special(x) ? ((np >> (x & 31)) & 1) != 0 : presence.at(star, x, 6) != 0;
        if (!stays) {
            needs &= ~layout_of(s_.players).side_bit(x);
        }
    }
}

bool guardian_holds_out(const EconomyState& tables, int attacker, int star) {
    if (!layout_of(tables.players).is(SpecialOwner::guardian, attacker)) {
        return false;
    }
    constexpr int kOwner = 0x63, kMode = 0x64, kAt = 0x65;  // mode 0: at the star `kAt`
    for (int i = 0; i < tables.ships.count(); ++i) {
        if (tables.ships.u8(i, kOwner) == attacker && tables.ships.u8(i, kMode) == 0 &&
            tables.ships.u16(i, kAt) == star) {
            return true;
        }
    }
    return false;
}

// The original asks only for the battle's result: when the rounds run out the guardian counts as beaten, although it is
// still there, and turns into the prize undamaged (#2111).
void BattleSearch::guardian_beaten(int star, int guardian, int empire) {
    if (fix_guardian_must_fall) {
        std::vector<int> left, others;
        collect_ships(star, guardian, empire, left, others);
        if (!left.empty()) {
            OPENMOO2_LOG_DEBUG("sim", "battle at star {}: the rounds are over and the guardian stands, no prize for {}",
                               star, empire);
            return;
        }
    }
    s_.players.w8(empire, kPlOrion, 1);
    env_.orion_leader(empire);
}

// One attack on a side or a planet's colony, and everything that follows from its result.
int BattleSearch::one_battle(int star, int attacker, int side, int planet, int flag) {
    const EmpireLayout& lay = layout_of(s_.players);
    int colony = planet != -1 ? s_.planets.i16(planet, 0) : -1;
    const int defender = side != -1 ? side : s_.colonies.i8(colony, kCoOwner);
    if (!lay.special(attacker) && !lay.special(defender)) {
        s_.players.w8_of(attacker, kPlNoWar, defender, 0);
    }
    current_ = star;
    std::vector<int> fa, fd;
    collect_ships(star, attacker, defender, fa, fd);
    int r = dispatch(attacker, fa, defender, fd, star, colony, flag);
    if (fix_guardian_must_fall && r == 0 && lay.is(SpecialOwner::guardian, defender)) {
        // A battle worked out at once in which the guardian falls in the very last round counts as undecided in the
        // original; by hand the attacker has won it (#2111).
        std::vector<int> own, left;
        collect_ships(star, attacker, defender, own, left);
        r = !own.empty() && left.empty() ? 1 : 0;
    }
    if (planet != -1) {
        const int before = colony;
        colony = s_.planets.i16(planet, 0);  // read again, as the original: the battle may have destroyed the colony
        // The original goes on counting it, so the side's ships stay as if it had a colony here.
        if (fix_lost_colony_retreat && before != -1 && colony == -1 && !lay.special(defender) &&
            presence.at(star, defender, 7) > 0) {
            --presence.at(star, defender, 7);
            OPENMOO2_LOG_DEBUG("sim", "battle at star {}: side {} has lost colony {}, {} left there", star, defender,
                               before, presence.at(star, defender, 7));
        }
    }
    auto& np = presence.nonplayer.at(static_cast<std::size_t>(star));
    const auto clear_side = [&np, &lay](int s) {
        np = static_cast<std::uint8_t>(np & ~((1U << (lay.special_index(s) & 31)) & 0xFF));
    };
    // The defender lost: its ships withdraw or are lost.
    if (r >= 0) {
        if (!lay.special(defender)) {
            if (presence.at(star, defender, 0) == 0 && colony == -1) {
                kill_noncombat(fd);
            } else {
                determine_retreat(star, defender, colony);
            }
        } else {
            clear_side(defender);
        }
    }
    // The attacker lost or nobody won.
    if (r <= 0) {
        if (!lay.special(attacker)) {
            determine_retreat(star, attacker, -1);
        } else {
            clear_side(attacker);
        }
        // Winning against or as the guardian (side 9) and winning at the extra star set the story marks.
        if (lay.is(SpecialOwner::guardian, attacker)) {
            guardian_beaten(star, attacker, defender);
        }
        if (r < 0) {
            collect_ships(star, attacker, defender, fa, fd);
            if (fd.empty()) {
                if (lay.special(defender)) {
                    clear_side(defender);
                } else {
                    reset_presence(star, defender);
                }
            }
        }
    } else {
        if (lay.is(SpecialOwner::guardian, defender)) {
            guardian_beaten(star, defender, attacker);
        }
        if (star == num_stars_) {
            s_.players.w8(attacker, kPlAntares, 1);
            std::fill(presence.needs.begin(), presence.needs.begin() + s_.stars.count(), std::uint32_t{0});
        } else {
            collect_ships(star, attacker, defender, fa, fd);
            if (fa.empty()) {
                if (lay.special(attacker)) {
                    clear_side(attacker);
                } else {
                    reset_presence(star, attacker);
                }
            }
            // A held transport does not land: it would be used up.
            const auto held =
                std::erase_if(fa, [this](int i) { return s_.ships.u8(i, kShKind) == 2 && ship_held(s_.ships, i); });
            if ((held == 0 || !fa.empty()) && colony != -1 && s_.colonies.i8(colony, kCoOwner) != -1) {
                env_.colony_beaten(fa, colony, presence, star);
            }
        }
    }
    return r;
}

// Whether one of the paying monsters at the star came by itself: a raid of the story (#2928) asks for nothing.
bool BattleSearch::takes_money(int star) const {
    const int payee = layout_of(s_.players).code(kPayingMonster);
    for (int i = 0; i < s_.num_ships; ++i) {
        if (s_.ships.i8(i, kShOwner) == payee && s_.ships.u16(i, kShTrip) == (star & 0xFFFF) &&
            !ship_raids(s_.ships, i)) {
            return true;
        }
    }
    return false;
}

// 0xE9CD3: one monster leaves (the lowest slot when several came together); the others stay and do not attack in this
// turn, because the side's mark at the star goes.
void BattleSearch::pay_monster(int player, int from, int to) {
    const int payee = layout_of(s_.players).code(kPayingMonster);
    int ship = -1;
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        if (s_.ships.i8(i, kShOwner) == payee && s_.ships.u16(i, kShTrip) == (from & 0xFFFF) &&
            !ship_raids(s_.ships, i)) {
            ship = i;
        }
    }
    if (ship != -1) {
        env_.send_ship(ship, to);
    }
    s_.players.w32(player, kPlReserve, s_.players.u32(player, kPlReserve) - static_cast<std::uint32_t>(kMonsterDemand));
    auto& np = presence.nonplayer.at(static_cast<std::size_t>(from));
    np = static_cast<std::uint8_t>(np & ~(1U << layout_of(s_.players).special_index(payee)));
    OPENMOO2_LOG_DEBUG("sim", "empire {} pays the monster at star {} to leave for star {}", player, from, to);
}

// ---- the step -------------------------------------------------------------------------------------------------------
// Step 25 of the turn: until no star is left, pick an attacker, let it choose, fight.
void BattleSearch::run() {
    build_presence();
    const int n = static_cast<int>(list_.size());
    for (int i = 0; i < n; ++i) {  // the byte shuffle (0xFE9B5)
        const int j = s16v(rnd(n - i) + i - 1);
        std::swap(list_[static_cast<std::size_t>(i)], list_[static_cast<std::size_t>(j)]);
    }
    if (game_mode_ >= 2) {
        return;  // network games fight in the client loop (not ported)
    }
    while (!list_.empty()) {
        const auto [star, attacker] = pick_star_and_attacker();
        if (star == -1) {
            continue;
        }
        int side = -1, colony = -1, flag = 0;
        // The choice: the human is asked once per star and turn, the computer decides.
        if (!layout_of(s_.players).special(attacker)) {
            if (human(attacker)) {
                if (!s_.stars.mask_has(star, kStDeclined, attacker)) {
                    if (star == num_stars_) {
                        side = layout_of(s_.players).code(SpecialOwner::invaders);  // the extra star needs no question
                        if (attacker_in_front && current_player != nullptr) {
                            *current_player = attacker;
                        }
                    } else if (!target_colonies_.empty() || !target_sides_.empty()) {
                        if (interesting != nullptr) {
                            (*interesting)[static_cast<std::size_t>(attacker)] = 1;
                        }
                        s_.stars.add_to_mask(star, kStVisited, 1 << attacker);
                        if (current_player != nullptr) {
                            *current_player = attacker;
                        }
                        std::tie(side, colony) = env_.human_target(star, attacker);
                        OPENMOO2_LOG_DEBUG("sim", "battle search: empire {} at star {} chooses side {}, colony {}",
                                           attacker, star, side, colony);
                    }
                    if (side == -1 && colony == -1) {
                        s_.stars.add_to_mask(star, kStDeclined, 1 << attacker);
                    }
                }
            } else {
                const auto t = ai_target(star, attacker);
                side = t[0];
                colony = t[1];
                flag = t[2];
            }
        } else {
            std::tie(side, colony) = npc_target(star, attacker);
            OPENMOO2_LOG_DEBUG("sim", "battle search: side {} at star {} picks side {}, colony {}", attacker, star,
                               side, colony);
        }
        int defender = side;
        if (colony != -1) {
            defender = s_.colonies.i8(colony, kCoOwner);
            s_.players.w8(defender, kPlLastAttacker, attacker);
        }
        // A monster that can be paid to leave.
        if (layout_of(s_.players).is(kPayingMonster, attacker) && colony != -1 && human(defender) &&
            takes_money(star)) {
            const int answer = env_.monster_popup(defender, star);
            // The dialog only offers what can be paid and another star.
            if (answer >= 0 && answer < num_stars_ && answer != star &&
                static_cast<std::int32_t>(s_.players.u32(defender, kPlReserve)) >= kMonsterDemand) {
                pay_monster(defender, star, answer);
                defender = -1;
            }
        }
        if (defender != -1) {
            s_.stars.set_mask(star, kStDeclined, 0);
            one_battle(star, attacker, side, colony != -1 ? s_.colonies.i16(colony, kCoPlanet) : -1, flag);
            update_needs(star, attacker, defender);
        }
    }
}

// Empires without a colony (outposts do not count) are eliminated.
void BattleSearch::eliminated_players() {
    PerEmpire<bool> alive{};
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        const int o = s_.colonies.i8(c, kCoOwner);
        if (layout_of(s_.players).empire(o) && s_.colonies.u8(c, kCoOutpost) == 0) {
            alive[static_cast<std::size_t>(o)] = true;
        }
    }
    for (int p = s_.num_players - 1; p >= 0; --p) {
        if (s_.players.u8(p, kPlEliminated) == 0) {
            if (!alive[static_cast<std::size_t>(p)]) {
                env_.eliminate(p);
            }
            s_.players.w8(p, kPlLastAttacker, 0xFF);
        }
    }
}

// What an empire knows best of each kind (fixed values for the sides 8..14).
// ---- tech lookups ---------------------------------------------------------------------------------------------------
bool TechLookups::known(int p, int tech) const {
    return pl_.u8(p, kPlTechKnown + tech) == 3;
}

int TechLookups::best_weapon(int p, int kind_a, int kind_b, int fallback) const {
    int best = fallback;
    int top = 0;
    for (int k = 0; k < 40; ++k) {
        const auto& w = d_.weapon[static_cast<std::size_t>(k)];
        const int kind = static_cast<int>(w[1]);
        if (known(p, static_cast<int>(w[0])) && (kind == kind_a || kind == kind_b) &&
            top < s16v(static_cast<int>(w[5]))) {
            best = k;
            top = s16v(static_cast<int>(w[5]));
        }
    }
    return best;
}

// The strongest missile or torpedo, beam, bomb; shield, drive, computer, armour by level.
int TechLookups::missile(int p) const {
    if (!layout_of(pl_).special(p)) {
        return best_weapon(p, 1, 2, 14);
    }
    switch (layout_of(pl_).special_kind(p)) {
        case SpecialOwner::guardian:
            return 0x14;
        case SpecialOwner::monster_3:
            return 0x28;
        case SpecialOwner::invaders:
        case SpecialOwner::monster_1:
        case SpecialOwner::monster_2:
        case SpecialOwner::monster_4:
        case SpecialOwner::monster_5:
            return 0x11;
        default:
            return 14;
    }
}

int TechLookups::beam(int p) const {
    if (!layout_of(pl_).special(p)) {
        return best_weapon(p, 0, 0, 3);
    }
    switch (layout_of(pl_).special_kind(p)) {
        case SpecialOwner::invaders:
            return 0xB;
        case SpecialOwner::guardian:
            return 4;
        case SpecialOwner::monster_1:
        case SpecialOwner::monster_4:
            return 1;
        case SpecialOwner::monster_2:
            return 0x2A;
        case SpecialOwner::monster_3:
            return 9;
        case SpecialOwner::monster_5:
            return 0x2B;
        default:
            return 3;
    }
}

int TechLookups::bomb(int p) const {
    return !layout_of(pl_).special(p) ? best_weapon(p, 3, 3, 0x15) : 0x18;
}

int TechLookups::shield(int p) const {
    const EmpireLayout& lay = layout_of(pl_);
    if (!layout_of(pl_).special(p)) {
        int best = 0;
        for (int k = 1; k < 6; ++k) {
            if (known(p, static_cast<int>(d_.shield[static_cast<std::size_t>(k)][0]))) {
                best = k;
            }
        }
        return best;
    }
    return lay.is(SpecialOwner::invaders, p) ? 7 : lay.is(SpecialOwner::guardian, p) ? 3 : 0;
}

int TechLookups::drive(int p) const {
    if (!layout_of(pl_).special(p)) {
        int best = 0;
        for (int k = 1; k < 7; ++k) {
            if (known(p, static_cast<int>(d_.drive[static_cast<std::size_t>(k)][0]))) {
                best = k;
            }
        }
        return best;
    }
    switch (layout_of(pl_).special_kind(p)) {
        case SpecialOwner::invaders:
        case SpecialOwner::monster_3:
        case SpecialOwner::monster_4:
            return 6;
        case SpecialOwner::guardian:
        case SpecialOwner::monster_2:
            return 4;
        case SpecialOwner::monster_1:
        case SpecialOwner::monster_5:
            return 2;
        default:
            return 0;
    }
}

int TechLookups::computer(int p) const {
    if (!layout_of(pl_).special(p)) {
        int best = 0;
        for (int k = 1; k < 6; ++k) {
            if (known(p, static_cast<int>(d_.computer[static_cast<std::size_t>(k)][0]))) {
                best = k;
            }
        }
        return best;
    }
    return 5;
}

int TechLookups::armour(int p) const {
    if (!layout_of(pl_).special(p)) {
        int best = 1;
        for (int k = 2; k < 7; ++k) {
            if (known(p, static_cast<int>(d_.armour[static_cast<std::size_t>(k)][0]))) {
                best = k;
            }
        }
        return best;
    }
    return !layout_of(pl_).from_monsters(p) ? 6 : (layout_of(pl_).monster(p) ? 0 : 1);
}

// Beam attack of the empire's computer plus the race bonus.
int TechLookups::attack(int p) const {
    int v = static_cast<int>(c_.computer_attack.at(static_cast<std::size_t>(computer(p))));
    if (!layout_of(pl_).special(p)) {
        v += pl_.i8(p, kPlRaceAttack);
    }
    return s16v(v);
}

// The best special weapon or fighter the hull can carry.
int TechLookups::hull_special(int p, int hull) const {
    const EmpireLayout& lay = layout_of(pl_);
    if (lay.special(p)) {
        return lay.is(SpecialOwner::invaders, p)    ? 0x25
               : lay.is(SpecialOwner::monster_1, p) ? 0x2D
               : lay.is(SpecialOwner::monster_4, p) ? 0x2C
                                                    : 0;
    }
    int best = 0;
    int rank = 0;
    for (int k = 0; k < 40; ++k) {
        if ((k == 0x25 && hull <= 3) || (k == 0x26 && hull <= 4)) {
            continue;
        }
        const auto& w = d_.weapon[static_cast<std::size_t>(k)];
        const int kind = static_cast<int>(w[1]);
        if (known(p, static_cast<int>(w[0])) && (kind == 4 || kind == 5) && rank < static_cast<int>(w[4])) {
            best = k;
            rank = static_cast<int>(w[4]);
        }
    }
    return best;
}

// ---- the auto-resolve battle on the campaign tables ---------------------------------------------------------------
namespace {

// The auto-resolve routines on the campaign tables of `st`: the tables move into a CombatState while `body(combat,
// state)` runs and back afterwards; the campaign routines the combat calls get them lent back.
template <class Fn>
int with_campaign_combat(EconomyState& st, int num_stars, int tactical_off, const CombatRules& combat,
                         const DesignRules& design, const CampaignCombatEnv& env, Fn body) {
    std::array<int, kLeaderSlotCount> levels{};
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        levels[static_cast<std::size_t>(l)] = env.officer_level(l);
    }
    CombatState cs(1, 1, kPlayerSlotCount, kLeaderSlotCount);
    cs.q = RecordTable(kAutoShipRecord, st.ships.count());
    cs.ship_tab = RecordTable(kShipRecord, st.ships.count());
    cs.colony_tab = RecordTable(kColonyRecord, st.colonies.count());
    const auto swap_tables = [&st, &cs] {
        std::swap(st.ships, cs.ship_tab);
        std::swap(st.colonies, cs.colony_tab);
        std::swap(st.players, cs.players);
        std::swap(st.leaders, cs.leaders);
        std::swap(st.rng, cs.rng);
    };
    swap_tables();
    // The campaign routines the battle calls work on the state's tables: lend them back for the call.
    const auto lend = [&swap_tables](const auto& fn) {
        swap_tables();
        fn();
        swap_tables();
    };
    cs.num_stars = num_stars;
    cs.ship_damage_mode = tactical_off;
    cs.ground_level = st.difficulty;
    cs.reset_ordnance();
    Combat c(cs, combat);
    const TechLookups tech(cs.players, design, combat);
    c.hooks.officer_level = [&levels](int l) {
        return l >= 0 && l < kLeaderSlotCount ? levels[static_cast<std::size_t>(l)] : 0;
    };
    c.hooks.best_drive = [&tech](int p) { return tech.drive(p); };
    c.hooks.best_computer = [&tech](int p) { return tech.computer(p); };
    c.hooks.best_armour = [&tech](int p) { return tech.armour(p); };
    c.hooks.best_missile = [&tech](int p) { return tech.missile(p); };
    c.hooks.best_beam = [&tech](int p) { return tech.beam(p); };
    c.hooks.best_bomb = [&tech](int p) { return tech.bomb(p); };
    c.hooks.best_shield = [&tech](int p) { return tech.shield(p); };
    c.hooks.best_beam_attack = [&tech](int p) { return tech.attack(p); };
    c.hooks.hull_special = [&tech](int p, int hull) { return tech.hull_special(p, hull); };
    c.hooks.ship_prepare = [&lend, &env](int ship) { lend([&] { env.refresh_ship(ship); }); };
    // The removal routine (0x145EA, with the colony recalculation: env.building_lost on the campaign tables) keeps
    // the caller's ECX, which holds 40 at every call of the battle.
    c.hooks.remove_building = [&cs, &env, &lend](int colony, int kind) {
        cs.colony_tab.w8(colony, kCoBuildings + kind, 0);
        lend([&] { env.building_lost(colony, kind); });
        return 40;
    };
    StrategicHooks& h = c.strategic;
    h.kill_ship = [&lend, &env](int ship) { lend([&] { env.remove_ship(ship); }); };
    h.bonuses = [&c](const std::vector<int>& fleet, int n, int) {
        std::array<int, 5> best{};  // helm, second pair, engineering, weapons, lore
        c.leader_combat_bonuses(fleet, n, best);
        return std::array<int, 5>{best[0], best[1], best[3], best[4], best[2]};
    };
    h.load = [&c, &env](SideKind kind, const std::vector<int>& fleet, int n, const std::array<int, 5>& bon) {
        if (kind == SideKind::antaran_home) {
            c.q_load_home(env.home_ships());
        } else {
            c.q_load_side(fleet, n, bon[0], bon[1], bon[2]);
        }
    };
    h.has_artemis = [&st](int player, int star) { return st.stars.mask_has(star, kStNet, player) ? 1 : 0; };
    h.apply_artemis = [&c, &cs, &env](int) {
        const int ships = cs.attacker_count;
        const bool all = c.q_minefield();
        env.minefield(ships - cs.attacker_count, ships);
        return all ? 1 : 0;
    };
    h.ship_structure = [&cs, &env, &lend](int ship, int pct) {
        const int owner = cs.ship_tab.i8(ship, kShOwner);
        const EmpireLayout& lay = layout_of(cs.players);
        if (!lay.from_monsters(owner)) {
            int v = 0;  // the design helper reads the campaign tables: lent back for the call
            lend([&] { v = env.design_structure(ship); });
            return v;
        }
        static constexpr std::array<std::array<int, 2>, 5> kMonster = {
            {{400, 750}, {500, 2500}, {500, 2500}, {300, 1000}, {500, 1500}}};
        if (lay.monster(owner)) {
            return kMonster[static_cast<std::size_t>(lay.monster_kind(owner))][cs.ship_tab.u8(ship, 0x13) != 0 ? 1 : 0];
        }
        return pct;  // the caller's register
    };
    h.officer_pool = [&lend, &env](int l) { lend([&] { env.officer_pool(l); }); };
    h.officer_kill = [&lend, &env](int l) { lend([&] { env.officer_remove(l); }); };
    h.relations = [&lend, &env](int amount, int a, int b, int kind, int star, int flag) {
        lend([&] { env.relations(amount, a, b, kind, star, flag); });
    };
    h.monster = [&lend, &env](int side, int x, int other) { lend([&] { env.monster(side, x, other); }); };
    h.message = [&env](int a, int b, int star, int flags, int result) { env.message(a, b, star, flags, result); };
    h.summary = [&env](const CombatSummary& s) { env.summary(s); };
    h.destroy_colony = [&lend, &env](int colony) { lend([&] { env.destroy_colony(colony); }); };
    h.kill_antaran_defence = [&env](int hull) { env.antaran(hull, true); };
    h.kill_antaran_offence = [&env](int hull) { env.antaran(hull, false); };
    const int r = body(c, cs);
    swap_tables();
    return r;
}

}  // namespace

int campaign_strategic_combat(EconomyState& st, const BattleFight& f, int num_stars, int tactical_off,
                              const CombatRules& combat, const DesignRules& design, const CampaignCombatEnv& env,
                              int* rounds) {
    OPENMOO2_LOG_TRACE("sim", "auto-resolve at star {}: side {} ({} ships) against {} ({} ships), colony {}", f.star,
                       f.attacker, f.fa.size(), f.defender, f.fd.size(), f.colony);
    return with_campaign_combat(
        st, num_stars, tactical_off, combat, design, env, [&f, rounds](Combat& c, CombatState& cs) {
            const int result = c.strategic_combat(f.fa, static_cast<int>(f.fa.size()), f.fd,
                                                  static_cast<int>(f.fd.size()), f.star, f.colony, 0, 0);
            if (rounds != nullptr) {
                *rounds = cs.turn;
            }
            return result;
        });
}

// The planet damage a fleet would do in three volleys, in hits of 40.
int campaign_bombardment(EconomyState& st, const std::vector<int>& fleet, int n, int colony, int num_stars,
                         int tactical_off, const CombatRules& combat, const DesignRules& design,
                         const CampaignCombatEnv& env) {
    return with_campaign_combat(st, num_stars, tactical_off, combat, design, env,
                                [&fleet, n, colony](Combat& c, CombatState& cs) {
                                    cs.colony_slot = colony;
                                    cs.attacker_player = fleet.empty() ? 0 : cs.ship_tab.i8(fleet.front(), kShOwner);
                                    cs.defender_count = 0;
                                    cs.count = 1;
                                    cs.attacker_count = n;
                                    cs.defender_player = cs.colony_tab.i8(colony, kCoOwner);
                                    cs.colony_flags = 0;
                                    c.q_load_side(fleet, n, 0, 0, 0);
                                    c.q_load_side(fleet, 0, 0, 0, 0);
                                    // Three volleys of every record against the planet (the colony's own bases
                                    // included), unless the planet's damage passes 30000 (which the capped damage never
                                    // does).
                                    for (int round = 0; round < 3; ++round) {
                                        for (int i = 1; i < s16v(cs.count); ++i) {
                                            (void)c.q_missiles(i, 0);
                                            (void)c.q_beams(i, 0);
                                            c.q_bombs(i);
                                            // Stop as if done: the damage is capped.
                                            if (cs.q.i16(0, qf::damage) > 30000) {
                                                round = 6;
                                                break;
                                            }
                                        }
                                    }
                                    OPENMOO2_LOG_DEBUG("sim", "bombardment of colony {} by {} ships: planet damage {}",
                                                       colony, n, cs.q.i16(0, qf::damage));
                                    return cs.q.i16(0, qf::damage) / 40;
                                });
}

}  // namespace openmoo2::sim
