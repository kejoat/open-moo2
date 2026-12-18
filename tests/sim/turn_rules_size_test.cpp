// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Size of the rule tables (issue #232): TurnRules is about 27 KiB. Code that holds more than a few of them on the
// stack, or passes them by value, runs out of the 1 MiB stack of a Windows debug build (a test once held 36 of them);
// the program and the tests keep them on the heap. This test makes a table that grows a lot show up.
#include <catch2/catch_test_macros.hpp>

#include "openmoo2/sim/turn.hpp"

using namespace openmoo2::sim;

TEST_CASE("rule tables: all of them together stay below 64 KiB", "[sim][rules][size]") {
    INFO("TurnRules " << sizeof(TurnRules) << " bytes: economy " << sizeof(EconomyRules) << ", research "
                      << sizeof(ResearchRules) << ", design " << sizeof(DesignRules) << ", combat "
                      << sizeof(CombatRules) << ", tactical " << sizeof(TacticalRules) << ", ai " << sizeof(AiRules));
    CHECK(sizeof(TurnRules) < 64U * 1024U);
}
