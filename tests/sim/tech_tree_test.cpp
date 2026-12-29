// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The technology tree (#305): eight chains of the rule tables, and what one empire's record says about each entry.
#include "openmoo2/sim/tech_tree.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <iterator>
#include <optional>
#include <ranges>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/research_view.hpp"

using namespace openmoo2;
using State = sim::TreeAppState;

namespace {

// The classic rules from data/rules.
sim::ResearchRules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = sim::ResearchRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

}  // namespace

TEST_CASE("tech tree: every chain ends in its repeatable field and no application stands twice", "[sim][research]") {
    const sim::ResearchRules rules = classic_rules();
    const auto tree = sim::tech_tree(rules, nullptr, 0);
    std::vector<int> apps;
    std::vector<int> fields;
    for (const auto& branch : tree) {
        REQUIRE(branch.size() > 3);
        CHECK(branch.back().repeatable);
        for (const sim::TreeStep& step : branch) {
            fields.push_back(step.field);
            CHECK(step.cost == rules.field_cost[static_cast<std::size_t>(step.field)]);
            CHECK_FALSE(step.finished);
            CHECK_FALSE(step.target);
            for (const sim::TreeApp& app : step.apps) {
                apps.push_back(app.app);
                CHECK(app.state == State::open);
            }
        }
    }
    for (std::vector<int>* list : {&apps, &fields}) {
        std::ranges::sort(*list);
        CHECK(std::ranges::adjacent_find(*list) == list->end());
    }
    CHECK(fields.size() > 70);
}

TEST_CASE("tech tree: how far an empire is from a technology (#2418)", "[sim][research]") {
    using Reach = sim::TechReach;
    const sim::ResearchRules rules = classic_rules();
    const auto tree = sim::tech_tree(rules, nullptr, 0);
    std::vector<sim::TreeStep> steps;  // ordinary fields of the first branch, one after the other
    std::ranges::copy_if(tree[0], std::back_inserter(steps),
                         [](const sim::TreeStep& s) { return !s.repeatable && !s.apps.empty(); });
    REQUIRE(steps.size() >= 3);
    sim::ResearchState state{};
    state.num_players = 2;
    const auto set = [&](int offset, int value) { state.players.w8(1, offset, value); };
    set(0xC4 + steps[0].field, 3);  // finished
    set(0xC4 + steps[1].field, 2);  // can be researched now
    set(0xC4 + steps[2].field, 1);  // not yet
    const auto reach = [&](const sim::TreeStep& s, int player = 1) {
        return sim::tech_reach(rules, state, player, s.apps[0].app);
    };
    CHECK(reach(steps[0]) == Reach::reachable);  // passed over: it is no future technology
    CHECK(reach(steps[1]) == Reach::reachable);
    CHECK(reach(steps[2]) == Reach::future);
    CHECK(reach(steps[1], 0) == Reach::future);  // the other empire's record says something else
    set(0x117 + steps[2].apps[0].app, 3);        // from a trade, a spy or a captured colony
    CHECK(reach(steps[2]) == Reach::have);
    // A repeatable field: had after the first level.
    const sim::TreeStep& last = tree[0].back();
    REQUIRE(last.repeatable);
    CHECK(reach(last) == Reach::future);
    set(0x1D1 + last.field, 1);
    CHECK(reach(last) == Reach::have);
    // The forms of government are general knowledge, and nothing outside the table is a fault.
    int governments = 0;
    for (int app = 1; app < sim::kResearchApps; ++app) {
        const int field = rules.app_field[static_cast<std::size_t>(app)];
        if (field == 6) {
            ++governments;
            CHECK(sim::tech_reach(rules, state, 1, app) == Reach::reachable);
        } else if (field == 0) {
            CHECK(sim::tech_reach(rules, state, 1, app) == Reach::have);
        }
    }
    CHECK(governments == 4);
    CHECK(sim::tech_reach(rules, state, 1, -1) == Reach::future);
    CHECK(sim::tech_reach(rules, state, 9, 1) == Reach::future);
}

