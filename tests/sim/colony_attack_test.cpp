// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the attack on a beaten colony and the colony routines of a battle (issue #187, docs/re/combat.md 7h) on
// small synthetic states. No game data; the parity with the original is in battles_played_test.cpp (data-gated).
#include "openmoo2/sim/colony_attack.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStar = 2, kPlanet = 5, kColony = 0;

const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto t = TurnRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return *t;
    }();
    return r;
}

ColonyAttackRules attack_rules() {
    const TurnRules& r = rules();
    return ColonyAttackRules{&r.economy, &r.combat, &r.design, &r.ai, &r.leaders};
}

// Empire 1 owns colony 0 on planet 5 at star 2 (`pops` pops of its own race); empire 0 is the attacker.
EconomyState world(int pops) {
    EconomyState s;
    s.rng.set_seed(0x2468ACE1U);
    s.num_players = 2;
    s.difficulty = 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x65, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int st = 0; st < 6; ++st) {
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
        for (int e = 0; e < 8; ++e) {
            s.stars.w8(st, 0x42 + e, 0xFF);
        }
    }
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x28, 0);
        s.players.w16(p, 0x29, 0xFFFF);
    }
    s.stars.w16(kStar, 0x4A, kPlanet);
    s.planets.w16(kPlanet, 0, kColony);
    s.planets.w8(kPlanet, 2, kStar);
    s.planets.w8(kPlanet, 5, 2);  // medium
    s.planets.w8(kPlanet, 0xB, 2);
    s.colonies.w8(kColony, 0, 1);
    s.colonies.w16(kColony, 2, kPlanet);
    s.colonies.w8(kColony, 0xA, pops);
    for (int k = 0; k < pops; ++k) {
        s.colonies.w32(kColony, 0xC + 4 * k, 1U | (1U << 4));  // race 1, loyal to empire 1, farmer
    }
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(kColony, 0x115 + 2 * k, 0xFFFF);
    }
    s.players.w16(1, 0x29, kPlanet);
    s.num_colonies = 1;
    return s;
}

void ship(EconomyState& s, int i, int owner, int kind, int hull) {
    s.ships.w8(i, 0x63, owner);
    s.ships.w8(i, 0x64, 0);
    s.ships.w16(i, 0x65, kStar);
    s.ships.w8(i, 0x11, kind);
    s.ships.w8(i, 0x10, hull);
    s.ships.w16(i, 0x74, 0xFFFF);
    s.num_ships = std::max(s.num_ships, i + 1);
}

}  // namespace

TEST_CASE("colony loss: a destroyed colony frees its planet and moves the home planet", "[sim][colony]") {
    EconomyState s = world(3);
    ColonyAttackEnv env;
    std::vector<int> messages;
    env.message = [&messages](int planet, int cause, int, int, int owner) {
        messages.insert(messages.end(), {planet, cause, owner});
    };
    ColonyLoss loss(s, attack_rules(), env);
    loss.destroy_colony(kColony, 1);
    CHECK(s.colonies.i8(kColony, 0) == -1);
    CHECK(s.colonies.i16(kColony, 2) == -1);
    CHECK(s.colonies.u8(kColony, 0xA) == 0);
    CHECK(s.planets.i16(kPlanet, 0) == -1);
    CHECK(s.players.i16(1, 0x29) == -1);  // no other colony: no home planet
    CHECK(s.stars.u8(kStar, 0x38) == 0);
    CHECK(messages == std::vector<int>{kPlanet, 1, 1});
}

TEST_CASE("colony loss: building 15 recalculates the colony after the race limits (one draw per pop)",
          "[sim][colony]") {
    EconomyState s = world(4);
    s.colonies.w8(kColony, 0x136 + 15, 1);
    ColonyAttackEnv env;
    std::vector<int> recalculated;
    env.colony_calculation = [&recalculated](int c) { recalculated.push_back(c); };
    ColonyLoss loss(s, attack_rules(), env);
    std::vector<Draw> log;
    s.rng.set_log(&log);
    loss.remove_building(kColony, 15);
    s.rng.set_log(nullptr);
    CHECK(s.colonies.u8(kColony, 0x136 + 15) == 0);
    CHECK(recalculated == std::vector<int>{kColony});
    REQUIRE(log.size() == 4);  // the shuffle of the four pops: rnd(4), rnd(3), rnd(2), rnd(1)
    CHECK(log.front().n == 4);
    CHECK(log.back().n == 1);
}

