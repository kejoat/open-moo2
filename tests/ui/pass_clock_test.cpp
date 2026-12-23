// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Animations follow the screen clock, never the number of drawn pictures (#276).
#include "openmoo2/ui/pass_clock.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {
// Passes of the clock within a number of ticks.
int passes_in(ui::PassClock clock, int ticks) {
    int n = 0;
    for (int t = 0; t < ticks; ++t) {
        n += clock.tick() ? 1 : 0;
    }
    return n;
}
}  // namespace

TEST_CASE("pass clock: the original's passes out of 60 ticks a second", "[ui]") {
    CHECK(passes_in(ui::PassClock{}, 60 * 100) == 1820);
    CHECK(passes_in(ui::PassClock{ui::PassClock::kHalfTimerPasses}, 60 * 100) == 910);
    CHECK(passes_in(ui::PassClock{}, 3) == 0);
    CHECK(passes_in(ui::PassClock{}, 4) == 1);
}
