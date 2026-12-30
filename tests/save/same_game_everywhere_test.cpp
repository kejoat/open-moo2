// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The same game on two computers (#1167): the same start and the same orders give the same bytes whatever compiler
// built the program. Every machine of a batch (Windows, Linux with gcc and with clang) runs this test against ONE
// number that stands here; the other tests compare two games of the same program and cannot see a difference between
// two programs. Made-up names, no game data. A changed rule value or a repaired step changes the numbers: then all of
// them, on purpose.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/core/sha256.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

// The game after so many turns, and the SHA-256 of its save. Empty = not filled in yet: the test prints the number.
struct Mark {
    int turn;
    std::string_view digest;
};
// Five empires that know space travel, by the rules without the tables for designs and battles.
constexpr std::array<Mark, 4> kMarks{{{0, "735ac0d5c38a690b17de2776240b049e05bb379ed81002224f7ed945811dfb07"},
                                      {1, "c6d7e6824e6a98adb679ed607e2dce2f60b3e39ccf591c0650ea8cdb869b2956"},
                                      {20, "7a3753adb567b0de3f6e4bc2b7c06093c4cb17fea5e9f0d8128642b5fda4f3a6"},
                                      {60, "6d70ab7bae78125c11a36fb813c23907761175355ef4f7a2c4ba0622ecc2c1d0"}}};
// By every table of the rules: three empires that do not know space travel yet, and five that know much of it, in a
// small galaxy, so that they build ships and fight.
constexpr std::array<Mark, 3> kEarlyMarks{{{0, "ac2bcec3df4bad695118c42dcca7ff2b9fd128a6f75fc9e6255b28dff5ba33ae"},
                                           {1, "8c4a69613a36fc53c8a301db51be44c7676c008bd27edbbebc665108b8788d37"},
                                           {60, "99aade6d7d8f6c6807b00b1f8dd6b4694e46bd58add8e37a1e6206ba66cb1803"}}};
constexpr std::array<Mark, 4> kLateMarks{{{0, "41771bb13316cd07197d75aa293af17d6ef2b3861e1c0854c9edd9c000a9d0a1"},
                                          {1, "62657756904f00231fd63dc1c135536e3b1e0773639e78045e005235c7866c79"},
                                          {40, "12b3bf268afa28e4fb6da86916036666a264e28702b5fad635cb76ca123b0d1e"},
                                          {100, "1b31b82b219c8a25b95d6e47b40cbaf4c9cdfd4a65d0c1f697f7c7a547c96dd7"}}};

std::string digest_of(const save::SaveFile& game) {
    const auto bytes = save::serialize_save(game, "test");
    REQUIRE(bytes.has_value());
    return sha256_hex(*bytes);
}

// One turn with one order of the player, so that his part is in it, too. With `battles` the rules have the tables for
// designs and battles: new designs get made-up names, as the program gives them those of the player's data, and the
// battles are counted.
void play_turn(save::SaveFile& game, const sim::TurnRules& rules, int* battles = nullptr) {
    auto state = save::to_turn_state(game, "test");
    REQUIRE(state.has_value());
    sim::TurnHooks hooks;
    if (battles != nullptr) {
        state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
        state->colony_ship_name = "Settler";
        state->transport_name = "Troops";
        hooks.battle_fought = [&](const auto&, const auto&, int) { ++*battles; };
    }
    const auto percent = static_cast<std::uint8_t>(10 * (state->stardate % 5));
    (void)sim::apply_command(*state, rules, {.player = 0, .order = sim::SetTaxRate{.percent = percent}});
    const sim::TurnReport report = sim::run_turn(*state, rules, hooks);
    INFO(report.error);
    REQUIRE(report.ok);
    REQUIRE_FALSE(save::apply_turn_state(game, *state, "test").has_value());
}

// Plays from mark to mark and compares the bytes at each.
void play_to_marks(save::SaveFile& game, const sim::TurnRules& rules, std::span<const Mark> marks,
                   int* battles = nullptr) {
    for (const auto& [turn, digest] : marks) {
        while (static_cast<int>(game.header.stardate_x10) < 35000 + turn) {
            play_turn(game, rules, battles);
        }
        const std::string now = digest_of(game);
        INFO("after " << turn << " turns: " << now);
        CHECK(now == digest);
    }
}

}  // namespace

TEST_CASE("same game: 60 turns of a made-up game have the same bytes on every machine", "[save][turn][same]") {
    auto game = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(game.has_value());
    play_to_marks(*game, test::turn_rules(), kMarks);
}

TEST_CASE("same game: with every rule table, from before space travel and with battles, too (#2598)",
          "[save][turn][same]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = sim::TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    // The player never chooses a field. In the original an event that finishes his research would never end (R140).
    rules->events.fix_no_research_field = true;
    rules->research.fix_chain_self_loop = true;
    int battles = 0;
    auto early = save::build_new_game_save(test::make_input(3, 1, 0, 1207), "test");
    REQUIRE(early.has_value());
    play_to_marks(*early, *rules, kEarlyMarks, &battles);

    battles = 0;
    auto late = save::build_new_game_save(test::make_input(5, 0, 2, 0x13572468), "test");
    REQUIRE(late.has_value());
    const auto ships = [&] { return std::ranges::count_if(late->ships, &save::Ship::used); };
    const auto at_start = ships();
    play_to_marks(*late, *rules, kLateMarks, &battles);
    INFO(at_start << " ships at the start, " << ships() << " at the end, " << battles << " battles");
    CHECK(ships() > at_start);  // else the test has lost what it is there for
    CHECK(battles > 0);
}

// tests/sim/turn_test.cpp asks the same of a galaxy without empires, in which the lines of colonies, ships and computer
// players are never written.
TEST_CASE("same game: writing every log line changes no byte of a game with five empires", "[save][turn][log][same]") {
    const auto start = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(start.has_value());
    const sim::TurnRules rules = test::turn_rules();
    save::SaveFile quiet = *start;
    save::SaveFile told = *start;
    for (int turn = 0; turn < 20; ++turn) {
        play_turn(quiet, rules);
    }
    log::Config config;
    config.levels = "trace";
    config.read_env = false;
    config.console = false;
    REQUIRE(log::init(config));
    for (int turn = 0; turn < 20; ++turn) {
        play_turn(told, rules);
    }
    log::shutdown();
    CHECK(digest_of(told) == digest_of(quiet));
}
