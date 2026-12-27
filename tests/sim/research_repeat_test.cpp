// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// opt.research.repeat_each_tech (#1692): a race without the Free-research pick researches a field again until it has
// all its technologies. Research records of an invented empire, one empire on an empty galaxy.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "research_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr const char* kOption = "opt.research.repeat_each_tech";
constexpr int kFieldState = 0xC4, kAppState = 0x117, kPoints = 0x1EB, kTarget = 0x321, kTargetApp = 0x322,
              kFreeResearch = 0x8B5;

ResearchRules rules(bool repeat) {
    ResearchRules r = test::classic_research_rules();
    r.repeat_each_tech = repeat;
    return r;
}

// The applications of a field in slot order, without the empty slots.
std::vector<int> apps_of(const ResearchRules& r, int field) {
    std::vector<int> out;
    for (const int a : r.field_apps[static_cast<std::size_t>(field)]) {
        if (a > 0) {
            out.push_back(a);
        }
    }
    return out;
}

// Empire 0 with `field` in progress, all its applications open, the goal set and points for a sure breakthrough.
ResearchState researching(const ResearchRules& r, int field, bool free_pick) {
    ResearchState s;
    s.num_players = 1;
    s.rng.set_seed(0x1692U);
    s.players.w8(0, kFieldState + field, 2);
    for (const int a : apps_of(r, field)) {
        s.players.w8(0, kAppState + a, 1);
    }
    s.players.w8(0, kTarget, field);
    s.players.w8(0, kTargetApp, apps_of(r, field).front());
    s.players.w8(0, kFreeResearch, free_pick ? 1 : 0);
    s.players.w32(0, kPoints, static_cast<std::uint32_t>(2 * r.field_cost[static_cast<std::size_t>(field)]));
    return s;
}

// An ordinary field (not one of the six that give all their technologies) with at least two applications.
int ordinary_field_with_two_apps(const ResearchRules& r) {
    for (int f = 1; f < 0x4A; ++f) {
        const bool always_all = f == 22 || f == 23 || f == 28 || f == 29 || f == 55 || f == 57;
        if (!always_all && apps_of(r, f).size() >= 2) {
            return f;
        }
    }
    return 0;
}

}  // namespace

TEST_CASE("research: with the rule a race gets every technology of a field, one breakthrough each (#1692)",
          "[research]") {
    const ResearchRules r = rules(true);
    const int field = ordinary_field_with_two_apps(r);
    REQUIRE(field > 0);
    const std::vector<int> apps = apps_of(r, field);
    const int cost = r.field_cost[static_cast<std::size_t>(field)];
    ResearchState s = researching(r, field, false);
    for (std::size_t i = 0; i < apps.size(); ++i) {
        CAPTURE(i, apps[i]);
        REQUIRE(Research(s, r).check_breakthrough(0) == true);
        CHECK(s.players.u8(0, kAppState + apps[i]) == 3);
        if (i + 1 < apps.size()) {
            // The field stays open and the choice starts over; the next app is then chosen again.
            CHECK(s.players.u8(0, kFieldState + field) == 2);
            CHECK(s.players.u8(0, kTarget) == 0);
            s.players.w8(0, kTarget, field);
            s.players.w8(0, kTargetApp, apps[i + 1]);
            s.players.w32(0, kPoints, static_cast<std::uint32_t>(2 * cost));
        }
    }
    CHECK(s.players.u8(0, kFieldState + field) == 3);
    for (const int a : apps) {
        CHECK(s.players.u8(0, kAppState + a) == 3);
    }
}

TEST_CASE("research: without the rule a race gets only the chosen technology of a field (#1692)", "[research]") {
    const ResearchRules r = rules(false);
    const int field = ordinary_field_with_two_apps(r);
    REQUIRE(field > 0);
    const std::vector<int> apps = apps_of(r, field);
    ResearchState s = researching(r, field, false);
    REQUIRE(Research(s, r).check_breakthrough(0) == true);
    CHECK(s.players.u8(0, kAppState + apps.front()) == 3);
    CHECK(s.players.u8(0, kAppState + apps.back()) == 1);
    CHECK(s.players.u8(0, kFieldState + field) == 3);
}

TEST_CASE("research: Free-research races and the six always-complete areas keep every technology at once (#1692)",
          "[research]") {
    const ResearchRules r = rules(true);
    const int ordinary = ordinary_field_with_two_apps(r);
    REQUIRE(ordinary > 0);
    const int always_all = 22;
    REQUIRE(apps_of(r, always_all).size() >= 2);
    for (const auto& [field, free_pick] : {std::pair{ordinary, true}, std::pair{always_all, false}}) {
        CAPTURE(field, free_pick);
        ResearchState s = researching(r, field, free_pick);
        REQUIRE(Research(s, r).check_breakthrough(0) == true);
        CHECK(s.players.u8(0, kFieldState + field) == 3);
        for (const int a : apps_of(r, field)) {
            CHECK(s.players.u8(0, kAppState + a) == 3);
        }
    }
}

// Classic refuses the option, so its games never have it.
TEST_CASE("research: Classic refuses the repeat option (#1692)", "[research][classic]") {
    const auto registry = rule_option_registry();
    CHECK_FALSE(validate_rule_options(registry, RuleMode::classic, {kOption}));
    CHECK(validate_rule_options(registry, RuleMode::remake, {kOption}));
    TurnRules turn;
    const std::vector<std::string> on{kOption};
    apply_rule_fixes(turn, on);
    CHECK(turn.research.repeat_each_tech);
}
