// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle forecast (#303, docs/design/battle-forecast.md): it leaves the game as it is, and it needs two sides.
// Real games with real ships: tests/app/forecast_test.cpp.
#include "openmoo2/sim/battle_forecast.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

TEST_CASE("battle forecast: a side without ships or a ship outside the table has no estimate", "[sim][forecast]") {
    sim::EconomyState state;
    const sim::CombatRules combat{};
    const sim::DesignRules design{};
    const sim::EconomyRules economy{};
    const auto ask = [&](sim::ForecastSides sides) {
        return sim::forecast_battle(state, sides, 36, combat, design, economy);
    };
    CHECK_FALSE(ask({.star = 1, .attacker = {}, .defender = {1}}));
    CHECK_FALSE(ask({.star = 1, .attacker = {0}, .defender = {}}));
    CHECK_FALSE(ask({.star = 1, .attacker = {0}, .defender = {sim::kShipSlotCount}}));
    CHECK_FALSE(ask({.star = 1, .attacker = {-1}, .defender = {1}}));
}
