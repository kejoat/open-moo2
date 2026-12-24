// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A state of a game with 8 empires moved into the records of a game with 13 (#434), and the comparison of the two.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <span>
#include <string>

#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim::test {

// Where the empires 0..7 of the narrow state live in the wide one.
using Places = std::array<int, 8>;
inline constexpr Places kSame{0, 1, 2, 3, 4, 5, 6, 7};

// The number of a kind of people in the wide layout.
inline int wide_kind(int kind, const Places& to) {
    return kind < 8 ? to[static_cast<std::size_t>(kind)] : kind < 10 ? kind - 8 + kLayout13.android() : kind;
}

// A people word in the wide layout: another kind, another home empire, the rest as it is.
inline std::uint32_t wide_word(std::uint32_t w, const Places& to, bool lives = false) {
    if (w == 0 && !lives) {
        return 0;
    }
    return (w & ~(0xFU | kLayout13.home)) | static_cast<std::uint32_t>(wide_kind(EmpireLayout::kind_of(w), to)) |
           kLayout13.home_bits(to[static_cast<std::size_t>(kLayout8.home_of(w))]);
}

// Copies a table into one with wide records; the fields per empire keep their entries, moved to the empires' places.
inline RecordTable widened(const RecordTable& t, int size, int count, std::span<const wide::Array> arrays,
                           std::span<const int> masks, const Places& to) {
    RecordTable out(size, count);
    for (int r = 0; r < std::min(t.count(), count); ++r) {
        for (int b = 0; b < t.record_size(); ++b) {
            out.w8(r, b, t.u8(r, b));
        }
        for (const wide::Array& a : arrays) {
            for (int e = 0; e < a.kept; ++e) {  // first empty, then every entry at its place
                for (int b = 0; b < a.size; ++b) {
                    out.w8(r, a.offset + e * a.size + b, 0);
                }
            }
            for (int e = 0; e < a.kept; ++e) {
                const int at = wide_kind(e, to);
                if (a.size == 1) {
                    out.w8_of(r, a.offset, at, t.u8_of(r, a.offset, e));
                } else if (a.size == 2) {
                    out.w16_of(r, a.offset, at, t.u16_of(r, a.offset, e));
                } else {
                    out.w32_of(r, a.offset, at, t.u32_of(r, a.offset, e));
                }
            }
        }
        for (const int m : masks) {
            int bits = 0;
            for (int e = 0; e < 8; ++e) {
                bits |= t.mask_has(r, m, e) ? 1 << to[static_cast<std::size_t>(e)] : 0;
            }
            out.set_mask(r, m, bits);
        }
    }
    return out;
}

