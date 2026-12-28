// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Research and the designs at their ends (#2082): rule tables a mod may bring, very many points, and the price of a
// stored design after research that makes ships cheaper. Made-up empires.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "../../src/sim/src/turn_campaign.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/research.hpp"
#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_limits.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kControl = 0x28, kHuman = 100, kFieldState = 0xC4, kAppState = 0x117, kLevels = 0x1D1, kPoints = 0x1EB,
              kTarget = 0x321, kDesigns = 0x326, kRecord = 99, kCost = 0x5E, kGovernment = 0x89F,
              kResearchPoints = 0xAC;
constexpr int kKnown = 3, kDone = 3, kOpen = 2;

// The shipped tables, read once.
const RuleFile& shipped() {
    static const RuleFile file = [] {
        auto set = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                          content::kClassicRuleSet);
        REQUIRE(set.has_value());
        return *set;
    }();
    return file;
}

// The classic turn rules, for a game of the Remake or not, with these switches on.
TurnRules rules_of(bool remake, const std::vector<std::string>& ids = {}) {
    auto read = TurnRules::from_rule_file(shipped());
    REQUIRE(read.has_value());
    TurnRules out = std::move(*read);
    apply_rule_fixes(out, ids);
    if (remake) {
        use_whole_numbers(out);
    }
    return out;
}

// Row `field` of research.field: cost, next field, tier.
std::int32_t& field_value(RuleFile& f, int field, int column) {
    return f.tables.at("research.field").values[static_cast<std::size_t>((3 * field) + column)];
}

// The first field of the first branch and the one after it, both ordinary.
int second_field(const ResearchRules& r) {
    return r.field_next[static_cast<std::size_t>(r.column_chain_start[0])];
}

// The design record of a slot, a made-up ship stored as BUILD does.
void store_ship(DesignState& s, const DesignRules& rules, int hull, int weapon) {
    DesignSpec spec;
    spec.name = "Qown";
    spec.hull = static_cast<std::uint8_t>(hull);
    spec.picture = static_cast<std::uint8_t>(8 * hull);
    if (weapon != 0) {
        spec.weapons[0] = {.weapon = static_cast<std::uint8_t>(weapon), .count = 4, .arc = 0x10, .mods = 0, .ammo = 5};
    }
    store_design(rules, s, 0, 0, spec);
}

// One empire that knows every technology of the ordinary fields.
DesignState shipyard(const DesignRules& rules) {
    DesignState s;
    s.num_players = 1;
    s.tactical_off = 0;  // designs with their parts, not the price of the hull class
    s.players = RecordTable(kDesignPlayerRecord, 8);
    s.ships = RecordTable(kDesignShipRecord, 1);
    s.players.w8(0, kControl, kHuman);
    for (std::size_t app = 1; app < rules.app_field.size(); ++app) {
        const int field = rules.app_field[app];
        if (field >= 0 && field < kFirstRepeatField) {
            s.players.w8(0, kAppState + static_cast<int>(app), kKnown);
            s.players.w8(0, kFieldState + field, kDone);
        }
    }
    return s;
}

int stored_cost(const RecordTable& players) {
    return players.u16(0, kDesigns + kCost);
}

}  // namespace

TEST_CASE("research edges: a branch of a mod ends in a repeatable field, a running game ends it there (#2086)",
          "[research][rules]") {
    RuleFile file = shipped();
    const auto whole = ResearchRules::from_rule_file(file);
    REQUIRE(whole.has_value());
    const int field = second_field(*whole);
    field_value(file, field, 1) = 0;
    const auto refused = ResearchRules::from_rule_file(file);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().find("ends in a repeatable field") != std::string::npos);

    const KeptNumbers kept;
    const auto read = ResearchRules::from_rule_file(file);
    REQUIRE(read.has_value());
    ResearchState s;
    s.num_players = 1;
    s.players.w8(0, kFieldState + field, kOpen);
    s.players.w8(0, kTarget, field);
    REQUIRE(Research(s, *read).complete_field(0, field, 1));
    CHECK(s.players.u8(0, kFieldState + field) == kDone);
    CHECK(s.players.u8(0, kFieldState) == 0);  // no field 0 was opened
}

