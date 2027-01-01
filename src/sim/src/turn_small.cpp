// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The small turn steps: crew training (27), the star controller pass with the colony slot reservation (40) and the
// one-shot star discoveries at the end of the battle search (25). Docs: docs/re/turn-sequence.md section 8.
#include "openmoo2/sim/turn_small.hpp"

#include <algorithm>
#include <array>
#include <vector>

#include "economy_internal.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"
#include "pop_words.hpp"
#include "rule_read.hpp"

namespace openmoo2::sim {

using namespace rule_read;

// Reads the turn.* rows of the rule file, then the invaders' rows.
Expected<TurnSmallRules, std::string> TurnSmallRules::from_rule_file(const RuleFile& f) {
    TurnSmallRules r;
    OPENMOO2_TRY(row(f, "turn.crew_level_start", r.crew_level_start, 0, 32767));
    for (std::size_t i = 1; i < r.crew_level_start.size(); ++i) {
        if (r.crew_level_start[i] <= r.crew_level_start[i - 1]) {
            return Unexpected{rule_at(f, "turn.crew_level_start", 0, i) + " must be larger than " +
                              rule_number(f, "turn.crew_level_start", 0, i - 1)};
        }
    }
    OPENMOO2_TRY(scalar(f, "turn.crew_xp_cap", r.crew_xp_cap, 0, 32766));
    OPENMOO2_TRY(scalar(f, "turn.crew_training_building", r.crew_training_building, 0, 48));
    OPENMOO2_TRY(row(f, "turn.crew_training_skills", r.crew_training_skills, 0, 53));
    OPENMOO2_TRY(row(f, "turn.discovery_cash", r.discovery_cash, 0, 10000));
    OPENMOO2_TRY(row(f, "turn.discovery_marker", r.discovery_marker, 50, 90));
    OPENMOO2_TRY(row(f, "turn.treaty_trade_pct", r.treaty_trade_pct, 0, 1000));
    OPENMOO2_TRY(row(f, "turn.treaty_research_pct", r.treaty_research_pct, 0, 1000));
    OPENMOO2_TRY(scalar(f, "turn.treaty_trade_famous_pct", r.treaty_trade_famous_pct, 0, 1000));
    OPENMOO2_TRY(row(f, "turn.treaty_leader_pct", r.treaty_leader_pct, 0, 1000));
    OPENMOO2_TRY(scalar(f, "turn.ship_slot_reserved_owner", r.ship_slot_reserved_owner, 0, 15));
    OPENMOO2_TRY(scalar(f, "turn.ship_slot_cap", r.ship_slot_cap, 0, 500));
    OPENMOO2_TRY(scalar(f, "turn.ship_slot_invader_extra", r.ship_slot_invader_extra, 0, 500));
    auto invaders = InvaderRules::from_rule_file(f);
    if (!invaders) {
        return Unexpected{invaders.error()};
    }
    r.invaders = *invaders;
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

constexpr int kColonyBaseId = 11;    // the id-11 building (building 11)
constexpr int kNoController = 0xFF;  // controller byte: contested or none
constexpr int kSettlePlanetKind = 3;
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
void controller_pass(TurnState& ts, bool together) {
    const int stars = ts.num_stars;
    const EmpireLayout& lay = layout_of(ts.players);
    // The controller byte while no empire claimed the star in the pass: the first code that is no empire.
    const int free = lay.special_base;
    std::vector<EmpireMask> by_kind4(static_cast<std::size_t>(std::max(stars, 0)), 0);
    std::vector<EmpireMask> by_kind1(static_cast<std::size_t>(std::max(stars, 0)), 0);
    for (int s = 0; s < stars; ++s) {
        ts.stars.w8(s, kStController, free);
    }
    // The first claimant holds the star; a second empire makes it contested. 1.31 notes only the kind of the first
    // one; with fix.fleets.settlers_together (`together`) every kind that waits counts.
    auto claim = [&ts, &lay, free, together](int star, int owner, std::vector<EmpireMask>* mask) {
        const int cur = ts.stars.i8(star, kStController);
        if (cur == free || (together && cur == static_cast<std::int8_t>(owner))) {
            ts.stars.w8(star, kStController, owner);
            if (mask != nullptr) {
                (*mask)[static_cast<std::size_t>(star)] = static_cast<EmpireMask>(
                    (*mask)[static_cast<std::size_t>(star)] | ((1U << (owner & 31)) & lay.all_empires()));
            }
        } else if (cur != static_cast<std::int8_t>(owner)) {
            ts.stars.w8(star, kStController, kNoController);
        }
    };
    // Claims: colony ships and outpost ships in orbit, then colonies with building 11.
    for (int i = ts.num_ships - 1; i >= 0; --i) {
        const int kind = ts.ships.u8(i, kShKind);
        const int star = s16(ts.ships.u16(i, kShTrip));
        if (ts.ships.i8(i, kShMode) == 0 && (kind == 1 || kind == 4) && star >= 0 && star < ts.stars.count() &&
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
    // A claim stands only while there is something left to settle.
    for (int s = stars - 1; s >= 0; --s) {
        const int ctl = ts.stars.u8(s, kStController);
        bool keep = false;
        if (ctl != free) {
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
        if (ts.ships.i8(i, kShMode) != 0 || ts.ships.u8(i, kShKind) != 0 || star < 0 || star >= ts.stars.count() ||
            star >= stars) {
            continue;
        }
        const int ctl = ts.stars.i8(star, kStController);
        const int owner = ts.ships.i8(i, kShOwner);
        if (lay.empire(ctl) && ctl != owner) {
            bool hostile = lay.special(owner);
            if (!hostile && owner >= 0) {
                const int treaty = ts.players.u8_of(ctl, kPlTreaty, owner);
                hostile = treaty > 3 && treaty < 7;
            }
            if (hostile) {
                ts.stars.w8(star, kStController, kNoController);
            }
        }
    }
}

}  // namespace

// A building-11 colony at a star its empire no longer holds, or with nothing left to settle, is refunded half.
void scrap_bases(TurnState& ts, int base_refund, bool end_base_repeats) {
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
            OPENMOO2_LOG_DEBUG("sim", "turn {}: colony {} of empire {}: building 11 scrapped, {} BC back",
                               turn_text(ts.stardate), c, owner, base_refund);
            ts.colonies.w8(c, kCoFlags + kColonyBaseId, 0);
            if (end_base_repeats) {
                end_base_repeat(ts.colonies, c);
            }
            ts.players.w32(
                owner, kPlTreasury,
                static_cast<std::int64_t>(static_cast<std::int32_t>(ts.players.u32(owner, kPlTreasury))) + base_refund);
            ts.effects.push_back({ts.step, "turn", {1, owner, c, base_refund}});
            push_message(ts, owner, colony_message(ColonyNote::scrapped, planet).w(4, kColonyBaseId).w(6, base_refund));
        }
    }
}

int empires_with_settlers(const TurnState& ts) {
    int out = 0;
    for (int i = 0; i < ts.num_ships; ++i) {
        const int star = s16(ts.ships.u16(i, kShTrip));
        const int owner = ts.ships.i8(i, kShOwner);
        if (ts.ships.u8(i, kShKind) == 1 && ts.ships.i8(i, kShMode) <= 4 && owner >= 0 && owner < ts.num_players &&
            star >= 0 && star < ts.num_stars && settleable_planets(ts, star, owner) > 0) {
            out |= 1 << owner;
        }
    }
    return out;
}

// Per star: which empires have a ship in orbit, which monster sides are there.
StarPresence star_presence(const TurnState& ts) {
    const EmpireLayout& lay = layout_of(ts.players);
    StarPresence p;
    const auto n = static_cast<std::size_t>(std::max(ts.num_stars, 0));
    p.ship.assign(n, {});
    p.monsters.assign(n, 0);
    for (int i = 0; i < ts.num_ships; ++i) {
        const int star = s16(ts.ships.u16(i, kShTrip));
        const int owner = ts.ships.i8(i, kShOwner);
        if (ts.ships.i8(i, kShMode) != 0 || star < 0 || star >= ts.stars.count() || star >= ts.num_stars || owner < 0) {
            continue;
        }
        const auto s = static_cast<std::size_t>(star);
        if (lay.empire(owner)) {
            p.ship[s][static_cast<std::size_t>(owner)] = 1;
        } else if (lay.special(owner)) {
            p.monsters[s] = static_cast<std::uint8_t>(p.monsters[s] | ((1U << (lay.special_index(owner) & 31)) & 0xFF));
        }
    }
    return p;
}

void star_discoveries(TurnState& ts, const TurnSmallRules& r, const StarPresence& presence,
                      const DiscoveryEffects& effects) {
    const EmpireLayout& lay = layout_of(ts.players);
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        // A claimed marker of an earlier turn goes away together with the planet specials of the star.
        if (EmpireLayout::is_find(ts.stars.u8(s, kStSpecial))) {
            OPENMOO2_LOG_DEBUG("sim", "turn {}: star {}: the claimed special {} is removed", turn_text(ts.stardate), s,
                               ts.stars.u8(s, kStSpecial));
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
        PerEmpire<int> weight{};
        int total = 0;
        for (int e = 0; e < std::min(ts.num_players, lay.slots); ++e) {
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
        while (e < lay.slots - 1 && static_cast<std::uint32_t>(weight[static_cast<std::size_t>(e)]) < (roll & 0xFFFF)) {
            roll -= static_cast<std::uint32_t>(weight[static_cast<std::size_t>(e)]);
            ++e;
        }
        OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} discovers special {} at star {}", turn_text(ts.stardate), e,
                           special, s);
        // 2 and 3 = money, 7 = a colony joins, 8 = marked for later, 10 = artifacts.
        if (special == 2 || special == 3) {
            const int cash = r.discovery_cash[special == 2 ? 0 : 1];
            ts.players.w32(e, kPlTreasury,
                           static_cast<std::int64_t>(static_cast<std::int32_t>(ts.players.u32(e, kPlTreasury))) + cash);
            ts.stars.w8(s, kStSpecial, lay.find_mark(r.discovery_marker[special == 2 ? 0 : 1], e));
            ts.effects.push_back({ts.step, "turn", {2, s, e, cash}});
        } else if (special == kSpecialJoinKind) {
            ts.stars.w8(s, kStSpecial, lay.find_mark(r.discovery_marker[2], e));
            if (!effects.join) {
                ts.notes.emplace_back("star " + std::to_string(s) + ": the joining colony of the special is off");
                continue;
            }
            switch (effects.join(s, e)) {
                case NativesJoin::yes:
                    break;
                case NativesJoin::no_planet:
                    ts.notes.emplace_back("star " + std::to_string(s) + ": no planet of the joining colony");
                    break;
                case NativesJoin::settled:  // while they waited: the find is over, and nobody is told that they join
                    ts.stars.w8(s, kStSpecial, 0);
                    break;
                case NativesJoin::no_slot:  // the find is not used up: it waits for a free slot (#1474)
                    OPENMOO2_LOG_INFO("sim", "turn {}: star {}: no free colony slot, the find of empire {} waits",
                                      turn_text(ts.stardate), s, e);
                    ts.stars.w8(s, kStSpecial, kSpecialJoinKind);
                    break;
            }
        } else if (special == 8) {
            ts.stars.w8(s, kStSpecial, lay.find_mark(r.discovery_marker[3], e));
        } else if (special == kSpecialArtifactsKind) {
            if (ts.stars.u8(s, kStArtifactDone) == 0) {
                ts.stars.w8(s, kStSpecial, lay.find_mark(r.discovery_marker[4], e));
                ts.stars.w8(s, kStArtifactDone, 1);
                if (effects.artifacts) {
                    effects.artifacts(s, e);
                } else {
                    ts.notes.emplace_back("star " + std::to_string(s) + ": the artifact technologies are off");
                }
            }
        }
    }
}

void crew_training(TurnState& ts, const TurnSmallRules& r, const LeaderRules& lr) {
    OPENMOO2_LOG_TRACE("sim", "turn {}: crew training of {} ship slots", turn_text(ts.stardate), ts.ships.count());
    // Best skill value of the colony leaders of each empire.
    PerEmpire<int> best{};
    for (int lid = 0; lid < kLeaderSlotCount; ++lid) {
        const int emp = ts.leaders.i8(lid, kLdEmployer);
        if (ts.leaders.u8(lid, kLdKind) != 1 || ts.leaders.i8(lid, kLdStatus) < 0 ||
            ts.leaders.u8(lid, kLdTimer) != 0 || !layout_of(ts.players).empire(emp)) {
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
                // level + 1 divided by the divisor, rounded up: as the panel works it out, also with a mod's divisor,
                // which does not fit the 16 bits of the original's sum (#2117).
                const int steps = 1 + level / row[3];
                value = steps * row[2] / 10;
                break;
            }
        }
        if (best[static_cast<std::size_t>(emp)] < value) {
            best[static_cast<std::size_t>(emp)] = value;
        }
    }
    // Every ship of an empire gains experience and takes the level it has earned.
    for (int i = 0; i < ts.ships.count(); ++i) {
        const int owner = ts.ships.i8(i, kShOwner);
        if (ts.ships.i8(i, kShMode) >= 5 || !layout_of(ts.players).empire(owner)) {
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

namespace {

// The base of both treaty values: half the smaller of the two empires' counters.
int treaty_base(const TurnState& ts, int a, int b, int counter) {
    const int x = static_cast<std::int16_t>(ts.players.u16(a, counter));
    const int y = static_cast<std::int16_t>(ts.players.u16(b, counter));
    return std::min(x, y) / 2;
}

// Pirates are at a star where the empire has a colony (0x2346E).
bool pirates_disturb(const TurnState& ts, int empire) {
    constexpr int kPirates = 14, kState = 1, kTarget = 3, kColonyMask = 0x38;
    const int state = ts.events.u8(kPirates, kState);
    const int star = ts.events.i16(kPirates, kTarget);
    return (state == 2 || state == 4 || state == 6) && star >= 0 && star < ts.num_stars &&
           ts.stars.mask_has(star, kColonyMask, empire);
}

// The original names the governments with a factor of their own; every other one (6 and 7) leaves the base as it is.
int government_pct(const std::array<std::int32_t, 6>& table, int government) {
    return government < static_cast<int>(table.size()) ? table[static_cast<std::size_t>(government)] : 100;
}

// Moves the current value toward the target the original's way: a fifth of the target plus the empire's own value,
// plus one when a roll of 1..5 is not above the target's remainder.
void grow_treaty(TurnState& ts, int p, int q, int cur_off, int tgt_off, int target) {
    const int cur = ts.players.i16_of(p, cur_off, q);
    int next = target;
    if (cur < target) {
        const int rem = target % 5;
        const int bump = rem == 0 ? 0 : (rem >= static_cast<int>(ts.rng.rnd(5)) ? 1 : 0);
        next = std::min(target / 5 + cur + bump, target);
    }
    ts.players.w16_of(p, tgt_off, q, econ::sum_held(ts.ships, target));
    ts.players.w16_of(p, cur_off, q, econ::sum_held(ts.ships, next));
    OPENMOO2_LOG_TRACE("sim", "turn {}: treaty value of empire {} with {}: {} -> {} (target {})",
                       turn_text(ts.stardate), p, q, cur, next, target);
}

}  // namespace

int trade_treaty_base(const TurnState& ts, int a, int b) {
    const int base = treaty_base(ts, a, b, 0x5A2);
    return pirates_disturb(ts, a) || pirates_disturb(ts, b) ? base / 2 : base;
}

void treaty_values_step(TurnState& ts, const TurnSmallRules& rules, const std::function<int(int)>& officer_level) {
    const EmpireLayout& lay = layout_of(ts.players);
    constexpr int kTradeFlag = 0x62F, kResearchFlag = 0x637, kTrade = 0x5A4, kTradeTarget = 0x5B4, kResearch = 0x5C6,
                  kResearchTarget = 0x5D6, kCitizens = 0x5A2, kCitizensAll = 0x5C4, kGovernment = 0x89F,
                  kFamous = 0x8B7;
    // Trade and research treaties grow toward their value (leaders with the skill flags 8 and 4 add to trade).
    for (int p = ts.num_players - 1; p >= 0; --p) {
        for (int q = ts.num_players - 1; q >= 0; --q) {
            const int government = ts.players.u8(p, kGovernment);
            if (ts.players.u8_of(p, kTradeFlag, q) != 0) {
                int pct = government_pct(rules.treaty_trade_pct, government);
                if (ts.players.u8(p, kFamous) != 0) {
                    pct += rules.treaty_trade_famous_pct;
                }
                int best = 0;
                for (int l = 0; l < kLeaderSlotCount; ++l) {
                    if (ts.leaders.i8(l, kLdEmployer) != p || ts.leaders.u8(l, kLdStatus) >= 3) {
                        continue;
                    }
                    const int flags = ts.leaders.u8(l, 0x28);
                    int v = 0;
                    if ((flags & 8) != 0) {
                        v = (officer_level(l) + 1) * rules.treaty_leader_pct[0];
                    } else if ((flags & 4) != 0) {
                        v = (officer_level(l) + 1) * rules.treaty_leader_pct[1];
                    }
                    best = std::max(best, v);
                }
                grow_treaty(ts, p, q, kTrade, kTradeTarget, trade_treaty_base(ts, p, q) * (pct + best) / 100);
            }
            if (ts.players.u8_of(p, kResearchFlag, q) != 0) {
                grow_treaty(
                    ts, p, q, kResearch, kResearchTarget,
                    treaty_base(ts, p, q, kCitizensAll) * government_pct(rules.treaty_research_pct, government) / 100);
            }
        }
    }
    // The recount: pop entries of every colony (own citizens: kind below 8; for research also androids, kind 8, whose
    // job in the bits 7 and 8 is 2, scientist).
    for (int p = 0; p < ts.num_players; ++p) {
        ts.players.w16(p, kCitizens, 0);
        ts.players.w16(p, kCitizensAll, 0);
    }
    for (int c = ts.num_colonies - 1; c >= 0; --c) {
        const int owner = ts.colonies.i8(c, kCoOwner);
        if (owner < 0 || owner >= ts.num_players) {
            continue;
        }
        // every pop counts (the list has room for 42; a colony can hold more than 25, turn 99 of the no-contact run)
        const int n = std::clamp<int>(ts.colonies.u8(c, 0x0A), 0, 42);
        int own = 0, all = 0;
        for (int k = 0; k < n; ++k) {
            const std::uint32_t e = ts.colonies.u32(c, 0x0C + 4 * k);
            if (lay.people_of_empire(EmpireLayout::kind_of(e))) {
                ++own;
                ++all;
            } else if ((e & 0x180) == 0x100 && EmpireLayout::kind_of(e) == lay.android()) {
                ++all;
            }
        }
        ts.players.w16(owner, kCitizens, econ::sum_held(ts.ships, ts.players.u16(owner, kCitizens) + own));
        ts.players.w16(owner, kCitizensAll, econ::sum_held(ts.ships, ts.players.u16(owner, kCitizensAll) + all));
    }
}

void ship_slots_reserve(TurnState& ts, const TurnSmallRules& rules, int viewer) {
    hand_out_ship_slots(ts, rules, viewer, ts.ships.count() > kShipSlotCount);
}

void hand_out_ship_slots(TurnState& ts, const TurnSmallRules& rules, int viewer, bool all_in_turn) {
    const EmpireLayout& lay = layout_of(ts.players);
    constexpr int kQueueWords = 7, kQueueFirst = 0x115, kQueueFree = -100, kPlControl = 0x24;
    // Free ship slots are stamped with the empire that may use them this turn: first the invaders' share, then the
    // local player's queued ships, then everybody's in turn. In a table with more slots than the original's (a game
    // with opt.newgame.room_for_ships, #1382) the local player has no share of his own, and the turn goes round the
    // living empires only, so that the last slots go to each as often.
    PerEmpire<int> queued{};
    for (int c = 0; c < ts.num_colonies; ++c) {
        const int owner = ts.colonies.i8(c, kCoOwner);
        if (!lay.empire(owner) || ts.colonies.u8(c, kCoState) != 0) {
            continue;
        }
        for (int k = 0; k < kQueueWords; ++k) {
            if (static_cast<std::int16_t>(ts.colonies.u16(c, kQueueFirst + 2 * k)) > kQueueFree) {
                ++queued[static_cast<std::size_t>(owner)];
            }
        }
    }
    int reserve = 0;  // slots for the invaders
    for (const std::int16_t n : ts.invaders.built) {
        reserve += static_cast<std::int16_t>(n);
    }
    reserve = reserve > rules.ship_slot_cap ? rules.ship_slot_cap : reserve + rules.ship_slot_invader_extra;
    const bool viewer_ok = lay.empire(viewer);
    int viewer_cap = 0;
    if (ts.game_mode == 0 && viewer_ok && !all_in_turn) {
        viewer_cap = std::min(queued[static_cast<std::size_t>(viewer)], rules.ship_slot_cap);
    }
    // The rule table names the owner by the original's code: 8 = the invaders, which is an empire with 13 of them.
    int reserved_owner = rules.ship_slot_reserved_owner;
    if (kLayout8.special(reserved_owner)) {                                // not an empire's
        reserved_owner = lay.code(kLayout8.special_kind(reserved_owner));  // not an empire's
    }
    int reserved = 0, viewer_got = 0;
    std::vector<int> rest;
    for (int i = 0; i < ts.ships.count(); ++i) {
        if (i < ts.num_ships && ts.ships.i8(i, kShMode) != 5) {
            continue;
        }
        if (reserved < reserve) {
            ++reserved;
            ts.ships.w8(i, kShOwner, reserved_owner);
        } else if (viewer_got < viewer_cap) {
            ++viewer_got;
            ts.ships.w8(i, kShOwner, viewer);
        } else {
            rest.push_back(i);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "turn {}: free ship slots: {} for invaders, {} for empire {}, {} shared",
                       turn_text(ts.stardate), reserved, viewer_got, viewer, rest.size());
    std::vector<int> round;  // who is asked, in this order
    for (int p = 0; p < ts.num_players; ++p) {
        if (!all_in_turn || ts.players.u8(p, kPlControl) == 0) {
            round.push_back(p);
        }
    }
    const int empires = static_cast<int>(round.size());
    if (empires <= 0) {
        return;
    }
    PerEmpire<int> given{};
    if (viewer_ok) {
        given[static_cast<std::size_t>(viewer)] = viewer_got;
    }
    int at = static_cast<int>(ts.stardate % empires);
    std::size_t next = 0;
    int streak = 0;
    while (next < rest.size() && streak < empires) {
        const int e = round[static_cast<std::size_t>(at)];
        if (given[static_cast<std::size_t>(e)] < queued[static_cast<std::size_t>(e)]) {
            ts.ships.w8(rest[next++], kShOwner, e);
            ++given[static_cast<std::size_t>(e)];
            streak = 0;
        } else {
            ++streak;
        }
        if (++at == empires) {
            at = 0;
        }
    }
    // The remainder goes round the empires whose control byte is 0 (a full round without one ends it: the original
    // would loop forever).
    for (int idle = 0; next < rest.size() && idle < empires;) {
        const int e = round[static_cast<std::size_t>(at)];
        if (ts.players.u8(e, kPlControl) == 0) {
            ts.ships.w8(rest[next++], kShOwner, e);
            idle = 0;
        } else {
            ++idle;
        }
        if (++at == empires) {
            at = 0;
        }
    }
}

// The refund changes nothing the holders and the slots are worked out from, so it may come last.
void star_controller_pass(TurnState& ts, int base_refund, bool settlers_together, bool end_base_repeats) {
    star_holders_pass(ts, settlers_together);
    scrap_bases(ts, base_refund, end_base_repeats);
}

void star_holders_pass(TurnState& ts, bool settlers_together) {
    controller_pass(ts, settlers_together);
    // Per empire the number of free planets at the stars it controls.
    PerEmpire<int> quota{};
    for (int s = ts.num_stars - 1; s >= 0; --s) {
        const int ctl = ts.stars.i8(s, kStController);
        if (layout_of(ts.players).empire(ctl)) {
            quota[static_cast<std::size_t>(ctl)] += free_planets(ts, s);
        }
    }
    // The free colony slots (no planet, or past the high-water mark), ascending.
    std::vector<int> free_slots;
    for (int c = 0; c < ts.colonies.count(); ++c) {
        ts.colonies.w8(c, kCoReserve, 0xFF);
        if (c >= ts.num_colonies || ts.colonies.u16(c, kCoPlanet) == 0xFFFF) {
            free_slots.push_back(c);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "turn {}: {} free colony slots, per empire [{}]", turn_text(ts.stardate),
                       free_slots.size(), joined(quota));
    // Hand them out round robin from empire (stardate mod empires) while an empire still has less than its quota.
    const int n = std::max(ts.num_players, 1);
    PerEmpire<int> given{};
    std::size_t next = 0;
    int e = static_cast<int>(ts.stardate % n);
    int idle = 0;
    while (idle < n) {
        if (empire_entry(given, e) < empire_entry(quota, e) && next < free_slots.size()) {
            ts.colonies.w8(free_slots[next++], kCoReserve, e);
            ++empire_entry(given, e);
            idle = 0;
        } else {
            ++idle;
        }
        if (++e == n) {
            e = 0;
        }
    }
}

// Who is in contact and in range of whom, from the colonies of both; a new contact is counted and flagged.
void contact_recalc(MovementState& m, const Movement& mv) {
    auto& pl = m.players;
    constexpr int kContactRow = 0x584, kRangeRow = 0x595, kNewMask = 0x58C, kNewCount = 0x58D, kRange = 0x324;
    const int slots = layout_of(pl).slots;
    const int n = std::min(m.num_players, slots);
    PerEmpire<PerEmpire<std::uint8_t>> old{};
    for (int p = n - 1; p >= 0; --p) {
        for (int k = 0; k < slots; ++k) {
            old[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)] =
                static_cast<std::uint8_t>(pl.u8_of(p, kContactRow, k));
            pl.w8_of(p, kContactRow, k, 0);
            pl.w8_of(p, kRangeRow, k, 0);
        }
        pl.w8_of(p, kRangeRow, p, 1);
        pl.set_mask(p, kNewMask, 0);
        pl.w8_of(p, kContactRow, p, 1);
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
                    pl.w8_of(o1, kRangeRow, o2, 1);
                }
            }
            if (reach_ext(star1, o2)) {
                met = true;
                if (reach(star1, o2)) {
                    pl.w8_of(o2, kRangeRow, o1, 1);
                }
            }
            if (met) {
                pl.w8_of(o1, kContactRow, o2, 1);
                pl.w8_of(o2, kContactRow, o1, 1);
            }
        }
    }
    for (int p = n - 1; p >= 0; --p) {
        OPENMOO2_LOG_TRACE("sim", "empire {}: new contacts mask {:#x}", p, pl.mask(p, kNewMask));
        bool changed = false;
        for (int k = n - 1; k >= 0; --k) {
            const int before = old[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)];
            if (before == pl.u8_of(p, kContactRow, k)) {
                continue;
            }
            changed = true;
            if (before == 0) {
                pl.add_to_mask(p, kNewMask, (1 << k));
                pl.w8_of(p, kNewCount, k, pl.u8_of(p, kNewCount, k) + 1);
            }
            break;
        }
        if (changed) {
            m.moved[static_cast<std::size_t>(p)] = 1;
        }
    }
}

