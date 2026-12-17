// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the small turn steps (issue #141 part 4b) on synthetic states: crew training (27), the star discoveries at
// the end of step 25, the star controller pass with the colony slot reservation (40), the contact recalculation (41)
// and the first contact of a human empire (42). No game data; the parity with the recorded turns is in
// turn_parity_test.cpp.
#include "openmoo2/sim/turn_small.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// A state whose ship slots are all free (mode 5), so only the ships a test sets up take part.
TurnState free_ships_state(int players) {
    TurnState t;
    t.rng.set_seed(0x2468ACE1U);
    t.num_players = players;
    for (int i = 0; i < kShipSlotCount; ++i) {
        t.ships.w8(i, 0x64, 5);
        t.ships.w16(i, 0x65, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        t.colonies.w16(c, 2, 0xFFFF);
    }
    return t;
}

void set_ship(TurnState& t, int i, int owner, int mode, int star, int kind = 0) {
    t.ships.w8(i, 0x63, owner);
    t.ships.w8(i, 0x64, mode);
    t.ships.w16(i, 0x65, star);
    t.ships.w8(i, 0x11, kind);
    t.num_ships = std::max(t.num_ships, i + 1);
}

}  // namespace

TEST_CASE("turn small: the rule file has the values of the Classic ruleset", "[sim][turn]") {
    const TurnRules r = classic_rules();
    CHECK(r.small.crew_level_start == std::array<std::int32_t, 5>{0, 50, 150, 500, 1000});
    CHECK(r.small.crew_xp_cap == 500);
    CHECK(r.small.discovery_cash[0] == 50);
    CHECK(r.small.discovery_cash[1] == 100);
    CHECK(r.small.discovery_marker[4] == 90);
}

TEST_CASE("turn small: crew training adds one point and the best colony leader skill, capped, and sets the level",
          "[sim][turn]") {
    const TurnRules r = classic_rules();
    TurnState t = free_ships_state(2);
    set_ship(t, 0, 0, 4, 0);  // empire 0, not in orbit
    t.ships.w16(0, 0x72, 10);
    set_ship(t, 1, 1, 4, 0);
    t.ships.w16(1, 0x72, 499);
    crew_training(t, r.small, r.leaders);
    CHECK(t.ships.u16(0, 0x72) == 11);
    CHECK(t.ships.u8(0, 0x71) == 0);
    CHECK(t.ships.u16(1, 0x72) == 500);  // cap
    CHECK(t.ships.u8(1, 0x71) == 3);
    // A colony leader of empire 0 with the plain training skill at level 0 adds (level + 1) more.
    t.leaders.w8(0, 0x23, 1);
    t.leaders.w8(0, 0x39, 1);
    t.leaders.w8(0, 0x37, 0);
    t.leaders.w8(0, 0x3A, 0);
    t.leaders.w32(0, 0x2A, 0x40);
    crew_training(t, r.small, r.leaders);
    CHECK(t.ships.u16(0, 0x72) == 11 + 1 + 1);
    CHECK(t.ships.u16(1, 0x72) == 500);
}

TEST_CASE("turn small: a one-shot cash find goes to the empire with a ship there and leaves a marker", "[sim][turn]") {
    const TurnRules r = classic_rules();
    TurnState t = free_ships_state(2);
    t.num_stars = 3;
    t.stars.w8(0, 0x28, 2);  // 50 BC
    t.stars.w8(1, 0x28, 3);  // 100 BC
    t.stars.w8(2, 0x28, 2);  // monster there: nothing happens
    set_ship(t, 0, 1, 0, 0);
    set_ship(t, 1, 0, 0, 1);
    set_ship(t, 2, 0, 0, 2);
    set_ship(t, 3, 9, 0, 2);  // a monster (owner 8 and above)
    t.players.w32(0, 0x32, 10);
    t.players.w32(1, 0x32, 20);
    const StarPresence presence = star_presence(t);
    t.rng.set_log(nullptr);
    star_discoveries(t, r.small, presence);
    CHECK(t.stars.u8(0, 0x28) == 51);  // marker 50 + empire 1
    CHECK(t.stars.u8(1, 0x28) == 60);  // marker 60 + empire 0
    CHECK(t.stars.u8(2, 0x28) == 2);
    CHECK(t.players.u32(1, 0x32) == 70);
    CHECK(t.players.u32(0, 0x32) == 110);
    // Next turn the markers go away together with the planet specials.
    t.stars.w16(0, 0x4A, 0);
    t.planets.w8(0, 0xF, 5);
    star_discoveries(t, r.small, StarPresence{});
    CHECK(t.stars.u8(0, 0x28) == 0);
    CHECK(t.planets.u8(0, 0xF) == 0);
}

