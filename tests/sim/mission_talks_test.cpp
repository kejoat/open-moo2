// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the player answers in a scene of a campaign (#2101): which answers there are, what they do at once, how a talk
// goes on and that it always ends; the conditions that ask how long something is ago; playing on after the victory.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/sim/mission.hpp"

using namespace openmoo2::sim;

namespace {

constexpr int kTreasury = 0x32, kEliminated = 0x24;

CampaignOrder show(int scene) {
    return {.kind = CampaignOrderKind::show_scene, .index = scene};
}
CampaignOrder flag(int index, std::int64_t value = 1) {
    return {.kind = CampaignOrderKind::set_flag, .index = index, .amount = value};
}
MissionCondition from_turn(std::int64_t turn) {
    return {.kind = ConditionKind::turn_reached, .amount = turn};
}
MissionCondition is_set(int index) {
    return {.kind = ConditionKind::flag, .index = index};
}
std::unique_ptr<TurnState> game_at_start() {
    auto game = std::make_unique<TurnState>();
    game->num_players = 3;
    game->players = RecordTable(3, 0xEA9);
    game->stardate = 35000;
    return game;
}

// Scene 0 asks with four answers: 0 `again`; 1 costs money and leads to scene 1; 2 needs flag 1; 3 ends the talk.
// Scene 1 asks with one answer, scene 2 is only told.
Mission talks() {
    Mission mission;
    mission.scenes = 3;
    mission.variables = {{}, {}, {}};
    mission.talks.resize(3);
    mission.talks[0].speakers = {1};
    mission.talks[0].answers = {
        {.again = true, .then = {flag(0)}},
        {.needs = {{.kind = ConditionKind::treasury, .who = 0, .amount = 50}},
         .to = 1,
         .then = {{.kind = CampaignOrderKind::give_money, .who = 0, .amount = -50}}},
        {.needs = {is_set(1)}},
        {.then = {flag(2)}},
    };
    mission.talks[1].answers = {{}};
    mission.triggers.push_back({.when = from_turn(1), .then = {show(0), show(2)}});
    return mission;
}

struct Play {
    Mission mission;
    std::unique_ptr<TurnState> game = game_at_start();
    MissionState state{};
    MissionStep step{};

    explicit Play(Mission m) : mission(std::move(m)), state(start_mission(mission, {})) {
        (void)begin_mission(*game, mission, state);
    }
    MissionStep turn(UsualEnd usual = UsualEnd::none) {
        ++game->stardate;
        return evaluate_mission(*game, mission, state, usual);
    }
    std::string answer(int scene, int which) {
        return answer_scene(*game, mission, state, scene, which, step, nullptr);
    }
};

}  // namespace

TEST_CASE("mission talks: an answer is carried out at once; the question comes back, goes on or ends", "[sim]") {
    Play p{talks()};
    CHECK_FALSE(question_waits(p.mission, p.state));
    (void)p.turn();
    REQUIRE(question_waits(p.mission, p.state));
    p.game->players.w32(0, kTreasury, 60);
    // The first one asks: heard so far, but it stays.
    scene_heard(p.mission, p.state);
    CHECK(p.state.scenes.front() == WaitingScene{.scene = 0, .turn = 1});
    // `again`: the reply is told, then it asks once more, without this answer.
    REQUIRE(p.answer(0, 0).empty());
    CHECK(p.state.variables[0] == 1);
    CHECK(p.state.scenes.front() == WaitingScene{.scene = 0, .turn = 1, .used = 1, .reply = 0});
    CHECK(question_waits(p.mission, p.state));
    CHECK(fits_mission(p.mission, p.state));
    CHECK(p.answer(0, 3) == "answer 3 of scene 0 was given already");  // the reply comes first
    scene_heard(p.mission, p.state);
    CHECK(p.state.scenes.front() == WaitingScene{.scene = 0, .turn = 1, .used = 1});
    CHECK(p.answer(0, 0) == "answer 0 of scene 0 was given already");
    // `to`: the money goes now, and the next scene stands right behind this one, before the one that waited.
    REQUIRE(p.answer(0, 1).empty());
    CHECK(p.game->players.u32(0, kTreasury) == 10);
    CHECK(p.step.game_changed);
    CHECK(p.step.journal.size() == 1);
    REQUIRE(p.state.scenes.size() == 3);
    CHECK(p.state.scenes[1] == WaitingScene{.scene = 1, .turn = 1});
    scene_heard(p.mission, p.state);
    CHECK(p.state.scenes.front().scene == 1);
    CHECK(p.state.scenes.size() == 2);
    REQUIRE(p.answer(1, 0).empty());
    CHECK_FALSE(question_waits(p.mission, p.state));  // only its reply is left
    scene_heard(p.mission, p.state);
    scene_heard(p.mission, p.state);
    CHECK(p.state.scenes.empty());
}

