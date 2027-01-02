// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What buildings, technologies, governments, people and planets give a colony stands in tables (#2943): the shipped
// ones are the numbers of 1.31, each of them is used, and everybody who tells or plans with one reads the same. No game
// data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/building_rules.hpp"
#include "openmoo2/sim/colony_breakdown.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/planet_prospects.hpp"
#include "openmoo2/sim/rule_limits.hpp"
#include "openmoo2/sim/ship_design.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

constexpr int kMorale = 0x07, kPollution = 0x08, kPeople = 0x0A, kWords = 0x0C, kFood = 0xE7, kIndustry = 0xE9,
              kResearch = 0xEB, kMoney = 0xED, kFoodEaten = 0xEF, kUpkeep = 0xF2, kReplicated = 0x114, kQueue = 0x115,
              kBuildings = 0x136;
constexpr int kControl = 0x28, kTech = 0x117, kGovernment = 0x89F, kEatsNothing = 0x8B1, kTrader = 0x8B7;
constexpr int kPlanetFood = 0x0B, kMinerals = 0x0A, kSpecial = 0x0F, kClimate = 8;

const RuleFile& shipped_file() {
    static const RuleFile file = [] {
        auto read = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                           content::kClassicRuleSet);
        REQUIRE(read.has_value());
        return std::move(*read);
    }();
    return file;
}

std::uint32_t person(int race, int job) {
    return static_cast<std::uint32_t>(race) | (static_cast<std::uint32_t>(job) << 7) | 0x200U;
}

// A colony of empire 0, a person whose people eat nothing, under the third government, where morale is not changed by
// anything of its own: planet size 2, normal gravity, climate 9 with 3 food, minerals 2. `people`: their words.
struct Colony {
    explicit Colony(const EconomyRules& r,
                    const std::vector<std::uint32_t>& people = {person(0, 0), person(0, 1), person(0, 2)})
        : rules(r) {
        init_base(state);
        state.num_players = 2;
        state.num_colonies = 1;
        for (const int empire : {0, 1}) {
            state.players.w8(empire, kControl, 100);
            state.players.w8(empire, kGovernment, 2);
            state.players.w8(empire, kEatsNothing, 1);
            state.players.w16(empire, 0x29, 0xFFFF);  // no capital
        }
        state.colonies.w8(0, 0, 0);
        state.colonies.w16(0, 2, 0);
        state.colonies.w16(0, kQueue, 7);  // something to build: no trade goods
        state.planets.w8(0, 5, 2);
        state.planets.w8(0, 6, 1);
        state.planets.w8(0, kClimate, 9);
        state.planets.w8(0, kMinerals, 2);
        state.planets.w8(0, kPlanetFood, 3);
        state.colonies.w8(0, kPeople, static_cast<std::uint32_t>(people.size()));
        for (std::size_t k = 0; k < people.size(); ++k) {
            state.colonies.w32(0, kWords + 4 * static_cast<int>(k), people[k]);
        }
        rules.government_morale.fill(0);
        rules.barracks_morale.fill(0);
        rules.no_capital_morale.fill(0);
        rules.pollution_tolerance.fill(1000);
    }
    void build(int building) { state.colonies.w8(0, kBuildings + building, 1); }
    void research(int tech) { state.players.w8(0, kTech + tech, 3); }
    void govern(int government) { state.players.w8(0, kGovernment, government); }
    // The field of the colony after its calculation; the boxes of the screen must say the same.
    [[nodiscard]] int field(int at) {
        Economy economy(state, rules);
        economy.colony_pass(0);
        CHECK(economy.morale_breakdown(0).counted() == state.colonies.i8(0, kMorale));
        CHECK(economy.money_breakdown(0).total() == state.colonies.i16(0, kMoney));
        for (const auto& [job, place] : {std::pair{0, kFood}, {1, kIndustry}, {2, kResearch}}) {
            CHECK(economy.job_breakdown(0, job).total == state.colonies.i16(0, place));
        }
        return at == kMorale ? state.colonies.i8(0, at) : state.colonies.i16(0, at);
    }
    EconomyRules rules;
    EconomyState state;
};

// The rows of the buildings: each number alone at a building and what it changes.
struct Row {
    std::string_view name;
    BuildingRow EconomyRules::* row;
    std::map<int, int> shipped;  // building -> number of 1.31
    int value;                   // tried at every building
    int field;
    int more;  // what the field gains by it
};
const std::vector<Row>& rows() {
    static const std::vector<Row> all{
        {"farmer_food", &EconomyRules::building_farmer_food, {{4, 2}, {46, 4}}, 4, kFood, 2},
        {"worker_industry",
         &EconomyRules::building_worker_industry,
         {{4, 1}, {7, 1}, {12, 3}, {36, 2}},
         3,
         kIndustry,
         3},
        {"scientist_research",
         &EconomyRules::building_scientist_research,
         {{4, 1}, {19, 3}, {30, 2}, {35, 1}},
         5,
         kResearch,
         5},
        {"food", &EconomyRules::building_food, {{21, 2}, {43, 4}}, 7, kFood, 7},
        {"industry", &EconomyRules::building_industry, {{7, 5}, {12, 15}, {36, 10}}, 9, kIndustry, 9},
        {"industry_per_person", &EconomyRules::building_industry_per_person, {{33, 1}}, 2, kIndustry, 6},
        {"research", &EconomyRules::building_research, {{6, 30}, {19, 15}, {30, 10}, {35, 5}}, 11, kResearch, 11},
        {"money_percent", &EconomyRules::building_money_percent, {{29, 100}, {39, 50}}, 200, kMoney, 6},
        {"morale", &EconomyRules::building_morale, {{20, 4}, {31, 6}}, -3, kMorale, -3},
    };
    return all;
}

