// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleet orders besides the move order (issue #248, docs/design/commands.md): their text form, the refusals and the
// effect on a small hand-made state. The parity with the original is the data-gated commands_parity_test.cpp.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/fleet_orders.hpp"
#include "openmoo2/sim/fleets_view.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

// The classic rules from data/rules.
TurnRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

constexpr int kShipCost = 0x5E, kShipBuilder = 0x5D, kShipNew = 0x80, kInfantry = 0x130, kTreasury = 0x32;

// Empire 0 with a colony at star 0 and the ships 0 (warship, officer 0), 1 (warship) and 2 (transport) in orbit there;
// ship 3 of empire 1 at star 1. Stars 0..2 are explored, star 3 is not.
TurnState fleet_state() {
    TurnState s;
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    for (int st = 0; st < kStarSlotCount; ++st) {
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(st, 0x42 + k, 0xFF);
            s.stars.w16(st, 0x54 + 2 * k, 0xFFFF);
        }
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
        s.leaders.w16(l, 0x35, 0xFFFF);
    }
    for (int sh = 0; sh < kShipSlotCount; ++sh) {
        s.ships.w8(sh, 0x63, 0xFF);
        s.ships.w8(sh, 0x64, 5);
        s.ships.w16(sh, 0x74, 0xFFFF);
    }
    s.num_players = 2;
    s.num_colonies = 1;
    s.num_ships = 4;
    s.num_stars = 4;
    s.players.w8(0, 0x28, 100);
    s.players.w32(0, kTreasury, 1000);
    for (int st = 0; st < 4; ++st) {
        s.stars.w16(st, 0x0F, 100 + 60 * st);
        s.stars.w16(st, 0x11, 100);
        s.stars.w8(st, 0x33, st < 3 ? 1 : 0);
    }
    s.stars.w8(0, 0x38, 1);  // colonised by empire 0
    s.stars.w16(0, 0x4A, 0);
    s.planets.w16(0, 0, 0);
    s.planets.w8(0, 2, 0);
    s.planets.w8(0, 4, 3);
    s.planets.w8(0, 5, 2);
    s.planets.w8(0, 6, 1);
    s.colonies.w8(0, 0, 0);
    s.colonies.w16(0, 2, 0);
    s.colonies.w8(0, 0x0A, 4);
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
    }
    for (int sh = 0; sh < 4; ++sh) {
        const int owner = sh == 3 ? 1 : 0;
        const int star = sh == 3 ? 1 : 0;
        s.ships.w8(sh, 0x63, owner);
        s.ships.w8(sh, kShipBuilder, owner);
        s.ships.w8(sh, 0x64, 0);
        s.ships.w16(sh, 0x65, star);
        s.ships.w16(sh, 0x67, 100 + 60 * star);
        s.ships.w16(sh, 0x69, 100);
        s.ships.w8(sh, 0x11, sh == 2 ? 2 : 0);
        s.ships.w16(sh, kShipCost, 41);
    }
    s.ships.w16(0, 0x74, 0);
    s.leaders.w8(0, 0x3A, 0);
    s.leaders.w8(0, 0x39, 1);
    s.leaders.w16(0, 0x35, 0);
    return s;
}

// A command of a player.
template <typename Order>
Command order(Order o, int player = 0) {
    return {.player = static_cast<PlayerId>(player), .order = std::move(o)};
}

// True when the game's record tables are byte for byte the same.
bool same_tables(const TurnState& a, const TurnState& b) {
    return a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes() &&
           a.ships.bytes() == b.ships.bytes() && a.planets.bytes() == b.planets.bytes() &&
           a.stars.bytes() == b.stars.bytes() && a.leaders.bytes() == b.leaders.bytes() &&
           a.rng.seed() == b.rng.seed() && a.num_ships == b.num_ships;
}

}  // namespace

