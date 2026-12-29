// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sums of an empire in the largest games (#1764): with the longer tables (#1382) they leave the 16 bits of their
// fields. And what a mod's numbers can do to single fields of a colony. No game data.
//
// The largest game: 13 empires, 254 stars, 1275 colonies of at most 42 people, 2000 ships.
//   value of an empire      field     largest it can reach            what holds it
//   population              +0xA6     53,550                          stops at 32,767 (longer tables)
//   food, industry made     +0xA8/AA  hundreds of thousands           stops at 32,767
//   research                +0xAC     hundreds of thousands           stops at 32,767, as in 1.31
//   income before upkeep    +0xAE     hundreds of thousands           stops at 32,767, as in 1.31
//   food balance            +0xB0     hundreds of thousands           compared whole, stored stopped
//   net income              +0xB2     from -196,602                   stops at both ends
//   upkeep, the sum         +0xB4     196,602 (32 bits)               readers take all 32 bits
//   building upkeep         +0xB8     325,125                         stops at 32,767
//   freighter upkeep        +0xBA     16,383                          half of the freighters
//   ship upkeep             +0xBC     120,000                         stops at 32,767
//   spies' upkeep           +0xBE     819 (13 x 63)                   fits
//   tribute paid            +0xC0     39,000 (12 receivers)           stops at 32,767
//   officers' upkeep        +0xC2     67 leaders, a few hundred       fits
//   command points          +0x3A     about 15,500                    fits
//   command points used     +0x3C     12,000 (2000 ships x 6)         fits
//   freighters              +0x36     no end (repeated production)    stops at 32,767
//   free capacity/shortfall +0x38     -53,550                         stops at -32,768
//   food shipped            +0x3E     the capacity                    fits
//   colonists on the way    +0x40     a short fixed list              fits
//   citizens (treaties)     +0x5A2/C4 53,550                          stops at 32,767
//   treaty values           +0x5A4/C6 about 42,000                    stops at 32,767
//   strength of the ships   +0x5EA    64,000 (2000 x 32)              stops at 32,767
//   room of the colonies    (none)    53,550                          stops at 32,767
//   known technology        +0x224    32 bits                         fits
//   treasury                +0x32     32 bits                         fits
//   score                   (screen)  about 56,000                    stops at 32,767
// With the original's 500 ship records every value is as in 1.31, also where 1.31 cuts it.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <utility>

#include "../../src/sim/src/diplomacy_galaxy.hpp"
#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_small.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

constexpr int kShipUpkeepByte = 0xF2, kBuildings = 0x136, kPops = 0x0A, kQueue = 0x115;

// The state of the first generated case with the original's ship table or the longer one.
EconomyState state_of(bool longer) {
    EconomyState s = make_state(economy_cases::all().front());
    if (longer) {
        s.ships = RecordTable(kShipRecord, kMostShipSlots);
        for (int i = 0; i < kMostShipSlots; ++i) {
            s.ships.w8(i, 0x63, 0xFF);
            s.ships.w8(i, 0x64, 5);
        }
        s.num_ships = 0;
    }
    return s;
}

// `n` colonies of empire 0, each with what `set` writes.
template <class Set>
void colonies_of(EconomyState& s, int n, Set set) {
    s.num_colonies = n;
    for (int c = 0; c < n; ++c) {
        for (int o = 0; o < kColonyRecord; ++o) {
            s.colonies.w8(c, o, 0);
        }
        s.colonies.w8(c, kPops, 1);
        set(c);
    }
}

}  // namespace

TEST_CASE("large sums: the upkeep of buildings does not turn into money (#1764)", "[economy][limits]") {
    const EconomyRules rules = classic_economy_rules();
    for (const bool longer : {false, true}) {
        CAPTURE(longer);
        EconomyState s = state_of(longer);
        colonies_of(s, 164, [&s](int c) { s.colonies.w8(c, kShipUpkeepByte, 200); });  // 32,800 BC
        Economy(s, rules).player_upkeep(0);
        CHECK(s.players.i16(0, 0xB8) == (longer ? 32767 : -32736));
    }
}

