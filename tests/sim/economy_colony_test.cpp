// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony step of the economy (docs/re/economy.md "Colony step") against the model: generated cases, plus
// readable hand-made checks.
#include <array>
#include <catch2/catch_test_macros.hpp>

#include "economy_support.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

TEST_CASE("economy rules: the classic set loads and every table has its shape", "[economy]") {
    const EconomyRules r = classic_economy_rules();
    CHECK(r.mineral_industry[4] == 8);
    CHECK(r.building_upkeep[16] == 10);
    CHECK(r.building_cost[48] == 800);
    CHECK(r.integration_rate[5] == 120);
}

TEST_CASE("economy rules: a damaged table is an error that names the entry", "[economy]") {
    auto parsed =
        RuleFile::parse("openmoo2-rules 1\nruleset t\ntable economy.mineral_industry 1 4\n 1 2 3 5\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = EconomyRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("economy.mineral_industry") != std::string::npos);
    CHECK(rules.error().find("1 x 5") != std::string::npos);
}

TEST_CASE("economy: the colony step reproduces the model on the generated cases", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        const EconomyState start = make_state(c);
        EconomyState s = start;
        Economy econ(s, rules);
        for (const int col : econ.live_colonies()) {
            econ.colony_pass(col);
        }
        expect_tables(start, s, c.colony, std::string(c.name) + " colony step");
        CHECK(s.faults() == 0);
    }
}

TEST_CASE("economy: a small colony works out by hand", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    const economy_cases::Case& basic = economy_cases::all().front();
    REQUIRE(std::string(basic.name) == "basic");
    EconomyState s = make_state(basic);
    Economy econ(s, rules);
    econ.colony_pass(0);
    // 5 pops of race 0 (2 farmers, 2 workers, 1 scientist) on a planet with 3 food per farmer, buildings 4, 7, 9
    CHECK(s.colonies.u8(0, 0xDD) == 8);  // 3 x 2 + 2 (building 4)
    CHECK(s.colonies.u8(0, 0xDE) == 5);  // 3 (mineral class 2) + 1 (building 4) + 1 (building 7)
    CHECK(s.colonies.u8(0, 0xDF) == 4);  // 3, 4 with building 4
    CHECK(s.colonies.u8(0, 0xEF) == 5);  // 5 pops x 2 half units, (10 + 1) / 2
    CHECK(s.colonies.u8(0, 0xF0) == 0);  // nobody eats industry
    CHECK(s.colonies.i8(0, 7) == -4);    // government 2: -4, no leader, the capital stands
    CHECK(s.colonies.i16(0, 0xE7) == 6);
    CHECK(s.colonies.i16(0, 0xE9) == 11);
    CHECK(s.colonies.i16(0, 0xEB) == 3);
    CHECK(s.colonies.i16(0, 0xED) == 11);
}

TEST_CASE("economy: shipping, growth and specialty reproduce the model on the generated cases", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        const EconomyState start = make_state(c);
        EconomyState s = start;
        Economy econ(s, rules);
        for (const int col : econ.live_colonies()) {
            econ.colony_pass(col);
        }
        for (int p = 0; p < s.num_players; ++p) {
            econ.food_shipping(p);
        }
        for (const int col : econ.live_colonies()) {
            econ.population_growth(col);
            econ.specialty(col);
        }
        expect_tables(start, s, c.growth, std::string(c.name) + " growth");
        CHECK(s.faults() == 0);
    }
}

namespace {
// Two colonies of empire 0 on the planets of star 0 with the given food and food upkeep (no pops, so the pass is not
// run: only the shipping step reads these fields).
EconomyState two_colonies(int food0, int upkeep0, int food1, int upkeep1, int capacity) {
    EconomyState s;
    init_base(s);
    s.num_players = 1;
    s.num_colonies = 2;
    for (int c = 0; c < 2; ++c) {
        s.colonies.w8(c, 0, 0);
        s.colonies.w16(c, 2, c);
        s.planets.w8(c, 2, 0);
    }
    s.colonies.w16(0, 0xE7, food0);
    s.colonies.w8(0, 0xEF, upkeep0);
    s.colonies.w16(1, 0xE7, food1);
    s.colonies.w8(1, 0xEF, upkeep1);
    s.players.w16(0, 0x36, capacity);
    return s;
}
}  // namespace

