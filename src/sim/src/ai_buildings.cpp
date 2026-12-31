// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// AI colony building choice (docs/re/ai-colonies.md section 6, model original/tools/ai_buildings.py): the can-build
// test, the weight of every building, the conquered test, the queue deletion and the weighted draw.
#include <algorithm>
#include <numeric>

#include "ai_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/build_plan.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {
// No weight goes above this.
constexpr int kMaxWeight = 1000;
constexpr int kPGovernment = econ::pGovernment;
constexpr int kOrbits = 5;
}  // namespace

// The records of the data pass; an index outside gives zeros.
const std::uint8_t* AiData::colony_rec(int c) const {
    static const std::array<std::uint8_t, kAiColonyInfo> zero{};
    if (c < 0 || c >= colony_slots) {
        return zero.data();
    }
    return &colony.values()[static_cast<std::size_t>(c) * kAiColonyInfo];
}

const std::uint8_t* AiData::counts(int star_id, int player) const {
    static const std::array<std::uint8_t, AiRows::kCounters> zero{};
    if (star_id < 0 || star_id >= star_slots || player < 0 || player >= rows.slots) {
        return zero.data();
    }
    return &star.values()[rows.counter(star_id, player, 0)];
}

// New slot counts clear the tables per star, planet, empire and colony.
void AiData::size_for(int stars, int planets, int empires, int colonies) {
    if (colonies != colony_slots) {
        colony_slots = colonies;
        colony.assign(static_cast<std::size_t>(colonies) * kAiColonyInfo, 0);
    }
    if (stars == star_slots && planets == planet_slots && empires == rows.slots) {
        return;
    }
    star_slots = stars;
    planet_slots = planets;
    rows = AiRows{empires};
    const auto s = static_cast<std::size_t>(stars);
    star.assign(rows.star(stars), 0);
    empire.assign(rows.info(empires, 0), 0);
    enroute.assign(rows.turn(stars, 0, 0), 0);
    enroute_human.assign(s * kAiTurns, 0);
    range.assign(s, 0);
    range_ext.assign(s, 0);
    planet_worth.assign(rows.at(planets, 0), 0);
    planet_base_worth.assign(rows.at(planets, 0), 0);
    OPENMOO2_LOG_TRACE("sim", "ai data: tables sized for {} stars, {} planets and {} empires", stars, planets, empires);
}

int AiData::empire_s16(int p, int off) const {
    const std::size_t i = rows.info(p, off);
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(empire[i] | (empire[i + 1] << 8)));
}

// Draws an index by weight, -1 when all weights are 0.
int Ai::weighted_choice(const std::vector<int>& weights) {
    std::int64_t total = 0;
    for (const int w : weights) {
        total += w;
    }
    if (total == 0) {
        return -1;
    }
    auto r = static_cast<std::int64_t>(s_.rng.rnd(static_cast<std::uint32_t>(total)));
    std::size_t i = 0;
    while (i < weights.size() && weights[i] < r) {
        r -= weights[i];
        ++i;
    }
    return static_cast<int>(i);
}