TEST_CASE("research edges: an offered field has a price, a running game goes on with 1 (#2087)", "[research][rules]") {
    for (const int field : {4, static_cast<int>(kFirstRepeatField)}) {
        CAPTURE(field);
        RuleFile file = shipped();
        field_value(file, field, 0) = 0;
        const auto refused = ResearchRules::from_rule_file(file);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().find("research.field") != std::string::npos);
        const KeptNumbers kept;
        const auto read = ResearchRules::from_rule_file(file);
        REQUIRE(read.has_value());
        CHECK(read->field_cost[static_cast<std::size_t>(field)] == 1);
        CHECK(read->field_cost[0] == 0);
    }
}

TEST_CASE("research edges: very many points finish a project in the Remake, Classic multiplies in 32 bits (#2088)",
          "[research][limits]") {
    constexpr int kAcc = 44'030'000, kCostThere = 22'015'000, kField = kFirstRepeatField;
    CHECK(Research::breakthrough_chance(kAcc, kCostThere) == -95);
    CHECK(Research::breakthrough_chance(kAcc, kCostThere, true) == 100);
    CHECK(Research::breakthrough_chance(1500, 1000, true) == Research::breakthrough_chance(1500, 1000));
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        TurnRules rules = rules_of(remake);
        rules.research.hyper_step = 1'000'000;
        ResearchState s;
        s.num_players = 1;
        s.players.w8(0, kFieldState + kField, kOpen);
        s.players.w8(0, kTarget, kField);
        s.players.w8(0, kLevels + kField, 22);
        s.players.w32(0, kPoints, kAcc - 1000);
        s.players.w16(0, kResearchPoints, 1000);
        const auto view = research_box_view(s, 0, rules.research, true);
        REQUIRE(view.has_value());
        const auto chances = research_chances(s, 0, *view, rules.research.whole_numbers);
        const auto turns = research_turns(s, 0, *view, true, rules.research.whole_numbers);
        int slots = 0;
        for (std::size_t i = 0; i < chances.size(); ++i) {
            if (view->slots[i].present && view->slots[i].field == kField) {
                ++slots;
                CHECK(view->slots[i].next_cost == kCostThere);
                CHECK(chances[i] == (remake ? 100 : -95));
                if (remake) {
                    CHECK(turns[i] == 1);
                }
            }
        }
        CHECK(slots == 1);
        Research research(s, rules.research);
        const auto done = research.check_breakthrough(0);
        REQUIRE(done.has_value());
        CHECK(*done == remake);
        CHECK(s.players.u8(0, kLevels + kField) == (remake ? 23 : 22));
    }
}

// The path through a gain: government 0x2A comes with no new design list, so only the switch gives the stored price.
TEST_CASE("research edges: the second feudal government gives a person's designs the new price (#2089)",
          "[sim][research][design]") {
    constexpr int kConfederation = 0x2A;
    for (const bool fix : {false, true}) {
        for (const bool person : {false, true}) {
            CAPTURE(fix, person);
            const TurnRules rules = rules_of(
                true, fix ? std::vector<std::string>{"fix.design.research_prices"} : std::vector<std::string>{});
            DesignState yard = shipyard(rules.design);
            yard.players.w8(0, kAppState + kConfederation, 0);
            store_ship(yard, rules.design, 2, 0);
            yard.players.w8(0, kControl, person ? kHuman : 1);
            TurnState ts;
            ts.num_players = 1;
            ts.players = yard.players;
            const int before = stored_cost(ts.players);
            REQUIRE(before > 0);
            CHECK(run_technology_gain(ts, rules, 0, kConfederation).empty());
            CHECK(ts.players.u8(0, kGovernment) == 1);
            if (fix && person) {
                CHECK(stored_cost(ts.players) < before);
            } else {
                CHECK(stored_cost(ts.players) == before);
            }
        }
    }
}

