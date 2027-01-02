// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Goals, failures and events of a campaign map (#620) on a made-up game: every condition both ways, every order with
// its refusal, and the order of the evaluation.
#include "openmoo2/sim/mission.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <memory>
#include <string>
#include <vector>

#include "../work_time.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/campaign_marks.hpp"

using namespace openmoo2::sim;
using Kind = ConditionKind;
using Order = CampaignOrderKind;

namespace {

constexpr int kEliminated = 0x24, kTreasury = 0x32, kIncome = 0xB2, kTech = 0x117, kContact = 0x584, kTreaty = 0x627,
              kTrade = 0x62F, kResearch = 0x637;

// Three empires and five stars. Empire 0: colonies at the stars 0 and 1, an outpost at 2. Empire 1: two at star 1.
// Empire 2: one at star 3. Two ships of empire 0 at star 4.
std::unique_ptr<TurnState> small_game() {
    auto s = std::make_unique<TurnState>();
    s->num_players = 3;
    s->num_stars = 5;
    s->num_colonies = 6;
    s->num_ships = 3;
    s->colonies.bytes().assign(s->colonies.bytes().size(), 0xFF);
    const auto colony = [&](int c, int owner, int star, bool outpost) {
        s->colonies.w8(c, 0, owner);
        s->colonies.w16(c, 2, c);
        s->colonies.w8(c, 6, outpost ? 1 : 0);
        s->colonies.w8(c, 0x0A, outpost ? 0 : 5);
        for (int b = 0; b < 49; ++b) {
            s->colonies.w8(c, 0x136 + b, 0);
        }
        s->planets.w8(c, 2, star);
    };
    colony(0, 0, 0, false);
    colony(1, 0, 1, false);
    colony(2, 0, 2, true);
    colony(3, 1, 1, false);
    colony(4, 1, 1, false);
    colony(5, 2, 3, false);
    s->colonies.w8(0, 0x136 + 7, 1);
    for (int n = 0; n < 3; ++n) {
        s->ships.w8(n, 0x63, 0);
        s->ships.w8(n, 0x64, n == 2 ? 1 : 0);  // the third one is on its way
        s->ships.w16(n, 0x65, 4);
        s->ships.w8(n, 0x10, n);
        s->ships.w8(n, 0x11, 0);
    }
    s->players.w32(0, kTreasury, 100);
    s->players.w16(0, kIncome, -4);
    s->players.w8(0, kTech + 40, 3);
    s->leaders.w8(3, 0x39, 1);
    s->leaders.w8(3, 0x3A, 0);
    return s;
}

MissionCondition is(Kind kind, int who = -1, std::int64_t amount = 1) {
    MissionCondition c;
    c.kind = kind;
    c.who = who;
    c.amount = amount;
    return c;
}
MissionCondition at_star(Kind kind, int who, int star, std::int64_t amount = 1) {
    MissionCondition c = is(kind, who, amount);
    c.star = star;
    return c;
}
MissionCondition numbered(Kind kind, int who, int number) {
    MissionCondition c = is(kind, who);
    c.number = number;
    return c;
}
MissionCondition between(Kind kind, int who, int whom, TreatyKind treaty = TreatyKind::non_aggression) {
    MissionCondition c = is(kind, who);
    c.whom = whom;
    c.treaty = treaty;
    return c;
}

bool now(const TurnState& s, const MissionCondition& c, const Mission& m = {}, const MissionState& state = {}) {
    return holds(s, m, state, c);
}

// A map that is won with 200 BC, held two turns, by turn 5.
Mission rich_map() {
    Mission m;
    m.variables = {{0, 1}, {0, 10}};
    m.goals.push_back({.when = is(Kind::treasury, 0, 200), .hold_turns = 2, .until_turn = 5, .points = 10});
    return m;
}

MissionStep next_turn(TurnState& s, const Mission& m, MissionState& state, UsualEnd usual = UsualEnd::none) {
    ++s.stardate;
    return evaluate_mission(s, m, state, usual);
}

}  // namespace

