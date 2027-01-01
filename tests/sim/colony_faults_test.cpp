// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The repairs of the reported faults of colonies, production and research (#766): every case shows the fault with the
// switch off (Classic "None", as the original) and what the switch changes. Hand-made states.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/build_screen_view.hpp"
#include "openmoo2/sim/colonist_transport.hpp"
#include "openmoo2/sim/colony_attack.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/council.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using openmoo2::sim::test::init_base;
using openmoo2::sim::test::make_state;

namespace {

constexpr int kColonyBaseRefund = 100;  // half the cost of building 11
constexpr PlayerId kPlayer = 0;
constexpr PlayerId kOther = 1;
constexpr int kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;
constexpr int kColonyShip = 1, kOutpostShip = 4;
constexpr int kBaseReady = 0x136 + 11;
constexpr int kController = 0x37, kTreasury = 0x32;
constexpr int kNobody = 0xFF;

// The classic rules, with the switch or without; on the heap like every table set of a test.
std::unique_ptr<TurnRules> rules_with(std::vector<std::string> ids) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto out = std::make_unique<TurnRules>(std::move(*rules));
    apply_rule_fixes(*out, ids);
    return out;
}

// Star 0 with `kinds` as its planets (3 = a planet, 1 = asteroids); the empire's colony 0 stands on planet 0.
TurnState one_star(const std::vector<int>& kinds) {
    TurnState s;
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, kNobody);
        s.colonies.w8(c, 1, kNobody);  // no slot is kept for an empire (see reserve)
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int st = 0; st < kStarSlotCount; ++st) {
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(st, 0x42 + k, kNobody);
        }
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, kNobody);
    }
    for (int sh = 0; sh < kShipSlotCount; ++sh) {
        s.ships.w8(sh, kShipOwner, kNobody);
        s.ships.w8(sh, kShipMode, 5);
        s.ships.w16(sh, 0x74, 0xFFFF);
    }
    s.num_players = 2;
    s.num_colonies = 1;
    s.num_ships = 4;
    s.num_stars = 1;
    s.num_planets = static_cast<int>(kinds.size());
    s.stardate = 35010;
    s.players.w8(kPlayer, 0x28, 100);
    s.players.w8(kPlayer, 0x5A1, kNobody);  // no leader offers itself
    s.players.w8(kOther, 0x28, 1);
    s.players.w32(kPlayer, kTreasury, 1000);
    for (int p = 0; p < s.num_planets; ++p) {
        s.stars.w16(0, 0x4A + 2 * p, static_cast<std::uint16_t>(p));
        s.planets.w16(p, 0, p == 0 ? 0 : 0xFFFF);
        s.planets.w8(p, 2, 0);
        s.planets.w8(p, 4, static_cast<std::uint32_t>(kinds[static_cast<std::size_t>(p)]));
        s.planets.w8(p, 5, 2);
        s.planets.w8(p, 6, 1);
        s.planets.w8(p, 8, 8);
    }
    s.stars.w8(0, 0x14, kNobody);
    s.stars.w8(0, kController, kPlayer);
    return s;
}

// Colony `c` of `owner` on planet `planet`, as an outpost or with four workers.
void put_colony(TurnState& s, int c, int planet, PlayerId owner, bool outpost) {
    s.num_colonies = std::max(s.num_colonies, c + 1);
    s.planets.w16(planet, 0, static_cast<std::uint16_t>(c));
    s.colonies.w8(c, 0, owner);
    s.colonies.w16(c, 2, static_cast<std::uint16_t>(planet));
    s.colonies.w8(c, 6, outpost ? 1 : 0);
    s.colonies.w8(c, 0x0A, outpost ? 0 : 4);
    for (int k = 0; k < 4 && !outpost; ++k) {
        s.colonies.w32(c, 0x0C + 4 * k, 0x200 | (1U << 7));
    }
    for (int k = 0; k < kQueueSlots; ++k) {
        s.colonies.w16(c, 0x115 + 2 * k, 0xFFFF);
    }
}

// A ship of the kind waits in orbit of star 0.
void put_ship(TurnState& s, int ship, int kind, PlayerId owner = kPlayer) {
    s.ships.w8(ship, kShipKind, static_cast<std::uint32_t>(kind));
    s.ships.w8(ship, kShipOwner, owner);
    s.ships.w8(ship, kShipMode, 0);
    s.ships.w16(ship, kShipStar, 0);
}

// Free colony slots kept for the empire, as the turn hands them out.
void reserve(TurnState& s) {
    for (int c = s.num_colonies; c < s.num_colonies + 4; ++c) {
        s.colonies.w8(c, 1, kPlayer);
    }
}

CommandResult settle(TurnState& s, const TurnRules& rules, int planet) {
    return apply_command(
        s, rules,
        Command{.player = kPlayer, .order = SettleStar{.star = 0, .planet = static_cast<std::int16_t>(planet)}});
}

Command queue_of(int colony, std::array<std::int16_t, kQueueSlots> items) {
    return {.player = kPlayer, .order = SetBuildQueue{.colony = static_cast<std::uint16_t>(colony), .items = items}};
}

}  // namespace

TEST_CASE("faults: a colony ship and an outpost ship at one star, who may settle (#767)", "[sim][faults]") {
    SECTION("only asteroids are free: the outpost ship has the place") {
        for (const bool colony_ship_last : {false, true}) {
            CAPTURE(colony_ship_last);
            TurnState s = one_star({3, 1});
            put_colony(s, 0, 0, kPlayer, false);
            put_ship(s, colony_ship_last ? 2 : 1, kColonyShip);
            put_ship(s, colony_ship_last ? 1 : 2, kOutpostShip);
            TurnState none = s;
            star_controller_pass(none, 100);
            CHECK(none.stars.u8(0, kController) == (colony_ship_last ? kNobody : kPlayer));  // the last ship decides
            star_controller_pass(s, 100, true);
            CHECK(s.stars.u8(0, kController) == kPlayer);
            const auto q = next_colonise_question(s, kPlayer, true);
            REQUIRE(q);
            CHECK(q->outpost);
        }
    }
    SECTION("only the own outpost is left: the colony ship has the place and asks") {
        TurnState s = one_star({3, 3});
        put_colony(s, 0, 0, kPlayer, false);
        put_colony(s, 1, 1, kPlayer, true);
        put_ship(s, 1, kColonyShip);
        put_ship(s, 2, kOutpostShip);
        TurnState none = s;
        star_controller_pass(none, 100);
        CHECK(none.stars.u8(0, kController) == kNobody);
        star_controller_pass(s, 100, true);
        reserve(s);
        CHECK(s.stars.u8(0, kController) == kPlayer);
        const auto q = next_colonise_question(s, kPlayer, true);
        REQUIRE(q);
        CHECK_FALSE(q->outpost);
        CHECK(q->ship == 1);
        // The colony is founded; the outpost ship has no place left and asks nothing.
        const auto rules = rules_with({"fix.fleets.settlers_together"});
        REQUIRE(settle(s, *rules, 1).ok());
        CHECK_FALSE(next_colonise_question(s, kPlayer, true));
    }
    SECTION("a planet and asteroids: both land in the same turn") {
        TurnState s = one_star({3, 3, 1});
        put_colony(s, 0, 0, kPlayer, false);
        s.colonies.w8(0, kBaseReady, 1);  // a finished base asks first
        put_ship(s, 1, kOutpostShip);
        star_controller_pass(s, 100, true);
        const auto rules = rules_with({"fix.fleets.settlers_together"});
        REQUIRE(settle(s, *rules, 1).ok());
        const auto q = next_colonise_question(s, kPlayer, true);
        REQUIRE(q);
        CHECK(q->outpost);
        CHECK(settle(s, *rules, 2).ok());
        CHECK_FALSE(next_colonise_question(s, kPlayer, true));
    }
    SECTION("two planets, two orders: after the first answer the second ship still knows its planet (#2070)") {
        for (const bool repaired : {false, true}) {
            CAPTURE(repaired);
            constexpr int kOrderPlanet = 0x1C, kOrdered = 0x24;
            TurnState s = one_star({3, 1, 3, 1});
            put_colony(s, 3, 0, kOther, false);  // the empires' first records stay free
            s.stars.w8(0, 0x38, 0);
            put_ship(s, 1, kColonyShip);
            put_ship(s, 2, kOutpostShip);
            for (const auto& [ship, planet] : {std::pair{1, 2}, std::pair{2, 1}}) {
                s.ships.w16(ship, kOrderPlanet, static_cast<std::uint32_t>(planet));
                s.ships.w16(ship, kOrdered, 1);
            }
            s.stars.w8(0, kController, kPlayer);
            reserve(s);
            const auto rules = rules_with(repaired ? std::vector<std::string>{"fix.fleets.settlers_together"}
                                                   : std::vector<std::string>{});
            const auto first = next_colonise_question(s, kPlayer, repaired);
            REQUIRE(first);
            CHECK(first->outpost);
            CHECK(first->planet == 1);
            const auto answer = [&](std::uint16_t ship, bool yes) {
                return apply_command(s, *rules,
                                     Command{.player = kPlayer, .order = ColoniseShip{.ship = ship, .accept = yes}});
            };
            REQUIRE(answer(2, true).ok());
            const auto second = next_colonise_question(s, kPlayer, repaired);
            REQUIRE(second);
            CHECK(second->ship == 1);
            CHECK(second->planet == (repaired ? 2 : kNoColonisePlanet));  // the original asks with the free choice
            // A NO takes both orders, in both.
            REQUIRE((repaired ? answer(1, false) : settle(s, *rules, -1)).ok());
            CHECK(s.ships.u16(1, kOrdered) == 0);
        }
    }
    SECTION("settlers of two empires still block each other") {
        TurnState s = one_star({3, 3});
        put_colony(s, 0, 0, kPlayer, false);
        put_ship(s, 1, kColonyShip);
        put_ship(s, 2, kColonyShip, kOther);
        put_ship(s, 3, kOutpostShip);
        star_controller_pass(s, 100, true);
        CHECK(s.stars.u8(0, kController) == kNobody);
    }
}