TEST_CASE("mission talks: what cannot be answered is refused and changes nothing", "[sim]") {
    Play p{talks()};
    CHECK(p.answer(0, 0) == "scene 0 does not wait for an answer");
    (void)p.turn();
    const MissionState before = p.state;
    CHECK(p.answer(0, 4) == "scene 0 has no answer 4");
    CHECK(p.answer(0, -1) == "scene 0 has no answer -1");
    CHECK(p.answer(2, 0) == "scene 2 does not wait for an answer");  // it is only told
    CHECK(p.answer(7, 0) == "scene 7 does not wait for an answer");
    CHECK(p.answer(0, 1) == "answer 1 of scene 0 is closed");  // no money
    CHECK(p.answer(0, 2) == "answer 2 of scene 0 is closed");
    CHECK(p.state == before);
    CHECK(p.step.journal.empty());
    p.state.variables[1] = 1;
    CHECK(p.answer(0, 2).empty());
    CHECK(answer_text(0, 3, 1) == "campaign_answer 0 3 1");
}

TEST_CASE("mission talks: without anybody there the first open answer that ends the talk counts", "[sim]") {
    Play p{talks()};
    (void)p.turn();
    CHECK(answer_by_itself(*p.game, p.mission, p.state, 0) == 3);
    p.state.variables[1] = 1;
    CHECK(answer_by_itself(*p.game, p.mission, p.state, 0) == 2);
    p.game->players.w32(0, kTreasury, 50);
    CHECK(answer_by_itself(*p.game, p.mission, p.state, 0) == 1);
    CHECK(answer_by_itself(*p.game, p.mission, p.state, 2) == -1);
}

TEST_CASE("mission talks: a jump back in made-up rules is not taken, so a talk ends", "[sim]") {
    Mission mission = talks();
    mission.talks[1].answers = {{.to = 0}};
    Play p{std::move(mission)};
    (void)p.turn();
    p.state.scenes = {{.scene = 1, .turn = 1}};
    REQUIRE(p.answer(1, 0).empty());
    CHECK(p.state.scenes.size() == 1);
    scene_heard(p.mission, p.state);
    CHECK(p.state.scenes.empty());
}

TEST_CASE("mission talks: nobody waits for an answer to an empire that is gone", "[sim]") {
    Play p{talks()};
    (void)p.turn();
    REQUIRE(question_waits(p.mission, p.state));
    p.game->players.w8(1, kEliminated, 1);
    (void)p.turn();
    CHECK_FALSE(question_waits(p.mission, p.state));
    REQUIRE(p.state.scenes.size() == 1);
    CHECK(p.state.scenes.front().scene == 2);  // what is only told stays
}

TEST_CASE("mission talks: a scene before the briefing waits first, and so does the one its answer leads to", "[sim]") {
    Mission mission = talks();
    mission.triggers.clear();
    mission.first_scene = 0;
    mission.at_start = {show(2)};
    Play p{std::move(mission)};
    REQUIRE(p.state.scenes.size() == 2);
    CHECK(p.state.scenes[0] == WaitingScene{.scene = 0, .before = true});
    CHECK_FALSE(p.state.scenes[1].before);
    p.game->players.w32(0, kTreasury, 50);
    REQUIRE(p.answer(0, 1).empty());
    CHECK(p.state.scenes[1] == WaitingScene{.scene = 1, .before = true});
}