TEST_CASE("fleet orders: the text form round-trips and names what does not fit", "[commands][fleet-orders]") {
    for (const std::string text : {"scrap 0 1 2", "relocate 0 3 5", "relocate 0 -1 -1", "engage 1 7", "unload 0 4 9 10",
                                   "unload 0 1274 1999", "portal-attack 2 30", "rename-ship 0 1 New%20Name"}) {
        const auto command = parse_command(text);
        INFO(text);
        REQUIRE(command.has_value());
        CHECK(to_text(*command) == text);
    }
    CHECK(parse_command("scrap 0").error().find("at least 2 words") != std::string::npos);
    CHECK(parse_command("engage 0").error().find("needs 2 words") != std::string::npos);
    CHECK(parse_command("relocate 0 -2 1").error().find("\"-2\"") != std::string::npos);
    CHECK(parse_command("unload 0 4 x").error().find("\"x\"") != std::string::npos);
    CHECK(parse_command("unload 0 1275 1").error().find("0..1274") != std::string::npos);  // colonies (#1382)
    CHECK(parse_command("engage 1 255").error().find("0..254") != std::string::npos);      // stars
}

TEST_CASE("fleet orders: a refused order changes nothing", "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    const TurnState before = fleet_state();
    const auto refused = [&](const Command& command) {
        TurnState s = before;
        const CommandResult r = apply_command(s, rules, command);
        INFO(to_text(command) << ": " << r.message);
        CHECK(!r.ok());
        CHECK(!r.message.empty());
        CHECK(same_tables(s, before));
        return r.refusal;
    };
    CHECK(refused(order(ScrapShips{})) == CommandRefusal::no_ships);
    CHECK(refused(order(ScrapShips{{3}})) == CommandRefusal::bad_ship);     // another empire's
    CHECK(refused(order(ScrapShips{{1, 1}})) == CommandRefusal::bad_ship);  // twice
    CHECK(refused(order(ScrapShips{{40}})) == CommandRefusal::bad_ship);    // no ship there
    CHECK(refused(order(ScrapShips{{0}}, 5)) == CommandRefusal::unknown_player);
    CHECK(refused(order(RelocateShips{1, 2})) == CommandRefusal::bad_star);  // no colony at the start
    CHECK(refused(order(RelocateShips{0, 3})) == CommandRefusal::bad_star);  // unexplored goal
    CHECK(refused(order(RelocateShips{0, 9})) == CommandRefusal::bad_star);
    CHECK(refused(order(EngageStar{0})) == CommandRefusal::not_possible);  // nothing is held there
    CHECK(refused(order(UnloadTransports{0, {0}})) == CommandRefusal::bad_ship);
    CHECK(refused(order(UnloadTransports{7, {2}})) == CommandRefusal::unknown_colony);
    CHECK(refused(order(PortalAttack{{0}})) == CommandRefusal::not_possible);  // no portal
    CHECK(refused(order(RenameShip{3, "Name"})) == CommandRefusal::bad_ship);  // another empire's
    CHECK(refused(order(RenameShip{1, "   "})) == CommandRefusal::not_allowed);
    CHECK(refused(order(RenameShip{1, "Sixteen letters!"})) == CommandRefusal::not_allowed);
}

TEST_CASE("fleet orders: a ship gets a new name", "[commands][fleet-orders]") {
    TurnState s = fleet_state();
    REQUIRE(apply_command(s, classic_rules(), order(RenameShip{1, " Old name "})).ok());
    REQUIRE(apply_command(s, classic_rules(), order(RenameShip{1, " New "})).ok());
    CHECK(s.ships.u32(1, 0) == 0x0077654E);  // "New" and the end
    CHECK(s.ships.u32(1, 4) == 0);
    CHECK(parse_command("rename-ship 0 1").error().find("needs a player") != std::string::npos);
    CHECK(!parse_command("rename-ship 0 1 A%2").has_value());
    // A control character would hide the rest of the name on the screen (#2146).
    for (const std::string_view text :
         {"rename-ship 0 1 Alpha%15Beta", "rename-ship 0 1 A%0AB", "rename-ship 0 1 A%00B", "rename-ship 0 1 A%7F"}) {
        CAPTURE(text);
        const auto bad = parse_command(text);
        REQUIRE(bad.has_value());
        CHECK(apply_command(s, classic_rules(), *bad).refusal == CommandRefusal::bad_name);
        CHECK(s.ships.u32(1, 0) == 0x0077654E);
    }
    const auto good = parse_command("rename-ship 0 1 A%20%23%25%FC");
    REQUIRE(good.has_value());
    CHECK(apply_command(s, classic_rules(), *good).ok());
}

