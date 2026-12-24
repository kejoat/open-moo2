// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The people of a colony in a game with 13 empires (#434): the same colonies give the same results whether they are
// kept in the original's records or in the wide ones, and an empire 12 lives as an empire 0 does.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <set>
#include <string>

#include "economy_support.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "wide_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

constexpr int kPops = 0x0A, kWords = 0x0C, kGrowth = 0xC8, kBuildings = 0x136;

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
