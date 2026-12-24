// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The codes that depend on the number of empires (#434): layout 1 gives the original's numbers for every byte, layout 2
// keeps 13 empires, the special owners and the two other kinds of people apart, and a number outside is reported.
#include "openmoo2/sim/empire_layout.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <source_location>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"

using namespace openmoo2::sim;
namespace olog = openmoo2::log;

namespace {

// The reports in the log's memory that name the empire number.
int reports_of(int empire) {
    const std::vector<std::string> lines = olog::recent_lines();
    const std::string wanted = "empire number " + std::to_string(empire) + " outside";
    return static_cast<int>(
        std::ranges::count_if(lines, [&](const std::string& s) { return s.find(wanted) != std::string::npos; }));
}

}  // namespace

TEST_CASE("empire layout: layout 1 has the original's owner codes", "[sim][empires]") {
    const EmpireLayout& lay = kLayout8;
    for (int o = -128; o < 256; ++o) {
        INFO("owner " << o);
        CHECK(lay.empire(o) == (o >= 0 && o < 8));
        CHECK(lay.special(o) == (o >= 8));
        CHECK(lay.from_guardian(o) == (o > 8));
        CHECK(lay.from_monsters(o) == (o > 9));
        CHECK(lay.monster(o) == (o >= 10 && o <= 14));
        CHECK(lay.is(SpecialOwner::invaders, o) == (o == 8));
        CHECK(lay.is(SpecialOwner::guardian, o) == (o == 9));
        CHECK(lay.is(SpecialOwner::monster_4, o) == (o == 13));
        CHECK(lay.is_handed_over(o) == (o > 7));
    }
    CHECK(lay.code(SpecialOwner::monster_5) == 14);
    CHECK(lay.monster_kind(12) == 2);
    CHECK(lay.handed_over(3) == 11);
}

TEST_CASE("empire layout: layout 1 reads and writes the original's people words", "[sim][empires]") {
    const EmpireLayout& lay = kLayout8;
    CHECK(lay.android() == 8);
    CHECK(lay.native() == 9);
    CHECK(lay.people_kinds() == 10);
    for (std::uint32_t w = 0; w < 0x1000; ++w) {
        if (EmpireLayout::kind_of(w) != static_cast<int>(w & 0xF) || lay.home_of(w) != static_cast<int>((w >> 4) & 7)) {
            FAIL("word " << w);
        }
    }
    for (int e = 0; e < 8; ++e) {
        CHECK(lay.home_bits(e) == static_cast<std::uint32_t>(e) << 4);
        CHECK(lay.bit(e) == 1 << e);
    }
}

TEST_CASE("empire layout: with 13 empires no two codes are the same", "[sim][empires]") {
    const EmpireLayout& lay = kLayout13;
    std::set<int> owners;
    std::set<int> kinds;
    std::set<int> bits;
    std::set<int> marks;
    for (int e = 0; e < 13; ++e) {
        INFO("empire " << e);
        CHECK(lay.empire(e));
        CHECK_FALSE(lay.special(e));
        CHECK_FALSE(lay.is_handed_over(e));
        CHECK(lay.people_of_empire(e));
        CHECK(lay.home_of(lay.home_bits(e)) == e);
        CHECK((lay.home_bits(e) & ~lay.home) == 0);
        // Neither kind (0..3), job (7, 8), working (9) nor conquered (10) is touched.
        CHECK((lay.home_bits(e) & 0x78F) == 0);
        owners.insert(e);
        kinds.insert(e);
        bits.insert(lay.bit(e));
        marks.insert({e, lay.handed_over(e)});
        CHECK(lay.is_handed_over(lay.handed_over(e)));
    }
    for (int k = 0; k < kSpecialOwners; ++k) {
        const int code = lay.code(static_cast<SpecialOwner>(k));
        owners.insert(code);
        CHECK(lay.special(code));
        CHECK_FALSE(lay.empire(code));
        CHECK(code <= 127);  // still positive as a signed byte
        CHECK((code & 15) == kLayout8.code(static_cast<SpecialOwner>(k)));
        CHECK(lay.special_index(code) == k);
        CHECK(lay.monster(code) == (k >= 2));
    }
    kinds.insert({lay.android(), lay.native()});
    CHECK(owners.size() == 13 + 7);
    CHECK(kinds.size() == 15);
    CHECK(*kinds.rbegin() <= 15);  // four bits of the word
    CHECK(bits.size() == 13);
    CHECK(marks.size() == 26);
    CHECK_FALSE(lay.people_of_empire(lay.android()));
}

