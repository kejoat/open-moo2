// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The run through a campaign (#620): links, points and medals, another attempt, the lines of a save.
#include "openmoo2/campaign/run.hpp"

#include <string>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/economy.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;

namespace {

std::shared_ptr<const Package> small_package(std::string json = test::small_campaign()) {
    const auto package = open_package(test::small_files(std::move(json)));
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    return *package;
}

// The state of the map after it ended with `result`, the required goal reached or not.
sim::MissionState ended(const Run& run, const sim::Mission& mission, std::string result, bool rich) {
    sim::MissionState state = start_map(run, mission);
    state.result = std::move(result);
    state.goals[0].state = state.result == "won" ? sim::GoalState::reached : sim::GoalState::failed;
    state.goals[1].state = rich ? sim::GoalState::reached : sim::GoalState::open;
    state.variables = {1, 9};
    return state;
}

}  // namespace

TEST_CASE("campaign run: a victory leads on with the variables, points and a medal", "[campaign][run]") {
    const auto package = small_package();
    const Station& first = *package->campaign.station("first");
    const Run run = start_run(*package, Level::normal, 99);
    CHECK(run.station == "first");
    CHECK(run.variables == std::vector<std::int64_t>{0, 5});
    const sim::Mission mission = make_mission(package->campaign, first.map, run.level);

    const sim::MissionState won = ended(run, mission, "won", true);
    const MapResult gold = judge_map(run, first, mission, won, 5);
    CHECK(gold.medal == Medal::gold);
    CHECK(gold.points == 100 + 40 + 2 * 5);
    CHECK(judge_map(run, first, mission, won, 10).medal == Medal::silver);
    CHECK(judge_map(run, first, mission, won, 11).medal == Medal::bronze);
    // Gold needs the optional goals that were shown.
    CHECK(judge_map(run, first, mission, ended(run, mission, "won", false), 5).medal == Medal::silver);

    const Run next = after_map(package->campaign, run, first, won, gold);
    CHECK(next.station == "good");
    CHECK(next.variables == std::vector<std::int64_t>{1, 9});
    REQUIRE(next.results.size() == 1);
    const Score score = score_of(next, package->campaign.station("good")->ending);
    CHECK(score.total == 150 + 50);
    CHECK(score.turns == 5);
}

TEST_CASE("campaign run: a defeat follows its link, or the map starts again without a trace", "[campaign][run]") {
    auto package = small_package();
    Run run = start_run(*package, Level::easy, 1);
    sim::Mission mission = make_mission(package->campaign, package->campaign.station("first")->map, run.level);
    sim::MissionState lost = ended(run, mission, "lost", true);
    MapResult result = judge_map(run, *package->campaign.station("first"), mission, lost, 3);
    CHECK(result.medal == Medal::none);
    CHECK(after_map(package->campaign, run, *package->campaign.station("first"), lost, result).station == "bad");

    // The link for everything is not for a defeat.
    package = small_package(test::with(test::small_campaign(),
                                       "{ \"on\": \"won\", \"to\": \"good\" }, { \"on\": \"lost\", \"to\": \"bad\" }",
                                       "{ \"to\": \"good\" }"));
    const Station& first = *package->campaign.station("first");
    run = start_run(*package, Level::easy, 1);
    const Run again = after_map(package->campaign, run, first, lost, judge_map(run, first, mission, lost, 3));
    CHECK(again.station == "first");
    CHECK(again.attempts == 2);
    CHECK(again.variables == run.variables);
    CHECK(again.results.empty());
    CHECK(next_station(package->campaign, first, "won", run.variables, run.level) == "good");
}

TEST_CASE("campaign run: the lowest level that was played decides the percentage", "[campaign][run]") {
    Run run;
    run.level = Level::hard;
    run.results = {{.station = "a", .result = "won", .points = 100, .level = Level::hard}};
    CHECK(score_of(run, Ending{}).total == 130);
    run.results.push_back({.station = "b", .result = "won", .points = 100, .level = Level::easy});
    CHECK(score_of(run, Ending{}).total == 160);
}

TEST_CASE("campaign run: the galaxy's seed is the author's, else the run's", "[campaign][run]") {
    const auto package = small_package();
    Station station = *package->campaign.station("first");
    Run run = start_run(*package, Level::normal, 99);
    CHECK(map_seed(run, station) == 7);
    station.map.seed.reset();
    const std::uint32_t seed = map_seed(run, station);
    CHECK(map_seed(run, station) == seed);
    run.seed = 100;
    CHECK(map_seed(run, station) != seed);
}

