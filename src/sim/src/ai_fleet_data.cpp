// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data pass tables the fleet planner reads (turn step 5, the rest of 0xD3D34; docs/re/ai-fleet-planner.md section
// 2; model original/tools/ai_fleet_data.py): strength at stars, sighting, travel and ship turn tables, empire ratings,
// warship list with refit lists, reach, colony worth, star value and threat, stage weights.
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ai_internal.hpp"
#include "log_support.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ground.hpp"
#include "watcom_sort.hpp"
namespace openmoo2::sim {

namespace {

constexpr int kHuman = 100;
// player record
constexpr int kPAlive = 0x24, kPPersonality = 0x27, kPKind = 0x28, kPTech = 0x117, kPRange = 0x324, kPDesigns = 0x326,
              kPContact = 0x584, kPMainStage = 0x59E, kPSpeed = 0x5A0, kPTreaty = 0x627, kPNoSighting = 0x8BB,
              kPColonyTech = 0x1CF;
// star record
constexpr int kSX = 0xF, kSY = 0x11, kSColor = 0x16, kSSpecial = 0x28, kSWormhole = 0x29, kSColonized = 0x38,
              kSGateA = 0x3D, kSGateB = 0x3E, kSStageMark = 0x41, kSPlanets = 0x4A, kSNebula = 0x6F;
// ship record
constexpr int kShHull = 0x10, kShKind = 0x11, kShShield = 0x12, kShComputer = 0x15, kShArmour = 0x16,
              kShSpecials = 0x17, kShWeapons = 0x1C, kShDesignOwner = 0x5D, kShOwner = 0x63, kShMode = 0x64,
              kShLoc = 0x65, kShX = 0x67, kShY = 0x69, kShLeft = 0x6D, kShDamaged = 0x76, kShMission = 0x7F;
constexpr int kRefitRec = 6, kRatingRec = static_cast<int>(kRatingRecord);
constexpr int kAnyStopSpecial = 0xB;
constexpr std::array<int, 3> kHidingSpecials{0x1F, 6, 0x17};
constexpr std::array<int, 3> kPlanetaryShieldTech{0x198, 0x199, 0x19D};  // player record bytes, best first
constexpr int kTravelLoopLimit = 5000;  // steps of one travel count; the original would not end

// The original's integer widths; `bit` reads bit n of a bit field in a record.
int s8v(int v) {
    return static_cast<std::int8_t>(static_cast<std::uint8_t>(v));
}
int s16v(std::int64_t v) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(v & 0xFFFF));
}
std::int32_t s32v(std::int64_t v) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(v & 0xFFFFFFFF));
}
std::uint32_t u32v(std::int64_t v) {
    return static_cast<std::uint32_t>(v & 0xFFFFFFFF);
}
int bit(const RecordTable& t, int rec, int base, int n) {
    return (t.u8(rec, base + (n >> 3)) >> (n & 7)) & 1;
}

// Swaps the economy tables into the movement shell for one scope (same as the shared helper of ai_fleets.cpp).
class Scope {
public:
    Scope(EconomyState& e, MovementState& m) : e_(e), m_(m) { swap(); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() { swap(); }

private:
    void swap() {
        std::swap(e_.ships, m_.ships);
        std::swap(e_.players, m_.players);
        std::swap(e_.leaders, m_.leaders);
        std::swap(e_.colonies, m_.colonies);
        std::swap(e_.planets, m_.planets);
        std::swap(e_.rng, m_.rng);
        std::swap(e_.num_ships, m_.num_ships);
        std::swap(e_.num_colonies, m_.num_colonies);
    }
    EconomyState& e_;
    MovementState& m_;
};

}  // namespace

// Byte table helpers: a u16 read and a u32 add.
std::uint16_t AiFleets::u16_at(const ByteTable& t, std::size_t off) {
    return static_cast<std::uint16_t>(rd16(t, off));
}

void AiFleets::add32(ByteTable& t, std::size_t off, std::uint32_t v) {
    if (std::uint8_t* b = t.run(off, 4); b != nullptr) {
        const std::uint32_t sum = v + (static_cast<std::uint32_t>(b[0]) | static_cast<std::uint32_t>(b[1]) << 8 |
                                       static_cast<std::uint32_t>(b[2]) << 16 | static_cast<std::uint32_t>(b[3]) << 24);
        for (std::size_t k = 0; k < 4; ++k) {
            b[k] = static_cast<std::uint8_t>(sum >> (8 * k));
        }
    }
}

// ---- 0xFFBD6: travel turns of empire p from star a to star b (-1 none) ----
// `lane` keeps the mark of the lane from a to b for the next empire (-1 = not tested yet).
int AiFleets::travel_turns(const Movement& mv, int p, int a, int b, int& lane, KnownTrips& known) {
    if (a == b) {
        return 0;
    }
    const auto& sr = ms_.stars;  // inside the movement scope: the shell's tables
    const int gate_a = sr.mask(a, kSGateA);
    const int gate_b = sr.mask(a, kSGateB);
    if (((gate_a >> p) & 1) != 0 && sr.mask_has(b, kSGateA, p)) {
        return 1;
    }
    if (econ::star_byte(sr.u8(a, kSWormhole)) == b) {
        return 1;
    }
    int speed = ms_.players.u8(p, kPSpeed);
    const bool both = ((gate_b >> p) & 1) != 0 && sr.mask_has(b, kSGateB, p);
    if (both) {
        speed += 3;
    }
    if (!both && lane < 0) {
        lane = mov::lane_blocked(sr, env_.num_stars, a, b, mr_.black_hole_radius);
    }
    if ((!both && lane != 0) || (speed & 0xFFFF) == 0) {
        return -1;
    }
    // The flight asks for its empire only about a zone of others at the goal (Movement::in_zone).
    const bool zoned =
        (static_cast<std::uint32_t>(sr.mask(b, mov::kStZoneMask)) & ~(1U << (static_cast<unsigned>(p) & 31U))) != 0;
    const std::uint32_t way = static_cast<std::uint32_t>(speed) << 1U | (zoned ? 1U : 0U);
    for (const auto& [made, turns] : known) {
        if (made == way) {
            return turns;
        }
    }
    int x = sr.i16(a, kSX);
    int y = sr.i16(a, kSY);
    const int bx = sr.i16(b, kSX);
    const int by = sr.i16(b, kSY);
    int turns = 0;
    while ((x & 0xFFFF) != (bx & 0xFFFF) || (y & 0xFFFF) != (by & 0xFFFF)) {
        ++turns;
        const StepResult r = mv.step_position(p, x, y, b, speed, true);
        x = s16v(r.x);
        y = s16v(r.y);
        if (turns > kTravelLoopLimit) {
            OPENMOO2_LOG_TRACE("sim", "ai fleet data: a travel count of empire {} from star {} to {} does not end", p,
                               a, b);
            st().notes.emplace_back("ai fleet data: a travel count of empire " + std::to_string(p) + " from star " +
                                    std::to_string(a) + " to " + std::to_string(b) +
                                    " does not end (endless loop in the original)");
            OPENMOO2_LOG_WARN("sim",
                              "ai fleet data: the travel count of empire {} from star {} to star {} does not end "
                              "(endless loop in the original)",
                              p, a, b);
            return -1;  // not remembered: every empire has its note
        }
    }
    known.emplace_back(way, turns);
    return turns;
}