namespace {
constexpr int kShipKind = 0x11, kShipDrive = 0x13, kShipSpeed = 0x60, kShipOwner = 0x63, kShipMode = 0x64,
              kShipStar = 0x65;
constexpr int kStarBlocked = 0x2A, kStarHold = 0x36, kStarColonies = 0x38, kAfterColonies = kStarColonies + 1;
bool bit(int mask, int k) {
    return ((mask >> k) & 1) != 0;
}
}  // namespace

// Warships in orbit blockade the colonies of empires they are at war with; the blocked ones hold it against them.
void star_blockade_pass(TurnState& ts, const std::function<void(int, int, int, int)>& relation) {
    constexpr int kTreaty = 0x627;
    auto& st = ts.stars;
    const EmpireLayout& lay = layout_of(ts.players);
    for (int star = ts.num_stars - 1; star >= 0; --star) {
        st.set_mask(star, kStarBlocked, 0);
        for (int k = 0; k < lay.slots; ++k) {
            st.set_star_mask_of(star, k, 0);
        }
    }
    for (int s = ts.num_ships - 1; s >= 0; --s) {
        const int star = ts.ships.i16(s, kShipStar);
        if (ts.ships.u8(s, kShipMode) != 0 || star >= ts.stars.count() || ts.ships.u8(s, kShipKind) != 0) {
            continue;
        }
        const int owner = ts.ships.i8(s, kShipOwner);
        const int colonies = st.mask(star, kStarColonies);
        if (lay.special(owner)) {
            st.set_mask(star, kStarBlocked, colonies);
            continue;
        }
        for (int q = ts.num_players - 1; q >= 0; --q) {
            const int treaty = ts.players.u8_of(owner, kTreaty, q);
            if (q != owner && bit(colonies, q) && treaty > 3 && treaty < 7) {
                st.add_to_mask(star, kStarBlocked, 1 << q);
                st.set_star_mask_of(star, q, st.star_mask_of(star, q) | (1 << owner));
            }
        }
    }
    for (int star = ts.num_stars - 1; star >= 0; --star) {
        for (int q = ts.num_players - 1; q >= 0; --q) {
            if (!st.mask_has(star, kStarBlocked, q)) {
                continue;
            }
            for (int o = ts.num_players - 1; o >= 0; --o) {
                if (bit(st.star_mask_of(star, q), o) && !st.mask_has(star, kStarColonies, o)) {
                    const int amount = -static_cast<int>(ts.rng.rnd(5));
                    OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} blockades empire {} at star {} (relations {})",
                                       turn_text(ts.stardate), o, q, star, amount);
                    relation(amount, o, q, star);
                }
            }
        }
    }
}

