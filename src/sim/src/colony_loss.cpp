// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony routines of a battle (docs/re/combat.md 7h, issue #187): a lost building with the colony recalculation,
// a destroyed colony, a colony changing hands, the race limits of the pops, bomb and biological hits, the ground side
// blocks of an invasion. Ported from the original's routines in their order (addresses in the comments).
#include <algorithm>
#include <array>
#include <cstdint>

#include "log_support.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

namespace {

// Record offsets.
// colony record
constexpr int kCoOwner = 0, kCoPlanet = 2, kCoOutpost = 6, kCoPopulation = 0xA, kCoPops = 0xC, kCoGrowth = 0xB4,
              kCoOfficerByte = 4, kCoQueue = 0x115, kCoQueueLast = 0x121, kCoBuildItem = 0x123, kCoProduction = 0x125,
              kCoBought = 0x12C, kCoInfantry = 0x130, kCoTanks = 0x132, kCoBuildings = 0x136;
// planet, star, player, leader and ship records
constexpr int kPlColony = 0, kPlStar = 2, kPlSize = 5, kPlType = 8;
constexpr int kStMasks = 0x38, kStGovernor = 0x42, kStOrbit = 0x4A;
constexpr int kPyControl = 0x28, kPyHome = 0x29, kPyTreasury = 0x32, kPyTech = 0x117, kPyGrievance = 0x6FF,
              kPyConquered = 0x202, kPyGovernment = 0x89F, kPyMindPick = 0x8B8, kPyFamous = 0x8BD;
constexpr int kLdSkills = 0x26, kLdState37 = 0x37;
constexpr int kShHull = 0x10, kShKind = 0x11, kShOwner = 0x63, kShLeader = 0x74;
constexpr int kHuman = 0x64;

// What `owner` holds against `attacker`. The invaders have no entry of their own: in the original's records their
// number is written into the field behind the array, which nothing reads; the records for 13 empires have no such
// place.
void add_grievance(RecordTable& players, int owner, int attacker, int points) {
    if (const EmpireLayout& lay = layout_of(players); lay.empire(attacker) || lay.slots == wide::kOld) {
        players.w16_of(owner, kPyGrievance, attacker, players.u16_of(owner, kPyGrievance, attacker) + points);
    }
}

// The low 16 bits as a signed number.
int s16(int v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v));
}

