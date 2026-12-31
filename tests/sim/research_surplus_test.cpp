// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// opt.research.keep_surplus (#706): the points beyond the cost of a field count for the next one. Research records of
// an invented empire; the whole turn on an empty galaxy.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "research_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr const char* kOption = "opt.research.keep_surplus";
constexpr int kPending = 0x30, kIncome = 0xAC, kFieldState = 0xC4, kAppState = 0x117, kCompletions = 0x1D1,
              kPoints = 0x1EB, kTarget = 0x321, kTargetApp = 0x322;

ResearchRules rules(bool keep) {
    ResearchRules r = test::classic_research_rules();
    r.keep_surplus = keep;
    return r;
}

// An ordinary field (not one that gives all its technologies) with an application, and that application.
std::pair<int, int> ordinary_field(const ResearchRules& r) {
    for (int f = 1; f < 0x4A; ++f) {
        const int app = r.field_apps[static_cast<std::size_t>(f)][0];
        const bool start = f == 22 || f == 23 || f == 28 || f == 29 || f == 55 || f == 57;
        if (app != 0 && !start && r.field_next[static_cast<std::size_t>(f)] != f) {
            return {f, app};
        }
    }
    return {0, 0};
}

// Empires that research the field with `points` collected and `income` a turn.
ResearchState researching(const ResearchRules& r, int empires, std::int64_t points, int income) {
    ResearchState s;
    s.num_players = empires;
    s.rng.set_seed(0x2468ACEU);
    const auto [field, app] = ordinary_field(r);
    for (int p = 0; p < empires; ++p) {
        s.players.w8(p, kFieldState + field, 2);
        s.players.w8(p, kAppState + app, 1);
        s.players.w8(p, kTarget, field);
        s.players.w8(p, kTargetApp, app);
        s.players.w32(p, kPoints, points);
        s.players.w16(p, kIncome, income);
    }
    return s;
}

}  // namespace

TEST_CASE("research: points beyond a breakthrough are kept with the rule only (#706)", "[research]") {
    for (const bool keep : {false, true}) {
        CAPTURE(keep);
        const ResearchRules r = rules(keep);
        const auto [field, app] = ordinary_field(r);
        const int cost = r.field_cost[static_cast<std::size_t>(field)];
        ResearchState s = researching(r, 2, 2 * cost + 7, 30);  // twice the cost and more: certain
        s.players.w8(0, 0x28, 0x64);                            // a person and a computer player: the same rule
        for (const int p : {0, 1}) {
            CAPTURE(p);
            CHECK(Research(s, r).check_breakthrough(p) == true);
            CHECK(s.players.u8(p, kFieldState + field) == 3);
            CHECK(s.players.u8(p, kAppState + app) == 3);
            CHECK(s.players.u8(p, kPending) == 1);
            CHECK(s.players.u32(p, kPoints) == (keep ? static_cast<std::uint32_t>(cost + 37) : 0U));
        }
    }
}

TEST_CASE("research: the rule changes nothing but the points, and draws nothing (#706)", "[research]") {
    // The same turns with and without it: a field that is not finished, and one that is.
    const auto [field, app] = ordinary_field(rules(false));
    const int cost = rules(false).field_cost[static_cast<std::size_t>(field)];
    for (const int points : {0, cost - 30, 3 * cost}) {
        CAPTURE(points);
        const ResearchRules plain = rules(false);
        const ResearchRules kept = rules(true);
        ResearchState a = researching(plain, 1, points, 30);
        ResearchState b = researching(kept, 1, points, 30);
        CHECK(Research(a, plain).check_breakthrough(0) == Research(b, kept).check_breakthrough(0));
        CHECK(a.rng.seed() == b.rng.seed());
        CHECK(a.effects == b.effects);
        b.players.w32(0, kPoints, a.players.u32(0, kPoints));
        CHECK(std::ranges::equal(a.players.bytes(), b.players.bytes()));
    }
}

