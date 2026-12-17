// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small turn steps: crew training (27), the star controller pass with the colony slot reservation (40) and the
// one-shot star discoveries at the end of the battle search (25). Docs: docs/re/turn-sequence.md section 8.
#include "openmoo2/sim/turn_small.hpp"

#include <algorithm>

#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

Expected<TurnSmallRules, std::string> TurnSmallRules::from_rule_file(const RuleFile& f) {
    TurnSmallRules r;
    OPENMOO2_TRY(row(f, "turn.crew_level_start", r.crew_level_start, 0, 32767));
    for (std::size_t i = 1; i < r.crew_level_start.size(); ++i) {
        if (r.crew_level_start[i] <= r.crew_level_start[i - 1]) {
            return Unexpected{at(*f.find("turn.crew_level_start"), "turn.crew_level_start") + ": column " +
                              std::to_string(i + 1) + " must be larger than the one before"};
        }
    }
    OPENMOO2_TRY(scalar(f, "turn.crew_xp_cap", r.crew_xp_cap, 0, 32766));
    OPENMOO2_TRY(scalar(f, "turn.crew_training_building", r.crew_training_building, 0, 48));
    OPENMOO2_TRY(row(f, "turn.crew_training_skills", r.crew_training_skills, 0, 53));
    OPENMOO2_TRY(row(f, "turn.discovery_cash", r.discovery_cash, 0, 10000));
    OPENMOO2_TRY(row(f, "turn.discovery_marker", r.discovery_marker, 0, 200));
    return r;
}

namespace {

// ship record
constexpr int kShKind = 0x11, kShOwner = 0x63, kShMode = 0x64, kShTrip = 0x65, kShLevel = 0x71, kShExperience = 0x72;
// star record
constexpr int kStSpecial = 0x28, kStController = 0x37, kStOrbit = 0x4A, kStArtifactDone = 0x70;
// planet record
constexpr int kPlColony = 0, kPlStar = 2, kPlKind = 4, kPlSpecial = 0xF;
// colony record
constexpr int kCoOwner = 0, kCoReserve = 1, kCoPlanet = 2, kCoState = 6, kCoFlags = 0x136;
// leader record
constexpr int kLdKind = 0x23, kLdSkillsColony = 0x2A, kLdTimer = 0x37, kLdStatus = 0x39, kLdEmployer = 0x3A;
// player record
constexpr int kPlTreasury = 0x32, kPlPickFamous = 0x8BD, kPlTreaty = 0x627;

constexpr int kStarLimit = 72;       // a ship record's star word below this is a star (above: a trip)
constexpr int kColonyBaseId = 11;    // the id-11 building (building 11)
constexpr int kNoController = 0xFF;  // controller byte: contested or none
constexpr int kFreeController = 8;   // controller byte while no empire claimed the star in the pass
constexpr int kSettlePlanetKind = 3;
constexpr int kEmpireLimit = 8;
constexpr int kSpecialArtifactsKind = 10;
constexpr int kSpecialJoinKind = 7;

int s16(std::int64_t v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v));
}

// Free planets (no colony) of the star's five orbit slots.
int free_planets(const TurnState& ts, int star) {
    int n = 0;
    for (int slot = 4; slot >= 0; --slot) {
        const int p = ts.stars.i16(star, kStOrbit + 2 * slot);
        if (p != -1 && ts.planets.u16(p, kPlColony) == 0xFFFF) {
            ++n;
        }
    }
    return n;
}

// Planets of the star that could still be settled by `empire`: kind-3 planets without a colony, or with a colony of
// the empire in a state other than 0.
int settleable_planets(const TurnState& ts, int star, int empire) {
    int n = 0;
    for (int slot = 4; slot >= 0; --slot) {
        const int p = ts.stars.i16(star, kStOrbit + 2 * slot);
        if (p == -1 || ts.planets.u8(p, kPlKind) != kSettlePlanetKind) {
            continue;
        }
        const int c = ts.planets.i16(p, kPlColony);
        if (c != -1 && (ts.colonies.u8(c, kCoState) == 0 || ts.colonies.i8(c, kCoOwner) != empire)) {
            continue;
        }
        ++n;
    }
    return n;
}