// the bombing record: little-endian 16-bit counters; byte 0 the attacker, byte 1 the colony
int rec16(const BombRecord& r, int off) {
    return static_cast<std::int16_t>(r[static_cast<std::size_t>(off)] | (r[static_cast<std::size_t>(off) + 1] << 8));
}
void set16(BombRecord& r, int off, int v) {
    r[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
    r[static_cast<std::size_t>(off) + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
}
void add16(BombRecord& r, int off, int v) {
    set16(r, off, rec16(r, off) + v);
}

// ground side blocks
void bset16(ground::Block& b, int off, int v) {
    b[static_cast<std::size_t>(off)] = static_cast<std::uint8_t>(v & 0xFF);
    b[static_cast<std::size_t>(off) + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
}
int bget16(const ground::Block& b, int off) {
    return s16(ground::word(b, off));
}

}  // namespace

// Holds references only; `env` supplies what lives outside the economy (messages, technology, leaders).
ColonyLoss::ColonyLoss(EconomyState& state, const ColonyAttackRules& rules, const ColonyAttackEnv& env)
    : s_(state), r_(rules), env_(env), econ_(state, *rules.economy) {}

// ---- queue (0xB1E19, 0xB20ED, 0xB20A1, 0xB1C5D / 0xB206F)
// ------------------------------------------------------------
void ColonyLoss::delete_queue_slot(int c, int slot) {
    auto& col = s_.colonies;
    if (slot == -1) {
        return;
    }
    const int item = col.i16(c, kCoQueue + 2 * slot);
    OPENMOO2_LOG_TRACE("sim", "colony {}: queue slot {} (item {}) deleted", c, slot, item);
    if (item <= -100) {  // a ship under construction is released
        econ_.release_queued_ship(-(item + 100));
    }
    // The slots behind move up; a "repeat" marker (-10) that lands in the slot is squeezed out as well.
    do {
        for (int j = slot; j < 6; ++j) {
            col.w16(c, kCoQueue + 2 * j, col.u16(c, kCoQueue + 2 * (j + 1)));
        }
        col.w16(c, kCoQueueLast, 0xFFFF);
    } while (col.i16(c, kCoQueue + 2 * slot) == -10);
}

// Seven times the first slot, so that every ship under construction is released.
void ColonyLoss::clear_queue(int c) {
    for (int k = 0; k < 7; ++k) {
        delete_queue_slot(c, 0);
    }
}

// Deletes every slot that holds `item`.
void ColonyLoss::delete_from_queue(int c, int item) {
    const auto first = [this, c, item] {
        for (int k = 0; k < 7; ++k) {
            if (s_.colonies.i16(c, kCoQueue + 2 * k) == item) {
                return k;
            }
        }
        return -1;
    };
    for (int slot = first(); slot != -1; slot = first()) {
        delete_queue_slot(c, slot);
    }
}

// ---- star masks (0xE5296): every byte +0x38..+0x40 except +0x3A
// ------------------------------------------------------
// One bit per empire in each mask: a colony there, and what its buildings and technologies give the star.
void ColonyLoss::star_masks(int star) {
    OPENMOO2_LOG_TRACE("sim", "star {}: masks rebuilt", star);
    auto& st = s_.stars;
    for (const int off : {0x38, 0x39, 0x3E, 0x3D, 0x3B, 0x3C, 0x3F, 0x40}) {
        st.set_mask(star, off, 0);
    }
    const auto& col = s_.colonies;
    const auto& pl = s_.players;
    for (int slot = 4; slot >= 0; --slot) {
        const int planet = st.i16(star, kStOrbit + 2 * slot);
        if (planet == -1) {
            continue;
        }
        const int c = s_.planets.i16(planet, kPlColony);
        if (c == -1) {
            continue;
        }
        const int o = col.i8(c, kCoOwner);
        const int bit = 1 << (o & 31);
        const auto or_in = [&st, star, bit](int off) { st.add_to_mask(star, off, bit); };
        or_in(0x38);
        if (col.u8(c, 0x163) != 0) {
            or_in(0x39);
        }
        if (col.u8(c, 0x15E) != 0 || col.u8(c, 0x13E) != 0 || col.u8(c, 0x15F) != 0) {
            if (pl.u8(o, 0x1CB) == 3) {
                or_in(0x3B);
            }
            if (pl.u8(o, 0x1C7) == 3) {
                or_in(0x3C);
            }
        }
        if (col.u8(c, 0x139) != 0) {
            or_in(0x3F);
        }
        if (col.u8(c, 0x144) != 0) {
            or_in(0x40);
        }
        if (pl.u8(o, 0x17A) == 3) {
            or_in(0x3E);
        }
        if (pl.u8(o, 0x1C1) == 3) {
            or_in(0x3D);
        }
    }
}

// ---- 0x145EA
// ---------------------------------------------------------------------------------------------------------
// A building is gone (sold, bombed, lost with the owner) and what depended on it follows.
void ColonyLoss::remove_building(int c, int kind) {
    OPENMOO2_LOG_DEBUG("sim", "colony {}: building {} removed", c, kind);
    auto& col = s_.colonies;
    col.w8(c, kCoBuildings + kind, 0);
    const int k = kind & 0xFFFF;
    const auto star = [this, c] { return s_.planets.u8(col_planet(c), kPlStar); };
    const auto recalc = [this, c] {
        econ_.environment(c);
        population_limits(c);
        env_.colony_calculation(c);
    };
    // queued items that need the building go: ships of hull class 2 and up (the stations), transports (kind 2)
    const auto drop_ships = [this, c](const auto& gone) {
        for (int slot = 0; slot < 7; ++slot) {
            const int item = s_.colonies.i16(c, kCoQueue + 2 * slot);
            if (item <= -100 && gone(-(item + 100))) {
                delete_queue_slot(c, slot);
                --slot;
            }
        }
    };
    switch (k) {
        case 3:
        case 14:
            star_masks(star());
            break;
        case 8:
        case 40:
        case 41:
            drop_ships([this](int ship) { return s_.ships.u8(ship, kShHull) >= 2; });
            star_masks(star());
            break;
        case 9:
            new_home_planet(col.i8(c, kCoOwner), c);
            break;
        case 15:
            recalc();
            break;
        case 22:
            drop_ships([this](int ship) { return s_.ships.u8(ship, kShKind) == 2; });
            break;
        case 23:
        case 24:
        case 28:
            if (s_.planets.u8(col_planet(c), kPlType) < 2) {
                delete_from_queue(c, 0x2C);
            }
            recalc();
            break;
        case 45:
            star_masks(star());
            env_.recompute_etas(col.i8(c, kCoOwner), true);
            break;
        default:
            break;
    }
}

// ---- 0xECB65
// ---------------------------------------------------------------------------------------------------------
void ColonyLoss::new_home_planet(int owner, int colony) {
    const auto& col = s_.colonies;
    int best = -1;
    int most = 0;
    for (int c = s_.num_colonies - 1; c >= 0; --c) {
        if (c != colony && col.i8(c, kCoOwner) == owner && col.u8(c, kCoPopulation) >= most) {
            most = col.u8(c, kCoPopulation);
            best = c;
        }
    }
    s_.players.w16(owner, kPyHome, best == -1 ? 0xFFFF : col.u16(best, kCoPlanet));
    OPENMOO2_LOG_DEBUG("sim", "empire {}: home planet moves from colony {} to colony {}", owner, colony, best);
}

// ---- 0xDCCCC: the governor of the star leaves with the empire's last colony there
// ------------------------------------
int ColonyLoss::leader_at_lost_colony(int colony) {
    const int owner = s_.colonies.i8(colony, kCoOwner);
    const int star = s_.planets.u8(col_planet(colony), kPlStar);
    const int lid = s_.stars.i8_of(star, kStGovernor, owner);
    if (lid == -1) {
        return -1;
    }
    for (int slot = 4; slot >= 0; --slot) {
        const int planet = s_.stars.i16(star, kStOrbit + 2 * slot);
        if (planet == -1) {
            continue;
        }
        const int c = s_.planets.i16(planet, kPlColony);
        if (c != -1 && s_.colonies.i8(c, kCoOwner) == owner && c != colony) {
            return -1;  // another colony of the empire keeps the governor
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {}: governor {} of star {} leaves (pool={})", colony, owner, lid,
                       star, s_.leaders.i8(lid, kLdState37) > 0);
    int removed = -1;
    if (s_.leaders.i8(lid, kLdState37) > 0) {
        env_.officer_pool(lid);
    } else {
        env_.officer_remove(lid);
        removed = lid;
    }
    s_.stars.w8_of(star, kStGovernor, owner, 0xFF);
    return removed;
}

// ---- 0x2401F (as Events::clear_events_of_colony): events at the colony end; events at its star end when fewer than
// two empires have colonies there ------------------------------------------------------------------------------------
void ColonyLoss::clear_colony_events(int colony) {
    auto& ev = s_.events;
    const auto running = [&ev](int k) {
        const int st = ev.u8(k, 1);
        return st == 2 || st == 4 || st == 6;
    };
    const auto done = [&ev](int k) {
        OPENMOO2_LOG_DEBUG("sim", "event {} ends with its colony or star", k);
        ev.w8(k, 1, 3);
        ev.w8(k, 0, 0xFF);
    };
    for (const int k : {2, 16, 17}) {
        if (running(k) && ev.i16(k, 3) == s16(colony)) {
            done(k);
        }
    }
    const int star = s_.planets.u8(col_planet(colony), kPlStar);
    for (const int k : {25, 14, 24}) {
        if (running(k) && ev.i16(k, 3) == star) {
            int n = 0;
            for (int p = 0; p < s_.num_players; ++p) {
                n += (s_.stars.mask(star, kStMasks) >> (p & 31)) & 1;
            }
            if (n < 2) {
                done(k);
            }
        }
    }
}

// ---- 0xDCDAC
// ---------------------------------------------------------------------------------------------------------
void ColonyLoss::destroy_colony(int c, int cause) {
    auto& col = s_.colonies;
    const int planet = col_planet(c);
    const int star = s_.planets.u8(planet, kPlStar);
    clear_colony_events(c);
    const int leader = leader_at_lost_colony(c);
    if (cause != -1) {
        env_.message(col.i16(c, kCoPlanet), cause, leader, col.u8(c, kCoOutpost), col.i8(c, kCoOwner));
    }
    const int owner = col.i8(c, kCoOwner);
    OPENMOO2_LOG_DEBUG("sim", "colony {} of empire {} destroyed (planet {}, star {}, cause {})", c, owner, planet, star,
                       cause);
    if (s_.players.u16(owner, kPyHome) == col.u16(c, kCoPlanet)) {
        new_home_planet(owner, c);
    }
    clear_queue(c);
    const bool slowed = col.u8(c, 0x163) != 0;
    s_.planets.w16(col.i16(c, kCoPlanet), kPlColony, 0xFFFF);
    for (int o = 0; o < col.record_size(); ++o) {
        col.w8(c, o, 0);
    }
    col.w8(c, kCoOwner, 0xFF);
    col.w16(c, kCoPlanet, 0xFFFF);
    star_masks(star);
    // fix.fleets.turns_after_lost_colony: nothing slows the others' fleets there now. The original forgets them (R220).
    if (slowed && r_.economy->fix_turns_after_lost_colony) {
        env_.recompute_etas(owner, false);
    }
}

// ---- 0xEC97C
// ---------------------------------------------------------------------------------------------------------
// Pops above the limit of their race for this planet leave, one by one.
void ColonyLoss::population_limits(int c) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    std::array<std::uint8_t, 0x2A> seen{};
    std::array<int, 16> limit{};
    limit.fill(-1);
    const auto pop = [&col, c](int k) { return col.u32(c, kCoPops + 4 * k); };
    // The limit of every race present.
    for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
        const int r = static_cast<int>(pop(k) & 0xF);
        if (r >= lay.people_kinds()) {
            OPENMOO2_LOG_WARN("sim", "colony {}: a colonist of race {} outside the table is ignored", c, r);
            s_.notes.emplace_back("population limits: a pop of race " + std::to_string(r) + " outside the table");
            continue;
        }
        auto& l = limit[static_cast<std::size_t>(r)];
        if (l == -1) {
            l = econ_.colony_race_max_pop(c, r);
            if (l >= 0 && l < static_cast<int>(seen.size())) {
                seen[static_cast<std::size_t>(l)] = 1;
            } else {
                OPENMOO2_LOG_WARN("sim", "colony {}: limit {} of race {} is outside the table", c, l, r);
                s_.notes.emplace_back("population limits: a race limit outside the original's table");
            }
        }
    }
    // the pops in random order (the int shuffle 0xFEA3C: one draw per element, also the last)
    const int n = col.u8(c, kCoPopulation);
    for (int i = 0; i < n; ++i) {
        const int j = s16(rnd(n - i) + i - 1);
        const std::uint32_t a = pop(i);
        col.w32(c, kCoPops + 4 * i, pop(j));
        col.w32(c, kCoPops + 4 * j, a);
    }
    // From the lowest limit up: while more pops of the races with that limit or less live here, one leaves.
    const int owner = col.i8(c, kCoOwner);
    for (int lim = 1; lim < 0x2A; ++lim) {
        if (seen[static_cast<std::size_t>(lim)] == 0) {
            continue;
        }
        for (;;) {
            int p9 = -1, p8 = -1, own = -1, own_bits = -1, other = -1, count = 0;
            for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
                const int r = static_cast<int>(pop(k) & 0xF);
                if (r >= lay.people_kinds() || limit[static_cast<std::size_t>(r)] > lim) {
                    continue;
                }
                ++count;
                if (r == lay.native()) {
                    p9 = k;
                } else if (r == lay.android()) {
                    p8 = k;
                } else if (owner == r) {
                    own = k;
                } else if (owner == lay.home_of(pop(k))) {
                    own_bits = k;
                } else {
                    other = k;
                }
            }
            if (lim >= count) {
                break;
            }
            // one pop leaves (natives first, then foreign pops, conquered own pops, androids, the owner's race); the
            // last pop takes its place
            const int last = col.u8(c, kCoPopulation) - 1;
            col.w8(c, kCoPopulation, last);
            const int k = p9 != -1 ? p9 : other != -1 ? other : own_bits != -1 ? own_bits : p8 != -1 ? p8 : own;
            OPENMOO2_LOG_DEBUG("sim", "colony {}: a colonist of race {} leaves (limit {}), {} left", c, pop(k) & 0xF,
                               lim, last);
            col.w32(c, kCoPops + 4 * k, pop(last));
        }
    }
    if (s16(econ_.food_per_farmer_x2(c, owner)) == 0) {  // nothing grows: farmers become workers
        for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
            const std::uint32_t w = pop(k);
            if ((w & 0x180) == 0 && EmpireLayout::kind_of(w) != lay.android()) {
                col.w32(c, kCoPops + 4 * k, (w & ~0x180U) | 0x80U);
            }
        }
    }
}