void without_buildings(EconomyRules& rules) {
    for (const Row& r : rows()) {
        (rules.*r.row).fill(0);
    }
    rules.building_clean_percent.fill(0);
    rules.deep_mining_bonus.fill(0);
}

}  // namespace

TEST_CASE("colony values: the shipped tables hold the numbers of 1.31 (#2943)", "[economy][rules]") {
    const EconomyRules rules = classic_economy_rules();
    for (const Row& r : rows()) {
        for (int b = 0; b < static_cast<int>(kEconomyBuildingIds); ++b) {
            INFO(r.name << " of building " << b);
            CHECK((rules.*r.row)[static_cast<std::size_t>(b)] == (r.shipped.contains(b) ? r.shipped.at(b) : 0));
        }
    }
    BuildingRow clean{};
    clean[5] = 75;
    clean[13] = 100;
    clean[32] = 50;
    CHECK(rules.building_clean_percent == clean);
    CHECK(rules.replicator_industry == 2);
    CHECK(rules.replicator_money == 1);
    CHECK(rules.building_integration == 120);
    CHECK(rules.tech_barren_food == 2);
    CHECK(rules.tech_worker_industry == 1);
    CHECK(rules.tech_scientist_research == 1);
    CHECK(rules.tech_tolerance_percent == 100);
    CHECK(rules.tech_money_percent == 50);
    CHECK(rules.tech_low_government_morale == 2);
    CHECK(rules.tech_morale == 4);
    CHECK(rules.government_food == GovernmentRow{0, 0, 0, 0, 0, 0, 10, 20});
    CHECK(rules.government_industry == GovernmentRow{0, 0, 0, 0, 0, 0, 10, 20});
    CHECK(rules.government_research == GovernmentRow{-10, -5, 0, 0, 10, 15, 0, 0});
    CHECK(rules.government_money_percent == GovernmentRow{0, 0, 0, 0, 50, 75, 0, 0});
    CHECK(rules.scientist_research == 3);
    CHECK(rules.android_work == std::array<std::int32_t, 3>{6, 3, 3});
    CHECK(rules.native_food == 4);
    CHECK(rules.mixed_races_morale == -4);
    CHECK(rules.head_tax == 4);
    CHECK(rules.special_money == std::array<std::int32_t, 12>{0, 0, 0, 0, 5, 10});
    CHECK(rules.special_research == std::array<std::int32_t, 12>{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 5});
    CHECK(rules.pollution_loss_percent == 50);
    CHECK(rules.trade_goods_percent == std::array<std::int32_t, 2>{50, 100});
}

// 1.31 takes two thirds and one third, rounded up; the design screen and the ships with a fixed price ask one table.
TEST_CASE("colony values: a government makes of a price what 1.31 does, for every price (#2943)", "[economy][rules]") {
    const EconomyRules rules = classic_economy_rules();
    const auto of_1_31 = [](int government, std::int64_t v) {
        return government == 0 ? (2 * v + 2) / 3 : government == 1 ? (v + 2) / 3 : v;
    };
    int wrong = 0;
    for (std::int64_t price = -40000; price <= 70000; ++price) {
        for (int g = -1; g <= 9; ++g) {
            wrong += ship_price_under(rules.government_ship_price, g, price) == of_1_31(g, price) ? 0 : 1;
        }
    }
    CHECK(wrong == 0);
    // Another number counts for both of them.
    RuleFile file = shipped_file();
    file.tables.at("economy.government_ship_price").values[2] = 18;
    const auto economy = EconomyRules::from_rule_file(file);
    const auto design = DesignRules::from_rule_file(file);
    REQUIRE(economy.has_value());
    REQUIRE(design.has_value());
    Colony c(*economy);
    DesignState ships;
    ships.players = c.state.players;
    CHECK(Economy(c.state, c.rules).govt_cost_reduction(0, 100) == 150);
    CHECK(Economy(c.state, c.rules).item_cost(0, static_cast<std::int16_t>(0xFFF4)) == 750);  // a colony ship
    CHECK(ShipDesign(*design, ships).govt_discount(0, 101) == 152);                           // rounded up
}