TEST_CASE("economy: food shipping covers a deficit when freighters and surplus are enough", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = two_colonies(10, 4, 2, 6, 10);
    Economy(s, rules).food_shipping(0);
    CHECK(s.colonies.i16(0, 0xF3) == -6);  // the exporter shows its surplus
    CHECK(s.colonies.i16(1, 0xF3) == 4);   // the importer gets exactly its deficit
    CHECK(s.players.i16(0, 0xB0) == 2);    // surplus 6 - need 4
    CHECK(s.players.i16(0, 0x3E) == 4);    // shipped
    CHECK(s.players.i16(0, 0x38) == 6);    // capacity left
}

TEST_CASE("economy: food shipping is limited by the freighter capacity", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = two_colonies(10, 4, 2, 6, 3);
    Economy(s, rules).food_shipping(0);
    CHECK(s.colonies.i16(1, 0xF3) == 3);  // one unit per capacity point, the colony stays short
    CHECK(s.players.i16(0, 0x3E) == 3);
    CHECK(s.players.i16(0, 0x38) == -1);  // the capacity ran out: the shortfall, negative
}

TEST_CASE("economy: specialty is the largest of food, industry and research when it is over half", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = two_colonies(0, 0, 0, 0, 0);
    Economy econ(s, rules);
    s.colonies.w16(0, 0xE7, 2);
    s.colonies.w16(0, 0xE9, 9);
    s.colonies.w16(0, 0xEB, 1);
    econ.specialty(0);
    CHECK(s.colonies.u8(0, 0x0B) == 1);  // industry: 9 of 12
    s.colonies.w16(0, 0xE7, 5);
    s.colonies.w16(0, 0xE9, 6);
    s.colonies.w16(0, 0xEB, 5);
    econ.specialty(0);
    CHECK(s.colonies.u8(0, 0x0B) == 0xFF);  // 6 of 16 is not more than half
}

TEST_CASE("economy: empire sums, upkeep and officers reproduce the model on the generated cases", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        const EconomyState start = make_state(c);
        EconomyState s = start;
        Economy(s, rules).all_colony_calculations();
        expect_tables(start, s, c.pass, std::string(c.name) + " whole pass");
        CHECK(s.faults() == 0);
    }
}

TEST_CASE("economy: officer upkeep follows hire value, level and the free skills", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s;
    init_base(s);
    s.num_players = 1;
    const auto leader = [&s](int id, int experience, int hire, std::uint32_t skills) {
        s.leaders.w8(id, 0x3A, 0);
        s.leaders.w8(id, 0x39, 0);
        s.leaders.w16(id, 0x24, experience);
        s.leaders.w16(id, 0x32, hire);
        s.leaders.w32(id, 0x26, skills);
    };
    leader(1, 200, 100, 0);      // level 2: 100 x 3 x 10 = 3000 -> (3000 + 99) / 100 = 30
    leader(2, 0, 5, 0);          // level 0: 5 x 10 = 50 -> 1 (the minimum)
    leader(3, 200, 100, 0x100);  // cost-double skill: no upkeep
    leader(0x41, 200, 100, 0);   // the free leader
    const Economy econ(s, rules);
    CHECK(econ.officer_upkeep(0, 1) == 30);
    CHECK(econ.officer_upkeep(0, 2) == 1);
    CHECK(econ.officer_upkeep(0, 3) == 0);
    CHECK(econ.officer_upkeep(0, 0x41) == 0);
    Economy(s, rules).player_upkeep(0);
    CHECK(s.players.u16(0, 0xC2) == 31);  // leaders 1 and 2 (the others cost nothing)
}

TEST_CASE("economy: the load fix-ups move the old research field and clear the treaty bytes", "[economy]") {
    EconomyState s;
    s.num_players = 2;
    s.players.w16(0, 0x2E, 77);
    s.apply_load_fixups();
    CHECK(s.players.u16(0, 0x2E) == 0);
    CHECK(s.players.u32(0, 0x1EB) == 77);
    CHECK(s.players.u8(0, 0x897) == 0xFF);
    CHECK(s.players.u8(1, 0x898) == 0xFF);
    CHECK(s.players.u8(1, 0x899) == 0);  // only the first num_players bytes
}