// The controller byte pass: which empire holds a star alone for the AI's settling (step 15), by its colony ships,
// outposts and bases there; an enemy warship or a star without settleable planets takes it away.
void controller_pass(TurnState& ts, int base_refund) {
    const int stars = ts.num_stars;
    std::vector<std::uint8_t> by_kind4(static_cast<std::size_t>(std::max(stars, 0)), 0);
    std::vector<std::uint8_t> by_kind1(static_cast<std::size_t>(std::max(stars, 0)), 0);
    for (int s = 0; s < stars; ++s) {
        ts.stars.w8(s, kStController, kFreeController);
    }
    auto claim = [&ts](int star, int owner, std::vector<std::uint8_t>* mask) {
        const int cur = ts.stars.i8(star, kStController);
        if (cur == kFreeController) {
            ts.stars.w8(star, kStController, owner);
            if (mask != nullptr) {
                (*mask)[static_cast<std::size_t>(star)] =
                    static_cast<std::uint8_t>((*mask)[static_cast<std::size_t>(star)] | ((1U << (owner & 31)) & 0xFF));
            }
        } else if (cur != static_cast<std::int8_t>(owner)) {
            ts.stars.w8(star, kStController, kNoController);
        }
    };
    for (int i = ts.num_ships - 1; i >= 0; --i) {
        const int kind = ts.ships.u8(i, kShKind);
        const int star = s16(ts.ships.u16(i, kShTrip));
        if (ts.ships.i8(i, kShMode) == 0 && (kind == 1 || kind == 4) && star >= 0 && star < kStarLimit &&
            star < stars) {
            claim(star, ts.ships.u8(i, kShOwner), kind == 4 ? &by_kind4 : &by_kind1);
        }
    }
    for (int c = ts.num_colonies - 1; c >= 0; --c) {
        if (ts.colonies.u8(c, kCoOwner) != 0xFF && ts.colonies.u8(c, kCoFlags + kColonyBaseId) != 0) {
            const int planet = ts.colonies.u16(c, kCoPlanet);
            claim(ts.planets.u8(planet, kPlStar), ts.colonies.u8(c, kCoOwner), &by_kind1);
        }
    }
    for (int s = stars - 1; s >= 0; --s) {
        const int ctl = ts.stars.u8(s, kStController);
        bool keep = false;
        if (ctl != kFreeController) {
            const int bit = ctl & 31;
            if ((by_kind1[static_cast<std::size_t>(s)] >> bit & 1) != 0 &&
                settleable_planets(ts, s, ts.stars.i8(s, kStController)) >= 1) {
                keep = true;
            } else if ((by_kind4[static_cast<std::size_t>(s)] >> bit & 1) != 0 && free_planets(ts, s) > 0) {
                keep = true;
            }
        }
        if (!keep) {
            ts.stars.w8(s, kStController, kNoController);
        }
    }
    // Enemy warships in orbit end the claim of an empire it is at war with (or of any monster).
    for (int i = ts.num_ships - 1; i >= 0; --i) {
        const int star = s16(ts.ships.u16(i, kShTrip));
        if (ts.ships.i8(i, kShMode) != 0 || ts.ships.u8(i, kShKind) != 0 || star < 0 || star >= kStarLimit ||
            star >= stars) {
            continue;
        }
        const int ctl = ts.stars.i8(star, kStController);
        const int owner = ts.ships.i8(i, kShOwner);
        if (ctl >= 0 && ctl < kEmpireLimit && ctl != owner) {
            bool hostile = owner > 7;
            if (!hostile && owner >= 0) {
                const int treaty = ts.players.u8(ctl, kPlTreaty + owner);
                hostile = treaty > 3 && treaty < 7;
            }
            if (hostile) {
                ts.stars.w8(star, kStController, kNoController);
            }
        }
    }
    // A building-11 colony at a star its empire no longer holds, or with nothing left to settle, is refunded half.
    for (int c = ts.num_colonies - 1; c >= 0; --c) {
        const int owner = ts.colonies.u8(c, kCoOwner);
        if (owner == 0xFF || ts.colonies.u8(c, kCoFlags + kColonyBaseId) == 0) {
            continue;
        }
        const int planet = ts.colonies.u16(c, kCoPlanet);
        const int star = ts.planets.u8(planet, kPlStar);
        bool refund = ts.stars.u8(star, kStController) != owner;
        if (!refund && settleable_planets(ts, star, owner) == 0) {
            refund = true;
        }
        if (refund) {
            ts.colonies.w8(c, kCoFlags + kColonyBaseId, 0);
            ts.players.w32(
                owner, kPlTreasury,
                static_cast<std::int64_t>(static_cast<std::int32_t>(ts.players.u32(owner, kPlTreasury))) + base_refund);
            ts.effects.push_back({ts.step, "turn", {1, owner, c, base_refund}});
        }
    }
}

}  // namespace