// The marks of a star are rebuilt in step 32 only, so a removed fleet would block until the next turn.
void lift_blockades_of_beaten(TurnState& ts) {
    constexpr int kEliminated = 0x24;
    auto& st = ts.stars;
    const EmpireLayout& lay = layout_of(ts.players);
    int gone = 0;
    for (int p = 0; p < ts.num_players; ++p) {
        gone |= ts.players.u8(p, kEliminated) != 0 ? 1 << p : 0;
    }
    // Monsters and invaders block everybody and leave no name.
    std::vector<bool> monster(static_cast<std::size_t>(std::max(ts.num_stars, 0)), false);
    for (int s = 0; s < ts.num_ships; ++s) {
        const int star = ts.ships.i16(s, kShipStar);
        if (ts.ships.u8(s, kShipMode) == 0 && ts.ships.u8(s, kShipKind) == 0 && star >= 0 && star < ts.num_stars &&
            lay.special(ts.ships.i8(s, kShipOwner))) {
            monster[static_cast<std::size_t>(star)] = true;
        }
    }
    for (int star = 0; star < ts.num_stars; ++star) {
        for (int q = 0; q < ts.num_players; ++q) {
            const int by = st.star_mask_of(star, q);
            const int left = bit(gone, q) ? 0 : by & ~gone;
            if (left != by) {
                st.set_star_mask_of(star, q, left);
            }
            if (bit(gone, q) || (left != by && left == 0 && !monster[static_cast<std::size_t>(star)])) {
                st.set_mask(star, kStarBlocked, st.mask(star, kStarBlocked) & ~(1 << q));
            }
        }
    }
}