TEST_CASE("colony values: each building gives what its number says, whichever it is (#2943)", "[economy][rules]") {
    EconomyRules none = classic_economy_rules();
    without_buildings(none);
    for (int b = 0; b < static_cast<int>(kEconomyBuildingIds); ++b) {
        for (const Row& r : rows()) {
            INFO(r.name << " of building " << b);
            Colony before(none);
            before.build(b);
            const int was = before.field(r.field);
            EconomyRules one = none;
            (one.*r.row)[static_cast<std::size_t>(b)] = r.value;
            Colony after(one);
            after.build(b);
            CHECK(after.field(r.field) == was + r.more);
            // The box names the building: the number is its own.
            const Economy economy(after.state, after.rules);
            CHECK(economy.building_parts(0, one.*r.row) == std::vector<std::pair<int, int>>{{b, r.value}});
            Colony without(one);  // not built: nothing
            CHECK(Economy(without.state, without.rules).buildings_give(0, one.*r.row) == 0);
        }
    }
}

TEST_CASE("colony values: buildings take pollution away one after the other (#2943)", "[economy][rules]") {
    EconomyRules rules = classic_economy_rules();
    without_buildings(rules);
    const auto polluted = [&rules](std::initializer_list<std::pair<int, int>> cleaners, int loss = 50,
                                   int percent = 100, bool technology = false) {
        Colony c(rules, std::vector<std::uint32_t>(10, person(0, 1)));
        c.rules.mineral_industry.fill(8);
        c.rules.pollution_tolerance.fill(6);
        c.rules.pollution_loss_percent = loss;
        c.rules.tech_tolerance_percent = percent;
        for (const auto& [building, takes] : cleaners) {
            c.rules.building_clean_percent[static_cast<std::size_t>(building)] = takes;
            c.build(building);
        }
        if (technology) {
            c.research(113);
        }
        const int left = c.field(kIndustry);
        const int lost = c.state.colonies.u16(0, kPollution);
        CHECK(left == 80 - lost);
        return lost;
    };
    CHECK(polluted({}) == 37);                  // (80 - 6) / 2
    CHECK(polluted({{32, 50}}) == 17);          // (40 - 6) / 2
    CHECK(polluted({{5, 75}}) == 7);            // (20 - 6) / 2
    CHECK(polluted({{5, 75}, {32, 50}}) == 2);  // (10 - 6) / 2
    CHECK(polluted({{13, 100}}) == 0);          // nothing left
    CHECK(polluted({{20, 10}}) == 33);          // any other building: 72
    CHECK(polluted({}, 100) == 74);             // all of it
    CHECK(polluted({}, 0) == 0);                // none of it
    CHECK(polluted({}, 50, 100, true) == 34);   // 12 absorbed
    CHECK(polluted({}, 50, 300, true) == 28);   // 24 absorbed
    CHECK(polluted({}, 50, 300, false) == 37);  // not without the technology
}

TEST_CASE("colony values: governments and technologies give what their numbers say (#2943)", "[economy][rules]") {
    EconomyRules rules = classic_economy_rules();
    without_buildings(rules);
    const std::vector<std::uint32_t> people{person(0, 0), person(0, 0), person(0, 1), person(0, 1),
                                            person(0, 2), person(0, 2), person(0, 2), person(0, 2)};
    // Two farmers with 3, two workers with 3, four scientists with 3, 8 BC of taxes.
    for (int g = 0; g < 8; ++g) {
        CAPTURE(g);
        const auto at = static_cast<std::size_t>(g);
        const auto given = [&](int field, GovernmentRow EconomyRules::* row, int value) {
            Colony c(rules, people);
            (c.rules.*row).fill(0);
            (c.rules.*row)[at] = value;
            c.govern(g);
            return c.field(field);
        };
        CHECK(given(kFood, &EconomyRules::government_food, 0) == 6);
        CHECK(given(kFood, &EconomyRules::government_food, 10) == 9);
        CHECK(given(kIndustry, &EconomyRules::government_industry, 20) == 12);
        CHECK(given(kIndustry, &EconomyRules::government_industry, -10) == 3);
        CHECK(given(kResearch, &EconomyRules::government_research, -20) == 0);
        CHECK(given(kResearch, &EconomyRules::government_research, 5) == 15);
        CHECK(given(kMoney, &EconomyRules::government_money_percent, 0) == 8);
        CHECK(given(kMoney, &EconomyRules::government_money_percent, 25) == 10);
        CHECK(given(kMoney, &EconomyRules::government_money_percent, -100) == 0);
    }
    struct Technology {
        int number;
        std::int32_t EconomyRules::* value;
        int shown;  // tried
        int field;
        int more;
    };
    for (const Technology& t : {Technology{108, &EconomyRules::tech_worker_industry, 4, kIndustry, 8},
                                Technology{84, &EconomyRules::tech_scientist_research, 2, kResearch, 8},
                                Technology{75, &EconomyRules::tech_money_percent, 75, kMoney, 6},
                                Technology{147, &EconomyRules::tech_low_government_morale, 7, kMorale, 7},
                                Technology{195, &EconomyRules::tech_morale, -5, kMorale, -5}}) {
        CAPTURE(t.number);
        Colony c(rules, people);
        const int was = c.field(t.field);
        c.rules.*t.value = t.shown;
        CHECK(c.field(t.field) == was);  // not without the technology
        c.research(t.number);
        CHECK(c.field(t.field) == was + t.more);
    }
    // Where nothing grows.
    Colony barren(rules, people);
    barren.state.planets.w8(0, kPlanetFood, 0);
    CHECK(barren.field(kFood) == 0);
    barren.research(29);
    CHECK(barren.field(kFood) == 2);
    barren.rules.tech_barren_food = 5;
    CHECK(barren.field(kFood) == 5);
    barren.rules.tech_barren_food = 0;
    barren.rules.building_farmer_food[4] = 9;
    barren.build(4);
    CHECK(barren.field(kFood) == 0);  // nothing grows, so nothing is added either
}

