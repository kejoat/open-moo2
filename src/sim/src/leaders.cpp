// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/leaders.hpp"

#include <algorithm>
#include <array>

#include "economy_internal.hpp"

namespace openmoo2::sim {
namespace {

using econ::s16;
using econ::s8;
using econ::td;

constexpr int kLeaders = kLeaderSlotCount;
// Leader record (docs/re/formats/save.md), own names.
constexpr int lExp = 0x24, lSpecial = 0x2A, lGift = 0x2E, lHireValue = 0x32, lAssigned = 0x35, lTimer = 0x37,
              lLevelChanged = 0x38, lStatus = 0x39, lEmployer = 0x3A;
constexpr int stNone = 0xFF, stDead = 0xFE, stIdle = 0, stAssigned = 1, stLimbo = 2, stOffered = 4, stMarooned = 5;
// Player record.
constexpr int oGovernment = 0x89F, oPickBig = 0x8B3, oPickSmall = 0x8B2, oPickFamous = 0x8BD, oPendingOffer = 0x5A1,
              oLastHire = 0xE6A, oHiredFlag = 0xE75, oControl = 0x28, oNoResearchFlag = 0x59D, oTreasury = 0x32;
// Star and ship records.
constexpr int sSpecial = 0x28, sLeader = 0x42, shOwner = 0x63, shLeader = 0x74;
// Skill bits: common word.
constexpr std::uint32_t kHeroA = 0x40, kHeroB = 0x80, kCostDouble = 0x100, kNoUpkeep = 0x200;
constexpr std::int64_t kNoLeader16 = 0xFFFF;

}  // namespace

int Leaders::level_of_experience(int exp, bool famous) const {
    const int e = s16(exp);
    for (int lvl = 0; lvl < 4; ++lvl) {
        if (e < r_.level_start[static_cast<std::size_t>(lvl + 1)]) {
            return lvl;
        }
    }
    return (e >= r_.level_start[5] && famous) ? 5 : 4;
}

bool Leaders::famous_of(int player) const {
    return s_.players.u8(player & 0xFF, oPickFamous) != 0;
}

int Leaders::officer_level(int lid) const {
    bool famous = false;
    if (lid != r_.no_famous_leader) {
        famous = famous_of(employer(lid));
    }
    return std::min(level_of_experience(experience(lid), famous), 5);
}

int Leaders::level_for_roll(int lid) const {
    if (employer(lid) == -1) {
        return std::min(level_of_experience(experience(lid), false), 5);
    }
    return officer_level(lid);
}

bool Leaders::counts_towards_limit(int lid) const {
    const int st = status(lid);
    return st == stIdle || st == stAssigned || st == stOffered || st == 3;
}

int Leaders::count_kind(int player, int k) const {
    int n = 0;
    for (int lid = 0; lid < kLeaders; ++lid) {
        if (employer(lid) == player && kind(lid) == k && counts_towards_limit(lid)) {
            ++n;
        }
    }
    return n;
}

int Leaders::offer_chance(int player) const {
    const int nship = count_kind(player, 0);
    const int ncol = count_kind(player, 1);
    const std::int64_t t = turns_played();
    if (t < r_.first_offer_turn) {
        return 0;
    }
    const std::int64_t last = s_.players.u16(player, oLastHire);
    const std::int64_t base = last == 0 ? t : ((s_.stardate - last) & 0xFFFF);
    int score = s16(base + 1);
    if (s_.players.u8(player, oPickBig) != 0) {
        score = s16(score + r_.chance_pick_big);
    }
    if (s_.players.u8(player, oPickSmall) != 0) {
        score = s16(score - r_.chance_pick_small);
    }
    for (int lid = 0; lid < kLeaders; ++lid) {
        const int lvl = level_for_roll(lid) + 1;
        if (employer(lid) == player && (status(lid) == stIdle || status(lid) == stAssigned)) {
            const std::uint32_t sk = skills(lid);
            if ((sk & kHeroA) != 0) {
                score = s16(score + lvl);
            } else if ((sk & kHeroB) != 0) {
                score = s16(score + td(lvl * r_.chance_hero_b_x10, 10));
            }
        }
    }
    const int den = std::max(nship + ncol + 1, 1);
    return td(s16(score), den);
}

bool Leaders::offer_candidate(int lid) const {
    return employer(lid) == -1 && lid != r_.never_offered[0] && lid != r_.never_offered[1] && status(lid) == stNone;
}

int Leaders::offer_pick(int player) {
    const int nship = count_kind(player, 0);
    const int ncol = count_kind(player, 1);
    int range = s16(td(turns_played(), r_.range_divisor)) + r_.range_base + s16(s_.num_players);
    if (s_.players.u8(player, oPickBig) != 0) {
        range += r_.range_pick_big;
    } else if (s_.players.u8(player, oPickSmall) != 0) {
        range = s16(range);
        range = (range - (range < 0 ? 1 : 0)) >> 1;
    }
    range = std::min(s16(range), static_cast<int>(r_.range_cap));
    int result = -1;
    int tries = 0;
    bool found = false;
    while (!found) {
        const int lid = s16(static_cast<std::int64_t>(s_.rng.rnd(static_cast<std::uint32_t>(std::max(range, 0)))) - 1);
        const int k = kind(lid);
        const bool room = (k == 0 && nship < r_.max_per_kind) || (k == 1 && ncol < r_.max_per_kind);
        if (room && offer_candidate(lid)) {
            found = true;
            result = lid;
        }
        ++tries;
        if (tries > r_.pick_tries) {
            found = true;
        }
    }
    return result;
}

int Leaders::offer_make(int player) {
    const int lid = offer_pick(player);
    s_.players.w8(player, oPendingOffer, lid);
    if (lid > -1) {
        s_.players.w16(player, oLastHire, s_.stardate);
        s_.leaders.w8(lid, lEmployer, player);
    }
    return lid;
}

void Leaders::offer_roll(int player) {
    const int chance = offer_chance(player);
    const int total = count_kind(player, 0) + count_kind(player, 1);
    if (total < r_.max_total) {
        const bool hit =
            chance > 0 &&
            s16(static_cast<std::int64_t>(s_.rng.rnd(static_cast<std::uint32_t>(r_.offer_roll))) - 1) < s16(chance);
        if (hit) {
            offer_make(player);
        }
    }
}

void Leaders::add_experience(int player, int lid, int amount) {
    const int before = level_for_roll(lid);
    const int e = s16(static_cast<std::int64_t>(experience(lid)) + amount);
    s_.leaders.w16(lid, lExp, e <= r_.max_experience ? e : r_.max_experience);
    const int after = level_for_roll(lid);
    if (after != before) {
        if (kind(lid) == 1 && assigned(lid) != -1) {
            effect(LeaderEffectKind::recalc_star, assigned(lid), player);
        }
        s_.leaders.w8(lid, lLevelChanged, 1);
    }
}

void Leaders::experience_pass() {
    for (int lid = 0; lid < kLeaders; ++lid) {
        if ((status(lid) == stIdle || status(lid) == stAssigned) && employer(lid) != -1) {
            add_experience(employer(lid), lid, 1);
        }
    }
}

void Leaders::reset_experience(int lid) {
    bool famous = false;
    const int e = employer(lid);
    if (e != -1) {
        famous = famous_of(e);
    }
    const int lvl = level_of_experience(experience(lid), famous);
    if (lvl + 1 < 6) {
        s_.leaders.w16(lid, lExp, r_.level_start[static_cast<std::size_t>(lvl + 1)]);
    }
}

void Leaders::release(int lid) {
    const int emp = employer(lid);
    reset_experience(lid);
    const int k = kind(lid);
    const int asg = assigned(lid);
    if (k == 1) {
        if (asg != -1) {
            if (status(lid) == stMarooned) {
                s_.stars.w8(asg, sSpecial, 0);
            }
            if (emp != -1 && s_.stars.i8(asg, sLeader + emp) == lid) {
                s_.stars.w8(asg, sLeader + emp, 0xFF);
            }
        }
    } else if (k == 0) {
        if (emp != -1 && asg != -1) {
            if (s_.ships.u8(asg, shOwner) == emp && s_.ships.i16(asg, shLeader) == lid) {
                s_.ships.w16(asg, shLeader, kNoLeader16);
            }
        }
    }
    s_.leaders.w8(lid, lTimer, 0);
    s_.leaders.w8(lid, lStatus, stNone);
    s_.leaders.w16(lid, lAssigned, kNoLeader16);
    s_.leaders.w8(lid, lEmployer, 0xFF);
}

void Leaders::timers() {
    for (int lid = 0; lid < kLeaders; ++lid) {
        const int st = status(lid);
        if (st == stOffered) {
            s_.leaders.w8(lid, lTimer, s_.leaders.u8(lid, lTimer) + 1);
            if (s_.leaders.i8(lid, lTimer) > r_.offer_lifetime) {
                release(lid);
            }
        } else if (st == stAssigned && s_.leaders.i8(lid, lTimer) > 0) {
            s_.leaders.w8(lid, lTimer, s_.leaders.u8(lid, lTimer) - 1);
            if (s_.leaders.u8(lid, lTimer) == 0 && kind(lid) == 1) {
                effect(LeaderEffectKind::recalc_star, assigned(lid), employer(lid));
            }
        }
    }
}

void Leaders::unassign(int lid) {
    const int emp = employer(lid);
    const int asg = assigned(lid);
    const int k = kind(lid);
    if (asg != -1 && status(lid) != stMarooned) {
        if (k == 0) {
            if (lid == s_.ships.i16(asg, shLeader)) {
                s_.ships.w16(asg, shLeader, kNoLeader16);
            }
        } else if (k == 1) {
            s_.stars.w8(asg, sLeader + emp, 0xFF);
        }
    }
    s_.leaders.w8(lid, lStatus, stIdle);
    s_.leaders.w8(lid, lTimer, 0);
    s_.leaders.w16(lid, lAssigned, kNoLeader16);
    if (kind(lid) == 1) {
        effect(LeaderEffectKind::recalc_empire, emp);
    }
}

void Leaders::die(int lid) {
    const int asg = assigned(lid);
    const int emp = employer(lid);
    const int k = kind(lid);
    if (asg > -1) {
        if (k == 1) {
            if (emp > -1 && emp < 8) {
                s_.stars.w8(asg, sLeader + emp, 0xFF);
            }
        } else {
            s_.ships.w16(asg, shLeader, kNoLeader16);
        }
    }
    s_.leaders.w8(lid, lStatus, stDead);
    s_.leaders.w8(lid, lTimer, 0);
    s_.leaders.w16(lid, lAssigned, kNoLeader16);
    if (kind(lid) == 1) {
        effect(LeaderEffectKind::recalc_empire, emp);
    }
}

void Leaders::clear_limbo() {
    for (int lid = 0; lid < kLeaders; ++lid) {
        if (status(lid) == stLimbo) {
            s_.leaders.w8(lid, lStatus, stIdle);
            s_.leaders.w8(lid, lTimer, 0);
        }
    }
}

void Leaders::gift_techs(int player, int lid) {
    if (lid == r_.gov_gift_leader) {
        const int cls = td(s8(s_.players.u8(player, oGovernment)), 2) & 0xFF;
        const int tech = cls < 4 ? r_.gov_gift_tech[static_cast<std::size_t>(cls)] : 0;
        if (may_gain(player, tech)) {
            effect(LeaderEffectKind::gain_tech, player, tech);
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            const int t = s_.leaders.u8(lid, lGift + i);
            if (t != 0 && may_gain(player, t)) {
                effect(LeaderEffectKind::gain_tech, player, t);
            }
        }
    }
    if (kind(lid) == 0 && (s_.leaders.u32(lid, lSpecial) & 0x30U) != 0) {
        s_.players.w8(player, oHiredFlag, 1);
    }
}

void Leaders::commit(int lid, int player, bool hire) {
    int oldest = -1;
    int age = 0;
    int n = 0;
    const int k = kind(lid);
    for (int i = 0; i < kLeaders; ++i) {
        if (i != lid && employer(i) == player && status(i) != stDead && status(i) != stNone && kind(i) == k) {
            if (status(i) == stOffered && s_.leaders.i8(i, lTimer) > age) {
                age = s_.leaders.i8(i, lTimer);
                oldest = i;
            }
            ++n;
        }
    }
    if (n == r_.max_per_kind) {
        if (oldest == -1) {
            return;
        }
        release(oldest);
    }
    s_.leaders.w8(lid, lTimer, 0);
    s_.leaders.w8(lid, lEmployer, player);
    s_.leaders.w8(lid, lStatus, hire ? stIdle : stOffered);
    if (hire) {
        gift_techs(player, lid);
    }
    if (kind(lid) == 1) {
        effect(LeaderEffectKind::recalc_empire, player);
    }
}

void Leaders::assign_colony(int player, int lid, int star, int travel) {
    const int prev = s_.stars.i8(star, sLeader + player);
    if (prev >= 0 && prev < kLeaders) {
        s_.leaders.w8(prev, lTimer, 0);
        s_.leaders.w8(prev, lStatus, stIdle);
        s_.leaders.w16(prev, lAssigned, kNoLeader16);
    }
    const int old = assigned(lid);
    if (old > -1) {
        s_.stars.w8(old, sLeader + player, 0xFF);
    }
    s_.leaders.w16(lid, lAssigned, star);
    s_.leaders.w8(lid, lTimer, travel);
    s_.leaders.w8(lid, lStatus, stAssigned);
    s_.stars.w8(star, sLeader + player, lid);
}

void Leaders::assign_ship(int lid, int ship, int travel) {
    const int prev = s_.ships.i16(ship, shLeader);
    if (prev > -1 && prev < kLeaders) {
        s_.leaders.w8(prev, lStatus, stIdle);
        s_.leaders.w16(prev, lAssigned, kNoLeader16);
        s_.leaders.w8(prev, lTimer, 0);
    }
    const int old = assigned(lid);
    if (old > -1) {
        s_.ships.w16(old, shLeader, kNoLeader16);
    }
    s_.leaders.w8(lid, lStatus, stAssigned);
    s_.leaders.w8(lid, lTimer, travel);
    s_.leaders.w16(lid, lAssigned, ship);
    s_.ships.w16(ship, shLeader, lid);
}

int Leaders::famous_bonus(int player) const {
    int best = 0;
    for (int lid = 0; lid < kLeaders; ++lid) {
        if (employer(lid) == player && (status(lid) == stIdle || status(lid) == stAssigned)) {
            const std::uint32_t sk = skills(lid);
            if ((sk & kHeroA) != 0) {
                best = std::max(best, s16(td((officer_level(lid) + 1) * r_.hero_value_a, r_.hero_divisor)));
            } else if ((sk & kHeroB) != 0) {
                best = std::max(best, s16(td((officer_level(lid) + 1) * r_.hero_value_b, r_.hero_divisor)));
            }
        }
    }
    return best;
}

int Leaders::officer_cost(int player, int lid) const {
    const int level = std::min(level_of_experience(experience(lid), false), 5);
    int cost = s16(static_cast<std::int64_t>(s16(s_.leaders.u16(lid, lHireValue))) * ((level + 1) * r_.cost_scale));
    const int bonus = famous_bonus(player);
    const std::uint32_t sk = skills(lid);
    if ((sk & (kCostDouble | kNoUpkeep)) != 0) {
        cost = s16(cost * 2);
    }
    return std::max(cost - bonus, 0);
}

bool Leaders::ai_wants_leader(int player, int lid) const {
    const auto b = [&](int off, int mask) { return (s_.leaders.u8(lid, off) & mask) != 0; };
    if (b(0x27, 0x03)) {
        return true;
    }
    if (b(0x27, 0x30) && s_.players.u8(player, oNoResearchFlag) == 0) {
        return true;
    }
    if (b(0x27, 0xC0) || b(0x28, 0x03)) {
        return true;
    }
    if (b(0x26, 0xC3) || b(0x27, 0x0C)) {
        return true;
    }
    if (b(0x28, 0x0C) && s_.players.u8(player, oPickSmall) == 0) {
        return true;
    }
    return kind(lid) == 0 && (b(0x2B, 0xC0) || b(0x2A, 0xC0));
}

bool Leaders::rescue_marooned(int star, int player) {
    bool room = false;
    bool found = false;
    int freed = -1;
    int found_lid = -1;
    for (int lid = 0; lid < kLeaders && !found; ++lid) {
        if (status(lid) == stMarooned && assigned(lid) == star) {
            const int n = kind(lid) == 0 ? count_kind(player, 0) : count_kind(player, 1);
            found = true;
            if (n < r_.max_per_kind) {
                room = true;
                found_lid = lid;
            } else {
                freed = lid;
            }
        }
    }
    if (freed != -1) {
        release(freed);
    } else if (found && room) {
        s_.leaders.w8(found_lid, lEmployer, player);
        s_.leaders.w16(found_lid, lAssigned, kNoLeader16);
        commit(found_lid, player, true);
        unassign(found_lid);
    }
    return room;
}

void Leaders::ai_offers() {
    for (int p = s_.num_players - 1; p >= 0; --p) {
        if (s_.players.u8(p, oControl) == 100) {
            continue;
        }
        const int lid = s_.players.i8(p, oPendingOffer);
        if (lid != -1) {
            bool hire = false;
            if (ai_wants_leader(p, lid)) {
                const int cost = s16(officer_cost(p, lid));
                const std::int64_t treasury = static_cast<std::int32_t>(s_.players.u32(p, oTreasury));
                if (cost + r_.ai_hire_margin < treasury) {
                    hire = true;
                    s_.players.w32(p, oTreasury, treasury - cost);
                }
            }
            commit(lid, p, hire);
        }
        s_.players.w8(p, oPendingOffer, 0xFF);
    }
    for (int i = s_.num_stars - 1; i >= 0; --i) {
        const int sp = s_.stars.i8(i, sSpecial);
        if (sp >= 0x50 && sp < 0x5A) {
            const int p = sp - 0x50;
            if (s_.players.u8(p, oControl) != 100) {
                rescue_marooned(i, p);
            }
        }
    }
}

void Leaders::initial_offers() {
    std::array<bool, kLeaders> used{};
    std::array<int, kLeaders> perm{};
    const auto shuffle = [&](int swaps, int range) {
        for (int i = 0; i < kLeaders; ++i) {
            perm[static_cast<std::size_t>(i)] = i;
        }
        for (int i = 0; i < swaps; ++i) {
            const int a = static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(range))) - 1;
            const int b = static_cast<int>(s_.rng.rnd(static_cast<std::uint32_t>(range))) - 1;
            if (a != b) {
                std::swap(perm[static_cast<std::size_t>(a)], perm[static_cast<std::size_t>(b)]);
            }
        }
    };
    const auto offer = [&](int lid, int p) {
        s_.leaders.w8(lid, lStatus, stOffered);
        s_.leaders.w8(lid, lEmployer, p);
        used[static_cast<std::size_t>(lid)] = true;
    };
    shuffle(r_.shuffle_a_swaps, r_.shuffle_a_range);
    int k = 0;
    for (int p = 0; p < s_.num_players; ++p) {
        if (s_.players.u8(p, oPickSmall) != 0) {
            offer(perm[static_cast<std::size_t>(k)], p);
            ++k;
        }
    }
    shuffle(r_.shuffle_b_swaps, r_.shuffle_b_range);
    for (int p = 0; p < s_.num_players; ++p) {
        if (s_.players.u8(p, oPickSmall) == 0) {
            for (int n = 0; n < r_.offers_per_empire; ++n) {
                k = 0;
                while (k < kLeaders && used[static_cast<std::size_t>(perm[static_cast<std::size_t>(k)])]) {
                    ++k;
                }
                if (k < kLeaders) {
                    offer(perm[static_cast<std::size_t>(k)], p);
                }
            }
        }
    }
}

void Leaders::turn() {
    ai_offers();
    experience_pass();
    timers();
    for (int p = 0; p < s_.num_players; ++p) {
        offer_roll(p);
    }
}

}  // namespace openmoo2::sim
