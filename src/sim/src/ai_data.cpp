// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI data pass (docs/re/ai-colonies.md section 6a, model original/tools/ai_data.py): the tables the AI planners
// read each turn: ships en route, star ranges, the 7-byte record per colony, the counters per star and empire and the
// info per empire.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "ai_internal.hpp"
#include "movement_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace aiu;

namespace {

constexpr int kRec = kAiStarRec;

// The integer square root, rounded down.
std::int64_t exact_isqrt(std::int64_t v) {
    auto r = static_cast<std::int64_t>(std::sqrt(static_cast<double>(v)));
    while (r * r > v) {
        --r;
    }
    while ((r + 1) * (r + 1) <= v) {
        ++r;
    }
    return r;
}

}  // namespace

// Distance in parsecs between two points, rounded up.
std::int64_t aiu::parsecs_xy(int x1, int y1, int x2, int y2) {
    const std::int64_t dx = static_cast<std::int64_t>(x1) - x2;
    const std::int64_t dy = static_cast<std::int64_t>(y1) - y2;
    const std::int64_t d2 = dx * dx + dy * dy;
    const std::int64_t d = d2 / 900;
    std::int64_t q = d >= 0xFFFE0001LL ? 0xFFFF : exact_isqrt(d);
    while (q * q * 900 < d2) {
        ++q;
    }
    return q;
}

// In range directly or through the other end of star b's wormhole.
bool Ai::star_in_range(int sa, int sb, int range) const {
    const auto& st = s_.stars;
    const auto d = [&](int i, int j) {
        return parsecs_xy(st.i16(i, 0xF), st.i16(i, 0x11), st.i16(j, 0xF), st.i16(j, 0x11));
    };
    if (range < d(sb, sa)) {
        const int w = econ::star_byte(st.u8(sb, 0x29));
        if (w == -1 || range < d(w, sa)) {
            return false;
        }
    }
    return true;
}

