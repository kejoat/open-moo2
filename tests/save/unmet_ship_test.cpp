// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Without Tactical Combat the damage bar of a ship is measured with the best armour its owner knows. In the Remake it
// tells nothing about the technology of an empire the viewer has not met (#1616). No game data.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/fleet_details.hpp"

using namespace openmoo2;

TEST_CASE("damage bar: in the Remake it does not tell the armour of an empire nobody has met", "[save][fleets]") {
    constexpr int kOwner = 0x63, kKind = 0x11, kArmourDamage = 0x7D, kMet = 0x584, kTechnology = 0x117;
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    const auto game = save::build_new_game_save(test::make_input(s, 0x13572468, test::plain_picks()), "test");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto read = sim::TurnRules::from_rule_file(*file);
    REQUIRE(read.has_value());
    const sim::TurnRules& rules = *read;
    state->options.tactical_combat_off = 1;
    int slot = 0;
    while (slot < state->num_ships && (state->ships.i8(slot, kOwner) != 1 || state->ships.u8(slot, kKind) != 0)) {
        ++slot;
    }
    REQUIRE(slot < state->num_ships);
    state->ships.w16(slot, kArmourDamage, 1);
    // The bar of the ship for empire 0: hit points left and all.
    const auto bar = [&](int hidden_from) {
        std::vector<sim::FleetsShip> ships(1);
        ships.front().slot = static_cast<std::uint16_t>(slot);
        ships.front().owner = 1;
        sim::fill_ship_hits(ships, *state, rules, hidden_from);
        return std::pair{ships.front().hits, ships.front().max_hits};
    };
    const auto learn_all = [&] {
        for (int app = 0; app < 0xD4; ++app) {
            state->players.w8(1, kTechnology + app, 3);
        }
    };
    state->players.w8(0, kMet + 1, 0);
    const auto remake = bar(0), classic = bar(-1);
    REQUIRE(remake.second > 1);
    CHECK(remake.first == remake.second - 1);  // the damage itself shows
    learn_all();
    CHECK(bar(0) == remake);
    CHECK(bar(-1) != classic);  // as the original
    state->players.w8(0, kMet + 1, 1);
    CHECK(bar(0) == bar(-1));  // he has met them: their report names the technologies
    // His own ships are measured as ever.
    CHECK(bar(1) == bar(-1));
}
