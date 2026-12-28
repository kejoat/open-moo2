// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Numbers of mods that the program cannot keep (#1984, #1985, #1987, #1988, #1989): a mod's check and a new game refuse
// them, a game that has them already goes on with the nearest one that works.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "mod_support.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/mods/order.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/endgame.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/leaders_screen_view.hpp"
#include "openmoo2/sim/picks_again.hpp"
#include "openmoo2/sim/rule_limits.hpp"
#include "openmoo2/sim/ship_design.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

struct Number {
    std::string_view table;
    std::uint32_t row, col;
    std::int32_t value;
};

// The shipped tables with these numbers.
RuleFile with(std::initializer_list<Number> numbers) {
    RuleFile file = *test::shipped_rules().numbers;
    for (const Number& n : numbers) {
        RuleTable& t = file.tables.find(n.table)->second;
        t.values[(std::size_t{n.row} * t.cols) + n.col] = n.value;
    }
    return file;
}
// Why a mod's check and a new game refuse them; "" = they do not.
std::string refused(std::initializer_list<Number> numbers) {
    const auto read = content::game_rules_of(with(numbers));
    return read ? std::string{} : read.error();
}
// The rules a game goes on with that has them already.
content::GameRules kept(std::initializer_list<Number> numbers) {
    const KeptNumbers running;
    auto read = content::game_rules_of(with(numbers));
    INFO((read ? std::string{} : read.error()));
    REQUIRE(read.has_value());
    return std::move(*read);
}
bool says(const std::string& text, std::string_view part) {
    INFO(text);
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("mod limits: a price or size of a design stays inside 16 bits (#1984)", "[mods][rules]") {
    CHECK(says(refused({{"design.hull", 5, 0, 40000}}), "'design.hull.5.0': 40000 is outside 0..32767"));
    CHECK(says(refused({{"design.hull", 5, 0, 20001}}), "'design.hull.5.0': 20001 is outside 0..20000"));
    CHECK(says(refused({{"design.hull", 5, 1, 32768}}), "'design.hull.5.1': 32768 is outside 0..32767"));
    CHECK(says(refused({{"design.weapon", 5, 3, 65536}}), "outside 0..32767"));
    CHECK(refused({{"design.hull", 5, 0, 20000}, {"design.hull", 5, 1, 32767}}).empty());
    CHECK(test::shipped_limits().at("design.hull").highest == 32767);
    const content::GameRules old = kept({{"design.hull", 5, 0, 40000}, {"design.hull", 5, 1, 40000}});
    CHECK(old.design.hull[5][0] == 20000);
    CHECK(old.design.hull[5][1] == 32767);
}

TEST_CASE("mod limits: with numbers of its own a sum of a design stops at 32767 (#1984)", "[mods][rules]") {
    for (const bool stop : {false, true}) {
        CAPTURE(stop);
        DesignRules rules = kept({{"design.hull", 5, 0, 20000}, {"design.armour", 1, 2, 200}}).design;
        rules.stop_sums = stop;
        DesignState state;
        state.players = RecordTable(kDesignPlayerRecord, 4);
        state.ships = RecordTable(kDesignShipRecord, 1);
        RecordTable design(kDesignRecord, 1);
        design.w8(0, 0x10, 5);  // the hull
        design.w8(0, 0x16, 1);  // the armour, twice the price of the hull
        ShipDesign routines(rules, state);
        const std::int64_t cost = routines.cost_of_design(0, design);
        CHECK((stop ? cost == 32767 : cost < 0));  // without it the original's 16 bits
    }
}

TEST_CASE("mod limits: a technology has a number from 0 to 211 (#1988)", "[mods][rules]") {
    struct Place {
        std::string_view table;
        std::uint32_t row, col;
    };
    for (const Place p : {Place{"design.weapon", 5, 0},         Place{"design.special", 3, 0},
                          Place{"design.shield", 1, 0},         Place{"design.computer", 1, 0},
                          Place{"design.drive", 1, 0},          Place{"design.armour", 1, 0},
                          Place{"design.fuel", 1, 0},           Place{"ai.building_tech", 0, 1},
                          Place{"ai.queue_tech", 0, 1},         Place{"espionage.tech_bonus", 0, 0},
                          Place{"movement.drive", 2, 0},        Place{"movement.fuel_cell", 2, 0},
                          Place{"combat.shield_tech", 0, 1},    Place{"combat.drive_tech", 0, 1},
                          Place{"combat.computer_tech", 0, 1},  Place{"leaders.gov_gift_tech", 0, 1},
                          Place{"newgame.advanced_tech", 0, 0}, Place{"ground.armour", 1, 0},
                          Place{"ground.rifle", 1, 0},          Place{"ground.shield", 1, 0}}) {
        CAPTURE(p.table, p.row, p.col);
        const std::string why = refused({{p.table, p.row, p.col, 212}});
        CHECK(says(why, p.table));
        CHECK(says(why, "212 is outside 0..211"));
        CHECK(refused({{p.table, p.row, p.col, 211}}).empty());
        (void)kept({{p.table, p.row, p.col, 250}});
    }
    CHECK(kept({{"design.weapon", 5, 0, 250}}).design.weapon[5][0] == 125);
    CHECK(test::shipped_rules().research.app_field[125] == -1);  // no research gives it
}

TEST_CASE("mod limits: as many leaders as the screen has places (#1985)", "[mods][rules]") {
    CHECK(test::shipped_limits().at("leaders.max_per_kind").highest == kLeaderPanels);
    CHECK(test::shipped_limits().at("leaders.max_total").highest == 2 * kLeaderPanels);
    CHECK(says(refused({{"leaders.max_per_kind", 0, 0, 6}}), "6 is outside 1..4"));
    CHECK(says(refused({{"leaders.max_total", 0, 0, 9}}), "9 is outside 1..8"));
    const content::GameRules old = kept({{"leaders.max_per_kind", 0, 0, 6}, {"leaders.max_total", 0, 0, 20}});
    CHECK(old.leaders.max_per_kind == 4);
    CHECK(old.leaders.max_total == 8);
    CHECK(old.leaders.limited_per_kind);
    CHECK_FALSE(test::shipped_rules().leaders.limited_per_kind);
}

TEST_CASE("mod limits: every research branch stands once (#1989)", "[mods][rules]") {
    const auto shipped = test::shipped_rules().research.column_order;
    CHECK(says(refused({{"research.column_order", 0, 0, shipped[1]}}), "'research.column_order.1'"));
    CHECK(refused({{"research.column_order", 0, 0, shipped[1]}, {"research.column_order", 0, 1, shipped[0]}}).empty());
    auto order = kept({{"research.column_order", 0, 0, shipped[1]}}).research.column_order;
    CHECK(order[0] == shipped[1]);
    CHECK(order[1] == shipped[0]);  // the branch that was missing
    std::ranges::sort(order);
    CHECK(order == std::array<std::int32_t, 8>{1, 2, 3, 4, 5, 6, 7, 8});
}

TEST_CASE("mod limits: the score knows a pick by what newgame.pick_remap gives (#1987)", "[mods][rules]") {
    const content::GameRules changed = kept({{"newgame.pick_remap", 0, 6, 80}});
    CHECK(changed.endgame.pick_codes[0][2] == 80);
    CHECK(changed.endgame.pick_codes[0][1] == 50);
    const RuleTable& file = *test::shipped_rules().numbers->find("endgame.pick_codes");
    for (std::uint32_t r = 0; r < 9; ++r) {
        for (std::uint32_t c = 0; c < 3; ++c) {
            CHECK(test::shipped_rules().endgame.pick_codes[r][c] == file.at(r, c));
        }
    }
}

TEST_CASE("mod limits: the check of a mod tells what a number does not change (#1987)", "[mods][rules]") {
    const auto warnings = [](const std::string& numbers) {
        const auto read = test::read_mod(test::mod_files("test.picks", numbers));
        CHECK(read.mod);
        std::string all;
        for (const auto& p : read.problems) {
            all += p.sentence(Language::english) + "\n";
        }
        return std::pair{read.problems.size(), all};
    };
    CHECK(says(warnings(R"("newgame.pick_remap.6": 80)").second, "race.stat_amount.0.3"));
    CHECK(says(warnings(R"("race.stat_amount.0.3": 80)").second, "newgame.pick_remap.6"));
    CHECK(warnings(R"("newgame.pick_remap.6": 80, "race.stat_amount.0.3": 80)").first == 0);
    // Food in halves: the description's number is five times the other one.
    CHECK(says(warnings(R"("newgame.pick_remap.8": 3)").second, "5 x newgame.pick_remap"));
    CHECK(warnings(R"("newgame.pick_remap.8": 3, "race.stat_amount.1.2": 15)").first == 0);
    CHECK(says(warnings(R"("endgame.pick_codes.0.2": 80)").second, "changes nothing"));
    CHECK(says(warnings(R"("endgame.pick_budget": 12)").second, "changes only the score"));
}

namespace {

struct Place {
    std::string_view table;
    std::uint32_t row, col;
};

// What a design with one of every part comes to; `ship` says nothing about prices a mod has not touched.
std::array<std::int64_t, 6> metrics(const DesignRules& rules) {
    DesignState state;
    state.players = RecordTable(kDesignPlayerRecord, 4);
    state.ships = RecordTable(kDesignShipRecord, 1);
    state.players.w8(0, 0x89F, 5);  // a government without a discount
    state.players.w8(0, 0x170, 3);  // the technology that adds hull space
    RecordTable design(kDesignRecord, 1);
    design.w8(0, 0x10, 5);          // hull
    design.w8(0, 0x12, 1);          // shield
    design.w8(0, 0x13, 1);          // drive
    design.w8(0, 0x15, 1);          // computer
    design.w8(0, 0x16, 1);          // armour
    design.w8(0, 0x17, 1 << 3);     // special 3
    design.w16(0, 0x1C, 5);         // weapon 5 ...
    design.w8(0, 0x1C + 2, 3);      // ... three of it
    design.w16(0, 0x1C + 5, 0x1A);  // with one special modifier and two others
    ShipDesign routines(rules, state);
    RecordTable t;
    const std::int64_t cost = routines.cost_of_design(0, design, &t);
    return {cost,
            static_cast<std::int64_t>(t.u32(0, 0xED)),  // space used
            static_cast<std::int64_t>(t.u32(0, 0xE9)),  // hull space
            routines.design_structure(design, 0),
            routines.hull_structure(5, 1, 0),
            routines.refit_price(5, static_cast<int>(cost), 0)};
}

}  // namespace

TEST_CASE("mod limits: no sum of a design turns into its opposite, at any number a mod may write (#1984)",
          "[mods][rules]") {
    const std::vector<Place> places{
        {"design.hull", 5, 0},       {"design.hull", 5, 1},       {"design.hull", 5, 2},
        {"design.weapon", 5, 2},     {"design.weapon", 5, 3},     {"design.weapon_mod", 1, 1},
        {"design.weapon_mod", 1, 2}, {"design.weapon_mod", 3, 1}, {"design.weapon_mod", 3, 2},
        {"design.weapon_mod", 4, 1}, {"design.weapon_mod", 4, 2}, {"design.armour", 1, 1},
        {"design.armour", 1, 2},     {"design.shield", 1, 6},     {"design.shield", 1, 12},
        {"design.computer", 1, 6},   {"design.drive", 1, 6},      {"design.drive", 1, 12},
        {"design.special", 3, 6},    {"design.special", 3, 12}};
    const sim::RuleLimits& limits = test::shipped_limits();
    // Alone and with each of the others at its highest, so every two that meet in one sum meet at their ends.
    for (std::size_t partner = 0; partner <= places.size(); ++partner) {
        for (std::size_t at = 0; at < places.size(); ++at) {
            const Place& p = places[at];
            const std::int32_t highest = p.table == "design.hull" && p.col == 0 ? 20000 : 32767;
            std::array<std::int64_t, 6> before{};
            for (const std::int32_t value : {0, 1, 300, 8000, 16000, highest - 1, highest}) {
                RuleFile file = *test::shipped_rules().numbers;
                const auto put = [&file](const Place& where, std::int32_t v) {
                    RuleTable& t = file.tables.find(where.table)->second;
                    t.values[(std::size_t{where.row} * t.cols) + where.col] = v;
                };
                if (partner < places.size()) {
                    const Place& other = places[partner];
                    put(other, other.table == "design.hull" && other.col == 0 ? 20000 : 32767);
                }
                put(p, std::min(value, limits.find(p.table)->second.highest));
                auto read = content::game_rules_of(std::move(file));
                REQUIRE(read.has_value());
                read->design.stop_sums = true;
                const auto now = metrics(read->design);
                for (std::size_t m = 0; m < now.size(); ++m) {
                    CAPTURE(p.table, p.col, value, partner, m, now[m], before[m]);
                    REQUIRE(now[m] >= before[m]);
                }
                before = now;
            }
        }
    }
}

TEST_CASE("mod limits: a mod's reduction stays one (#1984)", "[mods][rules]") {
    DesignRules rules = test::shipped_rules().design;
    const std::int64_t plain = metrics(rules)[0];
    rules.armour[1][2] = -50;
    const std::int64_t shipped_sum = metrics(rules)[0];
    rules.stop_sums = true;
    CHECK(metrics(rules)[0] == shipped_sum);
    CHECK(shipped_sum < plain);
}

TEST_CASE("mod limits: a strong shield stays positive (#1984)", "[mods][rules]") {
    content::GameRules rules = kept({{"combat.shield_level", 0, 5, 1000}});
    rules.combat.stop_sums = true;
    CombatState state;
    state.ships = RecordTable(0x200, 2);
    state.ships.w8(1, sf::shield_type, 5);
    state.ships.w8(1, sf::hull_class, 8);
    const Combat combat(state, rules.combat);
    CHECK(combat.shield_strength(1) == 32767);
}

TEST_CASE("mod limits: a game with more leaders than the screen shows hires none until there is room (#1985)",
          "[mods][rules]") {
    const content::GameRules rules = kept({{"leaders.max_per_kind", 0, 0, 6}});
    LeaderState state;
    for (int lid = 0; lid < 6; ++lid) {
        state.leaders.w8(lid, 0x3A, 1);  // serves empire 1
        state.leaders.w8(lid, 0x39, 0);  // idle
    }
    state.leaders.w8(6, 0x3A, 0xFF);
    Leaders leaders(state, rules.leaders);
    REQUIRE(leaders.count_kind(1, 0) >= 6);
    leaders.commit(6, 1, true);
    CHECK(state.leaders.u8(6, 0x3A) == 0xFF);
}

TEST_CASE("mod limits: a pick amount of 0 counts for nobody (#1987)", "[mods][rules]") {
    const content::GameRules rules = kept({{"newgame.pick_remap", 0, 4, 0}});
    REQUIRE(rules.endgame.pick_codes[0][0] == 0);
    EndgameState state;
    const Endgame endgame(state, rules.endgame);
    std::array<std::uint8_t, 31> none{};
    CHECK(endgame.pick_states(none)[0] == 0);
    std::array<std::int8_t, kPickBytes> record{};
    CHECK(race_of_record(rules.picks_again, record).to_picks()[1] == 0);
}

TEST_CASE("mod limits: one wrong number is told as one, in both languages (#1983)", "[mods][rules]") {
    const auto bad = std::make_shared<mods::Mod>();
    bad->numbers = {{.table = "design.hull", .row = 5, .col = 0, .value = 25000, .file = "rules/b.json", .line = 7}};
    const std::string why = refused({{"design.hull", 5, 0, 25000}});
    const mods::Clash clash = mods::clash_of(why, {bad}, {0}, test::shipped_limits());
    CHECK(clash.problem.text.en == "\"design.hull.5.0\" must be a whole number from 0 to 20000, not 25000");
    CHECK(clash.problem.text.de == "\"design.hull.5.0\" muss eine ganze Zahl von 0 bis 20000 sein, nicht 25000");
}