TEST_CASE("large sums: food is shipped from a surplus above 16 bits (#1764)", "[economy][limits]") {
    const EconomyRules rules = classic_economy_rules();
    constexpr int kFood = 0xE7, kEats = 0xEF, kReceived = 0xF3;
    for (const bool longer : {false, true}) {
        CAPTURE(longer);
        EconomyState s = state_of(longer);
        // 82 colonies with 400 spare each (32,800) and one that needs 4.
        colonies_of(s, 83, [&s](int c) {
            s.colonies.w16(c, kFood, c < 82 ? 400 : 0);
            s.colonies.w8(c, kEats, c < 82 ? 0 : 4);
        });
        s.players.w16(0, 0x36, 5);
        s.players.w16(0, 0x40, 0);
        Economy(s, rules).food_shipping(0);
        CHECK(s.colonies.i16(82, kReceived) == (longer ? 4 : 0));
        CHECK(s.players.i16(0, 0x3E) == (longer ? 4 : 0));
    }
}

TEST_CASE("large sums: a shortfall of freighters above 16 bits stays a shortfall (#1764)", "[economy][limits]") {
    const EconomyRules rules = classic_economy_rules();
    constexpr int kFood = 0xE7, kEats = 0xEF;
    EconomyState s = state_of(true);
    // 90 colonies with 400 spare each and 150 that want 240 each: 36,000 either way.
    colonies_of(s, 240, [&s](int c) {
        s.colonies.w16(c, kFood, c < 90 ? 400 : 0);
        s.colonies.w8(c, kEats, c < 90 ? 0 : 240);
    });
    s.players.w16(0, 0x36, 100);
    s.players.w16(0, 0x40, 0);
    Economy(s, rules).food_shipping(0);
    CHECK(s.players.i16(0, 0x38) == -32768);
}

TEST_CASE("large sums: the freighters stop at the end of their field (#1764)", "[economy][limits]") {
    const EconomyRules rules = classic_economy_rules();
    for (const bool longer : {false, true}) {
        CAPTURE(longer);
        EconomyState s = state_of(longer);
        Economy econ(s, rules);
        econ.all_colony_calculations();
        const int owner = s.colonies.i8(0, 0);
        s.players.w16(owner, 0x36, 32765);
        s.colonies.w16(0, kQueue, 0xFFF1);
        s.colonies.w16(0, kQueue + 2, 0xFFFF);
        s.colonies.w16(0, 0x125, 20000);
        econ.apply_colony_changes(0, true);
        CHECK(s.players.i16(owner, 0x36) == (longer ? 32767 : -32766));
    }
}

TEST_CASE("large sums: the strength of many large ships stays positive (#1764)", "[economy][limits]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = state_of(true);
    s.num_ships = 1100;
    for (int i = 0; i < s.num_ships; ++i) {
        s.ships.w8(i, 0x63, 0);
        s.ships.w8(i, 0x64, 0);
        s.ships.w8(i, 0x10, 5);  // 32 each: 35,200
        s.ships.w8(i, 0x11, 0);
    }
    Economy(s, rules).all_colony_calculations();
    CHECK(s.players.i16(0, 0x5EA) == 32767);
}

TEST_CASE("large sums: a computer empire counts all of its upkeep before it buys (#1764)", "[ai][limits]") {
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    // Without upkeep the purchase is made; with 40,000 BC of it there is no money for it.
    for (const std::int64_t upkeep : {0, 40000}) {
        CAPTURE(upkeep);
        EconomyState s = make_ai_state(ai_cases::all().front());
        s.ships = RecordTable(kShipRecord, kMostShipSlots);
        s.num_ships = 0;
        Ai ai(s, er, rules);
        ai.economy().all_colony_calculations();
        int c = 0;
        while (s.colonies.i8(c, 0) < 0 || ai.economy().blockaded(c)) {
            ++c;
        }
        const int p = s.colonies.i8(c, 0);
        for (int other = 0; other < s.num_colonies; ++other) {
            s.colonies.w16(other, kQueue, other == c ? 0xFFF9 : 0xFFFF);  // a spy, 100 production
            s.colonies.w16(other, 0x12C, 0);
            s.colonies.w16(other, 0x125, 0);
        }
        s.players.w32(p, 0x32, 1000000);
        s.players.w32(p, 0xB4, upkeep);
        if (upkeep != 0) {
            s.players.w32(p, 0x32, 1000);
        }
        const std::uint32_t before = s.players.u32(p, 0x32);
        ai.economy().all_colony_calculations();
        s.players.w32(p, 0xB4, upkeep);
        INFO("colony " << c << " of " << p << ", price " << ai.cost_to_buy(c) << ", blockaded "
                       << ai.economy().blockaded(c));
        REQUIRE(ai.cost_to_buy(c) > 0);
        ai.buy_outright(p);
        CHECK((s.players.u32(p, 0x32) == before) == (upkeep != 0));
    }
}

