// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/endgame.hpp"

#include <algorithm>

#include "economy_internal.hpp"
#include "leader_service.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/sees_all.hpp"

namespace openmoo2::sim {
namespace {

using econ::s16;
using econ::s8;
using econ::td;

// Offsets in the star, planet, colony, ship, leader and player records.
constexpr int starMark = 0x14, starOrbit = 0x4A, starMask = 0x38, starAux = 0x37, starLeader = 0x42, starHand = 0x67,
              starPresent = 0x33;
constexpr int stars_orbits = 5;
constexpr int plColony = 0, plStar = 2;
constexpr int colOwner = 0, colPlanet = 2, colFlag6 = 6, colPop = 0x0A;
constexpr int shOwner = 0x63, shLeader = 0x74;
constexpr int ldRef = 0x35, ldState = 0x39, ldOwner = 0x3A, ldKind = 0x23, ldAux = 0x37;
constexpr int leaders_count = 67;
constexpr int pElim = 0x24, pContact = 0x584, pTreaty = 0x627, pTreaty2 = 0x62F, pTreaty3 = 0x637, pTreaty4 = 0x63F,
              pTreasury = 0x32, pTotalA = 0x36, pTotalB = 0x40, pKiller = 0x204, pMaster = 0xE72, pSpies = 0xE57,
              pAreas = 0xC4, pFlags8 = 0x21C, pOrion = 0x1EF, pAntares = 0x1F0, pCouncil = 0x1F1, pConquered = 0x1F2,
              pCaptured = 0x202, pPicks = 0x89F, pTechFlag = 0x155, pTechState = 0x117;
constexpr int areas = 0x53, flags8 = 8;
constexpr int costTotalAt = 0x1B, costFlagsAt = 0x1F;

[[nodiscard]] constexpr int u16(std::int64_t v) noexcept {
    return static_cast<int>(static_cast<std::uint16_t>(static_cast<std::uint64_t>(v)));
}

}  // namespace

// The race picks of a record as state 1..3 per group (0 = none); [9] = the government pick.
std::array<int, 10> Endgame::pick_states(const std::array<std::uint8_t, 31>& picks) const {
    std::array<int, 10> st{};
    for (std::size_t i = 0; i < 9; ++i) {
        const int b = picks[i + 1];
        for (std::size_t k = 0; k < 3; ++k) {
            if (b != 0 && b == (r_.pick_codes[i][k] & 0xFF)) {
                st[i] = static_cast<int>(k) + 1;
                break;
            }
        }
    }
    st[9] = td(s8(picks[0]), 2);
    return st;
}

// The single picks as flags.
std::array<int, 32> Endgame::pick_flags(const std::array<std::uint8_t, 31>& picks) {
    std::array<int, 32> a{};
    int off = 0;
    for (int j = 10; j < 31; ++j) {
        a[static_cast<std::size_t>(off + j)] = s8(picks[static_cast<std::size_t>(j)]);
        if (j == 15) {
            if (a[15] == -1) {
                a[15] = 0;
                a[16] = 1;
            } else {
                a[16] = 0;
            }
            off = 1;
        }
    }
    return a;
}

// The score percentage from the picks the race did not spend.
int Endgame::race_modifier(int e) const {
    auto& pl = s_.players;
    std::array<std::uint8_t, 31> picks{};
    for (int i = 0; i < 31; ++i) {
        picks[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(pl.u8(e, pPicks + i));
    }
    const auto st = pick_states(picks);
    const auto fl = pick_flags(picks);
    const auto& rec = s_.race_costs;
    const auto cost = [&rec](int idx) { return idx >= 0 && idx < 64 ? s8(rec[static_cast<std::size_t>(idx)]) : 0; };
    int left = r_.pick_budget;
    for (int i = 0; i < 9; ++i) {
        if (st[static_cast<std::size_t>(i)] != 0) {
            left -= cost(3 * i + st[static_cast<std::size_t>(i)] - 1);
        }
    }
    left -= cost(st[9] + costTotalAt);
    for (int i = 0; i < 22; ++i) {
        if (fl[static_cast<std::size_t>(10 + i)] == 1) {
            left -= cost(costFlagsAt + i);
        }
    }
    // In full it stays below 64,000, and times the most a table may give for a point below 32 bits.
    const auto kept = [this](int points) { return r_.whole_numbers ? points : s16(points); };
    left = kept(left);
    if (pl.u8(e, pTechFlag) == 3) {
        left = kept(left + r_.pick_bonus);
    }
    if (left > 0) {
        return r_.pick_unit * left + r_.pick_flat;
    }
    return r_.pick_flat;
}

// Sums for the score.
int Endgame::colony_population(int e) const {
    int t = 0;
    for (int c = 0; c < s_.num_colonies; ++c) {
        if (s_.colonies.i8(c, colOwner) == s16(e)) {
            t += s_.colonies.u8(c, colPop);
            t = r_.whole_numbers ? t : u16(t);
        }
    }
    return t;
}

int Endgame::conquest_points(int e) const {
    int t = 0;
    for (int k = 0; k < s_.num_players; ++k) {
        if (s_.players.u16_of(e, pConquered, k) != 0) {
            t += r_.conquest_points;
        }
    }
    return t;
}

std::array<int, 2> Endgame::tech_counts(int e) const {
    int a = 0;
    int b = 0;
    for (int i = 0; i < areas; ++i) {
        a += s_.players.u8(e, pAreas + i) == 3 ? 1 : 0;
    }
    for (int i = 0; i < flags8; ++i) {
        b += s_.players.u8(e, pFlags8 + i) != 0 ? 1 : 0;
    }
    return {a, b};
}

// The final score of an empire, part by part.
FinalScore Endgame::final_score(int e) const {
    auto& pl = s_.players;
    const bool whole = r_.whole_numbers;
    const auto word = [whole](std::int64_t v) { return whole ? static_cast<int>(v) : u16(v); };
    FinalScore f;
    f.conquest = word(conquest_points(e));
    const auto [a, b] = tech_counts(e);
    f.tech = word(r_.area_points * a + r_.flag_points * b);
    f.antares = pl.u8(e, pAntares) != 0 ? r_.antares_points : 0;
    f.orion = !r_.no_orion && pl.u8(e, pOrion) != 0 ? r_.orion_points : 0;
    f.council = pl.u8(e, pCouncil) != 0 ? r_.council_points : 0;
    const int cap = pl.u16(e, pCaptured);
    f.captured = word(td(cap * 2, (s_.galaxy_size & 0xFF) + 1));
    const int pop = colony_population(e);
    f.people = pop;
    std::int64_t t = static_cast<std::int64_t>((s_.galaxy_size & 0xFF) + 1) * r_.time_per_size + r_.time_base;
    const std::int64_t turns = s_.stardate - r_.start_stardate;
    t = t * s_.num_players - (whole ? turns : s16(turns));
    f.time = pop == 0 ? 0 : word(t);
    int total = 0;
    for (const int part : {f.orion, f.time, f.conquest, f.tech, f.antares, f.council, f.captured, f.people}) {
        total = word(std::int64_t{total} + part);
    }
    f.total = total;
    f.percent = race_modifier(e);
    if (whole) {
        // The people of the longer tables (#1764) and the numbers of a mod can leave 16 bits.
        const std::int64_t score = (std::int64_t{total} * f.percent + r_.score_round) / 100;
        f.score = static_cast<int>(std::clamp<std::int64_t>(score, -0x8000, 0x7FFF));
    } else {
        f.score = u16(td(static_cast<std::int64_t>(s16(total)) * s16(f.percent) + r_.score_round, 100));
    }
    OPENMOO2_LOG_TRACE("sim", "endgame: score of empire {}: total {}, percent {}, final {}", e, f.total, f.percent,
                       f.score);
    return f;
}

// Colonies per empire at a star, optionally only those the current player knows.
PerEmpire<int> Endgame::star_colony_counts(int star, bool restrict_to_visible) const {
    PerEmpire<int> arr{};
    for (int j = 0; j < stars_orbits; ++j) {
        const int pi = s_.stars.i16(star, starOrbit + 2 * j);
        if (pi <= -1) {
            continue;
        }
        const int ci = s_.planets.i16(pi, plColony);
        if (ci <= -1) {
            continue;
        }
        const int own = s_.colonies.i8(ci, colOwner);
        if (own <= -1) {
            continue;
        }
        bool vis = false;
        if (!restrict_to_visible || own == s_.current) {
            vis = true;
        } else if (own >= s_.num_players) {
            vis = false;
        } else {
            vis = s_.players.u8_of(s_.current, pContact, own) != 0;
        }
        if (vis && layout_of(s_.players).empire(own)) {
            ++arr[static_cast<std::size_t>(own)];
        }
    }
    return arr;
}

// Whose colour a star gets on the map: the current player if present, else who has most colonies.
int Endgame::star_mark(int star) const {
    auto& pl = s_.players;
    const bool restrict_to_visible = !empire_sees_all(pl.record(s_.current));
    const auto arr = star_colony_counts(star, restrict_to_visible);
    if (empire_entry(arr, s_.current) > 0) {
        return s_.current;
    }
    int best = 0;
    int who = -1;
    for (int k = 0; k < s_.num_players; ++k) {
        if (best < empire_entry(arr, k)) {
            best = empire_entry(arr, k);
            who = k;
        }
    }
    return who;
}

// Recomputes every star's mark and asks for the fleet updates.
void Endgame::ship_icons_update() {
    for (int s = 0; s < s_.num_stars; ++s) {
        s_.stars.w8(s, starMark, star_mark(s) & 0xFF);
    }
    push(EndEffectKind::fleet_update_a);
    push(EndEffectKind::fleet_update_b);
}

int Endgame::marked_stars() const {
    int n = 0;
    for (int s = 0; s < s_.num_stars; ++s) {
        n += s_.stars.u8(s, starMark) != 0xFF ? 1 : 0;
    }
    return n;
}

// Spy counts sit in the low 6 bits.
void Endgame::spy_set_count(int p, int o, int n) {
    s_.players.w8_of(p, pSpies, o, (s_.players.u8_of(p, pSpies, o) & 0xC0) | (n & 0x3F));
}

void Endgame::spy_return_home(int a, int b) {
    int n = spy_count(a, b);
    if (n != 0) {
        n += spy_count(a, a);
        spy_set_count(a, a, std::min(n, static_cast<int>(r_.max_spies)));
        spy_set_count(a, b, 0);
    }
}

// Removes an empire: colonies, leaders, ships, treaties, spies, money; notes who conquered it.
void Endgame::empire_eliminate(int e) {
    auto& pl = s_.players;
    pl.w8(e, pElim, 1);
    OPENMOO2_LOG_DEBUG("sim", "endgame: empire {} eliminated", e);
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.i8(c, colOwner) == s16(e) && s_.colonies.u8(c, colFlag6) != 0) {
            push(EndEffectKind::colony_destroy, {c, -1});
        }
    }
    for (int k = leaders_count - 1; k >= 0; --k) {
        if (s_.leaders.i8(k, ldOwner) == s16(e)) {
            constexpr int kFree = 0xFF, kOffered = 4, kDead = 0xFE;
            const int state = s_.leaders.u8(k, ldState);
            // Who only waits for an answer never served: free again. The original lets him die with the empire.
            const bool on_offer = r_.fix_no_offers_to_fallen && (state == kOffered || state == kFree);
            s_.leaders.w8(k, ldState, on_offer ? kFree : kDead);
            const int ref = s_.leaders.i16(k, ldRef);
            s_.leaders.w8(k, ldAux, 0);
            if (ref != -1) {
                if (s_.leaders.u8(k, ldKind) == 0) {
                    s_.ships.w16(ref, shLeader, 0xFFFF);
                } else {
                    s_.stars.w8_of(ref, starLeader, e, 0xFF);
                }
                s_.leaders.w16(k, ldRef, 0xFFFF);
            }
            if (r_.fix_gone_stays_gone && s_.leaders.u8(k, ldKind) == 0) {
                leave_every_ship(s_.ships, k);
            }
            s_.leaders.w8(k, ldOwner, 0xFF);
        }
    }
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        if (s_.ships.i8(i, shOwner) == s16(e)) {
            push(EndEffectKind::ship_remove, {i});
        }
    }
    ship_icons_update();
    for (int k = s_.num_players - 1; k >= 0; --k) {
        spy_set_count(e, k, 0);
        if (k != e) {
            spy_return_home(k, e);
        }
        for (const int base : {pTreaty, pTreaty2, pTreaty3}) {
            pl.w8_of(k, base, e, 0);
            pl.w8_of(e, base, k, 0);
        }
        pl.w16_of(k, pTreaty4, e, 0);
        pl.w16_of(e, pTreaty4, k, 0);
    }
    pl.w16(e, pTotalA, 0);
    pl.w16(e, pTotalB, 0);
    pl.w32(e, pTreasury, 0);
    const int killer = pl.u8(e, pKiller);
    if (!layout_of(s_.players).special(killer)) {
        pl.w16_of(killer, pConquered, e, s_.stardate);
    }
}

