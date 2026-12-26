// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// opt.research.dearer_late_fields (#1016): every level of a repeatable field costs 10,000 points more. The turn step,
// the estimate, the history, the window, the list and the tree all ask one place for the cost.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/research_view.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/tech_tree.hpp"
#include "research_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr const char* kOption = "opt.research.dearer_late_fields";
constexpr int kIncome = 0xAC, kFieldState = 0xC4, kAppState = 0x117, kCompletions = 0x1D1, kPoints = 0x1EB,
              kTarget = 0x321, kTargetApp = 0x322;
constexpr int kField = kFirstRepeatField;

ResearchRules rules(bool dearer, bool keep = false) {
    ResearchRules r = test::classic_research_rules();
    r.dearer_late_fields = dearer;
    r.keep_surplus = keep;
    return r;
}

// Empires that research the repeatable field of the first branch, which they have finished `levels` times.
ResearchState late(const ResearchRules& r, int empires, int levels, std::int64_t points, int income) {
    ResearchState s;
    s.num_players = empires;
    s.rng.set_seed(0x1357BDU);
    for (int p = 0; p < empires; ++p) {
        for (int f = r.column_chain_start[0]; f != 0 && f < kField; f = r.field_next[static_cast<std::size_t>(f)]) {
            s.players.w8(p, kFieldState + f, 3);
        }
        s.players.w8(p, kFieldState + kField, 2);
        s.players.w8(p, kAppState + kField + 0x81, 1);
        s.players.w8(p, kCompletions + kField, levels);
        s.players.w8(p, kTarget, kField);
        s.players.w8(p, kTargetApp, kField + 0x81);
        s.players.w32(p, kPoints, points);
        s.players.w16(p, kIncome, income);
    }
    return s;
}

}  // namespace