TEST_CASE("economy: the turn step (growth, integration, ground forces, empty colonies) reproduces the model",
          "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        const EconomyState start = make_state(c);
        EconomyState s = start;
        Economy econ(s, rules);
        econ.all_colony_calculations();
        s.rng.set_seed(c.seed);
        for (int col = 0; col < s.num_colonies; ++col) {
            if (s.colonies.i8(col, 0) != -1 && s.colonies.u8(col, 6) == 0) {
                econ.apply_colony_changes(col, false, c.spy_added);
            }
        }
        const std::string tag = std::string(c.name) + " turn step";
        expect_tables(start, s, c.apply_np, tag);
        CHECK(s.rng.seed() == c.apply_np.rng);
        std::vector<economy_cases::EffectRec> got;
        for (const auto& e : s.effects) {
            got.push_back({static_cast<std::uint8_t>(e.kind), e.colony, e.value});
        }
        REQUIRE(got.size() == c.apply_np.effects.size());
        for (std::size_t i = 0; i < got.size(); ++i) {
            CHECK(got[i].kind == c.apply_np.effects[i].kind);
            CHECK(got[i].colony == c.apply_np.effects[i].colony);
            CHECK(got[i].value == c.apply_np.effects[i].value);
        }
    }
}

TEST_CASE("economy: barracks train a unit every fifth turn up to the pop based limit", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.all_colony_calculations();
    s.colonies.w8(0, 0x136 + 22, 1);  // ground force building: limit = 5 pops / 2 = 2 units
    s.colonies.w8(0, 0x135, 4);       // fourth turn done
    econ.apply_colony_changes(0, false);
    CHECK(s.colonies.u8(0, 0x135) == 0);
    CHECK(s.colonies.i16(0, 0x130) == 1);
    CHECK(s.colonies.u8(0, 0xDC) == 1);  // the colony's age counter
    s.colonies.w16(0, 0x130, 2);         // at the limit: nothing more is trained
    s.colonies.w8(0, 0x135, 4);
    econ.apply_colony_changes(0, false);
    CHECK(s.colonies.u8(0, 0x135) == 4);
    CHECK(s.colonies.i16(0, 0x130) == 2);
}

TEST_CASE("economy: a pop that the empire cannot feed starves, the last pop of the owner never does", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.all_colony_calculations();
    s.colonies.w16(0, 0xC8, -1500);  // growth of the owner race: -1.5 pops per turn
    econ.apply_colony_changes(0, false);
    CHECK(s.colonies.u8(0, 0x0A) == 3);  // two pops died: the accumulator -1500 gains 1000 per death, 500 is left
    CHECK(s.colonies.i16(0, 0xB4) == 500);
    s.colonies.w8(0, 0x0A, 1);
    s.colonies.w16(0, 0xC8, -3000);
    econ.apply_colony_changes(0, false);
    CHECK(s.colonies.u8(0, 0x0A) == 1);  // the last pop of the owner is protected
}

TEST_CASE("economy: the turn with production reproduces the model", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const auto& c : economy_cases::all()) {
        const EconomyState start = make_state(c);
        EconomyState s = start;
        Economy econ(s, rules);
        econ.all_colony_calculations();
        s.rng.set_seed(c.seed);
        econ.apply_all_colony_changes(c.spy_added);
        const auto compare_effects = [&s](const economy_cases::Stage& stage, const std::string& tag) {
            REQUIRE(s.effects.size() == stage.effects.size());
            for (std::size_t i = 0; i < s.effects.size(); ++i) {
                CHECK(static_cast<int>(s.effects[i].kind) == stage.effects[i].kind);
                CHECK(s.effects[i].colony == stage.effects[i].colony);
                CHECK(s.effects[i].value == stage.effects[i].value);
            }
            static_cast<void>(tag);
        };
        expect_tables(start, s, c.apply, std::string(c.name) + " apply");
        CHECK(s.rng.seed() == c.apply.rng);
        compare_effects(c.apply, c.name);
        econ.all_colony_calculations();
        expect_tables(start, s, c.turn, std::string(c.name) + " turn");
        CHECK(s.faults() == 0);
    }
}

TEST_CASE("economy: a finished building is added, its upkeep value goes to the treasury", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.all_colony_calculations();  // industry 11, no industry upkeep
    s.colonies.w16(0, 0x115, 7);     // building 7: cost 60, upkeep 1
    s.colonies.w16(0, 0x117, 0xFFFF);
    s.colonies.w16(0, 0x125, 55);  // 55 + 11 = 66
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u16(0, 0x115) == 0xFFFF);  // the queue head is empty again
    CHECK(s.colonies.i16(0, 0x125) == 6);       // 66 - 60 carried on
    CHECK(s.colonies.u16(0, 0x123) == 7);       // last completed item
    CHECK(s.players.u32(0, 0x32) == 1);
    bool added = false;
    for (const auto& e : s.effects) {
        added = added || (e.kind == EffectKind::add_building && e.colony == 0 && e.value == 7);
    }
    CHECK(added);
}