TEST_CASE("faults: a settlement base is offered for a planet it can get (#768)", "[sim][faults]") {
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.colony.base_needs_place"});
    TurnState s = one_star({3, 3});
    put_colony(s, 0, 0, kPlayer, false);
    s.players.w8(kPlayer, 0x117 + none->ai.building_tech[kColonyBaseBuilding], 3);
    const auto one_base = queue_of(0, {kColonyBaseBuilding, -1, -1, -1, -1, -1, -1});
    const auto free = [&](const TurnRules& rules, int colony) {
        const auto v = build_screen_view(s, rules, kPlayer, static_cast<std::uint16_t>(colony));
        REQUIRE(v);
        return v->free_planets;
    };
    SECTION("the outpost of another empire is no place, an own one is") {
        put_colony(s, 1, 1, kOther, true);
        CHECK(free(*none, 0) == 1);
        CHECK(free(*fixed, 0) == 0);
        TurnState classic = s;
        CHECK(apply_command(classic, *none, one_base).ok());
        CHECK(apply_command(s, *fixed, one_base).refusal == CommandRefusal::duplicate_item);
        s.colonies.w8(1, 0, kPlayer);
        CHECK(free(*fixed, 0) == 1);
        CHECK(apply_command(s, *fixed, one_base).ok());
    }
    SECTION("the base that another own colony of the star has ordered or finished takes the planet") {
        s = one_star({3, 3, 3});
        put_colony(s, 0, 0, kPlayer, false);
        put_colony(s, 1, 1, kPlayer, false);
        s.players.w8(kPlayer, 0x117 + none->ai.building_tech[kColonyBaseBuilding], 3);
        CHECK(free(*fixed, 0) == 1);
        s.colonies.w16(1, 0x115, kColonyBaseBuilding);
        CHECK(free(*none, 0) == 1);
        CHECK(free(*fixed, 0) == 0);
        CHECK(free(*fixed, 1) == 1);  // its own order is counted by the queue
        s.colonies.w16(1, 0x115, 0xFFFF);
        s.colonies.w8(1, kBaseReady, 1);
        CHECK(free(*fixed, 0) == 0);
    }
    SECTION("what stands in the queue already may stay when the planet is lost") {
        s.colonies.w16(0, 0x115, kColonyBaseBuilding);
        put_colony(s, 1, 1, kOther, true);
        CHECK(apply_command(s, *fixed, queue_of(0, {kColonyBaseBuilding, 7, -1, -1, -1, -1, -1})).refusal !=
              CommandRefusal::duplicate_item);
        CHECK(apply_command(s, *fixed, one_base).ok());
    }
    SECTION("with every choice of rules the list of a colony whose base lost its planet can be changed (#1710)") {
        const TurnState start = s;
        for (const TurnRules* rules : {none.get(), fixed.get()}) {
            INFO("fix.colony.base_needs_place " << rules->small.fix_base_needs_place);
            TurnState t = start;
            REQUIRE(apply_command(t, *rules, one_base).ok());
            put_colony(t, 1, 1, kOther, false);  // the last free planet is settled
            REQUIRE(free(*rules, 0) >= 0);
            CHECK(apply_command(t, *rules, one_base).ok());  // OK without a change
            CHECK(apply_command(t, *rules, queue_of(0, {kColonyBaseBuilding, -2, -1, -1, -1, -1, -1})).ok());
            CHECK(t.colonies.i16(0, 0x115 + 2) == -2);
            CHECK(apply_command(t, *rules, queue_of(0, {kColonyBaseBuilding, kColonyBaseBuilding, -1, -1, -1, -1, -1}))
                      .refusal == CommandRefusal::duplicate_item);  // but no further one
            CHECK(apply_command(t, *rules, queue_of(0, {-2, -1, -1, -1, -1, -1, -1})).ok());
            CHECK_FALSE(apply_command(t, *rules, one_base).ok());  // and once out it does not come back
        }
    }
}

TEST_CASE("faults: finished bases without a planet, and one given up (#769, #770)", "[sim][faults]") {
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.colony.base_needs_place"});
    TurnState s = one_star({3, 3, 3, 3});
    for (int c = 0; c < 3; ++c) {
        put_colony(s, c, c, kPlayer, false);
        s.colonies.w8(c, kBaseReady, 1);
    }
    reserve(s);
    SECTION("the star is full after a founding: the others are paid back, the result tells how much") {
        const auto r = settle(s, *fixed, 3);
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(r.bc == 2 * kColonyBaseRefund);
        CHECK(s.players.u32(kPlayer, kTreasury) == 1000U + 2 * kColonyBaseRefund);
    }
    SECTION("one YES to giving up: 1.31 takes all three, the switch the one that asked") {
        TurnState classic = s;
        CHECK(settle(classic, *none, -1).bc == 3 * kColonyBaseRefund);
        CHECK_FALSE(next_colonise_question(classic, kPlayer));
        for (int left = 2; left >= 0; --left) {
            CAPTURE(left);
            CHECK(settle(s, *fixed, -1).bc == kColonyBaseRefund);
            int bases = 0;
            for (int c = 0; c < 3; ++c) {
                bases += s.colonies.u8(c, kBaseReady);
            }
            CHECK(bases == left);
            CHECK(next_colonise_question(s, kPlayer).has_value() == (left > 0));
        }
        CHECK(s.players.u32(kPlayer, kTreasury) == 1000U + 3 * kColonyBaseRefund);
    }
}