TEST_CASE("turn small: the controller pass gives a star to its sole settler and reserves free colony slots",
          "[sim][turn]") {
    TurnState t = free_ships_state(2);
    t.num_stars = 2;
    t.stardate = 35001;
    for (int s = 0; s < 2; ++s) {
        for (int k = 0; k < 5; ++k) {
            t.stars.w16(s, 0x4A + 2 * k, 0xFFFF);
        }
    }
    // Star 0 has two free kind-3 planets (0 and 1); empire 1 has a colony ship there.
    for (int p = 0; p < 2; ++p) {
        t.stars.w16(0, 0x4A + 2 * p, p);
        t.planets.w16(p, 0, 0xFFFF);
        t.planets.w8(p, 2, 0);
        t.planets.w8(p, 4, 3);
    }
    set_ship(t, 0, 1, 0, 0, 1);
    star_controller_pass(t, 100);
    CHECK(t.stars.u8(0, 0x37) == 1);
    CHECK(t.stars.u8(1, 0x37) == 0xFF);
    // Two reservations for empire 1; every other slot stays 0xFF.
    int reserved = 0;
    for (int c = 0; c < kColonySlotCount; ++c) {
        if (t.colonies.u8(c, 1) == 1) {
            ++reserved;
        }
        CHECK((t.colonies.u8(c, 1) == 1 || t.colonies.u8(c, 1) == 0xFF));
    }
    CHECK(reserved == 2);
    CHECK(t.colonies.u8(0, 1) == 1);
}

TEST_CASE("turn small: a building-11 colony at a star its empire does not hold is refunded", "[sim][turn]") {
    TurnState t = free_ships_state(2);
    t.num_stars = 1;
    t.num_colonies = 1;
    t.stars.w16(0, 0x4A, 0);
    for (int k = 1; k < 5; ++k) {
        t.stars.w16(0, 0x4A + 2 * k, 0xFFFF);
    }
    t.planets.w16(0, 0, 0);  // the colony's planet
    t.planets.w8(0, 2, 0);
    t.planets.w8(0, 4, 3);
    t.colonies.w8(0, 0, 0);
    t.colonies.w16(0, 2, 0);
    t.colonies.w8(0, 0x136 + 11, 1);
    t.players.w32(0, 0x32, 5);
    star_controller_pass(t, 100);  // nothing settleable is left: the base is refunded
    CHECK(t.colonies.u8(0, 0x136 + 11) == 0);
    CHECK(t.players.u32(0, 0x32) == 105);
}

TEST_CASE("turn small: two colonies within one and a half ranges meet, a far one does not", "[sim][turn]") {
    const TurnRules r = classic_rules();
    MovementState ms;
    ms.num_players = 3;
    ms.num_stars = 3;
    ms.num_colonies = 3;
    const int x[3] = {0, 100, 2000};
    for (int s = 0; s < 3; ++s) {
        ms.stars.w16(s, 0xF, x[s]);
        ms.stars.w16(s, 0x11, 0);
        ms.stars.w8(s, 0x38, s == 0 ? 1 : (s == 1 ? 2 : 4));  // star s is colonised by empire s
        ms.planets.w8(s, 2, s);
        ms.planets.w16(s, 0, s);
        ms.colonies.w8(s, 0, s);
        ms.colonies.w16(s, 2, s);
        ms.players.w16(s, 0x324, 4);  // range 4 parsecs-units: 120 units, 180 with the half
    }
    // Old rows: empire 2 believes it is in contact with empire 0, nobody else does.
    ms.players.w8(2, 0x584 + 0, 1);
    Movement mv(ms, r.movement, r.leaders);
    contact_recalc(ms, mv);
    CHECK(ms.players.u8(0, 0x584 + 1) == 1);
    CHECK(ms.players.u8(1, 0x584 + 0) == 1);
    CHECK(ms.players.u8(0, 0x584 + 2) == 0);
    CHECK(ms.players.u8(2, 0x584 + 0) == 0);
    CHECK(ms.players.u8(0, 0x584) == 1);
    CHECK(ms.players.u8(2, 0x584 + 2) == 1);
    CHECK((ms.players.u8(0, 0x58C) & 2) != 0);  // a new contact with empire 1
    CHECK(ms.players.u8(0, 0x58D + 1) == 1);
    CHECK(ms.moved[0] == 1);
    CHECK(ms.moved[2] == 1);  // its row changed (the poked contact went)
}

TEST_CASE("turn small: the free ship slots go to the invaders, the viewer and the empires in the original's order",
          "[sim][turn]") {
    const TurnRules r = classic_rules();
    TurnState t = free_ships_state(3);
    t.stardate = 35001;  // 35001 mod 3 = 0: the round robin starts with empire 0
    t.game_mode = 1;     // no slots for the viewer
    // Empire 0 queues two ships (one item each), empire 1 one; a queue word of -100 or less is not an item.
    for (int c = 0; c < 3; ++c) {
        t.colonies.w8(c, 0, c == 2 ? 1 : 0);
        t.colonies.w16(c, 2, c);
        t.colonies.w8(c, 6, 0);
        for (int k = 0; k < 7; ++k) {
            t.colonies.w16(c, 0x115 + 2 * k, 0xFF00);  // -256: no item
        }
        t.num_colonies = c + 1;
    }
    t.colonies.w16(0, 0x115, 0xFFFF);
    t.colonies.w16(1, 0x115, 0xFFFE);
    t.colonies.w16(2, 0x115, 0xFFFD);
    t.invader_built[0] = 1;
    t.invader_built[8] = 1;  // two built: reserve 2 + 2 = 4
    ship_slots_reserve(t, r.small, 0);
    for (int i = 0; i < 4; ++i) {
        CHECK(t.ships.u8(i, 0x63) == 8);
    }
    // 2 for empire 0, 1 for empire 1, from empire 0: 0, 1, 0 (empire 0 has two items).
    CHECK(t.ships.u8(4, 0x63) == 0);
    CHECK(t.ships.u8(5, 0x63) == 1);
    CHECK(t.ships.u8(6, 0x63) == 0);
    // The rest goes round the empires whose control byte is 0, from where the round robin stopped.
    CHECK(t.ships.u8(7, 0x63) == 1);
    CHECK(t.ships.u8(8, 0x63) == 2);
    CHECK(t.ships.u8(9, 0x63) == 0);
}