TEST_CASE("research: what is kept brings the next breakthrough a turn later, never two at once (#706)", "[research]") {
    const ResearchRules r = rules(true);
    const auto [field, app] = ordinary_field(r);
    const int cost = r.field_cost[static_cast<std::size_t>(field)];
    ResearchState s = researching(r, 1, 0, 0);
    // Another field of the same kind stands open with its first application.
    int second = 0;
    for (int f = field + 1; f < 0x4A && second == 0; ++f) {
        const bool start = f == 22 || f == 23 || f == 28 || f == 29 || f == 55 || f == 57;
        second = !start && f != r.field_next[static_cast<std::size_t>(field)] &&
                         r.field_apps[static_cast<std::size_t>(f)][0] != 0
                     ? f
                     : 0;
    }
    REQUIRE(second > 0);
    const int second_app = r.field_apps[static_cast<std::size_t>(second)][0];
    const int second_cost = r.field_cost[static_cast<std::size_t>(second)];
    s.players.w8(0, kFieldState + second, 2);
    s.players.w8(0, kAppState + second_app, 1);
    s.players.w32(0, kPoints, 2 * cost + 2 * second_cost);
    CHECK(Research(s, r).check_breakthrough(0) == true);
    CHECK(s.players.u8(0, kFieldState + second) == 2);  // the next one has to be chosen first
    CHECK(s.players.u32(0, kPoints) == static_cast<std::uint32_t>(cost + 2 * second_cost));
    s.players.w8(0, kTarget, second);
    s.players.w8(0, kTargetApp, second_app);
    CHECK(Research(s, r).check_breakthrough(0) == true);
    CHECK(s.players.u8(0, kFieldState + second) == 3);
    CHECK(s.players.u32(0, kPoints) == static_cast<std::uint32_t>(cost + second_cost));
}