TEST_CASE("large sums: the tribute an empire pays to many stops at 32,767 (#1764)", "[economy][limits]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = state_of(true);
    s.num_players = 8;
    s.num_colonies = 0;
    s.players.w16(0, 0xAE, 32767);  // what it takes in, a fifth of it to each of seven: 45,871
    s.players.w32(0, 0xE78, 0);
    for (int r = 1; r < 8; ++r) {
        s.players.w16(0, 0x63F + 2 * r, 4);
    }
    Economy(s, rules).player_upkeep(0);
    CHECK(s.players.i16(0, 0xC0) == 32767);
}

TEST_CASE("large sums: the freighters a computer empire is given stop at their end (#1764)", "[ai][limits]") {
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    // The gift before the jobs.
    EconomyState s = make_ai_state(ai_cases::all().front());
    s.ships = RecordTable(kShipRecord, kMostShipSlots);
    s.num_ships = 0;
    s.players.w16(0, 0x36, 32765);
    s.players.w16(0, 0x38, -100);
    Ai ai(s, er, rules);
    ai.freighter_hint[0] = 1;
    ai.freighter_cheat(0);
    CHECK(s.players.i16(0, 0x36) == 32767);

    // The gift after the farmers, to an empire that stays short of food.
    int given = 0;
    for (const auto& c : ai_cases::all()) {
        EconomyState f = make_ai_state(c);
        f.ships = RecordTable(kShipRecord, kMostShipSlots);
        for (int i = 0; i < kMostShipSlots; ++i) {
            f.ships.w8(i, 0x63, 0xFF);
            f.ships.w8(i, 0x64, 5);
        }
        f.num_ships = 0;
        f.difficulty = 10;  // the draw of 1 to 10 always gives them
        Ai planner(f, er, rules);
        planner.economy().all_colony_calculations();
        for (int p = f.num_players - 1; p >= 0; --p) {
            if (f.players.u8(p, 0x28) == 100) {
                continue;
            }
            f.players.w16(p, 0x36, 32765);
            f.players.w16(p, 0x38, -100);
            f.players.w16(p, 0x40, 6553);  // all of them busy with colonists: a hungry colony stays hungry
            planner.collect(p);
            planner.jobs(p, false);
            CHECK(f.players.i16(p, 0x36) > 0);
            given += f.players.i16(p, 0x36) == 32767 ? 1 : 0;
        }
    }
    CHECK(given > 0);
}

TEST_CASE("large sums: a computer empire asks for freighters for a very large shortfall (#1764)", "[ai][limits]") {
    const EconomyRules er = classic_economy_rules();
    const AiRules rules = classic_ai_rules();
    for (const int shortfall : {1300, 32768}) {
        CAPTURE(shortfall);
        EconomyState s = make_ai_state(ai_cases::all().front());
        s.ships = RecordTable(kShipRecord, kMostShipSlots);
        for (int i = 0; i < kMostShipSlots; ++i) {
            s.ships.w8(i, 0x63, 0xFF);
            s.ships.w8(i, 0x64, 5);
        }
        s.num_ships = 0;
        int p = 0;
        while (s.players.u8(p, 0x28) == 100) {
            ++p;
        }
        s.players.w16(p, 0x38, -shortfall);
        Ai ai(s, er, rules);
        ai.economy().all_colony_calculations();
        s.players.w16(p, 0x38, -shortfall);
        ai.data_pass(ai_cases::all().front().stars, kLaneRadius);
        ai.strengths() = ai.strength_pass();
        const AiNeeds needs = ai.compute_empire_needs(ai.strengths());
        CHECK(needs.u8(AiNeeds::wanted_freight(p)) == 255);
    }
}