TEST_CASE("economy: a repeated building, the ids 44 and 48, a spy without room and the automatic builder (#235)",
          "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.use_building_routines(true);
    econ.use_spy_routine(true);
    econ.all_colony_calculations();
    int answer = 1, steps = 0, built = 0;
    econ.set_queue_routines({.autobuild =
                                 [&](int c) {
                                     ++built;
                                     s.colonies.w16(c, 0x115, 7);
                                 },
                             .can_build = [&](int, int) { return answer; },
                             .step_and_shipping = [&](int) { ++steps; }});
    const auto finish = [&](std::vector<int> items) {
        items.resize(7, -1);
        for (int k = 0; k < 7; ++k) {
            s.colonies.w16(0, 0x115 + 2 * k, items[static_cast<std::size_t>(k)]);
        }
        s.colonies.w16(0, 0x125, 20000);
        econ.apply_colony_changes(0, true);
        std::vector<int> left;
        for (int k = 0; k < 7 && s.colonies.i16(0, 0x115 + 2 * k) != -1; ++k) {
            left.push_back(s.colonies.i16(0, 0x115 + 2 * k));
        }
        return left;
    };
    using Queue = std::vector<int>;
    // The marker keeps the building only while the colony can build it again; then both go.
    CHECK(finish({11, -10, 7}) == Queue{11, -10, 7});
    CHECK(steps == 1);
    answer = 0;
    CHECK(finish({11, -10, 7}) == Queue{7});
    // 44 leaves the queue when nothing is left to change.
    CHECK(finish({44, 44, 7}) == Queue{7});
    // A spy without room: every spy leaves the queue, and the item that moved up is lost.
    s.players.w8(s.colonies.i8(0, 0), 0xE57 + s.colonies.i8(0, 0), 63);
    CHECK(finish({-7, 22, -7, 7}) == Queue{7});
    // The automatic builder: asked when the queue ran empty, and before the step while it only holds trade goods.
    s.colonies.w8(0, 0x129, 1);
    CHECK(finish({22}) == Queue{7});
    CHECK(built == 1);
    finish({-2});
    CHECK(built == 3);  // 7 was chosen, finished at once, and the next one chosen
}

TEST_CASE("economy: a better climate counts the food of the planet's own one, also under a shield (#2258)",
          "[economy]") {
    // Item 44 and the planet's food byte; `climate` is the planet's, `effective` the colony's.
    const auto food_after = [](const EconomyRules& rules, int climate, int effective, int food) {
        EconomyState s = make_state(economy_cases::all().front());
        Economy econ(s, rules);
        econ.use_building_routines(true);
        const int world = s.colonies.i16(0, 2);
        s.stars.w16(s.planets.u8(world, 2), 0x4A, world);  // the inner orbit: gives climate 3
        s.colonies.w8(0, 0xE2, effective);
        s.planets.w8(world, 8, climate);
        s.planets.w8(world, 0x0B, food);
        econ.add_building(0, 44);
        CHECK(s.planets.u8(world, 8) == 3);
        return int{s.planets.u8(world, 0x0B)};
    };
    EconomyRules rules = classic_economy_rules();
    CHECK(food_after(rules, 1, 2, 0) == 1);  // 1.31's numbers: both old climates feed nothing
    rules.climate_food[1] = 0;
    rules.climate_food[2] = 2;
    rules.climate_food[3] = 1;
    CHECK(food_after(rules, 1, 2, 0) == 1);  // it was 255
    CHECK(food_after(rules, 2, 2, 2) == 1);
    rules.climate_food[1] = 5;  // a byte that is not of this table: it stops at nothing
    CHECK(food_after(rules, 1, 2, 0) == 0);
}

