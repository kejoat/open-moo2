// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Turn step 15 (#141): a colony ship in orbit founds a colony on the best free planet of a star its owner controls
// alone; an id-11 building founds one without a ship; with no free planet left the base is refunded.
#include <catch2/catch_test_macros.hpp>

#include "ai_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Empire 1 (AI) controls star 0, which has one free normal planet (planet 0, slot 0); colony slot 3 is reserved for it.
EconomyState world() {
    EconomyState s;
    init_base(s);
    s.num_players = 2;
    s.num_colonies = 2;
    s.num_ships = 1;
    s.players.w8(0, 0x28, 100);
    s.players.w8(1, 0x28, 3);
    s.players.w32(1, 0x32, 1000);
    s.planets.w16(0, 0, 0xFFFF);
    s.planets.w8(0, 2, 0);
    s.planets.w8(0, 4, 3);
    s.planets.w8(0, 5, 2);
    s.planets.w8(0, 8, 5);
    s.planets.w8(0, 0xA, 2);
    s.planets.w8(0, 0xB, 2);
    for (int k = 0; k < 5; ++k) {
        s.stars.w16(0, 0x4A + 2 * k, k == 0 ? 0 : 0xFFFF);
    }
    s.stars.w8(0, 0x37, 1);
    s.colonies.w8(3, 1, 1);  // slot reserved for empire 1
    return s;
}

}  // namespace

TEST_CASE("colonise pass: a colony ship founds a colony and leaves service", "[ai][turn]") {
    EconomyState s = world();
    s.ships.w8(0, 0x11, 1);
    s.ships.w8(0, 0x63, 1);
    s.ships.w8(0, 0x64, 0);
    s.ships.w16(0, 0x65, 0);
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    Ai ai(s, econ, rules);
    const auto removed = ai.colonise_pass(1);
    REQUIRE(removed == std::vector<int>{0});
    CHECK(s.ships.u8(0, 0x64) == 5);
    CHECK(s.ships.u16(0, 0x65) == 0xFFFF);
    CHECK(s.planets.u16(0, 0) == 3);
    CHECK(s.colonies.i8(3, 0) == 1);
    CHECK(s.colonies.u8(3, 1) == 0xFF);
    CHECK(s.colonies.u16(3, 2) == 0);
    CHECK(s.colonies.u8(3, 0xA) == 1);
    CHECK(s.colonies.u32(3, 0xC) == 0x200U + 0x10 + 1 + (s.planets.u8(0, 0xB) == 0 ? 0x80U : 0U));
    CHECK(s.num_colonies == 4);
    CHECK((s.stars.u8(0, 0x33) & 2) != 0);
    CHECK((s.stars.u8(0, 0x38) & 2) != 0);
}

// Computer players settle only where nothing stands, so nothing they plan counts on fix.colony.foreign_outpost_safe,
// whether it is on or off (#1062): another empire's outpost stays, and so does an own one.
TEST_CASE("colonise pass: an outpost is no place for a computer player, whoever owns it", "[ai][turn]") {
    for (const int owner : {0, 1}) {
        CAPTURE(owner);
        EconomyState s = world();
        s.ships.w8(0, 0x11, 1);  // a colony ship in orbit
        s.ships.w8(0, 0x63, 1);
        s.ships.w8(0, 0x64, 0);
        s.ships.w16(0, 0x65, 0);
        s.colonies.w8(0, 0, static_cast<std::uint32_t>(owner));  // the outpost on the only planet
        s.colonies.w16(0, 2, 0);
        s.colonies.w8(0, 6, 1);
        s.planets.w16(0, 0, 0);
        const EconomyRules econ = classic_economy_rules();
        const AiRules rules = classic_ai_rules();
        CHECK(Ai(s, econ, rules).colonise_pass(1).empty());
        CHECK(s.colonies.i8(0, 0) == owner);
        CHECK(s.colonies.u8(0, 6) == 1);
        CHECK(s.ships.u8(0, 0x64) == 0);  // the ship waits
    }
}

TEST_CASE("colonise pass: an id-11 building founds a colony, a spent star refunds it", "[ai][turn]") {
    EconomyState s = world();
    s.num_ships = 0;
    s.colonies.w8(0, 0, 1);  // an own colony with the id-11 building building, on a second planet
    s.colonies.w16(0, 2, 1);
    s.colonies.w8(0, 0x136 + 11, 1);
    s.planets.w16(1, 0, 0);
    s.planets.w8(1, 2, 0);
    s.stars.w16(0, 0x4A + 2, 1);
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    {
        Ai ai(s, econ, rules);
        REQUIRE(ai.colonise_pass(1).empty());
        CHECK(s.planets.u16(0, 0) == 3);
        CHECK(s.colonies.u8(0, 0x136 + 11) == 0);
        CHECK(s.players.u32(1, 0x32) == 1000);  // a free planet was found: no refund
    }
    s.colonies.w8(0, 0x136 + 11, 1);
    Ai ai2(s, econ, rules);
    REQUIRE(ai2.colonise_pass(1).empty());
    CHECK(s.colonies.u8(0, 0x136 + 11) == 0);
    CHECK(s.players.u32(1, 0x32) == 1100);  // no free planet: half of the building's cost
}

TEST_CASE("colonise pass: without a reserved colony slot the ship and the base wait (#716)", "[ai][turn]") {
    const EconomyRules econ = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    EconomyState s = world();
    s.colonies.w8(3, 1, 0xFF);  // the colony table is full: nothing could be reserved
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 1, 0xFF);
    }
    s.ships.w8(0, 0x11, 1);
    s.ships.w8(0, 0x63, 1);
    s.ships.w8(0, 0x64, 0);
    s.ships.w16(0, 0x65, 0);
    {
        Ai ai(s, econ, rules);
        CHECK(ai.colonise_pass(1).empty());
        CHECK(s.ships.u8(0, 0x64) == 0);
        CHECK(s.ships.u16(0, 0x65) == 0);
        CHECK(s.planets.u16(0, 0) == 0xFFFF);
    }
    s.num_ships = 0;
    s.colonies.w8(0, 0, 1);  // the id-11 building of an own colony at the star
    s.colonies.w16(0, 2, 1);
    s.colonies.w8(0, 0x136 + 11, 1);
    s.planets.w16(1, 0, 0);
    s.planets.w8(1, 2, 0);
    s.stars.w16(0, 0x4A + 2, 1);
    Ai ai(s, econ, rules);
    CHECK(ai.colonise_pass(1).empty());
    CHECK(s.colonies.u8(0, 0x136 + 11) == 1);
}