TEST_CASE("large sums: the room of the colonies that diplomacy reads stops at 32,767 (#1764)", "[sim][limits]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    TurnState t;
    t.num_players = 1;
    t.colonies = RecordTable(kColonyRecord, 1100);
    t.num_colonies = 1100;
    t.planets.w8(0, 5, 4);          // every colony on the largest, best planet
    t.players.w8(0, 0x117 + 3, 3);  // with the technology and the building for more people: 32 each
    for (int c = 0; c < t.num_colonies; ++c) {
        t.colonies.w8(c, 0xE2, 9);
        t.colonies.w8(c, kBuildings + 15, 1);
    }
    RecordTable players = t.players;
    CHECK(colony_capacity(t, players, *rules, 0) == 32767);
}

TEST_CASE("large sums: the citizens that treaties are counted from stop at 32,767 (#1764)", "[sim][turn][limits]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    TurnState t;
    t.num_players = 1;
    t.ships = RecordTable(kShipRecord, kMostShipSlots);
    t.colonies = RecordTable(kColonyRecord, 800);
    t.num_colonies = 800;
    for (int c = 0; c < t.num_colonies; ++c) {
        t.colonies.w8(c, kPops, 42);  // 33,600 of the empire's own people (empire 0, words of zero)
    }
    treaty_values_step(t, rules->small, [](int) { return 0; });
    CHECK(t.players.i16(0, 0x5A2) == 32767);
    CHECK(t.players.i16(0, 0x5C4) == 32767);
}

TEST_CASE("large sums: the score of a very large empire is not negative (#1764)", "[sim][endgame][limits]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = EndgameRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    rules->whole_numbers = true;  // the longer tables are the Remake's
    EndgameState es;
    es.num_players = 1;
    es.ships = RecordTable(kShipRecord, kMostShipSlots);
    es.colonies = RecordTable(kColonyRecord, 800);
    es.num_colonies = 800;
    es.stardate = rules->start_stardate;
    for (int c = 0; c < es.num_colonies; ++c) {
        es.colonies.w8(c, kPops, 42);
    }
    const FinalScore score = Endgame(es, *rules).final_score(0);
    CHECK(score.people == 33600);
    CHECK(score.total == score.people + score.time);  // in full, and the score stops at what the hall can hold
    CHECK(score.score == 32767);
}

TEST_CASE("mod numbers: a price below what a building replaces is no price (#1764)", "[economy][mods]") {
    EconomyRules rules = classic_economy_rules();
    rules.building_cost[8] = 300;
    EconomyState s = state_of(false);
    s.colonies.w8(0, kBuildings + 40, 1);
    CHECK(Economy(s, rules).item_cost(0, 8) == 0);
}

