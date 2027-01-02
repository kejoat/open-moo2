// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI's planet worth tables (docs/re/ai-colonies.md 6g and 6e, model original/tools/ai_worth.py and
// ai_data.neighbourhood_planet_worth): the value of every planet to every empire, the table the empire building planner
// reads, and the search for the best free planet (turn step 13's outpost plan).
#include <algorithm>
#include <array>
#include <cstdint>

#include "ai_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "watcom_sort.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
constexpr int kPlColony = 0, kPlStar = 2, kPlKind = 4, kPlSize = 5, kPlGravity = 6, kPlType = 8, kPlSpecial = 0xF;
constexpr int kQueue = 0x115;

// 32-bit cut; a worth is stored in 16 bits.
constexpr int s32c(std::int64_t v) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFFU));
}
constexpr std::int64_t clamp_worth(std::int64_t v) noexcept {
    return v > 0xFFFE ? 0xFFFF : v;
}
}  // namespace

// Extra worth of a colony for where it lies: own stars nearby, or how close a foreign player is.
int Ai::proximity_worth(int c, int player) const {
    const int difficulty = s_.difficulty;
    if (difficulty == 0) {
        return 0;
    }
    const auto& col = s_.colonies;
    const auto& pp = s_.players;
    const auto& st = s_.stars;
    const int owner = col.i8(c, 0);
    if (pp.u8(owner, 0x11C) == 3) {
        return 0;
    }
    const int range = pp.i16(owner, 0x324);
    const int star1 = s_.planets.u8(econ_.planet_of(c), kPlStar);
    std::int64_t total = 0;
    if (owner == player) {
        for (int k = num_stars_ - 1; k >= 0; --k) {
            if (st.u8(k, 0x16) == 6) {
                continue;
            }
            if (star_in_range(k, star1, range)) {
                const bool alone = (static_cast<std::uint32_t>(st.mask(k, 0x38)) & ~(1U << (owner & 31))) == 0;
                const int cnt = data_.counts(k, owner)[4];
                total = (total & 0xFFFF) + (cnt != 0 ? (alone ? 0x50 : 0x78) / cnt : 0);
            }
        }
    } else {
        int smallest = 10000;
        for (int k = num_stars_ - 1; k >= 0; --k) {
            if (star_in_range(k, star1, range) && st.mask_has(k, 0x38, player)) {
                const int cnt = data_.counts(k, owner)[4];
                total = (total & 0xFFFF) + (cnt != 0 ? 100 / cnt : 0);
                smallest = std::min(smallest, cnt);
            }
        }
        if (s16(total) != 0) {
            total = (total & 0xFFFF) + (smallest > 0 ? 400 / smallest : 0);
        }
    }
    return static_cast<int>(total & 0xFFFFFFFFLL);
}

