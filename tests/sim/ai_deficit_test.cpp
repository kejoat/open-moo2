// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The deficit sale of turn step 31 (0xEE0B0) on small synthetic worlds; the AI lockstep of the no-contact run checks it
// against the original's saves.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "ai_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Empire 0 human, empire 1 a computer empire with a small deficit and one ship of kind 4 in orbit at star 0.
struct World {
    EconomyState s;
    DesignRules design{};
    RuleMatrix<5, 4> crew{};
    AiDesignEnv env;
    World() {
        init_base(s);
        s.num_players = 2;
        s.num_ships = 1;
        s.difficulty = 2;
        s.players.w8(0, 0x28, 100);
        s.players.w8(1, 0x28, 3);
        s.players.w32(1, 0x32, 2);
        s.players.w16(1, 0xB2, -12);
        s.ships.w8(0, 0x11, 4);
        s.ships.w8(0, 0x63, 1);
        s.ships.w8(0, 0x64, 0);
        s.ships.w16(0, 0x65, 0);
        s.ships.w16(0, 0x5E, 400);
        s.ships.w16(0, 0x74, 0xFFFF);
        env.design = &design;
        env.crew = &crew;
    }
};

}  // namespace

TEST_CASE("deficit sale: a ship at a star of the empire is scrapped for a quarter of its cost", "[ai][turn]") {
    World w;
    w.s.stars.w8(0, 0x38, 2);  // empire 1 has a colony at star 0
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    ai.set_num_stars(1);
    std::vector<std::array<int, 4>> messages;
    Ai::DeficitHooks h;
    h.message = [&messages](int, const std::array<int, 4>& m) { messages.push_back(m); };
    ai.cover_deficit(1, h);
    CHECK(w.s.ships.u8(0, 0x64) == 7);
    CHECK(static_cast<std::int32_t>(w.s.players.u32(1, 0x32)) == 2 + 100 + 2);  // the refund plus the difficulty
    REQUIRE(messages.size() == 1);
    CHECK(messages[0] == std::array<int, 4>{6, 0, 100, 0});
}

TEST_CASE("deficit sale: a ship away from the empire's stars brings nothing", "[ai][turn]") {
    World w;
    w.s.players.w8(1, 0x28, 100);  // a human empire gets no difficulty bonus either
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    ai.set_num_stars(1);
    ai.cover_deficit(1, {});
    CHECK(w.s.ships.u8(0, 0x64) == 7);
    CHECK(static_cast<std::int32_t>(w.s.players.u32(1, 0x32)) == 2);
}

TEST_CASE("deficit sale: nothing happens while treasury and income cover the upkeep", "[ai][turn]") {
    World w;
    w.s.players.w16(1, 0xB2, -2);
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    const auto before = w.s.rng;
    ai.cover_deficit(1, {});
    CHECK(w.s.ships.u8(0, 0x64) == 0);
    CHECK(w.s.players.u32(1, 0x32) == 2);
    CHECK(w.s.rng.seed() == before.seed());
}