// ---- 0xECBF7: the pops and the colony record of a colony changing hands
// ----------------------------------------------
void ColonyLoss::population_owner(int c, int owner) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    auto& pl = s_.players;
    const int old = col.i8(c, kCoOwner);
    if (const int leader = leader_at_lost_colony(c); leader != -1) {
        env_.leader_lost(leader, old, col_planet(c));
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {} passes from empire {} to empire {} ({} colonists)", c, old, owner,
                       col.u8(c, kCoPopulation));
    add_grievance(pl, old, owner, col.u8(c, kCoPopulation));
    if (col.u8(c, kCoBuildings + 9) != 0) {
        remove_building(c, 9);
    }
    if (pl.u16(col.i8(c, kCoOwner), kPyHome) == col.u16(c, kCoPlanet)) {
        new_home_planet(col.i8(c, kCoOwner), c);
    }
    col.w8(c, kCoOwner, owner);
    const int star = s_.planets.u8(col_planet(c), kPlStar);
    star_masks(star);  // 0xE53CD
    if (col.u8(c, 0x163) != 0) {
        env_.recompute_etas(-1, true);
    }
    if (pl.i16(owner, kPyHome) == -1) {
        pl.w16(owner, kPyHome, col.u16(c, kCoPlanet));
    }
    col.w8(c, 0x129, 0);
    if (pl.i8(owner, kPyGovernment) / 2 == 3) {  // these governments sell two buildings at half price
        if (col.u8(c, kCoBuildings + 0x14) != 0) {
            remove_building(c, 0x14);
            pl.w32(owner, kPyTreasury,
                   static_cast<std::int32_t>(pl.u32(owner, kPyTreasury)) + r_.economy->building_cost[0x14] / 2);
        }
        if (col.u8(c, kCoBuildings + 0x1F) != 0) {
            remove_building(c, 0x1F);
            pl.w32(owner, kPyTreasury,
                   static_cast<std::int32_t>(pl.u32(owner, kPyTreasury)) + r_.economy->building_cost[0x1F] / 2);
        }
    }
    // the pops: the new owner's race (and natives, androids) become loyal citizens; pops whose former owner is the
    // new owner lose the conquered mark, the others get it (an owner with the race pick +0x8B8 makes them all loyal)
    const std::uint32_t me = lay.home_bits(owner);
    for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
        std::uint32_t w = col.u32(c, kCoPops + 4 * k);
        const int r = static_cast<int>(w & 0xF);
        if (r == owner ||
            (r != lay.android() && r != lay.native() && lay.home_of(w) != owner && pl.u8(owner, kPyMindPick) != 0)) {
            w = (w & ~(0x400U | lay.home)) | me;
        } else if (r == lay.android() || r == lay.native()) {
            w = (w & ~lay.home) | me;
        } else if (lay.home_of(w) == owner) {
            w &= ~0x400U;
        } else {
            w |= 0x400U;
        }
        col.w32(c, kCoPops + 4 * k, w);
    }
    econ_.environment(c);
    population_limits(c);
    clear_queue(c);
    col.w16(c, kCoProduction, 0);
    if (r_.economy->fix_conquered_purchase) {
        col.w16(c, kCoBought, 0);
    }
    col.w16(c, kCoBuildItem, 0xFFD8);
    col.w8(c, 0x12E, 0);
    col.w8(c, 0x12F, 4);
    col.w8(c, 0x141, 0);
    star_masks(star);
    col.w8(c, 0xDC, 0);
}