StarPresence star_presence(const TurnState& ts) {
    StarPresence p;
    const auto n = static_cast<std::size_t>(std::max(ts.num_stars, 0));
    p.ship.assign(n, {});
    p.monsters.assign(n, 0);
    for (int i = 0; i < ts.num_ships; ++i) {
        const int star = s16(ts.ships.u16(i, kShTrip));
        const int owner = ts.ships.i8(i, kShOwner);
        if (ts.ships.i8(i, kShMode) != 0 || star < 0 || star >= kStarLimit || star >= ts.num_stars || owner < 0) {
            continue;
        }
        const auto s = static_cast<std::size_t>(star);
        if (owner < kEmpireLimit) {
            p.ship[s][static_cast<std::size_t>(owner)] = 1;
        } else {
            p.monsters[s] = static_cast<std::uint8_t>(p.monsters[s] | ((1U << ((owner - 8) & 31)) & 0xFF));
        }
    }
    return p;
}

void star_discoveries(TurnState& ts, const TurnSmallRules& r, const StarPresence& presence) {
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        // A claimed marker of an earlier turn goes away together with the planet specials of the star.
        if (ts.stars.u8(s, kStSpecial) >= 50) {
            // 1.31 wipes the planet specials of the star here too (fix.specials.claimed_system_keeps_planets keeps
            // them).
            for (int slot = 4; slot >= 0 && !r.fix_claimed_system_keeps_planets; --slot) {
                const int p = ts.stars.i16(s, kStOrbit + 2 * slot);
                if (p != -1) {
                    ts.planets.w8(p, kPlSpecial, 0);
                }
            }
            ts.stars.w8(s, kStSpecial, 0);
        }
        const int special = ts.stars.u8(s, kStSpecial);
        if (special == 0 || s >= static_cast<int>(presence.monsters.size()) ||
            presence.monsters[static_cast<std::size_t>(s)] != 0) {
            continue;
        }
        std::array<int, 8> weight{};
        int total = 0;
        for (int e = 0; e < std::min(ts.num_players, kEmpireLimit); ++e) {
            weight[static_cast<std::size_t>(e)] =
                presence.ship[static_cast<std::size_t>(s)][static_cast<std::size_t>(e)];
            total += weight[static_cast<std::size_t>(e)];
        }
        if (total == 0) {
            continue;
        }
        // The weighted pick: the first empire whose weight reaches the rest of the draw.
        auto roll = static_cast<std::uint32_t>(ts.rng.rnd(static_cast<std::uint32_t>(total)));
        int e = 0;
        while (e < kEmpireLimit - 1 &&
               static_cast<std::uint32_t>(weight[static_cast<std::size_t>(e)]) < (roll & 0xFFFF)) {
            roll -= static_cast<std::uint32_t>(weight[static_cast<std::size_t>(e)]);
            ++e;
        }
        if (special == 2 || special == 3) {
            const int cash = r.discovery_cash[special == 2 ? 0 : 1];
            ts.players.w32(e, kPlTreasury,
                           static_cast<std::int64_t>(static_cast<std::int32_t>(ts.players.u32(e, kPlTreasury))) + cash);
            ts.stars.w8(s, kStSpecial, r.discovery_marker[special == 2 ? 0 : 1] + e);
            ts.effects.push_back({ts.step, "turn", {2, s, e, cash}});
        } else if (special == kSpecialJoinKind) {
            ts.stars.w8(s, kStSpecial, r.discovery_marker[2] + e);
            ts.notes.emplace_back("star " + std::to_string(s) + ": the joining colony of the special is not ported");
        } else if (special == 8) {
            ts.stars.w8(s, kStSpecial, r.discovery_marker[3] + e);
        } else if (special == kSpecialArtifactsKind) {
            if (ts.stars.u8(s, kStArtifactDone) == 0) {
                ts.stars.w8(s, kStSpecial, r.discovery_marker[4] + e);
                ts.stars.w8(s, kStArtifactDone, 1);
                ts.notes.emplace_back("star " + std::to_string(s) + ": the artifact technologies are not ported");
            }
        }
    }
}

