// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The research box list (docs/re/research-screen.md) with the shipped Classic research rules and hand-made player
// records; no game data.
#include "openmoo2/sim/research_view.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/research.hpp"

using namespace openmoo2;

namespace {

constexpr int kOffFieldState = 0xC4, kOffAppState = 0x117, kOffCompletions = 0x1D1, kOffAccumulated = 0x1EB,
              kOffTargetField = 0x321, kOffTargetApp = 0x322, kOffFreeResearch = 0x8B5;

// The classic rules from data/rules.
sim::ResearchRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::ResearchRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// One player (record 0) with typed access to the fields the box reads.
struct World {
    sim::ResearchState s{};
    sim::ResearchRules t = classic_rules();
    World() { s.num_players = 1; }
    void field_state(std::size_t f, int v) { s.players.w8(0, kOffFieldState + static_cast<int>(f), v); }
    void app_state(std::size_t a, int v) { s.players.w8(0, kOffAppState + static_cast<int>(a), v); }
    void completions(std::size_t f, int v) { s.players.w8(0, kOffCompletions + static_cast<int>(f), v); }
    void accumulated(std::uint32_t v) { s.players.w32(0, kOffAccumulated, v); }
    void target(int field, int app) {
        s.players.w8(0, kOffTargetField, field);
        s.players.w8(0, kOffTargetApp, app);
    }
    void free_research(bool v) { s.players.w8(0, kOffFreeResearch, v ? 1 : 0); }
    [[nodiscard]] Expected<sim::ResearchBoxView, std::string> view(bool box_mode = true) const {
        return sim::research_box_view(s, 0, t, box_mode);
    }
};

// A start-like state: every chain's first researchable field is state 2 with its apps selectable.
World start_world() {
    World w;
    for (const std::int32_t start : w.t.column_chain_start) {
        w.field_state(static_cast<std::size_t>(start), 2);
    }
    for (std::size_t f = 1; f < sim::kResearchFields; ++f) {
        for (const std::int32_t app : w.t.field_apps[f]) {
            if (app != 0 && w.s.players.u8(0, kOffFieldState + static_cast<int>(f)) == 2) {
                w.app_state(static_cast<std::size_t>(app), 1);
            }
        }
    }
    return w;
}

}  // namespace

TEST_CASE("research box: the special fields and the player check", "[sim][research]") {
    CHECK(sim::is_special_research_field(22));
    CHECK(sim::is_special_research_field(57));
    CHECK_FALSE(sim::is_special_research_field(4));
    World w = start_world();
    auto bad = sim::research_box_view(w.s, 3, w.t);
    REQUIRE_FALSE(bad);
    CHECK(bad.error().find("player 3") != std::string::npos);
}

TEST_CASE("research box list: one slot per column in screen order, the target field included", "[sim][research]") {
    World w = start_world();
    const sim::ResearchRules& t = w.t;
    w.target(7, t.field_apps[7][1]);  // column 5's start field (not special): screen position 7
    auto v = w.view();
    REQUIRE(v);
    for (std::size_t pos = 0; pos < sim::kResearchColumns; ++pos) {
        const sim::ResearchSlot& slot = v->slots[pos];
        REQUIRE(slot.present);
        CHECK(slot.column == t.column_order[pos]);
        CHECK(slot.field == t.column_chain_start[static_cast<std::size_t>(slot.column) - 1]);
        CHECK(slot.remaining == t.field_cost[slot.field]);
    }
    CHECK(v->slots[7].target);
    CHECK_FALSE(v->slots[0].target);
    REQUIRE(v->slots[7].lines.size() >= 2);
    CHECK_FALSE(v->slots[7].lines[0].bright);
    CHECK(v->slots[7].lines[1].bright);        // the target app
    CHECK_FALSE(v->slots[0].lines[0].bright);  // not the target's slot
    CHECK_FALSE(v->slots[7].all_lines);
    // The advisor dialog skips the target field: the chain moves on to the next researchable field of the column.
    w.field_state(static_cast<std::size_t>(t.field_next[7]), 2);
    auto advisor = w.view(false);
    REQUIRE(advisor);
    CHECK(advisor->slots[7].field == t.field_next[7]);
}