TEST_CASE("mission talks: the variables of the briefing are those behind the last scene before it (#2365)", "[sim]") {
    Mission mission = talks();
    mission.variables = {{.max = 1}, {.max = 1}, {.max = 1}};
    mission.triggers = {{.when = from_turn(1), .then = {flag(1)}}};
    mission.first_scene = 0;
    mission.at_start = {show(2)};
    Play p{mission};
    REQUIRE(p.answer(0, 0).empty());  // `again`
    scene_heard(p.mission, p.state);
    CHECK(p.state.briefed.empty());  // it still asks
    REQUIRE(p.answer(0, 3).empty());
    scene_heard(p.mission, p.state);
    REQUIRE(p.state.briefed == std::vector<std::int64_t>{1, 0, 1});
    scene_heard(p.mission, p.state);  // the one behind the briefing
    (void)p.turn();
    CHECK(p.state.variables == std::vector<std::int64_t>{1, 1, 1});
    REQUIRE(p.state.briefed == std::vector<std::int64_t>{1, 0, 1});
    CHECK(fits_mission(p.mission, p.state));
    p.state.briefed.pop_back();
    CHECK_FALSE(fits_mission(p.mission, p.state));
    // Without a scene before the briefing nothing is kept.
    mission.first_scene = -1;
    Play plain{mission};
    (void)plain.turn();
    CHECK(plain.state.briefed.empty());
}

TEST_CASE("mission talks: a state that no play makes does not fit", "[sim]") {
    Play p{talks()};
    const auto fits = [&](WaitingScene scene) {
        MissionState state = p.state;
        state.scenes = {scene};
        return fits_mission(p.mission, state);
    };
    CHECK(fits({.scene = 0, .used = 1}));
    CHECK(fits({.scene = 0, .used = 8, .reply = 3}));
    CHECK(fits({.scene = 0, .used = 9, .reply = 3}));
    CHECK_FALSE(fits({.scene = 0, .used = 8}));              // an answer that ends the talk, and it still asks
    CHECK_FALSE(fits({.scene = 0, .used = 16}));             // there are four
    CHECK_FALSE(fits({.scene = 0, .used = 1, .reply = 3}));  // a reply to what was not said
    CHECK_FALSE(fits({.scene = 0, .used = 8, .reply = 4}));
    CHECK_FALSE(fits({.scene = 2, .used = 1, .reply = 0}));  // nothing is asked there
    MissionState offered = p.state;
    offered.play_on = PlayOn::offered;
    CHECK_FALSE(fits_mission(p.mission, offered));  // only a won map is
    offered.result = kMissionWon;
    CHECK(fits_mission(p.mission, offered));
}

TEST_CASE("mission: how many turns ago an event, a goal and a scene were", "[sim]") {
    Mission mission;
    mission.scenes = 2;
    mission.variables = {{}, {}, {}, {}};
    mission.turns_kept = true;
    mission.goals.push_back({.required = false, .when = from_turn(2)});
    mission.triggers.push_back({.when = from_turn(1), .then = {show(1)}});
    for (int k = 0; k < 3; ++k) {
        constexpr ConditionKind kKinds[] = {ConditionKind::since_event, ConditionKind::since_goal,
                                            ConditionKind::since_scene};
        mission.triggers.push_back({.when = {.kind = kKinds[k],
                                             .index = k == 0   ? 0
                                                      : k == 1 ? 0
                                                               : 1,
                                             .amount = 2},
                                    .then = {flag(k)}});
    }
    mission.triggers.push_back(
        {.when = {.kind = ConditionKind::since_event, .index = 0, .amount = 0}, .then = {flag(3)}});
    Play p{std::move(mission)};
    using Flags = std::vector<std::int64_t>;
    CHECK(p.state.variables == Flags{0, 0, 0, 0});  // never is not 0 turns ago
    (void)p.turn();
    CHECK(p.state.variables == Flags{0, 0, 0, 1});
    CHECK(p.state.scene_turns == Flags{-1, 1});
    (void)p.turn();
    CHECK(p.state.variables == Flags{0, 0, 0, 1});
    CHECK(p.state.goal_turns == Flags{2});
    (void)p.turn();
    CHECK(p.state.variables == Flags{1, 0, 1, 1});
    (void)p.turn();
    CHECK(p.state.variables == Flags{1, 1, 1, 1});
    CHECK(fits_mission(p.mission, p.state));
}