// Hands ships, technologies, colonies, spies and money of one empire to another, then removes it.
void Endgame::absorb_empire(int e, int master) {
    auto& pl = s_.players;
    OPENMOO2_LOG_DEBUG("sim", "endgame: empire {} absorbs empire {}", master, e);
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        if (s_.ships.i8(i, shOwner) == s16(e)) {
            s_.ships.w8(i, shOwner, master);
            const int lead = s_.ships.i16(i, shLeader);
            if (lead != -1) {
                push(EndEffectKind::leader_release, {lead});
                s_.ships.w16(i, shLeader, 0xFFFF);
            }
        }
    }
    ship_icons_update();
    // 1.31 goes over 83 numbers, those of the research fields, instead of all technologies.
    constexpr int kTechnologies = 0xCC;  // the ones an empire can gain; those above are the repeatable fields
    for (int t = (r_.fix_surrender_technologies ? kTechnologies : areas) - 1; t >= 0; --t) {
        if (pl.u8(e, pTechState + t) == 3) {
            if (!s_.may_get || s_.may_get(master, t)) {
                push(EndEffectKind::gain_tech, {master, t});
            }
        }
    }
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (s_.colonies.i8(c, colOwner) == s16(e)) {
            push(EndEffectKind::colony_transfer, {c, master});
            const int star = s_.planets.u8(s_.colonies.i16(c, colPlanet), plStar);
            push(EndEffectKind::star_refresh, {star});
        }
    }
    int total = spy_count(master, master);
    for (int k = s_.num_players; k > 0; --k) {
        total += s16(spy_count(e, k - 1));
    }
    spy_set_count(master, master, std::min(total, static_cast<int>(r_.max_spies)));
    pl.w16(master, pTotalA, pl.u16(master, pTotalA) + pl.u16(e, pTotalA));
    pl.w32(master, pTreasury, static_cast<std::int64_t>(pl.u32(master, pTreasury)) + pl.u32(e, pTreasury));
    pl.w8(e, pMaster, 0xFF);
    empire_eliminate(e);
}