TEST_CASE("faults: a base or colony ship on another empire's outpost (#897, #1062)", "[sim][faults]") {
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.colony.foreign_outpost_safe"});
    // The Remake as it comes: the switch the refusal was a part of is on, this one is not.
    const auto remake = rules_with(preset_options(rule_option_registry(), RuleMode::remake, RulePreset::recommended));
    REQUIRE(remake->small.fix_base_needs_place);
    for (const bool ship : {false, true}) {
        for (const PlayerId owner : {kOther, kPlayer}) {
            CAPTURE(ship, owner);
            TurnState s = one_star({3, 3, 3});  // planet 2 stays free: the empire may settle here
            put_colony(s, 0, 0, kPlayer, false);
            put_colony(s, 1, 1, owner, true);
            reserve(s);
            if (ship) {
                put_ship(s, 1, kColonyShip);
            } else {
                s.colonies.w8(0, kBaseReady, 1);
            }
            const auto land = [&](TurnState& state, const TurnRules& rules) {
                return ship ? apply_command(state, rules,
                                            Command{.player = kPlayer, .order = FoundByShip{.ship = 1, .planet = 1}})
                            : settle(state, rules, 1);
            };
            TurnState classic = s;  // the outpost's record changes hands without a word
            CHECK(land(classic, *none).ok());
            CHECK(classic.colonies.i8(1, 0) == kPlayer);
            CHECK(classic.colonies.u8(1, 6) == 0);
            TurnState usual = s;
            CHECK(land(usual, *remake).ok());
            CHECK(usual.colonies.i8(1, 0) == kPlayer);
            const CommandResult r = land(s, *fixed);
            CHECK((r.refusal == CommandRefusal::bad_planet) == (owner == kOther));
            CHECK(s.colonies.i8(1, 0) == (owner == kOther ? kOther : kPlayer));
            CHECK(s.colonies.u8(1, 6) == (owner == kOther ? 1 : 0));
            if (owner == kOther) {  // the free planet of the star still can be settled
                CHECK(settle(s, *fixed, 2).ok());
            }
        }
    }
}

TEST_CASE("faults: the ship that founded a colony no longer counts (#774)", "[sim][faults]") {
    constexpr int kPointsUsed = 0x3C;
    for (const bool outpost : {false, true}) {
        CAPTURE(outpost);
        TurnState s = one_star({3, 3});
        put_colony(s, 0, 0, kPlayer, false);
        put_ship(s, 1, outpost ? kOutpostShip : kColonyShip);
        put_ship(s, 2, 0);
        reserve(s);
        const auto none = rules_with({});
        REQUIRE(calculate_colony(s, *none, kPlayer, 0).ok());  // the colony and its empire's sums
        const int before = s.players.i16(kPlayer, kPointsUsed);
        CHECK(before == 2);
        for (const bool by_panel : {false, true}) {
            CAPTURE(by_panel);
            const auto found = [&](TurnState& state, const TurnRules& rules) {
                const CommandResult r =
                    by_panel ? apply_command(state, rules,
                                             Command{.player = kPlayer, .order = FoundByShip{.ship = 1, .planet = 1}})
                             : settle(state, rules, 1);
                INFO(r.message);
                REQUIRE(r.ok());
                return static_cast<int>(state.players.i16(kPlayer, kPointsUsed));
            };
            TurnState classic = s;
            TurnState repaired = s;
            CHECK(found(classic, *none) == before);
            CHECK(found(repaired, *rules_with({"fix.ui.points_after_landing"})) == before - 1);
        }
    }
}

TEST_CASE("faults: the garrison within the limit by population stays (#773)", "[sim][faults]") {
    const auto count = [](const EconomyRules& rules, int offset, int units) {
        EconomyState s = make_state(economy_cases::all().front());
        Economy econ(s, rules);
        s.planets.w8(s.colonies.i16(0, 2), 5, 0);  // the smallest planet: 5, so 2 infantry and 1 tank
        s.colonies.w8(0, 0x0A, 16);                // but 16 people: 8 infantry and 4 tanks
        s.colonies.w8(0, 0x136 + (offset == 0x130 ? 22 : 2), 1);
        s.colonies.w16(0, offset, static_cast<std::uint16_t>(units));
        econ.apply_colony_changes(0, false);
        return static_cast<int>(s.colonies.i16(0, offset));
    };
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.colony.garrison_limit"});
    CHECK(count(none->economy, 0x130, 8) == 7);
    CHECK(count(fixed->economy, 0x130, 8) == 8);
    CHECK(count(fixed->economy, 0x130, 9) == 8);  // above both limits: one is disbanded
    CHECK(count(none->economy, 0x132, 4) == 3);
    CHECK(count(fixed->economy, 0x132, 4) == 4);
}

TEST_CASE("faults: food from production stops at the last production (#775)", "[sim][faults]") {
    const auto industry = [](const EconomyRules& rules) {
        EconomyState s = make_state(economy_cases::all().front());
        Economy econ(s, rules);
        s.colonies.w8(0, 0x136 + 16, 1);
        s.colonies.w8(0, 0x0A, 22);
        for (int k = 0; k < 22; ++k) {  // two workers, the rest scientists
            s.colonies.w32(0, 0x0C + 4 * k, 0x200U | ((k < 2 ? 1U : 2U) << 7));
        }
        econ.colony_pass(0);
        CHECK(s.colonies.u8(0, 0xEF) > 0);
        return static_cast<int>(s.colonies.i16(0, 0xE9));
    };
    CHECK(industry(rules_with({})->economy) < 0);
    CHECK(industry(rules_with({"fix.economy.food_from_production"})->economy) >= 0);
}