// The copies of the travel table for turns_with_stop.
void AiFleets::line_up_turns() {
    const int ns = fd_.stars;
    const int npl = std::min(st().num_players, fd_.rows.slots);
    const auto size =
        static_cast<std::size_t>(std::max(npl, 0)) * static_cast<std::size_t>(ns) * static_cast<std::size_t>(ns);
    turns_from_.assign(size, 0);
    turns_to_.assign(size, 0);
    std::size_t at = 0;
    for (int p = 0; p < npl; ++p) {
        for (int a = 0; a < ns; ++a) {
            for (int b = 0; b < ns; ++b, ++at) {
                turns_from_[at] = fd_.turns[fd_.turns_at(a, b, p)];
                turns_to_[at] = fd_.turns[fd_.turns_at(b, a, p)];
            }
        }
    }
}

// ---- 0xD3576: best turns directly or with one stop, cached in four bytes per (a, b, p) ----
int AiFleets::turns_with_stop(int p, int a, int b, bool any_star) {
    const auto& table = fd_.turns;
    const auto& rg = ai_.data().range;
    const auto& rx = ai_.data().range_ext;
    const auto& sr = st().stars;
    const auto& pl = st().players;
    std::uint8_t* const cache = fd_.stop_cache.run(fd_.stop_at(a, b, p), 4);
    if (cache == nullptr) {
        return 0xFF;  // a star or an empire outside the tables: nobody gets there
    }
    const auto tb = [&table, stars = fd_.stars, rows = fd_.rows](int x, int y, int e) {
        return static_cast<int>(table[rows.at(x * stars + y, e)]);
    };
    const auto in = [](const auto& mask, int s, int e) { return ((mask[static_cast<std::size_t>(s)] >> e) & 1) != 0; };
    if (cache[1] == 0xFF) {
        const int speed = pl.u8(p, kPSpeed);
        if (speed != 0 && pl.u8(p, 0x17A) != 3 && pl.u8(p, 0x1C1) != 3) {
            if (sr.i8(a, kSWormhole) == -1 && sr.i8(b, kSWormhole) == -1) {
                const int direct = tb(a, b, p);
                if (direct != 0xFF) {
                    const int pc =
                        Movement::parsecs_between(sr.i16(a, kSX), sr.i16(a, kSY), sr.i16(b, kSX), sr.i16(b, kSY));
                    const int t = (speed + pc - 1) / speed;
                    if (direct <= t) {
                        if (in(rg, b, p)) {
                            cache[0] = static_cast<std::uint8_t>(t);
                            cache[1] = static_cast<std::uint8_t>(b);
                        } else {
                            cache[1] = no_stop();
                        }
                        cache[2] = static_cast<std::uint8_t>(t);
                        cache[3] = static_cast<std::uint8_t>(b);
                    }
                }
            }
        }
        if (cache[1] == 0xFF) {
            // The same two numbers from the lined-up copies, when they are made (data_tables).
            const std::size_t row = static_cast<std::size_t>(p) * static_cast<std::size_t>(fd_.stars);
            // Only for places inside the copies; anything else is read through the checked table (#1561).
            const auto inside = [n = fd_.stars](int star) { return star >= 0 && star < n; };
            const bool lined = !turns_from_.empty() && inside(a) && inside(b) && p >= 0 &&
                               p < std::min(st().num_players, fd_.rows.slots);
            const std::uint8_t* const from =
                !lined ? nullptr
                       : turns_from_.data() + (row + static_cast<std::size_t>(a)) * static_cast<std::size_t>(fd_.stars);
            const std::uint8_t* const to =
                !lined ? nullptr
                       : turns_to_.data() + (row + static_cast<std::size_t>(b)) * static_cast<std::size_t>(fd_.stars);
            for (int k = env_.num_stars - 1; cache[0] > 1 && k >= 0; --k) {
                if (!in(rx, k, p)) {
                    continue;
                }
                if (k != b && (sr.u8(k, kSColor) == 6 || sr.u8(k, kSSpecial) == 9 ||
                               (!sr.mask_has(k, kSColonized, p) && sr.mask(k, kSColonized) != 0))) {
                    continue;
                }
                const int u = from != nullptr ? from[k] + to[k] : tb(a, k, p) + tb(k, b, p);
                const auto hop = static_cast<std::uint8_t>(k == a ? b : k);
                if (in(rg, k, p) && u < cache[0]) {
                    cache[0] = static_cast<std::uint8_t>(u);
                    cache[1] = hop;
                }
                if (u < cache[2]) {
                    cache[2] = static_cast<std::uint8_t>(u);
                    cache[3] = hop;
                }
            }
        }
        if (cache[1] == 0xFF) {
            cache[1] = no_stop();
            if (cache[3] == 0xFF) {
                cache[3] = no_stop();
            }
        }
    }
    return any_star ? cache[2] : cache[0];
}

// ---- 0xDBE84: the staging stars of empire p ----
// Is `star` within `range` of what the empire can reach from (movement port).
bool AiFleets::range_ok(int star, int p, int range) {
    Scope scope(st(), ms_);
    const Movement mv(ms_, mr_, lr_);
    return mv.range_ok(star, p, range);
}