TEST_CASE("fleet orders: scrapping pays a quarter of the cost at an own colony and frees the officer",
          "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    const ScrapFacts facts = scrap_facts(s, 0, {0, 1});
    CHECK(facts.at_own_colony);
    CHECK(facts.value == 20);  // 41 / 4 for each ship
    CHECK(facts.officers_on == std::vector<std::uint16_t>{0});
    const CommandResult r = apply_command(s, rules, order(ScrapShips{{0, 1}}));
    REQUIRE(r.ok());
    CHECK(r.bc == 20);
    CHECK(r.technologies.empty());
    CHECK(s.players.u32(0, kTreasury) == 1020);
    CHECK(s.ships.u8(0, 0x64) == 5);
    CHECK(s.ships.u8(1, 0x64) == 5);
    CHECK(s.ships.u8(2, 0x64) == 0);
    CHECK(s.leaders.u8(0, 0x39) == 0);
    CHECK(s.leaders.u16(0, 0x35) == 0xFFFF);

    // The original cuts the sum to 16 bits; a table with room for more ships pays all of it (#1382).
    for (const int slots : {kShipSlotCount, kMostShipSlots}) {
        INFO(slots << " ship slots");
        TurnState rich = fleet_state();
        RecordTable more(kShipRecord, slots);
        std::vector<std::uint16_t> all;
        for (int i = 0; i < 40; ++i) {
            for (int at = 0; at < kShipRecord; ++at) {
                more.w8(i, at, rich.ships.u8(1, at));
            }
            more.w16(i, kShipCost, 4000);
            all.push_back(static_cast<std::uint16_t>(i));
        }
        for (int i = 40; i < slots; ++i) {
            more.w8(i, 0x63, 0xFF);
            more.w8(i, 0x64, 5);
            more.w16(i, 0x74, 0xFFFF);
        }
        rich.ships = more;
        rich.num_ships = 40;
        const bool whole = slots > kShipSlotCount;
        CHECK(scrap_facts(rich, 0, all).value == (whole ? 40000 : 40000 - 65536));
        REQUIRE(apply_command(rich, rules, order(ScrapShips{all})).ok());
        CHECK(rich.players.u32(0, kTreasury) == (whole ? 41000U : 1000U));
    }

    // 2000 of the largest ships cost more than the 16 bits of the empire's record hold: never money for the empire.
    TurnState poor = fleet_state();
    const RecordTable ship = poor.ships;
    poor.ships = RecordTable(kShipRecord, kMostShipSlots);
    for (int i = 0; i < kMostShipSlots; ++i) {
        for (int at = 0; at < kShipRecord; ++at) {
            poor.ships.w8(i, at, ship.u8(1, at));
        }
        poor.ships.w8(i, 0x10, 5);
    }
    poor.num_ships = kMostShipSlots;
    REQUIRE(apply_command(poor, rules, order(ScrapShips{{0}})).ok());
    CHECK(poor.players.i16(0, 0x3C) == 1999 * 6);
    CHECK(poor.players.i16(0, 0xBC) == 0x7FFF);
    CHECK(poor.players.i16(0, 0xB2) < -30000);

    // Away from the colonies the ships are worth nothing.
    TurnState away = fleet_state();
    away.ships.w16(1, 0x65, 1);
    away.ships.w16(1, 0x67, 160);
    CHECK(!scrap_facts(away, 0, {1}).at_own_colony);
    REQUIRE(apply_command(away, rules, order(ScrapShips{{1}})).ok());
    CHECK(away.players.u32(0, kTreasury) == 1000);
}

TEST_CASE("fleet orders: an empty computer slot of a captured ship is drawn and teaches nothing (#842)",
          "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    s.ships.w8(0, 0x5D, 1);  // built by another empire
    REQUIRE(s.ships.u8(0, 0x5D) != s.ships.u8(0, 0x63));
    constexpr int kStates = 0x117, kApps = 0xCB, kKnown = 3;
    for (int app = 1; app < kApps; ++app) {
        s.players.w8(0, kStates + app, kKnown);
    }
    const auto before = s.players;
    const CommandResult r = apply_command(s, rules, order(ScrapShips{{0}}));
    REQUIRE(r.ok());
    REQUIRE_FALSE(r.technologies.empty());
    for (const auto& learned : r.technologies) {
        CHECK(learned.ship == 0);
        CHECK(learned.app == 0);
    }
    for (int app = 0; app < kApps; ++app) {
        CHECK(s.players.u8(0, kStates + app) == before.u8(0, kStates + app));
    }
}