TEST_CASE("campaign run: the lines of a save give the same run and map back", "[campaign][run]") {
    const auto package = small_package();
    Run run = start_run(*package, Level::hard, 4000000000U);
    run.results.push_back(
        {.station = "x", .result = "won", .turns = 12, .attempts = 3, .points = 7, .medal = Medal::gold});
    const auto back = parse_run(run_lines(run));
    REQUIRE(back);
    CHECK(*back == run);

    sim::MissionState state;
    state.goals = {{.state = sim::GoalState::failed, .shown = false, .held = 4}, {}};
    state.failures_held = {2};
    state.triggers = {{.times = 1, .last_turn = 9}};
    state.variables = {-5, 7};
    state.groups = {3, 0};
    state.result = "peace";
    const auto map = parse_mission(mission_lines(state));
    REQUIRE(map);
    CHECK(*map == state);

    // So is the step of a guide (#1065).
    std::vector<std::string> guided = mission_lines(state);
    CHECK(*parse_guide_step(guided, 32) == 0);
    guided.push_back(guide_line(8));
    REQUIRE(parse_mission(guided));
    CHECK(*parse_mission(guided) == state);
    REQUIRE(parse_guide_step(guided, 32));
    CHECK(*parse_guide_step(guided, 32) == 8);
    CHECK(parse_guide_step(guided, 8));        // all of them are done
    CHECK_FALSE(parse_guide_step(guided, 7));  // more than the map has
    guided.push_back(guide_line(8));
    CHECK_FALSE(parse_guide_step(guided, 32));  // twice
    for (const std::string line : {"guide", "guide x", "guide -1", "guide 8 9", "guide 99999999999999999999"}) {
        CHECK_FALSE(parse_guide_step(std::vector<std::string>{line}, 32));
    }

    // Ship groups and locked treaties are lines of the same section (#621).
    const MapMarks marks{.ships = {0, 0, sim::ship_mark(1, true), sim::ship_mark(0, false)}, .players = {0, 35040}};
    std::vector<std::string> section = mission_lines(state);
    const std::vector<std::string> more = mark_lines(marks);
    CHECK(more == std::vector<std::string>{"ship 2 1 held", "ship 3 0 free", "treaty 0 1 35040"});
    section.insert(section.end(), more.begin(), more.end());
    REQUIRE(parse_mission(section));
    CHECK(*parse_mission(section) == state);
    REQUIRE(parse_marks(section, 2));
    CHECK(*parse_marks(section, 2) == marks);
    CHECK_FALSE(parse_marks(section, 1));  // a group the map does not have
    // An election alone in an old save leaves the treaty alone. A deferred declaration survives a round trip.
    section.push_back("council_war 1 0");
    REQUIRE(parse_mission(section));
    const auto pending = parse_marks(section, 2);
    REQUIRE(pending);
    CHECK(pending->players.at(sim::kCouncilWars + 1) == 1);
    auto expected = more;
    expected.push_back("council_war 1 0");
    CHECK(mark_lines(*pending) == expected);
    for (const std::string bad : {"council_war 1 0", "council_war 0 0", "council_war -1 1", "council_war 0 16",
                                  "council_war 2", "council_war 2 0 1"}) {
        auto wrong = section;
        wrong.push_back(bad);
        CHECK_FALSE(parse_marks(wrong, 2));
    }
    // A group can hold every ship of the largest game (#1382): the map of such a save is still read.
    MapMarks all;
    all.ships.assign(static_cast<std::size_t>(sim::kMostShipSlots), sim::ship_mark(1, true));
    std::vector<std::string> full = mission_lines(state);
    const std::vector<std::string> marked = mark_lines(all);
    REQUIRE(marked.size() == all.ships.size());
    full.insert(full.end(), marked.begin(), marked.end());
    REQUIRE(parse_mission(full));
    CHECK(*parse_mission(full) == state);
    REQUIRE(parse_marks(full, 2));
    CHECK(parse_marks(full, 2)->ships == all.ships);
    // The ships of raids, with and without a group, and the roads the story has closed (#2928).
    MapMarks raids;
    raids.ships = {sim::kShipRaidBit, 0, sim::ship_mark(1, true) | sim::kShipRaidBit, sim::ship_mark(0, false)};
    raids.players.resize(static_cast<std::size_t>(sim::kRoadTurns) + 1);
    raids.players.back() = 7;
    const std::vector<std::string> raid_lines = mark_lines(raids);
    CHECK(raid_lines == std::vector<std::string>{"raid 0", "ship 2 1 held", "raid 2", "ship 3 0 free", "roads 7"});
    REQUIRE(parse_mission(raid_lines));
    REQUIRE(parse_marks(raid_lines, 2));
    CHECK(*parse_marks(raid_lines, 2) == raids);
    CHECK(*parse_marks(std::vector<std::string>{"raid 2", "roads 7", "raid 0", "ship 3 0 free", "ship 2 1 held"}, 2) ==
          raids);  // in any order
    // Wars that wait, also that of the last empire, stand right before the closed roads (#2326): each keeps its line.
    MapMarks wars = raids;
    sim::RecordTable owing;
    sim::owe_council_war(owing, 1, 0);
    sim::owe_council_war(owing, sim::kLockRow - 1, 2);
    owing.set_mark(sim::kRoadTurns, 7);
    for (int k = 0; k <= sim::kRoadTurns; ++k) {
        wars.players[static_cast<std::size_t>(k)] = owing.mark(k);
    }
    std::vector<std::string> war_lines = raid_lines;
    war_lines.insert(war_lines.end() - 1, {"council_war 1 0", "council_war 15 2"});
    CHECK(mark_lines(wars) == war_lines);
    REQUIRE(parse_mission(war_lines));
    REQUIRE(parse_marks(war_lines, 2));
    CHECK(*parse_marks(war_lines, 2) == wars);
    for (std::uint32_t& mark : all.ships) {
        mark |= sim::kShipRaidBit;
    }
    std::vector<std::string> both = mission_lines(state);
    const std::vector<std::string> doubled = mark_lines(all);
    both.insert(both.end(), doubled.begin(), doubled.end());
    REQUIRE(parse_mission(both));
    CHECK(parse_marks(both, 2)->ships == all.ships);
    for (const std::string line :
         {"raid", "raid -1", "raid 2000", "raid x", "raid 1 2", "roads", "roads 0", "roads 101", "roads 5 5"}) {
        CHECK_FALSE(parse_marks(std::vector<std::string>{line}, 2));
    }
    for (const std::string line : {"ship 2000 0 held", "ship -1 0 held", "ship 2 0 loose", "ship 2 0", "treaty 0 16 5",
                                   "treaty 0 1 0", "treaty 0 1 99999999999"}) {
        CHECK_FALSE(parse_marks(std::vector<std::string>{line}, 2));
    }

    for (const std::vector<std::string>& lines : {std::vector<std::string>{},
                                                  {"campaign a 1.0.0"},
                                                  {"seed -1"},
                                                  {"level brave"},
                                                  {"nonsense"},
                                                  {"variable x"}}) {
        CHECK_FALSE(parse_run(lines));
    }
    for (const std::vector<std::string>& lines : std::vector<std::vector<std::string>>{{"goal open 2 0"},
                                                                                       {"goal closed 1 0"},
                                                                                       {"failure -1"},
                                                                                       {"event 1"},
                                                                                       {"result"},
                                                                                       {"result a", "result b"}}) {
        CHECK_FALSE(parse_mission(lines));
    }
}