// The wish of a colony for one building (item id `bid`), 0..1000: by the empire's kind, ships near its star, its pops,
// pollution and the planet.
int Ai::building_score(int c, int bid) const {
    const auto& col = s_.colonies;
    const auto& pl = s_.players;
    const auto& pln = s_.planets;
    const int p = col.i8(c, 0);
    const int kind = pl.u8(p, econ::pKind);
    const int f5 = kind == 5 ? 1 : 0;
    const int f4 = kind == 4 ? 1 : 0;
    const int f1 = kind == 1 ? 1 : 0;
    const int f3 = kind == 3 ? 1 : 0;
    const auto treasury = static_cast<std::int32_t>(pl.u32(p, 0x32));
    int n = treasury < 0x5DC ? 0 : isqrt_of_balance(tdiv(pl.i16(p, 0xB2), 64), r_.fix_shortage_as_wealth);
    // r = the colony's 7 bytes of the data pass, s = the 6 ship counters of the empire at the star.
    const int planet = col.i16(c, 2);
    const int star = pln.u8(planet, 2);
    const std::uint8_t* r = data_.colony_rec(c);
    const std::uint8_t* s = data_.counts(star, p);
    const int r34 = (r[3] + r[4]) & 0xFF;
    const int pkind = pln.u8(planet, 8);
    const bool flag_a = col.u8(c, 0x13D) == 0 && pl.u8(p, 0x12D) == 3 && pln.u8(planet, 10) < 3;
    const int gov2 = static_cast<int>(tdiv(pl.i8(p, kPGovernment), 2));
    bool flag_b = false;
    if (gov2 >= 0 && gov2 < 2) {
        if ((col.u8(c, 0x14C) == 0 && pl.u8(p, 0x17E) == 3) || (col.u8(c, 0x138) == 0 && pl.u8(p, 0x125) == 3)) {
            flag_b = true;
        }
    }
    // z: a cheaper growth or research building is still missing, so military items wait without a threat (r5).
    const bool z = flag_a || flag_b;
    n = std::min(n, 10);
    const int pop = col.u8(c, 0x0A);
    const int r1 = r[1];
    const int r2 = r[2];
    const int r5 = r[5];
    const int b0 = pl.i16(p, 0xB0);
    const int poll = col.i16(c, 8);
    int x = 0;
    // "+ f1 when non zero" (the transport weights)
    const auto freight_tail = [f1](int v) { return v != 0 ? v + f1 : v; };
    const bool conquered = (bid == 2 || bid == 22) ? colony_is_conquered(c) : false;

    if (bid < 1 || bid > 47) {
        return 0;
    }
    // One weight rule per item.
    switch (bid) {
        case 1:
        case 11:
        case 14:
        case 18:
            x = 0;
            break;
        case 8:
        case 41: {
            if (z && r5 == 0) {
                return 0;
            }
            x = r5 * 10 + s[0] * 3 + s[1] * 6 + s[2] * 12 + s[3] * 3;
            const int a = pl.i16(p, 0x3A);
            const int b = pl.i16(p, 0x3C);
            if (a <= b) {
                x += b + 1 - a;
            }
            x = freight_tail(x) + n;
            break;
        }
        case 40: {
            if (z && r5 == 0) {
                return 0;
            }
            x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 16 + s[3] * 3;
            const int a = pl.i16(p, 0x3A);
            const int b = pl.i16(p, 0x3C);
            if (a <= b) {
                x += b + 1 - a;
            }
            x = freight_tail(x) + n;
            break;
        }
        case 2:
            if (!(pop < 3 && n == 0)) {
                x = 2 * r5 + s[0] + s[1] + s[2] * 3 + s[3];
                x = freight_tail(x);
            }
            if (col.u8(c, 0x14C) == 0 && gov2 >= 0 && gov2 <= 1) {
                x += 6;
            }
            if (conquered) {
                x += 1;
            }
            x += n / 2;
            break;
        case 22:
            if (!(pop < 2 && n == 0)) {
                x = r5 * 5 + s[0] + s[1] * 3 + s[2] * 6 + s[3] * 2;
                x = freight_tail(x);
            }
            if (col.u8(c, 0x138) == 0 && gov2 >= 0 && gov2 <= 1) {
                x += 12;
            }
            if (conquered) {
                x += 3;
            }
            x += n;
            break;
        case 28:
            if (z && r5 == 0) {
                return 0;
            }
            x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 12 + s[3] * 4;
            x = freight_tail(x);
            if (pkind == 1) {
                x += 2 * f5;
            }
            x += n;
            break;
        case 23:
        case 24:
            if (z && r5 == 0) {
                return 0;
            }
            x = r5 * 10 + s[0] + s[1] * 4 + s[2] * 12 + s[3] * 2;
            x = freight_tail(x);
            if (pkind == 1) {
                x += 2 * f5;
            }
            x += n;
            break;
        case 26:
        case 27:
        case 42:
        case 47:
            if (z && r5 == 0) {
                return 0;
            }
            x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 16 + s[3] * 4;
            x = freight_tail(x) + n;
            break;
        case 3:
        case 45: {
            if (z && r5 == 0) {
                return 0;
            }
            const int owned = (s_.stars.mask(star, 0x39) >> (p & 31)) & 1;
            if (owned == 0) {
                if (bid == 3) {
                    x = r5 * 10 + s[0] + s[1] + s[2] * 3 + s[3];
                } else {
                    x = r5 * 5 + s[0] * 2 + s[1] * 3 + s[2] * 4 + s[3];
                }
                x = freight_tail(x);
            }
            x += n / 2;
            break;
        }
        case 20:
        case 31:
            if (gov2 == 3) {
                return 0;
            }
            if (pop < 3 && (n == 0 || pop < 2)) {
                return 0;
            }
            return std::min(bid == 20 ? 10 : 16, kMaxWeight);
        case 4:
            return 5;
        case 6:
            if (z || pl.u8(p, 0x59D) != 0) {
                return 0;
            }
            x = f3 * 4 + 11;
            break;
        case 7:
            x = pop + 13 + 2 * f4;
            break;
        case 9:
            if (gov2 == 3 || pl.i16(p, 0x29) != planet) {
                return 0;
            }
            x = 100;
            break;
        case 10:
            if (z) {
                return 0;
            }
            if (pl.i8(p, 0x8A0) < 0) {
                x += f5;
            }
            x += n / 2;
            break;
        case 12:
            x = 4 * f4 + pop + 12;
            break;
        case 5:
        case 13:
        case 32:
            if (bid == 13 && z) {
                return 0;
            }
            if (r34 == 0 || poll <= 5) {
                return 0;
            }
            x = f5;
            if (poll > 10) {
                x = f5 + isqrt(poll);
            }
            break;
        case 15:
            if (z) {
                return 0;
            }
            x = f5 + 18;
            break;
        case 16:
            if (r2 == 0) {
                return 0;
            }
            x = (b0 < 0 ? 8 : 4) + f5;
            break;
        case 17:
            x = f5 + n;
            break;
        case 19:
            if (z || pl.u8(p, 0x59D) != 0) {
                return 0;
            }
            x = 11;
            break;
        case 21:
        case 43: {
            if (bid == 43 && z) {
                return 0;
            }
            if (r2 == 0) {
                return 0;
            }
            const int d = col.u8(c, 0xDD);
            if (bid == 21) {
                x = d == 0 ? 12 : (d == 1 ? 11 : (d == 2 ? 10 : 6));
                x -= b0 < 0 ? b0 : 0;
                x += 4 * f5;
            } else {
                x = d == 0 ? 13 : (d == 1 ? 12 : (d == 2 ? 10 : 7));
                x -= b0 < 0 ? b0 : 0;
                x += 3 * f5;
            }
            break;
        }
        case 25: {
            const int p6 = pln.u8(planet, 6);
            if (pl.u8(p, 0x8AA) != 0) {
                x = p6 == 0 ? f5 + 3 : 0;
            } else {
                const int first = pl.u8(p, 0x8A9) != 0 ? 1 : 0;
                x = p6 == first ? f5 + 3 : (p6 == 2 ? f5 + 6 : 0);
            }
            break;
        }
        case 29:
        case 39:
            if (z) {
                return 0;
            }
            if (pop < (bid == 29 ? 5 : 3)) {
                return 0;
            }
            x = static_cast<int>(tdiv(r1 + pop + f4, 3));
            break;
        case 30:
            if (z || pl.u8(p, 0x59D) != 0) {
                return 0;
            }
            x = f3 * 3 + 8;
            break;
        case 33:
            x = static_cast<int>(tdiv(r1 + 2 * pop, 3)) + 2 * (r34 + f5 + f4);
            break;
        case 34:
            x = 2 * f4 + 12;
            break;
        case 35:
            if (z || pl.u8(p, 0x59D) != 0) {
                return 0;
            }
            x = 2 * f3 + 5;
            break;
        case 36:
            x = 2 * f4 + pop + 5;
            break;
        case 37:
        case 46:
            if (z || r2 == 0 || col.u8(c, 0xDD) == 0) {
                return 0;
            }
            x = bid == 37 ? (b0 < 0 ? 5 : 3) + 2 * f5 : (b0 < 0 ? 10 : 5) + 2 * f5;
            break;
        case 38:
            if (z) {
                return 0;
            }
            if (col.i16(c, 0xE9) < 0x11 && pop < 5 && n == 0) {
                return 0;
            }
            x = isqrt_of_balance(col.i16(c, 0xE9) - 15, r_.fix_shortage_as_wealth);
            break;
        case 44: {
            if (z) {
                return 0;
            }
            const int k = pkind - 2;
            if (k >= 0 && k <= 5) {
                const bool tbl = pl.u8(p, 0x8AB) != 0;
                const std::array<int, 6> v{2, 1, tbl ? 1 : 0, tbl ? 0 : 4, tbl ? 0 : 6, 1};
                x = v[static_cast<std::size_t>(k)] + 3 * f5;
            }
            x += n;
            break;
        }
        default:
            break;
    }
    return x > 0 ? std::min(x, kMaxWeight) : 0;
}