// Marks the star with the most threat as staging star (+0x41 bit, player +0x59E), more where they are far apart.
void AiFleets::stage_points(int p) {
    auto& sr = st().stars;
    auto& pl = st().players;
    const int n = env_.num_stars;
    auto& weights = fd_.star_threat;
    const auto& base = fd_.star_value;
    const auto& in_range = ai_.data().range;
    const auto w = [rows = fd_.rows](const ByteTable& t, int s, int e) { return rd32(t, 4 * rows.at(s, e)); };
    // Dead empires have none.
    if (pl.u8(p, kPAlive) != 0) {
        return;
    }
    const int bitp = 1 << p;
    pl.w8(p, kPMainStage, 0xFF);
    for (int s = n - 1; s >= 0; --s) {
        sr.remove_from_mask(s, kSStageMark, bitp);
    }
    std::vector<bool> done(static_cast<std::size_t>(fd_.stars), false);
    int picks = 0;
    for (;;) {
        std::uint32_t best = 0;
        int bs = -1;
        for (int s = n - 1; s >= 0; --s) {
            if (!done[static_cast<std::size_t>(s)] && best < w(weights, s, p)) {
                best = w(weights, s, p);
                bs = s;
            }
        }
        if (bs == -1) {
            break;
        }
        sr.add_to_mask(bs, kSStageMark, bitp);
        if (picks == 0) {
            pl.w8(p, kPMainStage, bs);
        }
        ++picks;
        done[static_cast<std::size_t>(bs)] = true;
        OPENMOO2_LOG_TRACE("sim", "ai fleet data: empire {} picks a staging star {} (weight {})", p, bs, best);
        for (int s = n - 1; s >= 0; --s) {
            if (s != bs && w(weights, s, p) != 0 && !sr.mask_has(s, kSStageMark, p) &&
                fd_.turns[fd_.turns_at(bs, s, p)] < 2) {
                wr32(weights, 4 * fd_.rows.at(s, p), 0);
                done[static_cast<std::size_t>(s)] = true;
            }
        }
    }
    if (picks != 0) {
        return;
    }
    // No threatened star: an own colony star near another empire, searching further and further.
    int chosen = -1;
    std::uint32_t best = 0;
    int reach = pl.u8(p, kPSpeed);
    for (;;) {
        for (int s = n - 1; s >= 0; --s) {
            const int mask = in_range[static_cast<std::size_t>(s)];
            if (!sr.mask_has(s, kSColonized, p) || (mask & ~bitp) == 0) {
                continue;
            }
            for (int q = st().num_players - 1; q >= 0; --q) {
                if (q == p || ((mask >> q) & 1) == 0) {
                    continue;
                }
                if (range_ok(s, q, s16v(reach)) && best < w(base, s, p)) {
                    best = w(base, s, p);
                    chosen = s;
                }
            }
        }
        if (chosen != -1) {
            break;
        }
        reach += 3;
        if (reach > 0x31) {
            break;
        }
    }
    // Still none: by the empire's range, then simply its most valuable colony star.
    if (chosen == -1) {
        const int rng = s16v(pl.i16(p, kPRange));
        for (int s = n - 1; s >= 0; --s) {
            if (!sr.mask_has(s, kSColonized, p)) {
                continue;
            }
            for (int t = n - 1; t >= 0; --t) {
                if ((sr.mask(t, kSColonized) & ~bitp) == 0) {
                    continue;
                }
                const auto d = aiu::parsecs_xy(sr.i16(s, kSX), sr.i16(s, kSY), sr.i16(t, kSX), sr.i16(t, kSY));
                if (d <= rng && best < w(base, s, p)) {
                    best = w(base, s, p);
                    chosen = s;
                }
            }
        }
        if (chosen == -1) {
            for (int s = n - 1; s >= 0; --s) {
                if (sr.mask_has(s, kSColonized, p) && best <= w(base, s, p)) {
                    best = w(base, s, p);
                    chosen = s;
                }
            }
        }
    }
    pl.w8(p, kPMainStage, chosen);
    if (chosen >= 0) {
        sr.add_to_mask(chosen, kSStageMark, bitp);
    }
    OPENMOO2_LOG_TRACE("sim", "ai fleet data: main staging star of empire {} is {}", p, chosen);
}

// ---- 0xDC47C: the empire rating table ----
// The research cost of a weapon's field / 100: how good the weapon is.
int AiFleets::weapon_class(int wid) const {
    const auto& d = *env_.design;
    const int app = d.weapon[static_cast<std::size_t>(wid)][0];
    const int field = d.app_field[static_cast<std::size_t>(std::clamp(app, 0, kResearchApps - 1))];
    return (env_.research->field_cost[static_cast<std::size_t>(std::clamp(field, 0, kResearchFields - 1))] / 100) &
           0xFF;
}