TEST_CASE("economy: with the building routines a finished building is present and the queue closes up", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.use_building_routines(true);
    econ.all_colony_calculations();  // industry 11
    const int owner = s.colonies.i8(0, 0);
    const auto queue = [&](std::initializer_list<int> items) {
        int k = 0;
        for (const int q : items) {
            s.colonies.w16(0, 0x115 + 2 * k++, q);
        }
        for (; k < 7; ++k) {
            s.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
        }
    };
    // Building 22 (infantry): present, at once up to four units by the population (not below the units there).
    queue({22, 7});  // the emptied head is closed up after the completion
    s.colonies.w16(0, 0x125, 60);
    s.colonies.w16(0, 0x130, 0);
    s.colonies.w8(0, 0x135, 3);
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u8(0, 0x136 + 22) == 1);
    const int pops = s.colonies.u8(0, 0x0A);
    const bool famous = s.players.u8(owner, 0x8BD) != 0;
    CHECK(s.colonies.i16(0, 0x130) == std::min(std::max(famous ? pops : pops / 2, 1), 4));
    CHECK(s.colonies.u8(0, 0x135) == 0);
    CHECK(s.colonies.u16(0, 0x115) == 7);
    CHECK(s.colonies.u16(0, 0x117) == 0xFFFF);
    // Item 44 (a better planet type) by the effective type: 2 by the orbit (the first gives 3), 5, 6 and 7 give 8.
    const int world = s.colonies.i16(0, 2);
    s.stars.w16(s.planets.u8(world, 2), 0x4A, world);
    for (const auto& [from, to] : {std::pair{2, 3}, {3, 7}, {4, 6}, {5, 8}, {6, 8}, {7, 8}}) {
        CAPTURE(from);
        s.colonies.w8(0, 0xE2, from);
        s.planets.w8(world, 8, from);
        econ.add_building(0, 44);
        CHECK(s.planets.u8(world, 8) == to);
    }
    // Each slot is closed once: two empty slots in a row leave one of them (the original's loop).
    queue({0xFFFF, 0xFFFF, 7});
    econ.close_queue_gaps(0);
    CHECK(s.colonies.u16(0, 0x115) == 0xFFFF);
    CHECK(s.colonies.u16(0, 0x117) == 7);

    // Building 13 replaces ids 32 and 5: both present ones are refunded with their full cost and leave the queue.
    queue({13, 5, 32});
    s.colonies.w16(0, 0x125, 300);
    s.colonies.w8(0, 0x136 + 32, 1);
    s.colonies.w8(0, 0x136 + 5, 1);
    const auto before = static_cast<std::int64_t>(s.players.u32(owner, 0x32));
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u8(0, 0x136 + 13) == 1);
    CHECK(s.colonies.u8(0, 0x136 + 32) == 0);
    CHECK(s.colonies.u8(0, 0x136 + 5) == 0);
    CHECK(static_cast<std::int64_t>(s.players.u32(owner, 0x32)) ==
          before + rules.building_cost[32] + rules.building_cost[5] + rules.building_upkeep[13]);
    CHECK(s.colonies.u16(0, 0x115) == 0xFFFF);

    // Building 37 changes the planet instead of being present: base food +1, flag bit 2.
    const int planet = s.colonies.i16(0, 2);
    const int food = s.planets.u8(planet, 0x0B);
    queue({37});
    s.colonies.w16(0, 0x125, 300);
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u8(0, 0x136 + 37) == 0);
    CHECK(s.planets.u8(planet, 0x0B) == food + 1);
    CHECK((s.planets.u8(planet, 0x10) & 2) != 0);
}

// Loading clears these bytes where surplus colonists lay on them (#1183) and relies on this.
TEST_CASE("economy: everything between the growth and the food groups is worked out anew", "[economy]") {
    constexpr int kGrowthRate = 0xC8, kAge = 0xDC, kFoodGroup = 0xFC;
    const EconomyRules rules = classic_economy_rules();
    for (const auto& one : economy_cases::all()) {
        EconomyState s = make_state(one);
        Economy econ(s, rules);
        econ.all_colony_calculations();
        const RecordTable before = s.colonies;
        for (int c = 0; c < s.num_colonies; ++c) {
            for (int at = kGrowthRate; at < kFoodGroup; ++at) {
                if (at != kAge && s.colonies.i8(c, 0) != -1) {
                    s.colonies.w8(c, at, 0);
                }
            }
        }
        econ.all_colony_calculations();
        for (int c = 0; c < s.num_colonies; ++c) {
            for (int at = kGrowthRate; at < kFoodGroup; ++at) {
                INFO("colony " << c << " byte " << at);
                CHECK(s.colonies.u8(c, at) == before.u8(c, at));
            }
        }
    }
}