// A pop of a race whose empire is at war with the owner makes the colony conquered.
bool Ai::colony_is_conquered(int c) const {
    const auto& col = s_.colonies;
    const auto& pl = s_.players;
    const int owner = col.i8(c, 0);
    for (int i = col.u8(c, 0x0A) - 1; i >= 0; --i) {
        const int race = static_cast<int>(col.u32(c, 0x0C + 4 * i) & 0xF);
        if (!layout_of(s_.players).people_of_empire(race) || race == owner || pl.u8(race, 0x24) != 0) {
            continue;
        }
        const int treaty = pl.u8_of(race, 0x627, owner);
        if (treaty >= 4 && treaty <= 6) {
            return true;
        }
    }
    return false;
}

void Ai::delete_from_queue(int c, int item) {
    OPENMOO2_LOG_TRACE("sim", "ai buildings: item {} deleted from the queue of colony {}", item, c);
    queue_delete_item(s_.colonies, c, item);
}

// The weights of all items the colony can build; 50 is trade goods, 49 housing.
std::array<int, 51> Ai::choice_weights(int c) const {
    std::array<int, 51> w{};
    for (int b = 1; b < 49; ++b) {
        if (can_build(c, b) == 1) {
            w[static_cast<std::size_t>(b)] = 1;
        }
    }
    int best = 0;
    for (int b = 48; b >= 0; --b) {
        auto& wb = w[static_cast<std::size_t>(b)];
        if (wb > 0) {
            wb = building_score(c, b);
            best = std::max(best, wb);
        }
    }
    w[50] = 1;
    best = std::max(best, 1);
    const int p = s_.colonies.i8(c, 0);
    const int diff = s_.players.u8(p, econ::pKind) == 100 ? 4 : s_.difficulty;
    // Weights below the best divided by 6 - difficulty drop out.
    for (int i = 50; i >= 0; --i) {
        auto& wi = w[static_cast<std::size_t>(i)];
        if ((6 - diff) * wi < best) {
            wi = 0;
        }
    }
    const int pop = s_.colonies.u8(c, 0x0A);
    const int info1 = data_.colony_rec(c)[1];
    if (pop * 3 <= info1) {
        w[49] = isqrt((info1 - pop) * 3);
    }
    return w;
}