// The worth of an existing colony to an empire: output of its pops as that empire would get it, room, climate, gravity,
// specials.
int Ai::colony_worth(int c, int player) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const auto& col = s_.colonies;
    const auto& pp = s_.players;
    const auto& pl = s_.planets;
    const int difficulty = s_.difficulty;
    const int planet = econ_.planet_of(c);
    const int race = data_.colony_rec(c)[0];
    // The original reads the food, water and gravity picks from the dominant race's record (for a colony of androids
    // or natives that is no player record at all). Fix: from the empire that asks, like its growth and gravity tech.
    const int fl = r_.fix_colony_worth_flags ? player : race;
    const int room = static_cast<int>(
        tdiv(s16(econ_.max_population(planet, race)) + s16(econ_.max_population(planet, player)) + 1, 2));
    const int ptype = pl.u8(planet, kPlType);
    const bool climate_hi = ptype == 5 || ptype == 6;
    if (col.u8(c, 6) != 0) {
        return proximity_worth(c, player);
    }
    // Each of the three values goes through the memory of the colony calculation, for the empire that asks (0xDE0C6,
    // 0xDED47, 0xDFE77): the pass leaves that of its last colony behind (#975; JobMemory::in_rating).
    const auto job_value = [&](int job, int fresh) {
        fresh = er_.stop_sums ? std::min(fresh, 127) : fresh;  // the memory keeps a byte
        return s_.job_memory.in_rating ? econ_.remembered_job_value(c, job, player, race, fresh) : fresh;
    };
    // food (half units), industry and research of a pop of `race` as `player` sees the colony
    const bool own = col.i8(c, 0) == player;
    int food = 0;
    {
        const int base = own ? col.u8(c, 0xDD) : econ_.food_per_farmer_x2(c, player);
        food = s16(base);
        if (food >= 1) {
            int bonus = 0;
            int aqua = 0;
            if (lay.people_of_empire(race)) {
                bonus = pp.i8(race, 0x8A1);
                if (pp.u8(race, 0x8AB) != 0) {
                    const int t = col.u8(c, 0xE2);
                    if (t == 4 || t == 6) {
                        aqua = (er_.climate_food[8] - er_.climate_food[static_cast<std::size_t>(t)]) * 2;
                    } else if (t == 5 || t == 8) {
                        aqua = (er_.climate_food[9] - er_.climate_food[static_cast<std::size_t>(t)]) * 2;
                    }
                }
            } else if (race == lay.android()) {
                bonus = er_.android_work[0];
            } else if (race == lay.native()) {
                bonus = er_.native_food;
            }
            food = job_value(0, s16(base + bonus + aqua));
        }
    }
    const int ind_base = own ? col.u8(c, 0xDE) : econ_.industry_per_worker(c, player);
    const int ind = job_value(1, s16(ind_base + (lay.people_of_empire(race) ? pp.i8(race, 0x8A2)
                                                 : race == lay.android()    ? er_.android_work[1]
                                                                            : 0)));
    const int res_base = own ? col.u8(c, 0xDF) : econ_.research_per_scientist(c);
    int extra = 0;
    int res_pick = 0;
    if (lay.people_of_empire(race)) {
        res_pick = pp.i8(race, 0x8A3);
        if (race == col.i8(c, 0) && pp.u8(race, 0x16B) == 3) {
            extra = er_.tech_scientist_research;
        }
    } else {
        res_pick = race == lay.android() ? er_.android_work[2] : 0;
    }
    const int res = job_value(2, s16(res_base + res_pick + extra));
    const int half_food = static_cast<int>(tdiv(food, 2));
    int total = ind + res;
    if (pp.u8(fl, 0x8B1) == 0) {
        total = pp.u8(fl, 0x8B0) == 0 ? total * 3 + half_food * 6 : (res + half_food + ind) * 4;
    } else {
        total = total * 6;
    }
    // Weights of pops and room by the empire's trait byte.
    const int trait = pp.u8(player, 0x8A0);
    const int pops = col.u8(c, 0x0A);
    int fa = 0;
    int fb = 0;
    bool known_trait = true;
    switch (trait) {
        case 0:
            fa = 0x5A, fb = 10;
            break;
        case 0x32:
            fa = 0x55, fb = 0xF;
            break;
        case 100:
            fa = 0x50, fb = 0x14;
            break;
        case 0xCE:
            fa = 0x5F, fb = 5;
            break;
        default:
            known_trait = false;
            break;
    }
    const int base =
        known_trait ? s32c(static_cast<std::int64_t>(pops) * fa + static_cast<std::int64_t>(room) * fb) : 0;
    // A mod's numbers can pass 32 bits here: then the whole product counts, and the worth stops at its end.
    const auto cut = [this](std::int64_t v) { return er_.stop_sums ? v : std::int64_t{s32c(v)}; };
    std::int64_t w = tdiv(cut(static_cast<std::int64_t>(room + 100 - pops) * total * base), 100);
    if (!climate_hi || pp.u8(fl, 0x8AB) == 0) {
        w = tdiv((100 - (er_.maintenance_percent[static_cast<std::size_t>(ptype % 10)] >> 2)) * w, 100);
        if (climate_hi) {
            w = tdiv(w * 3, 4);
        }
    }
    if (!own || col.u8(c, 0x14F) == 0) {
        const int grav_tech = pp.u8(player, 0x19A) == 3 ? 1 : 0;
        const int grav = pl.u8(planet, kPlGravity);
        if (grav == 0) {
            if (pp.u8(fl, 0x8A9) == 0) {
                w = tdiv((grav_tech + 0xC) * w, 16);
            }
        } else if (grav < 2) {
            if (pp.u8(fl, 0x8A9) != 0) {
                w = tdiv((grav_tech + 0xC) * w, 16);
            }
        } else if (grav == 2 && pp.u8(fl, 0x8AA) == 0) {
            w = tdiv((grav_tech + 6) * w, 12);
        }
    }
    if (col.u8(c, 0x13F) != 0) {
        const int gov = static_cast<int>(tdiv(pp.i8(col.i8(c, 0), 0x89F), 2));
        if (gov == 0) {
            w = tdiv(w * 3, 2);
        } else if (gov == 1) {
            w = tdiv(w * 4, 3);
        } else if (gov == 2) {
            w = tdiv(w * 6, 5);
        }
    }
    constexpr int kMoneyWorth = 200;  // of one BC a turn
    w += std::int64_t{er_.money_of_special(pl.u8(planet, kPlSpecial))} * kMoneyWorth;
    std::int64_t v = tdiv(cut(w), 64);
    if (difficulty > 1) {
        const int prox = proximity_worth(c, player) & 0xFFFF;
        v = std::max<std::int64_t>(cut(v + (prox >> 3)), prox);
    }
    return static_cast<int>(clamp_worth(v));
}

