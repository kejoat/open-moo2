// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders' rules on the record tables (leaders.hpp): experience and levels, offers and hiring, assignment to ships
// and star systems, timers, death, and the computer players' hiring. Draws are in the original's order.
#include "openmoo2/sim/leaders.hpp"

#include <algorithm>
#include <array>

#include "economy_internal.hpp"
#include "leader_service.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/kept16.hpp"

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
              oLastHire = 0xE6A, oHiredFlag = 0xE75, oControl = 0x28, oOut = 0x24, oNoResearchFlag = 0x59D,
              oTreasury = 0x32;
// Star and ship records.
constexpr int sSpecial = 0x28, sLeader = 0x42, shOwner = 0x63, shLeader = 0x74;
constexpr int kMaroonedLeader = 3;  // the kind of find (star special 80 + empire with 8 empires)
// Kinds: 0 = ship officer, 1 = colony leader. Status 3 has no name here.
// Skill bits: common word.
constexpr std::uint32_t kHeroA = 0x40, kHeroB = 0x80, kCostDouble = 0x100, kNoUpkeep = 0x200;
constexpr std::int64_t kNoLeader16 = 0xFFFF;

}  // namespace

// Level 0..4 by the level thresholds; 5 only for the famous pick.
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

// Level used in rolls: without the famous bonus while nobody employs the leader.
int Leaders::level_for_roll(int lid) const {
    if (employer(lid) == -1) {
        return std::min(level_of_experience(experience(lid), false), 5);
    }
    return officer_level(lid);
}

// Idle, assigned, offered (and status 3) occupy one of the empire's places of the leader's kind.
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

// Chance in percent-like points that a leader offers this turn: the turns since the last one, picks and hero skills,
// divided by the number of leaders already there.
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
    return employer(lid) == -1 && lid != r_.never_offered[0] && lid != r_.never_offered[1] && status(lid) == stNone &&
           !leader_reserved(s_.players, lid);
}

// A random candidate of a kind the empire has room for; the range of leader ids grows with the game. -1 after too many
// tries.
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
    OPENMOO2_LOG_DEBUG("sim", "empire {}: leader {} offers to serve", player, lid);
    s_.players.w8(player, oPendingOffer, lid);
    if (lid > -1) {
        s_.players.w16(player, oLastHire, s_.stardate);
        s_.leaders.w8(lid, lEmployer, player);
    }
    return lid;
}

// Offers to an empire that is out of the game: whoever waited for an answer nobody can give is free again. Those on its
// list go when their time is over, as always.
void Leaders::take_offers_back(int player) {
    for (int lid = 0; lid < kLeaders; ++lid) {
        if (employer(lid) == player && status(lid) == stNone) {
            OPENMOO2_LOG_DEBUG("sim", "leader {} waited for the fallen empire {} and is free again", lid, player);
            s_.leaders.w8(lid, lEmployer, 0xFF);
        }
    }
    s_.players.w8(player, oPendingOffer, 0xFF);
}