void Ai::choose_colony_building(int c) {
    const auto w = choice_weights(c);
    const int pick = weighted_choice(std::vector<int>(w.begin(), w.end()));
    OPENMOO2_LOG_DEBUG("sim", "ai buildings: colony {} draws item {} (-1 = nothing)", c, pick);
    if (pick >= 0 && pick < 0x31) {
        delete_from_queue(c, pick);
        s_.colonies.w16(c, 0x115, pick);
    } else if (pick == 0x31) {
        s_.colonies.w16(c, 0x115, 0xFFFD);
    } else if (pick == 0x32) {
        s_.colonies.w16(c, 0x115, 0xFFFE);
    }
}

// A colony that builds nothing, housing or trade goods gets a new choice.
void Ai::assign_colony_building(int c) {
    const int head = s_.colonies.u16(c, 0x115);
    if (s_.colonies.u8(c, 6) == 0 && s_.colonies.u8(c, 0x0A) != 0 &&
        (head == 0xFFDA || head == 0xFFFD || head == 0xFFFE || head == 0xFFFF)) {
        choose_colony_building(c);
    }
}

// Whether one more pop of `race` fits under the population limits of all races on the colony.
bool Ai::room_for_another_pop(int c, int race) const {
    const auto& col = s_.colonies;
    if (col.u8(c, 0x0A) >= econ::kPopPlaces) {  // the levels below end at 41; the list has no place more (#1183)
        return false;
    }
    std::array<int, 0x2A> flags{};
    std::array<int, 16> count{};
    std::array<int, 16> lim{};
    lim.fill(-1);
    // A negative limit would index from the end of the original model's array: same here.
    const auto flag_index = [](int v) { return static_cast<std::size_t>(v < 0 ? v + 0x2A : v); };
    const auto mark = [&](int v) {
        if (v < 0x2A && v >= -0x2A) {
            flags[flag_index(v)] = 1;
        }
    };
    lim[static_cast<std::size_t>(race)] = econ_.colony_race_max_pop(c, race);
    mark(lim[static_cast<std::size_t>(race)]);
    for (int i = col.u8(c, 0x0A) - 1; i >= 0; --i) {
        const int r = static_cast<int>(col.u32(c, 0x0C + 4 * i) & 0xF);
        if (r >= layout_of(s_.players).people_kinds()) {
            continue;  // the model's table has an entry per kind
        }
        ++count[static_cast<std::size_t>(r)];
        if (lim[static_cast<std::size_t>(r)] == -1) {
            lim[static_cast<std::size_t>(r)] = econ_.colony_race_max_pop(c, r);
            mark(lim[static_cast<std::size_t>(r)]);
        }
    }
    bool full = false;
    for (int v = lim[static_cast<std::size_t>(race)]; v < 0x2A; ++v) {
        if (v >= -0x2A && flags[flag_index(v)] != 0) {
            int tot = 0;
            for (std::size_t k = 0; k < count.size(); ++k) {
                if (count[k] > 0 && lim[k] <= v) {
                    tot += count[k];
                }
            }
            if (v <= tot) {
                full = true;
            }
        }
    }
    return !full;
}