// Fills the worth table of all planets for all empires, then corrects it by the other planets of the system.
void Ai::planet_worth_pass() {
    std::ranges::fill(data_.planet_worth, std::uint16_t{0});
    std::ranges::fill(data_.planet_base_worth, std::uint16_t{0});
    const int slots = data_.planet_slots;
    const int n = std::min(num_planets_, slots);
    if (n <= 0) {
        return;
    }
    const auto& pln = s_.planets;
    const int npl = std::min(s_.num_players, data_.rows.slots);
    WordTable base(data_.planet_worth.size());
    for (int p = npl - 1; p >= 0; --p) {
        for (int k = n - 1; k >= 0; --k) {
            const int star = pln.u8(k, kPlStar);
            if (((data_.range_ext[static_cast<std::size_t>(star % data_.star_slots)] >> (p & 31)) & 1) == 0) {
                continue;
            }
            const int idx = pln.i16(k, kPlColony);
            const int v = idx == -1 ? free_planet_worth(k, p) : colony_worth(idx, p);
            base[static_cast<std::size_t>(p * slots + k)] = static_cast<std::uint16_t>(v & 0xFFFF);
        }
    }
    data_.planet_base_worth = base;
    // the neighbourhood correction (0xD3125)
    const auto& st = s_.stars;
    for (int e = npl - 1; e >= 0; --e) {
        const auto b16 = [&](int i) { return static_cast<int>(base[static_cast<std::size_t>(e * slots + i)]); };
        for (int i = n - 1; i >= 0; --i) {
            if (b16(i) == 0) {
                continue;
            }
            int free_sum = 0;
            int own_sum = 0;
            int own_n = 0;
            int foreign = 0;
            const int star = pln.u8(i, kPlStar);
            int val = b16(i);
            for (int k = 4; k >= 0; --k) {
                const int o = st.i16(star, 0x4A + 2 * k);
                if (o == -1 || o == i) {
                    continue;
                }
                const int c = pln.i16(o, kPlColony);
                if (c == -1) {
                    free_sum += b16(o);
                } else if (s_.colonies.i8(c, 0) == e) {
                    ++own_n;
                    own_sum += b16(o);
                } else {
                    ++foreign;
                }
            }
            const int third = free_sum >> 3;
            if (pln.i16(i, kPlColony) == -1) {
                val = own_n < 1 ? (val + third) & 0xFFFF : ((pln.u8(i, kPlSize) + 1) * val / 10) & 0xFFFF;
                if (foreign >= 1) {
                    val = val / (foreign + 2);
                }
            } else {
                val = (((val + third) & 0xFFFF) + (own_sum >> 2)) & 0xFFFF;
            }
            data_.planet_worth[static_cast<std::size_t>(e * slots + i)] = static_cast<std::uint16_t>(val);
        }
    }
    OPENMOO2_LOG_TRACE("sim", "ai worth: {} planets rated for {} empires", n, npl);
}

