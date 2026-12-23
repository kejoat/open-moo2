// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The people of a colony in a game with 13 empires (#434): the same colonies give the same results whether they are
// kept in the original's records or in the wide ones, and an empire 12 lives as an empire 0 does.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <set>
#include <span>
#include <string>

#include "economy_support.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/empire_layout.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

constexpr int kPops = 0x0A, kWords = 0x0C, kWordCount = 42, kGrowth = 0xC8, kBuildings = 0x136;

// Where the empires 0..7 of the narrow state live in the wide one.
using Places = std::array<int, 8>;
constexpr Places kSame{0, 1, 2, 3, 4, 5, 6, 7};

// The number of a kind of people in the wide layout.
int wide_kind(int kind, const Places& to) {
    return kind < 8 ? to[static_cast<std::size_t>(kind)] : kind < 10 ? kind - 8 + kLayout13.android() : kind;
}

// A people word in the wide layout: another kind, another home empire, the rest as it is.
std::uint32_t wide_word(std::uint32_t w, const Places& to) {
    if (w == 0) {
        return 0;
    }
    return (w & ~(0xFU | kLayout13.home)) | static_cast<std::uint32_t>(wide_kind(EmpireLayout::kind_of(w), to)) |
           kLayout13.home_bits(to[static_cast<std::size_t>(kLayout8.home_of(w))]);
}

// Copies a table into one with wide records; the fields per empire keep their entries, moved to the empires' places.
RecordTable widened(const RecordTable& t, int size, int count, std::span<const wide::Array> arrays,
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
EconomyState wide_state(const EconomyState& s, const Places& to, int players) {
    EconomyState w = s;
    w.num_players = players;
    w.colonies = widened(s.colonies, wide::kColony, s.colonies.count(), wide::kColonyArrays, std::array<int, 0>{}, to);
    for (int c = 0; c < s.colonies.count(); ++c) {
        if (const int owner = s.colonies.i8(c, 0); owner >= 0 && owner < 8) {
            w.colonies.w8(c, 0, to[static_cast<std::size_t>(owner)]);
        }
        for (int k = 0; k < kWordCount; ++k) {
            w.colonies.w32(c, kWords + 4 * k, wide_word(s.colonies.u32(c, kWords + 4 * k), to));
        }
    }
    w.stars = widened(s.stars, wide::kStar, s.stars.count(), wide::kStarArrays, wide::kStarMasks, to);
    const RecordTable players_there =
        widened(s.players, wide::kPlayer, s.players.count(), wide::kPlayerArrays, wide::kPlayerMasks, to);
    w.players = RecordTable(wide::kPlayer, wide::kSlots);
    for (int p = 0; p < s.players.count(); ++p) {
        for (int b = 0; b < wide::kPlayer; ++b) {
            w.players.w8(to[static_cast<std::size_t>(p)], b, players_there.u8(p, b));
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

// Every byte of the colonies, players and stars is that of the narrow state, moved to its place. The empires from
// `empires` on are left out: those that only the wide game has.
void expect_same(const EconomyState& narrow, const EconomyState& got, const Places& to, int empires,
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
    CHECK(got.faults() == 0);
}

// One turn of the economy: what the colonies make and use up, then what changes.
void one_turn(EconomyState& s, const EconomyRules& rules) {
    Economy econ(s, rules);
    econ.all_colony_calculations();
    econ.apply_all_colony_changes();
}

}  // namespace

TEST_CASE("people with 13 empires: the generated economy cases give the same in wide records", "[economy][empires]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        EconomyState narrow = make_state(c);
        EconomyState wide = wide_state(narrow, kSame, narrow.num_players);
        for (int turn = 0; turn < 3; ++turn) {
            one_turn(narrow, rules);
            one_turn(wide, rules);
            expect_same(narrow, wide, kSame, 8, std::string(c.name) + " turn " + std::to_string(turn));
        }
    }
}

TEST_CASE("people with 13 empires: every kind lives with the home empire 12", "[economy][empires]") {
    const EconomyRules rules = classic_economy_rules();
    constexpr Places kHigh{12, 11, 10, 9, 8, 7, 6, 5};
    const economy_cases::Case& basic = economy_cases::all().front();
    // Own people, foreign ones (free and conquered), androids and natives, fed and hungry. The table of races is
    // walked in another order here, so only one race may grow enough for a birth.
    int android_losses = 0;
    int native_losses = 0;
    int foreign_losses = 0;
    for (const int food : {0, 1, 3, -1}) {  // -1: no food, no factories and nobody who works in one
        for (const int kind : {0, 1, 8, 9}) {
            EconomyState narrow = make_state(basic);
            narrow.colonies.w8(0, kPops, 6);
            for (int k = 0; k < 6; ++k) {
                const int who = k < 3 ? 0 : kind;
                const std::uint32_t job = who == 9 ? 0U : static_cast<std::uint32_t>(food < 0 ? 2 : k % 3) << 7;
                const std::uint32_t conquered = who == 1 && k == 5 ? 0x400U : 0U;
                narrow.colonies.w32(0, kWords + 4 * k, 0x200U | job | conquered | static_cast<std::uint32_t>(who));
            }
            narrow.planets.w8(0, 0x0B, std::max(food, 0));
            for (int b = 0; food < 0 && b < 49; ++b) {
                narrow.colonies.w8(0, kBuildings + b, 0);
            }
            EconomyState wide = wide_state(narrow, kHigh, 13);
            Economy a(narrow, rules);
            Economy b(wide, rules);
            a.all_colony_calculations();
            b.all_colony_calculations();
            android_losses += narrow.colonies.i16(0, kGrowth + 2 * 8) < 0 ? 1 : 0;
            native_losses += narrow.colonies.i16(0, kGrowth + 2 * 9) < 0 ? 1 : 0;
            foreign_losses += narrow.colonies.i16(0, kGrowth + 2 * 1) < 0 ? 1 : 0;
            expect_same(narrow, wide, kHigh, narrow.num_players,
                        "kind " + std::to_string(kind) + ", food " + std::to_string(food));
            CHECK(a.colony_race_max_pop(0, kind) == b.colony_race_max_pop(0, wide_kind(kind, kHigh)));
            CHECK(a.max_population(0, 0) == b.max_population(0, 12));
            CHECK(a.job_breakdown(0, 0).natives == b.job_breakdown(0, 0).natives);
            CHECK(a.job_breakdown(0, 1).androids == b.job_breakdown(0, 1).androids);
            a.apply_colony_changes(0);
            b.apply_colony_changes(0);
            CHECK(narrow.colonies.u8(0, kPops) == wide.colonies.u8(0, kPops));
            // Hungry races lose their people in the order of their numbers, so only the order may differ.
            std::multiset<std::uint32_t> want;
            std::multiset<std::uint32_t> got;
            for (int k = 0; k < narrow.colonies.u8(0, kPops); ++k) {
                want.insert(wide_word(narrow.colonies.u32(0, kWords + 4 * k), kHigh));
                got.insert(wide.colonies.u32(0, kWords + 4 * k));
            }
            CHECK(want == got);
            CHECK(wide.faults() == 0);
        }
    }
    // Every kind went hungry at least once, or the comparison above would prove nothing.
    CHECK(android_losses > 0);
    CHECK(native_losses > 0);
    CHECK(foreign_losses > 0);
}
