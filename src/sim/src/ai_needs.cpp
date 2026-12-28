// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The AI's empire needs (docs/re/ai-colonies.md section 6b, model original/tools/ai_needs.py): from the ships of every
// empire and the data pass tables, how many warships, transports, spies, colony ships and freight groups it wants.
#include <algorithm>
#include <array>

#include "ai_internal.hpp"
#include "economy_internal.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {
using namespace aiu;

// The needs table is bytes at the original's addresses; these read and write it, outside it reads 0.
int AiNeeds::u8(int a) const {
    const int i = a - kAiNeedsBase;
    return (i < 0 || i >= static_cast<int>(m.size())) ? 0 : m[static_cast<std::size_t>(i)];
}

void AiNeeds::w8(int a, std::int64_t v) {
    const int i = a - kAiNeedsBase;
    if (i >= 0 && i < static_cast<int>(m.size())) {
        m[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v & 0xFF);
    }
}

void AiNeeds::count8(int a, std::int64_t v, bool whole) {
    w8(a, whole ? std::min<std::int64_t>(v, 0xFF) : v);
}

int AiNeeds::i32(int a) const {
    std::uint32_t v = 0;
    for (int k = 3; k >= 0; --k) {
        v = (v << 8) | static_cast<std::uint32_t>(u8(a + k));
    }
    return static_cast<std::int32_t>(v);
}

void AiNeeds::w32(int a, std::int64_t v) {
    const auto u = static_cast<std::uint32_t>(static_cast<std::uint64_t>(v) & 0xFFFFFFFFU);
    for (int k = 0; k < 4; ++k) {
        w8(a + k, (u >> (8 * k)) & 0xFF);
    }
}

// The worst open conflict of p: 0 none, 3 war.
int Ai::war_level(int p) const {
    int level = 0;
    for (int j = s_.num_players - 1; j >= 0; --j) {
        if (j != p && s_.players.u8_of(p, pContact, j) != 0) {
            const int t = s_.players.u8_of(p, pTreaty, j);
            if (t == 4 && level == 0) {
                level = 1;
            } else if (t == 5 && level < 2) {
                level = 2;
            } else if (t == 6 && level < 3) {
                level = 3;
            }
        }
    }
    return level;
}

// A ship's strength averaged over the foes it may meet, pulled towards the weakest human.
int Ai::mean_ship_strength(const WordTable& strengths, int ship) const {
    PerSlot by_foe{};
    const AiRows rows{layout_of(s_.players).slots};
    for (int k = 0; k < rows.slots; ++k) {
        const std::size_t i = rows.at(ship, k);
        by_foe[static_cast<std::size_t>(k)] = i < strengths.size() ? strengths[i] : 0;
    }
    return mean_strength(by_foe, s_.ships.i8(ship, 0x63));
}

// The same for a ship that is still in the yard: its strength is not in the table of the data pass, so it is worked out
// here from its design (#1737). The ships' table stays as it is.
int Ai::ordered_ship_strength(int ship) {
    if (env_ == nullptr || env_->design == nullptr || env_->crew == nullptr) {
        return 0;
    }
    sync_design(true);
    PerSlot by_foe{};
    const int owner = s_.ships.i8(ship, 0x63);
    for (int k = 0; k < s_.num_players; ++k) {
        if (k != owner && s_.players.u8(k, 0x24) == 0) {
            by_foe[static_cast<std::size_t>(k)] = strength_vs_ships(ship, k) & 0xFFFF;
        }
    }
    return mean_strength(by_foe, owner);
}

// The strength of a ship as the plans add it up: the original cuts it to a signed word, so above 32,767 it is below
// zero (#1735).
int Ai::planned_strength(int strength) const {
    return r_.fix_strong_ships ? strength & 0xFFFF : s16(strength & 0xFFFF);
}