// The highest limit a race can have is 42, as many as the colony's list has places: the next one must replace somebody.
TEST_CASE("economy: a built person in a colony of 42 people takes the place of another", "[economy]") {
    constexpr int kPops = 0x0A, kPopList = 0x0C, kBuiltWorker = -5, kMost = 42, kBuiltKind = 8;
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    const int owner = s.colonies.i8(0, 0), planet = s.colonies.i16(0, 2);
    s.planets.w8(planet, 5, 4);  // the largest size and the best climate
    s.planets.w8(planet, 8, 9);
    s.players.w8(owner, 0x8AC, 1);      // lives below the ground as well
    s.players.w8(owner, 0x8B1, 1);      // and eats nothing
    s.players.w8(owner, 0x117 + 3, 3);  // the technology and the building for more people
    s.colonies.w8(0, 0x136 + 15, 1);
    s.colonies.w8(0, kPops, kMost);
    for (int k = 0; k < kMost; ++k) {
        s.colonies.w32(
            0, kPopList + 4 * k,
            0x200U | (1U << 7) | (static_cast<std::uint32_t>(owner) << 4) | static_cast<std::uint32_t>(owner));
    }
    Economy econ(s, rules);
    econ.use_building_routines(true);
    econ.all_colony_calculations();
    REQUIRE(econ.colony_race_max_pop(0, owner) == kMost);
    s.colonies.w16(0, 0x115, kBuiltWorker);
    s.colonies.w16(0, 0x117, 0xFFFF);
    s.colonies.w16(0, 0x125, 20000);
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u8(0, kPops) == kMost);
    int built = 0;
    for (int k = 0; k < kMost; ++k) {
        built += (s.colonies.u32(0, kPopList + 4 * k) & 0xFU) == kBuiltKind ? 1 : 0;
    }
    CHECK(built == 1);
}

// A player's own rule set may allow more people on a planet than a colony has places for.
TEST_CASE("economy: with larger limits children and built people end at 42 as well (#1183)", "[economy]") {
    constexpr int kPops = 0x0A, kPopList = 0x0C, kGrowthAcc = 0xB4, kGrowth = 0xC8, kBuiltWorker = -5, kPlaces = 42;
    EconomyRules rules = classic_economy_rules();
    rules.size_pop_base.fill(100);
    rules.climate_pop_percent.fill(100);
    EconomyState s = make_state(economy_cases::all().front());
    const int owner = s.colonies.i8(0, 0);
    s.players.w8(owner, 0x8B1, 1);  // eats nothing
    s.colonies.w8(0, kPops, kPlaces - 1);
    for (int k = 0; k < kPlaces; ++k) {
        s.colonies.w32(
            0, kPopList + 4 * k,
            0x200U | (1U << 7) | (static_cast<std::uint32_t>(owner) << 4) | static_cast<std::uint32_t>(owner));
    }
    Economy econ(s, rules);
    econ.use_building_routines(true);
    econ.all_colony_calculations();
    REQUIRE(econ.colony_race_max_pop(0, owner) > kPlaces);
    s.colonies.w16(0, 0x115, 0xFFFF);
    s.colonies.w16(0, kGrowthAcc + 2 * owner, 0);
    s.colonies.w16(0, kGrowth + 2 * owner, 2500);  // two and a half children in one turn, and one place
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u8(0, kPops) == kPlaces);
    CHECK(s.colonies.u16(0, kGrowthAcc + 2 * owner) == 999);
    s.colonies.w16(0, 0x115, kBuiltWorker);
    s.colonies.w16(0, 0x117, 0xFFFF);
    s.colonies.w16(0, 0x125, 20000);
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u8(0, kPops) == kPlaces);
    CHECK(s.colonies.u16(0, kGrowthAcc + 2 * owner) == 999);
}

TEST_CASE("economy: freighters add capacity and an unfinished item only stores its progress", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.all_colony_calculations();
    s.colonies.w16(0, 0x115, 0xFFF1);  // freighters: cost 50
    s.colonies.w16(0, 0x117, 0xFFFF);
    s.colonies.w16(0, 0x125, 10);  // 10 + 11 = 21: not enough
    econ.apply_colony_changes(0, true);
    CHECK(s.colonies.u16(0, 0x115) == 0xFFF1);
    CHECK(s.colonies.i16(0, 0x125) == 21);
    s.colonies.w16(0, 0x125, 45);  // 45 + 11 = 56: done
    econ.apply_colony_changes(0, true);
    CHECK(s.players.u16(0, 0x36) == 5);
    CHECK(s.players.u32(0, 0x32) == 5);
    CHECK(s.colonies.i16(0, 0x125) == 6);
}

