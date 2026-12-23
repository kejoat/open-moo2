// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The guard against loops that do not end (core/loop_guard.hpp).
#include "openmoo2/core/loop_guard.hpp"

#include <catch2/catch_test_macros.hpp>

using openmoo2::core::LoopGuard;

TEST_CASE("loop guard: allows exactly `limit` passes, then stops and stays stopped", "[core][loop]") {
    LoopGuard g{"test.site", 3};
    int passes = 0;
    while (g.step()) {
        ++passes;
    }
    CHECK(passes == 3);
    CHECK(g.tripped());
    CHECK_FALSE(g.step());
    CHECK(g.steps() == 3);
}

TEST_CASE("loop guard: a loop that ends by itself never trips", "[core][loop]") {
    LoopGuard g{"test.site", 10};
    for (int i = 0; i < 10 && g.step(); ++i) {
    }
    CHECK_FALSE(g.tripped());
}