TEST_CASE("empire layout: every side has a bit of its own in a mask of all sides", "[sim][empires]") {
    for (int side = 0; side < 15; ++side) {  // layout 1: the owner code itself
        CHECK(kLayout8.side_index(side) == side);
        CHECK(kLayout8.side_at(side) == side);
    }
    for (const EmpireLayout& lay : {kLayout8, kLayout13}) {
        std::uint32_t all = 0;
        for (int n = 0; n < lay.sides(); ++n) {
            const int side = lay.side_at(n);
            CHECK(lay.side_index(side) == n);
            CHECK((all & lay.side_bit(side)) == 0);
            all |= lay.side_bit(side);
            CHECK(lay.any_empire(lay.side_bit(side)) == lay.empire(side));
            CHECK(lay.any_special(lay.side_bit(side)) == lay.special(side));
        }
        CHECK(all == (1U << lay.sides()) - 1U);
        for (const int none : {-1, lay.special_base + kSpecialOwners, 127}) {
            CHECK(lay.side_index(none) == -1);
            CHECK(lay.side_bit(none) == 0);
        }
    }
    CHECK(kLayout13.side_bit(13) == 0);  // between the empires and the others
}

TEST_CASE("empire layout: the player table tells the layout", "[sim][empires]") {
    CHECK(layout_of(RecordTable(kPlayerRecord, 8)).slots == 8);
    CHECK(layout_of(RecordTable(kPlayerRecord, 4)).slots == 8);
    CHECK(layout_of(RecordTable(kPlayerRecord, 13)).slots == 13);
    CHECK(layout_for_slots(8).slots == 8);
    CHECK(layout_for_slots(13).slots == 13);
    CHECK(layout_of(EconomyState{}.players).slots == 8);  // what every game has today
}

TEST_CASE("empire layout: a number outside the empires is reported and changes nothing", "[sim][empires]") {
    std::array<int, 8> values{10, 11, 12, 13, 14, 15, 16, 17};
    const auto before = values;
    CHECK(empire_entry(values, 7) == 17);
    empire_entry(values, 8) = 99;
    empire_entry(values, -1) = 99;
    CHECK(values == before);
    CHECK(empire_entry(std::as_const(values), 8) == 0);  // what was written outside is not kept
    empire_entry(values, 2) = 5;
    CHECK(values[2] == 5);
    CHECK(kLayout8.bit(8) == 0);  // not the bit of empire 0
    CHECK(kLayout8.bit(-1) == 0);
    CHECK(kLayout13.bit(13) == 0);
    CHECK(kLayout8.home_bits(9) == 0x10);  // the bits of the original
    CHECK(empire_colour(7) == 7);
    CHECK(empire_colour(12) == 12);  // the Remake's five colours for the empires 9 to 13 (#616)
    CHECK(empire_colour(13) == 5);
}

TEST_CASE("empire layout: the report names number, limit and place", "[sim][empires][log]") {
    REQUIRE(olog::set_levels("info"));
    const int before = reports_of(4711);
    empire_range_error(4711, 8, std::source_location::current());
    const std::vector<std::string> lines = olog::recent_lines();
    // Other tests of the same run may have used up the reports.
    if (reports_of(4711) == before) {
        SKIP("the limit of reports is reached in this run");
    }
    const auto it = std::ranges::find_if(
        lines, [](const std::string& s) { return s.find("empire number 4711") != std::string::npos; });
    REQUIRE(it != lines.end());
    CHECK(it->find("outside 0..7") != std::string::npos);
    CHECK(it->find("empire_layout_test.cpp:") != std::string::npos);
}