int Ai::mean_strength(const PerSlot& by_foe, int owner) const {
    const auto& pl = s_.players;
    const auto st = [&by_foe](int k) -> std::int64_t { return by_foe[static_cast<std::size_t>(k)]; };
    if (data_.empire_s16(owner, 0xC) == 0) {
        std::int64_t n = 0;
        std::int64_t tot = 0;
        for (int k = s_.num_players - 1; k >= 0; --k) {
            if (k != owner && pl.u8(k, 0x24) == 0 && pl.u8(k, econ::pKind) == 100) {
                ++n;
                tot += st(k);
            }
        }
        return static_cast<int>(n != 0 ? tot / n : 0);
    }
    std::int64_t n_h = 0;
    std::int64_t n_a = 0;
    std::int64_t sum_h = 0;
    std::int64_t sum_a = 0;
    std::int64_t min_h = 0xFFFFFFFFLL;
    std::int64_t min_a = 0xFFFFFFFFLL;
    for (int k = s_.num_players - 1; k >= 0; --k) {
        if (k != owner && pl.u8(k, 0x24) == 0 && data_.knows(owner, k)) {
            const std::int64_t v = st(k);
            if (pl.u8(k, econ::pKind) == 100) {
                sum_h += v;
                min_h = std::min(min_h, v);
                ++n_h;
            } else {
                sum_a += v;
                min_a = std::min(min_a, v);
                ++n_a;
            }
        }
    }
    if (n_h == 0) {
        return static_cast<int>(n_a != 0 ? sum_a / n_a : 0);
    }
    if (n_a == 0) {
        return static_cast<int>(sum_h / n_h);
    }
    if (min_h <= min_a) {
        const std::int64_t w = econ::pick(r_.strength_bias, s_.difficulty);
        return static_cast<int>((min_h * w + min_a) / (w + 1));
    }
    return static_cast<int>(min_a);
}