// ---- 0xECF41
// ---------------------------------------------------------------------------------------------------------
void ColonyLoss::change_owner(int c, int owner, InvasionResult* info) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    const int old = col.i8(c, kCoOwner);
    add_grievance(pl, old, owner, 10);
    env_.taken(old, owner, col.i16(c, kCoPlanet));
    population_owner(c, owner);
    if (col.u8(c, kCoBuildings + 2) != 0) {
        remove_building(c, 2);
    }
    if (col.u8(c, kCoBuildings + 0x16) != 0) {
        remove_building(c, 0x16);
    }
    if (col.u8(c, kCoBuildings + 1) != 0) {
        remove_building(c, 1);
    }
    col.w8(c, 0x134, 0);
    col.w8(c, 0x135, 0);
    col.w16(c, kCoInfantry, 0);
    col.w16(c, kCoTanks, 0);
    const int captured = pl.u16(owner, kPyConquered) + col.u8(c, kCoPopulation);
    pl.w16(owner, kPyConquered, r_.combat->whole_numbers ? std::min(captured, 0xFFFF) : captured);
    if (info == nullptr) {
        return;
    }
    // captured technologies: first those of the colony's buildings (a chance per building, less for each one taken),
    // then those the old owner knows (a chance per pop, by weight); at most four
    const bool human_owner = pl.u8(owner, kPyControl) == kHuman;
    std::array<int, 4> got{};
    int count = 0;
    const int chance = human_owner ? 0x7D : s_.difficulty * 5 + 0x73;
    for (int b = 48; b >= 0; --b) {
        if (col.u8(c, kCoBuildings + b) == 0) {
            continue;
        }
        const int tech = s16(r_.ai->building_tech[static_cast<std::size_t>(b)]);
        if (!env_.may_get_tech(owner, tech)) {
            continue;
        }
        const int next = count + 1;
        if (rnd(1000) <= chance / next) {
            got[static_cast<std::size_t>(count)] = tech;
            count = next;
            env_.gain_tech(owner, tech);
            if (next == 4) {
                break;
            }
        }
    }
    if (count < 4) {
        const int chance2 = human_owner ? 0x41 : s_.difficulty * 5 + 0x37;
        int n = col.u8(c, kCoPopulation);
        std::array<int, 0xD4> weight{};
        for (int t = 0xCB; t >= 0; --t) {
            if (pl.u8(old, kPyTech + t) == 3 && env_.may_get_tech(owner, t)) {
                weight[static_cast<std::size_t>(t)] = 1;
            }
        }
        do {
            const int next = count + 1;
            if (rnd(1000) <= chance2 / next) {
                int total = 0;
                for (int t = 0; t < 0xCC; ++t) {
                    total += weight[static_cast<std::size_t>(t)];
                }
                int pick = -1;
                if (total > 0) {  // the weighted choice 0xFE92D
                    int r = rnd(total);
                    pick = 0;
                    while (weight[static_cast<std::size_t>(pick)] < r) {
                        r -= weight[static_cast<std::size_t>(pick)];
                        ++pick;
                    }
                }
                if (pick == -1) {
                    n = 0;
                } else {
                    weight[static_cast<std::size_t>(pick)] = 0;
                    got[static_cast<std::size_t>(count)] = pick;
                    count = next;
                    env_.gain_tech(owner, pick);
                }
            }
            --n;
        } while (n > 0 && count < 4);
    }
    OPENMOO2_LOG_DEBUG("sim", "colony {}: empire {} captures {} technologies from empire {} [{}]", c, owner, count, old,
                       joined(got));
    info->techs = got;
    info->tech_count = count;
    info->planet = col.i16(c, kCoPlanet);
}