TEST_CASE("faults: a spy without room pays like trade goods and loses nothing else (#777)", "[sim][faults]") {
    struct Result {
        std::int64_t money;
        std::vector<int> queue;
        std::vector<int> done;  // the item of each "production done" message
        int noted;              // what the colony says it has finished when it is opened
    };
    const auto finish = [](const EconomyRules& rules, int spies, bool trader = false, bool alone = false) {
        EconomyState s = make_state(economy_cases::all().front());
        constexpr int kTradingTrait = 0x8B7;
        s.players.w8(s.colonies.i8(0, 0), kTradingTrait, trader ? 1 : 0);
        Economy econ(s, rules);
        econ.use_building_routines(true);
        econ.use_spy_routine(true);
        econ.all_colony_calculations();
        const int own = s.colonies.i8(0, 0);
        s.players.w8(own, 0xE57 + own, static_cast<std::uint32_t>(spies));
        const std::array<int, 7> items =
            alone ? std::array<int, 7>{-7, -1, -1, -1, -1, -1, -1} : std::array<int, 7>{-7, 22, -7, 7, -1, -1, -1};
        for (int k = 0; k < 7; ++k) {
            s.colonies.w16(0, 0x115 + 2 * k, static_cast<std::uint16_t>(items[static_cast<std::size_t>(k)]));
        }
        s.colonies.w16(0, 0x125, 100);  // the spy's price
        const std::int64_t before = s.players.u32(own, kTreasury);
        s.messages.clear();
        econ.apply_colony_changes(0, true);
        Result r{static_cast<std::int64_t>(s.players.u32(own, kTreasury)) - before, {}, {}, s.colonies.i16(0, 0x123)};
        for (const auto& [empire, message] : s.messages) {
            if (message.kind == static_cast<int>(MessageKind::colony) &&
                message.u8(3) == static_cast<int>(ColonyNote::produced)) {
                r.done.push_back(message.i16(4));
            }
        }
        for (int k = 0; k < 7 && s.colonies.i16(0, 0x115 + 2 * k) != -1; ++k) {
            r.queue.push_back(s.colonies.i16(0, 0x115 + 2 * k));
        }
        return r;
    };
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.colony.spy_without_room"});
    const Result classic = finish(none->economy, 63);
    CHECK(classic.money == 101);
    CHECK(classic.queue == std::vector<int>{7});
    const Result repaired = finish(fixed->economy, 63);
    CHECK(repaired.money == 50);
    CHECK(repaired.queue == std::vector<int>{22, 7});
    // A race that gets 1 BC for every point of trade goods gets as much here (#1149).
    CHECK(finish(none->economy, 63, true).money == 101);
    CHECK(finish(fixed->economy, 63, true).money == 100);
    CHECK(finish(fixed->economy, 63, true).queue == repaired.queue);
    // With room nothing changes: the spy is there and his first upkeep comes back.
    CHECK(finish(none->economy, 10).queue == finish(fixed->economy, 10).queue);
    CHECK(finish(none->economy, 10).money == finish(fixed->economy, 10).money);
    // The message of the turn: the sold production is not "a spy is ready" (#2667).
    CHECK(classic.done == std::vector<int>{-7});
    CHECK(repaired.done == std::vector<int>{kQueueTradeGoods});
    CHECK(finish(fixed->economy, 10).done == std::vector<int>{-7});
    // Nothing stands behind the spy: the colony keeps what it has finished, but not one that was sold (#2891).
    CHECK(finish(none->economy, 63, false, true).noted == -7);
    CHECK(finish(fixed->economy, 63, false, true).noted == -1);
    CHECK(finish(fixed->economy, 63, false, true).done == std::vector<int>{kQueueTradeGoods});
    CHECK(finish(none->economy, 10, false, true).noted == -7);
    CHECK(finish(fixed->economy, 10, false, true).noted == -7);
}

TEST_CASE("faults: research without a chosen field, and the turns until a breakthrough (#778, #780)", "[sim][faults]") {
    ResearchState s;
    s.num_players = 1;
    s.players.w16(0, 0xAC, 39);  // points a turn
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.research.first_turn_points"});
    CHECK(Research(s, none->research).check_breakthrough(0) == false);
    CHECK(s.players.u32(0, 0x1EB) == 0);
    const auto seed = s.rng.seed();
    CHECK(Research(s, fixed->research).check_breakthrough(0) == false);
    CHECK(s.players.u32(0, 0x1EB) == 39);
    CHECK(s.rng.seed() == seed);  // no draw: every other turn of the game goes as before

    // 0 of 900 points and 2700 a turn: sure in the next turn, but 1.31 says two.
    CHECK(Research::expected_turns(0, 900, 2700) == 2);
    CHECK(Research::expected_turns(0, 900, 2700, true) == 1);
    CHECK(Research::expected_turns(80, 80, 80) == 2);
    CHECK(Research::expected_turns(80, 80, 80, true) == 1);
    CHECK(Research::expected_turns(1000, 900, 2700) == Research::expected_turns(1000, 900, 2700, true));
    CHECK(Research::expected_turns(0, 80, 0, true) == -1);
}

TEST_CASE("faults: who can build the smallest warship can refit (#782)", "[sim][faults]") {
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.design.refit_condition"});
    TurnState s = one_star({3});
    put_colony(s, 0, 0, kPlayer, false);
    const auto known = [&](const TurnRules& rules) { return build_screen_view(s, rules, kPlayer, 0)->refit_known; };
    s.players.w16(kPlayer, 0x324, 4);  // fuel
    s.players.w8(kPlayer, 0x5A0, 2);   // and a drive, but no field yet
    CHECK_FALSE(known(*fixed));
    s.players.w8(kPlayer, 0xDA, 3);
    CHECK_FALSE(known(*none));
    CHECK(known(*fixed));
    s.players.w16(kPlayer, 0x324, 0);  // without fuel no warship either
    CHECK_FALSE(known(*fixed));
    s.players.w8(kPlayer, 0xDB, 3);  // both fields: as in 1.31
    CHECK(known(*none));
    CHECK(known(*fixed));
}

TEST_CASE("faults: a finished refit is valued with its owner's technologies (#999)", "[sim][faults]") {
    // The ship of the first of two people is finished while the other one sits at the computer; his government builds
    // ships for a third of the price.
    const auto cost = [](const TurnRules& rules, PlayerId at_the_computer) {
        TurnState s = one_star({3});
        put_colony(s, 0, 0, kPlayer, false);
        put_ship(s, 1, 0);
        s.ships.w8(1, kShipMode, 4);  // under refit, its refit price in the cost field
        s.ships.w16(1, 0x5E, 5);
        s.colonies.w16(0, 0x115, static_cast<std::uint16_t>(-101));
        s.colonies.w16(0, 0x125, 5000);
        s.players.w8(kPlayer, 0x89F, 3);
        s.players.w8(kOther, 0x89F, 1);
        s.players.w8(kOther, 0x28, 100);
        s.current_player = at_the_computer;
        const TurnReport report = run_turn(s, rules);
        INFO(report.error);
        REQUIRE(report.ok);
        REQUIRE(s.ships.u8(1, kShipMode) == 0);
        return s.ships.u16(1, 0x5E);
    };
    const auto none = rules_with({});
    const auto fixed = rules_with({"fix.design.refit_value"});
    const auto own = cost(*none, kPlayer);
    CHECK(own > 5);
    CHECK(cost(*none, kOther) == (own + 2) / 3);  // as in the original
    CHECK(cost(*fixed, kOther) == own);
    CHECK(cost(*fixed, kPlayer) == own);
}

TEST_CASE("faults: a surrendering empire hands over the technologies above 82 too (#783)", "[sim][faults]") {
    constexpr int kApps = 0x117;
    for (const bool fix : {false, true}) {
        CAPTURE(fix);
        const auto rules = rules_with(fix ? std::vector<std::string>{"fix.diplomacy.surrender_technologies"}
                                          : std::vector<std::string>{});
        TurnState s = one_star({3});
        put_colony(s, 0, 0, kPlayer, false);
        for (const int app : {40, 82, 83, 150, 0x41}) {
            s.players.w8(kPlayer, kApps + app, 3);
        }
        apply_council_bodies(s, *rules, {{CouncilEffectKind::absorb, {kPlayer, kOther}}});
        CHECK(s.players.u8(kOther, kApps + 40) == 3);
        CHECK(s.players.u8(kOther, kApps + 82) == 3);
        CHECK((s.players.u8(kOther, kApps + 83) == 3) == fix);
        CHECK((s.players.u8(kOther, kApps + 150) == 3) == fix);
        CHECK(s.players.u8(kOther, kApps + 0x41) != 3);  // of another government: never
    }
}