// Per empire: its best levels of each technology line and how far the others lead (21 bytes).
void AiFleets::empire_ratings() {
    auto& out = fd_.tech;
    std::fill(out.begin(), out.end(), std::uint8_t{0});
    if (env_.design == nullptr || env_.combat == nullptr || env_.research == nullptr) {
        return;  // the rules are missing: the table stays empty (the caller's hook)
    }
    const auto& d = *env_.design;
    const auto& cr = *env_.combat;
    const RecordTable players = st().players;  // the original reads the records as they were at the start
    const int npl = st().num_players;
    const auto known = [&players](int p, int tech) { return players.u8(p, kPTech + tech) == 3; };
    const auto best_level = [&known](int p, int top, const auto& techs) {
        for (int k = top; k > 0; --k) {
            if (known(p, techs(k))) {
                return k;
            }
        }
        return 0;
    };
    const auto at = [&out](int p, int k) -> std::uint8_t& { return out[static_cast<std::size_t>(p * kRatingRec + k)]; };
    const auto word = [&out](int p, int k) { return u16_at(out, static_cast<std::size_t>(p * kRatingRec + k)); };
    std::array<bool, wide::kSlots> alive{};
    for (int p = 0; p < npl && p < fd_.rows.slots; ++p) {
        alive[static_cast<std::size_t>(p)] = players.u8(p, kPAlive) == 0;
    }
    // The empire's own levels.
    for (int p = npl - 1; p >= 0; --p) {
        if (!alive[static_cast<std::size_t>(p)]) {
            continue;
        }
        at(p, 0) = static_cast<std::uint8_t>(
            best_level(p, 5, [&d](int k) { return d.shield[static_cast<std::size_t>(k)][0]; }));
        at(p, 2) = static_cast<std::uint8_t>(
            best_level(p, 6, [&cr](int k) { return cr.ground_armour[static_cast<std::size_t>(k)][0]; }));
        at(p, 4) = static_cast<std::uint8_t>(
            best_level(p, 5, [&d](int k) { return d.computer[static_cast<std::size_t>(k)][0]; }));
        at(p, 6) =
            static_cast<std::uint8_t>(best_level(p, 5, [&d](int k) { return d.fuel[static_cast<std::size_t>(k)][0]; }));
        at(p, 7) = players.u8(p, kPlanetaryShieldTech[0]) == 3   ? 3
                   : players.u8(p, kPlanetaryShieldTech[1]) == 3 ? 2
                   : players.u8(p, kPlanetaryShieldTech[2]) == 3 ? 1
                                                                 : 0;
        at(p, 0xB) = static_cast<std::uint8_t>(
            best_level(p, 6, [&d](int k) { return d.drive[static_cast<std::size_t>(k)][0]; }));
        for (int wid = 1; wid < 21; ++wid) {
            if (known(p, d.weapon[static_cast<std::size_t>(wid)][0])) {
                auto& slot = at(p, wid < 14 ? 0xC : 0xE);
                slot = static_cast<std::uint8_t>(std::max<int>(slot, weapon_class(wid)));
            }
        }
        const ground::Troop t = ground::troop_block(cr, players, env_.difficulty, p, 1);
        int w = (s8v(t[13]) + t[10] + t[8] + t[6] + t[0] + s8v(t[11]) + t[3]) & 0xFFFF;
        w = (w + t[14] / 2) & 0xFFFF;
        w = (w + (t[1] >> 2)) & 0xFFFF;
        wr16(out, static_cast<std::size_t>(p * kRatingRec + 0x11), w);
        at(p, 0x10) = static_cast<std::uint8_t>((s8v(t[12]) + 1 + s8v(t[4])) * 4 + s8v(t[2]));
    }
    auto& rng = st().rng;
    // the pairwise terms: how far empire q leads empire p
    const auto pair_ratings = [&](int p, int q) {
        const bool contact = players.u8_of(p, kPContact, q) != 0;
        const int mul = contact ? 3 : 1;
        const auto diff = [&](int k) { return s16v(at(q, k) - at(p, k)); };
        const int d0 = diff(0);
        const int d2 = diff(2);
        const int d4 = diff(4);
        const int d7 = diff(7);
        const int dc = diff(0xC);
        const int de = diff(0xE);
        const int d_troop = at(q, 0x10) - at(p, 0x10);
        const int d_word = s16v(word(q, 0x11) - word(p, 0x11));
        const auto lead = [&](int dlt, int dst) {
            if (dlt == 0) {
                at(p, dst) = static_cast<std::uint8_t>(at(p, dst) + static_cast<int>(rng.rnd(2)) - 1);
            } else if (dlt > 0) {
                at(p, dst) = static_cast<std::uint8_t>(at(p, dst) + dlt * mul);
            }
        };
        lead(d0, 1);
        lead(d2, 3);
        lead(d4, 5);
        if (d7 > 0 && contact) {
            at(p, 8) = static_cast<std::uint8_t>(at(p, 8) + d7);
        }
        lead(dc, 0xD);
        lead(de, 0xF);
        if (contact) {
            at(p, 0xA) = static_cast<std::uint8_t>(at(p, 0xA) + 1);
            int gain = 1;
            if (d_troop > 0 && d_word > 0) {
                gain = static_cast<int>(aiu::tdiv(static_cast<std::int64_t>(d_troop) * d_word, 20));
            } else if (d_troop > 0) {
                gain = d_troop >> 2;
            } else if (d_word > 0) {
                gain = d_word / 5;
            }
            if (s16v(gain) == 0) {
                gain = 1;
            }
            at(p, 0x13) = static_cast<std::uint8_t>(at(p, 0x13) + gain);
        }
    };
    for (int p = npl - 1; p >= 0; --p) {
        if (!alive[static_cast<std::size_t>(p)]) {
            continue;
        }
        for (int q = npl - 1; q >= 0; --q) {
            if (q != p && alive[static_cast<std::size_t>(q)]) {
                pair_ratings(p, q);
            }
            // the original's kind and personality terms sit inside the loop over q: once per empire slot
            const int kind = players.u8(p, kPKind);
            if (kind == 1 || kind == 3) {
                if (kind == 1) {
                    at(p, 1) = static_cast<std::uint8_t>(at(p, 1) + 1);
                }
                at(p, 5) = static_cast<std::uint8_t>(at(p, 5) + 1);
            }
            if (players.u8(p, kPPersonality) == 2) {
                at(p, 1) = static_cast<std::uint8_t>(at(p, 1) + 1);
                at(p, 5) = static_cast<std::uint8_t>(at(p, 5) + 1);
            }
        }
        at(p, 0x14) = players.u8(p, kPColonyTech) == 3 || s16v(ai_.best_free_planet(p)) != -1 ? 0 : 1;
        OPENMOO2_LOG_TRACE(
            "sim", "ai fleet data: rating of empire {}: [{}]", p,
            joined(std::span(out.values()).subspan(static_cast<std::size_t>(p * kRatingRec), kRatingRec)));
    }
}

// ---- 0xD33D1: refit gain of a ship in orbit ----
int AiFleets::refit_gain(int ship) const {
    const auto& sh = ai_.state().ships;
    const auto& d = *env_.design;
    const auto& r = fd_.tech;
    const int owner = sh.i8(ship, kShOwner);
    if (sh.i8(ship, kShDesignOwner) != owner || !layout_of(ai_.state().players).empire(owner)) {
        return 0;
    }
    const auto rt = [&r, owner](int k) {
        return static_cast<int>(r[static_cast<std::size_t>(owner * kRatingRec + k)]);
    };
    // Points for each part the empire could now put in better.
    int g = 0;
    if (sh.u8(ship, kShShield) < rt(0)) {
        g = (rt(0) - sh.u8(ship, kShShield)) * 10;
    }
    if (sh.u8(ship, kShComputer) < rt(4)) {
        g += (rt(4) - sh.u8(ship, kShComputer)) * 7;
    }
    if (sh.u8(ship, kShArmour) < rt(2)) {
        g += (rt(2) - sh.u8(ship, kShArmour)) * 5;
    }
    int best_beam = 0;
    int best_other = 0;
    for (int slot = 7; slot >= 0; --slot) {
        const int wid = sh.i16(ship, kShWeapons + slot * 8);
        if (wid == 0 || wid < 0 || wid >= kDesignWeapons) {
            continue;
        }
        const int v = weapon_class(wid);
        const int kind = d.weapon[static_cast<std::size_t>(wid)][1];
        if (kind == 0) {
            best_beam = std::max(best_beam, v);
        } else if (kind < 3) {
            best_other = std::max(best_other, v);
        }
    }
    // A better weapon of the same class.
    if (best_beam != 0 && best_beam < rt(0xC)) {
        g += (rt(0xC) - best_beam) * 8;
    }
    if (best_other != 0 && best_other < rt(0xE)) {
        g += (rt(0xE) - best_other) * 6;
    }
    // A ship that equals the current design of its hull gains nothing.
    const int hull = sh.u8(ship, kShHull);
    if (g != 0 && hull < 5) {
        const auto& pl = ai_.state().players;
        bool same = true;
        for (int k = 0; k < 99 && same; ++k) {
            same = sh.u8(ship, k) == pl.u8(owner, kPDesigns + hull * 99 + k);
        }
        if (same) {
            g = 0;
        }
    }
    return g;
}