// A pop joins colony `c` (0xFF015). With enough farmers there an arriving farmer becomes a scientist; a pop that can
// only farm (race 8 and above) instead sends the last farmer of an ordinary race to the laboratories.
bool pop_joins_colony(TurnState& ts, int c, std::uint32_t pop, const std::function<int(int, int)>& race_limit) {
    constexpr int kPops = 0x0A, kPopList = 0x0C, kFarmersWanted = 0xE0;
    constexpr std::uint32_t kJobBits = 0x180;
    auto& col = ts.colonies;
    const EmpireLayout& lay = layout_of(ts.players);
    const int race = static_cast<int>((pop >> 16) & 0xF);
    const int count = col.u8(c, kPops);
    const int limit = race_limit(c, race);
    int same = 0;  // the pops that need at least as good a planet
    for (int k = count - 1; k >= 0; --k) {
        if (race_limit(c, static_cast<int>(col.u32(c, kPopList + 4 * k) & 0xF)) <= limit) {
            ++same;
        }
    }
    if (same >= limit || count >= cmd::kPopPlaces) {
        OPENMOO2_LOG_TRACE("sim", "colony {}: no room for one more of race {} ({} of {}, {} people)", c, race, same,
                           limit, count);
        return false;
    }
    std::uint32_t job = (pop >> 24) & 3;
    if (job == 0) {
        int farmers = 0;
        int last = -1;
        for (int k = count - 1; k >= 0; --k) {
            const std::uint32_t w = col.u32(c, kPopList + 4 * k);
            if ((w & kJobBits) == 0) {
                ++farmers;
                if (last == -1 && lay.people_of_empire(EmpireLayout::kind_of(w))) {
                    last = k;
                }
            }
        }
        if (farmers >= col.u8(c, kFarmersWanted)) {
            if (lay.people_of_empire(race)) {
                job = 2;
            } else if (last != -1) {
                const std::uint32_t w = col.u32(c, kPopList + 4 * last);
                col.w32(c, kPopList + 4 * last, (w & ~kJobBits) | 0x100);
            }
        }
    }
    // The word of the new slot keeps the bits the original does not write.
    std::uint32_t w = col.u32(c, kPopList + 4 * count);
    const auto r = static_cast<std::uint32_t>(race);
    // androids and natives: 0 and 1, as the original cuts their numbers
    const std::uint32_t home =
        lay.people_of_empire(race) ? lay.home_bits(race) : (r - static_cast<std::uint32_t>(lay.android())) << 4;
    w = (w & ~(0x58FU | lay.home)) | r | home | (job << 7) | 0x200;
    col.w32(c, kPopList + 4 * count, w);
    col.w8(c, kPops, count + 1);
    OPENMOO2_LOG_DEBUG("sim", "colony {}: a colonist of race {} joins as job {} ({} now)", c, race, job, count + 1);
    return true;
}

