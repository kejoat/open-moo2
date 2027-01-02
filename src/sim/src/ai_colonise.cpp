// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Turn step 15 (docs/re/ai-colonies.md "Settling", model original/tools/ai_worth.py): at every star the AI empire holds
// alone, an id-11 building (building 11) or a colony ship in orbit founds a colony on the best free planet there; with
// no free planet left the base is refunded. Founding fills the slot the empire has reserved in the colony table.
#include <algorithm>
#include <cstdint>

#include "ai_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
// planet record (0x11 bytes)
constexpr int kPlColony = 0, kPlStar = 2, kPlKind = 4, kPlSize = 5, kPlGravity = 6, kPlType = 8, kPlMinerals = 0xA,
              kPlFood = 0xB, kPlSpecial = 0xF;
// star record (0x71 bytes)
constexpr int kStColonised = 0x33, kStController = 0x37, kStSpecial = 0x28, kStOrbit = 0x4A;
// ship record (0x81 bytes)
constexpr int kShKind = 0x11, kShOwner = 0x63, kShMode = 0x64, kShTrip = 0x65, kShTask = 0x7F;
constexpr int kColonyBaseBuilding = 11;
constexpr int kColonyFlagBase = 0x136;  // building flag bytes: +0x136 + id

// 32-bit cut as the original's registers make it.
constexpr int s32(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v));
}
}  // namespace

// The worth of an empty planet to an empire: size, minerals, food, specials, climate and gravity.
int Ai::free_planet_worth(int planet, int player) const {
    const auto& pl = s_.planets;
    const auto& pp = s_.players;
    if (pl.u8(planet, kPlKind) != 3) {
        return 0;
    }
    const int size = pl.u8(planet, kPlSize);
    const int bonus5 = pp.u8(player, 0x11A) == 3 ? 5 : 0;
    const int maxpop = s16(econ_.max_population(planet, player));
    const int sub = pp.u8(player, 0x8AC) != 0 ? (size + 1) * 2 : 0;
    const int pops = s16(sub + bonus5 + maxpop);
    const int ptype = pl.u8(planet, kPlType);
    const bool climate_hi = ptype == 5 || ptype == 6;
    int food = pl.u8(planet, kPlFood) * 2;  // of a farmer, in halves
    const bool grav_tech = pp.u8(player, 0x19A) == 3;
    if (food == 0 && pp.u8(player, 0x134) == 3) {
        food = er_.tech_barren_food;
    }
    const int trait = pp.u8(player, 0x8A0);
    const int mpm = er_.mineral_industry[static_cast<std::size_t>(pl.u8(planet, kPlMinerals) % 5)];
    const int third = s16(tdiv(static_cast<std::int64_t>(mpm + 1) * pops, 3));
    std::int64_t w = 0;
    if (trait == 0) {
        w = mpm * 0x4B + third * 2;
    } else if (trait == 0x32) {
        w = mpm * 0x46 + third * 3;
    } else if (trait == 100) {
        w = mpm * 0x41 + (third << 2);
    } else if (trait == 0xCE) {
        w = mpm * 0x50 + third;
    }
    if (pp.u8(player, 0x8B1) == 0) {
        w += tdiv(std::int64_t{food} * (pp.u8(player, 0x8B0) != 0 ? 0x4B : 0x96), 2);
    }
    constexpr int kMoneyWorth = 0x100, kResearchWorth = 0x140;  // of one BC a turn, of one point of a scientist
    const int special = pl.u8(planet, kPlSpecial);
    w += er_.money_of_special(special) * kMoneyWorth + er_.research_of_special(special) * kResearchWorth;
    // A mod's numbers can pass 32 bits here: then the whole product counts, and the worth stops at its end.
    const std::int64_t product = static_cast<std::int64_t>(mpm + 7) * w * pops;
    w = tdiv(er_.stop_sums ? product : std::int64_t{s32(product)}, 10);
    if (!climate_hi || pp.u8(player, 0x8AB) == 0) {
        w = tdiv((100 - (er_.maintenance_percent[static_cast<std::size_t>(ptype % 10)] >> 2)) * w, 100);
        if (climate_hi) {
            w = tdiv(w * 3, 4);
        }
    }
    const int grav = pl.u8(planet, kPlGravity);
    int mult = 0;
    int div = 0;
    if (grav == 0) {
        if (pp.u8(player, 0x8A9) == 0) {
            mult = static_cast<int>(grav_tech) + 0x12;
            div = 0x14;
        }
    } else if (grav < 2) {
        if (pp.u8(player, 0x8A9) != 0) {
            mult = static_cast<int>(grav_tech) + 0x12;
            div = 0x14;
        }
    } else if (grav == 2 && pp.u8(player, 0x8AA) == 0) {
        mult = static_cast<int>(grav_tech) + 4;
        div = 6;
    }
    if (div != 0) {
        w = tdiv(mult * w, div);
    }
    w = tdiv(w, 64);
    return static_cast<int>(w > 0xFFFE ? 0xFFFF : w);
}