TEST_CASE("economy: a finished ship item leaves construction, a repeat marker queues a copy", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    econ.set_ship_completion({0, 10, 20, 30, 40}, false);
    econ.all_colony_calculations();  // industry 11
    const int owner = s.colonies.i8(0, 0);
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w8(i, 0x63, 0xFF);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    s.num_ships = 3;
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
    }
    s.ships.w8(3, 0x63, s.colonies.i8(0, 0));  // a free record beyond the ship count
    const int star = s.planets.u8(s.colonies.i16(0, 2), 2);
    const auto queue_ship = [&](int slot, int kind) {
        s.ships.w8(slot, 0x63, owner);
        s.ships.w8(slot, 0x64, 6);
        s.ships.w8(slot, 0x11, kind);
        s.ships.w16(slot, 0x5E, 50);
        s.ships.w16(slot, 0x65, star);
    };
    s.players.w16(owner, 0x326 + 0x5E, 50);
    queue_ship(1, 1);  // a colony ship under construction
    s.colonies.w16(0, 0x115, static_cast<std::uint16_t>(-101));
    s.colonies.w16(0, 0x117, 0xFFF9);  // the spy behind it
    s.colonies.w16(0, 0x125, 45);      // 45 + 11 = 56 >= 50
    s.stars.w8(star, 0x36, 9);
    econ.apply_colony_changes(0, true);
    CHECK(s.ships.u8(1, 0x64) == 0);
    CHECK(s.ships.u8(1, 0x80) == 1);
    CHECK(s.stars.u8(star, 0x36) == 0);
    CHECK((s.stars.u8(star, 0x35) & (1 << owner)) != 0);  // a colony ship marks its star for the empire
    CHECK(s.colonies.u16(0, 0x115) == 0xFFF9);            // the queue closed up behind the finished ship
    CHECK(s.colonies.u16(0, 0x117) == 0xFFFF);
    CHECK(s.colonies.i16(0, 0x125) == 6);

    // With a repeat marker the same design is queued again in a new record and the marker stays behind it.
    queue_ship(2, 0);
    s.colonies.w16(0, 0x115, static_cast<std::uint16_t>(-102));
    s.colonies.w16(0, 0x117, 0xFFF6);
    s.colonies.w16(0, 0x125, 45);
    s.ships.w8(2, 0x10, 2);
    s.ships.w8(2, 0x71, 1);
    s.colonies.w8(0, 0x15C, 1);  // the colony trains its new ships
    econ.apply_colony_changes(0, true);
    CHECK(s.ships.u8(2, 0x64) == 0);
    CHECK(s.ships.u8(2, 0x71) == 2);
    CHECK(s.ships.u16(2, 0x72) == 20);
    const int fresh = -(s.colonies.i16(0, 0x115) + 100);
    CHECK(fresh == 3);  // the first ship is in orbit; the copy takes the free record beyond the count
    CHECK(s.ships.u8(3, 0x64) == 6);
    CHECK(s.ships.u8(3, 0x10) == 2);
    CHECK(s.colonies.u16(0, 0x117) == 0xFFF6);
    CHECK(s.num_ships == 4);
}

TEST_CASE("economy: a colony calculated twice in a row keeps its remembered job values (#192)", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    EconomyState s = make_state(economy_cases::all().front());
    Economy econ(s, rules);
    constexpr int kResearchPerScientist = 0xDF, kResearch = 2;
    econ.colony_pass(0);
    const int value = econ.race_base(0, kResearch, 0);
    s.job_memory = JobMemory{true, {}};
    CHECK(econ.race_base(0, kResearch, 0) == value);
    s.colonies.w8(0, kResearchPerScientist, s.colonies.u8(0, kResearchPerScientist) + 5);
    CHECK(econ.race_base(0, kResearch, 0) == value);  // still the remembered value
    s.colonies.w8(1, 0, 0);
    CHECK(econ.race_base(1, kResearch, 0) ==
          s.colonies.u8(1, kResearchPerScientist) + value - (s.colonies.u8(0, kResearchPerScientist) - 5));
    CHECK(econ.race_base(0, kResearch, 0) == value + 5);  // another colony came in between
    s.job_memory = JobMemory{};
    s.colonies.w8(0, kResearchPerScientist, s.colonies.u8(0, kResearchPerScientist) - 5);
    CHECK(econ.race_base(0, kResearch, 0) == value);
}

namespace {
// Colony 0 of the basic case with `pops` colonists of race 0, its planet of size 4, no leader and no building.
EconomyState rules_page_colony(int pops) {
    EconomyState s = make_state(economy_cases::all().front());
    for (int b = 0; b < 49; ++b) {
        s.colonies.w8(0, 0x136 + b, 0);
    }
    s.colonies.w8(0, 0x0A, pops);
    for (int k = 0; k < pops; ++k) {
        s.colonies.w32(0, 0x0C + 4 * k, 0);
    }
    s.planets.w8(s.colonies.i16(0, 2), 5, 4);
    s.colonies.w16(0, 0x130, 0);
    s.colonies.w16(0, 0x132, 0);
    s.colonies.w8(0, 0x134, 0);
    s.colonies.w8(0, 0x135, 0);
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(0, 0x115 + 2 * k, 0xFFFF);
    }
    return s;
}
}  // namespace

