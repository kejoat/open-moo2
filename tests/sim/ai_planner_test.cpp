// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Turn steps 5, 12 and 13 (#141 part 4a): the AI ship strength rating, the planet worth tables and the empire building
// planner on small synthetic worlds (the data-gated turn parity test compares them with the recorded turns).
#include <catch2/catch_test_macros.hpp>

#include "ai_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Two living empires (0 human, 1 AI), one warship of empire 0 with two beam weapons of damage 10.
struct World {
    EconomyState s;
    DesignRules design{};
    RuleMatrix<5, 4> crew{};
    AiDesignEnv env;
    World() {
        init_base(s);
        s.num_players = 2;
        s.num_ships = 1;
        s.players.w8(0, 0x28, 100);
        s.players.w8(1, 0x28, 3);
        design.weapon[3] = {0, 0, 0, 0, 0, 10};  // technology, kind 0 = beam, ..., damage
        s.ships.w16(0, 0x1C, 3);                 // weapon slot 0: id 3, count 2
        s.ships.w8(0, 0x1C + 3, 2);
        s.ships.w8(0, 0x63, 0);
        s.ships.w8(0, 0x64, 0);
        env.design = &design;
        env.crew = &crew;
        env.tactical_off = 1;
    }
};

}  // namespace

TEST_CASE("ship strength: beams are scaled by the attack minus the foe's defence", "[ai][turn]") {
    World w;
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    const std::vector<std::uint16_t> table = ai.strength_pass();
    REQUIRE(table.size() == 8);
    // 2 beams x 10 damage, to-hit factor (0 attack + 50 - 0 defence) = 50 percent: 10
    CHECK(table[1] == 10);
    CHECK(table[0] == 0);  // not against itself
    // the player power block and the AI info sum hold the same value
    CHECK(w.s.players.u32(0, 0x5EC + 4) == 10);
    CHECK(ai.data().empire_s16(0, 0x1A + 4) == 10);
}

TEST_CASE("ship strength: modifier bits and the hits modifier", "[ai][turn]") {
    World w;
    w.design.weapon_mod[1] = {0, 50, 0};  // modifier bit 1 adds 50 percent
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    CHECK(ai.modified_weapon_strength(100, 0) == 100);
    CHECK(ai.modified_weapon_strength(100, 2) == 150);
    CHECK(ai.modified_weapon_strength(60000, 2) == 64000);
    CHECK(Ai::strength_hits_modifier(100) == 100);
    CHECK(Ai::strength_hits_modifier(50) == 55);
    CHECK(Ai::strength_hits_modifier(200) == 125);
}

TEST_CASE("empire building planner: nothing to do without an idle colony", "[ai][turn]") {
    World w;
    w.s.num_colonies = 1;
    w.s.colonies.w8(0, 0, 1);       // owned by the AI
    w.s.colonies.w8(0, 0x0A, 1);    // one pop
    w.s.colonies.w16(0, 0x115, 5);  // a building under way: no idle colony
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.set_design_env(&w.env);
    const auto before = w.s.rng;
    ai.plan_empire(1);
    CHECK(w.s.colonies.u16(0, 0x115) == 5);
    CHECK(w.s.rng.seed() == before.seed());
}

// #879: a colony on a barren world that rose for its old empire still holds the food per farmer of its conqueror
// (docs/re/original-bugs.md L5). When it is blockaded, 1.31 looks for a farmer for ever. The jobs end at once instead,
// and everybody works.
TEST_CASE("ai jobs: a blockaded colony without fields does not wait for a farmer (#879)", "[ai][turn]") {
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    int barren = 0;
    for (const auto& c : ai_cases::all()) {
        EconomyState s = make_ai_state(c);
        Ai ai(s, econ, rules);
        ai.economy().all_colony_calculations();
        for (int p = s.num_players - 1; p >= 0; --p) {
            if (s.players.u8(p, 0x28) == 100) {
                continue;
            }
            ai.collect(p);
            for (const AiEntry& e : ai.entries) {
                const int planet = s.colonies.i16(e.c, 2);
                const int star = s.planets.u8(planet, 2);
                s.stars.w8(star, 0x2A, s.stars.u8(star, 0x2A) | (1 << p));  // blockaded
                s.planets.w8(planet, 8, 0);                                 // nothing grows there
                s.colonies.w8(e.c, 0xDD, 4);                                // food per farmer of the conqueror
            }
            ai.collect(p);
            REQUIRE(ai.n_block == static_cast<int>(ai.entries.size()));
            ai.jobs(p, false);
            for (const AiEntry& e : ai.entries) {
                if (s.colonies.u8(e.c, 0xE0) != 0) {
                    continue;  // this empire grows food anywhere
                }
                INFO(c.name << " colony " << e.c);
                ++barren;
                for (int k = e.fixed; k < s.colonies.u8(e.c, 0x0A); ++k) {
                    const std::uint32_t w = ai.economy().pop_word(e.c, k);
                    CHECK((w & 0x200) != 0);  // has a job
                    CHECK((w & 0x180) != 0);  // and not on a field
                }
            }
        }
    }
    CHECK(barren > 0);
}
