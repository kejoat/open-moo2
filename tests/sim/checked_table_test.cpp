// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tables of the computer players: a place outside reads 0, and a value written there is dropped (#1561).
#include "openmoo2/sim/checked_table.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace openmoo2;

TEST_CASE("checked table: a place outside reads 0 and keeps nothing (#1561)", "[ai][table]") {
    sim::ByteTable t = std::vector<std::uint8_t>{1, 2, 3};
    const sim::ByteTable& same = t;
    CHECK(t.size() == 3);
    t[2] = 9;
    CHECK(same[2] == 9);
    // Right behind the end, far away, and a number below 0 as the tables' places get it.
    for (const std::size_t out : {std::size_t{3}, std::size_t{1} << 40U, static_cast<std::size_t>(-1)}) {
        INFO(out);
        t[out] = 77;
        CHECK(t[out] == 0);
        CHECK(same[out] == 0);
        t[out] |= 4;
        CHECK(t[out] == 0);
    }
    CHECK(t.values() == std::vector<std::uint8_t>{1, 2, 9});
    CHECK(t == sim::ByteTable{std::vector<std::uint8_t>{1, 2, 9}});  // what was written outside counts for nothing
    CHECK(t.run(0, 3) == t.values().data());
    CHECK(same.run(1, 2) == t.values().data() + 1);
    CHECK(t.run(2, 2) == nullptr);
    CHECK(same.run(static_cast<std::size_t>(-1), 2) == nullptr);
    CHECK(sim::ByteTable{}.run(0, 1) == nullptr);
}