TEST_CASE("research edges: a level of a repeatable field reprices the stored designs of a person (#2089)",
          "[sim][research][design]") {
    const TurnRules rules = rules_of(true, {"fix.design.research_prices"});
    const TurnRules plain = rules_of(true);
    // A field and a weapon whose price the first level of the field lowers.
    int field = 0, weapon = 0;
    DesignState yard;
    for (int f = kFirstRepeatField; f < kResearchFields && field == 0; ++f) {
        for (int w = 1; w < 46 && field == 0; ++w) {
            DesignState s = shipyard(rules.design);
            store_ship(s, rules.design, 5, w);
            DesignState levelled = s;
            levelled.players.w8(0, kLevels + f, 1);
            ShipDesign(rules.design, levelled).reprice_designs(0);
            if (stored_cost(levelled.players) < stored_cost(s.players)) {
                field = f;
                weapon = w;
                yard = s;
            }
        }
    }
    CAPTURE(field, weapon);
    REQUIRE(field != 0);
    const int before = stored_cost(yard.players);
    for (const bool fix : {false, true}) {
        CAPTURE(fix);
        const ResearchRules& r = fix ? rules.research : plain.research;
        ResearchState s;
        s.num_players = 1;
        s.players = yard.players;
        REQUIRE(Research(s, r).complete_field(0, field, 1));
        const bool told = std::ranges::any_of(
            s.effects, [](const ResearchEffect& e) { return e.kind == ResearchEffectKind::reprice_designs; });
        CHECK(told == fix);
        TurnState ts;
        ts.num_players = 1;
        ts.players = s.players;
        const std::uint64_t draws = ts.rng.seed();
        apply_tech_gain_effects(ts, fix ? rules : plain, s.effects);
        CHECK(ts.rng.seed() == draws);
        CHECK((stored_cost(ts.players) < before) == fix);
    }
    // A level that does not rise (the last one) changes nothing.
    ResearchState full;
    full.num_players = 1;
    full.players = yard.players;
    full.players.w8(0, kLevels + field, 255);
    REQUIRE(Research(full, rules.research).complete_field(0, field, 1));
    CHECK(full.effects.empty());
}

TEST_CASE("research edges: the design screen of a refit names what the queue charges (#2090)", "[sim][design]") {
    for (const bool shown : {false, true}) {
        CAPTURE(shown);
        const TurnRules rules =
            rules_of(true, shown ? std::vector<std::string>{"opt.ui.refit_price_shown"} : std::vector<std::string>{});
        DesignState yard = shipyard(rules.design);
        yard.num_ships = 1;
        yard.players.w8(0, kGovernment, 2);  // no discount
        store_ship(yard, rules.design, 0, 0);
        for (int k = 0; k < kRecord; ++k) {
            yard.ships.w8(0, k, yard.players.u8(0, kDesigns + k));
        }
        // The ship as it has the best parts of its owner, so that the refit changes nothing and costs the least.
        const auto best = DesignEditor::refit(rules.design, rules.combat, yard, 0, 0).record();
        for (int k = 0; k < kRecord; ++k) {
            yard.ships.w8(0, k, best[static_cast<std::size_t>(k)]);
        }
        const DesignEditor editor = DesignEditor::refit(rules.design, rules.combat, yard, 0, 0);
        const int hull = rules.design.hull[0][0];
        CHECK(editor.refit_price() == hull / 4);
        CHECK(editor.view().cost == (shown ? hull / 4 : hull / 2));
    }
}

namespace {

constexpr int kTargetApp = 0x322, kRandomResearch = 0x8B4, kStarTech = 0xB4;

// A yard with a stored design of the weapon whose price falls when `field` is finished, and that field open again.
DesignState before_closing(const DesignRules& rules, int field, const std::vector<int>& unknown) {
    for (int w = 1; w < 46; ++w) {
        DesignState s = shipyard(rules);
        s.players.w8(0, kFieldState + field, kOpen);
        for (const int a : unknown) {
            s.players.w8(0, kAppState + a, 1);
        }
        store_ship(s, rules, 5, w);
        DesignState closed = s;
        closed.players.w8(0, kFieldState + field, kDone);
        for (const int a : unknown) {
            closed.players.w8(0, kAppState + a, kKnown);
        }
        ShipDesign(rules, closed).reprice_designs(0);
        if (stored_cost(closed.players) < stored_cost(s.players)) {
            return s;
        }
    }
    INFO("no weapon gets cheaper with field " << field);
    REQUIRE(field == 0);
    return {};
}

// The technologies of a field.
std::vector<int> technologies_of(const ResearchRules& r, int field) {
    std::vector<int> out;
    for (const int a : r.field_apps[static_cast<std::size_t>(field)]) {
        if (a > 0) {
            out.push_back(a);
        }
    }
    return out;
}

// One gain of the only person, with everything it brings.
TurnState gained(const TurnRules& rules, const DesignState& yard, int app) {
    TurnState ts;
    ts.num_players = 1;
    ts.players = yard.players;
    ts.options.tactical_combat_off = 0;
    REQUIRE(run_technology_gain(ts, rules, 0, app).empty());
    return ts;
}

}  // namespace