TEST_CASE("fleet orders: a relocation is set, moved and ended", "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    CHECK(relocation_of(s, 0, 0) == -1);
    REQUIRE(apply_command(s, rules, order(RelocateShips{0, 1})).ok());
    CHECK(relocation_of(s, 0, 0) == 1);
    REQUIRE(apply_command(s, rules, order(RelocateShips{-1, 2})).ok());  // every relocation
    CHECK(relocation_of(s, 0, 0) == 2);
    CHECK(relocation_of(s, 0, 1) == -1);                                // a star without one gets none
    REQUIRE(apply_command(s, rules, order(RelocateShips{0, 0})).ok());  // the same star twice
    CHECK(relocation_of(s, 0, 0) == -1);

    CHECK(relocation_start_issue(s, 0, 0, false) == RelocationIssue::none);
    CHECK(relocation_start_issue(s, 0, 1, false) == RelocationIssue::no_colony);
    CHECK(relocation_start_issue(s, 0, 3, false) == RelocationIssue::unexplored);
    s.stars.w8(2, 0x16, 6);
    CHECK(relocation_goal_issue(s, rules, 0, 0, 2, false) == RelocationIssue::black_hole);
    s.ships.w8(3, 0x63, 9);
    // A guard the player sees is a question at the goal and no start; one he does not see changes nothing (#1511).
    CHECK(relocation_goal_issue(s, rules, 0, 0, 1, true) == RelocationIssue::monster);
    CHECK(relocation_goal_issue(s, rules, 0, 0, 1, false) == RelocationIssue::none);
    CHECK(relocation_start_issue(s, 0, 0, true) == RelocationIssue::monster);
    CHECK(relocation_start_issue(s, 0, 1, true) == RelocationIssue::monster);
}

TEST_CASE("fleet orders: engaging clears the hold mark of the star", "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    s.stars.w8(0, 0x36, 3);
    REQUIRE(apply_command(s, rules, order(EngageStar{0})).ok());
    CHECK(s.stars.u8(0, 0x36) == 2);  // the other empire's mark stays
}

TEST_CASE("fleet orders: transports unload until the barracks are full", "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    s.ships.w8(1, 0x11, 2);  // a second transport
    const int room = barracks_room(s, rules, 0);
    REQUIRE(room > 0);
    s.colonies.w16(0, kInfantry, room - 1);
    REQUIRE(apply_command(s, rules, order(UnloadTransports{0, {1, 2}})).ok());
    CHECK(s.colonies.u16(0, kInfantry) == room + 3);  // one ship more than fits
    CHECK(s.ships.u8(1, 0x64) == 5);
    CHECK(s.ships.u8(2, 0x64) == 0);  // no room left for the second one
}

TEST_CASE("fleet orders: new ships of a star without a relocation only lose their mark", "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    s.ships.w8(1, kShipNew, 1);
    s.ships.w8(3, kShipNew, 1);
    CHECK(send_new_ships(s, rules, 0) == 0);
    CHECK(s.ships.u8(1, kShipNew) == 0);
    CHECK(s.ships.u8(3, kShipNew) == 1);  // the other empire's report comes at its own turn
    CHECK(s.ships.u8(1, 0x64) == 0);
}

TEST_CASE("fleet orders: a ship won in the turn it was built does not leave along the relocation (#2265)",
          "[commands][fleet-orders]") {
    for (const bool fixed : {false, true}) {
        for (const int builder : {0, 1}) {
            INFO("switch " << fixed << ", built by empire " << builder);
            TurnRules rules = classic_rules();
            apply_rule_fixes(rules, fixed ? std::vector<std::string>{"fix.fleets.captured_not_relocated"}
                                          : std::vector<std::string>{});
            TurnState s = fleet_state();
            s.stardate = 35010;
            s.ships.w8(1, kShipNew, 1);
            s.ships.w8(1, kShipBuilder, builder);
            s.players.w16(0, 0x324, 10);  // ship range
            s.players.w8(0, 0x5A0, 3);    // parsecs per turn
            s.players.w8(0, 0x59F, 1);
            s.stars.w16(0, 0x54, 1);  // star 0 sends its new ships to star 1
            const bool stays = fixed && builder == 1;
            CHECK(send_new_ships(s, rules, 0) == (stays ? 0 : 1));
            CHECK(s.ships.u8(1, kShipNew) == 0);
            CHECK(s.ships.u8(1, 0x64) == (stays ? 0 : 2));
        }
    }
}