// ---- bomb and biological hits (0xDCEBD, 0xDD13E, 0xDD2F2)
// ------------------------------------------------------------
// One bomb hit: a random building, troop, the production or a colonist. Returns the hits used (0 = nothing left that
// `budget` pays for).
int ColonyLoss::bomb_hit(int c, BombRecord& rec, int budget) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    const int owner = col.i8(c, kCoOwner);
    const int attacker = static_cast<std::int8_t>(rec[0]);
    std::array<int, 0x31> list{};
    int n = 0;
    for (int b = 48; b >= 0; --b) {
        if (col.u8(c, kCoBuildings + b) != 0 && b != 9 && b != 26 && b != 27 && b != 42 && b != 47 && b != 8 &&
            b != 40 && b != 41) {
            list[static_cast<std::size_t>(n++)] = b;
        }
    }
    int total = n + col.i16(c, kCoTanks) + col.i16(c, kCoInfantry);
    if (col.i16(c, kCoProduction) != 0) {
        ++total;
    }
    int used = 0;
    if (col.u8(c, kCoPopulation) == 1) {
        if (total == 0) {  // only the last pop is left
            const int race = static_cast<int>(col.u32(c, kCoPops) & 0xF);
            if (col.i16_of(c, kCoGrowth, race) <= 100) {
                add16(rec, 0xC, 1);
                col.w16_of(c, kCoGrowth, race, 0);
                col.w8(c, kCoPopulation, 0);
                if (col.u8(c, kCoBuildings + 9) != 0) {
                    remove_building(c, 9);
                }
                rec[0x42] = 1;
                add_grievance(pl, col.i8(c, kCoOwner), attacker, 10);
            } else {
                col.w16_of(c, kCoGrowth, race, col.i16_of(c, kCoGrowth, race) - 100);
            }
            used = 1;
            rec[0x41] = 1;
        }
    } else {
        total += col.u8(c, kCoPopulation);
    }
    if (used != 0 || total == 0) {
        return used;
    }
    int idx = rnd(total) - 1;
    OPENMOO2_LOG_TRACE("sim", "colony {}: bomb draws {} of {} targets ({} buildings)", c, idx, total, n);
    if (idx < n) {
        const int b = list[static_cast<std::size_t>(idx)];
        remove_building(c, b);
        rec[static_cast<std::size_t>(0xE + b)] = 1;
    } else {
        idx -= n;
        if (idx < col.i16(c, kCoInfantry)) {
            int cost = pl.u8(owner, 0x1A7) == 3 ? 2 : 1;
            if (pl.u8(owner, 0x8AA) != 0) {
                ++cost;
            }
            if (cost > budget) {
                return 0;
            }
            col.w16(c, kCoInfantry, col.i16(c, kCoInfantry) - 1);
            rec[0x41] = 1;
            add16(rec, 8, 1);
            return cost;
        }
        idx -= col.i16(c, kCoInfantry);
        if (idx < col.i16(c, kCoTanks)) {
            int cost = pl.u8(owner, 0x12F) == 3 ? 3 : 2;
            if (pl.u8(owner, 0x8AA) != 0) {
                ++cost;
            }
            if (cost > budget) {
                return 0;
            }
            col.w16(c, kCoTanks, col.i16(c, kCoTanks) - 1);
            rec[0x41] = 1;
            add16(rec, 0xA, 1);
            return cost;
        }
        idx -= col.i16(c, kCoTanks);
        if (idx < col.i16(c, kCoProduction)) {  // the production in progress is lost
            set16(rec, 0x43, col.u16(c, kCoProduction));
            col.w16(c, kCoProduction, 0);
        } else {
            // A pop dies; the index counts from the first pop although the production took one place of the draw
            // range, so it may point one past the last pop (the original's quirk, kept).
            add16(rec, 0xC, 1);
            const int last = col.u8(c, kCoPopulation) - 1;
            col.w8(c, kCoPopulation, last);
            col.w32(c, kCoPops + 4 * idx, col.u32(c, kCoPops + 4 * last));
            add_grievance(pl, col.i8(c, kCoOwner), attacker, 1);
        }
    }
    rec[0x41] = 1;
    return 1;
}