TEST_CASE("mission: whom the player has talked to counts until the turn has ended", "[sim]") {
    Mission mission;
    mission.variables = {{}};
    mission.asks_kept = true;
    mission.triggers.push_back({.when = {.kind = ConditionKind::asked_for, .who = 0, .whom = 2}, .then = {flag(0)}});
    Play p{std::move(mission)};
    note_talk(p.mission, p.state, 1);
    (void)p.turn();
    CHECK(p.state.variables[0] == 0);
    CHECK(p.state.asked == 0);
    note_talk(p.mission, p.state, 2);
    note_talk(p.mission, p.state, -1);
    note_talk(p.mission, p.state, 99);
    (void)p.turn();
    CHECK(p.state.variables[0] == 1);
    Play other{Mission{}};
    note_talk(other.mission, other.state, 1);  // no condition asks for it: nothing is kept, nothing is saved
    CHECK(other.state.asked == 0);
}

TEST_CASE("mission: after the victory the player may play on, and nothing takes the victory away", "[sim]") {
    Mission mission;
    mission.variables = {{}};
    mission.goals.push_back({.when = from_turn(1)});
    mission.goals.push_back({.required = false, .when = is_set(0)});
    mission.failures.push_back({.when = from_turn(3)});
    // Nothing else is open: no question.
    {
        Mission alone = mission;
        alone.goals.pop_back();
        Play p{std::move(alone)};
        (void)p.turn();
        CHECK(p.state.result == kMissionWon);
        CHECK(p.state.play_on == PlayOn::none);
        CHECK_FALSE(play_on(p.state, 1));
        CHECK_FALSE(go_on(p.state));
    }
    // One the player has not seen yet does not count.
    {
        Mission hidden = mission;
        hidden.goals[1].hidden = true;
        Play p{std::move(hidden)};
        (void)p.turn();
        CHECK(p.state.play_on == PlayOn::none);
    }
    Play p{mission};
    (void)p.turn();
    CHECK(p.state.result == kMissionWon);
    REQUIRE(p.state.play_on == PlayOn::offered);
    REQUIRE(play_on(p.state, 1));
    CHECK(p.state.result.empty());
    CHECK(p.state.won_turn == 1);
    (void)p.turn();
    CHECK(p.state.result.empty());
    SECTION("the last goal that was open ends it") {
        p.state.variables[0] = 1;
        (void)p.turn();
        CHECK(p.state.goals[1].state == GoalState::reached);
        CHECK(p.state.result == kMissionWon);
        CHECK(p.state.play_on == PlayOn::chosen);  // it does not ask once more
    }
    SECTION("a defeat is none") {
        (void)p.turn();
        CHECK(p.state.result == kMissionWon);
    }
    SECTION("not even the end of the own empire") {
        p.game->players.w8(0, kEliminated, 1);
        (void)p.turn(UsualEnd::human_lost);
        CHECK(p.state.result == kMissionWon);
    }
    SECTION("nor an end that an event names") {
        CHECK(apply_campaign_order(*p.game, p.mission, p.state,
                                   {.kind = CampaignOrderKind::end_map, .text = std::string{kMissionLost}})
                  .empty());
        CHECK(p.state.result == kMissionWon);
    }
    SECTION("the player goes on with the story when he likes") {
        CHECK(go_on(p.state));
        CHECK(p.state.result == kMissionWon);
        CHECK_FALSE(go_on(p.state));
    }
}