TEST_CASE("tech tree: known, in research, passed over and open from the empire's own record", "[sim][research]") {
    const sim::ResearchRules rules = classic_rules();
    auto tree = sim::tech_tree(rules, nullptr, 0);
    // The first two steps of the first branch that offer two applications or more.
    const auto& branch = tree[0];
    std::vector<sim::TreeStep> steps;
    for (const sim::TreeStep& s : branch) {
        if (!s.repeatable && s.apps.size() > 1 && !sim::is_special_research_field(s.field)) {
            steps.push_back(s);
        }
    }
    REQUIRE(steps.size() >= 2);
    sim::ResearchState state{};
    state.num_players = 2;
    const auto set = [&](int offset, int value, int player = 0) { state.players.w8(player, offset, value); };
    set(0xC4 + steps[0].field, 3);         // finished
    set(0x117 + steps[0].apps[0].app, 3);  // with its first application
    set(0x117 + steps[0].apps[1].app, 1);
    set(0x117 + steps[1].apps[1].app, 1);
    set(0x117 + steps[1].apps[1].app, 3, 1);  // what another empire knows is not shown
    set(0x321, steps[1].field);               // the running project
    set(0x322, steps[1].apps[0].app);
    set(0x1D1 + branch.back().field, 2);  // the repeatable field twice finished
    tree = sim::tech_tree(rules, &state, 0);
    const auto step = [&](int field) {
        const auto found = std::ranges::find(tree[0], field, &sim::TreeStep::field);
        REQUIRE(found != tree[0].end());
        return *found;
    };
    const sim::TreeStep done = step(steps[0].field);
    CHECK(done.finished);
    CHECK(done.apps[0].state == State::known);
    CHECK(done.apps[1].state == State::passed_over);
    const sim::TreeStep running = step(steps[1].field);
    CHECK(running.target);
    CHECK(running.apps[0].state == State::researching);
    CHECK(running.apps[1].state == State::open);
    CHECK(tree[0].back().completions == 2);
    CHECK(tree[0].back().cost ==
          rules.field_cost[static_cast<std::size_t>(branch.back().field)] + 2 * rules.hyper_step);

    set(0x8B5, 1);  // an empire that gets everything of a field
    for (const sim::TreeApp& app : step(steps[1].field).apps) {
        set(0x117 + app.app, 1);
    }
    tree = sim::tech_tree(rules, &state, 0);
    for (const sim::TreeApp& app : step(steps[1].field).apps) {
        CHECK(app.state == State::researching);
    }
}

TEST_CASE("tech tree: what research never gives this empire is not called open (#1237)", "[sim][research]") {
    constexpr int kField = 0xC4, kApp = 0x117, kRandomResearch = 0x8B4, kGovernment = 6;
    const sim::ResearchRules rules = classic_rules();
    sim::ResearchState state{};
    state.num_players = 1;
    state.options.invader_attacks = 1;
    // The state of an application in the tree of the empire.
    const auto of = [&](int app) {
        std::optional<State> out;
        for (const auto& branch : sim::tech_tree(rules, &state, 0)) {
            for (const sim::TreeStep& step : branch) {
                const auto found = std::ranges::find(step.apps, app, &sim::TreeApp::app);
                if (found != step.apps.end()) {
                    out = found->state;
                }
            }
        }
        INFO("application " << app);
        REQUIRE(out.has_value());
        return *out;
    };
    const auto& forms = rules.field_apps[kGovernment];
    REQUIRE(std::ranges::count_if(forms, [](int app) { return app > 0; }) == 4);
    state.players.w8(0, kApp + forms[1], 1);  // the next form of the own government
    CHECK(of(forms[1]) == State::open);
    CHECK(of(forms[0]) == State::never);
    CHECK(of(forms[3]) == State::never);
    // Any other one: offered, not offered, known from somebody else.
    constexpr int kSome = 4;
    CHECK(of(kSome) == State::never);
    state.players.w8(0, kApp + kSome, 1);
    CHECK(of(kSome) == State::open);
    state.players.w8(0, kApp + kSome, 3);
    CHECK(of(kSome) == State::known);
    state.players.w8(0, kApp + kSome, 0);
    // A race that cannot choose does not learn what is hidden, but what no game of this kind offers.
    state.players.w8(0, kRandomResearch, 1);
    CHECK(of(kSome) == State::open);
    CHECK(of(forms[0]) == State::never);
    const auto by_hand = std::ranges::find_if(std::views::iota(1, sim::kResearchApps), [&](int app) {
        return rules.app_flag[static_cast<std::size_t>(app)] == 0 &&
               rules.app_field[static_cast<std::size_t>(app)] > 0 &&
               rules.app_field[static_cast<std::size_t>(app)] < 0x4A;
    });
    CHECK(of(*by_hand) == State::open);
    state.options.tactical_combat_off = 1;
    CHECK(of(*by_hand) == State::never);
    // Finished without it stays "passed over", and without a game everything is open.
    state.players.w8(0, kField + kGovernment, 3);
    CHECK(of(forms[0]) == State::passed_over);
}