// 0xD3318: by owner, then stars before places away from stars (star number ascending), then x, then y.
int AiFleets::cmp_ships(int a, int b) const {
    const auto& sh = ai_.state().ships;
    const int oa = sh.i8(a, kShOwner);
    const int ob = sh.i8(b, kShOwner);
    if (oa != ob) {
        return oa < ob ? -1 : 1;
    }
    const int la = sh.i16(a, kShLoc);
    const int lb = sh.i16(b, kShLoc);
    if (la < lb && la < fd_.stars) {
        return -1;
    }
    if (lb < la && lb < fd_.stars) {
        return 1;
    }
    if (la < fd_.stars && lb < fd_.stars) {
        return 0;
    }
    for (const int off : {kShX, kShY}) {
        const int va = sh.i16(a, off);
        const int vb = sh.i16(b, off);
        if (va != vb) {
            return va < vb ? -1 : 1;
        }
    }
    return 0;
}

// The star and the turns a ship still needs as the strength loop reads them (-1: no star, see the model's quirk note).
std::pair<int, int> AiFleets::ship_place(int i) {
    const auto& sh = st().ships;
    const int m = sh.u8(i, kShMode);
    if (m == 0) {
        return {sh.i16(i, kShLoc), 0};
    }
    if (m == 1) {
        return {sh.i16(i, kShLoc) - 500, sh.u8(i, kShLeft)};
    }
    if (m == 2) {
        Scope scope(st(), ms_);
        const Movement mv(ms_, mr_, lr_);
        return {mv.star_at(ms_.ships.i16(i, kShX), ms_.ships.i16(i, kShY)), 0};
    }
    return {-1, -1};
}

// Per star the warship strength of each owner against each empire by arrival turn, and who is seen there.
void AiFleets::at_star_and_sighting() {
    const EmpireLayout& lay = layout_of(st().players);
    const AiRows rows = fd_.rows;
    const auto& sh = st().ships;
    const auto& pl = st().players;
    const auto& stars = st().stars;
    const auto& strength = ai_.strengths();
    const auto& nebula = ai_.nebula_strengths();
    const auto& bombs = ai_.bomb_strengths();
    std::fill(fd_.at_star.begin(), fd_.at_star.end(), std::uint8_t{0});
    std::fill(fd_.visible.begin(), fd_.visible.end(), std::uint8_t{0});
    std::fill(fd_.strength_neb.begin(), fd_.strength_neb.end(), std::uint8_t{0});
    std::fill(fd_.bomb.begin(), fd_.bomb.end(), std::uint8_t{0});
    const int ship_count = std::min(st().num_ships, fd_.ships);
    for (std::size_t k = 0; k < rows.at(ship_count, 0) && k < nebula.size(); ++k) {
        wr16(fd_.strength_neb, 2 * k, nebula[k]);
    }
    for (std::size_t k = 0; k < static_cast<std::size_t>(ship_count) * 4 && k < bombs.size(); ++k) {
        wr16(fd_.bomb, 2 * k, bombs[k]);
    }
    const auto value = [rows](const WordTable& t, int i, int foe) -> std::uint32_t {
        const std::size_t k = rows.at(i, foe);
        return k < t.size() ? t[k] : 0U;
    };
    // Ships in orbit or under way.
    for (int i = st().num_ships - 1; i >= 0; --i) {
        if (sh.i8(i, kShMode) >= 3) {
            continue;
        }
        const int owner = sh.i8(i, kShOwner);
        const auto [star, turns] = ship_place(i);
        if (star >= env_.num_stars) {
            continue;
        }
        const bool ok_star = star >= 0 && star < fd_.stars;
        const bool neb = ok_star && stars.u8(star, kSNebula) != 0;
        for (int foe = st().num_players - 1; foe >= 0; --foe) {
            if (foe == owner || pl.u8(foe, kPAlive) != 0) {
                continue;
            }
            if (sh.u8(i, kShKind) == 0 && lay.empire(owner) && turns < 10 && ok_star) {
                add32(fd_.at_star, 4 * rows.foe_turn(star, owner, foe, turns), value(neb ? nebula : strength, i, foe));
            }
            if (lay.empire(owner) && ok_star && pl.u8(owner, kPNoSighting) == 0 &&
                fd_.visible[rows.at(star, owner)] == 0) {
                bool hidden = false;
                for (const int sp : kHidingSpecials) {
                    hidden = hidden || (bit(sh, i, kShSpecials, sp) != 0 && bit(sh, i, kShDamaged, sp) == 0);
                }
                if (!hidden) {
                    fd_.visible[rows.at(star, owner)] = 1;
                }
            }
        }
    }
    // the strength there within t turns
    const int npl = st().num_players;
    for (int s = env_.num_stars - 1; s >= 0; --s) {
        for (int p = npl - 1; p >= 0; --p) {
            for (int q = npl - 1; q >= 0; --q) {
                const std::size_t base = 4 * rows.foe_turn(s, p, q, 0);
                std::uint32_t sum = rd32(fd_.at_star, base);
                for (std::size_t k = 1; k < 10; ++k) {
                    sum += rd32(fd_.at_star, base + 4 * k);
                    wr32(fd_.at_star, base + 4 * k, sum);
                }
            }
        }
    }
}

