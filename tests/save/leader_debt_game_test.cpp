// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Leaders in played games (#1421): a debt after a leader has died, and what an unfound hero is for the first empire.
// Every state is reached by turns and orders. Made-up names and leaders, no player data.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

constexpr int kKind = 0x23, kSkills = 0x27, kStatus = 0x39, kEmployer = 0x3A;
constexpr int kIdle = 0, kOffered = 4, kUnfound = 5, kDead = 0xFE, kFree = 0xFF, kNobody = 0xFF;
constexpr int kTreasury = 0x32, kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64;

// The classic rules with these switches on.
std::unique_ptr<sim::TurnRules> with(const std::vector<std::string>& ids) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto out = std::make_unique<sim::TurnRules>(*rules);
    sim::apply_rule_fixes(*out, ids);
    return out;
}

// A new game; every leader is a ship officer with a skill that costs upkeep.
std::unique_ptr<sim::TurnState> new_game(std::uint32_t seed, std::uint8_t players, std::uint8_t size) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = size;
    s.tech_level = 1;
    s.difficulty = 1;
    s.tactical_combat = false;
    auto input = test::make_input(s, seed, test::plain_picks());
    for (auto& leader : input.leader_pool) {
        leader[kKind] = 0;
        leader[kSkills] = 0x10;
    }
    const auto built = save::build_new_game_save(input, "leaders");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "leaders");
    REQUIRE(state.has_value());
    state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    state->colony_ship_name = "Settler";
    state->transport_name = "Troops";
    return std::make_unique<sim::TurnState>(std::move(*state));
}

// Turns until a leader offers himself to the player, and the answer.
int next_offer(sim::TurnState& s, const sim::TurnRules& rules, bool accept) {
    int found = -1;
    for (int turn = 0; turn < 80 && found < 0; ++turn) {
        REQUIRE(sim::run_turn(s, rules).ok);
        if (const auto lid = sim::pending_leader_offer(s, 0)) {
            const auto answer = sim::apply_command(s, rules, {.player = 0, .order = sim::AnswerLeaderOffer{accept}});
            INFO(answer.message);
            REQUIRE(answer.ok());
            REQUIRE(s.leaders.u8(*lid, kStatus) == (accept ? kIdle : kOffered));
            found = *lid;
        }
    }
    REQUIRE(found >= 0);
    return found;
}

}  // namespace

TEST_CASE("leaders: a debt dismisses only those in service (#1423)", "[save][leaders][turn]") {
    for (const bool fixed : {false, true}) {
        CAPTURE(fixed);
        const auto rules = fixed ? with({"fix.leaders.only_serving"}) : with({});
        const auto game = new_game(11, 2, 0);
        sim::TurnState& s = *game;
        s.players.w32(0, kTreasury, 5000);
        // One is hired, gets a ship at home and dies with it: an event destroys the ship.
        const int dead = next_offer(s, *rules, true);
        int ship = -1;
        for (int i = 0; i < s.num_ships; ++i) {
            if (s.ships.u8(i, kShipOwner) == 0 && s.ships.u8(i, kShipKind) == 0 && s.ships.u8(i, kShipMode) == 0) {
                ship = i;
            }
        }
        REQUIRE(ship >= 0);
        sim::LeaderOrders post;
        post.steps.push_back({.action = sim::LeaderAction::assign,
                              .leader = static_cast<std::uint8_t>(dead),
                              .target = static_cast<std::uint16_t>(ship)});
        const auto sent = sim::apply_command(s, *rules, {.player = 0, .order = post});
        INFO(sent.message);
        REQUIRE(sent.ok());
        constexpr int kShipDestroyed = 8, kNew = 1;
        s.events.w8(kShipDestroyed, 0, 0);
        s.events.w8(kShipDestroyed, 1, kNew);
        s.events.w16(kShipDestroyed, 3, ship);
        s.events.w16(kShipDestroyed, 5, 0xFFFF);
        REQUIRE(sim::run_turn(s, *rules).ok);
        REQUIRE(s.leaders.u8(dead, kStatus) == kDead);
        REQUIRE(s.leaders.u8(dead, kEmployer) == 0);  // he still names his last employer
        // One more serves, one more waits for an answer. Then the money is gone.
        const int serves = next_offer(s, *rules, true);
        const int waits = next_offer(s, *rules, false);
        s.players.w32(0, kTreasury, -2000);
        REQUIRE(sim::run_turn(s, *rules).ok);
        CHECK(s.leaders.u8(serves, kStatus) == kFree);
        CHECK(s.leaders.u8(dead, kStatus) == (fixed ? kDead : kFree));
        CHECK(s.leaders.u8(waits, kStatus) == (fixed ? kOffered : kFree));
    }
}

TEST_CASE("leaders: a hero nobody has found yet names no empire (#1421)", "[save][leaders]") {
    const auto rules = with({});
    int heroes = 0;
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        const auto game = new_game(seed, 3, 2);
        for (int turn = 0; turn <= 10; ++turn) {
            for (int lid = 0; lid < sim::kLeaderSlotCount; ++lid) {
                if (game->leaders.u8(lid, kStatus) == kUnfound) {
                    ++heroes;
                    CHECK(game->leaders.u8(lid, kEmployer) == kNobody);
                }
            }
            REQUIRE(sim::run_turn(*game, *rules).ok);
        }
    }
    CHECK(heroes > 0);
}
