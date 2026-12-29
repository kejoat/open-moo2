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
#include <functional>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic turn rules from data/rules.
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

// Fills the owner, mode, star and kind fields of a ship record.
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
    t.invaders.built[0] = 1;
    t.invaders.built[8] = 1;  // two built: reserve 2 + 2 = 4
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

// opt.newgame.room_for_ships (#1382): in the longer table nobody comes first, and the last slots go to each living
// empire as often, whoever is out of the game.
TEST_CASE("turn small: in a table with more room the last ship slots go to all empires in turn (#1382)",
          "[sim][turn][limits]") {
    const TurnRules r = classic_rules();
    constexpr int kEmpires = 5, kTurns = 42;
    // `slots` are left behind the two of the invaders; the empires 1 and 2 are out, 0 sits at the computer.
    const auto shares = [&r](int slots, bool longer) {
        TurnState t = free_ships_state(kEmpires);
        t.game_mode = 0;
        t.ships = RecordTable(kShipRecord, longer ? kMostShipSlots : kShipSlotCount);
        t.num_ships = t.ships.count();
        t.num_colonies = kEmpires;
        for (int c = 0; c < kEmpires; ++c) {
            const bool out = c == 1 || c == 2;
            t.players.w8(c, 0x24, out ? 1 : 0);
            t.colonies.w8(c, 0, out ? 0xFF : c);
            t.colonies.w16(c, 2, c);
            t.colonies.w8(c, 6, 0);
            for (int k = 0; k < 7; ++k) {
                t.colonies.w16(c, 0x115 + 2 * k, 0xFFFF);
            }
        }
        std::array<int, kEmpires> got{};
        const int first = t.ships.count() - slots - 2;
        for (int turn = 0; turn < kTurns; ++turn) {
            t.stardate = 35001 + turn;
            for (int i = 0; i < t.ships.count(); ++i) {
                t.ships.w8(i, 0x63, 0);
                t.ships.w8(i, 0x64, i < first ? 0 : 5);
            }
            ship_slots_reserve(t, r.small, 0);
            for (int i = first + 2; i < t.ships.count(); ++i) {
                ++got.at(static_cast<std::size_t>(t.ships.u8(i, 0x63)));
            }
        }
        return got;
    };
    for (const int slots : {1, 2, 3}) {
        INFO("slots " << slots);
        CHECK(shares(slots, true) ==
              std::array<int, kEmpires>{slots * kTurns / 3, 0, 0, slots * kTurns / 3, slots * kTurns / 3});
        // The original's table: the player at the computer takes them all.
        CHECK(shares(slots, false) == std::array<int, kEmpires>{slots * kTurns, 0, 0, 0, 0});
    }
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

TEST_CASE("turn small: governments 6 and 7 leave the base of a treaty as it is (#271)", "[sim][turn]") {
    const TurnRules r = classic_rules();
    for (const int government : {6, 7}) {
        TurnState t = free_ships_state(2);
        t.num_colonies = 0;
        for (int p = 0; p < 2; ++p) {
            t.players.w8(p, 0x89F, static_cast<std::uint8_t>(government));
            for (const int flag : {0x62F, 0x637}) {
                t.players.w8(p, flag + (1 - p), 1);
            }
            for (const int counter : {0x5A2, 0x5C4}) {
                t.players.w16(p, counter, 12);  // base 6
            }
        }
        treaty_values_step(t, r.small, [](int) { return 0; });
        for (const int target : {0x5B4, 0x5D6}) {
            CHECK(t.players.i16(0, target + 2) == 6);
            CHECK(t.players.i16(1, target) == 6);
        }
    }
}

TEST_CASE("turn small: pirates at a star of one partner halve what a trade treaty grows to (#944)", "[sim][turn]") {
    const TurnRules r = classic_rules();
    // Empires 0 to 2, each with a colony at the star of its number, trade and research treaties 0-1 and 0-2; the
    // counters of 40 give the base 20. Returns the targets of the trade treaties 0-1, 1-0 and 0-2 and of the research
    // treaty 0-1.
    const auto targets = [&r](int slot, int state, int star, int value_now) {
        TurnState t = free_ships_state(3);
        t.num_stars = 4;
        t.events.w8(slot, 1, state);
        t.events.w16(slot, 3, static_cast<std::uint16_t>(star));
        for (int p = 0; p < 3; ++p) {
            t.stars.set_mask(p, 0x38, 1 << p);
            t.players.w8(p, 0x89F, 2);
            t.players.w16(p, 0x5A2, 40);
            t.players.w16(p, 0x5C4, 40);
        }
        for (const auto& [p, q] : {std::pair{0, 1}, std::pair{1, 0}, std::pair{0, 2}, std::pair{2, 0}}) {
            t.players.w8(p, 0x62F + q, 1);
            t.players.w8(p, 0x637 + q, 1);
            t.players.w16(p, 0x5A4 + 2 * q, static_cast<std::uint16_t>(value_now));
        }
        treaty_values_step(t, r.small, [](int) { return 0; });
        if (value_now > 20) {  // a value above the target drops to it at once
            CHECK(t.players.i16(0, 0x5A4 + 2) == t.players.i16(0, 0x5B4 + 2));
        }
        return std::array<int, 4>{t.players.i16(0, 0x5B4 + 2), t.players.i16(1, 0x5B4), t.players.i16(0, 0x5B4 + 4),
                                  t.players.i16(0, 0x5D6 + 2)};
    };
    using Four = std::array<int, 4>;
    for (int state = 0; state < 8; ++state) {
        INFO("state " << state);
        const bool running = state == 2 || state == 4 || state == 6;
        CHECK(targets(14, state, 0, 0) == (running ? Four{10, 10, 10, 20} : Four{20, 20, 20, 20}));
        CHECK(targets(14, state, 1, 0) == (running ? Four{10, 10, 20, 20} : Four{20, 20, 20, 20}));
        CHECK(targets(14, state, 2, 0) == (running ? Four{20, 20, 10, 20} : Four{20, 20, 20, 20}));
    }
    CHECK(targets(14, 2, 0, 200) == Four{10, 10, 10, 20});
    // Another event, a star of nobody or no star: nothing happens.
    CHECK(targets(13, 2, 0, 0) == Four{20, 20, 20, 20});
    CHECK(targets(14, 2, 3, 0) == Four{20, 20, 20, 20});
    CHECK(targets(14, 2, -1, 0) == Four{20, 20, 20, 20});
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
    fx.artifacts = [&artifacts_for](int, int e) { artifacts_for = e; };
    fx.join = [&joined](int star, int e) {
        joined = {star, e};
        return NativesJoin::yes;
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

TEST_CASE("turn small: a hostile warship in orbit blockades a colony and costs attitude (#192)", "[sim][turn]") {
    constexpr int kBlocked = 0x2A, kBlockers = 0x2B, kColonies = 0x38, kTreaty = 0x627;
    TurnState t = free_ships_state(3);
    t.num_stars = 3;
    t.stars.w8(0, kColonies, 0b010);
    t.stars.w8(1, kColonies, 0b011);  // both have a colony: a blockade without a cost
    t.stars.w8(2, kColonies, 0b110);
    t.stars.w8(2, kBlocked, 0xFF);  // an old mark goes
    t.players.w8(0, kTreaty + 1, 4);
    set_ship(t, 0, 0, 0, 0);
    set_ship(t, 1, 0, 0, 1);
    set_ship(t, 2, 0, 0, 2, 1);  // a colony ship blocks nothing
    set_ship(t, 3, 2, 0, 0);     // at peace with empire 1
    set_ship(t, 4, 10, 0, 2);    // a monster blocks every empire
    std::vector<std::array<int, 4>> calls;
    std::vector<Draw> log;
    t.rng.set_log(&log);
    star_blockade_pass(t, [&calls](int amount, int blocker, int blocked, int star) {
        calls.push_back({amount, blocker, blocked, star});
    });
    t.rng.set_log(nullptr);
    CHECK(t.stars.u8(0, kBlocked) == 0b010);
    CHECK(t.stars.u8(0, kBlockers + 1) == 0b001);
    CHECK(t.stars.u8(1, kBlocked) == 0b010);
    CHECK(t.stars.u8(2, kBlocked) == 0b110);
    CHECK(t.stars.u8(2, kBlockers + 1) == 0);
    REQUIRE(calls.size() == 1);
    CHECK(log.size() == 1);
    CHECK(calls[0][0] <= -1);
    CHECK(calls[0][0] >= -5);
    CHECK(calls[0][1] == 0);
    CHECK(calls[0][2] == 1);
    CHECK(calls[0][3] == 0);
}

TEST_CASE("turn small: pops on their way arrive, or are lost without room or at a blockaded star (#192)",
          "[sim][turn]") {
    constexpr int kCount = 0x40, kList = 0x42, kPops = 0x0A, kPopList = 0x0C;
    const auto start = [] {
        TurnState t = free_ships_state(1);
        t.num_stars = 1;
        t.num_colonies = 1;
        t.planets.w16(5, 0, 0);
        t.planets.w8(5, 2, 0);
        t.colonies.w8(0, 0, 0);
        t.colonies.w16(0, 2, 5);
        t.colonies.w8(0, kPops, 1);
        // two pops of race 0 to planet 5: a worker that arrives now and one with three turns left
        t.players.w16(0, kCount, 2);
        t.players.w32(0, kList, (5U << 8) | (1U << 20) | (1U << 24));
        t.players.w32(0, kList + 4, (5U << 8) | (3U << 20));
        return t;
    };
    TurnState t = start();
    pop_transports_step(t, [](int, int) { return 4; });
    CHECK(t.colonies.u8(0, kPops) == 2);
    CHECK((t.colonies.u32(0, kPopList + 4) & 0x3FF) == (0x200U | (1U << 7)));
    CHECK(t.players.i16(0, kCount) == 1);
    CHECK(((t.players.u32(0, kList) >> 20) & 0xF) == 2);

    TurnState full = start();
    pop_transports_step(full, [](int, int) { return 1; });
    CHECK(full.colonies.u8(0, kPops) == 1);
    CHECK(full.players.i16(0, kCount) == 1);  // lost

    TurnState blocked = start();
    blocked.stars.w8(0, 0x2A, 1);
    pop_transports_step(blocked, [](int, int) { return 4; });
    CHECK(blocked.colonies.u8(0, kPops) == 1);
    CHECK(blocked.players.i16(0, kCount) == 1);

    // Why nobody moved in goes to the report; the original tells of a blockade and a full colony only (#1301).
    const auto why = [&start](const std::function<void(TurnState&)>& change) {
        TurnState s = start();
        change(s);
        std::pair<int, SettlersLost> out{-1, SettlersLost::no};
        pop_transports_step(
            s, [](int, int) { return 4; },
            [&out](int, int, int, int killed, bool, SettlersLost lost) { out = {killed, lost}; });
        CHECK((s.colonies.u8(0, kPops) == 2) == (out == std::pair{0, SettlersLost::no}));
        return out.second;
    };
    CHECK(why([](TurnState&) {}) == SettlersLost::no);
    CHECK(why([](TurnState& s) {
              s.events.w8(25, 1, 2);
              s.events.w16(25, 3, 0);
          }) == SettlersLost::star_closed);
    CHECK(why([](TurnState& s) { s.colonies.w8(0, 0, 1); }) == SettlersLost::colony_gone);
    CHECK(why([](TurnState& s) { s.colonies.w8(0, 6, 1); }) == SettlersLost::colony_gone);  // an outpost
    CHECK(why([](TurnState& s) { s.planets.w16(5, 0, 0xFFFF); }) == SettlersLost::colony_gone);
}

TEST_CASE("turn small: ships in orbit take the best drive and are repaired at an own colony (#192)", "[sim][turn]") {
    constexpr int kDrive = 0x13, kSpeed = 0x60, kDamage = 0x7B, kLeft = 0x1F, kWeapons = 0x1E;
    TurnState t = free_ships_state(1);
    t.num_stars = 2;
    t.stars.w8(0, 0x38, 1);
    for (int s = 0; s < 3; ++s) {
        set_ship(t, s, 0, s == 2 ? 1 : 0, s == 1 ? 1 : 0);  // at home, at an empty star, in flight
        t.ships.w8(s, kDrive, 1);
        t.ships.w8(s, kSpeed, 12);
        t.ships.w16(s, kDamage, 30);
        t.ships.w8(s, kWeapons, 5);
        t.ships.w8(s, kLeft, 2);
    }
    ships_refresh(t, {3, 0, 0, 0, 0, 0, 0, 0}, [](int drive, int) { return 2 * drive; });
    CHECK(t.ships.u8(0, kDrive) == 3);
    CHECK(t.ships.u8(0, kSpeed) == 16);
    CHECK(t.ships.u16(0, kDamage) == 0);
    CHECK(t.ships.u8(0, kLeft) == 5);
    CHECK(t.ships.u8(1, kDrive) == 3);
    CHECK(t.ships.u16(1, kDamage) == 30);
    CHECK(t.ships.u8(1, kLeft) == 2);
    CHECK(t.ships.u8(2, kDrive) == 1);

    // A monster is whole again after every turn, at a foreign star and in flight as well; its drive stays.
    set_ship(t, 0, 9, 1, 0);
    set_ship(t, 1, 10, 0, 1);
    for (const int s : {0, 1}) {
        t.ships.w8(s, kDrive, 1);
        t.ships.w16(s, kDamage, 30);
        t.ships.w8(s, kLeft, 2);
    }
    ships_refresh(t, {3, 0, 0, 0, 0, 0, 0, 0}, [](int drive, int) { return 2 * drive; });
    for (const int s : {0, 1}) {
        CHECK(t.ships.u8(s, kDrive) == 1);
        CHECK(t.ships.u16(s, kDamage) == 0);
        CHECK(t.ships.u8(s, kLeft) == 5);
    }
}

TEST_CASE("turn small: the hold mark goes when an empire is alone at the star (#192)", "[sim][turn]") {
    constexpr int kHold = 0x36;
    TurnState t = free_ships_state(2);
    t.num_stars = 2;
    t.num_colonies = 0;
    t.stars.w8(0, kHold, 0b01);
    t.stars.w8(1, kHold, 0b01);
    set_ship(t, 0, 0, 0, 0);
    set_ship(t, 1, 0, 0, 1);
    set_ship(t, 2, 1, 0, 1);
    star_hold_marks(t);
    CHECK(t.stars.u8(0, kHold) == 0);
    CHECK(t.stars.u8(1, kHold) == 1);
}

TEST_CASE("turn small: a mod's divisor of the training skill keeps the trainer's point (#2117)", "[sim][turn]") {
    TurnRules r = classic_rules();
    for (const int skill : r.small.crew_training_skills) {
        r.leaders.skills[static_cast<std::size_t>(skill)][3] = 32768;
    }
    TurnState t = free_ships_state(2);
    set_ship(t, 0, 0, 4, 0);
    t.ships.w16(0, 0x72, 10);
    t.leaders.w8(0, 0x23, 1);
    t.leaders.w8(0, 0x39, 1);
    t.leaders.w8(0, 0x37, 0);
    t.leaders.w8(0, 0x3A, 0);
    t.leaders.w32(0, 0x2A, 0x40);
    crew_training(t, r.small, r.leaders);
    CHECK(t.ships.u16(0, 0x72) == 10 + 1 + 1);
}

// What the diplomacy page of the website says about the value of a treaty (#2329).
TEST_CASE("rules pages: a trade treaty is even after three to five turns and full after eight to ten", "[sim][turn]") {
    const TurnRules r = classic_rules();
    struct Row {
        int government, even, full;
    };
    for (const auto& row : {Row{2, 5, 10}, Row{4, 4, 9}, Row{5, 3, 8}}) {
        CAPTURE(row.government);
        TurnState t = free_ships_state(2);
        t.rng.set_seed(7);
        for (int p = 0; p < 2; ++p) {
            t.players.w8(p, 0x89F, row.government);
            t.players.w8(p, 0x62F + (1 - p), 1);
            t.players.w16(p, 0x5A4 + 2 * (1 - p), static_cast<std::uint16_t>(-20));
        }
        int even = 0;
        int full = 0;
        for (int turn = 1; turn <= 20 && full == 0; ++turn) {
            t.players.w16(0, 0x5A2, 40);  // the step counts them anew at its end
            t.players.w16(1, 0x5A2, 48);
            treaty_values_step(t, r.small, [](int) { return 0; });
            const int now = t.players.i16(0, 0x5A4 + 2);
            even = even == 0 && now >= 0 ? turn : even;
            full = now == t.players.i16(0, 0x5B4 + 2) ? turn : full;
        }
        CHECK(even == row.even);
        CHECK(full == row.full);
    }
    TurnState t = free_ships_state(2);
    t.players.w16(0, 0x5A2, 40);
    t.players.w16(1, 0x5A2, 24);
    CHECK(trade_treaty_base(t, 0, 1) == 12);  // half the smaller number of colonists
}