TEST_CASE("mission: stars, colonies, people, buildings and ships", "[sim][mission]") {
    const auto s = small_game();
    CHECK(now(*s, at_star(Kind::owns_star, 0, 0)));
    CHECK_FALSE(now(*s, at_star(Kind::owns_star, 0, 1)));  // the other empire has more there
    CHECK(now(*s, at_star(Kind::owns_star, 1, 1)));
    CHECK(now(*s, at_star(Kind::owns_star, 0, 2)));  // an outpost counts
    CHECK_FALSE(now(*s, at_star(Kind::owns_star, 0, 4)));
    CHECK_FALSE(now(*s, at_star(Kind::owns_star, 0, 99)));
    CHECK(now(*s, is(Kind::owns_systems, 0, 2)));
    CHECK_FALSE(now(*s, is(Kind::owns_systems, 0, 3)));
    CHECK(now(*s, is(Kind::colonies, 0, 2)));
    CHECK_FALSE(now(*s, is(Kind::colonies, 0, 3)));  // an outpost is no colony
    CHECK(now(*s, is(Kind::population, 0, 10)));
    CHECK_FALSE(now(*s, is(Kind::population, 0, 11)));
    CHECK(now(*s, numbered(Kind::building, 0, 7)));
    CHECK_FALSE(now(*s, numbered(Kind::building, 0, 8)));
    MissionCondition there = numbered(Kind::building, 0, 7);
    there.star = 1;
    CHECK_FALSE(now(*s, there));
    CHECK(now(*s, at_star(Kind::ships_at, 0, 4, 2)));
    CHECK_FALSE(now(*s, at_star(Kind::ships_at, 0, 4, 3)));  // one is on its way
    MissionCondition large = at_star(Kind::ships_at, 0, 4);
    large.hull = 1;
    CHECK(now(*s, large));
    large.hull = 2;
    CHECK_FALSE(now(*s, large));
}

TEST_CASE("mission: a star with as many colonies of two empires belongs to nobody", "[sim][mission]") {
    const auto s = small_game();
    s->colonies.w8(4, 0, 0xFF);
    CHECK_FALSE(now(*s, at_star(Kind::owns_star, 0, 1)));
    CHECK_FALSE(now(*s, at_star(Kind::owns_star, 1, 1)));
}

TEST_CASE("mission: money, technologies, leaders and marks", "[sim][mission]") {
    const auto s = small_game();
    CHECK(now(*s, is(Kind::treasury, 0, 100)));
    CHECK_FALSE(now(*s, is(Kind::treasury, 0, 101)));
    s->players.w32(0, kTreasury, -50);
    CHECK_FALSE(now(*s, is(Kind::treasury, 0, 0)));
    CHECK(now(*s, is(Kind::income, 0, -4)));
    CHECK_FALSE(now(*s, is(Kind::income, 0, -3)));
    CHECK(now(*s, numbered(Kind::technology, 0, 40)));
    CHECK_FALSE(now(*s, numbered(Kind::technology, 0, 41)));
    CHECK_FALSE(now(*s, numbered(Kind::technology, 0, 5000)));
    CHECK(now(*s, numbered(Kind::leader, 0, 3)));
    s->leaders.w8(3, 0x39, 4);  // only offered
    CHECK_FALSE(now(*s, numbered(Kind::leader, 0, 3)));
    CHECK_FALSE(now(*s, is(Kind::won_council, 0)));
    s->players.w8(0, 0x1F1, 1);
    s->players.w8(0, 0x1F0, 1);
    s->players.w8(0, 0x1EF, 1);
    CHECK(now(*s, is(Kind::won_council, 0)));
    CHECK(now(*s, is(Kind::beat_invaders, 0)));
    CHECK(now(*s, is(Kind::beat_guardian, 0)));
    CHECK_FALSE(now(*s, at_star(Kind::explored, 0, 4)));
    s->stars.set_mask(4, 0x33, 1);
    CHECK(now(*s, at_star(Kind::explored, 0, 4)));
}