void Leaders::offer_roll(int player) {
    if (r_.fix_no_offers_to_fallen && s_.players.u8(player, oOut) != 0) {
        take_offers_back(player);
        return;
    }
    const int chance = offer_chance(player);
    const int total = count_kind(player, 0) + count_kind(player, 1);
    OPENMOO2_LOG_TRACE("sim", "empire {}: leader offer chance {}, {} leaders", player, chance, total);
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
        OPENMOO2_LOG_DEBUG("sim", "empire {}: leader {} is now level {} (was {})", player, lid, after, before);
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

// Sets the experience to the start of the next level (a released leader comes back better).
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

// The leader leaves the empire, the ship or the star and can be offered again.
void Leaders::release(int lid) {
    const int emp = employer(lid);
    OPENMOO2_LOG_DEBUG("sim", "leader {} is released by empire {}", lid, emp);
    if (constexpr int kLastServing = 3; status(lid) >= 0 && status(lid) <= kLastServing) {
        note_let_go(s_.players, emp, lid);  // a campaign (#2488)
    }
    reset_experience(lid);
    const int k = kind(lid);
    const int asg = assigned(lid);
    if (k == 1) {
        if (asg != -1) {
            if (status(lid) == stMarooned) {
                s_.stars.w8(asg, sSpecial, 0);
            }
            if (emp != -1 && s_.stars.i8_of(asg, sLeader, emp) == lid) {
                s_.stars.w8_of(asg, sLeader, emp, 0xFF);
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
    if (r_.fix_gone_stays_gone && k == 0) {
        leave_every_ship(s_.ships, lid);  // also one that an enemy has captured with him on the way
    }
}

// Offers run out after their lifetime; assigned leaders count down their travel time.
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
    if (r_.fix_gone_stays_gone && stays_gone(s_.leaders, s_.ships, lid)) {
        return;
    }
    const int emp = employer(lid);
    const int asg = assigned(lid);
    const int k = kind(lid);
    OPENMOO2_LOG_DEBUG("sim", "leader {} of empire {} is unassigned (from {})", lid, emp, asg);
    if (asg != -1 && status(lid) != stMarooned) {
        if (k == 0) {
            if (lid == s_.ships.i16(asg, shLeader)) {
                s_.ships.w16(asg, shLeader, kNoLeader16);
            }
        } else if (k == 1) {
            s_.stars.w8_of(asg, sLeader, emp, 0xFF);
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
    if (r_.fix_gone_stays_gone && stays_gone(s_.leaders, s_.ships, lid)) {
        return;
    }
    const int asg = assigned(lid);
    const int emp = employer(lid);
    const int k = kind(lid);
    OPENMOO2_LOG_DEBUG("sim", "leader {} of empire {} dies", lid, emp);
    if (asg > -1) {
        if (k == 1) {
            if (layout_of(s_.players).empire(emp)) {
                s_.stars.w8_of(asg, sLeader, emp, 0xFF);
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

// The technologies a hired leader brings; leader `gov_gift_leader` gives one by the government instead.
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

// Whether `commit` can place the leader: a place of his kind is free, or an older offer can go.
bool Leaders::finds_place(int lid, int player) const {
    int n = 0;
    bool older = false;
    for (int i = 0; i < kLeaders; ++i) {
        if (i != lid && employer(i) == player && status(i) != stDead && status(i) != stNone && kind(i) == kind(lid)) {
            older = older || (status(i) == stOffered && s_.leaders.i8(i, lTimer) > 0);
            ++n;
        }
    }
    // More than the limit can serve only in a game whose limit was lowered (LeaderRules::limited_per_kind).
    const bool room = r_.limited_per_kind ? n < r_.max_per_kind : n != r_.max_per_kind;
    return room || older;
}

// A game with its own numbers can hold an offer that the screen's places have no room for: saved before a mod's limit
// was narrowed, or from a start with many offers. Its answer must never cost money without a leader (#2117). With the
// shipped numbers `commit` does what the original does.
bool Leaders::own_limits() const {
    return r_.stop_sums || r_.limited_per_kind;
}

// Whether the empire can take the leader (`hire`) or keep the offer. With own numbers: fewer serve than there are
// places; an offer that stays needs a place in the list as well.
bool Leaders::has_place(int lid, int player, bool hire) const {
    if (!own_limits()) {
        return true;
    }
    int serving = 0;
    for (int i = 0; i < kLeaders; ++i) {
        if (i != lid && employer(i) == player && status(i) != stDead && status(i) != stNone && status(i) != stOffered &&
            kind(i) == kind(lid)) {
            ++serving;
        }
    }
    return serving < r_.max_per_kind && (hire || finds_place(lid, player));
}

// The leader who waited for an answer that has no place is nobody's again, as before the offer.
void Leaders::withdraw_offer(int lid, int player) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: no place for leader {}, he is free again", player, lid);
    s_.leaders.w8(lid, lEmployer, 0xFF);
    s_.players.w8(player, oPendingOffer, 0xFF);
}

void Leaders::withdraw_if_full(int player, bool discovery) {
    const int waiting = s_.players.i8(player, oPendingOffer);
    if (waiting < 0 || waiting >= kLeaders || employer(waiting) != player || status(waiting) != stNone ||
        finds_place(waiting, player)) {
        return;
    }
    if (discovery) {
        release(waiting);  // the discovery rule also advances experience
        s_.players.w8(player, oPendingOffer, 0xFF);
    } else {
        withdraw_offer(waiting, player);
    }
}

// The answer to an offer: hired, or kept as an offer. A full kind first drops its oldest offer.
bool Leaders::commit(int lid, int player, bool hire) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: leader {} is {}", player, lid, hire ? "hired" : "kept as an offer");
    if (!has_place(lid, player, hire)) {
        OPENMOO2_LOG_DEBUG("sim", "empire {}: no place for leader {}", player, lid);
        return false;
    }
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
    // Own numbers: hiring from the list takes no further place (has_place has looked), so no offer goes.
    const bool listed = own_limits() && hire && status(lid) == stOffered;
    if (!listed && (n == r_.max_per_kind || (own_limits() && n > r_.max_per_kind))) {
        if (oldest != -1) {
            release(oldest);
        } else if (!(own_limits() && hire)) {
            OPENMOO2_LOG_DEBUG("sim", "empire {}: no place for leader {} and no older offer to drop", player, lid);
            return false;
        }  // else one of the places is free: offers of this turn do not keep him out
    }
    s_.leaders.w8(lid, lTimer, 0);
    s_.leaders.w8(lid, lEmployer, player);
    s_.leaders.w8(lid, lStatus, hire ? stIdle : stOffered);
    if (r_.fix_only_serving) {
        s_.leaders.w8(lid, lLevelChanged, 0);  // a level gained in the service of somebody else is no news here
    }
    if (hire) {
        note_hired(s_.players, player, lid);
        gift_techs(player, lid);
    }
    if (kind(lid) == 1) {
        effect(LeaderEffectKind::recalc_empire, player);
    }
    return true;
}

// Assignment to a star system or a ship: the one who was there and the old place are freed.
void Leaders::assign_colony(int player, int lid, int star, int travel) {
    OPENMOO2_LOG_DEBUG("sim", "empire {}: leader {} to star {}, {} turns", player, lid, star, travel);
    const int prev = s_.stars.i8_of(star, sLeader, player);
    if (prev >= 0 && prev < kLeaders && !(r_.fix_gone_stays_gone && !leader_serves(s_.leaders, prev))) {
        s_.leaders.w8(prev, lTimer, 0);
        s_.leaders.w8(prev, lStatus, stIdle);
        s_.leaders.w16(prev, lAssigned, kNoLeader16);
    }
    const int old = assigned(lid);
    if (old > -1) {
        s_.stars.w8_of(old, sLeader, player, 0xFF);
    }
    s_.leaders.w16(lid, lAssigned, star);
    s_.leaders.w8(lid, lTimer, travel);
    s_.leaders.w8(lid, lStatus, stAssigned);
    s_.stars.w8_of(star, sLeader, player, lid);
}

void Leaders::assign_ship(int lid, int ship, int travel) {
    OPENMOO2_LOG_DEBUG("sim", "leader {} to ship {}, {} turns", lid, ship, travel);
    const int prev = s_.ships.i16(ship, shLeader);
    if (prev > -1 && prev < kLeaders && !(r_.fix_gone_stays_gone && stays_gone(s_.leaders, s_.ships, prev))) {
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

// Hire discount of the empire's best famous-hero leader, and the hire cost of a leader for this empire.
int Leaders::famous_bonus(int player) const {
    int best = 0;
    for (int lid = 0; lid < kLeaders; ++lid) {
        if (employer(lid) == player && (status(lid) == stIdle || status(lid) == stAssigned)) {
            const std::uint32_t sk = skills(lid);
            if ((sk & kHeroA) != 0) {
                best = std::max<int>(
                    best, kept16(r_.stop_sums, td((officer_level(lid) + 1) * r_.hero_value_a, r_.hero_divisor)));
            } else if ((sk & kHeroB) != 0) {
                best = std::max<int>(
                    best, kept16(r_.stop_sums, td((officer_level(lid) + 1) * r_.hero_value_b, r_.hero_divisor)));
            }
        }
    }
    return best;
}

int Leaders::officer_cost(int player, int lid) const {
    const int level = std::min(level_of_experience(experience(lid), false), 5);
    int cost = kept16(r_.stop_sums,
                      static_cast<std::int64_t>(s16(s_.leaders.u16(lid, lHireValue))) * ((level + 1) * r_.cost_scale));
    const int bonus = famous_bonus(player);
    const std::uint32_t sk = skills(lid);
    if ((sk & (kCostDouble | kNoUpkeep)) != 0) {
        cost = kept16(r_.stop_sums, cost * 2);
    }
    return std::max(cost - bonus, 0);
}

// The computer player takes a leader with one of the skills it values (skill bytes 0x26..0x2B).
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

// A marooned leader at the star joins the finder, or is released when there is no room; true when it joins.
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
        OPENMOO2_LOG_DEBUG("sim", "empire {}: no room for marooned leader {} at star {}", player, freed, star);
        release(freed);
    } else if (found && room) {
        OPENMOO2_LOG_DEBUG("sim", "empire {}: marooned leader {} at star {} is rescued", player, found_lid, star);
        s_.leaders.w8(found_lid, lEmployer, player);
        s_.leaders.w16(found_lid, lAssigned, kNoLeader16);
        commit(found_lid, player, true);
        unassign(found_lid);
        if (r_.fix_discovery_first) {
            withdraw_if_full(player, true);
        }
    }
    return room;
}

// Whether nobody may join this empire any more, because it is beaten and the repair is on.
bool Leaders::out_of_game(int player) const {
    return r_.fix_no_offers_to_fallen && player >= 0 && player < s_.num_players && s_.players.u8(player, oOut) != 0;
}

// The finds at the stars are given out before the empires without a colony leave the game, so a star's mark may name
// one that is beaten: in the original it takes the hero there, who is lost to everybody (#1438). Here he goes to the
// free leaders, also when a save has him in the service of a beaten empire already.
void Leaders::free_heroes_of_fallen() {
    const EmpireLayout& lay = layout_of(s_.players);
    for (int lid = 0; lid < kLeaders; ++lid) {
        const int star = assigned(lid);
        const bool waits = status(lid) == stMarooned && star >= 0 && star < s_.num_stars;
        const int mark = waits ? s_.stars.i8(star, sSpecial) : 0;
        // No special left at his star: the mark of a beaten human went with the next turn, and nobody can find him.
        const bool found = waits && (EmpireLayout::is_find(mark)
                                         ? lay.find_kind(mark) == kMaroonedLeader && out_of_game(lay.finder(mark))
                                         : mark == 0);
        if (found || (status(lid) <= stLimbo && out_of_game(employer(lid)))) {
            OPENMOO2_LOG_DEBUG("sim", "leader {} waits for or serves a beaten empire and is free", lid);
            release(lid);
        }
    }
}

// Computer players answer their pending offers and pick up marooned leaders (star special 0x50 + empire).
void Leaders::ai_offers() {
    if (r_.fix_no_offers_to_fallen) {
        free_heroes_of_fallen();
    }
    for (int p = s_.num_players - 1; p >= 0; --p) {
        const int lid = s_.players.i8(p, oPendingOffer);
        if (s_.players.u8(p, oControl) == 100) {
            // An offer without a place that no box has answered (leader_offer_prompt).
            if (lid >= 0 && lid < kLeaders && employer(lid) == p && status(lid) == stNone && !has_place(lid, p, true)) {
                withdraw_offer(lid, p);
            }
            continue;
        }
        if (lid != -1) {
            bool hire = false;
            if (has_place(lid, p, true) && ai_wants_leader(p, lid)) {
                const int cost = s16(officer_cost(p, lid));
                const std::int64_t treasury = static_cast<std::int32_t>(s_.players.u32(p, oTreasury));
                if (cost + r_.ai_hire_margin < treasury) {
                    hire = true;
                    s_.players.w32(p, oTreasury, treasury - cost);
                }
            }
            OPENMOO2_LOG_DEBUG("sim", "computer empire {}: offer of leader {}: hire {}", p, lid, hire);
            commit(lid, p, hire);
            if (own_limits() && status(lid) == stNone && employer(lid) == p) {
                withdraw_offer(lid, p);
            }
        }
        s_.players.w8(p, oPendingOffer, 0xFF);
    }
    const EmpireLayout& lay = layout_of(s_.players);
    for (int i = s_.num_stars - 1; i >= 0; --i) {
        const int sp = s_.stars.i8(i, sSpecial);
        if (EmpireLayout::is_find(sp) && lay.find_kind(sp) == kMaroonedLeader) {
            const int p = lay.finder(sp);
            if (s_.players.u8(p, oControl) != 100) {
                rescue_marooned(i, p);
            }
        }
    }
}

// Game start: empires with the pick of +0x8B2 get one offer from a first shuffle, the others several from a second.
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
    // Offers given here, by empire and kind: a mod's many offers must not be more than the screen shows (#2117).
    std::array<std::array<int, 2>, 256> given{};
    const auto has_room = [&](int lid, int p) {
        const auto& g = given[static_cast<std::size_t>(p)];
        const int of_kind = kind(lid);
        return of_kind > 1 || (g[static_cast<std::size_t>(of_kind)] < r_.max_per_kind && g[0] + g[1] < r_.max_total);
    };
    const auto offer = [&](int lid, int p) {
        if (const int of_kind = kind(lid); of_kind <= 1) {
            ++given[static_cast<std::size_t>(p)][static_cast<std::size_t>(of_kind)];
        }
        OPENMOO2_LOG_DEBUG("sim", "empire {}: leader {} is offered at the start", p, lid);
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
                while (k < kLeaders && (used[static_cast<std::size_t>(perm[static_cast<std::size_t>(k)])] ||
                                        !has_room(perm[static_cast<std::size_t>(k)], p))) {
                    ++k;
                }
                if (k < kLeaders) {
                    offer(perm[static_cast<std::size_t>(k)], p);
                }
            }
        }
    }
}

// The leaders' part of a turn.
void Leaders::turn() {
    OPENMOO2_LOG_TRACE("sim", "leader turn for {} empires", s_.num_players);
    ai_offers();
    experience_pass();
    timers();
    for (int p = 0; p < s_.num_players; ++p) {
        offer_roll(p);
    }
}

namespace {
// Points of the 54 leader skills for the hire value (docs/re/leaders.md section 9; entries 2 and 3 depend on the kind).
constexpr std::array<int, 54> kSkillPoints{2, 4, 3, 6, 1, 2, 3, 6, 2, 4, 2, 4, 3, 6, 3, 6, 3, 6,
                                           2, 4, 4, 8, 1, 2, 3, 6, 2, 4, 1, 2, 1, 2, 2, 4, 3, 6,
                                           2, 4, 3, 6, 1, 2, 4, 8, 3, 6, 2, 4, 2, 4, 2, 4, 3, 6};
}  // namespace

int leader_hire_value(const RecordTable& leaders, int record, const LeaderRules& rules, const ResearchRules& research) {
    constexpr int kKind = 0x23, kCommon = 0x26, kSpecial = 0x2A, kGift = 0x2E;
    const int kind = leaders.u8(record, kKind);
    const std::uint32_t common = leaders.u32(record, kCommon);
    const std::uint32_t special = leaders.u32(record, kSpecial);
    int sum = 0;
    for (std::size_t k = 0; k < kLeaderSkillCount; ++k) {
        const auto& row = rules.skills[k];
        const auto mask = static_cast<std::uint32_t>(row[1]);
        const bool has = row[0] == 0
                             ? (common & mask) != 0
                             : ((row[0] == 1 && kind == 0) || (row[0] == 2 && kind == 1)) && (special & mask) != 0;
        if (!has) {
            continue;
        }
        int points = kSkillPoints[k];
        if (k == 2 || k == 3) {
            points = (k == 2 ? 3 : 6) / (kind == 0 ? 1 : 3);
        }
        sum += points;
    }
    for (int t = 0; t < 3; ++t) {
        const int app = leaders.u8(record, kGift + t);
        if (app == 0 || app >= kResearchApps) {
            continue;
        }
        const int field = research.app_field[static_cast<std::size_t>(app)];
        if (field < 0) {
            sum = 1;  // quirk: a technology of no field sets the sum to 1 instead of adding 1
            continue;
        }
        constexpr int kCheap = 1000, kDear = 5000;
        const int cost = research.field_cost[static_cast<std::size_t>(field)];
        sum += cost < kCheap ? 1 : (cost < kDear ? 3 : 4);
    }
    return sum;
}

std::array<std::uint32_t, 2> leader_skill_bits(const LeaderRules& rules) noexcept {
    std::array<std::uint32_t, 2> out{};
    for (std::size_t k = 0; k < kLeaderSkillCount; ++k) {
        out[rules.skills[k][0] == 0 ? 0 : 1] |= static_cast<std::uint32_t>(rules.skills[k][1]);
    }
    return out;
}

}  // namespace openmoo2::sim