TEST_CASE("colony values: androids, natives, several races, specials and trade goods (#2943)", "[economy][rules]") {
    EconomyRules rules = classic_economy_rules();
    without_buildings(rules);
    constexpr int kAndroid = 8, kNative = 9;
    {
        Colony c(rules, {person(kAndroid, 0), person(kAndroid, 1), person(kAndroid, 2)});
        c.rules.android_work = {2, 5, 7};
        CHECK(c.field(kFood) == 4);      // 3 and 2 halves
        CHECK(c.field(kIndustry) == 8);  // 3 + 5
        CHECK(c.field(kResearch) == 10);
    }
    {
        Colony c(rules, {person(kNative, 0)});
        CHECK(c.field(kFood) == 5);
        c.rules.native_food = 8;
        CHECK(c.field(kFood) == 7);
    }
    {
        Colony c(rules, {person(0, 1), person(1, 1)});
        CHECK(c.field(kMorale) == -4);
        c.rules.mixed_races_morale = -9;
        CHECK(c.field(kMorale) == -9);
        c.build(1);
        CHECK(c.field(kMorale) == 0);
    }
    Colony c(rules);
    c.rules.scientist_research = 6;
    CHECK(c.field(kResearch) == 6);
    CHECK(c.field(kMoney) == 3);
    c.rules.head_tax = 10;  // 2.5 BC each
    CHECK(c.field(kMoney) == 8);
    c.rules.special_money[7] = 20;
    c.rules.special_research[7] = 4;
    c.state.planets.w8(0, kSpecial, 7);
    CHECK(c.field(kMoney) == 28);
    CHECK(c.field(kResearch) == 10);
    c.state.planets.w8(0, kSpecial, 200);  // a damaged record: no special
    CHECK(c.field(kMoney) == 8);
    c.state.planets.w8(0, kSpecial, 0);
    c.state.colonies.w16(0, kQueue, 0xFFFF);  // trade goods: 3 industry
    CHECK(c.field(kMoney) == 10);             // half, rounded up
    c.rules.trade_goods_percent = {70, 300};
    CHECK(c.field(kMoney) == 11);  // 2.1, rounded up
    c.state.players.w8(0, kTrader, 1);
    CHECK(c.field(kMoney) == 17);
}