TEST_CASE("research: every repeatable level costs 10,000 points more with the rule only (#1016)", "[research]") {
    for (int f = kFirstRepeatField; f < kResearchFields; ++f) {
        for (const auto& [levels, plain] : {std::pair{0, 15'000}, std::pair{1, 25'000}, std::pair{2, 35'000}}) {
            CAPTURE(f, levels);
            CHECK(rules(false).cost_of(f, levels) == plain);
            CHECK(rules(true).cost_of(f, levels) == plain + 10'000);
        }
    }
    // The ordinary fields cost what they cost.
    for (int f = 0; f < kFirstRepeatField; ++f) {
        CAPTURE(f);
        CHECK(rules(true).cost_of(f) == rules(false).field_cost[static_cast<std::size_t>(f)]);
    }
}

TEST_CASE("research: chance, estimate, history and every window use the dearer cost (#1016)", "[research]") {
    const ResearchRules plain = rules(false);
    const ResearchRules dear = rules(true);
    for (const int levels : {0, 2}) {
        CAPTURE(levels);
        const int real = 25'000 + 10'000 * levels;
        ResearchState s = late(dear, 2, levels, 20'000, 1000);
        const Research research(s, dear);
        CHECK(research.field_cost(0, kField) == real);
        CHECK(research.turns_until(0) == Research::expected_turns(20'000, real, 1000, false, 1000));
        CHECK(research.turns_until(0).value() > Research(s, plain).turns_until(0).value());
        CHECK(research.known_cost(0) - Research(s, plain).known_cost(0) == (levels > 0 ? 10'000 : 0));
        CHECK(tech_tree(dear, &s, 0)[0].size() == tech_tree(plain, &s, 0)[0].size());

        // The window names the real cost, whether the repair of its number is on or not.
        for (const bool repaired : {false, true}) {
            CAPTURE(repaired);
            ResearchRules shown = dear;
            shown.fix_repeat_cost_shown = repaired;
            const auto view = research_box_view(s, 0, shown);
            REQUIRE(view);
            const auto slot = std::ranges::find_if(view->slots, [](const auto& v) { return v.field == kField; });
            REQUIRE(slot != view->slots.end());
            CHECK(slot->cost == real);
            CHECK(slot->next_cost == real);
            CHECK(slot->remaining == real - 20'000);
            const auto list = research_field_list(s, 0, shown, 1, kField);
            REQUIRE(list);
            CHECK(list->back().cost == real);
        }
        bool in_tree = false;
        for (const auto& branch : tech_tree(dear, &s, 0)) {
            for (const TreeStep& step : branch) {
                if (step.field == kField) {
                    in_tree = true;
                    CHECK(step.cost == real);
                }
            }
        }
        CHECK(in_tree);
    }
}

TEST_CASE("research: a person and a computer player pay the dearer level alike (#1016)", "[research]") {
    // Twice the old cost and one point more: certain in 1.31, a chance of 20 percent with the rule.
    for (const bool dearer : {false, true}) {
        const ResearchRules r = rules(dearer);
        ResearchState s = late(r, 2, 0, 30'001, 0);
        s.players.w8(0, 0x28, 0x64);
        for (const int p : {0, 1}) {
            CAPTURE(dearer, p);
            CHECK(Research::breakthrough_chance(30'001, Research(s, r).field_cost(p, kField)) == (dearer ? 20 : 100));
        }
        // 1.31 finishes both; below the dearer cost nobody can.
        for (const int p : {0, 1}) {
            s.players.w32(p, kPoints, 24'999);
        }
        if (dearer) {
            for (int turn = 0; turn < 50; ++turn) {
                CHECK(Research(s, r).check_breakthrough(0) == false);
                CHECK(Research(s, r).check_breakthrough(1) == false);
            }
        }
    }
}

TEST_CASE("research: what is kept counts against the dearer level (#1016, #706)", "[research]") {
    const ResearchRules r = rules(true, true);
    ResearchState s = late(r, 1, 0, 200'000, 0);
    // 25,000, then 35,000, then 45,000: each of them certain.
    for (const auto& [left, times] : {std::pair{175'000, 1}, std::pair{140'000, 2}, std::pair{95'000, 3}}) {
        CHECK(Research(s, r).check_breakthrough(0) == true);
        CHECK(s.players.u32(0, kPoints) == static_cast<std::uint32_t>(left));
        CHECK(s.players.u8(0, kCompletions + kField) == times);
    }
}

TEST_CASE("research: ordinary fields play the same with the dearer levels (#1016)", "[research]") {
    const ResearchRules plain = rules(false);
    const ResearchRules dear = rules(true);
    ResearchState a = late(plain, 2, 0, 0, 90);
    for (const int p : {0, 1}) {
        a.players.w8(p, kTarget, plain.column_chain_start[1]);
        a.players.w8(p, kFieldState + plain.column_chain_start[1], 2);
    }
    ResearchState b = a;
    for (int turn = 0; turn < 20; ++turn) {
        for (const int p : {1, 0}) {
            CHECK(Research(a, plain).check_breakthrough(p) == Research(b, dear).check_breakthrough(p));
        }
        REQUIRE(a.rng.seed() == b.rng.seed());
        REQUIRE(std::ranges::equal(a.players.bytes(), b.players.bytes()));
    }
}

// Classic refuses the option, so its games never have it; in the Remake it is in no preset.
TEST_CASE("research: no preset makes late technologies dearer, and Classic never (#1016)", "[research][classic]") {
    const auto registry = rule_option_registry();
    CHECK(validate_rule_options(registry, RuleMode::remake, {kOption}));
    CHECK_FALSE(validate_rule_options(registry, RuleMode::classic, {kOption}));
    CHECK(sanitize_rule_options(registry, RuleMode::classic, {kOption}).empty());
    TurnRules turn;
    apply_rule_fixes(turn, std::vector<std::string>{kOption});
    CHECK(turn.research.dearer_late_fields);
    for (const auto& [mode, preset] :
         {std::pair{RuleMode::classic, RulePreset::none}, std::pair{RuleMode::classic, RulePreset::all},
          std::pair{RuleMode::classic, RulePreset::recommended}, std::pair{RuleMode::remake, RulePreset::none},
          std::pair{RuleMode::remake, RulePreset::recommended}}) {
        apply_rule_fixes(turn, preset_options(registry, mode, preset));
        CHECK_FALSE(turn.research.dearer_late_fields);
    }
}