// Notes in the star record which systems and buildings the colonies of each empire have there.
void Ai::star_masks(int star) {
    auto& st = s_.stars;
    for (const int off : {0x38, 0x39, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40}) {
        st.set_mask(star, off, 0);
    }
    st.w8(star, 0x3A, 0);  // a byte without a meaning that the original clears with its neighbours
    for (int slot = 4; slot >= 0; --slot) {
        const int planet = s16(st.u16(star, kStOrbit + 2 * slot));
        if (planet == -1) {
            continue;
        }
        const int c = s16(s_.planets.u16(planet, kPlColony));
        if (c == -1) {
            continue;
        }
        const auto& col = s_.colonies;
        const auto& pp = s_.players;
        const int o = col.i8(c, 0);
        const int bit = layout_of(s_.players).bit(o);
        auto or_in = [&](int off) { st.add_to_mask(star, off, bit); };
        or_in(0x38);
        if (col.u8(c, 0x163) != 0) {
            or_in(0x39);
        }
        if (col.u8(c, 0x15E) != 0 || col.u8(c, 0x13E) != 0 || col.u8(c, 0x15F) != 0) {
            if (pp.u8(o, 0x1CB) == 3) {
                or_in(0x3B);
            }
            if (pp.u8(o, 0x1C7) == 3) {
                or_in(0x3C);
            }
        }
        if (col.u8(c, 0x139) != 0) {
            or_in(0x3F);
        }
        if (col.u8(c, 0x144) != 0) {
            or_in(0x40);
        }
        if (pp.u8(o, 0x17A) == 3) {
            or_in(0x3E);
        }
        if (pp.u8(o, 0x1C1) == 3) {
            or_in(0x3D);
        }
    }
}

// Creates the colony record in a slot of the table and fits the star's marks.
void Ai::found_colony(int planet, int owner) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    auto& pl = s_.planets;
    // An outpost that stands on the planet becomes the colony: it keeps its slot and gets building 22.
    const int outpost = s16(pl.u16(planet, kPlColony));
    int c = outpost == -1 ? 0 : outpost;
    while (outpost == -1 && c < col.count() && col.i8(c, 1) != owner) {
        ++c;
    }
    if (c >= col.count()) {
        s_.notes.push_back("colony founding: no slot reserved for empire " + std::to_string(owner));
        return;
    }
    if (c >= s_.num_colonies) {
        s_.num_colonies = c + 1;
    }
    const int star = pl.u8(planet, kPlStar);
    for (int i = 0; i < col.record_size(); ++i) {
        col.w8(c, i, 0);
    }
    pl.w16(planet, kPlColony, c);
    col.w16(c, 4, 0xFFFF);
    col.w16(c, 2, planet);
    col.w8(c, 0, owner);
    s_.stars.add_to_mask(star, kStColonised, lay.bit(owner));
    for (int off = 0x115; off <= 0x121; off += 2) {
        col.w16(c, off, 0xFFFF);
    }
    col.w8(c, 0x12F, 4);
    col.w16(c, 0x123, 0xFFFF);
    col.w8(c, 1, 0xFF);
    col.w8(c, 0xA, 1);
    const auto& pp = s_.players;
    std::uint32_t w0 = 0;
    if (pl.u8(planet, kPlFood) == 0 || pp.u8(owner, 0x8B1) != 0 || pp.u8(owner, 0x8B0) != 0) {
        w0 |= 0x80;
    }
    w0 |= static_cast<std::uint32_t>(owner & 0xF);
    w0 |= lay.home_bits(owner);
    w0 |= 0x200;
    col.w32(c, 0xC, w0);
    if (pl.u8(planet, kPlSpecial) == 6) {
        for (int off = 0x10; off < 0x1C; off += 4) {
            col.w32(c, off, 0x200U | static_cast<std::uint32_t>(lay.native()) | lay.home_bits(owner));
        }
        col.w8(c, 0xA, 4);
        pl.w8(planet, kPlSpecial, 0);
        s_.stars.w8(star, kStSpecial, 0);
    }
    if (outpost != -1) {
        col.w8(c, kColonyFlagBase + 22, 1);
    }
    colony_calculation(c);
    col.w16(c, 0x123, 0xFFD9);
    col.w16(c, 0x115, 0xFFFF);
    star_masks(star);
    OPENMOO2_LOG_DEBUG("sim", "ai colonise: empire {} founded colony {} on planet {} (outpost before: {})", owner, c,
                       planet, outpost);
}