// What the rules pages of the website say (#2329).
TEST_CASE("rules pages: turns until a conquered colonist is a citizen", "[economy]") {
    constexpr std::uint32_t kConquered = 0x400 | 1;  // race 1, not yet a citizen
    const EconomyRules rules = classic_economy_rules();
    const auto turns = [&rules](int government, int pick, bool building) {
        EconomyState s = rules_page_colony(4);
        const int owner = s.colonies.i8(0, 0);
        s.players.w8(owner, 0x89F, government);
        if (pick != 0) {
            s.players.w8(owner, pick, 1);
        }
        s.colonies.w8(0, 0x136 + 1, building ? 1 : 0);
        s.colonies.w32(0, 0x0C, kConquered);
        s.colonies.w8(0, 0x12E, 0);
        s.colonies.w8(0, 0x12F, 3);
        Economy econ(s, rules);
        for (int turn = 1; turn <= 60; ++turn) {
            econ.apply_colony_changes(0, false);
            if ((s.colonies.u32(0, 0x0C) & 0x400) == 0) {
                return turn;
            }
        }
        return 0;
    };
    constexpr int kCharm = 0x8B3, kDisliked = 0x8B2;
    const std::array<int, 8> plain{8, 4, 8, 4, 4, 2, 20, 15};
    const std::array<int, 8> fast{4, 2, 4, 2, 2, 1, 10, 8};
    const std::array<int, 8> slow{16, 8, 16, 8, 8, 4, 40, 30};
    for (int gov = 0; gov < 8; ++gov) {
        CAPTURE(gov);
        const auto g = static_cast<std::size_t>(gov);
        CHECK(turns(gov, 0, false) == plain[g]);
        CHECK(turns(gov, kCharm, false) == fast[g]);
        CHECK(turns(gov, kDisliked, false) == slow[g]);
        CHECK(turns(gov, 0, true) == 2);
        CHECK(turns(gov, kCharm, true) == 1);
        CHECK(turns(gov, kDisliked, true) == 4);
    }
}

TEST_CASE("rules pages: a warlord race keeps twice as many troops", "[economy]") {
    const EconomyRules rules = classic_economy_rules();
    for (const bool warlord : {false, true}) {
        CAPTURE(warlord);
        EconomyState s = rules_page_colony(12);
        s.players.w8(s.colonies.i8(0, 0), 0x8BD, warlord ? 1 : 0);
        s.colonies.w8(0, 0x136 + 22, 1);
        s.colonies.w8(0, 0x136 + 2, 1);
        Economy econ(s, rules);
        for (int turn = 0; turn < 80; ++turn) {
            econ.apply_colony_changes(0, false);
        }
        CHECK(s.colonies.i16(0, 0x130) == (warlord ? 12 : 6));
        CHECK(s.colonies.i16(0, 0x132) == (warlord ? 6 : 3));
    }
}

TEST_CASE("rules pages: what raises the money of the colonists and of gold and gems", "[economy]") {
    constexpr int kGems = 5, kTechnology = 0x117 + 0x4B, kAndroid = 8;
    const EconomyRules rules = classic_economy_rules();
    const auto money = [&rules](int government, int building, bool technology) {
        EconomyState s = rules_page_colony(8);
        const int owner = s.colonies.i8(0, 0);
        s.players.w8(owner, 0x28, 100);
        s.players.w8(owner, 0x89F, government);
        s.players.w8(owner, kTechnology, technology ? 3 : 0);
        s.planets.w8(s.colonies.i16(0, 2), 0x0F, kGems);
        if (building != 0) {
            s.colonies.w8(0, 0x136 + building, 1);
        }
        s.colonies.w32(0, 0x0C, kAndroid);
        s.colonies.w32(0, 0x10, kAndroid + 1);  // a native
        return Economy(s, rules).money_breakdown(0);
    };
    const auto base = money(2, 0, false);
    CHECK(base.tax == 6);  // six of the eight pay: androids and natives do not
    CHECK(base.special == 10);
    CHECK(base.government == 0);
    CHECK(money(4, 0, false).government == 8);   // +50 % of 16
    CHECK(money(5, 0, false).government == 12);  // +75 %
    CHECK(money(2, 29, false).building29 == 16);
    CHECK(money(2, 39, false).building39 == 8);
    CHECK(money(2, 0, true).tech == 8);
}