TEST_CASE("mission: relations of two empires", "[sim][mission]") {
    const auto s = small_game();
    CHECK_FALSE(now(*s, between(Kind::contact, 0, 1)));
    s->players.w8_of(0, kContact, 1, 1);
    CHECK(now(*s, between(Kind::contact, 0, 1)));
    s->players.w8_of(0, kTreaty, 1, 1);
    CHECK(now(*s, between(Kind::treaty, 0, 1)));
    CHECK_FALSE(now(*s, between(Kind::treaty, 0, 1, TreatyKind::alliance)));
    s->players.w8_of(0, kTreaty, 1, 2);
    CHECK(now(*s, between(Kind::treaty, 0, 1, TreatyKind::alliance)));
    CHECK_FALSE(now(*s, between(Kind::war, 0, 1)));
    s->players.w8_of(0, kTreaty, 1, 5);
    CHECK(now(*s, between(Kind::war, 0, 1)));
    s->players.w8_of(0, kTrade, 1, 1);
    CHECK(now(*s, between(Kind::treaty, 0, 1, TreatyKind::trade)));
    CHECK_FALSE(now(*s, between(Kind::treaty, 0, 1, TreatyKind::research)));
    s->players.w8_of(0, kResearch, 1, 1);
    CHECK(now(*s, between(Kind::treaty, 0, 1, TreatyKind::research)));
    s->players.w8(1, kEliminated, 1);
    CHECK_FALSE(now(*s, between(Kind::war, 0, 1)));
    CHECK(now(*s, is(Kind::eliminated, 1)));
    CHECK_FALSE(now(*s, is(Kind::eliminated, 2)));
    CHECK_FALSE(now(*s, is(Kind::eliminated, 7)));  // no such empire on this map
}

TEST_CASE("mission: groups, variables, goals and the level", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.difficulty = 2;
    MissionState state = start_mission(m, {1, 50});
    CHECK(state.variables == std::vector<std::int64_t>{1, 10});  // kept inside the limits
    MissionCondition flag = is(Kind::flag);
    flag.index = 0;
    MissionCondition counter = is(Kind::counter, -1, 11);
    counter.index = 1;
    CHECK(now(*s, flag, m, state));
    CHECK_FALSE(now(*s, counter, m, state));
    MissionCondition both = is(Kind::all), one = is(Kind::any), no = is(Kind::negation);
    both.parts = one.parts = {flag, counter};
    no.parts = {counter};
    CHECK_FALSE(now(*s, both, m, state));
    CHECK(now(*s, one, m, state));
    CHECK(now(*s, no, m, state));
    MissionCondition goal = is(Kind::goal);
    goal.index = 0;
    CHECK_FALSE(now(*s, goal, m, state));
    goal.state = GoalState::open;
    CHECK(now(*s, goal, m, state));
    CHECK(now(*s, is(Kind::difficulty, -1, 2), m, state));
    CHECK_FALSE(now(*s, is(Kind::difficulty, -1, 1), m, state));
    CHECK_FALSE(now(*s, is(Kind::turn_reached), m, state));
    ++s->stardate;
    CHECK(now(*s, is(Kind::turn_reached), m, state));
    CHECK(condition_value(*s, m, state, is(Kind::treasury, 0, 200)) == 100);
}