TEST_CASE("faults: a debt takes as many ships as it needs (#784)", "[sim][faults]") {
    const auto scrapped = [](const EconomyRules& econ) {
        EconomyState s;
        init_base(s);
        s.num_players = 2;
        s.num_ships = 3;
        s.difficulty = 2;
        s.players.w8(0, 0x28, 100);
        s.players.w8(1, 0x28, 3);
        // Three large ships, 18 points used of 5: 13 x 10 BC a turn; without one of them 70, for which 75 BC are
        // enough.
        s.players.w32(1, kTreasury, 75);
        for (int k = 0; k < 3; ++k) {
            s.ships.w8(k, 0x10, 5);
            s.ships.w8(k, kShipKind, 4);
            s.ships.w8(k, kShipOwner, 1);
            s.ships.w8(k, kShipMode, 0);
            s.ships.w16(k, 0x74, 0xFFFF);
        }
        DesignRules design{};
        RuleMatrix<5, 4> crew{};
        AiDesignEnv env;
        env.design = &design;
        env.crew = &crew;
        const auto rules = rules_with({});
        Ai ai(s, econ, rules->ai);
        ai.set_design_env(&env);
        ai.set_num_stars(1);
        ai.player_calculations(1);
        CHECK(s.players.i16(1, 0xB2) == -130);
        ai.cover_deficit(1, {});
        int gone = 0;
        for (int k = 0; k < 3; ++k) {
            gone += s.ships.u8(k, kShipMode) == 7 ? 1 : 0;
        }
        return gone;
    };
    CHECK(scrapped(rules_with({})->economy) == 2);
    CHECK(scrapped(rules_with({"fix.economy.scrap_count"})->economy) == 1);
}

namespace {

constexpr int kCarry = 0x12C, kFreighterTech = 0x15C, kFreighters = 0x36;
constexpr std::array<std::int16_t, kQueueSlots> kOnlyTradeGoods{kQueueTradeGoods, -1, -1, -1, -1, -1, -1};
constexpr std::array<std::int16_t, kQueueSlots> kOnlyFreighters{kQueueFreighters, -1, -1, -1, -1, -1, -1};

// The switches that lock a bought item.
std::unique_ptr<TurnRules> locking_rules() {
    return rules_with({"fix.colony.bought_item_locked", "fix.colony.repeat_cancel_after_purchase"});
}

// The tables of the game lent to a routine of the turn.
void on_economy(TurnState& s, const std::function<void(EconomyState&)>& fn) {
    EconomyState e;
    const auto lend = [&] {
        std::swap(e.colonies, s.colonies);
        std::swap(e.planets, s.planets);
        std::swap(e.stars, s.stars);
        std::swap(e.leaders, s.leaders);
        std::swap(e.players, s.players);
        std::swap(e.events, s.events);
        std::swap(e.ships, s.ships);
        std::swap(e.rng, s.rng);
    };
    lend();
    e.num_colonies = s.num_colonies;
    e.num_players = s.num_players;
    e.num_ships = s.num_ships;
    e.difficulty = s.difficulty;
    fn(e);
    lend();
}

// Runs a routine of the losses of a colony (ColonyLoss) on the game.
void on_loss(TurnState& s, const TurnRules& rules, const std::function<void(ColonyLoss&)>& fn) {
    on_economy(s, [&](EconomyState& e) {
        const ColonyAttackRules tables{.economy = &rules.economy,
                                       .combat = &rules.combat,
                                       .design = &rules.design,
                                       .ai = &rules.ai,
                                       .leaders = &rules.leaders};
        const ColonyAttackEnv env;
        ColonyLoss loss(e, tables, env);
        fn(loss);
    });
}

// A building of colony 0 is destroyed as by a saboteur in the turn (0x145EA).
void destroyed(TurnState& s, const TurnRules& rules, int building) {
    on_loss(s, rules, [&](ColonyLoss& loss) { loss.remove_building(0, building); });
}

// Colony 0 with a building and an item that needs it, a rich empire that may build freighters.
TurnState with_item(int building, int item) {
    TurnState s = one_star({3});
    put_colony(s, 0, 0, kPlayer, false);
    s.players.w32(kPlayer, kTreasury, 100000);
    s.players.w8(kPlayer, kFreighterTech, 3);
    s.colonies.w8(0, 0x136 + building, 1);
    s.colonies.w16(0, 0x115, static_cast<std::uint16_t>(item));
    return s;
}

// The same with ship 1 under construction.
TurnState with_ship(int building, int kind, int hull) {
    TurnState s = with_item(building, -101);
    put_ship(s, 1, kind);
    s.ships.w8(1, 0x10, static_cast<std::uint32_t>(hull));
    s.ships.w8(1, kShipMode, 6);
    s.ships.w16(1, 0x5E, 375);
    return s;
}

void buy_item(TurnState& s, const TurnRules& rules, std::uint16_t colony = 0) {
    const auto r = apply_command(s, rules, Command{.player = kPlayer, .order = BuyProduction{.colony = colony}});
    INFO(r.message);
    REQUIRE(r.ok());
}

void end_turn(TurnState& s, const TurnRules& rules) {
    const TurnReport report = run_turn(s, rules);
    INFO(report.error);
    REQUIRE(report.ok);
}

bool same_game(const TurnState& a, const TurnState& b) {
    return a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes() &&
           a.ships.bytes() == b.ships.bytes() && a.planets.bytes() == b.planets.bytes() &&
           a.stars.bytes() == b.stars.bytes() && a.leaders.bytes() == b.leaders.bytes() && a.rng.seed() == b.rng.seed();
}

// The bought item of the colony is gone and its production still there: every order is taken, none locks the next one,
// and what is built then gets the production, all as without the switches.
void check_free(TurnState stuck, int colony) {
    REQUIRE(stuck.colonies.i16(colony, 0x115) == kQueueEmpty);
    const int paid = stuck.colonies.u16(colony, kCarry);
    REQUIRE(paid > 0);
    const auto run = [&](const TurnRules& rules) {
        TurnState s = stuck;
        Command automatic = queue_of(colony, {-1, -1, -1, -1, -1, -1, -1});
        std::get<SetBuildQueue>(automatic.order).autobuild = true;
        CHECK(apply_command(s, rules, automatic).ok());
        CHECK(s.colonies.u8(colony, 0x129) == 1);
        CHECK(apply_command(s, rules, queue_of(colony, kOnlyTradeGoods)).ok());
        CHECK(s.colonies.u8(colony, 0x129) == 0);
        CHECK(apply_command(s, rules, queue_of(colony, kOnlyFreighters)).ok());
        CHECK(apply_command(s, rules, queue_of(colony, kOnlyTradeGoods)).ok());  // no lock on what came after it
        CHECK(apply_command(s, rules, queue_of(colony, kOnlyFreighters)).ok());
        CHECK(s.colonies.u16(colony, kCarry) == paid);
        const int before = s.players.i16(kPlayer, kFreighters);
        end_turn(s, rules);
        CHECK(s.colonies.u16(colony, kCarry) == 0);
        CHECK(s.players.i16(kPlayer, kFreighters) == before + 5);
        return s;
    };
    const auto none = rules_with({});
    const auto locking = locking_rules();
    const auto shown = static_cast<std::uint16_t>(colony);
    CHECK(build_screen_view(stuck, *locking, kPlayer, shown)->bought_gone);
    CHECK_FALSE(build_screen_view(stuck, *none, kPlayer, shown)->bought_gone);  // 1.31 keeps the first place closed
    CHECK(same_game(run(*none), run(*locking)));
}

}  // namespace

