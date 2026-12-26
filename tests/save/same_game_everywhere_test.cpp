// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The same game on two computers (#1167): the same start and the same orders give the same bytes whatever compiler
// built the program. Every machine of a batch (Windows, Linux with gcc and with clang) runs this test against ONE
// number that stands here; the other tests compare two games of the same program and cannot see a difference between
// two programs. Made-up names, no game data. A changed rule value or a repaired step changes the numbers: then all of
// them, on purpose.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <string_view>

#include "../new_game_input.hpp"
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
constexpr std::array<Mark, 4> kMarks{{{0, "735ac0d5c38a690b17de2776240b049e05bb379ed81002224f7ed945811dfb07"},
                                      {1, "c6d7e6824e6a98adb679ed607e2dce2f60b3e39ccf591c0650ea8cdb869b2956"},
                                      {20, "7a3753adb567b0de3f6e4bc2b7c06093c4cb17fea5e9f0d8128642b5fda4f3a6"},
                                      {60, "6d70ab7bae78125c11a36fb813c23907761175355ef4f7a2c4ba0622ecc2c1d0"}}};

std::string digest_of(const save::SaveFile& game) {
    const auto bytes = save::serialize_save(game, "test");
    REQUIRE(bytes.has_value());
    return sha256_hex(*bytes);
}

// One turn with one order of the player, so that his part is in it, too.
void play_turn(save::SaveFile& game, const sim::TurnRules& rules) {
    auto state = save::to_turn_state(game, "test");
    REQUIRE(state.has_value());
    const auto percent = static_cast<std::uint8_t>(10 * (state->stardate % 5));
    (void)sim::apply_command(*state, rules, {.player = 0, .order = sim::SetTaxRate{.percent = percent}});
    const sim::TurnReport report = sim::run_turn(*state, rules);
    INFO(report.error);
    REQUIRE(report.ok);
    REQUIRE_FALSE(save::apply_turn_state(game, *state, "test").has_value());
}

}  // namespace

TEST_CASE("same game: 60 turns of a made-up game have the same bytes on every machine", "[save][turn][same]") {
    auto game = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(game.has_value());
    const sim::TurnRules rules = test::turn_rules();
    for (const auto& [turn, digest] : kMarks) {
        while (static_cast<int>(game->header.stardate_x10) < 35000 + turn) {
            play_turn(*game, rules);
        }
        const std::string now = digest_of(*game);
        INFO("after " << turn << " turns: " << now);
        CHECK(now == digest);
    }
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