// Per ship the turns to each star (arrival for ships under way, a trip plan where it may be re-ordered).
void AiFleets::ship_turns_table() {
    auto& t = fd_.ship_turns;
    std::fill(t.begin(), t.end(), std::uint8_t{0xFF});
    std::fill(fd_.ship_turns2.begin(), fd_.ship_turns2.end(), std::uint8_t{0xFF});
    const auto& rx = ai_.data().range_ext;
    // Ships of an empire at one point with the same range and navigator have the same trips: a fleet is planned once.
    using Together = std::array<int, 5>;  // owner, x, y, range, navigator
    constexpr int kNotAsked = -1;
    std::map<Together, std::vector<int>> trips;
    const auto together = [this](int i) -> Together {
        Scope scope(st(), ms_);
        const Movement mv(ms_, mr_, lr_);
        return {ms_.ships.i8(i, kShOwner), ms_.ships.i16(i, kShX), ms_.ships.i16(i, kShY), mv.ship_range(i),
                mv.officer_bonus(i)};
    };
    for (int i = st().num_ships - 1; i >= 0; --i) {
        const auto& sh = st().ships;
        if (sh.u8(i, kShMode) != 1) {
            continue;
        }
        const int dest = s16v(sh.u16(i, kShLoc) - 500);
        const int flat = i * fd_.ship_row() + dest;  // flat index as in the original
        if (flat >= 0 && flat < static_cast<int>(t.size())) {
            t[static_cast<std::size_t>(flat)] = static_cast<std::uint8_t>(sh.u8(i, kShLeft));
        }
        if (!ai_.can_order_ship(i)) {
            continue;
        }
        const int mask = (1 << (sh.u8(i, kShOwner) & 31)) & fd_.rows.all();
        std::vector<int>& known = trips[together(i)];
        known.resize(static_cast<std::size_t>(env_.num_stars), kNotAsked);
        for (int c = env_.num_stars - 1; c >= 0; --c) {
            if ((rx[static_cast<std::size_t>(c)] & mask) != 0 && c != dest) {
                int& turns = known[static_cast<std::size_t>(c)];
                if (turns == kNotAsked) {
                    turns = plan_trip({i}, c)[4];
                }
                t[static_cast<std::size_t>(i * fd_.ship_row() + c)] = static_cast<std::uint8_t>(turns);
            }
        }
    }
}

// The warship list sorted by owner and place, each empire's refit candidates by gain, the fleet index.
void AiFleets::ship_list_and_refits() {
    const auto& sh = st().ships;
    const int npl = st().num_players;
    auto& refit = fd_.refit_list;
    auto& gain = fd_.refit_gain;
    std::fill(refit.begin(), refit.end(), std::uint8_t{0});
    std::fill(gain.begin(), gain.end(), std::uint8_t{0});
    std::vector<int> lst;
    // Warships that are not under way to leave; only those in orbit have a refit gain.
    for (int i = st().num_ships - 1; i >= 0; --i) {
        if (sh.u8(i, kShKind) != 0 || sh.i8(i, kShOwner) >= npl || sh.i8(i, kShMode) >= 3 ||
            sh.u8(i, kShMission) == 4) {
            continue;
        }
        if (ship_held(sh, i)) {
            continue;  // a campaign holds it: no mission, no refit
        }
        lst.push_back(i);
        if (sh.u8(i, kShMode) != 0) {
            continue;
        }
        const int owner = sh.i8(i, kShOwner);
        const std::uint32_t v = env_.design != nullptr && env_.research != nullptr ? u32v(refit_gain(i)) : 0U;
        wr32(gain, static_cast<std::size_t>(i * 4), v);
        if (owner < 0) {
            continue;
        }
        const std::size_t base = static_cast<std::size_t>(owner) * refit_block(fd_.ships);
        const int n = rd16(refit, base);
        wr32(refit, base + static_cast<std::size_t>(n * kRefitRec + 4), v);
        if (v != 0) {
            wr16(refit, base + static_cast<std::size_t>(n * kRefitRec + 2), i);
            wr16(refit, base, n + 1);
        }
    }
    struct Rec {
        int ship = 0;
        std::uint32_t gain = 0;
    };
    for (int p = npl - 1; p >= 0; --p) {  // comparator 0xD356F: ascending gain
        const std::size_t base = static_cast<std::size_t>(p) * refit_block(fd_.ships);
        const int n = rd16(refit, base);
        std::vector<Rec> recs;
        for (int k = 0; k < n; ++k) {
            const auto o = base + 2 + static_cast<std::size_t>(kRefitRec * k);
            recs.push_back({u16_at(refit, o), rd32(refit, o + 2)});
        }
        watcom_sort<Rec>(
            recs,
            [](const Rec& a, const Rec& b) {
                return static_cast<int>(s32v(static_cast<std::int64_t>(a.gain) - b.gain));
            },
            true);
        for (int k = 0; k < n; ++k) {
            const auto o = base + 2 + static_cast<std::size_t>(kRefitRec * k);
            wr16(refit, o, recs[static_cast<std::size_t>(k)].ship);
            wr32(refit, o + 2, recs[static_cast<std::size_t>(k)].gain);
        }
    }
    std::fill(fd_.fleet.begin(), fd_.fleet.end(), std::uint8_t{0xFF});
    watcom_sort<int>(lst, [this](const int& a, const int& b) { return cmp_ships(a, b); }, true);
    std::fill(fd_.ship_list.begin(), fd_.ship_list.end(), std::uint8_t{0});
    for (std::size_t k = 0; k < lst.size(); ++k) {
        wr16(fd_.ship_list, 2 * k, lst[k]);
    }
    fd_.ship_list_count = static_cast<int>(lst.size());
    for (std::size_t k = 0; k < lst.size(); ++k) {
        const int i = lst[k];
        const int loc = sh.i16(i, kShLoc);
        const int off = sh.i8(i, kShOwner) * fd_.fleet_row() + 2 * (loc < fd_.stars ? loc : env_.num_stars);
        if (off >= 0 && off + 1 < static_cast<int>(fd_.fleet.size()) &&
            rd16(fd_.fleet, static_cast<std::size_t>(off)) == -1) {
            wr16(fd_.fleet, static_cast<std::size_t>(off), static_cast<int>(k));
        }
    }
}

