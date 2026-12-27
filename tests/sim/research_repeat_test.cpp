// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// opt.research.repeat_each_tech (#1692): a field stays open until a race without the Free-research pick has all its
// technologies, one for each breakthrough. Research records of invented empires on an empty galaxy.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/advanced_start.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "research_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr const char* kOption = "opt.research.repeat_each_tech";
constexpr int kFieldState = 0xC4, kAppState = 0x117, kPoints = 0x1EB, kTarget = 0x321, kTargetApp = 0x322,
              kFreeResearch = 0x8B5, kRandomResearch = 0x8B4, kNoFood = 0x8B1, kPollutionProof = 0x8B6,
              kGovernment = 0x89F, kResearchPoints = 0xAC, kAllDone = 0x59D;
constexpr int kKnown = 3, kDone = 3, kOpen = 2;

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
    const int next = r.field_next[static_cast<std::size_t>(field)];
    s.players.w8(0, kAppState + apps_of(r, next).front(), 1);
    for (std::size_t i = 0; i < apps.size(); ++i) {
        CAPTURE(i, apps[i]);
        REQUIRE(Research(s, r).check_breakthrough(0) == true);
        CHECK(s.players.u8(0, kAppState + apps[i]) == 3);
        if (i + 1 < apps.size()) {
            // The field stays open and the choice starts over; the next app is then chosen again.
            CHECK(s.players.u8(0, kFieldState + field) == 2);
            CHECK(s.players.u8(0, kTarget) == 0);
            CHECK(s.players.u32(0, kPoints) == 0U);
            s.players.w8(0, kTarget, field);
            s.players.w8(0, kTargetApp, apps[i + 1]);
            s.players.w32(0, kPoints, static_cast<std::uint32_t>(2 * cost));
        }
    }
    CHECK(s.players.u8(0, kFieldState + field) == 3);
    CHECK(s.players.u8(0, kFieldState + next) == kOpen);
    CHECK(s.players.u8(0, kTarget) == 0);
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

TEST_CASE("research: a race that cannot choose gets every technology of a field by lot (#1692)", "[research]") {
    for (const bool repeat : {false, true}) {
        CAPTURE(repeat);
        const ResearchRules r = rules(repeat);
        const int field = ordinary_field_with_two_apps(r);
        const std::vector<int> apps = apps_of(r, field);
        std::set<int> second;  // what the lot brings after the first: not always the same
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            CAPTURE(seed);
            ResearchState s = researching(r, field, false);
            s.rng.set_seed(seed);
            s.players.w8(0, kRandomResearch, 1);
            for (std::size_t i = 1; i < apps.size(); ++i) {
                s.players.w8(0, kAppState + apps[i], 0);  // hidden
            }
            REQUIRE(Research(s, r).check_breakthrough(0) == true);
            CHECK(s.players.u8(0, kAppState + apps.front()) == kKnown);
            if (!repeat) {
                CHECK(s.players.u8(0, kFieldState + field) == kDone);
                continue;
            }
            for (std::size_t left = apps.size() - 1; left > 0; --left) {
                CHECK(s.players.u8(0, kFieldState + field) == kOpen);
                std::vector<int> offered;
                std::ranges::copy_if(apps, std::back_inserter(offered),
                                     [&](int a) { return s.players.u8(0, kAppState + a) == 1; });
                REQUIRE(offered.size() == 1);  // still no choice
                if (left == apps.size() - 1) {
                    second.insert(offered.front());
                }
                s.players.w8(0, kTarget, field);
                s.players.w8(0, kTargetApp, offered.front());
                s.players.w32(0, kPoints, 1'000'000);
                REQUIRE(Research(s, r).check_breakthrough(0) == true);
                CHECK(s.players.u8(0, kAppState + offered.front()) == kKnown);
            }
            CHECK(s.players.u8(0, kFieldState + field) == kDone);
        }
        CHECK(second.size() == (repeat ? apps.size() - 1 : std::size_t{0}));
    }
}

TEST_CASE("research: with the rule a technology from outside leaves the field open for the rest (#1692)",
          "[research]") {
    const ResearchRules r = rules(true);
    const int field = ordinary_field_with_two_apps(r);
    const std::vector<int> apps = apps_of(r, field);
    for (const bool lots : {false, true}) {
        for (const bool event : {false, true}) {
            if (event && !lots) {
                continue;  // below
            }
            CAPTURE(lots, event);
            ResearchState s = researching(r, field, false);
            if (lots) {
                s.players.w8(0, kRandomResearch, 1);
                for (std::size_t i = 1; i < apps.size(); ++i) {
                    s.players.w8(0, kAppState + apps[i], 0);
                }
            }
            // By trade or spies, or by the event, which gives a race that cannot choose what it has on offer.
            REQUIRE((event ? Research(s, r).complete_field(0, field, 1) : Research(s, r).gain_app(0, apps.front())));
            CHECK(s.players.u8(0, kAppState + apps.front()) == kKnown);
            CHECK(s.players.u8(0, kFieldState + field) == kOpen);
            CHECK(s.players.u8(0, kTarget) == 0);
            CHECK(Research(s, r).selectable_apps(0).size() == (lots ? std::size_t{1} : apps.size() - 1));
        }
    }
    // The event gives a race that chooses the whole field at once, as without the rule.
    ResearchState s = researching(r, field, false);
    REQUIRE(Research(s, r).complete_field(0, field, 1));
    CHECK(s.players.u8(0, kFieldState + field) == kDone);
    CHECK(std::ranges::all_of(apps, [&](int a) { return s.players.u8(0, kAppState + a) == kKnown; }));
}