TEST_CASE("research box list: costs, empty columns, placeholder and Free_research / special targets",
          "[sim][research]") {
    World w = start_world();
    const sim::ResearchRules& t = w.t;
    w.accumulated(100);
    auto v = w.view();
    REQUIRE(v);
    // Remaining cost never goes below 0.
    for (const sim::ResearchSlot& slot : v->slots) {
        CHECK(slot.remaining == std::max(t.field_cost[slot.field] - 100, 0));
    }
    // Column 8 (screen position 3) emptied: no researchable field in its chain.
    w.field_state(static_cast<std::size_t>(t.column_chain_start[7]), 1);
    // Column 3 (position 6): its field has no selectable app -> one placeholder line.
    for (const std::int32_t app : t.field_apps[static_cast<std::size_t>(t.column_chain_start[2])]) {
        if (app != 0) {
            w.app_state(static_cast<std::size_t>(app), 0);
        }
    }
    v = w.view();
    REQUIRE(v);
    CHECK_FALSE(v->slots[3].present);
    REQUIRE(v->slots[6].lines.size() == 1);
    CHECK(v->slots[6].lines[0].placeholder);
    CHECK(v->slots[6].lines[0].app == 0);
    // A Free_research player's target slot highlights every line; so does a special field being the target.
    w.target(t.column_chain_start[4], 0);  // column 5 (position 7)
    w.free_research(true);
    v = w.view();
    REQUIRE(v);
    CHECK(v->slots[7].all_lines);
    for (const sim::ResearchLine& line : v->slots[7].lines) {
        CHECK(line.bright);
    }
    w.free_research(false);
    w.target(22, 0);  // a special field: column 6's start field (screen position 2)
    v = w.view();
    REQUIRE(v);
    CHECK(v->slots[2].target);
    CHECK(v->slots[2].all_lines);
}

TEST_CASE("research box list: a repeatable field counts one completion more while the box is open", "[sim][research]") {
    World w = start_world();
    const sim::ResearchRules& t = w.t;
    // Column 1's chain is done: its first researchable field is the repeatable field 75.
    for (std::int32_t f = t.column_chain_start[0]; f != 0 && f < 75; f = t.field_next[static_cast<std::size_t>(f)]) {
        w.field_state(static_cast<std::size_t>(f), 3);
    }
    w.field_state(75, 2);
    w.completions(75, 2);
    w.accumulated(20000);
    w.target(75, 75 + 0x81);
    auto v = w.view();
    REQUIRE(v);
    const sim::ResearchSlot& slot = v->slots[5];  // column 1 is at screen position 5
    REQUIRE(slot.present);
    CHECK(slot.field == 75);
    CHECK(slot.repeatable);
    CHECK(slot.repeat_number == 3);
    CHECK(slot.remaining == 15000 + 10000 * 3 - 20000);  // verified against the original: 25000
    REQUIRE(slot.lines.size() == 1);
    CHECK(slot.lines[0].app == 75 + 0x81);
    CHECK_FALSE(slot.lines[0].bright);  // the numeral makes its text differ from the target app's
    CHECK(slot.target);
    // The advisor dialog bumps the counter too and forgets a repeatable target: the field can be chosen again.
    auto advisor = w.view(false);
    REQUIRE(advisor);
    REQUIRE(advisor->slots[5].present);
    CHECK(advisor->slots[5].repeat_number == 3);
    CHECK_FALSE(advisor->slots[5].target);
    w.app_state(75 + 0x81, 1);  // the list shows a field with its line only
    // fix.ui.repeat_cost_shown: the points it takes, the numeral stays (#779).
    CHECK(slot.cost == 45000);
    const auto list = [&] { return sim::research_field_list(w.s, 0, w.t, 1, 75)->back(); };
    CHECK(list().cost == 45000);
    w.t.fix_repeat_cost_shown = true;
    v = w.view();
    REQUIRE(v);
    CHECK(v->slots[5].cost == 35000);
    CHECK(v->slots[5].cost == sim::Research(w.s, w.t).field_cost(0, 75));
    CHECK(v->slots[5].repeat_number == 3);
    CHECK(list().cost == 35000);
    CHECK(list().repeat_number == 3);
}

TEST_CASE("research box: the turns of a repeatable field are those of its real cost", "[sim][research]") {
    constexpr int kOffPoints = 0xAC;
    World w = start_world();
    for (std::int32_t f = w.t.column_chain_start[0]; f != 0 && f < 75;
         f = w.t.field_next[static_cast<std::size_t>(f)]) {
        w.field_state(static_cast<std::size_t>(f), 3);
    }
    w.field_state(75, 2);
    w.target(75, 75 + 0x81);
    w.s.players.w16(0, kOffPoints, 1000);
    for (const int completions : {0, 2}) {
        INFO(completions << " completions");
        w.completions(75, completions);
        const auto v = w.view();
        REQUIRE(v);
        const auto turns = sim::research_turns(w.s, 0, *v);
        const auto real = sim::Research(w.s, w.t).turns_until(0);
        REQUIRE(real);
        CHECK(turns[5] == real);  // the panel of the map shows the same field with this number
    }
}