namespace {}  // namespace

// Colonists under way (the empire's list at +0x42): count down the turns, then join the colony or die.
void pop_transports_step(TurnState& ts, const std::function<int(int, int)>& race_limit,
                         const std::function<void(int, int, int, int, bool, SettlersLost)>& report) {
    constexpr int kCount = 0x40, kList = 0x42, kClosedBy = 25;
    auto& pl = ts.players;
    const int planets = ts.planets.count() > cmd::kOriginalPlanetSlots ? 2048 : 256;  // all a word can name
    const int state = ts.events.u8(kClosedBy, 1);
    const int closed = state == 2 || state == 4 || state == 6 ? ts.events.i16(kClosedBy, 3) : -1;
    for (int p = ts.num_players - 1; p >= 0; --p) {
        int k = 0;
        std::vector<int> arrived(static_cast<std::size_t>(planets), 0);
        std::vector<int> killed(static_cast<std::size_t>(planets), 0);
        bool any = false;
        while (k < pl.i16(p, kCount)) {
            std::uint32_t w = pl.u32(p, kList + 4 * k);
            const std::uint32_t left = (((w >> 20) & 0xF) - 1) & 0xF;
            w = (w & ~std::uint32_t{0xF000FF}) | (left << 20) | 0xFA;
            pl.w32(p, kList + 4 * k, w);
            if (left != 0) {
                ++k;
                continue;
            }
            const int planet = cmd::transport_planet(w, ts.planets.count());
            const int star = ts.planets.u8(planet, 2);
            const int colony = ts.planets.i16(planet, 0);
            OPENMOO2_LOG_DEBUG("sim", "turn {}: a transport of empire {} arrives at planet {} (colony {})",
                               turn_text(ts.stardate), p, planet, colony);
            ++arrived[static_cast<std::size_t>(planet)];
            any = true;
            if (!ts.stars.mask_has(star, kStarBlocked, p) && star != closed && colony != -1 &&
                ts.colonies.u8(colony, 6) == 0 && ts.colonies.i8(colony, 0) == p) {
                if (!pop_joins_colony(ts, colony, w, race_limit)) {
                    ++killed[static_cast<std::size_t>(planet)];
                }
            }
            const int count = pl.i16(p, kCount) - 1;
            pl.w16(p, kCount, count);
            for (int i = k; i < count; ++i) {
                pl.w32(p, kList + 4 * i, pl.u32(p, kList + 4 * (i + 1)));
            }
        }
        // One message per planet that pops arrived at, highest planet first (docs/re/turn-reports.md section 4).
        if (any && report) {
            for (int planet = planets - 1; planet >= 0; --planet) {
                const auto i = static_cast<std::size_t>(planet);
                if (arrived[i] != 0) {
                    const int star = ts.planets.u8(planet, 2);
                    const int colony = ts.planets.i16(planet, 0);
                    const bool blocked = ts.stars.mask_has(star, kStarBlocked, p);
                    const bool own = colony != -1 && ts.colonies.u8(colony, 6) == 0 && ts.colonies.i8(colony, 0) == p;
                    report(p, planet, arrived[i], killed[i], blocked,
                           blocked ? SettlersLost::no
                           : !own  ? SettlersLost::colony_gone
                                   : (star == closed ? SettlersLost::star_closed : SettlersLost::no));
                }
            }
        }
    }
}