// What one empire wants, measured against the others it compares itself with.
void Ai::compute_needs(AiNeeds& nm, int p) {
    auto& pl = s_.players;
    const int n = s_.num_players;
    const int b16 = pl.u8(p, econ::pKind) == 1 ? 1 : 0;
    std::int64_t count = 0;
    std::int64_t sum_tr = 0;
    std::int64_t max_tr = 0;
    std::int64_t sum_str = 0;
    std::int64_t max_str = 0;
    std::int64_t max_sp = 0;
    std::int64_t max_c8 = 0;
    int max_size = 0;
    for (int k = n - 1; k >= 0; --k) {
        if (k == p) {
            continue;
        }
        if (!((data_.empire_s16(p, 0xC) == 0 && pl.u8(k, econ::pKind) == 100) || data_.knows(p, k))) {
            continue;
        }
        const int tr = nm.u8(AiNeeds::transports(k));
        sum_tr += tr;
        ++count;
        max_tr = std::max<std::int64_t>(max_tr, tr);
        const int st = nm.i32(AiNeeds::strength(k));
        sum_str += st;
        max_str = std::max<std::int64_t>(max_str, st);
        max_sp = std::max<std::int64_t>(max_sp, nm.u8(AiNeeds::spies(k)));
        max_c8 = std::max<std::int64_t>(max_c8, nm.i32(AiNeeds::ships(k) + 0x34));
        for (int j = 8; j >= 0; --j) {
            if (nm.i32(AiNeeds::ships(k) + 4 * j) != 0 && max_size < j) {
                max_size = j;
            }
        }
    }
    const int rec = AiNeeds::ships(p);
    const int own = AiNeeds::strength(p);
    const int info_c = data_.empire_s16(p, 0xC);
    nm.w32(rec + 0x24, max_size + 1);
    if (max_str < nm.i32(own) || info_c == 0) {
        nm.add32(rec + 0x24, b16 + static_cast<std::int64_t>(s_.rng.rnd(2)) - 1);
    }
    if (count == 0) {
        count = 1;
    }
    // Transports, only with a tech that uses them and ships to escort.
    const int tneed = AiNeeds::transports(p) + 1;
    nm.w8(tneed, 0);
    if (pl.u8(p, 0x1D4) == 3 && nm.i32(rec + 0x34) > 1) {
        const std::int64_t q = tdiv(data_.empire_s16(p, 0) + 2, 3);
        const std::int64_t want = tdiv(tdiv(sum_tr, count) + max_tr + 1, 2);
        const std::int64_t mine = nm.u8(AiNeeds::transports(p));
        if (mine < want) {
            nm.w8(tneed, want - mine);
        }
        if (info_c > 0) {
            const std::int64_t t = info_c + b16 + isqrt(data_.empire_s16(p, 0));
            if (mine < t && nm.u8(tneed) < t - mine) {
                nm.w8(tneed, t - mine);
            }
        }
        if (mine >= 0x14) {
            nm.w8(tneed, 0);
        } else if (nm.u8(tneed) > q) {
            nm.w8(tneed, q);
            if (info_c == 0) {
                nm.w8(tneed, nm.u8(tneed) >> 2);
            }
        }
        if (nm.u8(tneed) > 1 && pl.i16(p, 0x3A) < pl.i16(p, 0x3C)) {
            nm.w8(tneed, 1);
        }
    }
    // Warship strength: up to the others', cut down by money and peace.
    const std::int64_t goal = b16 != 0 ? max_str : tdiv(tdiv(sum_str, count) + max_str + 1, 2);
    const int need = own + 8;
    nm.w32(need, 0);
    if (goal > nm.i32(own)) {
        nm.w32(need, goal - nm.i32(own));
        if (info_c == 0) {
            nm.w32(need, tdiv(nm.i32(need), 2));
        }
    }
    const int bc_net = pl.i16(p, 0xB2);
    const auto treasury = static_cast<std::int32_t>(pl.u32(p, 0x32));
    if (nm.i32(need) == 0 || pl.i16(p, 0x3A) > pl.i16(p, 0x3C)) {
        if (info_c > 0 && s_.rng.rnd(static_cast<std::uint32_t>(10 - b16)) == 1) {
            nm.add32(need, b16 * 4 + 1);
        }
    } else {
        if (treasury < 0x32 || bc_net < 0x32) {
            nm.w32(need, 0);
        } else if (bc_net < 0x400) {
            nm.w32(need, tdiv(static_cast<std::int64_t>(isqrt(bc_net)) * nm.i32(need), 32));
            if (war_level(p) == 0) {
                nm.w32(need, tdiv(isqrt(nm.i32(need)), 16));
            }
        }
    }
    if (bc_net >= 0x400) {
        if (nm.i32(need) < 10 && nm.i32(rec + 0x30) != 0) {
            std::int64_t x = tdiv(nm.i32(own + 4), nm.i32(rec + 0x30));
            const int ds = pl.i16(p, 0x3A);
            const int m = nm.i32(rec + 0x2C);
            x = m < ds ? x * (ds - m) : tdiv(x * bc_net, 15);
            nm.w32(need, x);
        }
    } else if (max_c8 < nm.i32(rec + 0x34)) {
        nm.w32(need, tdiv(nm.i32(need) * max_c8, nm.i32(rec + 0x34)));
    }
    // Spies: match the others, more by the spy pick and chance, within the room left.
    const int sneed = AiNeeds::spies(p) + 1;
    nm.w8(sneed, 0);
    if (nm.i32(own) > 0) {
        const int room = 0x3F - (pl.u8_of(p, 0xE57, p) & 0x3F);
        if (data_.empire_s16(p, 0xA) > 0 && room > 0) {
            const int mine = nm.u8(AiNeeds::spies(p));
            if (mine < max_sp) {
                nm.w8(sneed, max_sp - mine);
            }
            // Up to two more. With fix.ai.spy_groups the sums reach 255, and the wish stays there instead of beginning
            // again at 0 (#1738).
            const bool to_the_end = r_.whole_numbers || r_.fix_spy_groups;
            if (mine < max_sp + 2) {
                if (static_cast<int>(s_.rng.rnd(100)) <= pl.i8(p, 0x8A8)) {
                    nm.count8(sneed, nm.u8(sneed) + 1, to_the_end);
                }
            }
            if (pl.u8(p, econ::pKind) == 0 && s_.rng.rnd(2) == 1) {
                nm.count8(sneed, nm.u8(sneed) + 1, to_the_end);
            }
            if (nm.u8(sneed) != 0) {
                const int spy_bonus = pl.i8(p, 0x8A8) > 0 ? 1 : 0;
                if ((spy_bonus * 2 + 2) * data_.empire_s16(p, 0xA) < mine) {
                    if (nm.u8(sneed) > 1) {
                        nm.w8(sneed, isqrt(nm.u8(sneed)));
                    } else {
                        nm.w8(sneed, (pl.i8(p, 0x8A8) > 0 || s_.rng.rnd(4) == 1) ? 1 : 0);
                    }
                }
                if (room < nm.u8(sneed)) {
                    nm.w8(sneed, room);
                }
            }
        }
    }
    // Colony ships and freighter groups.
    if (nm.u8(AiNeeds::colony_ships(p)) == 0) {
        nm.w8(AiNeeds::colony_ships(p) + 1, 1);
    }
    // With the longer tables the shortfall fills all 16 bits and may ask for more groups than a byte holds (#1770).
    const bool longer = econ::longer_table(s_.ships);
    const int spare = pl.i16(p, 0x38) - nm.u8(AiNeeds::colony_ships(p) + 2);
    const int v = longer ? spare : s16(spare);
    nm.w8(AiNeeds::wanted_freight(p), 0);
    if (v < 0) {
        nm.count8(AiNeeds::wanted_freight(p), tdiv(4 - v, 5), longer || r_.whole_numbers);
    }
    OPENMOO2_LOG_TRACE("sim", "ai needs: empire {}: transports {}, warship strength {}, spies {}, freighters {}", p,
                       nm.u8(tneed), nm.i32(need), nm.u8(sneed), nm.u8(AiNeeds::wanted_freight(p)));
}