// A biological weapon kills a colonist or a troop unit.
void ColonyLoss::biological_hit(int c, BombRecord& rec) {
    auto& col = s_.colonies;
    auto& pl = s_.players;
    const int attacker = static_cast<std::int8_t>(rec[0]);
    // a reservoir pick among the pops that are not androids
    int pick = -1;
    int seen = 0;
    for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
        if (EmpireLayout::kind_of(col.u32(c, kCoPops + 4 * k)) != layout_of(s_.players).android()) {
            ++seen;
            if (rnd(seen) == 1) {
                pick = k;
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "colony {}: biological hit, colonist {} picked", c, pick);
    if (pick < 0) {
        return;
    }
    rec[0x41] = 1;
    const auto kill_infantry = [&col, &rec, c] {
        col.w16(c, kCoInfantry, col.i16(c, kCoInfantry) - 1);
        add16(rec, 8, 1);
    };
    const auto kill_tank = [&col, &rec, c] {
        col.w16(c, kCoTanks, col.i16(c, kCoTanks) - 1);
        add16(rec, 0xA, 1);
    };
    const int pop = col.u8(c, kCoPopulation);
    if (pop >= 2) {
        const int inf = col.i16(c, kCoInfantry);
        if (rnd(pop + inf + col.i16(c, kCoTanks)) <= pop) {
            add16(rec, 0xC, 1);
            add16(rec, 0x3F, 1);
            col.w8(c, kCoPopulation, pop - 1);
            col.w32(c, kCoPops + 4 * pick, col.u32(c, kCoPops + 4 * (pop - 1)));
            add_grievance(pl, col.i8(c, kCoOwner), attacker, 1);
            return;
        }
        // without infantry the tanks die, even when there are none (the original's quirk, kept)
        if (inf != 0 && rnd(inf + col.i16(c, kCoTanks)) <= inf) {
            kill_infantry();
            return;
        }
        kill_tank();
        return;
    }
    const int inf = col.i16(c, kCoInfantry);
    if (inf != 0 && rnd(inf + col.i16(c, kCoTanks)) <= inf) {
        kill_infantry();
        return;
    }
    if (col.i16(c, kCoTanks) != 0) {
        kill_tank();
        return;
    }
    // the last pop
    const int race0 = static_cast<int>(col.u32(c, kCoPops) & 0xF);
    if (col.i16_of(c, kCoGrowth, race0) <= 100) {
        add16(rec, 0xC, 1);
        add16(rec, 0x3F, 1);
        col.w16_of(c, kCoGrowth, race0, 0);
        col.w8(c, kCoPopulation, 0);
        for (int b = 48; b >= 0; --b) {
            if (col.u8(c, kCoBuildings + b) != 0) {
                return;  // a colony with buildings stays (without pops)
            }
        }
        rec[0x42] = 1;
        add_grievance(pl, col.i8(c, kCoOwner), attacker, 10);
        return;
    }
    const int race = static_cast<int>(col.u32(c, kCoPops + 4 * pick) & 0xF);
    col.w16_of(c, kCoGrowth, race, col.i16_of(c, kCoGrowth, race) - 100);
}

namespace {

// The 32-bit count of bomb hits used, at 0x45 of the record.
void add_hits_used(BombRecord& rec, int used) {
    std::uint32_t sum = 0;
    for (int k = 3; k >= 0; --k) {
        sum = (sum << 8) | rec[static_cast<std::size_t>(0x45 + k)];
    }
    sum += static_cast<std::uint32_t>(used);
    for (int k = 0; k < 4; ++k) {
        rec[static_cast<std::size_t>(0x45 + k)] = static_cast<std::uint8_t>((sum >> (8 * k)) & 0xFF);
    }
}

}  // namespace

void ColonyLoss::apply_bomb_hits(BombRecord& rec) {
    const int c = bombed_colony(rec);
    int bio = rec16(rec, 6);
    int bombs = rec16(rec, 3);
    OPENMOO2_LOG_DEBUG("sim", "colony {}: {} bomb and {} biological hits of empire {}", c, bombs, bio,
                       static_cast<std::int8_t>(rec[0]));
    // Biological hits first.
    while (bombs + bio > 0) {
        if (bio == 0) {
            const int used = bomb_hit(c, rec, bombs);
            if (used == 0) {
                bombs = 0;
            } else {
                bombs -= used;
                add_hits_used(rec, used);
            }
        } else {
            biological_hit(c, rec);
            --bio;
        }
    }
}

// One hit for the bombing popup, with the draws its pictures make. Returns the hits left, -1 = the bombs end.
int ColonyLoss::popup_bomb_hit(BombRecord& rec) {
    OPENMOO2_LOG_TRACE("sim", "colony {}: popup hit, {} bombs and {} biological left", bombed_colony(rec),
                       rec16(rec, 3), rec16(rec, 6));
    constexpr int kExplosion = 32;  // pixels
    constexpr int kBioSpread = 40;
    const int c = bombed_colony(rec);
    const int bio = rec16(rec, 6);
    const int bombs = rec16(rec, 3);
    if (bombs + bio <= 0) {
        return 0;
    }
    if (bio != 0) {
        biological_hit(c, rec);
        set16(rec, 6, bio - 1);
        (void)rnd(kBioSpread);
        (void)rnd(kBioSpread);
        return bombs + bio - 1;
    }
    const int used = bomb_hit(c, rec, bombs);
    if (used == 0) {
        set16(rec, 3, 0);
        return -1;
    }
    set16(rec, 3, bombs - used);
    const auto size =
        std::min(static_cast<std::size_t>(s_.planets.u8(col_planet(c), kPlSize)), kColonyPictureWidth.size() - 1);
    const int spread = 2 * std::abs(kColonyPictureWidth[size] / 2 - kExplosion);
    for (int k = used == bombs ? 1 : std::min(used, 5); k > 0; --k) {
        (void)rnd(spread);
        (void)rnd(spread);
    }
    return bombs - used;
}

// ---- the ground side blocks of an invasion (0xEC831 with 0xEC61E, 0xEC2FD, 0xEC2AF)
// ----------------------------------
// How many infantry the colony holds: by planet size, half without the pick at +0x8BD, at least 1.
int ColonyLoss::infantry_limit(int c) const {
    const int size = s_.planets.u8(col_planet(c), kPlSize);
    const auto& base = r_.economy->ground_force_base;
    int v = size < static_cast<int>(base.size()) ? base[static_cast<std::size_t>(size)] : 0;
    if (s_.players.u8(s_.colonies.i8(c, kCoOwner), kPyFamous) == 0) {
        v /= 2;
    }
    return v == 0 ? 1 : v;
}

// `a` = the attackers (the first `n` ships of `fleet`), `b` = the defenders of colony `c`.
void ColonyLoss::invasion_info(const std::vector<int>& fleet, int n, int c, ground::Block& a, ground::Block& b) const {
    OPENMOO2_LOG_TRACE("sim", "colony {}: invasion blocks for {} ships of the fleet", c, n);
    const auto& col = s_.colonies;
    a.fill(0);
    bset16(a, 0, s_.ships.i8(fleet.at(0), kShOwner));
    bset16(a, 0x22, col.i8(c, kCoOwner));
    bset16(a, 0x1A, c);
    bset16(a, 0x20, n);
    for (int k = n - 1; k >= 0; --k) {
        if (s_.ships.u8(fleet.at(static_cast<std::size_t>(k)), kShKind) == 2) {
            bset16(a, 0xC, bget16(a, 0xC) + 4);  // four troops per transport
        }
    }
    b.fill(0);
    bset16(b, 0x20, n);
    const ground::Troop ta = ground::troop_block(*r_.combat, s_.players, s_.difficulty, bget16(a, 0), 0);
    std::copy(ta.begin(), ta.end(), a.begin() + 0x24);
    // the attacker's best commando officer on the fleet (0xEC2FD)
    for (int k = n - 1; k >= 0; --k) {
        const int lid = s_.ships.i16(fleet.at(static_cast<std::size_t>(k)), kShLeader);
        if (lid < 0 || s_.leaders.u8(lid, kLdState37) != 0) {
            continue;
        }
        const auto skills = s_.leaders.u32(lid, kLdSkills);
        int v = 0;
        if ((skills & 8U) != 0) {
            v = (s16(econ_.officer_level(lid)) * 15 + 16) / 2;
        } else if ((skills & 4U) != 0) {
            v = (econ_.officer_level(lid) + 1) * 5;
        }
        if (bget16(a, 0x34) < s16(v)) {
            bset16(a, 0x34, v);
            a[0x36] = static_cast<std::uint8_t>(lid & 0xFF);
        }
    }
    defender_side(c, a, b);
}

namespace {

// The troops of a colony with their items, the militia and the governor; not yet the strengths of the classes.
ground::Block colony_troops(const EconomyState& s, const Economy& econ, const CombatRules& rules, int c) {
    const auto& col = s.colonies;
    ground::Block b{};
    bset16(b, 0, col.i8(c, kCoOwner));
    bset16(b, 0x22, -1);
    bset16(b, 0x1A, c);
    bset16(b, 0xA, col.u16(c, kCoTanks));
    bset16(b, 0xC, col.u16(c, kCoInfantry));
    // militia: a fifth of the pops of player races that are not conquered (0xEC61E)
    int free_pops = 0;
    for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
        const std::uint32_t w = col.u32(c, kCoPops + 4 * k);
        if (layout_of(s.players).people_of_empire(EmpireLayout::kind_of(w)) && (w & 0x400) == 0) {
            ++free_pops;
        }
    }
    bset16(b, 0xE, free_pops / 5);
    const ground::Troop tb = ground::troop_block(rules, s.players, s.difficulty, bget16(b, 0), 1);
    std::copy(tb.begin(), tb.end(), b.begin() + 0x24);
    // the colony's governor (0xEC2AF); its byte takes the colony record's byte +4 (the original's quirk: 255, so no box
    // names him), with fix.ui.troop_numbers the officer's own number
    if (const int lid = econ.colony_officer(c); lid != -1) {
        const auto skills = s.leaders.u32(lid, kLdSkills);
        if ((skills & 8U) != 0) {
            bset16(b, 0x34, (econ.officer_level(lid) + 1) * 3);
        } else if ((skills & 4U) != 0) {
            bset16(b, 0x34, (econ.officer_level(lid) + 1) * 2);
        }
        if (bget16(b, 0x34) > 0) {
            b[0x36] = static_cast<std::uint8_t>(rules.fix_troop_numbers ? lid : col.u8(c, kCoOfficerByte));
        }
    }
    return b;
}

ground::Troop troop_of(const ground::Block& b) {
    ground::Troop t{};
    std::copy(b.begin() + 0x24, b.begin() + 0x24 + ground::kTroop, t.begin());
    return t;
}

}  // namespace