// A bare colony record as outpost (state byte 6 = 1).
void Ai::found_outpost(int planet, int owner) {
    auto& col = s_.colonies;
    auto& pl = s_.planets;
    int c = 0;
    while (c < col.count() && col.i8(c, 1) != owner) {
        ++c;
    }
    if (c >= col.count()) {
        s_.notes.push_back("outpost founding: no slot reserved for empire " + std::to_string(owner));
        return;
    }
    if (c >= s_.num_colonies) {
        s_.num_colonies = c + 1;
    }
    for (int i = 0; i < col.record_size(); ++i) {
        col.w8(c, i, 0);
    }
    pl.w16(planet, kPlColony, c);
    col.w8(c, 0, owner);
    col.w8(c, 1, 0xFF);
    col.w16(c, 2, planet);
    col.w16(c, 4, 0xFFFF);
    col.w8(c, 6, 1);
    for (int off = 0x115; off <= 0x123; off += 2) {
        col.w16(c, off, 0xFFFF);
    }
    col.w8(c, 0x12F, 4);
    col.w8(c, 0xE2, pl.u8(planet, 8));  // the climate stays in the bare record
    const int star = pl.u8(planet, kPlStar);
    s_.stars.add_to_mask(star, kStColonised, layout_of(s_.players).bit(owner));
    star_masks(star);
    OPENMOO2_LOG_DEBUG("sim", "ai colonise: empire {} founded outpost {} on planet {}", owner, c, planet);
}

// A planet with special 7 joins the empire as a colony of up to three pops.
NativesJoin Ai::join_colony(int star, int owner, int* colony) {
    const EmpireLayout& lay = layout_of(s_.players);
    auto& col = s_.colonies;
    auto& pl = s_.planets;
    auto& st = s_.stars;
    int planet = -1;
    for (int slot = 0; slot < 5 && planet == -1; ++slot) {
        const int p = s16(st.u16(star, kStOrbit + 2 * slot));
        if (p != -1 && pl.u8(p, kPlSpecial) == 7) {
            planet = p;
        }
    }
    if (planet == -1) {
        return NativesJoin::no_planet;
    }
    if (pl.u16(planet, kPlColony) != 0xFFFF) {
        return NativesJoin::settled;
    }
    int c = 0;
    while (c < s_.num_colonies && col.u16(c, 2) != 0xFFFF) {
        ++c;
    }
    if (c >= col.count()) {
        return NativesJoin::no_slot;
    }
    if (c >= s_.num_colonies) {
        s_.num_colonies = c + 1;
    }
    for (int i = 0; i < col.record_size(); ++i) {
        col.w8(c, i, 0);
    }
    pl.w16(planet, kPlColony, c);
    col.w16(c, 4, 0xFFFF);
    col.w16(c, 2, planet);
    col.w8(c, 0, owner);
    st.add_to_mask(star, kStColonised, lay.bit(owner));
    for (int off = 0x115; off <= 0x121; off += 2) {
        col.w16(c, off, 0xFFFF);
    }
    col.w8(c, 0x12F, 4);
    col.w16(c, 0x123, 0xFFFF);
    const int pops = std::clamp(econ_.max_population(planet, owner), 0, 3);
    col.w8(c, 0xA, pops);
    const auto& pp = s_.players;
    for (int k = pops - 1; k >= 0; --k) {
        std::uint32_t w = static_cast<std::uint32_t>(owner & 0xF) | lay.home_bits(owner);
        if (pl.u8(planet, kPlFood) == 0 || pp.u8(owner, 0x8B1) != 0) {
            w |= (static_cast<std::uint32_t>(s_.rng.rnd(2)) & 3U) << 7;
        } else if (pp.u8(owner, 0x8B0) != 0 && k == 0) {
            w |= 0x80;
        }
        col.w32(c, 0xC + 4 * k, w | 0x200);
    }
    star_masks(star);
    colony_calculation(c);
    col.w16(c, 0x123, 0xFFD9);
    OPENMOO2_LOG_DEBUG("sim", "ai colonise: planet {} joined empire {} as colony {} with {} pops", planet, owner, c,
                       pops);
    if (colony != nullptr) {
        *colony = c;
    }
    return NativesJoin::yes;
}

