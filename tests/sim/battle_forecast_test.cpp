// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle forecast (#303, #888, docs/design/battle-forecast.md): it leaves the game as it is, it needs two sides,
// and what the player cannot know changes nothing. Real games with real ships: tests/app/forecast_test.cpp.
#include "openmoo2/sim/battle_forecast.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/colony_view.hpp"

using namespace openmoo2;

namespace {

constexpr int kAttacker = 0, kDefender = 1, kStar = 3, kColony = 5;
constexpr int kColonyBuildings = 0x136, kColonyPeople = 0x0A, kStarMinefield = 0x3F;

const content::GameRules& rules() {
    static const auto loaded = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    return *loaded;
}

void add_ship(sim::EconomyState& state, int slot, int owner, int hull) {
    state.ships.w8(slot, 0x10, hull);
    state.ships.w8(slot, 0x11, 0);
    state.ships.w8(slot, 0x63, owner);
    state.ships.w16(slot, 0x74, -1);
}

// Six middle-sized ships of empire 0 against two small ones and a colony of empire 1.
sim::EconomyState battle() {
    sim::EconomyState state;
    for (int i = 0; i < 6; ++i) {
        add_ship(state, i, kAttacker, 2);
    }
    add_ship(state, 6, kDefender, 0);
    add_ship(state, 7, kDefender, 0);
    state.colonies.w8(kColony, 0, kDefender);
    state.colonies.w16(kColony, 2, 9);
    state.colonies.w8(kColony, kColonyPeople, 8);
    return state;
}

sim::BattleForecast ask(const sim::EconomyState& state, sim::ForecastSides sides) {
    const auto out = sim::forecast_battle(state, sides, 36, rules().combat, rules().design, rules().economy);
    REQUIRE(out.has_value());
    return *out;
}

const sim::ForecastSides kSeen{
    .star = kStar, .attacker = {0, 1, 2, 3, 4, 5}, .defender = {6, 7}, .colony = kColony, .minefield = true};
const sim::ForecastSides kNotSeen{.star = kStar, .attacker = {0, 1, 2, 3, 4, 5}, .defender = {6, 7}};

bool same(const sim::BattleForecast& a, const sim::BattleForecast& b) {
    return a.chance == b.chance && a.wins == b.wins && a.runs == b.runs && a.mined == b.mined && a.ships == b.ships &&
           a.mines_low == b.mines_low && a.mines_high == b.mines_high;
}

}  // namespace

TEST_CASE("battle forecast: what the player cannot see of a colony changes nothing (#888)", "[sim][forecast]") {
    sim::EconomyState state = battle();
    state.colonies.w8(kColony, kColonyBuildings + 40, 1);  // the star's window shows it
    const sim::BattleForecast before = ask(state, kSeen);
    // Every other byte of the colony, the planet shields (23, 24, 28) and the troops among them.
    for (int at = 1; at < state.colonies.record_size(); ++at) {
        const int building = at - kColonyBuildings;
        const bool shown = std::ranges::find(sim::kSpecialBuildingOrder, building) != sim::kSpecialBuildingOrder.end();
        if (at != 2 && at != 3 && at != kColonyPeople && !shown) {
            state.colonies.w8(kColony, at, 1);
        }
    }
    CHECK(same(ask(state, kSeen), before));
    // An officer, damage and special devices of his ships.
    state.ships.w8(6, 0x7D, 40);
    state.ships.w8(6, 0x17, 0xFF);
    CHECK(same(ask(state, kSeen), before));
}

TEST_CASE("battle forecast: unseen defences and an unknown minefield change nothing (#888)", "[sim][forecast]") {
    sim::EconomyState state = battle();
    const sim::BattleForecast before = ask(state, kNotSeen);
    CHECK_FALSE(before.mined);
    for (const std::uint8_t building : sim::kSpecialBuildingOrder) {
        state.colonies.w8(kColony, kColonyBuildings + building, 1);
    }
    state.stars.add_to_mask(kStar, kStarMinefield, 1 << kDefender);
    CHECK(same(ask(state, kNotSeen), before));
}

TEST_CASE("battle forecast: seen defences and the minefield count (#888)", "[sim][forecast]") {
    sim::EconomyState state = battle();
    const int open = ask(state, kSeen).wins;
    for (const std::uint8_t building : sim::kSpecialBuildingOrder) {
        state.colonies.w8(kColony, kColonyBuildings + building, 1);
    }
    CHECK(ask(state, kSeen).wins < open);
    // A colony without a ship has defences all the same.
    sim::ForecastSides alone = kSeen;
    alone.defender.clear();
    CHECK(ask(state, alone).runs == sim::kForecastRuns);
    // The minefield of another empire does not strike.
    state.stars.add_to_mask(kStar, kStarMinefield, 1 << 2);
    CHECK_FALSE(ask(state, kSeen).mined);
    state.stars.add_to_mask(kStar, kStarMinefield, 1 << kDefender);
    const sim::BattleForecast mined = ask(state, kSeen);
    CHECK(mined.mined);
    CHECK(mined.ships == 6);
    CHECK(mined.mines_low <= mined.mines_high);
    CHECK(mined.mines_high > 0);
    CHECK(mined.mines_high <= 6);
}

TEST_CASE("battle forecast: the ships must belong to the owner of the colony", "[sim][forecast]") {
    sim::EconomyState state = battle();
    state.colonies.w8(kColony, 0, 2);
    CHECK_FALSE(sim::forecast_battle(state, kSeen, 36, rules().combat, rules().design, rules().economy));
}

TEST_CASE("star system window: who sees the buildings of a colony (#888)", "[sim][forecast]") {
    sim::StarSystemView view;
    view.viewer = kAttacker;
    view.slots[0] = {.present = true, .colony = kColony, .owner = kDefender};
    view.fleets.push_back({.owner = kDefender});
    CHECK_FALSE(sim::sees_buildings(view));
    view.fleets.push_back({.owner = kAttacker});
    CHECK(sim::sees_buildings(view));
    view.fleets.clear();
    view.slots[1] = {.present = true, .own = true};
    CHECK(sim::sees_buildings(view));
    view.slots[1].own = false;
    view.all_seeing = true;
    CHECK(sim::sees_buildings(view));
}

TEST_CASE("battle forecast: a side without ships or a ship outside the table has no estimate", "[sim][forecast]") {
    sim::EconomyState state;
    const sim::CombatRules combat{};
    const sim::DesignRules design{};
    const sim::EconomyRules economy{};
    const auto none = [&](sim::ForecastSides sides) {
        return !sim::forecast_battle(state, sides, 36, combat, design, economy);
    };
    CHECK(none({.star = 1, .attacker = {}, .defender = {1}}));
    CHECK(none({.star = 1, .attacker = {0}, .defender = {}}));
    CHECK(none({.star = 1, .attacker = {0}, .defender = {sim::kShipSlotCount}}));
    CHECK(none({.star = 1, .attacker = {-1}, .defender = {1}}));
    CHECK(none({.star = 1, .attacker = {0}, .defender = {1}, .colony = sim::kColonySlotCount}));
}