// The state in the wide layout, the empires at `to`.
inline EconomyState wide_state(const EconomyState& s, const Places& to, int players) {
    EconomyState w = s;
    w.num_players = players;
    w.colonies = widened(s.colonies, wide::kColony, s.colonies.count(), wide::kColonyArrays, std::array<int, 0>{}, to);
    for (int c = 0; c < s.colonies.count(); ++c) {
        if (const int owner = s.colonies.i8(c, 0); owner >= 0 && owner < 8) {
            w.colonies.w8(c, 0, to[static_cast<std::size_t>(owner)]);
        }
        for (int k = 0; k < 42; ++k) {
            // A word 0 is an empty place, or a person of empire 0 without any mark when the colony has so many people.
            const bool lives = k < s.colonies.u8(c, 0x0A);
            w.colonies.w32(c, 0x0C + 4 * k, wide_word(s.colonies.u32(c, 0x0C + 4 * k), to, lives));
        }
    }
    w.stars = widened(s.stars, wide::kStar, s.stars.count(), wide::kStarArrays, wide::kStarMasks, to);
    for (int star = 0; star < s.stars.count(); ++star) {  // +0x67: promised to an empire, or handed over to it
        for (int e = 0; e < 8; ++e) {
            const int mark = s.stars.u8_of(star, 0x67, e);
            const int who = mark < 8 ? mark : mark - kLayout8.promise_base;
            if (mark < 16) {
                const int there = to[static_cast<std::size_t>(who)];
                w.stars.w8_of(star, 0x67, to[static_cast<std::size_t>(e)],
                              mark < 8 ? there : kLayout13.handed_over(there));
            }
        }
    }
    for (int star = 0; star < s.stars.count(); ++star) {  // +0x28: what an empire found there; +0x37: who holds it
        if (const int special = s.stars.u8(star, 0x28); EmpireLayout::is_find(special)) {
            const int who = kLayout8.finder(special);
            if (who < 8) {
                w.stars.w8(star, 0x28, kLayout13.find_mark(special - who, to[static_cast<std::size_t>(who)]));
            }
        }
        for (int e = 0; e < 13; ++e) {  // +0x2B: whose ships lock the colonies of empire e in
            w.stars.set_star_mask_of(star, e, 0);
        }
        for (int e = 0; e < 8; ++e) {
            int bits = 0;
            for (int q = 0; q < 8; ++q) {
                bits |= ((s.stars.star_mask_of(star, e) >> q) & 1) != 0 ? 1 << to[static_cast<std::size_t>(q)] : 0;
            }
            w.stars.set_star_mask_of(star, to[static_cast<std::size_t>(e)], bits);
        }
        if (const int holder = s.stars.u8(star, 0x37); holder < 8) {
            w.stars.w8(star, 0x37, to[static_cast<std::size_t>(holder)]);
        }
    }
    const RecordTable players_there =
        widened(s.players, wide::kPlayer, s.players.count(), wide::kPlayerArrays, wide::kPlayerMasks, to);
    w.players = RecordTable(wide::kPlayer, wide::kSlots);
    for (int p = 0; p < s.players.count(); ++p) {
        for (int b = 0; b < wide::kPlayer; ++b) {
            w.players.w8(to[static_cast<std::size_t>(p)], b, players_there.u8(p, b));
        }
        if (const int who = s.players.u8(p, 0x204); who < 8) {  // who attacked the empire last
            w.players.w8(to[static_cast<std::size_t>(p)], 0x204, to[static_cast<std::size_t>(who)]);
        }
    }
    for (int l = 0; l < s.leaders.count(); ++l) {
        if (const int e = s.leaders.u8(l, 0x3A); e < 8) {
            w.leaders.w8(l, 0x3A, to[static_cast<std::size_t>(e)]);
        }
    }
    for (int i = 0; i < s.ships.count(); ++i) {
        for (const int off : {0x5D, 0x63}) {
            if (const int e = s.ships.u8(i, off); e < 8) {
                w.ships.w8(i, off, to[static_cast<std::size_t>(e)]);
            } else if (e < 15) {
                w.ships.w8(i, off, e - 8 + kLayout13.special_base);
            }
        }
    }
    return w;
}

// The state with records for 13 empires; the numbers without an empire of the case are out of the game.
inline EconomyState moved_state(const EconomyState& s, const Places& to, int players) {
    EconomyState w = wide_state(s, to, 13);
    for (int p = 0; p < 13; ++p) {
        if (std::find(to.begin(), to.begin() + players, p) == to.begin() + players) {
            w.players.w8(p, 0x24, 1);
        }
    }
    return w;
}

// Every byte of the colonies, players and stars is that of the narrow state, moved to its place. The empires from
// `empires` on are left out: those that only the wide game has.
inline void expect_same(const EconomyState& narrow, const EconomyState& got, const Places& to, int empires,
                        const std::string& tag) {
    const EconomyState want = wide_state(narrow, to, got.num_players);
    const auto compare = [&](const char* name, const RecordTable& a, const RecordTable& b) {
        REQUIRE(a.bytes().size() == b.bytes().size());
        const auto size = static_cast<std::size_t>(a.record_size());
        for (std::size_t i = 0; i < a.bytes().size(); ++i) {
            const auto r = static_cast<int>(i / size);
            const auto end = to.begin() + empires;
            if (a.bytes()[i] != b.bytes()[i] &&
                (a.record_size() != wide::kPlayer || std::find(to.begin(), end, r) != end)) {
                FAIL_CHECK(tag << ": " << name << " " << i / size << " byte " << i % size << ": " << int{a.bytes()[i]}
                               << " expected, got " << int{b.bytes()[i]});
                return;
            }
        }
    };
    compare("colony", want.colonies, got.colonies);
    compare("player", want.players, got.players);
    compare("star", want.stars, got.stars);
    CHECK(narrow.rng.seed() == got.rng.seed());
    CHECK(got.faults() == narrow.faults());  // some generated cases read outside a table, as the original would
}

}  // namespace openmoo2::sim::test