TEST_CASE("campaign run: an end of the author's own gives no medal and no points for speed (#1576)",
          "[campaign][run]") {
    const auto package = small_package();
    const Station& first = *package->campaign.station("first");
    const Run run = start_run(*package, Level::normal, 99);
    const sim::Mission mission = make_mission(package->campaign, first.map, run.level);
    for (const std::string result : {"fled", "peace"}) {
        const MapResult out = judge_map(run, first, mission, ended(run, mission, result, true), 3);
        CHECK(out.medal == Medal::none);
        CHECK(out.points == 40);  // of the goal that was reached
        CHECK(out.turns == 3);
    }
}

TEST_CASE("campaign run: which ships came along stands beside the lines an older program reads (#2885)",
          "[campaign][bag]") {
    const Run run{.station = "first", .attempts = 2};
    std::vector<std::uint32_t> ships(8);
    ships[2] = sim::ship_mark(0, false);
    ships[5] = sim::kShipBroughtBit;
    ships[7] = sim::ship_mark(1, true) | sim::kShipBroughtBit;
    CHECK(mark_lines({.ships = ships, .players = {}}) == std::vector<std::string>{"ship 2 0 free", "ship 7 1 held"});
    CHECK(more_lines(run, {}, nullptr).empty());  // 0.169 drops that section at a line it does not know
    const auto lines = came_lines(run, ships);
    CHECK(lines == std::vector<std::string>{"map first 2 0", "ship 5", "ship 7"});
    CHECK(parse_came(lines, run) == std::vector<int>{5, 7});
    CHECK(came_lines(run, {1, 2}).empty());
    for (const char* const wrong : {"ship 7", "ship 6", "ship -1", "ship 2000000", "ship", "ship x", "hired 0 1"}) {
        CAPTURE(wrong);
        auto more = lines;
        more.emplace_back(wrong);
        CHECK(parse_came(more, run).empty());
    }
    Run other = run;
    ++other.attempts;
    CHECK(parse_came(lines, other).empty());
}