TEST_CASE("mission: orders change what they say or nothing", "[sim][mission]") {
    const auto s = small_game();
    const Mission m = rich_map();
    MissionState state = start_mission(m, {});
    const auto before = s->players.bytes();
    const auto refused = [&](const CampaignOrder& order) {
        MissionStep step;
        const bool no = !apply_campaign_order(*s, m, state, order, &step).empty();
        return no && !step.game_changed && s->players.bytes() == before && state == start_mission(m, {});
    };
    CHECK(refused({.kind = Order::give_money, .who = 7, .amount = 5}));
    CHECK(refused({.kind = Order::reveal_star, .who = 0, .star = 72}));
    CHECK(refused({.kind = Order::set_flag, .index = 9, .amount = 1}));
    CHECK(refused({.kind = Order::show_goal, .index = -1}));
    CHECK(refused({.kind = Order::message}));
    CHECK(refused({.kind = Order::end_map}));
    s->players.w8(1, kEliminated, 1);
    CHECK_FALSE(apply_campaign_order(*s, m, state, {.kind = Order::give_money, .who = 1, .amount = 5}).empty());

    MissionStep step;
    const auto order = [&](const CampaignOrder& o) { return apply_campaign_order(*s, m, state, o, &step); };
    CHECK(order({.kind = Order::give_money, .who = 0, .amount = 50}).empty());
    CHECK(s->players.u32(0, kTreasury) == 150);
    CHECK(step.game_changed);
    CHECK(order({.kind = Order::give_money, .who = 0, .amount = -500}).empty());
    CHECK(s->players.u32(0, kTreasury) == 0);
    s->players.w32(0, kTreasury, -20);
    CHECK(order({.kind = Order::give_money, .who = 0, .amount = -5}).empty());
    CHECK(static_cast<std::int32_t>(s->players.u32(0, kTreasury)) == -20);  // a debt does not grow, nor vanish
    CHECK(order({.kind = Order::reveal_star, .who = 0, .star = 3}).empty());
    CHECK(s->stars.mask(3, 0x33) == 1);
    CHECK(order({.kind = Order::add, .index = 1, .amount = 99}).empty());
    CHECK(state.variables[1] == 10);
    CHECK(order({.kind = Order::end_goal, .index = 0, .state = GoalState::reached}).empty());
    CHECK_FALSE(order({.kind = Order::end_goal, .index = 0, .state = GoalState::failed}).empty());
    CHECK(order({.kind = Order::end_map, .text = "peace"}).empty());
    CHECK_FALSE(order({.kind = Order::end_map, .text = "war"}).empty());
    CHECK(state.result == "peace");
}

TEST_CASE("mission: a goal must hold so many turn ends in a row, and in time", "[sim][mission]") {
    const auto s = small_game();
    const Mission m = rich_map();
    MissionState state = start_mission(m, {});
    s->players.w32(0, kTreasury, 200);
    (void)begin_mission(*s, m, state);
    CHECK(state.goals[0].held == 0);  // goals count from the end of the first turn
    (void)next_turn(*s, m, state);
    CHECK(state.goals[0].held == 1);
    s->players.w32(0, kTreasury, 199);
    (void)next_turn(*s, m, state);
    CHECK(state.goals[0].held == 0);
    SECTION("reached in the last turn") {
        s->players.w32(0, kTreasury, 200);
        (void)next_turn(*s, m, state);
        (void)next_turn(*s, m, state);
        CHECK(state.result == kMissionWon);
        const MissionState at_end = state;
        CHECK(next_turn(*s, m, state).news.empty());  // nothing happens after the end
        CHECK(state == at_end);
    }
    SECTION("too late") {
        (void)next_turn(*s, m, state);
        (void)next_turn(*s, m, state);
        CHECK(state.result.empty());
        const MissionStep last = next_turn(*s, m, state);
        CHECK(state.goals[0].state == GoalState::failed);
        CHECK(state.result == kMissionLost);
        REQUIRE(last.news.size() == 1);
        CHECK(last.news[0].kind == MissionNews::Kind::goal_failed);
    }
}

TEST_CASE("mission: when victory and defeat fall together the victory counts", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.goals[0].hold_turns = 1;
    m.failures.push_back({.when = is(Kind::turn_reached, -1, 1)});
    MissionState state = start_mission(m, {});
    s->players.w32(0, kTreasury, 200);
    MissionState poor = state;
    (void)next_turn(*s, m, state);
    CHECK(state.result == kMissionWon);
    s->players.w32(0, kTreasury, 0);
    (void)evaluate_mission(*s, m, poor);
    CHECK(poor.result == kMissionLost);
}

