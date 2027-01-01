// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The random events: who may be hit, how an event is created and what each kind does per turn.
#include "openmoo2/sim/events.hpp"

#include <algorithm>

#include "economy_internal.hpp"
#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
namespace {

using econ::s16;
using econ::s8;
using econ::td;

// Field offsets of stars, colonies, planets, players and ships used here.
// Own-name offsets (docs/re/formats/save.md part 4).
constexpr int starOwner = 0x14, starMask = 0x38;
constexpr int colOwner = 0, colPlanet = 2, colDead = 6, colPop = 0x0A, colBuildings = 0x136, colFlag = 0x13F;
constexpr int plColony = 0, plStar = 2, plType = 8, plRich = 0x0A, plFood = 0x0B;
constexpr int pElim = 0x24, pTreasury = 0x32, pThreat = 0x36, pStrength = 0x3C, pPop = 0xA6, pResearchAcc = 0x1EB,
              pResearchTarget = 0x321, pContact = 0x584, pTreaty = 0x627, pPollutionProof = 0x8B6,
              pEventLuckPick = 0x8B9, pEventLuckCount = 0xE73, pBreakthrough = 0x30;
constexpr int shOwner = 0x63, shMode = 0x64, shStar = 0x65, shCount = 0x10, shLeader = 0x74;

[[nodiscard]] constexpr int u16(std::int64_t v) noexcept {
    return static_cast<int>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(v)));
}

}  // namespace

// ---- event_luck races ----

// The lucky empires count the turns since their last lucky event.
void Events::event_luck_tick() {
    for (int p = 0; p < w_.num_players; ++p) {
        if (w_.players.u8(p, pElim) == 0 && w_.players.u8(p, pEventLuckPick) == 1) {
            w_.players.w16(p, pEventLuckCount, w_.players.u16(p, pEventLuckCount) + 1);
        }
    }
}

// The chance divisor, by the two game options (random events, attacks of race 13).
int Events::event_luck_divisor() const {
    return r_
        .event_luck_divisor[static_cast<std::size_t>((w_.opt_events != 0 ? 2 : 0) + (w_.opt_invaders != 0 ? 1 : 0))];
}