// One star changes hands: colonies, marks and the leader there.
void Endgame::star_handover(int star, int e, int new_owner) {
    auto& st = s_.stars;
    OPENMOO2_LOG_TRACE("sim", "endgame: star {} passes from empire {} to {}", star, e, new_owner);
    for (int j = stars_orbits - 1; j >= 0; --j) {
        const int pi = st.i16(star, starOrbit + 2 * j);
        if (pi == -1) {
            continue;
        }
        const int ci = s_.planets.i16(pi, plColony);
        if (ci == -1) {
            continue;
        }
        if (s_.colonies.i8(ci, colOwner) == s16(e)) {
            push(EndEffectKind::colony_transfer, {ci, new_owner});
        }
    }
    int m = st.mask(star, starMask) & ~(1 << (e & 31));
    m |= 1 << (new_owner & 31);  // `set_mask` cuts what is no empire
    st.set_mask(star, starMask, m);
    st.add_to_mask(star, starPresent, 1 << (new_owner & 31));
    push(EndEffectKind::star_refresh, {star});
    st.w8(star, starAux, 0xFF);
    const int lead = st.i8_of(star, starLeader, e);
    if (lead != -1) {
        push(EndEffectKind::leader_to_pool, {lead});
        st.w8_of(star, starLeader, e, 0xFF);
    }
    st.w8_of(star, starHand, e, 0xFF);
}

}  // namespace openmoo2::sim