// 0 no, 1 yes, 2 later: technology, buildings already there, the planet and the star's other planets.
int Ai::can_build(int c, int item_in) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const auto& col = s_.colonies;
    const auto& pln = s_.planets;
    const auto& pl = s_.players;
    const int owner = col.i8(c, 0);
    const int item = s16(item_in);
    const int planet = col.i16(c, 2);
    const int star = pln.u8(planet, 2);
    const int gov = static_cast<int>(tdiv(pl.i8(owner, kPGovernment), 2));
    const auto orbit_ids = [&](int st) {
        std::vector<int> ids;
        for (int k = kOrbits - 1; k >= 0; --k) {
            const int pid = s_.stars.i16(st, 0x4A + 2 * k);
            if (pid != -1) {
                ids.push_back(pid);
            }
        }
        return ids;
    };
    if (item > 0 && item < 0x31) {
        if (pl.u8(owner, econ::pTech + r_.building_tech[static_cast<std::size_t>(item)]) != 3 ||
            col.u8(c, 0x136 + item) != 0) {
            return 0;
        }
        if (building_replaced(item, [&](int by) { return col.u8(c, 0x136 + by) != 0; })) {
            return 0;
        }
        // Conditions of single buildings.
        switch (item) {
            case 0x12:
                return 0;
            case 0x14:
            case 0x1F:
                return gov == 3 ? 0 : 1;
            case 9: {
                if (gov == 3) {
                    return 0;
                }
                // Without a home world no capital stands: the original reads another colony's in its place (#2666).
                const int home = pl.i16(owner, 0x29);
                if (home == -1 && r_.no_home_builds_capital) {
                    return 1;
                }
                const int cap_colony = pln.i16(home, 0);
                return col.u8(cap_colony, 0x13F) != 0 ? 0 : 1;
            }
            case 0x2E:
                return col.u8(c, 0xDD) > 0 ? 1 : 2;
            case 0x0B: {
                bool seen = false;
                for (const int pid : orbit_ids(star)) {
                    if (pln.u8(pid, 4) == 3) {
                        seen = true;
                        if (pln.i16(pid, 0) == -1) {
                            return 1;
                        }
                    }
                }
                return seen ? 2 : 0;
            }
            case 0x30:
                for (const int pid : orbit_ids(star)) {
                    const int t = pln.u8(pid, 4);
                    if (t == 1 || t == 2) {
                        return 1;
                    }
                }
                return 0;
            case 0x11:
                return col.u8(c, 0xE2) == 8 ? 1 : 0;
            case 0x25: {
                const int t = col.u8(c, 0xE2);
                return ((pln.u8(planet, 0x10) & 2) != 0 || t < 3 || t > 9) ? 0 : 1;
            }
            case 0x2C: {
                const int t = col.u8(c, 0xE2);
                return (t >= 2 && t <= 7) ? 1 : 0;
            }
            case 3: {
                int res = 1;
                for (const int pid : orbit_ids(star)) {
                    const int c2 = pln.i16(pid, 0);
                    if (c2 == -1 || col.u8(c2, 0) != col.u8(c, 0)) {
                        continue;
                    }
                    int queued = 0;
                    for (int k = 0; k < 7; ++k) {
                        if (col.i16(c2, 0x115 + 2 * k) == s16(item)) {
                            ++queued;
                        }
                    }
                    if (col.u8(c2, 0x136 + item) != 0 || queued >= 1) {
                        res = 2;
                    }
                }
                return res;
            }
            case 0x19: {
                const int grav = pln.u8(planet, 6);
                int res = 2;
                for (int i = col.u8(c, 0x0A) - 1; i >= 0; --i) {
                    const int race = static_cast<int>(col.u32(c, 0x0C + 4 * i) & 0xF);
                    if (!lay.people_of_empire(race)) {
                        continue;
                    }
                    if (grav == 0 && pl.u8(race, 0x8A9) == 0) {
                        res = 1;
                    } else if (grav == 1 && pl.u8(race, 0x8A9) != 0) {
                        res = 1;
                    } else if (grav == 2 && pl.u8(race, 0x8AA) == 0) {
                        res = 1;
                    }
                }
                return res;
            }
            case 1: {
                int first = -1;
                for (int i = col.u8(c, 0x0A) - 1; i >= 0; --i) {
                    const std::uint32_t w = col.u32(c, 0x0C + 4 * i);
                    if (((w >> 8) & 4) != 0) {
                        return 1;
                    }
                    const int race = static_cast<int>(w & 0xF);
                    if (!lay.people_of_empire(race)) {
                        continue;
                    }
                    if (first == -1) {
                        first = race;
                    } else if (first != race && gov != 3) {
                        return 1;
                    }
                }
                return 2;
            }
            default:
                return 1;
        }
    }
    // Ships: the hull and kind of the design decide what is needed.
    // ship items and special queue codes
    if (item <= -50) {
        if (pl.i16(owner, 0x324) == 0 || pl.u8(owner, 0x5A0) == 0) {
            return 0;
        }
        int kind = 0;
        int hull = 0;
        if (item > -100) {
            const int base = 0x326 + 0x63 * -(item + 50);  // the design table spills into the next record
            hull = pl.u8(owner, base + 0x10);
            kind = pl.u8(owner, base + 0x11);
        } else {
            hull = s_.ships.u8(-(item + 100), 0x10);
            kind = s_.ships.u8(-(item + 100), 0x11);
        }
        if (kind == 0) {
            if (hull < 2) {
                return 1;
            }
            const bool yard = col.u8(c, 0x15E) != 0 || col.u8(c, 0x13E) != 0 || col.u8(c, 0x15F) != 0;
            if (!yard) {
                return 0;
            }
            if (hull == 4) {
                return pl.u8(owner, 0x1D1) == 3 ? 1 : 0;
            }
            if (hull == 5) {
                return pl.u8(owner, 0x14E) == 3 ? 1 : 0;
            }
            return 1;
        }
        if (kind == 1) {
            return pl.u8(owner, 0x140) == 3 ? 1 : 0;
        }
        if (kind == 2) {
            return (col.u8(c, 0x14C) > 0 && pl.u8(owner, 0x1D4) == 3) ? 1 : 0;
        }
        if (kind == 4) {
            return pl.u8(owner, 0x184) == 3 ? 1 : 0;
        }
        return 0;
    }
    // Special queue codes: housing, trade goods, spies and the like, and the three that add a pop.
    if (item == -0x26 || item == -0x25) {
        return 1;
    }
    if (item == -0xF) {
        return pl.u8(owner, 0x15C) == 3 ? 1 : 0;
    }
    if (item == -7 || (item >= -3 && item <= -1)) {
        return 1;
    }
    if (item == -4 || item == -5 || item == -6) {
        const int tech = item == -4 ? 0x11D : (item == -5 ? 0x11F : 0x11E);
        if (pl.u8(owner, tech) != 3) {
            return 0;
        }
        return room_for_another_pop(c, layout_of(s_.players).android()) ? 1 : 2;
    }
    return 0;
}

// The answers 0 of can_build that no later turn changes; what may become possible is false. Nothing makes a toxic
// climate milder; a radiated one becomes barren under a shield, so there the work waits.
bool Ai::never_buildable(int c, int item) const {
    constexpr int kFormsWithoutMorale = 3, kBestClimate = 9, kMildestWorked = 8, kSoilDone = 2, kToxic = 0;
    const int climate = s_.colonies.u8(c, 0xE2);
    switch (item) {
        case 9:
        case 0x14:
        case 0x1F:
            return tdiv(s_.players.i8(s_.colonies.i8(c, 0), kPGovernment), 2) == kFormsWithoutMorale;
        case 0x11:
            return climate == kToxic || climate == kBestClimate;
        case 0x25:
            return climate == kToxic || (s_.planets.u8(s_.colonies.i16(c, 2), 0x10) & kSoilDone) != 0;
        case 0x2C:
            return climate == kToxic || climate == kMildestWorked || climate == kBestClimate;
        default:
            return false;
    }
}

}  // namespace openmoo2::sim