void crew_training(TurnState& ts, const TurnSmallRules& r, const LeaderRules& lr) {
    // Best skill value of the colony leaders of each empire.
    std::array<int, 8> best{};
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        const int emp = ts.leaders.i8(lid, kLdEmployer);
        if (ts.leaders.u8(lid, kLdKind) != 1 || ts.leaders.i8(lid, kLdStatus) < 0 ||
            ts.leaders.u8(lid, kLdTimer) != 0 || emp < 0 || emp >= kEmpireLimit) {
            continue;
        }
        int value = 0;
        for (const int skill : r.crew_training_skills) {
            const auto& row = lr.skills[static_cast<std::size_t>(skill)];
            if ((ts.leaders.u32(lid, kLdSkillsColony) & static_cast<std::uint32_t>(row[1])) != 0) {
                // Level of the leader: 0..4 by experience, 5 at the top with the employer's famous pick.
                const int e = s16(ts.leaders.u16(lid, 0x24));
                int level = 4;
                for (int lvl = 0; lvl < 4; ++lvl) {
                    if (e < lr.level_start[static_cast<std::size_t>(lvl + 1)]) {
                        level = lvl;
                        break;
                    }
                }
                if (level == 4 && e >= lr.level_start[5] && ts.players.u8(emp, kPlPickFamous) != 0) {
                    level = 5;
                }
                const int steps = s16((row[3] - 1) + s16(level + 1)) / row[3];
                value = s16(steps) * row[2] / 10;
                break;
            }
        }
        if (best[static_cast<std::size_t>(emp)] < value) {
            best[static_cast<std::size_t>(emp)] = value;
        }
    }
    for (int i = 0; i < kShipSlotCount; ++i) {
        const int owner = ts.ships.i8(i, kShOwner);
        if (ts.ships.i8(i, kShMode) >= 5 || owner < 0 || owner >= kEmpireLimit) {
            continue;
        }
        std::int64_t xp = ts.ships.i16(i, kShExperience);
        if (ts.ships.i8(i, kShMode) == 0) {  // in orbit: a point for every own colony below with the training building
            const int star = ts.ships.u16(i, kShTrip);
            for (int slot = 0; slot < 5; ++slot) {
                const int p = ts.stars.i16(star, kStOrbit + 2 * slot);
                if (p < 0) {
                    continue;
                }
                const int c = ts.planets.i16(p, kPlColony);
                if (c >= 0 && ts.colonies.u8(c, kCoOwner) == owner &&
                    ts.colonies.u8(c, kCoFlags + r.crew_training_building) != 0) {
                    xp = s16(xp + 1);
                }
            }
        }
        std::int64_t gained = xp + 1 + best[static_cast<std::size_t>(owner)];
        gained = std::min<std::int64_t>(gained, r.crew_xp_cap);
        ts.ships.w16(i, kShExperience, gained);
        int level = 0;
        for (int k = 1; k <= 4; ++k) {
            if (r.crew_level_start[static_cast<std::size_t>(k)] <= s16(gained)) {
                level = k;
            } else {
                break;
            }
        }
        if (ts.players.u8(owner, kPlPickFamous) != 0) {
            ++level;
        }
        ts.ships.w8(i, kShLevel, std::min(level, 5));
    }
}