// The conditions of colonise_pass() for a ship: the star held, a free planet of some worth, a reserved record.
bool Ai::colony_ship_has_place(int empire, int num_stars) const {
    const auto& sh = s_.ships;
    bool reserved = false;
    for (int c = 0; c < s_.colonies.count() && !reserved; ++c) {
        reserved = s_.colonies.i8(c, 1) == empire;
    }
    for (int i = 0; i < s_.num_ships && reserved; ++i) {
        const int star = s16(sh.u16(i, kShTrip));
        if (sh.u8(i, kShKind) != 1 || sh.i8(i, kShOwner) != empire || sh.i8(i, kShMode) > 4 || ship_held(sh, i) ||
            star < 0 || star >= num_stars || s_.stars.i8(star, kStController) != empire) {
            continue;
        }
        for (int slot = 0; slot < 5; ++slot) {
            const int p = s16(s_.stars.u16(star, kStOrbit + 2 * slot));
            if (p != -1 && s_.planets.u16(p, kPlColony) == 0xFFFF && (free_planet_worth(p, empire) & 0xFFFF) > 0) {
                return true;
            }
        }
    }
    return false;
}

// The step itself; returns the ships used up.
std::vector<int> Ai::colonise_pass(int num_stars) {
    std::vector<int> removed;
    auto& pl = s_.planets;
    auto& st = s_.stars;
    auto& col = s_.colonies;
    auto& sh = s_.ships;
    auto flagged_colony = [&](int e, int star) {
        for (int slot = 4; slot >= 0; --slot) {
            const int p = s16(st.u16(star, kStOrbit + 2 * slot));
            if (p == -1) {
                continue;
            }
            const int c = s16(pl.u16(p, kPlColony));
            if (c != -1 && col.i8(c, 0) == e && col.u8(c, kColonyFlagBase + kColonyBaseBuilding) != 0) {
                return c;
            }
        }
        return -1;
    };
    auto colony_ship = [&](int e, int star) {
        for (int i = s_.num_ships - 1; i >= 0; --i) {
            if (sh.u8(i, kShKind) == 1 && sh.i8(i, kShOwner) == e && sh.u16(i, kShTrip) == star &&
                sh.i8(i, kShMode) <= 4 && !ship_held(sh, i)) {
                return i;
            }
        }
        return -1;
    };
    // Whether step 40 kept a colony slot for the empire (none when the table is full).
    auto slot_reserved = [&](int e) {
        for (int c = 0; c < col.count(); ++c) {
            if (col.i8(c, 1) == e) {
                return true;
            }
        }
        return false;
    };
    // AI empires only, at stars they control: settle while a base or colony ship is there.
    for (int e = s_.num_players - 1; e >= 0; --e) {
        if (s_.players.u8(e, 0x28) == 100) {
            continue;
        }
        for (int star = num_stars - 1; star >= 0; --star) {
            if (st.i8(star, kStController) != e) {
                continue;
            }
            for (;;) {
                int base = flagged_colony(e, star);
                const int ship = colony_ship(e, star);
                if (base < 0 && ship < 0) {
                    break;
                }
                // The free planet with the highest worth.
                int best = -1;
                int best_worth = 0;
                for (int slot = 4; slot >= 0; --slot) {
                    const int p = s16(st.u16(star, kStOrbit + 2 * slot));
                    if (p != -1 && pl.u16(p, kPlColony) == 0xFFFF) {
                        const int w = free_planet_worth(p, e) & 0xFFFF;
                        if (w > best_worth) {
                            best_worth = w;
                            best = p;
                        }
                    }
                }
                // No free planet: every such base at the star is refunded at half its cost.
                if (best == -1) {
                    while (base >= 0) {
                        const std::int64_t t = std::int64_t{static_cast<std::int32_t>(s_.players.u32(e, 0x32))} +
                                               std::int64_t{er_.base_refund()};
                        s_.players.w32(e, 0x32, static_cast<std::uint32_t>(t));
                        col.w8(base, kColonyFlagBase + kColonyBaseBuilding, 0);
                        base = flagged_colony(e, star);
                    }
                    break;
                }
                // The colony table is full, so no slot is reserved for the empire: base and ship wait. (The original
                // searches on behind the table.)
                if (!slot_reserved(e)) {
                    OPENMOO2_LOG_DEBUG("sim", "ai colonise: no colony slot is reserved for empire {}, planet {} waits",
                                       e, best);
                    break;
                }
                // Founded: the base or the ship is used up.
                found_colony(best, e);
                if (base >= 0) {
                    col.w8(base, kColonyFlagBase + kColonyBaseBuilding, 0);
                } else {
                    for (int i = s_.num_ships - 1; i >= 0; --i) {
                        if (sh.u8(i, kShTask) == 4 && sh.i8(i, kShOwner) == e && sh.u16(i, kShTrip) == star) {
                            sh.w8(i, kShTask, 0);
                        }
                    }
                    sh.w16(ship, kShTrip, 0xFFFF);
                    sh.w8(ship, kShMode, 5);
                    removed.push_back(ship);
                }
            }
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai colonise: {} colony ships used", removed.size());
    return removed;
}

}  // namespace openmoo2::sim