// 0xED713
ground::Block garrison_block(const EconomyState& state, const Economy& economy, const CombatRules& rules, int colony) {
    ground::Block b = colony_troops(state, economy, rules, colony);
    if (!rules.fix_troop_numbers) {  // the original adds the governor first and then clears the bytes for the items
        bset16(b, 0x34, 0);
        b[0x36] = 0;
    }
    ground::side_setup(b, troop_of(b), nullptr);
    return b;
}

// The defenders' block, then both sides' strengths, each against the other.
void ColonyLoss::defender_side(int c, ground::Block& a, ground::Block& b) const {
    const int ships = bget16(b, 0x20);
    b = colony_troops(s_, econ_, *r_.combat, c);
    bset16(b, 0x20, ships);
    bset16(b, 0x22, bget16(a, 0));
    const ground::Troop own = troop_of(a);
    const ground::Troop other = troop_of(b);
    ground::side_setup(a, own, &other);
    ground::side_setup(b, other, &own);
}

// ---- 0xED260
// ---------------------------------------------------------------------------------------------------------
// Conquered colonists may rise for their old empire: a ground fight, and the colony changes hands if they win.
void ColonyLoss::rising(int c) {
    constexpr int kCoIntegration = 0x12F, kCoPolice = 0x137, kPyDead = 0x24, kSettled = 4;
    auto& col = s_.colonies;
    if (col.u8(c, kCoIntegration) == kSettled) {
        return;
    }
    std::array<int, 16> by_race{};
    int n = 0;
    for (int k = col.u8(c, kCoPopulation) - 1; k >= 0; --k) {
        const std::uint32_t w = col.u32(c, kCoPops + 4 * k);
        const int race = static_cast<int>(w & 0xF);
        if ((w & 0x400) != 0 && layout_of(s_.players).people_of_empire(race) && s_.players.u8(race, kPyDead) == 0) {
            ++n;
            ++by_race[static_cast<std::size_t>(race)];
        }
    }
    int sum = 0;
    for (int p = 0; p < s_.num_players; ++p) {
        sum += by_race[static_cast<std::size_t>(p)];
    }
    if (n == 0 || sum == 0) {
        return;
    }
    int rebel = 0;
    for (int r = rnd(sum); by_race[static_cast<std::size_t>(rebel)] < r; ++rebel) {
        r -= by_race[static_cast<std::size_t>(rebel)];
    }
    int chance = n * 10;  // per mille
    if (human(col.i8(c, kCoOwner)) && !human(rebel)) {
        chance += s_.difficulty * 4 - 8;
    }
    if (col.u8(c, kCoPolice) != 0) {
        chance /= 2;
    }
    if (col.u8(c, kCoIntegration) == 0) {
        chance *= 2;
    }
    if (rnd(1000) > chance) {
        return;
    }
    const int fighters = rnd(n);
    OPENMOO2_LOG_DEBUG("sim", "colony {}: {} of {} conquered colonists rise for empire {} (chance {}/1000)", c,
                       fighters, n, rebel, chance);
    ground::Block a{}, b{};
    bset16(a, 0, rebel);
    bset16(a, 0x22, col.i8(c, kCoOwner));
    bset16(a, 0x1A, c);
    bset16(a, 0x10, fighters);
    const ground::Troop ta = ground::troop_block(*r_.combat, s_.players, s_.difficulty, rebel, 0);
    std::copy(ta.begin(), ta.end(), a.begin() + 0x24);
    defender_side(c, a, b);
    while (a[0x16] < 4 && b[0x16] < 4) {
        ground::fight_round(s_.rng, a, b);
    }
    env_.rising(c, rebel, fighters, a[0x16] < 4, col.i8(c, kCoOwner), std::max(0, fighters - bget16(a, 0x10)));
    OPENMOO2_LOG_DEBUG("sim", "colony {}: the rising {} ({} rebels left)", c, a[0x16] < 4 ? "wins" : "fails",
                       bget16(a, 0x10));
    if (a[0x16] >= 4) {
        return;
    }
    change_owner(c, rebel, nullptr);
    col.w16(c, kCoInfantry, std::min({bget16(a, 0x10), 4, infantry_limit(c)}));
    star_masks(s_.planets.u8(col_planet(c), kPlStar));
    col.w16(c, kCoBuildItem, 0xFFD7);
}

}  // namespace openmoo2::sim
