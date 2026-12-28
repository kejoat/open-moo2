// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A scene of a campaign that an event shows (#1937): it waits from a fixed moment of the turn until it was heard, and
// changes nothing of the game.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

#include "openmoo2/sim/mission.hpp"

using namespace openmoo2::sim;

namespace {

CampaignOrder show(int scene) {
    return {.kind = CampaignOrderKind::show_scene, .index = scene};
}
MissionCondition from_turn(std::int64_t turn) {
    return {.kind = ConditionKind::turn_reached, .amount = turn};
}
std::unique_ptr<TurnState> game_at_start() {
    auto game = std::make_unique<TurnState>();
    game->num_players = 2;
    game->stardate = 35000;
    return game;
}

}  // namespace

TEST_CASE("mission scenes: they wait in the order of the events, each once, with the turn that asked", "[sim]") {
    Mission mission;
    mission.scenes = 3;
    mission.at_start = {show(2)};
    mission.triggers.push_back({.when = from_turn(1), .repeat_every = 1, .then = {show(1), show(0)}});
    auto game = game_at_start();
    MissionState state = start_mission(mission, {});
    const std::uint32_t seed = game->rng.seed();
    (void)begin_mission(*game, mission, state);
    CHECK(state.scenes == std::vector<WaitingScene>{{.scene = 2, .turn = 0}});
    ++game->stardate;
    const MissionStep step = evaluate_mission(*game, mission, state);
    CHECK_FALSE(step.game_changed);
    CHECK(step.journal.empty());
    CHECK(step.refused == 0);
    CHECK(game->rng.seed() == seed);
    const std::vector<WaitingScene> three{{.scene = 2, .turn = 0}, {.scene = 1, .turn = 1}, {.scene = 0, .turn = 1}};
    CHECK(state.scenes == three);
    // Nobody has listened: the same event does not let it wait twice.
    ++game->stardate;
    (void)evaluate_mission(*game, mission, state);
    CHECK(state.scenes == three);
    CHECK(fits_mission(mission, state));
    // Heard: the next one is first, and the event of the next turn may show it again.
    scene_heard(mission, state);
    scene_heard(mission, state);
    CHECK(state.scenes == std::vector<WaitingScene>{{.scene = 0, .turn = 1}});
    ++game->stardate;
    (void)evaluate_mission(*game, mission, state);
    CHECK(state.scenes == std::vector<WaitingScene>{{.scene = 0, .turn = 1}, {.scene = 1, .turn = 3}});
    state.scenes.clear();
    scene_heard(mission, state);  // nobody waits: nothing happens
    CHECK(state.scenes.empty());
}

TEST_CASE("mission scenes: one the campaign does not have is refused, and says so", "[sim]") {
    Mission mission;
    mission.scenes = 1;
    auto game = game_at_start();
    MissionState state = start_mission(mission, {});
    CHECK(apply_campaign_order(*game, mission, state, show(1)) == "there is no scene 1");
    CHECK_FALSE(apply_campaign_order(*game, mission, state, show(-1)).empty());
    CHECK(state.scenes.empty());
    CHECK(campaign_order_text(show(0)).starts_with("campaign show_scene "));
    CHECK(campaign_order_text({.kind = CampaignOrderKind::remove_ships}).starts_with("campaign remove_ships "));
}

TEST_CASE("mission scenes: a scene of the turn that ends the map still waits", "[sim]") {
    Mission mission;
    mission.scenes = 1;
    mission.triggers.push_back(
        {.when = from_turn(1),
         .then = {{.kind = CampaignOrderKind::end_map, .text = std::string{kMissionWon}}, show(0)}});
    auto game = game_at_start();
    MissionState state = start_mission(mission, {});
    ++game->stardate;
    (void)evaluate_mission(*game, mission, state);
    CHECK(state.result == kMissionWon);
    CHECK(state.scenes.size() == 1);
}