// Per star, owner and foe the strength that can be there within 0..9 turns.
void AiFleets::reach_table() {
    auto& r = fd_.reach;
    std::fill(r.begin(), r.end(), std::uint8_t{0});
    const AiRows rows = fd_.rows;
    const auto& rx = ai_.data().range_ext;
    // Ships of an empire that get everywhere in the same time add their strength in the same places: once for all.
    using Together = std::array<int, 4>;                       // owner, star, turns until there, stops at any star
    std::map<Together, std::vector<std::uint32_t>> strengths;  // -> the sum against each foe
    for (int k = fd_.ship_list_count - 1; k >= 0; --k) {
        const int i = ship_at(k);
        const auto& sh = st().ships;
        const bool any_star = bit(sh, i, kShSpecials, kAnyStopSpecial) != 0;
        const int loc = sh.i16(i, kShLoc);
        const int owner = sh.i8(i, kShOwner);
        int star = loc;
        int left = 0;
        if (sh.u8(i, kShMode) == 10 || loc < env_.num_stars) {
            star = loc;
        } else if (loc >= 1000) {
            Scope scope(st(), ms_);
            const Movement mv(ms_, mr_, lr_);
            star = mv.star_at(ms_.ships.i16(i, kShX), ms_.ships.i16(i, kShY));
        } else {
            star = loc - 500;
            left = sh.u8(i, kShLeft);
        }
        if (star < 0 || star >= fd_.stars || owner < 0) {
            continue;  // star -1 (a place away from stars): the original indexes before the tables
        }
        const bool neb = st().stars.u8(star, kSNebula) != 0;
        auto& sums = strengths[{owner, star, left, any_star ? 1 : 0}];
        sums.resize(static_cast<std::size_t>(std::max(st().num_players, 0)), 0U);
        for (int foe = st().num_players - 1; foe >= 0; --foe) {
            const auto& tbl = neb ? ai_.nebula_strengths() : ai_.strengths();
            const std::size_t idx = rows.at(i, foe);
            sums[static_cast<std::size_t>(foe)] += foe != owner && idx < tbl.size() ? tbl[idx] : 0U;
        }
    }
    for (const auto& [together, sums] : strengths) {
        const auto [owner, star, left, any_star] = together;
        for (int foe = st().num_players - 1; foe >= 0; --foe) {
            if (foe == owner) {
                continue;
            }
            const std::uint32_t v = sums[static_cast<std::size_t>(foe)];
            for (int s = env_.num_stars - 1; s >= 0; --s) {
                if (((rx[static_cast<std::size_t>(s)] >> foe) & 1) == 0 && s != star) {
                    continue;
                }
                const int total = left + s16v(turns_with_stop(owner, star, s, any_star != 0));
                for (int slot = total; slot < kAiTurns; ++slot) {
                    add32(r, 4 * rows.foe_turn(s, owner, foe, slot), v);
                }
            }
        }
    }
    // A warship that a campaign holds is not in the list, because nobody orders it, but it is strength at its own star
    // for everybody (docs/design/campaign.md section 19). Without a campaign there is none.
    const auto& sh = st().ships;
    for (int i = st().num_ships - 1; i >= 0; --i) {
        const int owner = sh.i8(i, kShOwner);
        const int star = sh.i16(i, kShLoc);
        if (!ship_held(sh, i) || sh.u8(i, kShKind) != 0 || sh.u8(i, kShMode) != 0 || owner < 0 ||
            owner >= st().num_players || star < 0 || star >= env_.num_stars) {
            continue;
        }
        const auto& tbl = st().stars.u8(star, kSNebula) != 0 ? ai_.nebula_strengths() : ai_.strengths();
        for (int foe = st().num_players - 1; foe >= 0; --foe) {
            const std::size_t idx = rows.at(i, foe);
            const std::uint32_t v = foe != owner && idx < tbl.size() ? tbl[idx] : 0U;
            for (int slot = 0; slot < kAiTurns; ++slot) {
                add32(r, 4 * rows.foe_turn(star, owner, foe, slot), v);
            }
        }
    }
}

