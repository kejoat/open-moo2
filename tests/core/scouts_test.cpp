// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A scout as a line of text and back (core/scouts.hpp).
#include "openmoo2/core/scouts.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("scouts: a line comes back as it was, anything else is refused", "[core][scouts]") {
    const Scout scout{.empire = 3, .ship = 499, .name = scout_name("Name \x84")};
    CHECK(parse_scout(format_scout(scout)) == scout);
    CHECK(scout_name("A") != scout_name("B"));
    for (const char* bad : {"", "1", "1 2", "1 2 3 4", "x 2 3", "300 2 3", "1 2 3 "}) {
        CHECK_FALSE(parse_scout(bad));
    }
}
