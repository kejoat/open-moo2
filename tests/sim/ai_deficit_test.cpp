// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The deficit sale of turn step 31 (0xEE0B0) on small synthetic worlds; the AI lockstep of the no-contact run checks it
// against the original's saves.
#include <algorithm>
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

TEST_CASE("review 3028: strategic ship ratings use the fast trait and rack shots", "[ai][turn]") {
    World w;
    w.s.ships.w8(0, 0x11, 0);
    w.s.ships.w16(0, 0x1C, 14);
    w.s.ships.w8(0, 0x1E, 1);
    w.s.ships.w8(0, 0x1F, 1);
    w.s.ships.w8(0, 0x23, 2);
    w.design.weapon[14][1] = 1;
    w.design.weapon[14][5] = 80;
    w.s.players.w8(0, 0x8BC, 1);
    w.env.tactical_off = 1;
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    const int defence = ai.base_defence(0);
    w.design.speed_bonus[3] += 3;
    CHECK(ai.base_defence(0) == defence + 15);
    const int short_rack = ai.strength_now(0, 0, true);
    REQUIRE(short_rack == 60);
    w.design.rack_shots[0] = 8;
    CHECK(ai.strength_now(0, 0, true) == 80);
    w.s.ships.w8(0, 0x23, 5);
    w.design.rack_shots[1] = 1;
    CHECK(ai.strength_now(0, 0, true) == short_rack);
}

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

TEST_CASE("deficit sale: one spy goes for each BC that is missing, and their number is told (#2216)", "[ai][turn]") {
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    // Missing BC, spies left at home (3 before) and at empire 0 (4 before).
    for (const auto& [missing, home, away] : {std::array{3, 3, 1}, std::array{5, 2, 0}, std::array{9, 0, 0}}) {
        INFO(missing << " BC missing");
        World w;
        w.s.num_ships = 0;
        w.s.players.w8(1, 0x28, 100);
        w.s.players.w32(1, 0x32, 2);
        w.s.players.w16(1, 0xB2, -2 - missing);
        w.s.players.w8(1, 0xE57 + 0, 0x40 | 4);  // on sabotage
        w.s.players.w8(1, 0xE57 + 1, 3);
        Ai ai(w.s, econ, rules);
        ai.set_num_stars(1);
        std::vector<std::array<int, 2>> told;
        int messages = 0;
        Ai::DeficitHooks h;
        h.message = [&messages](int, const std::array<int, 4>&) { ++messages; };
        h.spies_left = [&told](int player, int number) { told.push_back({player, number}); };
        ai.cover_deficit(1, h);
        CHECK(w.s.players.u8(1, 0xE57 + 0) == (0x40 | away));
        CHECK(w.s.players.u8(1, 0xE57 + 1) == home);
        CHECK(messages == 0);  // no record of the original's summary
        CHECK(told == std::vector<std::array<int, 2>>{{1, std::min(missing, 7)}});
    }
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