TEST_CASE("research field list: what a branch's list shows and how", "[sim][research]") {
    using State = sim::ResearchListState;
    World w = start_world();
    const sim::ResearchRules& t = w.t;
    // The chain of branch 1: its first field is open, the others are out of reach and hold nothing the empire knows.
    const auto first = static_cast<std::size_t>(t.column_chain_start[0]);
    const auto second = static_cast<std::size_t>(t.field_next[first]);
    const auto third = static_cast<std::size_t>(t.field_next[second]);
    const auto app = [&](std::size_t field) { return static_cast<std::size_t>(t.field_apps[field][0]); };
    auto list = sim::research_field_list(w.s, 0, t, 1, 0);
    REQUIRE(list);
    REQUIRE(list->size() == 1);
    CHECK(list->front().field == first);
    CHECK(list->front().state == State::open);
    CHECK(list->front().entries.front().state == State::open);
    // A field out of reach with an app from elsewhere is listed, with every app that is in the game.
    w.app_state(app(third), 3);
    // A known app of an open field keeps its own look.
    w.field_state(second, 2);
    w.app_state(app(second), 3);
    list = sim::research_field_list(w.s, 0, t, 1, static_cast<int>(first));
    REQUIRE(list);
    REQUIRE(list->size() == 3);
    CHECK((*list)[0].state == State::target);
    for (const auto& entry : (*list)[0].entries) {
        CHECK(entry.state == State::target);
    }
    CHECK((*list)[1].state == State::open);
    CHECK((*list)[1].entries.front().state == State::known);
    CHECK((*list)[2].state == State::closed);
    CHECK((*list)[2].entries.front().state == State::known);
    // A finished field is gone.
    w.field_state(first, 3);
    list = sim::research_field_list(w.s, 0, t, 1, 0);
    REQUIRE(list);
    CHECK(list->front().field == second);
    // A repeatable field: the numeral counts one more, after twenty completions it is no longer listed.
    w.field_state(75, 2);
    w.app_state(204, 1);
    w.completions(75, 19);
    list = sim::research_field_list(w.s, 0, t, 1, 0);
    REQUIRE(list);
    CHECK(list->back().field == 75);
    CHECK(list->back().repeat_number == 20);
    w.completions(75, 20);
    list = sim::research_field_list(w.s, 0, t, 1, 0);
    REQUIRE(list);
    CHECK(list->back().field != 75);
    CHECK_FALSE(sim::research_field_list(w.s, 0, t, 9, 0));
    CHECK_FALSE(sim::research_field_list(w.s, 4, t, 1, 0));
}

TEST_CASE("research box list: a chain that never ends is an error", "[sim][research]") {
    World w;
    sim::ResearchRules& t = w.t;
    t.field_next[18] = 1;
    t.field_next[1] = 18;  // a loop without a researchable field
    auto v = w.view();
    REQUIRE_FALSE(v);
    CHECK(v.error().find("column 1") != std::string::npos);
}

// #703: the figure beside the points is the one the turn draws with.
TEST_CASE("research box: the chance of every project is the draw at the end of the turn", "[sim][research]") {
    World w = start_world();
    constexpr int kPoints = 0xAC;
    const auto v = w.view();
    REQUIRE(v);
    const auto slot =
        static_cast<std::size_t>(std::ranges::find_if(v->slots, &sim::ResearchSlot::present) - v->slots.begin());
    REQUIRE(slot < v->slots.size());
    const std::int32_t cost = v->slots[slot].cost;
    const auto chance = [&](std::int32_t collected, int points) {
        w.accumulated(static_cast<std::uint32_t>(collected));
        w.s.players.w16(0, kPoints, points);
        return sim::research_chances(w.s, 0, *v)[slot];
    };
    CHECK(chance(0, 0) == 0);
    CHECK(chance(cost - 10, 10) == 0);  // the cost itself is not enough
    CHECK(chance(cost - 10, 11) >= 1);  // one point more is
    CHECK(chance(cost, cost / 2) == 50);
    CHECK(chance(cost, 3 * cost) == 100);
    CHECK(sim::research_chances(w.s, 5, *v) == std::array<std::optional<int>, sim::kResearchColumns>{});

    // The turn's own check with the same numbers: it draws 1 to 100 and compares with the chance.
    w.accumulated(static_cast<std::uint32_t>(cost));
    w.s.players.w16(0, kPoints, cost / 4);
    w.target(v->slots[slot].field, v->slots[slot].lines[0].app);
    const int percent = sim::research_chances(w.s, 0, *v)[slot].value_or(-1);
    int done = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed) {
        sim::ResearchState s = w.s;
        s.rng = sim::Rng{seed};
        sim::Rng same{seed};
        const bool expected = static_cast<int>(same.rnd(100)) <= percent;
        const auto drawn = sim::Research(s, w.t).check_breakthrough(0);
        REQUIRE(drawn.has_value());
        CHECK(*drawn == expected);
        done += *drawn ? 1 : 0;
    }
    CHECK(done > 0);
    CHECK(done < 400);
}

// The box shows a repeatable field one step dearer than the turn counts it: the chance follows the turn (#678 for the
// turns).
TEST_CASE("research box: the chance of a repeatable field uses the cost of the turn", "[sim][research]") {
    World w = start_world();
    for (std::int32_t f = w.t.column_chain_start[0]; f != 0 && f < 75;
         f = w.t.field_next[static_cast<std::size_t>(f)]) {
        w.field_state(static_cast<std::size_t>(f), 3);
    }
    w.field_state(75, 2);
    w.completions(75, 2);
    w.accumulated(40000);
    w.s.players.w16(0, 0xAC, 2000);
    w.target(75, 75 + 0x81);
    const auto v = w.view();
    REQUIRE(v);
    CHECK(v->slots[5].remaining == 5000);
    CHECK(sim::research_chances(w.s, 0, *v)[5] == 20);  // 42000 of 35000
}