TEST_CASE("faults: a bought item that leaves the list with its building does not lock the colony (#1180)",
          "[sim][faults]") {
    struct Way {
        const char* name;
        TurnState (*start)();
        int building;
    };
    const std::array<Way, 3> ways{{
        {"a large ship and its yard", [] { return with_ship(8, 0, 2); }, 8},
        {"a troop ship and the barracks", [] { return with_ship(22, 2, 0); }, 22},
        {"terraforming under a shield",
         [] {
             TurnState s = with_item(28, 0x2C);
             s.planets.w8(0, 8, 1);  // a hostile world that only the shield makes better
             s.colonies.w8(0, 0xE2, 2);
             return s;
         },
         28},
    }};
    const auto rules = locking_rules();
    for (const Way& way : ways) {
        for (const bool sold : {true, false}) {
            CAPTURE(way.name, sold);
            TurnState s = way.start();
            buy_item(s, *rules);
            // As long as it stands there it is locked.
            CHECK(apply_command(s, *rules, queue_of(0, kOnlyTradeGoods)).refusal == CommandRefusal::bought_item_locked);
            if (sold) {
                const auto r = apply_command(
                    s, *rules,
                    Command{.player = kPlayer,
                            .order = SellBuilding{.colony = 0, .building = static_cast<std::uint8_t>(way.building)}});
                INFO(r.message);
                REQUIRE(r.ok());
            } else {
                destroyed(s, *rules, way.building);
            }
            check_free(s, 0);
            // A game that has stood like this for some turns: nobody could order anything, it goes on at once.
            for (int turn = 0; turn < 3; ++turn) {
                end_turn(s, *rules);
            }
            check_free(s, 0);
        }
    }
}

TEST_CASE("faults: two colonies bought the building that only one can have (#1180)", "[sim][faults]") {
    // Building 9 of the empire, building 48 of the star: finished in one colony it leaves the list of the other.
    for (const std::int16_t item : {std::int16_t{9}, std::int16_t{48}}) {
        CAPTURE(item);
        const auto rules = locking_rules();
        TurnState s = one_star({3, 3, 1});
        s.players.w32(kPlayer, kTreasury, 100000);
        s.players.w8(kPlayer, kFreighterTech, 3);
        for (int c = 0; c < 2; ++c) {
            put_colony(s, c, c, kPlayer, false);
            s.colonies.w16(c, 0x115, static_cast<std::uint16_t>(item));
        }
        buy_item(s, *rules, 0);
        buy_item(s, *rules, 1);
        end_turn(s, *rules);
        CHECK(s.colonies.u16(0, kCarry) == 0);
        check_free(s, 1);
    }
}

TEST_CASE("faults: what stands first after the bought item is not locked, the bought one is (#1180)", "[sim][faults]") {
    const auto rules = locking_rules();
    SECTION("the next item only gets the production") {
        TurnState s = with_ship(8, 0, 2);
        s.colonies.w16(0, 0x117, static_cast<std::uint16_t>(kQueueFreighters));
        buy_item(s, *rules);
        destroyed(s, *rules, 8);
        REQUIRE(s.colonies.i16(0, 0x115) == kQueueFreighters);
        CHECK(apply_command(s, *rules, queue_of(0, {kQueueTradeGoods, kQueueFreighters, -1, -1, -1, -1, -1})).ok());
    }
    SECTION("a building whose discount goes with the building it replaces is still the bought one") {
        for (const auto& [item, old] : {std::pair{8, 40}, std::pair{0x29, 40}, std::pair{0x29, 8}, std::pair{0x17, 24},
                                        std::pair{0x17, 28}, std::pair{0x18, 28}}) {
            CAPTURE(item, old);
            TurnState s = with_item(old, item);
            buy_item(s, *rules);
            destroyed(s, *rules, old);
            REQUIRE(s.colonies.i16(0, 0x115) == item);
            CHECK(apply_command(s, *rules, queue_of(0, kOnlyFreighters)).refusal == CommandRefusal::bought_item_locked);
        }
    }
}

TEST_CASE("faults: the automatic builder and a computer empire use the production of an item that is gone (#1180)",
          "[sim][faults]") {
    constexpr int kFactory = 7;  // cheaper than what was bought
    for (const PlayerId owner : {kPlayer, kOther}) {
        CAPTURE(owner);
        const auto rules = locking_rules();
        TurnState s = one_star({3, 3});
        put_colony(s, 0, 0, kPlayer, false);
        put_colony(s, 1, 1, owner, false);
        s.players.w8(owner, 0x117 + rules->ai.building_tech[kFactory], 3);
        s.colonies.w16(1, kCarry, 375);
        s.colonies.w8(1, 0x129, owner == kPlayer ? 1 : 0);
        for (int turn = 0; turn < 10 && s.colonies.u16(1, kCarry) != 0; ++turn) {  // it may draw another item first
            end_turn(s, *rules);
        }
        CHECK(s.colonies.u16(1, kCarry) == 0);
        CHECK(s.colonies.u8(1, 0x136 + kFactory) == 1);
    }
}

TEST_CASE("faults: a colony conquered in the turn of a purchase takes the orders of its new owner (#1180)",
          "[sim][faults]") {
    const auto rules = locking_rules();
    constexpr int kYard = 8;
    TurnState s = one_star({3, 3});
    put_colony(s, 0, 0, kOther, false);
    put_colony(s, 1, 1, kPlayer, false);
    s.players.w32(kPlayer, kTreasury, 100000);
    s.players.w8(kPlayer, kFreighterTech, 3);
    s.colonies.w16(0, 0x115, kYard);
    s.colonies.w16(0, kCarry, static_cast<std::uint32_t>(rules->economy.building_cost[kYard]));
    on_loss(s, *rules, [&](ColonyLoss& loss) { loss.change_owner(0, kPlayer, nullptr); });
    REQUIRE(s.colonies.u8(0, 0) == kPlayer);
    check_free(s, 0);
}

TEST_CASE("faults: BUY pays the rest of the item that inherits a purchase (#1180)", "[sim][faults]") {
    constexpr int kYard = 8;  // dearer than the ship that was bought
    const auto locking = locking_rules();
    TurnState s = with_ship(kYard, 0, 2);
    buy_item(s, *locking);
    destroyed(s, *locking, kYard);
    const int left = s.colonies.u16(0, kCarry);
    s.colonies.w16(0, 0x115, kYard);
    const int cost = locking->economy.building_cost[kYard];
    REQUIRE(left > 0);
    REQUIRE(left < cost);
    const Command buy{.player = kPlayer, .order = BuyProduction{.colony = 0}};
    TurnState original = s;
    CHECK(apply_command(original, *rules_with({}), buy).refusal == CommandRefusal::already_bought);  // as in 1.31
    const auto treasury = static_cast<int>(s.players.u32(kPlayer, kTreasury));
    const auto r = apply_command(s, *locking, buy);
    INFO(r.message);
    REQUIRE(r.ok());
    CHECK(r.production == cost - left);  // only what was missing
    CHECK(r.bc >= 2 * (cost - left));
    CHECK(static_cast<int>(s.players.u32(kPlayer, kTreasury)) == treasury - r.bc);
    CHECK(s.colonies.u16(0, kCarry) == cost);
    // Now it is a bought item like any other.
    CHECK(apply_command(s, *locking, buy).refusal == CommandRefusal::already_bought);
    CHECK(apply_command(s, *locking, queue_of(0, kOnlyTradeGoods)).refusal == CommandRefusal::bought_item_locked);
    end_turn(s, *locking);
    CHECK(s.colonies.u8(0, 0x136 + kYard) == 1);
    CHECK(s.colonies.u16(0, kCarry) == 0);
}

