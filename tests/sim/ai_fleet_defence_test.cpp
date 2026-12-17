// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet planner's defence moves (#192, docs/re/ai-fleet-planner.md section 5) on small synthetic worlds; the
// data-gated comparison with the model is ai_fleet_defence_parity_test.cpp.
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai_fleets.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Empire 1 (AI) owns stars 0 and 1 (one parsec apart); empire 0's ships are seen at star 0 and reach it from turn 1 on.
// Warship 0 of empire 1 waits at star 1; its trip to star 0 takes one turn.
struct World {
    EconomyState s;
    MovementState ms;
    MovementRules mr{};
    LeaderRules lr{};
    AiFleetData fd;
    AiFleetEnv env;
    World() {
        init_base(s);
        s.num_players = 2;
        s.num_ships = 1;
        s.players.w8(0, 0x28, 100);
        s.players.w8(1, 0x28, 3);
        for (int p = 0; p < 2; ++p) {
            s.players.w8(p, 0x5A0, 2);   // speed
            s.players.w16(p, 0x324, 6);  // supply range
        }
        for (int st = 0; st < 2; ++st) {
            s.stars.w16(st, 0xF, 300 + 30 * st);
            s.stars.w16(st, 0x11, 300);
            s.stars.w8(st, 0x29, 0xFF);  // no wormhole
            s.stars.w8(st, 0x38, 2);     // colonised by empire 1
        }
        s.ships.w8(0, 0x63, 1);
        s.ships.w8(0, 0x64, 0);
        s.ships.w16(0, 0x65, 1);
        s.ships.w16(0, 0x67, 330);
        s.ships.w16(0, 0x69, 300);
        s.ships.w8(0, 0x7F, 0);
        env.num_stars = 2;
        fd.ship_list_count = 1;
        fd.ship_list[0] = 0;
        fd.ship_list[1] = 0;
        // the travel cache of the data pass: from star 1 to star 0 in one turn, first hop star 0
        const std::size_t c = 1 * 0x900 + 0 * 0x20 + 1 * 4;
        fd.stop_cache[c] = 1;
        fd.stop_cache[c + 1] = 0;
        fd.stop_cache[c + 2] = 1;
        fd.stop_cache[c + 3] = 0;
    }
    void threat(std::uint32_t at, std::uint32_t reach_value, AiData& d, int first = 1) {
        fd.visible[0 * 8 + 0] = 1;  // seen at the star (not en route at turn 0)
        for (int t = first; t < 10; ++t) {
            d.enroute[static_cast<std::size_t>(0 * 80 + 0 * 10 + t)] = 1;
            put32(fd.at_star, 0 * 0xA00 + 0 * 0x140 + 1 * 0x28 + t * 4, at);
        }
        for (int t = 0; t < 10; ++t) {
            put32(fd.reach, 0 * 0xA00 + 1 * 0x140 + 0 * 0x28 + t * 4, reach_value);
        }
    }
    static void put32(std::vector<std::uint8_t>& v, int off, std::uint32_t x) {
        for (int k = 0; k < 4; ++k) {
            v[static_cast<std::size_t>(off + k)] = static_cast<std::uint8_t>(x >> (8 * k));
        }
    }
};

}  // namespace

TEST_CASE("defence: ratios compare like fractions", "[ai][fleets]") {
    CHECK(AiFleets::compare_ratios(1, 3, 1, 2) == -1);
    CHECK(AiFleets::compare_ratios(2, 4, 3, 6) == 0);
    CHECK(AiFleets::compare_ratios(7, 5, 4, 3) == 1);
    CHECK(AiFleets::compare_ratios(0, 9, 0, 1) == 0);
    CHECK(AiFleets::compare_ratios(0, 9, 1, 100) == -1);
    CHECK(AiFleets::compare_ratios(1, 100, 0, 9) == 1);
    CHECK(AiFleets::compare_ratios(0xFFFFFFFFU, 0xFFFFFFFEU, 0xFFFFFFFEU, 0xFFFFFFFDU) == -1);
    CHECK(AiFleets::compare_ratios(355, 113, 22, 7) == -1);
}

TEST_CASE("defence: a warship that can cover a threatened star goes there", "[ai][fleets]") {
    World w;
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.strengths().assign(8, 0);
    ai.strengths()[0] = 100;  // ship 0 against empire 0
    w.threat(10, 0xFFFFFFFFU, ai.data());
    AiFleets f(ai, w.ms, w.mr, w.lr, w.fd, w.env);
    f.set_empire(1);
    f.defence();
    CHECK(w.s.ships.u8(0, 0x7F) == 5);
    CHECK(w.s.ships.u8(0, 0x64) == 2);      // move ordered
    CHECK(w.s.ships.i16(0, 0x65) == 1000);  // to star 0
    CHECK(f.star_marks()[0] == 0);
}

TEST_CASE("defence: a star the empire cannot hold is given up and marked", "[ai][fleets]") {
    World w;
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.strengths().assign(8, 0);
    ai.strengths()[0] = 100;
    w.threat(500, 50, ai.data(), 0);  // the threat exceeds what the empire can bring in every turn
    ai.data().empire[static_cast<std::size_t>(1 * kAiEmpireInfo + 6)] = 5;  // not weak
    AiFleets f(ai, w.ms, w.mr, w.lr, w.fd, w.env);
    f.set_empire(1);
    f.defence();
    CHECK(w.s.ships.u8(0, 0x7F) == 0);
    for (int t = 0; t < 10; ++t) {
        CHECK(f.star_marks()[static_cast<std::size_t>(t)] == 1);
    }
}

TEST_CASE("defence: a weak empire keeps its last threatened star and still sends the defender", "[ai][fleets]") {
    World w;
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.strengths().assign(8, 0);
    ai.strengths()[0] = 100;
    w.threat(500, 50, ai.data());  // colonised-star count 0: weak
    AiFleets f(ai, w.ms, w.mr, w.lr, w.fd, w.env);
    f.set_empire(1);
    f.defence();
    CHECK(f.star_marks()[0] == 0);
    CHECK(w.s.ships.u8(0, 0x7F) == 5);  // never covered: the stale "first covered" byte (0xFF) lets it go
}