TEST_CASE("mission: the end of the human's empire loses the map, the game's own victories only count when asked",
          "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.goals[0].until_turn = 0;
    MissionState state = start_mission(m, {});
    (void)next_turn(*s, m, state, UsualEnd::human_won);
    (void)next_turn(*s, m, state, UsualEnd::human_lost);
    CHECK(state.result.empty());
    m.usual_victory_wins = true;
    MissionState usual = state;
    (void)next_turn(*s, m, usual, UsualEnd::human_won);
    CHECK(usual.result == kMissionWon);
    usual = state;
    (void)next_turn(*s, m, usual, UsualEnd::human_lost);
    CHECK(usual.result == kMissionLost);
    m.usual_victory_wins = false;
    // A map whose script has ended (#159): they win it as well, and nobody loses it by them.
    m.usual_victory_too = true;
    usual = state;
    (void)next_turn(*s, m, usual, UsualEnd::human_lost);
    CHECK(usual.result.empty());
    (void)next_turn(*s, m, usual, UsualEnd::human_won);
    CHECK(usual.result == kMissionWon);
    m.usual_victory_too = false;
    s->players.w8(0, kEliminated, 1);
    (void)next_turn(*s, m, state);
    CHECK(state.result == kMissionLost);
}

TEST_CASE("mission: events come in their order, once or again after some turns", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.goals[0].until_turn = 0;
    m.at_start = {{.kind = Order::message, .text = "start"}};
    MissionCondition flag = is(Kind::flag);
    flag.index = 0;
    m.triggers.push_back({.when = flag, .then = {{.kind = Order::message, .text = "late"}}});
    m.triggers.push_back(
        {.when = is(Kind::turn_reached, -1, 1), .then = {{.kind = Order::set_flag, .index = 0, .amount = 1}}});
    m.triggers.push_back({.when = flag, .then = {{.kind = Order::message, .text = "same"}}});
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 2),
                          .repeat_every = 2,
                          .then = {{.kind = Order::add, .index = 1, .amount = 1}}});
    MissionState state = start_mission(m, {});
    const MissionStep start = begin_mission(*s, m, state);
    REQUIRE(start.news.size() == 1);
    CHECK(start.news[0].text == "start");
    const MissionStep first = next_turn(*s, m, state);
    REQUIRE(first.news.size() == 1);  // the event before the flag was set waits for the next turn
    CHECK(first.news[0].text == "same");
    const MissionStep second = next_turn(*s, m, state);
    REQUIRE(second.news.size() == 1);
    CHECK(second.news[0].text == "late");
    for (int i = 0; i < 4; ++i) {
        (void)next_turn(*s, m, state);
    }
    CHECK(state.variables[1] == 3);  // turns 2, 4 and 6
}

TEST_CASE("mission: an event can end the map with its own result, hidden goals are told when they show",
          "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.goals.push_back({.required = false, .hidden = true, .when = is(Kind::turn_reached, -1, 9)});
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 1), .then = {{.kind = Order::show_goal, .index = 1}}});
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 2), .then = {{.kind = Order::end_map, .text = "peace"}}});
    MissionState state = start_mission(m, {});
    CHECK_FALSE(state.goals[1].shown);
    const MissionStep first = next_turn(*s, m, state);
    REQUIRE(first.news.size() == 1);
    CHECK(first.news[0].kind == MissionNews::Kind::goal_shown);
    CHECK(state.goals[1].shown);
    (void)next_turn(*s, m, state);
    CHECK(state.result == "peace");
}

TEST_CASE("mission: one evaluation carries out a limited number of orders", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    for (int i = 0; i < 10; ++i) {
        m.triggers.push_back({.when = is(Kind::turn_reached, -1, 1),
                              .then = std::vector<CampaignOrder>(40, {.kind = Order::add, .index = 1, .amount = 0})});
    }
    MissionState state = start_mission(m, {});
    CHECK(next_turn(*s, m, state).dropped == 400 - kMissionOrdersPerTurn);
}

TEST_CASE("mission: a saved state must fit the map", "[sim][mission]") {
    const Mission m = rich_map();
    MissionState state = start_mission(m, {});
    CHECK(fits_mission(m, state));
    state.variables[1] = 11;
    CHECK_FALSE(fits_mission(m, state));
    state = start_mission(m, {});
    state.goals.clear();
    CHECK_FALSE(fits_mission(m, state));
}