TEST_CASE("faults: the officer of a refit that is lost with its yard goes to the pool (#1259)", "[sim][faults]") {
    constexpr int kYard = 8, kLeader = 5, kLeaderPlace = 0x35, kLeaderState = 0x39;
    for (const bool fix : {false, true}) {
        for (const bool sold : {true, false}) {
            CAPTURE(fix, sold);
            const auto rules = rules_with(fix ? std::vector<std::string>{"fix.colony.lost_refit_officer"}
                                              : std::vector<std::string>{});
            TurnState s = with_ship(kYard, 0, 2);
            s.ships.w8(1, kShipMode, 4);  // under refit, its officer stayed aboard
            s.ships.w16(1, 0x74, kLeader);
            s.leaders.w8(kLeader, 0x3A, kPlayer);
            s.leaders.w8(kLeader, kLeaderState, 1);
            s.leaders.w16(kLeader, kLeaderPlace, 1);
            if (sold) {
                const auto r = apply_command(
                    s, *rules, Command{.player = kPlayer, .order = SellBuilding{.colony = 0, .building = kYard}});
                INFO(r.message);
                REQUIRE(r.ok());
            } else {
                destroyed(s, *rules, kYard);
            }
            CHECK(s.ships.u8(1, kShipMode) == 5);  // the ship is gone in both
            CHECK(s.leaders.u8(kLeader, 0x3A) == kPlayer);
            CHECK(s.leaders.u8(kLeader, kLeaderState) == (fix ? 0 : 1));
            CHECK(s.leaders.i16(kLeader, kLeaderPlace) == (fix ? -1 : 1));
            CHECK(s.ships.i16(1, 0x74) == (fix ? -1 : kLeader));
        }
    }
}

TEST_CASE("faults: a settlement base set to repeat, a whole turn with the real check (#2282)", "[sim][faults]") {
    constexpr int kQueue = 0x115, kProgress = 0x125, kBehind = 7;
    constexpr const char* kSwitch = "opt.colony.repeat_settlement_base";
    const auto none = rules_with({});  // as the original (oracle, 2026-12-29: repeat_queue_ref.py)
    const auto option = rules_with({kSwitch});
    REQUIRE_FALSE(none->economy.repeat_settlement_base);
    REQUIRE(option->economy.repeat_settlement_base);
    // The turn in which the first item is finished; what stands in the queue then.
    const auto finish = [](TurnState& s, const TurnRules& rules, std::vector<int> items) {
        items.resize(kQueueSlots, -1);
        for (int k = 0; k < kQueueSlots; ++k) {
            s.colonies.w16(0, kQueue + 2 * k, static_cast<std::uint32_t>(items[static_cast<std::size_t>(k)]) & 0xFFFF);
        }
        s.colonies.w16(
            0, kProgress,
            static_cast<std::uint32_t>(rules.economy.building_cost[static_cast<std::size_t>(items.front())]));
        end_turn(s, rules);
        std::vector<int> left;
        for (int k = 0; k < kQueueSlots && s.colonies.i16(0, kQueue + 2 * k) != -1; ++k) {
            left.push_back(s.colonies.i16(0, kQueue + 2 * k));
        }
        return left;
    };
    const auto system = [&](const std::vector<int>& kinds) {
        TurnState s = one_star(kinds);
        put_colony(s, 0, 0, kPlayer, false);
        for (const PlayerId p : {kPlayer, kOther}) {
            s.players.w8(p, 0xE72, kNobody);  // nobody's vassal, no hand-over mark of the star: both empty the queue
            s.stars.w8(0, 0x67 + p, kNobody);
        }
        for (const int id : {static_cast<int>(kColonyBaseBuilding), kBehind, 48}) {
            s.players.w8(kPlayer, 0x117 + none->ai.building_tech[static_cast<std::size_t>(id)], 3);
        }
        return s;
    };
    using Queue = std::vector<int>;
    const Queue repeated{kColonyBaseBuilding, kQueueRepeat, kBehind};
    SECTION("two free planets: the original stops after one, the option goes on to the last place") {
        TurnState classic = system({3, 3, 3});
        CHECK(finish(classic, *none, repeated) == Queue{kBehind});
        CHECK(classic.colonies.u8(0, kBaseReady) == 1);
        TurnState s = system({3, 3, 3});
        CHECK(finish(s, *option, repeated) == repeated);
        CHECK(s.colonies.u8(0, kBaseReady) == 1);
        reserve(s);
        REQUIRE(settle(s, *option, 1).ok());
        CHECK(finish(s, *option, repeated) == Queue{kBehind});  // this base takes the last planet
        CHECK(s.colonies.u8(0, kBaseReady) == 1);
    }
    SECTION("one free planet: the base that is finished takes it, both stop") {
        for (const TurnRules* rules : {none.get(), option.get()}) {
            TurnState s = system({3, 3});
            CHECK(finish(s, *rules, repeated) == Queue{kBehind});
        }
    }
    SECTION("a base that another own colony of the star has ordered takes a planet, too") {
        TurnState s = system({3, 3, 3, 3});
        put_colony(s, 1, 1, kPlayer, false);
        TurnState alone = s;
        CHECK(finish(alone, *option, repeated) == repeated);
        s.colonies.w16(1, kQueue, kColonyBaseBuilding);
        CHECK(finish(s, *option, repeated) == Queue{kBehind});
    }
    SECTION("a base further back in the same queue takes a planet, too: no base too many") {
        TurnState s = system({3, 3, 3});
        CHECK(finish(s, *option, {kColonyBaseBuilding, kQueueRepeat, kColonyBaseBuilding}) ==
              Queue{kColonyBaseBuilding});
    }
    SECTION("another empire has finished a base there, too: both are scrapped and the repeat ends, one is lost") {
        for (const TurnRules* rules : {none.get(), option.get()}) {
            TurnState s = system({3, 3, 3, 3});
            put_colony(s, 1, 3, kOther, false);
            s.players.w8(kOther, 0x28, 100);  // a person, so nobody uses the base in the turn
            s.players.w32(kOther, kTreasury, 1000);
            s.colonies.w8(1, kBaseReady, 1);
            const auto left = finish(s, *rules, repeated);
            CAPTURE(s.colonies.u8(1, 0), s.colonies.u8(1, kBaseReady), s.stars.u8(0, kController));
            CHECK(left == Queue{kBehind});
            CHECK(s.colonies.u8(0, kBaseReady) == 0);
        }
    }
    const auto start_queue = [&](TurnState& s) {
        s.colonies.w8(0, kBaseReady, 1);
        for (int k = 0; k < 3; ++k) {
            s.colonies.w16(0, kQueue + 2 * k,
                           static_cast<std::uint32_t>(repeated[static_cast<std::size_t>(k)]) & 0xFFFF);
        }
    };
    SECTION("an enemy warship at the star scraps the base: the repeat ends only with the option") {
        constexpr int kTreaty = 0x627, kWar = 4;
        for (const bool with_option : {false, true}) {
            CAPTURE(with_option);
            TurnState s = system({3, 3, 3});
            start_queue(s);
            put_ship(s, 1, 0, kOther);
            s.players.w8(kPlayer, kTreaty + kOther, kWar);
            star_controller_pass(s, kColonyBaseRefund, false, with_option);
            CHECK(s.colonies.u8(0, kBaseReady) == 0);
            CHECK(s.colonies.i16(0, kQueue) == (with_option ? kBehind : kColonyBaseBuilding));
            CHECK(s.colonies.i16(0, kQueue + 2) == (with_option ? -1 : kQueueRepeat));
        }
    }
    SECTION("a base given back by the player ends the repeat, with either way of giving back; a bought one stays") {
        const auto single = rules_with({kSwitch, "fix.colony.base_needs_place"});
        for (const TurnRules* rules : {none.get(), option.get(), single.get()}) {
            for (const int paid : {0, 200}) {
                CAPTURE(rules->economy.repeat_settlement_base, rules->small.fix_base_needs_place, paid);
                TurnState s = system({3, 3, 3});
                start_queue(s);
                s.colonies.w16(0, 0x12C, static_cast<std::uint32_t>(paid));
                REQUIRE(settle(s, *rules, -1).ok());
                CHECK(s.colonies.u8(0, kBaseReady) == 0);
                const bool ends = rules->economy.repeat_settlement_base && paid == 0;
                CHECK(s.colonies.i16(0, kQueue) == (ends ? kBehind : kColonyBaseBuilding));
            }
        }
    }
    // YES finds no free colony record: the player reads it and the base waits.
    const auto no_room = [](TurnState& s, const TurnRules& rules) {
        REQUIRE(settle(s, rules, 1).refusal == CommandRefusal::no_free_colony);
        const CommandResult r = apply_command(
            s, rules, Command{.player = kPlayer, .order = ReadReport{.kind = ReadReport::Kind::no_room, .number = 0}});
        INFO(r.message);
        REQUIRE(r.ok());
        CHECK(s.colonies.u8(0, kBaseReady) == 1);
    };
    // Every other colony record is an outpost of the empire at the other stars.
    const auto fill_table = [](TurnState& s) {
        const int first = s.num_planets;
        for (int c = s.num_colonies; c < s.colonies.count(); ++c) {
            const int planet = s.num_planets++;
            const int star = 1 + ((planet - first) / 5);
            s.stars.w16(star, 0x4A + (2 * ((planet - first) % 5)), static_cast<std::uint32_t>(planet));
            s.stars.w8(star, 0x14, kNobody);
            s.planets.w8(planet, 2, static_cast<std::uint32_t>(star));
            s.planets.w8(planet, 4, 3);
            put_colony(s, c, planet, kPlayer, true);
            s.num_stars = star + 1;
        }
    };
    const auto queue_now = [](const TurnState& s) {
        Queue out;
        for (int k = 0; k < kQueueSlots && s.colonies.i16(0, kQueue + 2 * k) != -1; ++k) {
            out.push_back(s.colonies.i16(0, kQueue + 2 * k));
        }
        return out;
    };
    const int cost = none->economy.building_cost[static_cast<std::size_t>(kColonyBaseBuilding)];
    SECTION("a base that waits for a free colony record leaves the repeat as it is (#2474)") {
        for (const TurnRules* rules : {none.get(), option.get()}) {
            TurnState s = system({3, 3, 3, 3});  // no record is kept for the empire
            start_queue(s);
            no_room(s, *rules);
            CHECK(queue_now(s) == repeated);
        }
    }
    SECTION("the next base in the list waits with its production until the first one has settled (#2474)") {
        const Queue plain{kColonyBaseBuilding, kColonyBaseBuilding};
        const Queue both{kColonyBaseBuilding, kQueueRepeat, kColonyBaseBuilding};
        for (const Queue& items : {plain, both, repeated}) {
            CAPTURE(items);
            TurnState s = system({3, 3, 3, 3});
            fill_table(s);
            const Queue waiting = items == plain ? Queue{kColonyBaseBuilding} : items;
            CHECK(finish(s, *option, items) == waiting);
            CHECK(base_holds_list(s, kPlayer, 0));  // the notice names the list, too
            CHECK_FALSE(base_holds_list(s, kOther, 0));
            CHECK_FALSE(base_holds_list(s, kPlayer, 1));
            for (int turn = 0; turn < 3; ++turn) {
                CAPTURE(turn);
                no_room(s, *option);
                s.colonies.w16(0, kProgress, static_cast<std::uint32_t>(cost));
                end_turn(s, *option);
                CHECK(queue_now(s) == waiting);
                CHECK(s.colonies.i16(0, kProgress) >= cost);
            }
            // An outpost far away is given up: the first base has its record, and in the next turn the second is there.
            const int last = s.num_colonies - 1;
            s.planets.w16(s.colonies.i16(last, 2), 0, 0xFFFF);
            s.colonies.w8(last, 0, kNobody);
            s.colonies.w16(last, 2, 0xFFFF);
            end_turn(s, *option);
            CHECK(queue_now(s) == waiting);
            REQUIRE(settle(s, *option, 1).ok());
            CHECK(s.colonies.u8(0, kBaseReady) == 0);
            CHECK_FALSE(base_holds_list(s, kPlayer, 0));
            end_turn(s, *option);
            CHECK(s.colonies.u8(0, kBaseReady) == 1);
            CHECK(queue_now(s) == (items == plain  ? Queue{}
                                   : items == both ? Queue{kColonyBaseBuilding}  // two planets for two bases
                                                   : repeated));
        }
    }
    SECTION("without the option, and for a computer empire, the second one is built over it as in the original") {
        for (const bool person : {true, false}) {
            std::vector<Queue> left;
            std::vector<int> progress;
            for (const TurnRules* rules : {none.get(), option.get()}) {
                TurnState s = system({3, 3, 3, 3});
                fill_table(s);
                s.players.w8(kPlayer, 0x28, person ? 100U : 1U);
                s.colonies.w8(0, kBaseReady, 1);
                left.push_back(finish(s, *rules, {kColonyBaseBuilding, kBehind}));
                progress.push_back(s.colonies.i16(0, kProgress));
            }
            CAPTURE(person, left, progress);
            if (person) {
                CHECK(left.front() == Queue{kBehind});
                CHECK(left.back() == Queue{kColonyBaseBuilding, kBehind});
            } else {
                CHECK(left.front() == left.back());
                CHECK(progress.front() == progress.back());
            }
        }
    }
    SECTION("without the mark one base is one base") {
        TurnState s = system({3, 3, 3});
        CHECK(finish(s, *option, {kColonyBaseBuilding, kBehind}) == Queue{kBehind});
        CHECK_FALSE(base_holds_list(s, kPlayer, 0));  // what stands behind it is built
    }
    SECTION("the option touches no other building; 48 goes on while there are asteroids") {
        for (const TurnRules* rules : {none.get(), option.get()}) {
            TurnState s = system({3, 3, 3});
            CHECK(finish(s, *rules, {kBehind, kQueueRepeat, -2}) == Queue{-2});
            TurnState belts = system({3, 1, 1});
            CHECK(finish(belts, *rules, {48, kQueueRepeat, kBehind}) == Queue{48, kQueueRepeat, kBehind});
            CHECK(finish(belts, *rules, {48, kQueueRepeat, kBehind}) == Queue{kBehind});
        }
    }
}