// Rebuilds every table of the data pass for this turn and then the planet worths.
void Ai::data_pass(int num_stars, int black_hole_radius) {
    const EmpireLayout& lay = layout_of(s_.players);
    data_ = AiData{};
    data_.size_for(s_.stars.count(), s_.planets.count());
    num_stars_ = num_stars;
    AiData& a = data_;
    auto& pl = s_.players;
    auto& col = s_.colonies;
    auto& st = s_.stars;
    const auto& sh = s_.ships;
    const int npl = s_.num_players;
    const int ncol = s_.num_colonies;
    const auto bit = [](int mask, int index) { return ((mask >> (index & 31)) & 1) != 0; };

    // The star at a map point, -1 none.
    const auto xy_to_star = [&](int x, int y) {
        for (int s = 0; s <= num_stars; ++s) {
            if (st.u16(s, 0xF) == (x & 0xFFFF) && st.u16(s, 0x11) == (y & 0xFFFF)) {
                return s;
            }
        }
        return -1;
    };

    // ships en route: [star][empire][turns until arrival, 0..9]
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const int mode = sh.i8(i, 0x64);
        if (mode >= 3) {
            continue;
        }
        const int owner = sh.i8(i, 0x63);
        int star = 0;
        int turns = 0;
        if (mode == 0) {
            star = sh.i16(i, 0x65);
        } else if (mode == 1) {
            star = sh.i16(i, 0x65) - 500;
            turns = sh.u8(i, 0x6D);
        } else {
            star = xy_to_star(sh.i16(i, 0x67), sh.i16(i, 0x69));
        }
        if (star >= num_stars || star < 0 || owner < 0) {
            continue;
        }
        if (!lay.special(owner) && turns < 10 && pl.u8(owner, econ::pKind) == 100) {
            a.enroute_human[static_cast<std::size_t>(star * 10 + turns)] = 1;
        }
        for (int other = npl - 1; other >= 0; --other) {
            if (other == owner || pl.u8(other, pAlive) != 0) {
                continue;
            }
            if (!lay.special(owner) && turns < 10) {
                a.enroute[static_cast<std::size_t>(star * 80 + owner * 10 + turns)] = 1;
            }
        }
    }
    // A ship that arrives in t turns counts as present from then on.
    for (int s = 0; s < num_stars; ++s) {
        for (int t = 0; t < 9; ++t) {
            for (int p = 0; p < npl; ++p) {
                if (a.enroute[static_cast<std::size_t>(s * 80 + p * 10 + t)] != 0) {
                    a.enroute[static_cast<std::size_t>(s * 80 + p * 10 + t + 1)] = 1;
                }
            }
            if (a.enroute_human[static_cast<std::size_t>(s * 10 + t)] != 0) {
                a.enroute_human[static_cast<std::size_t>(s * 10 + t + 1)] = 1;
            }
        }
    }

    // star ranges of every empire (squared limits: 30 x level and 90 x level / 2 units)
    std::vector<std::int64_t> lim(static_cast<std::size_t>(npl));
    std::vector<std::int64_t> lim_ext(static_cast<std::size_t>(npl));
    for (int p = 0; p < npl; ++p) {
        const std::int64_t level = pl.i16(p, pRange);
        lim[static_cast<std::size_t>(p)] = (level * 30) * (level * 30);
        const std::int64_t half = tdiv(level * 90, 2);
        lim_ext[static_cast<std::size_t>(p)] = half * half;
    }
    const auto star_of = [&](int c) { return s_.planets.u8(col.i16(c, 2), 2); };
    for (int c = ncol - 1; c >= 0; --c) {
        if (col.i16(c, 2) == -1) {
            continue;
        }
        const int o = col.i8(c, 0);
        if (o < 0 || o >= npl) {
            continue;
        }
        const int s0 = star_of(c);
        const int x0 = st.i16(s0, 0xF);
        const int y0 = st.i16(s0, 0x11);
        for (int s = num_stars - 1; s >= 0; --s) {
            const std::int64_t dx = s16(x0 - st.i16(s, 0xF));
            const std::int64_t dy = s16(y0 - st.i16(s, 0x11));
            const std::int64_t d2 = dx * dx + dy * dy;
            if (d2 > lim_ext[static_cast<std::size_t>(o)]) {
                continue;
            }
            if (mov::lane_blocked(st, num_stars, s0, s, black_hole_radius) != 0) {
                continue;
            }
            auto& ext = a.range_ext[static_cast<std::size_t>(s)];
            ext = static_cast<std::uint8_t>(ext | (1U << (o & 0x1F)));
            if (d2 <= lim[static_cast<std::size_t>(o)]) {
                auto& near = a.range[static_cast<std::size_t>(s)];
                near = static_cast<std::uint8_t>(near | (1U << (o & 0x1F)));
            }
        }
    }

    // The 7 bytes: [0] the race that holds the pops, [1] its largest population, [2] and [4] flags from its traits, [5]
    // an enemy fleet nears, [6] pops marked 4. the 7-byte record of every colony
    for (int c = ncol - 1; c >= 0; --c) {
        const int o = col.i8(c, 0);
        if (o == -1) {
            continue;
        }
        std::array<std::uint8_t, kAiColonyInfo> r{};
        const int pops = col.u8(c, 0x0A);
        std::array<int, wide::kSlots> cnt{};
        int total = 0;
        for (int i = 0; i < pops; ++i) {
            const std::uint32_t w = col.u32(c, 0x0C + i * 4);
            if (((w >> 8) & 4) != 0) {
                ++r[6];
            }
            const int race = static_cast<int>(w & 0xF);
            if (lay.people_of_empire(race)) {
                ++total;
                ++cnt[static_cast<std::size_t>(race)];
            }
        }
        // the empire that holds the pops: the largest group, ties to the highest index; the owner keeps the colony
        // unless another group is clearly larger
        int best = npl - 1;
        for (int k = best; k > 0;) {
            --k;
            if (cnt[static_cast<std::size_t>(std::clamp(best, 0, lay.slots - 1))] < cnt[static_cast<std::size_t>(k)]) {
                best = k;
            }
        }
        const int own_cnt = cnt[static_cast<std::size_t>(std::clamp(o, 0, lay.slots - 1))];
        const int best_cnt = cnt[static_cast<std::size_t>(std::clamp(best, 0, lay.slots - 1))];
        int dom = best;
        if (total < best_cnt * 2) {
            dom = best;
        } else if (total < own_cnt * 3 || best_cnt == 0 || best_cnt == own_cnt) {
            dom = o;
        }
        dom &= 0xFF;
        r[0] = static_cast<std::uint8_t>(dom);
        r[1] = static_cast<std::uint8_t>(econ_.colony_race_max_pop(c, dom) & 0xFF);
        if (pl.u8(dom, 0x8B1) == 0 || pl.u8(o, 0x8B1) == 0) {
            r[2] = 1;
        }
        if (pl.u8(dom, 0x8B6) == 0) {
            r[4] = 1;
        }
        std::copy(r.begin(), r.end(), a.colony.begin() + static_cast<std::ptrdiff_t>(c) * kAiColonyInfo);
    }
    // Byte 5: another empire's ship reaches the colony's star.
    for (int c = ncol - 1; c >= 0; --c) {
        const int o = col.i8(c, 0);
        if (o == -1) {
            continue;
        }
        const int s = star_of(c);
        for (int p = npl - 1; p >= 0; --p) {
            if (p != o && a.enroute[static_cast<std::size_t>(s * 80 + p * 10 + 9)] != 0) {
                a.colony[static_cast<std::size_t>(c * kAiColonyInfo + 5)] = 1;
                break;
            }
        }
    }

    // per star: planet count, counters per empire (colonies in range, treaty classes), arrival flag
    const auto bump = [](std::uint8_t& v) { v = static_cast<std::uint8_t>(v + 1); };
    auto& info = a.star;
    for (int s = num_stars - 1; s >= 0; --s) {
        const std::size_t base = static_cast<std::size_t>(s) * kAiStarInfo;
        for (int k = 0; k < 5; ++k) {
            if (st.i16(s, 0x4A + 2 * k) != -1) {
                bump(info[base]);
            }
        }
        for (int p = npl - 1; p >= 0; --p) {
            if (pl.u8(p, econ::pKind) == 100 || pl.u8(p, pAlive) != 0) {
                continue;
            }
            if (!bit(a.range_ext[static_cast<std::size_t>(s)], p)) {
                continue;
            }
            for (int other = npl - 1; other >= 0; --other) {
                if (other != p && a.enroute[static_cast<std::size_t>(s * 80 + other * 10 + 9)] != 0) {
                    info[base + 1 + static_cast<std::size_t>(p * kRec + 5)] = 1;
                    break;
                }
            }
        }
    }
    const auto d_stars = [&](int i, int j) {
        return parsecs_xy(st.i16(i, 0xF), st.i16(i, 0x11), st.i16(j, 0xF), st.i16(j, 0x11));
    };
    // Star `b` can be reached from star `a` within `range` parsecs, directly or through b's wormhole partner.
    const auto star_in_range = [&](int sa, int sb, int range) {
        if (range < d_stars(sb, sa)) {
            const int w = econ::star_byte(st.u8(sb, 0x29));
            if (w == -1 || range < d_stars(w, sa)) {
                return false;
            }
        }
        return true;
    };
    for (int s = num_stars - 1; s >= 0; --s) {
        const std::size_t base = static_cast<std::size_t>(s) * kAiStarInfo + 1;
        for (int c = ncol - 1; c >= 0; --c) {
            const int o = col.i8(c, 0);
            if (o == -1) {
                continue;
            }
            if (star_in_range(s, star_of(c), pl.i16(o, pRange))) {
                bump(info[base + static_cast<std::size_t>(o * kRec + 4)]);
            }
        }
        // empires with a colony within 30 x range (near) or 45 x range (extended) of the star
        std::array<int, 8> near{};
        std::array<int, 8> ext{};
        const int x0 = st.i16(s, 0xF);
        const int y0 = st.i16(s, 0x11);
        for (int c = ncol - 1; c >= 0; --c) {
            const int o = col.i8(c, 0);
            if (o == -1 || near[static_cast<std::size_t>(o)] != 0) {
                continue;
            }
            const std::int64_t r = pl.i16(o, pRange);
            const int cs = star_of(c);
            const std::int64_t dx = s16(st.i16(cs, 0xF) - x0);
            const std::int64_t dy = s16(st.i16(cs, 0x11) - y0);
            const std::int64_t d2 = dx * dx + dy * dy;
            if (d2 <= tdiv(r * r * 900 * 9, 4)) {
                ext[static_cast<std::size_t>(o)] = 1;
                if (d2 <= r * r * 900) {
                    near[static_cast<std::size_t>(o)] = 1;
                }
            }
        }
        // Which empires with a world near the star count as friend, neutral or enemy for each empire seen there.
        for (int me = npl - 1; me >= 0; --me) {
            if (!st.mask_has(s, 0x38, me)) {
                continue;
            }
            for (int other = npl - 1; other >= 0; --other) {
                if (other == me || pl.u8(other, pAlive) != 0) {
                    continue;
                }
                const std::size_t rec = base + static_cast<std::size_t>(me * kRec);
                if (near[static_cast<std::size_t>(other)] == 0) {
                    if (ext[static_cast<std::size_t>(other)] != 0) {
                        bump(info[rec + 3]);
                    }
                } else {
                    const int t = pl.u8_of(me, pTreaty, other);
                    if (t == 0) {
                        bump(info[rec + 1]);
                    } else if (t < 4) {
                        bump(info[rec + 0]);
                    } else if (t < 7) {
                        bump(info[rec + 2]);
                    }
                }
            }
        }
    }

    // Info per empire: colonies (+0), lead of the largest (+2), stars (+6, +8), contacts (+0xA), known empires (+0xC,
    // +0xE). per empire info
    auto& inf = a.empire;
    const auto inc = [&inf](int off) {
        const std::size_t i = static_cast<std::size_t>(off);
        const int v = (inf[i] | (inf[i + 1] << 8)) + 1;
        inf[i] = static_cast<std::uint8_t>(v & 0xFF);
        inf[i + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    };
    for (int me = npl - 1; me >= 0; --me) {
        for (int s = num_stars - 1; s >= 0; --s) {
            if (st.mask_has(s, 0x38, me)) {
                inc(me * kAiEmpireInfo + 6);
                if (st.mask_has(s, 0x2A, me)) {
                    inc(me * kAiEmpireInfo + 8);
                }
            }
        }
        for (int other = npl - 1; other >= 0; --other) {
            if (other == me) {
                continue;
            }
            bool seen = false;
            if (pl.u8_of(me, pContact, other) == 0) {
                const int mask = (1 << me) | (1 << other);
                for (int s = num_stars - 1; s >= 0; --s) {
                    if (info[static_cast<std::size_t>(s) * kAiStarInfo] != 0 &&
                        (a.range_ext[static_cast<std::size_t>(s)] & mask) == mask) {
                        seen = true;
                        break;
                    }
                }
            } else {
                seen = true;
                inc(me * kAiEmpireInfo + 10);
            }
            if (seen) {
                inc(me * kAiEmpireInfo + 0xC);
                inf[static_cast<std::size_t>(me * kAiEmpireInfo + 0xE + other)] = 1;
            }
        }
    }
    for (int c = ncol - 1; c >= 0; --c) {
        const int o = col.i8(c, 0);
        if (o != -1) {
            inc(o * kAiEmpireInfo);
            if (st.mask_has(star_of(c), 0x2A, o)) {
                inc(o * kAiEmpireInfo + 4);
            }
        }
    }
    int most = 0;
    for (int p = 0; p < npl; ++p) {
        most = std::max(most, a.empire_s16(p, 0) & 0xFFFF);
    }
    for (int p = 0; p < npl; ++p) {
        const int have = (inf[static_cast<std::size_t>(p * kAiEmpireInfo)] |
                          (inf[static_cast<std::size_t>(p * kAiEmpireInfo + 1)] << 8)) &
                         0xFFFF;
        const int v = (most - have) & 0xFFFF;
        inf[static_cast<std::size_t>(p * kAiEmpireInfo + 2)] = static_cast<std::uint8_t>(v & 0xFF);
        inf[static_cast<std::size_t>(p * kAiEmpireInfo + 3)] = static_cast<std::uint8_t>(v >> 8);
    }

    // offers of beaten empires: used and cleared before (`give_up_beaten_stars`); alone, the pass only clears them
    for (int p = npl - 1; p >= 0; --p) {
        for (int s = num_stars - 1; s >= 0; --s) {
            if (layout_of(s_.players).is_handed_over(st.i8_of(s, 0x67, p))) {
                st.w8_of(s, 0x67, p, 0xFF);
            }
        }
    }
    for (int s = 0; s < num_stars; ++s) {
        st.set_mask(s, 0x34, 0);
    }
    planet_worth_pass();
    OPENMOO2_LOG_TRACE("sim", "ai data: pass done for {} empires, {} colonies, {} ships, {} stars", npl, ncol,
                       s_.num_ships, num_stars);
}

}  // namespace openmoo2::sim