TEST_CASE("research: a repeatable field goes on with what is kept (#706)", "[research]") {
    const ResearchRules r = rules(true);
    const int field = kFirstRepeatField;
    ResearchState s;
    s.num_players = 1;
    s.rng.set_seed(1);
    s.players.w8(0, kTarget, field);
    s.players.w8(0, kTargetApp, field + 0x81);
    s.players.w32(0, kPoints, 200'000);
    // It costs 15000, then 25000, then 35000: one completion a turn, each of them certain.
    for (const auto& [left, times] : {std::pair{185'000, 1}, std::pair{160'000, 2}, std::pair{125'000, 3}}) {
        CHECK(Research(s, r).check_breakthrough(0) == true);
        CHECK(s.players.u32(0, kPoints) == static_cast<std::uint32_t>(left));
        CHECK(s.players.u8(0, kCompletions + field) == times);
        CHECK(s.players.u8(0, kTarget) == field);
    }
}

// Classic refuses the option, so its games never have it; in the Remake it is in no preset.
TEST_CASE("research: Classic loses what is beyond a breakthrough (#706)", "[research][classic]") {
    const auto registry = rule_option_registry();
    CHECK_FALSE(validate_rule_options(registry, RuleMode::classic, {kOption}));
    CHECK(sanitize_rule_options(registry, RuleMode::classic, {kOption}).empty());
    TurnRules turn;
    const std::vector<std::string> on{kOption};
    apply_rule_fixes(turn, on);
    CHECK(turn.research.keep_surplus);
    for (const auto& [mode, preset] :
         {std::pair{RuleMode::classic, RulePreset::none}, std::pair{RuleMode::classic, RulePreset::all},
          std::pair{RuleMode::classic, RulePreset::recommended}, std::pair{RuleMode::remake, RulePreset::none},
          std::pair{RuleMode::remake, RulePreset::recommended}}) {
        const auto ids = preset_options(registry, mode, preset);
        apply_rule_fixes(turn, ids);
        CHECK_FALSE(turn.research.keep_surplus);
    }
}

// The encyclopedia asks this for the running game (#1159): it has to say the same as the rule for trade and theft.
TEST_CASE("research: what the choices of a game leave out nobody may get", "[research]") {
    const ResearchRules r = rules(false);
    for (const int by_hand_off : {0, 1}) {
        for (const int invaders : {0, 1}) {
            ResearchState open;
            open.num_players = 1;
            open.options.invader_attacks = 1;
            ResearchState s = open;
            s.options.tactical_combat_off = by_hand_off;
            s.options.invader_attacks = invaders;
            for (int app = 0; app < kResearchApps; ++app) {
                CAPTURE(by_hand_off, invaders, app);
                const bool lost = Research(open, r).may_get(0, app) && !Research(s, r).may_get(0, app);
                // The next form of the own government is allowed before the choices are asked.
                if (Research(open, r).may_get(0, app)) {
                    CHECK(left_out_of_game(s.options, r, app) == lost);
                }
            }
        }
    }
    CHECK_FALSE(left_out_of_game({}, r, -1));
    CHECK_FALSE(left_out_of_game({}, r, kResearchApps));
}

TEST_CASE("research surplus: what an event that completes a field leaves over (#1837)", "[research]") {
    for (const bool keep : {false, true}) {
        CAPTURE(keep);
        const ResearchRules r = rules(keep);
        const int field = ordinary_field(r).first;
        ResearchState state = researching(r, 1, 0, 0);
        const Research research(state, r);
        const int cost = research.field_cost(0, field);
        CHECK(research.surplus_after(0, field, cost + 20) == (keep ? 20 : 0));
        CHECK(research.surplus_after(0, field, cost - 1) == 0);
    }
}

TEST_CASE("research surplus: a computer empire prefers what is nearly paid, within its reach (#2585)", "[research]") {
    const ResearchRules plain = rules(false);
    const ResearchRules kept = rules(true);
    const auto price = [&](int f) { return plain.field_cost[static_cast<std::size_t>(f)]; };
    // Three fields: one, another of at least twice its price, and one far beyond the 15 turns an empire looks ahead.
    std::vector<int> fields;
    for (int f = 1; f < kFirstRepeatField; ++f) {
        const bool start = f == 22 || f == 23 || f == 28 || f == 29 || f == 55 || f == 57;
        if (!start && plain.field_apps[static_cast<std::size_t>(f)][0] != 0) {
            fields.push_back(f);
        }
    }
    std::ranges::stable_sort(fields, {}, price);
    const auto from = [&](int least) {
        return *std::ranges::find_if(fields, [&](int f) { return price(f) >= least; });
    };
    const int cheap = from(400);
    const int dear = from(2 * price(cheap));
    const int far = fields.back();
    const int income = price(dear) / 14;
    REQUIRE(price(far) / income > 15);
    // Which field is chosen with `points` collected, and where the generator stands afterwards.
    const auto choose = [&](const ResearchRules& r, int points) {
        std::vector<std::pair<int, std::uint32_t>> chosen;
        for (std::uint32_t seed = 1; seed <= 200; ++seed) {
            ResearchState s;
            s.num_players = 2;
            s.rng.set_seed(seed * 2654435761U);
            for (const int f : {22, 23, 28, 29, 55, 57}) {
                s.players.w8(0, kFieldState + f, 3);
            }
            for (const int f : {cheap, dear, far}) {
                s.players.w8(0, kFieldState + f, 2);
                s.players.w8(0, kAppState + r.field_apps[static_cast<std::size_t>(f)][0], 1);
            }
            s.players.w16(0, kIncome, income);
            s.players.w32(0, kPoints, points);
            const auto app = Research(s, r).ai_choose_target_app(0);
            REQUIRE(app.has_value());
            REQUIRE(*app > 0);
            chosen.emplace_back(r.app_field[static_cast<std::size_t>(*app)], s.rng.seed());
        }
        return chosen;
    };
    const auto times = [](const std::vector<std::pair<int, std::uint32_t>>& chosen, int field) {
        return std::ranges::count_if(chosen, [&](const auto& p) { return p.first == field; });
    };
    const auto today = choose(plain, 0);
    CAPTURE(cheap, dear, far, times(today, cheap), times(today, dear));
    CHECK(times(today, cheap) > 0);
    CHECK(times(today, dear) > 0);
    CHECK(choose(plain, price(cheap)) == today);  // without the option nothing looks at the points
    CHECK(choose(kept, 0) == today);              // and with it nothing changes while nothing is kept
    // The price of the first is there: it is chosen more often.
    const auto paid = choose(kept, price(cheap));
    CHECK(times(paid, cheap) > times(today, cheap));
    // Points that would bring the far one within 15 turns do not: it stays out of reach (measured, balance.md).
    const int rest = price(far) - 10 * income;
    CHECK(times(choose(kept, rest), far) == 0);
}