TEST_CASE("fleet orders: new ships wait for the messages of other empires", "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    TurnState s = fleet_state();
    s.stardate = 35010;
    s.ships.w8(1, kShipNew, 1);
    s.players.w16(0, 0x324, 10);  // ship range
    s.players.w8(0, 0x5A0, 3);    // parsecs per turn
    s.players.w8(0, 0x59F, 1);
    s.stars.w16(0, 0x54, 1);    // star 0 sends its new ships to star 1
    s.players.w8(1, 0x657, 1);  // empire 1 has a statement for empire 0
    finish_turn_reports(s, rules);
    CHECK(s.ships.u8(1, kShipNew) == 1);
    CHECK(s.ships.u8(1, 0x64) == 0);
    s.players.w8(1, 0x657, 0);
    finish_turn_reports(s, rules);
    CHECK(s.ships.u8(1, kShipNew) == 0);
    CHECK(s.ships.u8(1, 0x64) == 2);  // under orders
    CHECK(s.ships.u16(1, 0x65) == 1001);
}

TEST_CASE("fleet orders: new ships ask the event whether the hyperspace flux runs (#1431)",
          "[commands][fleet-orders]") {
    const TurnRules rules = classic_rules();
    for (const int event : {0, 1, 2, 4, 5, 6}) {
        INFO("state of the event " << event);
        TurnState s = fleet_state();
        s.stardate = 35010;
        s.ships.w8(1, kShipNew, 1);
        s.players.w16(0, 0x324, 10);  // ship range
        s.players.w8(0, 0x5A0, 3);    // parsecs per turn
        s.players.w8(0, 0x59F, 1);
        s.stars.w16(0, 0x54, 1);
        s.events.w8(9, 1, event);
        const bool runs = event == 2 || event == 4 || event == 6;
        CHECK(send_new_ships(s, rules, 0) == (runs ? 0 : 1));
        CHECK(s.ships.u8(1, kShipNew) == 0);
        CHECK(s.ships.u8(1, 0x64) == (runs ? 0 : 2));
    }
}

TEST_CASE("fleets view: the arrows walk the fleets by their first ship, round the ends", "[fleet-orders]") {
    FleetsView v;
    for (const std::vector<std::uint16_t>& slots : {std::vector<std::uint16_t>{32}, {12, 7}, {}, {33}, {1}}) {
        v.icons.emplace_back();
        auto& ships = v.ships.emplace_back();
        for (const std::uint16_t slot : slots) {
            ships.emplace_back().slot = slot;
        }
    }
    CHECK(v.table_order() == std::vector<std::int32_t>{4, 1, 0, 3});
    const auto own = [](std::size_t i) { return i != 4; };  // the last one is another empire's
    CHECK(v.next_fleet(0, 1, own) == 3);
    CHECK(v.next_fleet(3, 1, own) == 1);
    CHECK(v.next_fleet(1, -1, own) == 3);
    CHECK(v.next_fleet(0, -1, own) == 1);
    CHECK(v.next_fleet(0, 1, [](std::size_t) { return false; }) == -1);
}

TEST_CASE("fleet orders: all relocations at once go to an unexplored star only in the original (#867)",
          "[commands][fleet-orders]") {
    for (const bool repaired : {false, true}) {
        CAPTURE(repaired);
        TurnRules rules = classic_rules();
        rules.small.fix_relocate_all = repaired;
        TurnState s = fleet_state();
        REQUIRE(apply_command(s, rules, order(RelocateShips{0, 1})).ok());
        REQUIRE(relocation_goal_issue(s, rules, 0, -1, 3, false) == RelocationIssue::unexplored);
        CHECK(apply_command(s, rules, order(RelocateShips{-1, 3})).ok() == !repaired);
        CHECK(relocation_of(s, 0, 0) == (repaired ? 1 : 3));
        CHECK(apply_command(s, rules, order(RelocateShips{-1, 2})).ok());
        CHECK(relocation_of(s, 0, 0) == 2);
        CHECK(apply_command(s, rules, order(RelocateShips{-1, -1})).ok());
        CHECK(relocation_of(s, 0, 0) == -1);
    }
}