TEST_CASE("turn small: the viewer gets slots for its queued ships in single player", "[sim][turn]") {
    const TurnRules r = classic_rules();
    TurnState t = free_ships_state(2);
    t.stardate = 35001;
    t.game_mode = 0;
    t.num_colonies = 1;
    t.colonies.w8(0, 0, 1);
    t.colonies.w16(0, 2, 0);
    for (int k = 0; k < 7; ++k) {
        t.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);  // seven items
    }
    ship_slots_reserve(t, r.small, 1);
    // Two slots are always kept for the invaders (the count of built invader ships plus two), then the viewer's.
    CHECK(t.ships.u8(0, 0x63) == 8);
    CHECK(t.ships.u8(1, 0x63) == 8);
    for (int i = 2; i < 9; ++i) {
        CHECK(t.ships.u8(i, 0x63) == 1);
    }
}

TEST_CASE("turn small: the treaty values grow by a fifth of the target and the citizen counters are recounted",
          "[sim][turn]") {
    const TurnRules r = classic_rules();
    TurnState t = free_ships_state(2);
    t.rng.set_seed(7);
    t.num_colonies = 2;
    for (int c = 0; c < 2; ++c) {
        t.colonies.w8(c, 0, c);
        t.colonies.w16(c, 2, c);
        t.colonies.w8(c, 0xA, 3);
        t.colonies.w32(c, 0xC, 0x0);     // kind 0: own citizen
        t.colonies.w32(c, 0x10, 0x8);    // kind 8 without the bit: not counted
        t.colonies.w32(c, 0x14, 0x108);  // kind 8 with 0x100: counted for the second counter
    }
    // Both empires have a research treaty with the other; counters 20 and 30 give base 10, science pick 2 (100 %).
    for (int p = 0; p < 2; ++p) {
        t.players.w8(p, 0x89F, 2);
        t.players.w8(p, 0x637 + (1 - p), 1);
        t.players.w16(p, 0x5C4, 20 + 10 * p);
        t.players.w16(p, 0x5C6 + 2 * (1 - p), 0);
    }
    treaty_values_step(t, r.small, [](int) { return 0; });
    // The counters are recounted first thing after the growth: 2 and 3 per empire.
    CHECK(t.players.u16(0, 0x5A2) == 1);
    CHECK(t.players.u16(0, 0x5C4) == 2);
    // Target 20 / 2 = 10 for both; the growth is 10 / 5 = 2 (the remainder is 0: no draw).
    CHECK(t.players.i16(0, 0x5D6 + 2) == 10);
    CHECK(t.players.i16(0, 0x5C6 + 2) == 2);
    CHECK(t.players.i16(1, 0x5C6) == 2);
}

TEST_CASE("turn small: the artifact special pays its technologies through the callback and joins a colony",
          "[sim][turn]") {
    const TurnRules r = classic_rules();
    TurnState t = free_ships_state(2);
    t.num_stars = 2;
    t.stars.w8(0, 0x28, 10);
    t.stars.w8(1, 0x28, 7);
    set_ship(t, 0, 1, 0, 0);
    set_ship(t, 1, 0, 0, 1);
    const StarPresence presence = star_presence(t);
    int artifacts_for = -1;
    std::pair<int, int> joined{-1, -1};
    DiscoveryEffects fx;
    fx.artifacts = [&artifacts_for](int e) { artifacts_for = e; };
    fx.join = [&joined](int star, int e) {
        joined = {star, e};
        return true;
    };
    star_discoveries(t, r.small, presence, fx);
    CHECK(artifacts_for == 1);
    CHECK(t.stars.u8(0, 0x28) == 91);
    CHECK(t.stars.u8(0, 0x70) == 1);
    CHECK(joined == std::pair<int, int>{1, 0});
    CHECK(t.stars.u8(1, 0x28) == 70);
    // The artifacts are found only once: a second pass leaves the star alone after the marker is cleared.
    artifacts_for = -1;
    t.stars.w8(0, 0x28, 10);
    star_discoveries(t, r.small, presence, fx);
    CHECK(artifacts_for == -1);
}