// The research of whole games from a real start: a computer player chooses until only the repeatable fields are left.
TEST_CASE("research: with the rule computer players get every technology they may have, each once (#1692)",
          "[research]") {
    auto game = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(game.has_value());
    struct Race {
        const char* name;
        int government, lots, no_food, pollution_proof;
    };
    for (const Race race : {Race{"chooses", 2, 0, 0, 0}, Race{"cannot choose", 2, 1, 0, 0},
                            Race{"cannot choose, needs no food and no cleaning", 6, 1, 1, 1}}) {
        for (const bool repeat : {false, true}) {
            CAPTURE(race.name, repeat);
            ResearchRules r = game->research;
            r.repeat_each_tech = repeat;
            ResearchState s;
            s.num_players = 1;
            s.rng.set_seed(1692);
            s.players.w8(0, 0x28, 1);  // a computer player
            s.players.w8(0, kGovernment, race.government);
            s.players.w8(0, kRandomResearch, race.lots);
            s.players.w8(0, kNoFood, race.no_food);
            s.players.w8(0, kPollutionProof, race.pollution_proof);
            REQUIRE(start_technologies(s, r, game->new_game, 0, 6));
            s.players.w16(0, kResearchPoints, 30'000);
            s.players.w8(0, kTarget, 0);
            int breakthroughs = 0;
            for (; breakthroughs < 400; ++breakthroughs) {
                REQUIRE(Research(s, r).ai_select_target(0) == true);
                if (s.players.u8(0, kAllDone) != 0) {
                    break;
                }
                const int app = s.players.u8(0, kTargetApp);
                CAPTURE(breakthroughs, app);
                REQUIRE(s.players.u8(0, kAppState + app) == 1);  // never one it has
                s.players.w32(0, kPoints, 1'000'000);
                REQUIRE(Research(s, r).check_breakthrough(0) == true);
                REQUIRE(s.players.u8(0, kAppState + app) == kKnown);
            }
            REQUIRE(breakthroughs < 400);  // nobody is stuck
            // Every ordinary field is closed; with the rule only what the race may never have is missing in it.
            int missing = 0;
            int useless = 0;
            for (int f = 1; f < kUnreachableField; ++f) {
                CAPTURE(f);
                CHECK(s.players.u8(0, kFieldState + f) == kDone);
                for (const int a : apps_of(r, f)) {
                    const auto listed = [&](std::size_t row) {
                        return std::ranges::count(game->new_game.excluded_apps[row], a) > 0;
                    };
                    const bool excluded = (race.government == 6 && listed(0)) ||
                                          (race.pollution_proof != 0 && listed(1)) || (race.no_food != 0 && listed(2));
                    const bool known = s.players.u8(0, kAppState + a) == kKnown;
                    useless += excluded && known ? 1 : 0;
                    missing += known || excluded || f == 6 || a == 0x34 ? 0 : 1;  // 6: forms of other governments
                }
            }
            if (repeat) {
                CHECK(missing == 0);
                CHECK(useless == 0);
            } else {
                CHECK(missing > 50);
                CHECK(breakthroughs < 75);  // one for each field
            }
        }
    }
}

TEST_CASE("research: the rule draws nothing for a race that chooses, and works with kept points (#1692)",
          "[research]") {
    const ResearchRules plain = rules(false);
    const ResearchRules on = rules(true);
    const int field = ordinary_field_with_two_apps(plain);
    const int cost = plain.field_cost[static_cast<std::size_t>(field)];
    // A field that is not finished: the same bytes. A finished one: the same draws.
    for (const int points : {cost - 1, 2 * cost}) {
        CAPTURE(points);
        ResearchState a = researching(plain, field, false);
        a.players.w32(0, kPoints, points);
        ResearchState b = a;
        CHECK(Research(a, plain).check_breakthrough(0) == (points > cost));
        CHECK(Research(b, on).check_breakthrough(0) == (points > cost));
        CHECK(a.rng.seed() == b.rng.seed());
        CHECK(std::ranges::equal(a.players.bytes(), b.players.bytes()) == (points < cost));
    }
    ResearchRules both = on;
    both.keep_surplus = true;
    ResearchState s = researching(both, field, false);
    s.players.w32(0, kPoints, 3 * cost);
    REQUIRE(Research(s, both).check_breakthrough(0) == true);
    CHECK(s.players.u8(0, kFieldState + field) == kOpen);
    CHECK(s.players.u32(0, kPoints) == static_cast<std::uint32_t>(2 * cost));
}

// Classic refuses the option, so its games never have it; in the Remake it is in no preset.
TEST_CASE("research: Classic refuses the repeat option (#1692)", "[research][classic]") {
    const auto registry = rule_option_registry();
    CHECK_FALSE(validate_rule_options(registry, RuleMode::classic, {kOption}));
    CHECK(sanitize_rule_options(registry, RuleMode::classic, {kOption}).empty());
    CHECK(validate_rule_options(registry, RuleMode::remake, {kOption}));
    TurnRules turn;
    const std::vector<std::string> on{kOption};
    apply_rule_fixes(turn, on);
    CHECK(turn.research.repeat_each_tech);
    for (const auto& [mode, preset] :
         {std::pair{RuleMode::classic, RulePreset::none}, std::pair{RuleMode::classic, RulePreset::all},
          std::pair{RuleMode::classic, RulePreset::recommended}, std::pair{RuleMode::remake, RulePreset::none},
          std::pair{RuleMode::remake, RulePreset::recommended}}) {
        const auto ids = preset_options(registry, mode, preset);
        apply_rule_fixes(turn, ids);
        CHECK_FALSE(turn.research.repeat_each_tech);
    }
}