// Whether an AI may still give this ship a new target.
bool Ai::can_order_ship(int ship) const {
    const auto& sh = s_.ships;
    const auto& pp = s_.players;
    const int owner = sh.i8(ship, 0x63);
    if (owner >= s_.num_players || ship_held(sh, ship)) {
        return false;
    }
    const int mode = sh.u8(ship, 0x64);
    if (mode == 0 || mode == 2) {
        return true;
    }
    if (mode != 1) {
        return false;
    }
    if (pp.u8(owner, 0x172) == 3) {
        return true;
    }
    if (pp.u8(owner, 0x1CB) != 3 && pp.u8(owner, 0x1C7) != 3) {
        return false;
    }
    const int bit = 1 << (owner & 31);
    const auto& st = s_.stars;
    for (int k = num_stars_ - 1; k >= 0; --k) {
        const std::int64_t d = parsecs_xy(st.i16(k, 0xF), st.i16(k, 0x11), sh.i16(ship, 0x67), sh.i16(ship, 0x69));
        if (d > 5) {
            continue;
        }
        if ((st.mask(k, 0x3C) & bit) != 0 || (d <= 2 && (st.mask(k, 0x3B) & bit) != 0)) {
            return true;
        }
    }
    return false;
}

// The free planets in range of an empire, sorted so the best is last.
std::vector<AiFreePlanet> Ai::free_planets(int p) const {
    const auto& pln = s_.planets;
    std::vector<AiFreePlanet> list;
    for (int k = std::min(num_planets_, data_.planet_slots) - 1; k >= 0; --k) {
        if (pln.u16(k, kPlColony) == 0xFFFF && pln.u8(k, kPlKind) == 3 &&
            ((data_.range_ext[static_cast<std::size_t>(pln.u8(k, kPlStar) % data_.star_slots)] >> (p & 31)) & 1) != 0) {
            list.push_back({k, data_.planet_worth[static_cast<std::size_t>(p * data_.planet_slots + k)]});
        }
    }
    watcom_sort<AiFreePlanet>(
        list,
        [](const AiFreePlanet& a, const AiFreePlanet& b) {
            const std::int32_t d = static_cast<std::int32_t>(a.worth - b.worth);
            return d > 0 ? 1 : d < 0 ? -1 : 0;
        },
        true);
    return list;
}

// Removes planets that a colony ship is heading to or a queued building 11 covers.
void Ai::drop_claimed_planets(int p, std::vector<AiFreePlanet>& list) {
    const auto& pln = s_.planets;
    auto& col = s_.colonies;
    const auto remove_at = [&list](std::ptrdiff_t i) { list.erase(list.begin() + i); };
    if (s_.players.u8(p, 0x172) != 3) {
        for (int i = s_.num_ships - 1; i >= 0; --i) {
            const auto& sh = s_.ships;
            if (sh.i8(i, 0x63) == p && sh.u8(i, 0x11) == 1 && sh.u8(i, 0x64) == 1 && !can_order_ship(i)) {
                const int dest = (sh.u16(i, 0x65) - 500) & 0xFFFF;
                for (auto k = static_cast<std::ptrdiff_t>(list.size()) - 1; k >= 0; --k) {
                    if (pln.u8(list[static_cast<std::size_t>(k)].planet, kPlStar) == dest) {
                        remove_at(k);
                        break;
                    }
                }
            }
        }
    }
    if (s_.players.u8(p, econ::pKind) != 100) {
        for (int c = s_.num_colonies - 1; c >= 0; --c) {
            if (col.i8(c, 0) != p || col.u16(c, kQueue) != 0xB) {
                continue;
            }
            const int star = pln.u8(col.i16(c, 2), kPlStar);
            bool found = false;
            for (auto k = static_cast<std::ptrdiff_t>(list.size()) - 1; k >= 0 && !found; --k) {
                if (pln.u8(list[static_cast<std::size_t>(k)].planet, kPlStar) == star) {
                    remove_at(k);
                    found = true;
                }
            }
            if (!found) {
                col.w16(c, kQueue, 0xFFFE);
            }
        }
    }
}

// The best unclaimed free planet, -1 none.
int Ai::best_free_planet(int p) {
    std::vector<AiFreePlanet> list = free_planets(p);
    drop_claimed_planets(p, list);
    OPENMOO2_LOG_TRACE("sim", "ai worth: best free planet of empire {}: {} of {} candidates", p,
                       list.empty() ? -1 : list.back().planet, list.size());
    return list.empty() ? -1 : list.back().planet;
}

}  // namespace openmoo2::sim