TEST_CASE("build screen: what a colony can never build again is named for the build lists (#2283)",
          "[sim][build-lists]") {
    constexpr int kClimate = 0xE2, kPlanetFlags = 0x10, kGovernment = 0x89F;
    const auto rules = rules_with({});
    TurnState s = one_star({3, 3});
    put_colony(s, 0, 0, kPlayer, false);
    for (const int tech : rules->ai.building_tech) {
        s.players.w8(kPlayer, 0x117 + tech, 3);
    }
    const auto never = [&](int climate, int flags) {
        s.colonies.w8(0, kClimate, static_cast<std::uint32_t>(climate));
        s.planets.w8(0, kPlanetFlags, static_cast<std::uint32_t>(flags));
        const auto v = build_screen_view(s, *rules, kPlayer, 0);
        REQUIRE(v);
        for (const std::int16_t id : v->never_ids) {
            CAPTURE(id);
            CHECK(std::ranges::find(v->building_ids, id) == v->building_ids.end());
        }
        return v->never_ids;
    };
    using Ids = std::vector<std::int16_t>;
    CHECK(never(0, 0) == Ids{17, 37, 44});  // toxic: nothing makes it milder
    CHECK(never(1, 0).empty());             // radiated: barren under a shield
    CHECK(never(2, 0).empty());             // barren: the soil waits for a better climate
    CHECK(never(7, 0).empty());
    CHECK(never(7, 2) == Ids{37});
    CHECK(never(8, 2) == Ids{37, 44});  // 17 can be ordered now
    CHECK(never(9, 2) == Ids{17, 37, 44});
    s.players.w8(kPlayer, kGovernment, 6);  // no use for buildings of morale and for a new capital
    CHECK(never(7, 0) == Ids{9, 20, 31});
}