// The first lucky empire whose counter wins the roll, -1 none; its counter starts again.
int Events::event_luck_roll() {
    const int d = event_luck_divisor();
    int res = -1;
    for (int p = 0; p < w_.num_players && res == -1; ++p) {
        if (w_.players.u8(p, pElim) == 0 && w_.players.u8(p, pEventLuckPick) == 1) {
            if (rnd(r_.event_luck_roll) <= td(w_.players.i16(p, pEventLuckCount), d)) {
                w_.players.w16(p, pEventLuckCount, 0);
                res = p;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "events: lucky empire roll gives {}", res);
    return res;
}

// ---- slot queries ----

// Slot queries: an event counts for an empire, colony or star while it is not free or done.
bool Events::player_has_bad_event(int p) const {
    for (int k = 0; k < kEventKinds; ++k) {
        const int s = st(k);
        if (s != 0 && s != 3 && s8(subj(k)) == p && r_.good[static_cast<std::size_t>(k)] == 0) {
            return true;
        }
    }
    return false;
}

bool Events::slot9_running() const {
    const int s = st(9);
    // The event running on a colony or on its star, -1 none.
    return s == 2 || s == 4 || s == 6;
}

int Events::colony_event(int c) const {
    for (const int k : {2, 16, 17}) {
        if (active(k) && c == tgt(k)) {
            return k;
        }
    }
    const int star = col_star(c);
    for (const int k : {25, 14, 24}) {
        if (active(k) && star == tgt(k)) {
            return k;
        }
    }
    return -1;
}

int Events::star_event(int star) const {
    for (const int k : {2, 16, 17}) {
        if (active(k) && col_star(tgt(k)) == star) {
            return k;
        }
    }
    for (const int k : {25, 14, 24}) {
        if (active(k) && star == tgt(k)) {
            return k;
        }
    }
    return -1;
}

// A colony is gone: its events end; a star event only when fewer than two empires see the star.
void Events::clear_events_of_colony(int c) {
    OPENMOO2_LOG_TRACE("sim", "events: ending the events of colony {}", c);
    for (const int k : {2, 16, 17}) {
        if (active(k) && c == tgt(k)) {
            set_st(k, ev_done);
            w_.events.w8(k, 0, 0xFF);
        }
    }
    const int star = col_star(c);
    for (const int k : {25, 14, 24}) {
        if (active(k) && star == tgt(k)) {
            int cnt = 0;
            for (int p = 0; p < w_.num_players; ++p) {
                cnt += star_mask_has(star, p) ? 1 : 0;
            }
            if (cnt < 2) {
                set_st(k, ev_done);
                w_.events.w8(k, 0, 0xFF);
            }
        }
    }
}

// ---- pickers ----

// Pickers: each candidate replaces the last with chance 1/count, so all are equally likely; -1 none.
int Events::pick_colony(int player, bool need_free) {
    int res = -1;
    int cnt = 0;
    for (int c = 0; c < w_.num_colonies; ++c) {
        if (w_.colonies.i8(c, colOwner) == player && w_.colonies.u8(c, colDead) == 0 &&
            (!need_free || w_.colonies.u8(c, colFlag) == 0)) {
            ++cnt;
            if (rnd(cnt) == 1) {
                res = c;
            }
        }
    }
    return res;
}

// Tries random colonies until one fits the test.
int Events::pick_colony_where(int player, bool free, const std::function<bool(int)>& pred) {
    int res = -1;
    for (int t = 0; res == -1 && t < r_.pick_tries; ++t) {
        const int c = pick_colony(player, free);
        if (c != -1 && pred(c)) {
            res = c;
        }
    }
    OPENMOO2_LOG_TRACE("sim", "events: colony {} picked for empire {} (-1 = none found by chance)", res, player);
    return res;
}

// A colony on a climate that can still change; falls back to the first that fits.
int Events::pick_colony_habitable(int player) {
    const auto pred = [this](int c) { return w_.planets.u8(col_planet(c), plType) < r_.habitable_type; };
    int res = pick_colony_where(player, false, pred);
    for (int c = 0; res == -1 && c < w_.num_colonies; ++c) {
        if (w_.colonies.i8(c, colOwner) == player && pred(c)) {
            res = c;
        }
    }
    return res;
}

// A colony on a climate above barren.
int Events::pick_colony_not_barren(int player) {
    const auto pred = [this](int c) { return w_.planets.u8(col_planet(c), plType) > r_.barren_type; };
    int res = pick_colony_where(player, true, pred);
    for (int c = 0; res == -1 && c < w_.num_colonies; ++c) {
        if (w_.colonies.i8(c, colOwner) == player && pred(c)) {
            res = c;
        }
    }
    return res;
}

int Events::pick_colony_rich(int player) {
    return pick_colony_where(player, true,
                             [this](int c) { return w_.planets.u8(col_planet(c), plRich) > r_.rich_above; });
}

int Events::pick_colony_poor(int player) {
    return pick_colony_where(player, false,
                             [this](int c) { return w_.planets.u8(col_planet(c), plRich) < r_.poor_below; });
}

int Events::pick_contact(int player) {
    int res = -1;
    int cnt = 0;
    for (int p = 0; p < w_.num_players; ++p) {
        if (w_.players.u8(p, pElim) == 0) {
            // The original reads the first contact byte as if it were a mask; with more empires than it knows that has
            // no meaning, so the entry of the empire counts.
            const bool met =
                layout_of(w_.players).slots == kLayout8.slots && !r_.fix_diplomatic_events  // not an empire's
                    ? ((w_.players.u8(player, pContact) >> p) & 1) != 0                     // not an empire's entry
                    : w_.players.u8_of(player, pContact, p) != 0;
            // Nobody counts feelings between two people (Diplomacy::relation_event): with the repair the news never
            // name two of them, or they would tell of nothing (#1826).
            constexpr int kControl = 0x28, kHuman = 100;
            const bool two_people = r_.fix_diplomatic_events && w_.players.u8(player, kControl) == kHuman &&
                                    w_.players.u8(p, kControl) == kHuman;
            if (met && p != player && !two_people) {
                ++cnt;
                if (rnd(cnt) == 1) {
                    res = p;
                }
            }
        }
    }
    return res;
}

// Whether a human in the game knows the empire, or it is his own.
bool Events::known_to_people(int player) const {
    constexpr int kControl = 0x28, kHuman = 100, kSeesAll = 0xE75, kSeesAll2 = 0x8BA;
    const RecordTable& pl = w_.players;
    for (int h = 0; h < w_.num_players; ++h) {
        if (pl.u8(h, kControl) == kHuman && pl.u8(h, pElim) == 0 &&
            (h == player || pl.u8_of(h, pContact, player) != 0 || pl.u8(h, kSeesAll) != 0 ||
             pl.u8(h, kSeesAll2) != 0)) {
            return true;
        }
    }
    return false;
}

// A star of the empire for an event. The original takes those the map shows as his, and with several people the map is
// that of whoever ended the turn or was asked last. With the repair it counts whether anybody knows the empire.
int Events::pick_star_owned(int player) {
    const bool everybody = r_.fix_order_of_people && w_.several_people;
    if (everybody && !known_to_people(player)) {
        return -1;
    }
    int res = -1;
    int cnt = 0;
    for (int s = 0; s < w_.num_stars; ++s) {
        if (everybody || w_.stars.i8(s, starOwner) == player) {
            for (int k = 0; k < 5; ++k) {
                const int pn = star_orbit(s, k);
                if (pn == -1) {
                    continue;
                }
                const int c = w_.planets.i16(pn, plColony);
                if (c == -1) {
                    continue;
                }
                if (w_.colonies.u8(c, colDead) != 0 || w_.colonies.i8(c, colOwner) != player) {
                    continue;
                }
                cnt = s16(cnt + 1);
                if (cnt == 0 || rnd(cnt) == 1) {
                    res = s;
                }
            }
        }
    }
    return res;
}

int Events::pick_ship(int player) {
    int res = -1;
    int cnt = 0;
    for (int i = 0; i < w_.num_ships; ++i) {
        if (w_.ships.i8(i, shOwner) == player && (w_.ships.u8(i, shMode) == 0 || w_.ships.u8(i, shMode) == 1) &&
            !ship_held(w_.ships, i)) {
            ++cnt;
            if (rnd(cnt) == 1) {
                res = i;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "events: ship {} picked for empire {}", res, player);
    return res;
}

int Events::pick_leader(int player) {
    int res = -1;
    int cnt = 0;
    for (int i = 0; i < 0x43; ++i) {
        if (w_.leaders.i8(i, 0x3A) == player && w_.leaders.i8(i, 0x39) >= 0) {
            ++cnt;
            if (rnd(cnt) == 1) {
                res = i;
            }
        }
    }
    return res;
}

// A random star with a living colony, -1 when the tries run out.
int Events::pick_star_colonized() {
    int idx = rnd(w_.num_stars) - 1;
    bool found = false;
    int t = 0;
    while (!found && t < r_.star_tries) {
        if (w_.stars.mask(idx, starMask) == 0) {
            idx = rnd(w_.num_stars) - 1;
        } else {
            for (int k = 0; k < 5; ++k) {
                const int pn = star_orbit(idx, k);
                if (pn == -1) {
                    continue;
                }
                const int c = w_.planets.i16(pn, plColony);
                if (c != -1 && w_.colonies.u8(c, colDead) == 0 && w_.colonies.u8(c, colFlag) == 0) {
                    found = true;
                }
            }
        }
        ++t;
    }
    if (t > r_.star_fail) {
        idx = -1;
    }
    OPENMOO2_LOG_TRACE("sim", "events: colonised star {} picked", idx);
    return idx;
}

int Events::ships_in_orbit(int star) const {
    int tot = 0;
    for (int i = 0; i < w_.ships.count(); ++i) {
        if (w_.ships.u16(i, shStar) == (star & 0xFFFF) && w_.ships.u8(i, shMode) == 0) {
            tot += w_.ships.u8(i, shCount) + 1;
        }
    }
    return tot;
}

// The pirates' strength from the fleets of the empires at the star and the difficulty.
int Events::pirate_strength(int star) const {
    int x = 0;
    for (int p = 0; p < w_.num_players; ++p) {
        if (star_mask_has(star, p)) {
            x = u16(x + w_.players.u16(p, pStrength));
        }
    }
    x = s16(x);
    const int d = w_.difficulty;
    if (d >= 0 && d < 5) {
        x = td(x * r_.pirate_mul[static_cast<std::size_t>(d)], r_.pirate_div);
    }
    x = s16(x);
    OPENMOO2_LOG_TRACE("sim", "events: pirate strength at star {} is {} (below {} counts as 0)", star, x,
                       r_.pirate_min);
    return x < r_.pirate_min ? 0 : x;
}

// See the header.
int lead_weight(int lead, bool whole) noexcept {
    const std::int64_t square = static_cast<std::int64_t>(lead) * lead;
    constexpr std::int64_t kMost = 1 << 26;  // 13 of them fit an int; beyond a lead of 8192 all are as good as equal
    return static_cast<int>(whole && lead > 0 ? std::min(square, kMost) : square & 0xFFFF);
}

// Draws an index by weight.
int Events::victim_weights_pick(PerEmpire<int>& wts, int n) {
    int tot = 0;
    for (bool again = true; again;) {
        again = false;
        tot = 0;
        for (int i = 0; i < n; ++i) {
            tot += wts[static_cast<std::size_t>(i)];
            if (tot >= 0x200) {
                for (int j = 0; j < n; ++j) {
                    wts[static_cast<std::size_t>(j)] >>= 1;
                }
                again = true;
                break;
            }
        }
    }
    if (tot == 0) {
        return 0;
    }
    int r = rnd(tot) - wts[0];
    int idx = 0;
    while (r > 0 && idx < n - 1) {
        ++idx;
        r -= wts[static_cast<std::size_t>(idx)];
    }
    return idx;
}

// The empire an event hits: a bad one favours large empires, a good one small ones; the extreme one is left out.
int Events::pick_victim(int good) {
    PerEmpire<int> ids{};
    PerEmpire<int> wts{};
    ids.fill(-1);
    int n = 0;
    int idx = 0;
    auto& pl = w_.players;
    const auto id = [&ids](int i) -> int& { return ids[static_cast<std::size_t>(i)]; };
    const auto wt = [&wts](int i) -> int& { return wts[static_cast<std::size_t>(i)]; };
    // Bad event: never the smallest empire, nor one that already has a bad event.
    if (good == 0) {
        for (int p = 0; p < w_.num_players; ++p) {
            if (pl.u8(p, pElim) == 0 && !player_has_bad_event(p)) {
                id(n) = p;
                wt(n) = pl.u16(p, pPop);
                ++n;
            }
        }
        int mn = 32000;
        for (int i = 0; i < n; ++i) {
            if (s16(pl.u16(id(i), pPop)) < s16(mn)) {
                idx = i;
                mn = pl.u16(id(i), pPop);
            }
        }
        for (int i = idx; i < n - 1; ++i) {
            id(i) = id(i + 1);
            wt(i) = wt(i + 1);
        }
        for (int i = 0; i < n - 1; ++i) {
            wt(i) = lead_weight(wt(i) - mn, r_.fix_large_empires);
        }
        // Good event: never the largest empire.
    } else {
        for (int p = 0; p < w_.num_players; ++p) {
            if (pl.u8(p, pElim) == 0) {
                id(n) = p;
                wt(n) = pl.u16(p, pPop);
                ++n;
            }
        }
        int mx = 0;
        for (int i = 0; i < n; ++i) {
            if (s16(mx) < s16(pl.u16(id(i), pPop))) {
                idx = i;
                mx = pl.u16(id(i), pPop);
            }
        }
        for (int i = idx; i < n - 1; ++i) {
            id(i) = id(i + 1);
            wt(i) = wt(i + 1);
        }
        for (int i = 0; i < n - 1; ++i) {
            const int d = s16(mx) - wt(i);
            const int sg = d < 0 ? 0xFFFF : 0;
            const int ab = u16(((d & 0xFFFF) ^ sg) - sg);
            wt(i) = lead_weight(ab, r_.fix_large_empires);
        }
    }
    const int k = victim_weights_pick(wts, n - 1);
    const int v = id(k);
    if (v == -1) {
        OPENMOO2_LOG_TRACE("sim", "events: victim draw gives nobody (good {})", good);
        return -1;
    }
    if (good == 0 && pl.u8(v, pEventLuckPick) == 1) {
        return -1;
    }
    OPENMOO2_LOG_TRACE("sim", "events: victim of a {} event: empire {} (not for a lucky empire on a bad one)", good, v);
    return v;
}

// ---- creation ----

// The chance in percent: turns since the last event, scaled by difficulty; none during the warm-up.
int Events::trigger_chance() {
    std::int64_t c = w_.stardate - w_.last_event;
    if (w_.stardate < w_.last_event || w_.stardate - r_.start_stardate < r_.first_turn || c < 0) {
        c = 0;
    }
    if (s16(w_.delay) < r_.warmup) {
        w_.delay = u16(w_.delay + 1);
        c = 0;
    }
    const int d = w_.difficulty;
    if (d >= 0 && d < 5) {
        const auto& sc = r_.chance_scale[static_cast<std::size_t>(d)];
        c = econ::tdiv(c * sc[0], sc[1]);
    }
    OPENMOO2_LOG_TRACE("sim", "events: trigger chance {}", static_cast<int>(c));
    return static_cast<int>(c);
}

// Slot 30: announces each further quarter of the galaxy that one empire holds.
void Events::domination_tally() {
    PerEmpire<int> cnt{};
    const int half = td(w_.num_stars, 2);
    auto& ev = w_.events;
    // The phase is a signed word: a save whose slot was never used holds -1, which starts the tally at a quarter.
    const int phase = ev.i16(30, 5);
    if (phase < 3) {
        for (int s = 0; s < w_.num_stars; ++s) {
            // A damaged save can have bits that are no empire's.
            const int m = w_.stars.mask(s, starMask) & static_cast<int>(layout_of(w_.players).all_empires());
            if (m == 0 || (m & (m - 1)) != 0) {
                continue;  // only a star that exactly one empire sees counts
            }
            int who = 0;
            while ((1 << who) != m) {
                ++who;
            }
            bool has = false;
            for (int k = 0; k < 5; ++k) {
                const int pn = star_orbit(s, k);
                if (pn != -1) {
                    const int c = w_.planets.i16(pn, plColony);
                    if (c != -1 && w_.colonies.u8(c, colDead) == 0) {
                        has = true;
                    }
                }
            }
            if (has) {
                ++cnt[static_cast<std::size_t>(who)];
            }
        }
        int best = 0;
        int who_best = 0;
        for (int p = 0; p < w_.num_players; ++p) {
            if (best < empire_entry(cnt, p)) {
                who_best = p;
                best = empire_entry(cnt, p);
            }
        }
        const int lim = td((phase + 2) * half, 4);
        if (lim <= best || (phase == 2 && half - 2 <= best && best < half && w_.mode == 0)) {
            ev.w8(30, 1, 6);
            ev.w16(30, 5, phase + 1);
            ev.w8(30, 0, who_best & 0xFF);
            ev.w16(30, 3, best & 0xFFFF);
            OPENMOO2_LOG_DEBUG("sim", "events: empire {} holds {} stars, domination phase {}", who_best, best,
                               phase + 1);
        }
    }
}

namespace {

constexpr int kMonsterGone = 0x14;  // the timer the original writes when a monster went away by itself

// fix.events.monster_news: every deed is told once and the slot always closes. An attack names the empire hit. How far
// its news are stands in the last value, which the original leaves at -1 for these kinds: -1 the battles of this turn
// wrote it, kAttackToTell the event step has seen it, 0 it was told (collect_news).
void monster_deed(RecordTable& events, int k, int planet, int player, int owner) {
    const bool untold_attack =
        events.u8(k, 1) == ev_run_news && events.i16(k, 3) != -1 && events.i16(k, 7) != 0 && events.i16(k, 5) == -1;
    if (s16(planet) != -1) {  // it bombs a colony: the subject stays empty as without the fix (#1767)
        events.w8(k, 0, player & 0xFF);
        events.w16(k, 3, planet);
        events.w16(k, 5, kEventNone16);
        events.w16(k, 7, kAttackByBattle | (owner & 0xFF));
    } else if (s16(player) != -1) {  // beaten
        events.w8(k, 0, player & 0xFF);
        events.w16(k, 5, player);
    } else {  // gone
        events.w8(k, 2, kMonsterGone);
        if (untold_attack) {
            return;  // the attack is told first, that it is gone in the next turn
        }
        events.w8(k, 0, 0xFF);
        events.w16(k, 3, kEventNone16);
    }
    events.w8(k, 1, ev_run_news);
    OPENMOO2_LOG_TRACE("sim", "events: monster slot {}: planet {}, player {}, owner {}", k, planet, player, owner);
}

}  // namespace

// The same for a monster whose last deed was told or tells now (turn_effects): the slot's state, or -1 = as before.
void Events::monster_slot(int k) {
    auto& ev = w_.events;
    if (st(k) != ev_run_news) {
        return;
    }
    if (a(k) != -1) {
        set_st(k, ev_done_news);  // beaten
    } else if (tgt(k) != -1 && (b(k) == -1 || (b(k) > 0 && (b(k) & kAttackByBattle) != 0))) {
        // The news at the end of this turn; it may leave before them (step 29).
        ev.w16(k, 7, b(k) == -1 ? kAttackToTell : kAttackNamedToTell | (b(k) & 0xFF));
    } else {
        set_st(k, timer(k) > r_.end_after ? ev_done_news : ev_running);
    }
}

// Writes the slot of a roaming monster (19..23) for what it just did.
void monster_event(RecordTable& events, const EmpireLayout& lay, int type, int star, int player, int owner) {
    if (!lay.monster(type)) {
        return;
    }
    const int k = 19 + lay.monster_kind(type);
    if (owner != kNoMonsterFix) {
        monster_deed(events, k, star, player, owner);
        return;
    }
    events.w8(k, 0, player & 0xFF);
    if (s16(star) != -1) {
        events.w16(k, 3, star);
    } else {
        events.w16(k, 5, player);
        if (s16(player) == -1) {
            events.w8(k, 2, 0x14);
        }
    }
    events.w8(k, 1, ev_run_news);
    OPENMOO2_LOG_TRACE("sim", "events: monster type {} acted at star {} (player {}), slot {}", type, star, player, k);
}

void Events::monster_event(int type, int star, int player) {
    sim::monster_event(w_.events, layout_of(w_.players), type, star, player, kNoMonsterFix);
}

// Arms a slot that only carries a message.
void Events::set_message_event(int k, int subject, bool has_target, int target) {
    w_.events.w8(k, 1, 1);
    w_.events.w8(k, 0, subject & 0xFF);
    if (has_target) {
        w_.events.w16(k, 5, target);
    }
    OPENMOO2_LOG_TRACE("sim", "events: message event {} armed for empire {}", k, subject);
}

// Frees all slots.
void Events::reset_slots() {
    w_.delay = 0;
    w_.last_event = w_.stardate;
    for (int k = 0; k < kEventKinds; ++k) {
        free_slot(k);
    }
    OPENMOO2_LOG_TRACE("sim", "events: all {} slots freed", kEventKinds);
}

// Empties one slot: its kind can be drawn.
void Events::free_slot(int k) {
    auto& ev = w_.events;
    ev.w8(k, 0, 0xFF);
    ev.w8(k, 1, ev_free);
    ev.w8(k, 2, 0);
    ev.w16(k, 3, kEventNone16);
    ev.w16(k, 5, kEventNone16);
    ev.w16(k, 7, kEventNone16);
}

// Every `slot_period` turns the slots are freed once none is free.
void Events::periodic_reset() {
    if (w_.stardate % r_.slot_period == 0) {
        bool any_free = false;
        for (int k = 0; k < kEventKinds; ++k) {
            any_free = any_free || st(k) == 0;
        }
        if (!any_free) {
            reset_slots();
        }
    }
}

// Once a turn: whether an event happens, which kind and for whom; then the domination and the extra message.
void Events::determine_event() {
    follow_owners();
    auto& pl = w_.players;
    event_luck_tick();
    const int event_luck = event_luck_roll();
    int trig = 0;
    if (event_luck != -1) {
        trig = 1;
        if (w_.stardate - r_.start_stardate < r_.first_turn) {
            trig = 0;
        }
    }
    if (w_.opt_events == 1 && trig == 0) {
        const int roll = rnd(r_.trigger_roll);
        if (roll <= trigger_chance()) {
            trig = 1;
        }
    }
    if (trig != 1) {
        // No event this turn.
        OPENMOO2_LOG_TRACE("sim", "events: no new event at {}", turn_text(w_.stardate));
        return;
    }
    const std::int64_t turn = w_.stardate - r_.start_stardate;
    int kind = -1;
    int tries = 0;
    int victim = -1;
    std::vector<int> tech_list;
    std::array<int, 3> fleet{0, 0, 0};
    int ship = 0xFFFF;
    int col = -1;
    int other = 0;
    const auto good = [this](int k) { return r_.good[static_cast<std::size_t>(k)]; };
    // Draws kinds until one fits its conditions or the tries run out.
    while (tries < r_.tries && kind == -1) {
        kind = rnd(r_.random_kinds) - 1;
        if (w_.difficulty == 0 && good(kind) == 0) {
            kind = -1;
            ++tries;
            continue;
        }
        if (st(kind) == 0) {
            victim = -1;
            if (event_luck == -1) {
                if (kind != 9 && kind != 0x18) {
                    victim = pick_victim(good(kind));
                    if (victim == -1) {
                        kind = -1;
                    }
                }
            } else if (good(kind) != 1) {
                kind = -1;
            } else {
                victim = event_luck;
            }
        } else {
            kind = -1;
        }
        if (turn < r_.late_turn && (kind == 2 || kind == 0x18)) {
            kind = -1;
        }
        // The original asks the wrong way round: comets, and monsters before their turn, come during a flux only.
        if (kind == 2 && slot9_running() == r_.fix_flux_test) {
            kind = -1;
        }
        for (int i = 0; i < 5; ++i) {
            if (r_.fix_flux_test) {
                if (kind == 0x13 + i && (turn < r_.star_kind_turn[static_cast<std::size_t>(i)] || slot9_running())) {
                    kind = -1;
                }
                continue;
            }
            if (turn < r_.star_kind_turn[static_cast<std::size_t>(i)] && kind == 0x13 + i && !slot9_running()) {
                kind = -1;
            }
        }
        if (kind == 0) {
            if (w_.hooks.tech_choices) {
                tech_list = w_.hooks.tech_choices(victim);
            } else {
                tech_list.clear();
            }
            std::vector<std::int32_t> v{victim, static_cast<std::int32_t>(tech_list.size())};
            v.insert(v.end(), tech_list.begin(), tech_list.end());
            push(EventEffectKind::tech_choices, std::move(v));
            if (tech_list.empty()) {
                kind = -1;
            }
        }
        // The original gives and steals the research of a field nobody has chosen.
        if (r_.fix_no_research_field && (kind == 3 || kind == 0x12) && pl.u8(victim, pResearchTarget) == 0) {
            kind = -1;
        }
        // Research was done before the events: a field finished in this turn stays the target until the next choice,
        // and completing it once more would raise a repeatable field twice or give all its other technologies (#2003).
        if (r_.research_comes_first && kind == 0x12 && pl.u8(victim, pResearchTarget) != 0 &&
            pl.u8(victim, pBreakthrough) != 0) {
            kind = -1;
        }
        if (kind == 0xF && treasury(victim) < r_.min_treasury) {
            kind = -1;
        }
        if (kind == 1) {
            col = pick_colony_habitable(victim);
            if (col == -1) {
                kind = -1;
            }
        }
        if (kind == 4 || kind == 5) {
            other = pick_contact(victim);
            if (other == -1 || pl.u8_of(victim, pTreaty, other) >= r_.max_treaty) {
                kind = -1;
            }
        }
        if (kind == 8) {
            ship = pick_ship(victim);
            if (ship == -1) {
                kind = -1;
            }
        }
        if (kind == 10) {
            if (pl.u8(victim, pPollutionProof) == 1) {
                kind = -1;
            } else {
                col = pick_colony_not_barren(victim);
                if (col == -1) {
                    kind = -1;
                }
            }
        }
        if (kind == 0xB) {
            col = pick_colony_rich(victim);
            if (col == -1) {
                kind = -1;
            }
        }
        if (kind == 0xC) {
            col = pick_colony_poor(victim);
            if (col == -1) {
                kind = -1;
            }
        }
        if (kind == 0xE && pl.i16(victim, pThreat) < r_.min_threat) {
            kind = -1;
        }
        if (kind == 0xD) {
            kind = -1;
        }
        if (kind == 0x10) {
            col = pick_colony(victim, true);
            if (col == -1 || colony_event(col) != -1) {
                kind = -1;
            }
        }
        if (kind == 0x11) {
            col = pick_colony(victim, false);
            bool ok = false;
            if (col != -1) {
                const bool busy = colony_event(col) != -1;
                const int mp = w_.hooks.max_pop ? w_.hooks.max_pop(col, victim) : 0;
                push(EventEffectKind::max_pop, {col, victim, mp});
                ok = (mp & 0xFFFF) != static_cast<int>(w_.colonies.u8(col, colPop)) && !busy;
            }
            if (!ok) {
                kind = -1;
            }
        }
        if (kind == 0x1C) {
            fleet = w_.hooks.fleet_pick ? w_.hooks.fleet_pick(victim) : std::array<int, 3>{0, 0, 0};
            push(EventEffectKind::fleet_pick, {victim, fleet[0], fleet[1], fleet[2]});
            if (fleet[0] == 0) {
                kind = -1;
            }
        }
        if (kind == 0x1A || kind == 0x1B) {
            ship = pick_ship(victim);
            if (ship == -1) {
                kind = -1;
            }
        }
        if (kind == -1) {
            ++tries;
            continue;
        }
        OPENMOO2_LOG_DEBUG("sim",
                           "events: new event {} for empire {} at {} (lucky {}, colony {}, other empire {}, ship {})",
                           kind, victim, turn_text(w_.stardate), event_luck, col, other, ship);
        fill_slot(kind, victim, tech_list, col, other, ship, fleet);
        ++tries;
    }
    domination_tally();
    if (rnd(r_.extra_roll) == 1 && w_.stardate - r_.start_stardate > r_.extra_turn && w_.mode == 0) {
        w_.events.w8(31, 1, 6);
        w_.events.w16(31, 5, u16(rnd(4) - 1));
        OPENMOO2_LOG_TRACE("sim", "events: extra message in slot 31");
    }
}

// fix.events.supernova_no_research: what each turn of the danger costs at a star that does no research. Two scientists
// make about that much, so the colony can still be saved.
constexpr int kLeastResearch = 5;

// The work left at a supernova; `second` = the slot's last value while the first one is enough. Below zero it stops at
// the end of the first one's field.
void Events::set_work_left(int k, int left, int second) {
    auto& ev = w_.events;
    if (r_.whole_numbers && left > 0x7FFF) {
        ev.w16(k, 5, left & 0xFFFF);
        ev.w16(k, 7, 0x8000 | std::min(left >> 16, 0xFF));
        return;
    }
    ev.w16(k, 5, r_.whole_numbers ? std::max(left, -0x8000) : left);
    ev.w16(k, 7, r_.whole_numbers && long_work(second) ? 0x7FFF : second);  // no mark on a number that needs none
}

// Fills the slot of a new event; a kind that cannot happen after all is freed again.
void Events::fill_slot(int kind, int victim, const std::vector<int>& techs, int col, int other, int ship,
                       const std::array<int, 3>& fleet) {
    auto& ev = w_.events;
    auto& pl = w_.players;
    ev.w8(kind, 1, 1);
    ev.w8(kind, 2, 0xFF);
    ev.w16(kind, 3, kEventNone16);
    w_.last_event = w_.stardate;
    ev.w16(kind, 5, kEventNone16);
    ev.w16(kind, 7, kEventNone16);
    w_.delay = 0;
    ev.w8(kind, 0, victim & 0xFF);
    const int d = w_.difficulty;
    if (kind == 0) {
        ev.w16(kind, 3, techs[0]);
        ev.w16(kind, 5, 0);
        if (techs.size() > 1) {
            ev.w16(kind, 5, techs[1]);
        }
    } else if (kind == 1) {
        ev.w16(kind, 3, w_.colonies.u16(col, colPlanet));
    } else if (kind == 2) {
        const int c = pick_colony(victim, true);
        ev.w16(kind, 3, c);
        if (c != -1 && colony_event(c) == -1) {
            const int amt = u16(static_cast<std::int64_t>(rnd(r_.impact_roll) + r_.impact_base + d) * r_.impact_scale);
            ev.w16(kind, 5, amt);
            ev.w16(kind, 7, amt);
            ev.w8(kind, 2, (rnd(r_.timer_roll) + r_.timer_base - d) & 0xFF);
        } else {
            set_st(kind, ev_free);
            ev.w8(kind, 0, 0xFF);
        }
    } else if (kind == 3) {
        if (static_cast<std::int32_t>(pl.u32(victim, pResearchAcc)) < r_.min_research) {
            cancel(kind);
        }
    } else if (kind == 4 || kind == 5) {
        ev.w16(kind, 3, other);
    } else if (kind == 6) {
        ev.w16(kind, 3, econ::tdiv(w_.stardate - r_.start_stardate, r_.bonus_step) * r_.bonus_unit + r_.bonus_unit);
    } else if (kind == 7) {
        const int c = pick_colony(victim, true);
        ev.w16(kind, 3, c);
        if (c == -1) {
            cancel(kind);
        }
    } else if (kind == 8) {
        ev.w16(kind, 3, ship);
    } else if (kind == 9) {
        ev.w8(kind, 2, 0);
    } else if (kind == 10 || kind == 0xB || kind == 0xC) {
        ev.w16(kind, 3, w_.colonies.u16(col, colPlanet));
    } else if (kind == 0xE) {
        const int star = pick_star_owned(victim);
        ev.w16(kind, 3, star);
        if (star == -1 || star_event(star) != -1) {
            cancel(kind);
        } else {
            const int amt = pirate_strength(star);
            ev.w16(kind, 5, amt);
            ev.w16(kind, 7, amt);
            if (s16(amt) - 1 < 0) {
                cancel(kind);
            }
        }
    } else if (kind == 0xF) {
        const int star = pick_star_owned(victim);
        ev.w16(kind, 3, star);
        if (star != -1) {
            const std::uint64_t prod = static_cast<std::uint64_t>(pl.u32(victim, pTreasury)) *
                                       static_cast<std::uint64_t>(rnd(r_.cash_roll) + r_.cash_base);
            if (r_.fix_pirate_loot) {  // the whole amount: its high word stands in the slot's last value (story_args)
                const std::uint64_t loot = prod / static_cast<std::uint64_t>(r_.cash_div);
                ev.w16(kind, 5, static_cast<int>(loot & 0xFFFFU));
                ev.w16(kind, 7, static_cast<int>((loot >> 16U) & 0x7FFFU));
            } else {
                ev.w16(kind, 5,
                       static_cast<std::int64_t>((prod & 0xFFFFFFFFU) / static_cast<std::uint64_t>(r_.cash_div)));
            }
        } else {
            cancel(kind);
        }
    } else if (kind == 0x10) {
        ev.w16(kind, 3, col);
        const int r = r_.research_loss_dif * d + rnd(r_.research_loss_roll);
        const int amt = s16(static_cast<std::int64_t>(colony_research(col)) * r);
        ev.w16(kind, 5, amt);
        ev.w16(kind, 7, amt);
        if (amt < 1) {
            cancel(kind);
        }
    } else if (kind == 0x11) {
        ev.w8(kind, 2, 0);
        ev.w16(kind, 3, col);
    } else if (kind >= 0x13 && kind <= 0x17) {
        const int star = pick_star_owned(victim);
        ev.w16(kind, 3, star);
        if (star == -1) {
            set_st(kind, ev_free);
        }
        ev.w8(kind, 0, 0xFF);
    } else if (kind == 0x18) {
        const int star = pick_star_colonized();
        ev.w16(kind, 3, star);
        if (star == -1 || star_event(star) != -1) {
            cancel(kind);
        } else {
            const int t = (rnd(r_.timer_roll) + r_.timer_base - d) & 0xFF;
            ev.w8(kind, 2, t);
            ev.w16(kind, 5, 0);
            int tot = 0;
            for (int k = 0; k < 5; ++k) {
                const int pn = star_orbit(star, k);
                if (pn != -1 && w_.planets.i16(pn, plColony) != -1) {
                    tot += colony_research(w_.planets.i16(pn, plColony));
                    tot = r_.whole_numbers ? tot : s16(tot);
                }
            }
            if (r_.fix_supernova_no_research) {
                tot = std::max(tot, kLeastResearch);
            }
            set_work_left(kind, s8(t) * tot, u16(static_cast<std::int64_t>(s8(t)) * tot));
        }
    } else if (kind == 0x19) {
        const int star = pick_star_owned(victim);
        ev.w16(kind, 3, star);
        ev.w8(kind, 2, 0);
        if (star == -1 || star_event(star) != -1) {
            cancel(kind);
        }
    } else if (kind == 0x1A) {
        ev.w8(kind, 2, 0);
    } else if (kind == 0x1B) {
        ev.w8(kind, 1, 3);
        ev.w8(kind, 2, 0);
        ev.w16(kind, 3, ship);
    } else if (kind == 0x1C) {
        ev.w16(kind, 3, fleet[1]);
        ev.w16(kind, 5, fleet[2]);
    }
    OPENMOO2_LOG_TRACE("sim", "events: slot of event {}: state {}, subject {}, values {} {} {}", kind, st(kind),
                       subj(kind), tgt(kind), a(kind), b(kind));
}

// ---- per turn ----

// The request bytes for the damage routine (a BombRecord; the last byte only for a colony above 255); the strength of
// the damage is drawn here.
std::vector<std::uint8_t> Events::damage_request(int which, int colony) {
    std::vector<std::uint8_t> req(kDamageRequestSize, 0);
    req[0] = 0xFF;
    req[1] = static_cast<std::uint8_t>(colony & 0xFF);
    if (colony > 0xFF) {
        req.push_back(static_cast<std::uint8_t>(colony >> 8));
    }
    req[2] = 1;
    const int pop = w_.colonies.u8(colony, colPop);
    int nb = 0;
    for (int i = 0; i < 0x31; ++i) {
        nb += w_.colonies.u8(colony, colBuildings + i) != 0 ? 1 : 0;
    }
    const auto put16 = [&req](int off, int v) {
        req[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
        req[static_cast<std::size_t>(off + 1)] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    };
    if (which == 1) {
        req[3] = 1;
        req[4] = 0;
        req[5] = 1;
        const int first = rnd(r_.damage_roll);
        const int r = first + rnd(r_.damage_roll);
        put16(6, u16(td(r * pop, r_.damage_div)));
    } else {
        const int first = rnd(r_.damage_roll);
        const int r = first + rnd(which == 0 ? r_.damage_roll : r_.quake_roll);
        const int d = td(s16(r * s16(nb + pop)), r_.damage_div);
        put16(3, u16(s16(d) != 0 ? d : 1));
    }
    OPENMOO2_LOG_TRACE("sim", "events: damage request of kind {} for colony {}", which, colony);
    return req;
}

// Records the request and lets the damage hook answer (zero bytes without one).
std::vector<std::uint8_t> Events::apply_damage(int which, int colony) {
    const auto req = damage_request(which, colony);
    std::vector<std::int32_t> v(req.begin(), req.end());
    push(EventEffectKind::damage, std::move(v));
    if (w_.hooks.damage) {
        return w_.hooks.damage(req);
    }
    return std::vector<std::uint8_t>(kDamageRequestSize, 0);
}

// A quake damages the colony and keeps the losses in the slot.
void Events::quake_step(int k) {
    const int c = tgt(k);
    const auto resp = apply_damage(2, c);
    w_.events.w16(k, 5, resp[0x0C] | (resp[0x0D] << 8));
    int n = 0;
    for (int i = 0; i < 0x31; ++i) {
        n += resp[static_cast<std::size_t>(0x0E + i)] == 1 ? 1 : 0;
    }
    w_.events.w16(k, 7, n);
    OPENMOO2_LOG_TRACE("sim", "events: quake at colony {}: {} buildings lost", c, n);
}

// Whether a wandering monster of the slot's kind is anywhere in the galaxy (guards of a planet do not count).
bool Events::monster_about(int k) const {
    constexpr int shWanders = 0x14, kInOrbit = 0, kInFlight = 1, kOrdered = 2;  // ordered: paid to go (#1769)
    const int owner = layout_of(w_.players).code(SpecialOwner::monster_1) + k - 19;
    for (int i = 0; i < w_.num_ships; ++i) {
        const int mode = w_.ships.u8(i, shMode);
        if (w_.ships.u8(i, shOwner) == owner && w_.ships.u8(i, shWanders) == 1 && !ship_raids(w_.ships, i) &&
            (mode == kInOrbit || mode == kInFlight || mode == kOrdered)) {
            return true;
        }
    }
    return false;
}

// opt.events.come_again: the kinds that are over count their turns, then they are free. `told`: over since the last
// turn, whose news said so. The slots behind the random kinds hold other things (the tally of the stars, messages), and
// kind 27 does nothing at all, so its slot stays closed.
void Events::count_waiting(const std::array<bool, kEventKinds>& told) {
    constexpr int kFirstMonster = 19, kLastMonster = 23, kWithoutEffect = 27;
    for (int k = 0; k < r_.random_kinds && k < kEventKinds; ++k) {
        if (k == kWithoutEffect) {
            continue;
        }
        if (k >= kFirstMonster && k <= kLastMonster) {
            // Never two crowds of the same monster: as long as one is about, its kind is not over.
            if (monster_about(k)) {
                continue;
            }
            if (st(k) == ev_running) {
                set_st(k, ev_done);  // it is gone, and nobody closed the slot
            }
        }
        if (st(k) != ev_done) {
            // A plague counts its turns without an end: they must never look like a wait that has begun.
            if (st(k) != ev_free && timer(k) > kWaitBase) {
                w_.events.w8(k, 2, kWaitBase);
            }
            continue;
        }
        const int counted = timer(k) - kWaitBase;
        const int before = told[static_cast<std::size_t>(k)] ? kComeAgainAfter - 1 : kComeAgainAfter;
        const int left = (counted > 0 && counted < kComeAgainAfter ? counted : before) - 1;
        if (left > 0) {
            w_.events.w8(k, 2, kWaitBase + left);
        } else {
            free_slot(k);
            OPENMOO2_LOG_DEBUG("sim", "events: kind {} can come again after {}", k, turn_text(w_.stardate));
        }
    }
}

// fix.events.new_owner (#2125): a comet, a plague and a boom belong to whoever owns their colony now. The original
// leaves the empire they began with in the slot, for the news and for the draw of the next bad event.
void Events::follow_owners() {
    if (!r_.fix_new_owner) {
        return;
    }
    for (const int k : {2, 16, 17}) {
        const int colony = tgt(k);
        if (st(k) == ev_free || st(k) == ev_done || colony < 0 || colony >= w_.num_colonies) {
            continue;
        }
        const int owner = w_.colonies.i8(colony, 0);
        if (owner >= 0 && owner < w_.num_players && owner != s8(subj(k))) {
            OPENMOO2_LOG_DEBUG("sim", "events: event {} at colony {} goes from empire {} to empire {}", k, colony,
                               s8(subj(k)), owner);
            w_.events.w8(k, 0, owner);
        }
    }
}

// Once a turn: announcement states settle and every new or running event takes effect.
void Events::turn_effects() {
    follow_owners();
    auto& ev = w_.events;
    std::array<bool, kEventKinds> told{};
    for (int k = 0; k < kEventKinds; ++k) {
        told[static_cast<std::size_t>(k)] = st(k) == ev_done_news;
    }
    if (ev.u8(19, 1) == 4 && !r_.fix_monster_news) {
        ev.w8(19, 1, 3);
    }
    for (int k = 0; k < kEventKinds; ++k) {
        // A save from before #1767: the empire of an attack that was told still stands in the slot.
        if (r_.fix_monster_news && k >= 19 && k <= 23 && a(k) == -1 &&
            (st(k) == ev_running || (st(k) == ev_run_news && b(k) == 0))) {
            ev.w8(k, 0, 0xFF);
        }
        if (r_.fix_monster_news && k >= 19 && k <= 23 && st(k) == ev_run_news) {
            monster_slot(k);  // written by the battles of this very turn, or told in the last one
            continue;
        }
        if (st(k) == 5) {
            set_st(k, 3);
        }
        if (st(k) == 4 || st(k) == 6) {
            set_st(k, 2);
        }
        if (st(k) != 1 && st(k) != 2) {
            continue;
        }
        if (st(k) == 1) {
            set_st(k, 6);
        }
        effect_of(k);
    }
    if (r_.come_again) {
        count_waiting(told);
    }
}

// What one kind does this turn.
void Events::effect_of(int k) {
    auto& ev = w_.events;
    auto& pl = w_.players;
    OPENMOO2_LOG_DEBUG("sim", "events: effect of event {} (state {}, empire {}, target {}, values {} {})", k, st(k),
                       s8(subj(k)), tgt(k), a(k), b(k));
    const int subject = s8(subj(k));
    const int target = tgt(k);
    // `done` ends the event with a closing message; `tick_end` ends a running one by chance or age.
    const auto done = [&]() { set_st(k, ev_done_news); };
    const auto tick_end = [&]() {
        if (timer(k) > r_.end_after && rnd(r_.end_chance) == 1) {
            done();
        }
        if (timer(k) > r_.max_timer) {
            done();
        }
        ev.w8(k, 2, ev.u8(k, 2) + 1);
    };
    const auto each_colony_of_star = [&](int star, const auto& fn) {
        for (int o = 0; o < 5; ++o) {
            const int pn = star_orbit(star, o);
            if (pn != -1) {
                const int c = w_.planets.i16(pn, plColony);
                if (c != -1) {
                    fn(c);
                }
            }
        }
    };
    if (k == 0) {
        push(EventEffectKind::gain_tech, {subject, target});
        if (a(k) != 0) {
            push(EventEffectKind::gain_tech, {subject, a(k)});
        }
        done();
    } else if (k == 1) {
        auto& p = w_.planets;
        const int old = p.u8(target, plType);
        p.w8(target, plType, r_.flux_planet_type);
        const int food_old = old < 10 ? r_.planet_food[static_cast<std::size_t>(old)] : 0;
        const int food =
            p.u8(target, plFood) + r_.planet_food[static_cast<std::size_t>(r_.flux_planet_type)] - food_old;
        p.w8(target, plFood, std::clamp(food, 0, 0xFF));  // one byte; a mod's table can go below nothing (#2258)
        const int c = p.i16(target, plColony);
        if (c != -1) {
            recalc(c);
            push(EventEffectKind::planet_changed, {c, 0x2C});
        }
        done();
    } else if (k == 2) {
        if (st(k) != ev_new_news) {
            const int star = w_.planets.u8(col_planet(target), plStar);
            ev.w16(k, 5, a(k) - ships_in_orbit(star));
            if (a(k) < 1) {
                done();
            } else {
                ev.w8(k, 2, ev.u8(k, 2) - 1);
                if (timer(k) <= 0) {
                    apply_damage(0, target);
                    done();
                }
            }
            if (rnd(r_.end_chance) == 1 && b(k) != a(k) && !(r_.fix_finished_events && st(k) == ev_done_news)) {
                set_st(k, ev_run_news);
            }
        }
    } else if (k == 3) {
        int v = s16(rnd(r_.theft_roll) + r_.theft_base);
        const std::int32_t acc = static_cast<std::int32_t>(pl.u32(subject, pResearchAcc));
        if (v > acc) {
            v = s16(acc);
        }
        ev.w16(k, 3, v);
        ev.w16(k, 5, pl.u8(subject, pResearchTarget));
        pl.w32(subject, pResearchAcc, static_cast<std::int64_t>(acc) - v);
        done();
    } else if (k == 4 || k == 5) {
        // The change is counted with the feelings of the second empire and copied to the first. Those of a human are
        // never counted, so with fix.events.diplomatic_events the other one's are taken then.
        constexpr int kControl = 0x28, kHuman = 100;
        const bool turned = r_.fix_diplomatic_events && w_.players.u8(target, kControl) == kHuman;
        push(EventEffectKind::relation, {k == 4 ? -100 : 100, turned ? target : subject, turned ? subject : target, 0});
        done();
    } else if (k == 6) {
        pl.w32(subject, pTreasury, static_cast<std::int64_t>(treasury(subject)) + target);
        done();
    } else if (k == 7) {
        done();
        quake_step(k);
        if (a(k) < 1 && b(k) < 1) {
            cancel(k);
        }
        recalc(target);
    } else if (k == 8) {
        // An officer on his way was not aboard: the removal of the ship sends him back to the pool.
        const int ld = w_.ships.i16(target, shLeader);
        constexpr int kLeaderTravel = 0x37;
        if (ld != -1 && !(r_.fix_traveller_survives && w_.leaders.i8(ld, kLeaderTravel) > 0)) {
            ev.w16(k, 5, ld);
            push(EventEffectKind::leader_lost, {ld});
        }
        push(EventEffectKind::ship_lost, {target});
        done();
    } else if (k == 9 && closed_turns(pl) != 0) {
        // The story has closed the roads (#2928): for exactly so many turns, without a draw.
        pl.set_mark(kRoadTurns, closed_turns(pl) - 1);
        if (closed_turns(pl) == 0) {
            done();
        }
    } else if (k == 9) {
        if (st(k) == ev_running) {
            if (timer(k) > r_.end_after && rnd(r_.end_chance) == 1) {
                done();
            }
            if (timer(k) > r_.max_timer) {
                done();
            }
            ev.w8(k, 2, ev.u8(k, 2) + 1);
        }
    } else if (k == 10) {
        const int c = w_.planets.i16(target, plColony);
        if (c != -1) {
            apply_damage(1, c);
            recalc(w_.planets.i16(target, plColony));
        }
        done();
    } else if (k == 11 || k == 12) {
        const int r = w_.planets.u8(target, plRich);
        int nr = 0;
        if (k == 11) {
            nr = r - r_.rich_loss > 0 ? r - r_.rich_loss : 0;
        } else {
            nr = r + r_.rich_gain <= r_.rich_max ? r + r_.rich_gain : r_.rich_max;
        }
        w_.planets.w8(target, plRich, nr);
        const int c = w_.planets.i16(target, plColony);
        if (c != -1) {
            recalc(c);
        }
        done();
    } else if (k == 14) {
        if (st(k) != ev_new_news) {
            const int pct = s16(td(a(k) * 100, b(k)));
            if (rnd(100) <= pct) {
                for (int p = 0; p < w_.num_players; ++p) {
                    if (star_mask_has(target, p) && pl.i16(p, pThreat) > 0) {
                        pl.w16(p, pThreat, pl.u16(p, pThreat) - 1);
                    }
                }
            }
            ev.w16(k, 5, a(k) - ships_in_orbit(target));
            if (a(k) <= 0) {
                done();
            }
        }
    } else if (k == 15) {
        const std::int64_t loot = r_.fix_pirate_loot ? loot_of(ev.u16(k, 5), ev.i16(k, 7)) : a(k);
        pl.w32(subject, pTreasury, static_cast<std::int64_t>(treasury(subject)) - loot);
        if (treasury(subject) < 0) {
            pl.w32(subject, pTreasury, 0);
        }
        done();
    } else if (k == 16) {
        if (st(k) != ev_new_news) {
            ev.w16(k, 5, a(k) - s16(colony_research(target)));
            recalc(target);
            if (a(k) < 1) {
                done();
            }
            if (timer(k) > r_.end_after && rnd(r_.end_chance) == 1 &&
                !(r_.fix_finished_events && st(k) == ev_done_news)) {
                set_st(k, ev_run_news);
            }
            ev.w8(k, 2, ev.u8(k, 2) + 1);
        }
    } else if (k == 17) {
        if (st(k) == ev_running) {
            recalc(target);
            tick_end();
        }
    } else if (k == 18) {
        const int field = pl.u8(subject, pResearchTarget);
        ev.w16(k, 3, field);
        // opt.research.keep_surplus: asked before the field is complete, for a repeated field gets dearer then.
        const std::int32_t kept =
            w_.hooks.kept_research
                ? w_.hooks.kept_research(subject, field, static_cast<std::int32_t>(pl.u32(subject, pResearchAcc)))
                : 0;
        push(EventEffectKind::research_complete, {subject, field, 1});
        pl.w32(subject, pResearchAcc, kept);
        pl.w8(subject, pResearchTarget, 0);
        done();
    } else if (k >= 19 && k <= 23) {
        if (st(k) == ev_new_news) {
            const int kind = layout_of(w_.players).code(SpecialOwner::monster_1) + k - 19;  // its owner code
            push(EventEffectKind::spawn_monster, {kind, target, 1});
        } else {
            if (timer(k) > r_.end_after) {
                done();
            }
            if (a(k) != -1) {
                done();
            }
        }
    } else if (k == 24) {
        if (st(k) != ev_new_news) {
            const auto left = [&] { return r_.whole_numbers ? work_left(a(k), b(k)) : a(k); };
            each_colony_of_star(target, [&](int c) {
                set_work_left(k, left() - s16(colony_research(c)), b(k));
                recalc(c);
            });
            if (left() < 1) {
                done();
            } else {
                ev.w8(k, 2, ev.u8(k, 2) - 1);
                if (timer(k) <= 0) {
                    for (int o = 0; o < 5; ++o) {
                        const int pn = star_orbit(target, o);
                        if (pn != -1) {
                            w_.planets.w8(pn, plType, r_.dead_planet_type);
                            const int c = w_.planets.i16(pn, plColony);
                            if (c != -1) {
                                push(EventEffectKind::colony_dies, {c, -1});
                            }
                        }
                    }
                    done();
                }
            }
            if (rnd(r_.end_chance) == 1 && st(k) != ev_done_news) {
                set_st(k, ev_run_news);
            }
        }
    } else if (k == 25) {
        if (st(k) == ev_running) {
            each_colony_of_star(target, [&](int c) { recalc(c); });
            tick_end();
        }
    } else if (k == 26) {
        if (st(k) == ev_running) {
            if (timer(k) > r_.end_after && rnd(r_.end_chance) == 1) {
                done();
            }
            if (timer(k) > r_.max_timer) {
                done();
            }
            if (st(k) != ev_done_news) {
                push(EventEffectKind::ship_lost_of, {subject});
                ev.w8(k, 0, pick_victim(r_.good[static_cast<std::size_t>(k)]) & 0xFF);
            }
            ev.w8(k, 2, ev.u8(k, 2) + 1);
        }
    } else if (k == 27) {
        if (st(k) == ev_running) {
            tick_end();
        }
    } else if (k >= 28) {
        done();
    }
    OPENMOO2_LOG_TRACE("sim", "events: event {} now has state {}, values {} {}", k, st(k), a(k), b(k));
}

}  // namespace openmoo2::sim