// Ships in orbit at an own colony (monsters anywhere) get the newest drive and are repaired.
void ships_refresh(TurnState& ts, const PerEmpire<int>& drive, const std::function<int(int, int)>& speed) {
    const EmpireLayout& lay = layout_of(ts.players);
    auto& sh = ts.ships;
    for (int s = 0; s < ts.num_ships; ++s) {
        const int owner = sh.i8(s, kShipOwner);
        const bool roaming = lay.from_guardian(owner);  // monsters are repaired wherever they are, in flight as well
        if (owner < 0 || (!roaming && sh.u8(s, kShipMode) != 0)) {
            continue;
        }
        if (lay.empire(owner)) {
            const int best = drive[static_cast<std::size_t>(owner)];
            const int old = sh.u8(s, kShipDrive);
            // A ship of a campaign's group keeps the drive its author gave it: none, or a better one than the empire
            // has. One that came along from an earlier map keeps a better one, too.
            const bool given =
                (ship_group(sh, s) >= 0 && (old == 0 || old > best)) || (ship_brought(sh, s) && old > best);
            if (old != best && !given) {
                OPENMOO2_LOG_TRACE("sim", "ship {} of empire {}: drive {} replaces drive {}", s, owner, best, old);
                const int hull = sh.u8(s, 0x10);
                sh.w8(s, kShipSpeed, sh.u8(s, kShipSpeed) - speed(old, hull) + speed(best, hull));
                sh.w8(s, kShipDrive, best);
            }
        }
        const int star = sh.i16(s, kShipStar);
        // The original reads the bit of a side that is no empire in the byte after the mask of the colonies.
        const auto at_home = [&] {
            return lay.empire(owner) ? ts.stars.mask_has(star, kStarColonies, owner)
                                     : bit(ts.stars.u8(star, kAfterColonies), lay.special_index(owner));
        };
        if (!roaming && (star < 0 || star >= ts.stars.count() || sh.u8(s, kShipKind) != 0 || !at_home())) {
            continue;
        }
        sh.w16(s, 0x7D, 0);
        sh.w16(s, 0x7B, 0);
        for (const int o : {0x6E, 0x6F, 0x70, 0x76, 0x77, 0x78, 0x79, 0x7A}) {
            sh.w8(s, o, 0);
        }
        for (int k = 0; k < 8; ++k) {
            sh.w8(s, 0x1F + 8 * k, sh.u8(s, 0x1E + 8 * k));
        }
    }
}

