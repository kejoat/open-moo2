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
// Warship 0 of empire 1 waits at star 1; its trip to star 0 takes one turn. With `first` the two stars have the numbers
// first and first + 1 of a galaxy with `slots` star slots (#475).
struct World {
    EconomyState s;
    MovementState ms;
    MovementRules mr{};
    LeaderRules lr{};
    AiFleetData fd;
    AiFleetEnv env;
    int first = 0;
    int slots = kStarSlotCount;
    explicit World(int first_star = 0, int star_slots = kStarSlotCount) : first(first_star), slots(star_slots) {
        init_base(s);
        if (slots != kStarSlotCount) {
            s.stars = RecordTable(kStarRecord, slots);
            s.planets = RecordTable(kPlanetRecord, 5 * slots);
            ms.stars = RecordTable(kStarRecord, slots + 1);
        }
        fd.size_for(slots, s.planets.count(), kLayout8.slots, s.ships.count());
        s.num_players = 2;
        s.num_ships = 1;
        s.players.w8(0, 0x28, 100);
        s.players.w8(1, 0x28, 3);
        for (int p = 0; p < 2; ++p) {
            s.players.w8(p, 0x5A0, 2);   // speed
            s.players.w16(p, 0x324, 6);  // supply range
        }
        for (int st = 0; st < 2; ++st) {
            s.stars.w16(first + st, 0xF, 300 + 30 * st);
            s.stars.w16(first + st, 0x11, 300);
            s.stars.w8(first + st, 0x29, 0xFF);  // no wormhole
            s.stars.w8(first + st, 0x38, 2);     // colonised by empire 1
        }
        s.ships.w8(0, 0x63, 1);
        s.ships.w8(0, 0x64, 0);
        s.ships.w16(0, 0x65, first + 1);
        s.ships.w16(0, 0x67, 330);
        s.ships.w16(0, 0x69, 300);
        s.ships.w8(0, 0x7F, 0);
        env.num_stars = first + 2;
        fd.ship_list_count = 1;
        fd.ship_list[0] = 0;
        fd.ship_list[1] = 0;
        // the travel cache of the data pass: from star 1 to star 0 in one turn, first hop star 0
        const auto c = static_cast<std::size_t>((first + 1) * slots * 0x20 + first * 0x20 + 1 * 4);
        fd.stop_cache[c] = 1;
        fd.stop_cache[c + 1] = static_cast<std::uint8_t>(first);
        fd.stop_cache[c + 2] = 1;
        fd.stop_cache[c + 3] = 0;
    }
    void threat(std::uint32_t at, std::uint32_t reach_value, AiData& d, int from_turn = 1) {
        if (slots != kStarSlotCount) {
            d.size_for(slots, s.planets.count(), kLayout8.slots, s.colonies.count());
        }
        fd.visible[static_cast<std::size_t>(first * 8)] = 1;  // seen at the star (not en route at turn 0)
        for (int t = from_turn; t < 10; ++t) {
            d.enroute[static_cast<std::size_t>(first * 80 + t)] = 1;
            put32(fd.at_star, first * 0xA00 + 0 * 0x140 + 1 * 0x28 + t * 4, at);
        }
        for (int t = 0; t < 10; ++t) {
            put32(fd.reach, first * 0xA00 + 1 * 0x140 + 0 * 0x28 + t * 4, reach_value);
        }
    }
    static void put32(ByteTable& v, int off, std::uint32_t x) {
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

TEST_CASE("defence: a warship goes to a threatened star above 127 of a larger galaxy (#475)", "[ai][fleets][large]") {
    constexpr int kStar = 150;
    World w(kStar, 214);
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
    CHECK(w.s.ships.u8(0, 0x64) == 2);  // move ordered
    CHECK(w.s.ships.i16(0, 0x65) == 1000 + kStar);
    CHECK(f.star_marks()[10 * kStar] == 0);
}

TEST_CASE("defence: a star the empire cannot hold is given up and marked", "[ai][fleets]") {
    World w;
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(w.s, econ, rules);
    ai.strengths().assign(8, 0);
    ai.strengths()[0] = 100;
    w.threat(500, 50, ai.data(), 0);                  // the threat exceeds what the empire can bring in every turn
    ai.data().empire[ai.data().rows.info(1, 6)] = 5;  // not weak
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

// Seen in the original on 2026-12-28: after a visit of the colonies list the byte is larger than the trip, and the ship
// stays (#2049).
TEST_CASE("defence: with the bytes of the colonies list the defender of a weak empire stays at home (#2049)",
          "[ai][fleets]") {
    CHECK(AiFleets::bytes_after_colonies_list().size() == static_cast<std::size_t>(kStarSlotCount));
    constexpr int kStar = 21;
    for (const bool seen : {false, true}) {
        INFO("list seen " << seen);
        World w(kStar);
        const EconomyRules econ = classic_economy_rules();
        const AiRules rules = classic_ai_rules();
        Ai ai(w.s, econ, rules);
        ai.strengths().assign(8, 0);
        ai.strengths()[0] = 100;
        w.threat(500, 50, ai.data());
        const AiFleetEnv plain{.num_stars = kStar + 2};
        AiFleets f(ai, w.ms, w.mr, w.lr, w.fd, plain);
        if (seen) {
            f.set_defence_stale_bytes(AiFleets::bytes_after_colonies_list());
        }
        f.set_empire(1);
        f.defence();
        CHECK(w.s.ships.u8(0, 0x64) == (seen ? 0 : 2));  // in orbit still, or on its way
    }
}