void star_controller_pass(TurnState& ts, int base_refund) {
    controller_pass(ts, base_refund);
    // Per empire the number of free planets at the stars it controls.
    std::array<int, 8> quota{};
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        const int ctl = ts.stars.i8(s, kStController);
        if (ctl >= 0 && ctl < kEmpireLimit) {
            quota[static_cast<std::size_t>(ctl)] += free_planets(ts, s);
        }
    }
    // The free colony slots (no planet, or past the high-water mark), ascending.
    std::vector<int> free_slots;
    for (int c = 0; c < kColonySlotCount; ++c) {
        ts.colonies.w8(c, kCoReserve, 0xFF);
        if (c >= ts.num_colonies || ts.colonies.u16(c, kCoPlanet) == 0xFFFF) {
            free_slots.push_back(c);
        }
    }
    // Hand them out round robin from empire (stardate mod empires) while an empire still has less than its quota.
    const int n = std::max(ts.num_players, 1);
    std::array<int, 8> given{};
    std::size_t next = 0;
    int e = static_cast<int>(ts.stardate % n);
    int idle = 0;
    while (idle < n) {
        const auto ei = static_cast<std::size_t>(e & 7);
        if (given[ei] < quota[ei] && next < free_slots.size()) {
            ts.colonies.w8(free_slots[next++], kCoReserve, e);
            ++given[ei];
            idle = 0;
        } else {
            ++idle;
        }
        if (++e == n) {
            e = 0;
        }
    }
}

void contact_recalc(MovementState& m, const Movement& mv) {
    auto& pl = m.players;
    constexpr int kContactRow = 0x584, kRangeRow = 0x595, kNewMask = 0x58C, kNewCount = 0x58D, kRange = 0x324;
    const int n = std::min(m.num_players, kEmpireLimit);
    std::array<std::array<std::uint8_t, 8>, 8> old{};
    for (int p = n - 1; p >= 0; --p) {
        for (int k = 0; k < 8; ++k) {
            old[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)] =
                static_cast<std::uint8_t>(pl.u8(p, kContactRow + k));
            pl.w8(p, kContactRow + k, 0);
            pl.w8(p, kRangeRow + k, 0);
        }
        pl.w8(p, kRangeRow + p, 1);
        pl.w8(p, kNewMask, 0);
        pl.w8(p, kContactRow + p, 1);
    }
    auto star_of = [&m](int colony) { return m.planets.u8(m.colonies.u16(colony, kCoPlanet), kPlStar); };
    auto reach = [&](int star, int empire) { return mv.range_ok(star, empire, s16(pl.u16(empire, kRange))); };
    auto reach_ext = [&](int star, int empire) {
        return mv.range_ok(star, empire, s16(pl.u16(empire, kRange)) * 3 / 2);
    };
    for (int c1 = m.num_colonies - 1; c1 >= 0; --c1) {
        if (s16(m.colonies.u16(c1, kCoPlanet)) == -1) {
            continue;
        }
        const int o1 = m.colonies.i8(c1, kCoOwner);
        const int star1 = star_of(c1);
        for (int c2 = c1 - 1; c2 >= 0; --c2) {
            if (s16(m.colonies.u16(c2, kCoPlanet)) == -1) {
                continue;
            }
            const int o2 = m.colonies.i8(c2, kCoOwner);
            const int star2 = star_of(c2);
            bool met = false;
            if (reach_ext(star2, o1)) {
                met = true;
                if (reach(star2, o1)) {
                    pl.w8(o1, kRangeRow + o2, 1);
                }
            }
            if (reach_ext(star1, o2)) {
                met = true;
                if (reach(star1, o2)) {
                    pl.w8(o2, kRangeRow + o1, 1);
                }
            }
            if (met) {
                pl.w8(o1, kContactRow + o2, 1);
                pl.w8(o2, kContactRow + o1, 1);
            }
        }
    }
    for (int p = n - 1; p >= 0; --p) {
        bool changed = false;
        for (int k = n - 1; k >= 0; --k) {
            const int before = old[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)];
            if (before == pl.u8(p, kContactRow + k)) {
                continue;
            }
            changed = true;
            if (before == 0) {
                pl.w8(p, kNewMask, pl.u8(p, kNewMask) | (1 << k));
                pl.w8(p, kNewCount + k, pl.u8(p, kNewCount + k) + 1);
            }
            break;
        }
        if (changed) {
            m.moved[static_cast<std::size_t>(p)] = 1;
        }
    }
}

}  // namespace openmoo2::sim