namespace {
constexpr int kPicks = 0x89F, kChangedPicks = 0x8BE, kPickCount = 31, kPicksChanged = 0x8DD, kPicksInUse = 0x8DE;
constexpr int kPickTechState = 0x155, kTechKnown = 3;

// The picks stored at +0x8BE become the empire's race picks.
void use_changed_picks(RecordTable& players, int p) {
    for (int k = 1; k < kPickCount; ++k) {  // byte 0, the government, stays
        players.w8(p, kPicks + k, players.u8(p, kChangedPicks + k));
    }
}
}  // namespace

void changed_picks_step(TurnState& ts) {
    for (int p = ts.num_players - 1; p >= 0; --p) {
        if (ts.players.u8(p, kPicksChanged) != 0 && ts.players.u8(p, kPicksInUse) == 0) {
            OPENMOO2_LOG_DEBUG("sim", "turn {}: empire {} uses its changed race picks", turn_text(ts.stardate), p);
            use_changed_picks(ts.players, p);
            ts.players.w8(p, kPicksInUse, 1);
        }
    }
}

void ai_changes_picks(RecordTable& players, int p) {
    if (players.u8(p, kPickTechState) == kTechKnown && players.u8(p, kPicksChanged) == 0) {
        OPENMOO2_LOG_DEBUG("sim", "computer empire {} changes its race picks", p);
        use_changed_picks(players, p);
        players.w8(p, kPicksChanged, 1);
    }
}