TEST_CASE("colony loss: the last pop dies only when nothing else is left to hit", "[sim][colony]") {
    EconomyState s = world(1);
    s.colonies.w16(kColony, 0x130, 1);  // one infantry unit
    ColonyAttackEnv env;
    ColonyLoss loss(s, attack_rules(), env);
    BombRecord rec{};
    rec[0] = 0;
    rec[1] = kColony;
    CHECK(loss.bomb_hit(kColony, rec, 0) == 0);  // the infantry costs more hits than the budget
    CHECK(s.colonies.i16(kColony, 0x130) == 1);
    CHECK(loss.bomb_hit(kColony, rec, 5) == 1);
    CHECK(s.colonies.i16(kColony, 0x130) == 0);
    CHECK(s.colonies.u8(kColony, 0xA) == 1);
    CHECK(loss.bomb_hit(kColony, rec, 5) == 1);  // now the last pop
    CHECK(s.colonies.u8(kColony, 0xA) == 0);
    CHECK(rec[0x42] == 1);  // the colony is empty
    CHECK(s.players.i16(1, 0x6FF + 2 * 0) == 10);
}

TEST_CASE("colony attack: four troops per transport; a won invasion changes the owner", "[sim][colony]") {
    EconomyState s = world(2);
    ship(s, 0, 0, 2, 0);  // two transports of empire 0
    ship(s, 1, 0, 2, 0);
    ColonyAttackEnv env;
    std::vector<int> removed;
    env.remove_ship = [&removed](int i) { removed.push_back(i); };
    const CampaignCombatEnv combat;
    ColonyAttack attack(s, attack_rules(), env, combat, 6, 1);
    const std::vector<int> fleet{0, 1};
    ground::Block a{}, b{};
    attack.invasion_info(fleet, 2, kColony, a, b);
    CHECK(ground::word(a, 0xC) == 8);
    CHECK(ground::word(b, 0xC) == 0);  // no infantry, no tanks
    InvasionResult out;
    attack.invade(fleet, 2, kColony, out);
    CHECK(s.colonies.i8(kColony, 0) == 0);
    CHECK(s.colonies.i16(kColony, 0x130) > 0);  // the troops left landed
    CHECK(s.players.i16(0, 0x29) == kPlanet);   // the new owner had no home planet
}

TEST_CASE("colony attack: mind control needs the race pick and a ship of hull class 2", "[sim][colony]") {
    EconomyState s = world(2);
    ship(s, 0, 0, 0, 1);
    ColonyAttackEnv env;
    const CampaignCombatEnv combat;
    ColonyAttack attack(s, attack_rules(), env, combat, 6, 1);
    CHECK_FALSE(attack.mind_control_possible(0, kColony));
    s.players.w8(0, 0x8B8, 1);
    CHECK_FALSE(attack.mind_control_possible(0, kColony));  // hull class 1 only
    s.ships.w8(0, 0x10, 2);
    CHECK(attack.mind_control_possible(0, kColony));
    s.players.w8(1, 0x8B8, 1);  // the owner has the pick too
    CHECK_FALSE(attack.mind_control_possible(0, kColony));
}

TEST_CASE("colony loss: conquered pops rise for their own empire and can take the colony (#192)", "[sim][colony]") {
    constexpr std::uint32_t kConquered = 0x400;
    constexpr int kIntegration = 0x12F, kPops = 8;
    const auto captive = [] {
        EconomyState s = world(kPops);
        for (int k = 0; k < kPops; ++k) {
            s.colonies.w32(kColony, 0xC + 4 * k, kConquered);  // race 0, conquered by empire 1
        }
        return s;
    };
    int risings = 0;
    int won = 0;
    for (std::uint32_t seed = 1; seed < 400; ++seed) {
        EconomyState s = captive();
        s.rng.set_seed(seed * 2654435761U);
        ColonyAttackEnv env;
        bool rose = false;
        bool victory = false;
        env.rising = [&](int colony, int rebels, int fighters, bool w, int, int) {
            CHECK(colony == kColony);
            CHECK(rebels == 0);
            CHECK(fighters >= 1);
            CHECK(fighters <= kPops);
            rose = true;
            victory = w;
        };
        ColonyLoss loss(s, attack_rules(), env);
        loss.rising(kColony);
        risings += rose ? 1 : 0;
        won += victory ? 1 : 0;
        CHECK(s.colonies.i8(kColony, 0) == (victory ? 0 : 1));
        if (victory) {
            CHECK(s.colonies.u16(kColony, 0x123) == 0xFFD7);
        }
    }
    // 10 per mille and pop, doubled while the integration counter is 0: 160 of 1000.
    CHECK(risings > 35);
    CHECK(risings < 100);
    CHECK(won > 0);

    const auto draws = [](EconomyState& s) {
        std::vector<Draw> log;
        s.rng.set_log(&log);
        ColonyAttackEnv env;
        ColonyLoss loss(s, attack_rules(), env);
        loss.rising(kColony);
        s.rng.set_log(nullptr);
        return log.size();
    };
    EconomyState loyal = world(kPops);
    CHECK(draws(loyal) == 0);  // no conquered pops: no roll
    EconomyState settled = captive();
    settled.colonies.w8(kColony, kIntegration, 4);
    CHECK(draws(settled) == 0);
    EconomyState gone = captive();
    gone.players.w8(0, 0x24, 1);  // the old empire is gone
    CHECK(draws(gone) == 0);
}