TEST_CASE("colony values: building 16 takes its industry and its money from the table (#2943)", "[economy][rules]") {
    EconomyRules rules = classic_economy_rules();
    without_buildings(rules);
    rules.building_upkeep.fill(0);
    for (const auto& [industry, money, made] : {std::tuple{2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {5, 2, 4}, {20, 1, 1}}) {
        CAPTURE(industry, money);
        // Four workers who eat 4 food, and nothing grows; 32 industry.
        Colony c(rules, std::vector<std::uint32_t>(4, person(0, 1)));
        c.state.players.w8(0, kEatsNothing, 0);
        c.state.planets.w8(0, kPlanetFood, 0);
        c.rules.mineral_industry.fill(8);
        c.rules.maintenance_percent.fill(0);
        c.rules.replicator_industry = industry;
        c.rules.replicator_money = money;
        c.build(16);
        CHECK(c.field(kFood) == made);
        CHECK(c.state.colonies.u8(0, kReplicated) == made);
        CHECK(c.state.colonies.u8(0, kFoodEaten) == 4);
        CHECK(c.state.colonies.i16(0, kIndustry) == 32 - made * industry);
        CHECK(c.state.colonies.u8(0, kUpkeep) == made * money);
        CHECK(Economy(c.state, c.rules).job_breakdown(0, 1).replicated_industry == made * industry);
    }
}

TEST_CASE("colony values: building 1 assimilates at the speed of the table (#2943)", "[economy][rules]") {
    for (const auto& [rate, turns] : {std::pair{120, 2}, {240, 1}, {48, 5}}) {
        CAPTURE(rate);
        Colony c(classic_economy_rules(), {person(0, 1), person(1, 1) | 0x400U | (1U << 4), person(0, 1)});
        c.rules.building_integration = rate;
        c.build(1);
        c.state.colonies.w8(0, 0x12F, 3);
        Economy economy(c.state, c.rules);
        int turn = 0;
        while (turn < 50 && (c.state.colonies.u32(0, kWords + 4) & 0x400U) != 0) {
            economy.apply_colony_changes(0, false);
            ++turn;
        }
        CHECK(turn == turns);
    }
}

// The star system window, the question before a landing and the colony itself: one person more in each job.
TEST_CASE("colony values: what is foretold for a planet is what a colony there makes (#2943)", "[economy][rules]") {
    for (const bool other : {false, true}) {
        EconomyRules rules = classic_economy_rules();
        if (other) {
            rules.tech_barren_food = 7;
            rules.tech_worker_industry = 4;
            rules.tech_scientist_research = 6;
            rules.scientist_research = 9;
            rules.special_research = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
        }
        for (int special = 0; special < 12; ++special) {
            for (const int food : {0, 2}) {
                for (const bool known : {false, true}) {
                    CAPTURE(other, special, food, known);
                    Colony c(rules, {person(0, 0)});
                    c.state.planets.w8(0, kSpecial, special);
                    c.state.planets.w8(0, kPlanetFood, food);
                    for (const int tech : {29, 84, 108}) {
                        c.state.players.w8(0, kTech + tech, known ? 3 : 0);
                    }
                    Economy economy(c.state, c.rules);
                    economy.colony_pass(0);
                    const PlanetProspects box =
                        planet_prospects(c.rules, {.climate = 9,
                                                   .mineral = 2,
                                                   .food = static_cast<std::uint8_t>(food),
                                                   .special = static_cast<std::uint8_t>(special),
                                                   .food_anywhere = known,
                                                   .industry_plus_one = known,
                                                   .research_plus_one = known});
                    const ColonyOutlook question = colony_outlook(c.state, c.rules, 0, 0);
                    CHECK(box.food_x2 == economy.race_base(0, 0, 0));
                    CHECK(box.industry == economy.race_base(0, 1, 0));
                    CHECK(box.research == economy.race_base(0, 2, 0));
                    CHECK(question.food_half == box.food_x2);
                    CHECK(question.industry == box.industry);
                    CHECK(question.research == box.research);
                }
            }
        }
    }
}

// A small basis and a race without talent ask for less than 1, a mod's highest numbers for more than a byte holds.
TEST_CASE("colony values: a forecast has the ends that a colony has (#2943)", "[economy][rules][mods]") {
    for (const int basis : {0, 1, 3, 90, 100}) {
        for (const int trait : {-1, 0, 4, 30}) {
            for (const int more : {0, 20}) {
                CAPTURE(basis, trait, more);
                EconomyRules rules = classic_economy_rules();
                rules.stop_sums = true;
                rules.scientist_research = basis;
                rules.special_research[10] = more;
                rules.mineral_industry[2] = basis;
                rules.tech_worker_industry = more;
                rules.pollution_loss_percent = 0;
                Colony c(rules, {person(0, 1), person(0, 2)});
                c.state.planets.w8(0, kSpecial, 10);
                rules.tech_scientist_research = more;
                c.rules.tech_scientist_research = more;
                c.research(84);
                c.research(108);
                c.state.players.w8(0, 0x8A2, trait);
                c.state.players.w8(0, 0x8A3, trait);
                const int industry = c.field(kIndustry);  // of the one worker and the one scientist
                const int research = c.field(kResearch);
                CHECK(industry >= 1);
                CHECK(research >= 1);
                const PlanetProspects box = planet_prospects(c.rules, {.climate = 9,
                                                                       .mineral = 2,
                                                                       .food = 3,
                                                                       .special = 10,
                                                                       .industry_pick = static_cast<std::int8_t>(trait),
                                                                       .research_pick = static_cast<std::int8_t>(trait),
                                                                       .industry_plus_one = true,
                                                                       .research_plus_one = true});
                const ColonyOutlook question = colony_outlook(c.state, c.rules, 0, 0);
                CHECK(industry <= 127);
                CHECK(research <= 127);
                CHECK(box.industry == industry);
                CHECK(box.research == research);
                CHECK(question.industry == industry);
                CHECK(question.research == research);
            }
        }
    }
}

// Housing turns industry into growth: with a mod's highest numbers it must not become hunger.
TEST_CASE("colony values: housing with a mod's industry lets a colony grow, never starve (#2943)",
          "[economy][limits][mods]") {
    constexpr int kGrowth = 0xC8, kHousing = 0xFFFD;
    EconomyRules rules = classic_economy_rules();
    rules.stop_sums = true;
    rules.building_industry.fill(1000);
    Colony c(rules, {person(0, 1)});
    c.build(7);
    c.build(12);
    c.state.colonies.w16(0, kQueue, kHousing);
    Economy economy(c.state, c.rules);
    economy.colony_pass(0);
    economy.population_growth(0);
    CHECK(c.state.colonies.i16(0, kGrowth) == 30000);
    economy.apply_colony_changes(0, false);
    CHECK(c.state.colonies.u8(0, kPeople) > 1);
}

// Which buildings a colony can have: asked of the routine that finishes one.
TEST_CASE("colony values: a building that a colony never keeps is known as one (#2943)", "[economy][rules]") {
    constexpr int kGoesLater = 11, kNeverBuilt = 18;  // waits for its planet; the computer's list of items refuses it
    const EconomyRules rules = classic_economy_rules();
    CHECK_FALSE(stays_in_colony(0));
    CHECK_FALSE(stays_in_colony(49));
    for (int b = 1; b < 49; ++b) {
        CAPTURE(b);
        Colony c(rules);
        Economy economy(c.state, c.rules);
        economy.add_building(0, b);
        const bool stands = economy.has_building(0, b);
        CHECK(stays_in_colony(b) == (stands && b != kGoesLater && b != kNeverBuilt));
    }
    const AiRules ai_rules = classic_ai_rules();
    Colony c(rules);
    for (int tech = 1; tech < 212; ++tech) {
        c.research(tech);
    }
    Ai ai(c.state, c.rules, ai_rules);
    ai.economy().colony_pass(0);
    CHECK(ai.can_build(0, kNeverBuilt) == 0);
    CHECK(ai.can_build(0, 7) != 0);
}

// The computer players rate free planets and colonies with the same numbers.
TEST_CASE("colony values: the computer players see changed numbers (#2943)", "[ai][rules]") {
    const AiRules ai_rules = classic_ai_rules();
    const auto worths = [&ai_rules](const std::function<void(EconomyRules&)>& change, int special, int kind) {
        EconomyRules rules = classic_economy_rules();
        change(rules);
        Colony c(rules, std::vector<std::uint32_t>(3, person(kind, 1)));
        c.state.difficulty = 1;
        c.state.players.w8(0, kEatsNothing, 0);  // else food is worth nothing
        c.state.planets.w8(0, 4, 3);
        c.state.planets.w8(0, kSpecial, special);
        c.state.planets.w8(0, kPlanetFood, 0);
        for (const int tech : {29, 84}) {
            c.research(tech);
        }
        Ai ai(c.state, c.rules, ai_rules);
        ai.economy().colony_pass(0);
        ai.data().colony[0] = static_cast<std::uint8_t>(kind);
        return std::pair{ai.colony_worth(0, 1), ai.free_planet_worth(0, 0)};
    };
    const auto same = [](EconomyRules&) {};
    const auto shipped = worths(same, 4, 0);
    CHECK(shipped.first > 0);
    CHECK(shipped.second > 0);
    const auto gold = worths([](EconomyRules& r) { r.special_money[4] = 50; }, 4, 0);
    CHECK(gold.first > shipped.first);
    CHECK(gold.second > shipped.second);
    const auto finds = worths([](EconomyRules& r) { r.special_research[10] = 20; }, 10, 0);
    CHECK(finds.second > worths(same, 10, 0).second);
    CHECK(finds.first > worths(same, 10, 0).first);
    const auto barren = worths([](EconomyRules& r) { r.tech_barren_food = 20; }, 4, 0);
    CHECK(barren.second > shipped.second);
    CHECK(worths([](EconomyRules& r) { r.tech_scientist_research = 20; }, 4, 0).first > shipped.first);
    CHECK(worths([](EconomyRules& r) { r.android_work = {20, 20, 20}; }, 4, 8).first > worths(same, 4, 8).first);
    CHECK(worths([](EconomyRules& r) { r.native_food = 20; }, 4, 9).first >= worths(same, 4, 9).first);
}

// Everything at its highest in a full colony: fields of one and two bytes stop at their ends, nothing turns round.
TEST_CASE("colony values: a mod's highest numbers stop at the ends of the colony's fields (#2943)",
          "[economy][limits][mods]") {
    RuleFile file = shipped_file();
    RuleLimits limits;
    {
        const RuleLimitsNote note(limits);
        REQUIRE(EconomyRules::from_rule_file(file).has_value());
    }
    for (const bool highest : {true, false}) {
        CAPTURE(highest);
        for (const auto& [name, limit] : limits) {
            if (name.starts_with("economy.") && !name.ends_with("integration_rate")) {
                std::ranges::fill(file.tables.at(name).values, highest ? limit.highest : limit.lowest);
            }
        }
        if (!highest) {
            file.tables.at("economy.building_replicator").values[0] = 1;
        }
        auto rules = EconomyRules::from_rule_file(file);
        REQUIRE(rules.has_value());
        rules->stop_sums = true;
        for (const int race : {0, 8}) {
            for (int kind = 0; kind < 8 * 4; ++kind) {
                const int g = kind / 4;
                const int only = kind % 4;  // all in this job; 3: in each of them
                CAPTURE(race, g, only);
                std::vector<std::uint32_t> people;
                for (int k = 0; k < 42; ++k) {
                    people.push_back(person(race, only < 3 ? only : k % 3));
                }
                Colony c(*rules, people);
                c.rules.government_morale = rules->government_morale;
                c.govern(g);
                c.state.colonies.w16(0, kQueue, 0xFFFF);
                for (int b = 0; b < 49; ++b) {
                    c.build(b);
                }
                for (const int tech : {29, 75, 84, 108, 113, 147, 195}) {
                    c.research(tech);
                }
                Economy economy(c.state, c.rules);
                economy.all_colony_calculations();
                // The boxes of the screen end where the colony does.
                CHECK(economy.money_breakdown(0).counted() == c.state.colonies.i16(0, kMoney));
                for (const auto& [job, place] : {std::pair{0, kFood}, {1, kIndustry}, {2, kResearch}}) {
                    CAPTURE(job);
                    CHECK(economy.job_breakdown(0, job).total == c.state.colonies.i16(0, place));
                }
                for (const int field : {kFood, kIndustry, kResearch, kMoney, kPollution}) {
                    CAPTURE(field);
                    CHECK(c.state.colonies.i16(0, field) >= 0);
                }
                for (const int sum : {0xA8, 0xAA, 0xAC, 0xAE}) {  // food, industry, research, money of the empire
                    CAPTURE(sum);
                    CHECK(c.state.players.i16(0, sum) >= 0);
                }
                for (const int base : {0xDD, 0xDE, 0xDF}) {  // of one farmer, worker, scientist
                    CHECK(c.state.colonies.u8(0, base) <= 100);
                }
                for (int job = 0; job < 3; ++job) {
                    CHECK(economy.race_base(0, job, race) >= 0);
                    CHECK(economy.race_base(0, job, race) <= 127);
                }
            }
        }
    }
}

// The people alone pass 16 bits, and no building hides it by filling the field again.
TEST_CASE("colony values: the box of a job ends where its field does when people alone pass it (#2943)",
          "[economy][limits][mods]") {
    for (int job = 0; job < 3; ++job) {
        CAPTURE(job);
        EconomyRules rules = classic_economy_rules();
        without_buildings(rules);
        rules.stop_sums = true;
        rules.mineral_industry.fill(100);
        rules.tech_barren_food = 20;
        rules.building_farmer_food.fill(20);
        rules.scientist_research = 100;
        rules.government_food.fill(100);
        rules.government_industry.fill(100);
        rules.government_research.fill(100);
        rules.tech_morale = 50;
        rules.building_morale.fill(50);
        rules.pollution_loss_percent = 0;
        Colony c(rules, std::vector<std::uint32_t>(42, person(0, job)));
        for (int b = 3; b < 15; ++b) {
            c.build(b);
        }
        c.research(195);
        // 42 people with 100, 20 times as much by government and morale: more than 50,000, of food half of it.
        const int made = c.field(job == 0 ? kFood : job == 1 ? kIndustry : kResearch);  // compares the boxes, too
        CHECK(made == (job == 0 ? 25935 : 32767));
    }
}

// Morale below -100 percent, a government that takes money, and a race that pays less than the head tax: a colony gives
// nothing then, it never pays, and the parts of its box still add up (#3031).
TEST_CASE("colony values: a mod's numbers never make a colony pay for its people (#3031)", "[economy][limits][mods]") {
    constexpr int kNetNegated = 0xF9, kTaxPick = 0x8A4, kGold = 4;
    for (const int tax : {0, 1, 4, 100}) {
        for (const int trait : {-1, 0}) {
            for (const int morale : {-50, 0, 20}) {
                for (const int government : {-100, 0, 50}) {
                    CAPTURE(tax, trait, morale, government);
                    EconomyRules rules = classic_economy_rules();
                    without_buildings(rules);
                    rules.stop_sums = true;
                    rules.head_tax = tax;
                    rules.building_morale.fill(morale);
                    rules.building_money_percent[39] = 50;
                    rules.government_money_percent.fill(government);
                    Colony c(rules, std::vector<std::uint32_t>(42, person(0, 2)));
                    c.state.players.w8(0, kTaxPick, trait);
                    c.state.planets.w8(0, kSpecial, kGold);
                    for (const int b : {3, 8, 39}) {
                        c.build(b);
                    }
                    const int money = c.field(kMoney);  // compares the box, too
                    CHECK(money >= 0);
                    CHECK(c.state.colonies.i16(0, kNetNegated) == c.state.colonies.u8(0, kUpkeep) - money);
                    const MoneyBreakdown box = Economy(c.state, c.rules).money_breakdown(0);
                    CHECK(box.tax >= 0);
                    CHECK(box.buildings >= 0);
                    CHECK((morale > 0 ? box.morale >= 0 : box.morale <= 0));
                }
            }
        }
    }
}

// Research treaties can cost an empire more than 16 bits hold: a debt must not turn into an income.
TEST_CASE("colony values: an empire's loss by treaties stays a loss (#3031)", "[economy][limits][mods]") {
    constexpr int kResearchTreaty = 0x637, kItsValue = 0x5C6, kGross = 0xAE;
    EconomyRules rules = classic_economy_rules();
    for (const bool stop : {false, true}) {
        CAPTURE(stop);
        rules.stop_sums = stop;
        Colony c(rules);
        for (const int other : {0, 1}) {
            c.state.players.w8(0, kResearchTreaty + other, 1);
            c.state.players.w16(0, kItsValue + 2 * other, 0x8300);  // -32000 each
        }
        Economy(c.state, c.rules).all_colony_calculations();
        CHECK((c.state.players.i16(0, kGross) < 0) == stop);  // without a mod's numbers as the original cuts it
    }
}

// The highest pollution, with a mine that adds to what the workers make: the field is read with a sign.
TEST_CASE("colony values: pollution stays in its field and is taken off as it stands there (#3031)",
          "[economy][limits][mods]") {
    EconomyRules rules = classic_economy_rules();
    without_buildings(rules);
    rules.stop_sums = true;
    rules.mineral_industry.fill(100);
    rules.deep_mining_bonus.fill(1000);
    rules.government_industry.fill(100);
    rules.building_morale.fill(50);
    rules.pollution_loss_percent = 100;
    Colony c(rules, std::vector<std::uint32_t>(42, person(0, 1)));
    c.rules.pollution_tolerance.fill(0);
    for (const int b : {3, 6, 8, 34}) {
        c.build(b);
    }
    CHECK(c.field(kIndustry) == 1000);  // compares the box, too
    CHECK(c.state.colonies.i16(0, kPollution) == 32767);
}

// The largest game: 250 colonies of one empire with the highest numbers, in the original's tables and in longer ones.
TEST_CASE("colony values: the sums of the largest empire stay sums with a mod's numbers (#2943)",
          "[economy][limits][mods]") {
    for (const bool longer : {false, true}) {
        CAPTURE(longer);
        EconomyRules rules = classic_economy_rules();
        rules.stop_sums = true;
        rules.building_upkeep.fill(0);
        rules.building_food.fill(1000);
        rules.building_industry.fill(1000);
        rules.building_research.fill(1000);
        rules.building_money_percent.fill(1000);
        rules.head_tax = 100;
        Colony one(rules);
        EconomyState& s = one.state;
        if (longer) {
            s.ships = RecordTable(kShipRecord, kMostShipSlots);
            for (int i = 0; i < kMostShipSlots; ++i) {
                s.ships.w8(i, 0x63, 0xFF);
                s.ships.w8(i, 0x64, 5);
            }
        }
        constexpr int kColonies = 250, kHungry = 249;
        s.num_colonies = kColonies;
        s.players.w8(0, kEatsNothing, 0);
        s.players.w16(0, 0x36, 1000);  // freighters
        for (int c = 0; c < kColonies; ++c) {
            for (int o = 0; o < kColonyRecord; ++o) {
                s.colonies.w8(c, o, s.colonies.u8(0, o));
            }
            for (int b = 0; b < 49; ++b) {
                s.colonies.w8(c, kBuildings + b, b == 16 || c == kHungry ? 0 : 1);
            }
        }
        for (int k = 0; k < 3; ++k) {
            s.colonies.w32(kHungry, kWords + 4 * k, person(0, 1));
        }
        Economy(s, one.rules).all_colony_calculations();
        CHECK(s.players.i16(0, 0xA8) == 32767);
        CHECK(s.players.i16(0, 0xAA) == 32767);
        CHECK(s.players.i16(0, 0xAC) == 32767);
        CHECK(s.players.i16(0, 0xAE) == 32767);
        CHECK(s.players.i16(0, 0xB0) == 32767);     // the food that is left
        CHECK(s.colonies.i16(kHungry, 0xF3) == 3);  // and who has none gets it
        CHECK(s.players.i16(0, 0xB2) > 0);
    }
}

// A table that is missing, of another shape or outside its limits is refused with its name, whatever else is fine.
TEST_CASE("colony values: a damaged table is refused by its name (#2943)", "[economy][rules]") {
    RuleLimits limits;
    {
        const RuleLimitsNote note(limits);
        REQUIRE(EconomyRules::from_rule_file(shipped_file()).has_value());
    }
    int tables = 0;
    for (const auto& [name, limit] : limits) {
        const bool ours = name.starts_with("economy.building_") || name.starts_with("economy.tech_") ||
                          name.starts_with("economy.government_") || name.starts_with("economy.special_") ||
                          name == "economy.scientist_research" || name == "economy.android_work" ||
                          name == "economy.native_food" || name == "economy.mixed_races_morale" ||
                          name == "economy.head_tax" || name == "economy.pollution_loss_percent" ||
                          name == "economy.trade_goods_percent";
        if (!ours) {
            continue;
        }
        ++tables;
        CAPTURE(name);
        const auto refused = [&name](const std::function<void(RuleFile&)>& damage) {
            RuleFile file = shipped_file();
            damage(file);
            const auto read = EconomyRules::from_rule_file(file);
            return !read && read.error().find("'" + name) != std::string::npos;
        };
        CHECK(refused([&](RuleFile& f) { f.tables.erase(f.tables.find(name)); }));
        CHECK(refused([&](RuleFile& f) {
            RuleTable& t = f.tables.at(name);
            t.cols += 1;
            t.values.resize(std::size_t{t.rows} * t.cols);
        }));
        const std::size_t last = shipped_file().tables.at(name).values.size() - 1;
        for (const std::size_t place : {std::size_t{0}, last}) {
            CHECK(refused([&](RuleFile& f) { f.tables.at(name).values[place] = limit.highest + 1; }));
            CHECK(refused([&](RuleFile& f) { f.tables.at(name).values[place] = limit.lowest - 1; }));
        }
    }
    CHECK(tables == 36);  // with the cost and the upkeep of a building and the morale of a government
    RuleFile file = shipped_file();
    file.tables.at("economy.building_replicator").values[0] = 0;  // it divides
    const auto read = EconomyRules::from_rule_file(file);
    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().find("'economy.building_replicator.0': 0 is outside 1..100") != std::string::npos);
}