TEST_CASE("mission: a goal that an event ends as reached has its effects, too", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.goals.push_back({.required = false,
                       .when = is(Kind::turn_reached, -1, 90),
                       .then = {{.kind = Order::give_money, .who = 0, .amount = 7}}});
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 1),
                          .then = {{.kind = Order::end_goal, .index = 1, .state = GoalState::reached}}});
    MissionState state = start_mission(m, {});
    const auto money = [&] { return s->players.u32(0, kTreasury); };
    const std::uint32_t before = money();
    (void)next_turn(*s, m, state);
    CHECK(state.goals[1].state == GoalState::reached);
    CHECK(money() == before + 7);
    (void)next_turn(*s, m, state);
    CHECK(money() == before + 7);  // once
}

TEST_CASE("mission: an event that ends the map waits for the end of the first turn (#1215)", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    m.goals.push_back({.required = false,
                       .when = is(Kind::turn_reached, -1, 90),
                       .then = {{.kind = Order::end_map, .text = "peace"}}});
    const CampaignOrder message{.kind = Order::message, .text = "hello"};
    CampaignOrder end{.kind = Order::end_map, .text = "peace"};
    if (GENERATE(false, true)) {  // by way of a goal
        end = {.kind = Order::end_goal, .index = 1, .state = GoalState::reached};
    }
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 0), .then = {message}});
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 0), .then = {message, end}});
    MissionState state = start_mission(m, {});
    const MissionStep first = begin_mission(*s, m, state, nullptr);
    CHECK(first.news.size() == 1);  // the other event has not happened at all
    CHECK(state.result.empty());
    CHECK(state.triggers[1].times == 0);
    (void)next_turn(*s, m, state);
    CHECK(state.result == "peace");
}

TEST_CASE("mission: goals that reach each other are looked at once before the first turn (#1215)", "[sim][mission]") {
    constexpr int kGoals = 12, kEach = 6;
    const auto s = small_game();
    Mission m;
    for (int g = 0; g < kGoals; ++g) {
        MissionGoal goal{.when = is(Kind::turn_reached, -1, 90)};
        for (int k = 1; k <= kEach; ++k) {
            goal.then.push_back({.kind = Order::end_goal, .index = (g + k) % kGoals, .state = GoalState::reached});
        }
        m.goals.push_back(goal);
    }
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 0),
                          .then = {{.kind = Order::end_goal, .index = 0, .state = GoalState::reached}}});
    MissionState state = start_mission(m, {});
    CHECK(openmoo2::test::worked_seconds_of([&] { (void)begin_mission(*s, m, state, nullptr); }) < 5.0);
    CHECK(state.result.empty());
    CHECK(state.triggers[0].times == 1);  // it does not end the map, so it happens at once
    CHECK(state.goals.back().state == GoalState::reached);
}

TEST_CASE("mission: the log names the order that was refused and says why (#1751)", "[sim][mission]") {
    const auto s = small_game();
    Mission m = rich_map();
    CampaignOrder present;
    present.kind = Order::give_technology;
    present.who = 7;  // no such empire
    present.number = 40;
    m.triggers.push_back({.when = is(Kind::turn_reached, -1, 1), .then = {present}});
    MissionState state = start_mission(m, {0, 5});
    CHECK(next_turn(*s, m, state).refused == 1);
    const auto lines = openmoo2::log::recent_lines();
    CHECK(std::ranges::any_of(lines, [](const std::string& line) {
        return line.find("not carried out") != std::string::npos &&
               line.find("give_technology who=7") != std::string::npos;
    }));
}

TEST_CASE("mission: a mark behind the last ship is no ship of a group (#3014)", "[sim][mission]") {
    const auto s = small_game();
    std::vector<std::uint32_t> marks(static_cast<std::size_t>(s->ships.count()) + 3, 0);
    marks[1] = ship_mark(0, false);
    marks.back() = ship_mark(0, false);
    s->ships.set_marks(marks);
    Mission m;
    m.groups = 1;
    for (const int star : {0, 4}) {
        CAPTURE(star);
        MissionCondition there = at_star(Kind::group_at, -1, star);
        there.index = 0;
        CHECK(now(*s, there, m) == (star == 4));
    }
    MissionCondition left = is(Kind::group_alive, -1, 2);
    left.index = 0;
    CHECK_FALSE(now(*s, left, m));  // two of them: there is one
    left.amount = 1;
    CHECK(now(*s, left, m));
}