// Counts every empire's ships and spies, then the needs of each.
AiNeeds Ai::compute_empire_needs(const WordTable& strengths) {
    AiNeeds nm;
    // The strength in the yards by owner, for the owner's own plan only: nobody else can know it (#1737).
    std::array<std::int64_t, wide::kSlots> on_order{};
    const auto& sh = s_.ships;
    const auto& pl = s_.players;
    for (int i = s_.num_ships - 1; i >= 0; --i) {
        const int mode = sh.i8(i, 0x64);
        const int owner = sh.i8(i, 0x63);
        if (!(mode < 5 || mode == 6) || !layout_of(s_.players).empire(owner)) {
            continue;
        }
        const int kind = sh.u8(i, 0x11);
        const int hull = sh.u8(i, 0x10);
        if (kind == 0) {
            const bool ordered = mode == 6 && r_.fix_ships_on_order;
            const int s = ordered ? 0 : planned_strength(mean_ship_strength(strengths, i));
            if (ordered) {
                // Worked out here and never negative: it needs no fix.ai.strong_ships to be read (#1737).
                on_order[static_cast<std::size_t>(owner)] += ordered_ship_strength(i);
            }
            nm.add32(AiNeeds::strength(owner), s);
            if (mode != 6) {
                nm.add32(AiNeeds::strength(owner) + 4, s);
            }
            nm.add32(AiNeeds::ships(owner) + 4 * hull, 1);
            nm.add32(AiNeeds::ships(owner) + 0x34, econ::pick(r_.hull_weight, hull));
            nm.add32(AiNeeds::ships(owner) + 0x2C, hull + 1);
            nm.add32(AiNeeds::ships(owner) + 0x28, 1);
            if (mode != 6) {
                nm.add32(AiNeeds::ships(owner) + 0x30, hull + 1);
            }
        } else if (kind < 2) {
            nm.count8(AiNeeds::colony_ships(owner), nm.u8(AiNeeds::colony_ships(owner)) + 1, r_.whole_numbers);
            if (mode == 1 || mode == 2) {
                nm.count8(AiNeeds::colony_ships(owner) + 2, nm.u8(AiNeeds::colony_ships(owner) + 2) + 1,
                          r_.whole_numbers);
            }
        } else if (kind < 3) {
            nm.count8(AiNeeds::transports(owner), nm.u8(AiNeeds::transports(owner)) + 1, r_.whole_numbers);
        }
    }
    for (int p = s_.num_players - 1; p >= 0; --p) {
        for (int k = s_.num_players - 1; k >= 0; --k) {
            const int spies = nm.u8(AiNeeds::spies(p)) + (pl.u8_of(p, 0xE57, k) & 0x3F);
            nm.w8(AiNeeds::spies(p), r_.fix_spy_groups ? std::min(spies, 0xFF) : spies);
        }
    }
    for (int p = s_.num_players - 1; p >= 0; --p) {
        nm.add32(AiNeeds::strength(p), on_order[static_cast<std::size_t>(p)]);
        compute_needs(nm, p);
        nm.add32(AiNeeds::strength(p), -on_order[static_cast<std::size_t>(p)]);
    }
    for (int p = s_.num_players - 1; p >= 0; --p) {
        nm.add32(AiNeeds::strength(p), on_order[static_cast<std::size_t>(p)]);  // the planner reads the whole
    }
    return nm;
}

}  // namespace openmoo2::sim