void star_hold_marks(TurnState& ts) {
    const EmpireLayout& lay = layout_of(ts.players);
    // Per star a bit per side with a ship in orbit or a colony.
    std::vector<std::uint32_t> here(static_cast<std::size_t>(ts.stars.count()), 0);
    for (int s = ts.num_ships - 1; s >= 0; --s) {
        const int star = ts.ships.i16(s, kShipStar);
        if (ts.ships.i8(s, kShipOwner) != -1 && ts.ships.u8(s, kShipMode) == 0 && star >= 0 &&
            star < ts.stars.count()) {
            here[static_cast<std::size_t>(star)] |= 1U << lay.side_slot(ts.ships.u8(s, kShipOwner));
        }
    }
    for (int c = ts.num_colonies - 1; c >= 0; --c) {
        if (ts.colonies.u8(c, 0) != 0xFF) {
            const int star = ts.planets.u8(ts.colonies.i16(c, 2), 2);
            if (star < ts.stars.count()) {
                here[static_cast<std::size_t>(star)] |= 1U << lay.side_slot(ts.colonies.u8(c, 0));
            }
        }
    }
    for (int star = std::min(ts.num_stars, ts.stars.count()) - 1; star >= 0; --star) {
        for (int p = ts.num_players - 1; p >= 0; --p) {
            const int hold = ts.stars.mask(star, kStarHold);
            if (bit(hold, p) && (here[static_cast<std::size_t>(star)] & ~(1U << p)) == 0) {
                OPENMOO2_LOG_TRACE("sim", "star {}: the hold mark of empire {} is cleared", star, p);
                ts.stars.set_mask(star, kStarHold, hold & ~(1 << p));
            }
        }
    }
}

}  // namespace openmoo2::sim