// Per star and empire: what its colonies there are worth and how threatened they are.
void AiFleets::star_value_and_threat() {
    const auto& stars = st().stars;
    const auto& pln = st().planets;
    const auto& col = st().colonies;
    const auto& pl = st().players;
    const int npl = st().num_players;
    const int np = std::min(env_.num_planets, fd_.planets);
    auto& sv = fd_.star_value;
    auto& sthr = fd_.star_threat;
    std::fill(sv.begin(), sv.end(), std::uint8_t{0});
    std::fill(sthr.begin(), sthr.end(), std::uint8_t{0});
    const AiRows rows = fd_.rows;
    using PerEmpire = std::array<int, wide::kSlots>;
    std::vector<PerEmpire> best_pl(static_cast<std::size_t>(fd_.stars), PerEmpire{});
    std::vector<PerEmpire> best_w(static_cast<std::size_t>(fd_.stars), PerEmpire{});
    for (auto& row : best_pl) {
        row.fill(-1);
    }
    // Who counts as a threat: humans always; everybody when the empire is at war with nobody.
    std::array<PerEmpire, wide::kSlots> hostile{};
    for (int p = npl - 1; p >= 0; --p) {
        bool war = false;
        for (int q = npl - 1; q >= 0; --q) {
            if (pl.u8(q, kPKind) == kHuman) {
                hostile[static_cast<std::size_t>(p)][static_cast<std::size_t>(q)] = 1;
            }
            const int t = pl.u8_of(p, kPTreaty, q);
            war = war || (t >= 4 && t <= 6);
        }
        if (!war) {
            hostile[static_cast<std::size_t>(p)].fill(1);
        }
        hostile[static_cast<std::size_t>(p)][static_cast<std::size_t>(p)] = 0;
    }
    const auto cw = [this, rows](int planet, int e) {
        return static_cast<int>(u16_at(fd_.colony_worth, 2 * rows.at(planet, e)));
    };
    const auto info6 = [this](int e) { return ai_.data().empire_s16(e, 6); };
    // The stars where strength of q against e arrives at once: most hold none, and the loop below asks for each
    // (#2096).
    std::vector<std::vector<std::pair<int, std::uint32_t>>> arriving(std::size_t{wide::kSlots} * wide::kSlots);
    for (int q = npl - 1; q >= 0; --q) {
        for (int e = npl - 1; e >= 0; --e) {
            for (int t = env_.num_stars - 1; t >= 0; --t) {
                if (const std::uint32_t r = rd32(fd_.reach, 4 * rows.foe_turn(t, q, e, 0)); r != 0 && q != e) {
                    arriving[static_cast<std::size_t>(q * wide::kSlots + e)].emplace_back(t, r);
                }
            }
        }
    }
    // Best colony per owner at the star, then the threat of the fleets that can reach it soon.
    for (int s = env_.num_stars - 1; s >= 0; --s) {
        if (stars.mask(s, kSColonized) == 0) {
            continue;
        }
        auto& bp_row = best_pl[static_cast<std::size_t>(s)];
        auto& bw_row = best_w[static_cast<std::size_t>(s)];
        for (int k = 4; k >= 0; --k) {
            const int planet = stars.i16(s, kSPlanets + 2 * k);
            if (planet == -1 || pln.i16(planet, 0) == -1) {
                continue;
            }
            const int o = col.i8(pln.i16(planet, 0), 0);
            if (!layout_of(st().players).empire(o)) {
                continue;
            }
            if (bw_row[static_cast<std::size_t>(o)] < cw(planet, o)) {
                bp_row[static_cast<std::size_t>(o)] = planet;
                // The original reads the worth back as a signed word: above 32,767 it is below zero, and the value of
                // the star begins again below 2^32. fix.ai.strong_ships takes it as it is (#2031).
                bw_row[static_cast<std::size_t>(o)] =
                    ai_.rules().fix_strong_ships ? cw(planet, o) : s16v(cw(planet, o));
            }
        }
        for (int e = npl - 1; e >= 0; --e) {
            const int bp = bp_row[static_cast<std::size_t>(e)];
            if (bp == -1) {
                continue;
            }
            std::uint32_t threat = 0;
            std::uint32_t own = 0;
            for (int q = npl - 1; q >= 0; --q) {
                if (hostile[static_cast<std::size_t>(e)][static_cast<std::size_t>(q)] == 0) {
                    continue;
                }
                int limit = 8;
                if (info6(q) * 5 < info6(e)) {
                    limit = info6(q) == 1 ? 1 : 4;
                }
                for (const auto& [t, r] : arriving[static_cast<std::size_t>(q * wide::kSlots + e)]) {
                    const int tt = s16v(turns_with_stop(q, t, s, true));
                    if (tt < limit) {
                        threat = u32v(static_cast<std::int64_t>(threat) + r / static_cast<std::uint32_t>(tt + 1));
                    }
                }
            }
            for (int k = np - 1; k >= 0; --k) {
                if (k == bp) {
                    continue;
                }
                const int tt = s16v(turns_with_stop(e, s, pln.u8(k, 2), false));
                if (tt <= 2) {
                    own = u32v(static_cast<std::int64_t>(own) + cw(k, e));
                }
            }
            const std::uint32_t value = u32v(static_cast<std::int64_t>(own >> 4) + bw_row[static_cast<std::size_t>(e)]);
            wr32(sv, 4 * rows.at(s, e), value);
            threat = u32v(static_cast<std::int64_t>(threat) + 7) >> 3;
            wr32(sthr, 4 * rows.at(s, e),
                 kept_threat(std::uint64_t{threat} * (u32v(static_cast<std::int64_t>(value) + 7) >> 3)));
        }
    }
}

// All tables of the fleet planner, in the original's order.
void AiFleets::data_tables() {
    const int ns = env_.num_stars;
    const int npl = st().num_players;
    // 1. strength at stars by turns and the sighting table (the strengths themselves come from Ai::strength_pass)
    at_star_and_sighting();
    // 2. travel turns between the stars of each empire's extended range
    std::fill(fd_.turns.begin(), fd_.turns.end(), std::uint8_t{0xFF});
    {
        const auto rx = ai_.data().range_ext;
        Scope scope(st(), ms_);
        const Movement mv(ms_, mr_, lr_);
        std::vector<int> lanes(static_cast<std::size_t>(ns));  // the lanes from star a, the same for every empire
        std::vector<KnownTrips> known(static_cast<std::size_t>(ns));
        for (int a = ns - 1; a >= 0; --a) {
            std::ranges::fill(lanes, -1);
            for (KnownTrips& of_star : known) {
                of_star.clear();
            }
            for (int p = npl - 1; p >= 0; --p) {
                if (((rx[static_cast<std::size_t>(a)] >> p) & 1) == 0) {
                    continue;
                }
                for (int b = ns - 1; b >= 0; --b) {
                    if (((rx[static_cast<std::size_t>(b)] >> p) & 1) != 0) {
                        fd_.turns[fd_.turns_at(a, b, p)] = static_cast<std::uint8_t>(travel_turns(
                            mv, p, a, b, lanes[static_cast<std::size_t>(b)], known[static_cast<std::size_t>(b)]));
                    }
                }
            }
        }
    }
    line_up_turns();
    std::fill(fd_.stop_cache.begin(), fd_.stop_cache.end(), std::uint8_t{0xFF});
    OPENMOO2_LOG_TRACE("sim", "ai fleet data: {} stars, {} empires, travel table done", ns, npl);
    // 3. ships on the way
    ship_turns_table();
    // 4. the base planet worth (Ai::planet_worth_pass ran in the data pass) and the ratings
    for (std::size_t k = 0; k < ai_.data().planet_base_worth.size(); ++k) {
        wr16(fd_.base_worth, 2 * k, ai_.data().planet_base_worth[k]);
    }
    empire_ratings();
    // 5. the warship list, refit lists, fleet index
    ship_list_and_refits();
    // 6. reach
    reach_table();
    // 7. colony worth, star value and threat, stage weights
    std::fill(fd_.colony_worth.begin(), fd_.colony_worth.end(), std::uint8_t{0});
    for (int k = std::min(env_.num_planets, fd_.planets) - 1; k >= 0; --k) {
        const int c = st().planets.i16(k, 0);
        if (c == -1) {
            continue;
        }
        const int o = st().colonies.i8(c, 0);
        if (!layout_of(st().players).empire(o)) {
            continue;
        }
        wr16(fd_.colony_worth, 2 * fd_.rows.at(k, o),
             ai_.data().planet_base_worth[static_cast<std::size_t>(o * fd_.planets + k)]);
    }
    star_value_and_threat();
    for (int p = npl - 1; p >= 0; --p) {
        stage_points(p);
    }
    turns_from_.clear();  // the table may change after this
    turns_to_.clear();
    OPENMOO2_LOG_TRACE("sim", "ai fleet data: tables done, {} warships", fd_.ship_list_count);
}

}  // namespace openmoo2::sim