TEST_CASE("research edges: a field closed by a technology without a new design list reprices, too (#2089)",
          "[sim][research][design]") {
    for (const bool fix : {false, true}) {
        CAPTURE(fix);
        const TurnRules rules =
            rules_of(true, fix ? std::vector<std::string>{"fix.design.research_prices"} : std::vector<std::string>{});
        const int field = rules.research.app_field[kStarTech];
        // The field's research ends with the technology of the star marks, and the last other one comes from outside.
        DesignState yard = before_closing(rules.design, field, {kStarTech});
        const int before = stored_cost(yard.players);
        CHECK((stored_cost(gained(rules, yard, kStarTech).players) < before) == fix);
    }
}

TEST_CASE("research edges: the last technology of a field gained from outside reprices after it closes (#2089)",
          "[sim][research][design]") {
    for (const bool lots : {false, true}) {
        CAPTURE(lots);
        const TurnRules rules = rules_of(true, {"fix.design.research_prices"});
        const int field = rules.research.app_field[kStarTech];
        std::vector<int> apps = technologies_of(rules.research, field);
        std::erase(apps, kStarTech);
        REQUIRE_FALSE(apps.empty());
        const int last = apps.front();
        DesignState yard = before_closing(rules.design, field, {last});
        yard.players.w8(0, kRandomResearch, lots ? 1 : 0);
        const TurnState ts = gained(rules, yard, last);
        CHECK(ts.players.u8(0, kFieldState + field) == kDone);
        DesignState fresh = yard;
        fresh.players = ts.players;
        ShipDesign(rules.design, fresh).reprice_designs(0);
        CHECK(stored_cost(ts.players) == stored_cost(fresh.players));
        CHECK(stored_cost(ts.players) < stored_cost(yard.players));
    }
}

// opt.research.repeat_each_tech: a known technology of an open field counts before the field is finished.
TEST_CASE("research edges: a technology of the star marks in an open field reprices (#2089)",
          "[sim][research][design]") {
    const TurnRules rules = rules_of(true, {"fix.design.research_prices", "opt.research.repeat_each_tech"});
    const int field = rules.research.app_field[kStarTech];
    const std::vector<int> apps = technologies_of(rules.research, field);
    REQUIRE(apps.size() >= 2);
    for (int w = 1; w < 46; ++w) {
        DesignState yard = shipyard(rules.design);
        yard.players.w8(0, kFieldState + field, kOpen);
        for (const int a : apps) {
            yard.players.w8(0, kAppState + a, 1);
        }
        store_ship(yard, rules.design, 5, w);
        DesignState known = yard;
        known.players.w8(0, kAppState + kStarTech, kKnown);
        ShipDesign(rules.design, known).reprice_designs(0);
        if (stored_cost(known.players) < stored_cost(yard.players)) {
            const TurnState ts = gained(rules, yard, kStarTech);
            CHECK(ts.players.u8(0, kFieldState + field) == kOpen);
            CHECK(stored_cost(ts.players) == stored_cost(known.players));
            return;
        }
    }
    FAIL("no weapon gets cheaper with a technology of field " << field);
}

// The way of a technology taken with a colony or from the guardian (the battle step's tables).
TEST_CASE("research edges: a captured technology reprices a person's designs, too (#2089)", "[sim][research][design]") {
    constexpr int kConfederation = 0x2A;
    for (const bool fix : {false, true}) {
        for (const bool person : {false, true}) {
            CAPTURE(fix, person);
            const TurnRules rules = rules_of(
                true, fix ? std::vector<std::string>{"fix.design.research_prices"} : std::vector<std::string>{});
            DesignState yard = shipyard(rules.design);
            yard.players.w8(0, kAppState + kConfederation, 0);
            store_ship(yard, rules.design, 2, 0);
            yard.players.w8(0, kControl, person ? kHuman : 1);
            TurnState ts;
            ts.num_players = 1;
            ts.players = yard.players;
            ts.options.tactical_combat_off = 0;
            const int before = stored_cost(ts.players);
            CHECK(run_captured_technology(ts, rules, 0, kConfederation).empty());
            CHECK(ts.players.u8(0, kGovernment) == 1);
            CHECK((stored_cost(ts.players) < before) == (fix && person));
        }
    }
}