TEST_CASE("mod numbers: what a building replaces takes its own price off (#2157)", "[economy][mods]") {
    constexpr int kQueue0 = 0x115, kProgress = 0x125, kCarry = 0x12C;
    EconomyRules rules = classic_economy_rules();
    // Colony 0 with the buildings `old` and nothing else of those looked at here.
    const auto price = [&rules](int item, std::initializer_list<int> old) {
        EconomyState s = state_of(false);
        for (const int b : {8, 24, 28, 40}) {
            s.colonies.w8(0, kBuildings + b, 0);
        }
        for (const int b : old) {
            s.colonies.w8(0, kBuildings + b, 1);
        }
        return Economy(s, rules).item_cost(0, item);
    };
    const auto cost = [&rules](int b) { return rules.building_cost[static_cast<std::size_t>(b)]; };
    CHECK(cost(40) == 400);  // the original's amounts are the shipped prices
    CHECK(cost(24) == 200);
    CHECK(cost(8) == 1000);
    CHECK(cost(28) == 80);
    rules.building_cost[40] = 50;
    rules.building_cost[24] = 60;
    rules.building_cost[28] = 30;
    CHECK(price(8, {40}) == cost(8) - 50);
    CHECK(price(0x17, {24}) == cost(0x17) - 60);
    CHECK(price(0x17, {28}) == cost(0x17) - 30);
    CHECK(price(0x18, {28}) == cost(0x18) - 30);
    CHECK(price(0x29, {40}) == cost(0x29) - 50);
    rules.building_cost[8] = 300;
    CHECK(price(0x29, {8}) == cost(0x29) - 300);
    // Bought for the lower price, and what it replaces is sold before the turn ends: it stays bought.
    EconomyState s = state_of(false);
    s.colonies.w8(0, kBuildings + 40, 0);
    s.colonies.w16(0, kQueue0, 8);
    s.colonies.w16(0, kProgress, 10);
    s.colonies.w16(0, kCarry, static_cast<std::uint32_t>(cost(8) - 50 - 10));
    CHECK(Economy(s, rules).first_item_bought(0));
}

TEST_CASE("mod numbers: a colony's upkeep stops at the end of its byte (#1764)", "[economy][mods]") {
    EconomyRules rules = classic_economy_rules();
    rules.building_upkeep[7] = 255;
    rules.building_upkeep[9] = 1;
    rules.maintenance_percent.fill(0);
    EconomyState s = state_of(false);
    s.colonies.w8(0, kBuildings + 7, 1);
    s.colonies.w8(0, kBuildings + 9, 1);
    Economy(s, rules).colony_pass(0);
    CHECK(s.colonies.u8(0, kShipUpkeepByte) == 255);
}

TEST_CASE("mod numbers: a colony's morale stops at the ends of its byte (#2260)", "[economy][mods]") {
    constexpr int kMorale = 0x07, kGovernment = 0x89E, kCapital = 0x41;
    for (const int value : {-50, 50}) {
        CAPTURE(value);
        EconomyRules rules = classic_economy_rules();
        rules.government_morale.fill(value);
        rules.no_capital_morale.fill(value);
        rules.barracks_morale.fill(value);
        EconomyState s = state_of(false);
        const int owner = s.colonies.i8(0, 0);
        s.players.w8(owner, kGovernment, 0);
        s.players.w16(owner, kCapital, 0xFFFF);  // no capital
        s.colonies.w8(0, kBuildings + 2, 1);     // barracks
        Economy econ(s, rules);
        const int total = econ.morale_breakdown(0).total();
        REQUIRE((value < 0 ? total < -128 : total > 127));
        econ.colony_pass(0);
        CHECK(s.colonies.i8(0, kMorale) == (value < 0 ? -128 : 127));
        CHECK(econ.morale_breakdown(0).counted() == s.colonies.i8(0, kMorale));  // what the box shows
    }
}

TEST_CASE("mod numbers: a planet has 42 places however high the limit is set (#1764)", "[economy][mods]") {
    constexpr int kGrowth = 0xC8;
    EconomyRules rules = classic_economy_rules();
    rules.size_pop_base.fill(50);
    rules.climate_pop_percent.fill(100);
    EconomyState s = state_of(false);
    const int owner = s.colonies.i8(0, 0);
    s.players.w8(owner, 0x8B1, 1);  // eats nothing
    Economy econ(s, rules);
    REQUIRE(econ.colony_race_max_pop(0, owner) > 42);
    CHECK(econ.max_population(s.colonies.i16(0, 2), owner) == 42);
    s.colonies.w8(0, kPops, 42);
    for (int k = 0; k < 42; ++k) {
        s.colonies.w32(
            0, 0x0C + 4 * k,
            0x200U | (1U << 7) | (static_cast<std::uint32_t>(owner) << 4) | static_cast<std::uint32_t>(owner));
    }
    econ.colony_pass(0);
    econ.population_growth(0);
    CHECK(s.colonies.i16(0, kGrowth + 2 * owner) == 0);
}
