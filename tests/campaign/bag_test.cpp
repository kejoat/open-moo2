// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What comes along (#2488) in the author's file and in a run: "bring" with every mistake, the warning for a map that
// nothing comes before, the lines of a save and of the file of a run, and that a campaign without it stays as it was.
#include "openmoo2/campaign/bag.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/economy.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;

namespace {

bool has(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}

// Two maps behind each other; into the second one comes what `bring` says ("" = the word is not there).
std::string two_maps(const std::string& bring) {
    std::string json = test::with(test::small_campaign(), "\"to\": \"good\"", "\"to\": \"second\"");
    return test::with(json, "{ \"id\": \"good\"",
                      R"({ "id": "second", "kind": "map", "title": "first.title",
"galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
)" + (bring.empty() ? bring : "\"bring\": " + bring + ",\n") +
                          R"("goals": [{ "id": "go", "need": "required", "when": { "is": "turn_reached", "turn": 5 } }],
"links": [{ "on": "won", "to": "good" }] },
{ "id": "good")");
}

std::shared_ptr<const Package> package_of(const std::string& json) {
    const auto package = open_package(test::small_files(json));
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    return *package;
}

const Bag kFull{.money = 250,
                .technologies = {3, 17, 211},
                .fields = {1, 73},
                .levels = {{75, 3}, {82, 255}},
                .leaders = {{0, 0}, {12, 340}, {66, 30'000}}};

}  // namespace

TEST_CASE("campaign bag: \"bring\" is read with a number or one for each level (#2488)", "[campaign][bag]") {
    const auto package = package_of(two_maps(
        R"({ "money": { "percent": 50, "max": { "easy": 300, "normal": 200, "hard": 100 }, "at_least": 20 }, "technologies": { "max_cost": 400 }, "leaders": { "choose": 2 } })"));
    REQUIRE(package->warnings.size() == 1);  // only that these texts have no German file
    CHECK(package->warnings[0].fault == Fault::language_missing);
    CHECK(fills_bag(package->campaign));
    const Bring& all = package->campaign.station("second")->map.bring;
    REQUIRE(all.money);
    CHECK(all.money->percent == 50);
    CHECK(all.money->max.at(Level::hard) == 100);
    CHECK(all.money->at_least.at(Level::easy) == 20);
    REQUIRE((all.technologies && all.technologies->max_cost));
    CHECK(all.technologies->max_cost->at(Level::normal) == 400);
    REQUIRE((all.leaders && all.leaders->choose));
    CHECK(all.leaders->choose->at(Level::normal) == 2);

    // What is left out has no limit; what is not named does not come.
    const Bring open = package_of(two_maps(R"({ "money": {}, "leaders": {} })"))->campaign.station("second")->map.bring;
    REQUIRE((open.money && open.leaders));
    CHECK(open.money->percent == 100);
    CHECK(open.money->max.at(Level::normal) == kMaxNumber);
    CHECK(open.money->at_least.at(Level::normal) == 0);
    CHECK_FALSE(open.leaders->choose);
    // The progress of the research comes with the technologies, unless the author says otherwise.
    CHECK(all.technologies->progress);
    for (const auto& [word, kept] : {std::pair{"kept", true}, std::pair{"reset", false}}) {
        const auto said = package_of(two_maps(std::string{R"({ "technologies": { "progress": ")"} + word + "\" } }"));
        CHECK(said->campaign.station("second")->map.bring.technologies->progress == kept);
    }
    CHECK_FALSE(open.technologies);
    CHECK_FALSE(fills_bag(package_of(two_maps("{}"))->campaign));
    CHECK_FALSE(fills_bag(package_of(two_maps(""))->campaign));
}

TEST_CASE("campaign bag: every mistake in \"bring\" is a sentence with its line (#2488)", "[campaign][bag]") {
    struct Case {
        std::string bring;
        std::string_view en, de;
    };
    for (const Case& c : std::vector<Case>{
             {"5", "\"bring\" must stand in brackets", "\"bring\" muss in Klammern"},
             {R"({ "gold": {} })", "\"bring\" does not know \"gold\"", "\"bring\" kennt \"gold\" nicht"},
             {R"({ "money": 100 })", "\"money\" in \"bring\" must stand in brackets", "muss in Klammern"},
             {R"({ "money": { "percent": 101 } })", "from 0 to 100", "von 0 bis 100"},
             {R"({ "money": { "percent": -1 } })", "from 0 to 100", "von 0 bis 100"},
             {R"({ "money": { "max": -1 } })", "from 0 to 1000000000", "von 0 bis 1000000000"},
             {R"({ "money": { "max": 1000000001 } })", "from 0 to 1000000000", "von 0 bis 1000000000"},
             {R"({ "money": { "max": { "easy": 1, "normal": 2 } } })", "needs \"hard\"", "braucht \"hard\""},
             {R"({ "money": { "at_least": 11, "max": 10 } })", "\"at_least\" (11) is more than \"max\" (10)",
              "\"at_least\" (11) ist mehr als \"max\" (10)"},
             {R"({ "money": { "at_least": 10, "max": { "easy": 30, "normal": 20, "hard": 9 } } })",
              "\"at_least\" (10) is more than \"max\" (9)", "ist mehr als \"max\" (9)"},
             {R"({ "money": { "most": 5 } })", "does not know \"most\"", "kennt \"most\" nicht"},
             {R"({ "technologies": { "max_cost": "all" } })", "without quotation marks", "ohne Anführungszeichen"},
             {R"({ "technologies": { "progress": true } })", "must be one of kept, reset", "kann kept, reset sein"},
             {R"({ "technologies": true })", "must stand in brackets", "muss in Klammern"},
             {R"({ "leaders": { "choose": 68 } })", "from 0 to 67", "von 0 bis 67"},
             {R"({ "leaders": { "max": 2 } })", "does not know \"max\"", "kennt \"max\" nicht"},
             {R"({ "ships": { "choose": 501 } })", "from 0 to 500", "von 0 bis 500"},
             {R"({ "ships": { "max_hull": 6 } })", "from 0 to 5", "von 0 bis 5"},
             {R"({ "ships": { "at_least": 1 } })", "reserve", "reserve"},
             {R"({ "ships": { "choose": 0, "at_least": 1 } })", "choose", "choose"},
             {R"({ "race_picks": true })", "cannot play that yet: \"race_picks\" of \"bring\"", "\"race_picks\""},
             {R"({ "relations": true })", "cannot play that yet: \"relations\" of \"bring\"", "\"relations\""},
         }) {
        const ReadResult read = read_campaign(two_maps(c.bring));
        INFO(c.bring << "\n" << sentences_of(read.problems) << "\n" << sentences_of(read.problems, true));
        CHECK_FALSE(read.campaign);
        REQUIRE(read.problems.size() == 1);
        CHECK(has(read.problems[0].text, c.en));
        CHECK(has(read.problems[0].text_de, c.de));
        CHECK(read.problems[0].line > 0);
        CHECK(read.problems[0].station == "second");
    }
    // The same amount twice is no mistake, and one mistake about three levels is told once.
    CHECK(read_campaign(two_maps(R"({ "money": { "at_least": 10, "max": 10 } })")).campaign);
    CHECK(read_campaign(two_maps(R"({ "money": { "at_least": 5, "max": 1 } })")).problems.size() == 1);
}

TEST_CASE("campaign fleet: the reserve is a design on this map and arrivals form a group", "[campaign][bag]") {
    const auto json = test::with(two_maps(R"({"ships":{"choose":{"easy":500,"normal":3,"hard":1},
        "at_least":1,"reserve":"escort","max_hull":1,"group":"veterans"},"designs":true})"),
                                 R"("id": "second",)", R"("id": "second", "designs":[{"id":"escort","hull":1}],
        "at_start":[{"do":"remove_group","group":"veterans"}],)");
    const auto read = read_campaign(json);
    INFO(sentences_of(read.problems));
    REQUIRE(read.campaign);
    const auto& map = read.campaign->station("second")->map;
    REQUIRE(map.bring.ships);
    CHECK(map.bring.designs);
    CHECK(map.bring.ships->choose.at(Level::hard) == 1);
    CHECK(map.bring.ships->choose.at(Level::easy) == 500);
    CHECK(ship_groups(map) == std::vector<std::string>{"veterans"});
    const auto mission = make_mission(*read.campaign, map, Level::normal);
    CHECK(mission.reserve_design == 0);
    CHECK(mission.arrival_group == 0);
    REQUIRE_FALSE(mission.at_start.empty());
    CHECK(mission.at_start.front().index == mission.arrival_group);
    CHECK_FALSE(read_campaign(test::with(json, R"("max_hull":1)", R"("max_hull":0)")).campaign);
    CHECK_FALSE(read_campaign(test::with(json, R"("reserve":"escort")", R"("reserve":"lost")")).campaign);
    CHECK_FALSE(read_campaign(test::with(json, R"("hard":1)", R"("hard":0)")).campaign);
    CHECK_FALSE(read_campaign(two_maps(R"({"ships":{"cap":2}})")).campaign);
    CHECK_FALSE(read_campaign(two_maps(R"({"designs":1})")).campaign);
    const auto warning = read_campaign(two_maps(R"({"ships":{}})"));
    REQUIRE(warning.campaign);
    CHECK(std::ranges::count(warning.problems, Fault::no_reserve, &Problem::fault) == 1);
}

TEST_CASE("campaign fleet: the other way cannot tie an officer to a ship", "[campaign][bag][runs]") {
    Campaign story;
    Station fork{.id = "fork", .kind = StationKind::fork};
    fork.fork.options = {{.id = "a", .to = "leaders"}, {.id = "b", .to = "ships"}};
    story.stations = {fork, {.id = "leaders"}, {.id = "ships"}};
    story.stations[1].map.bring.leaders.emplace();
    story.stations[2].map.bring.ships.emplace();
    Run run;
    run.station = "fork";
    run.bag.leaders = {{12, 340}};
    run.bag.ships = {{.design = {.name = "Ship"}, .officer = 12}};
    CHECK(fleet_ahead(story, "fork", Level::normal));
    CHECK_FALSE(fleet_ahead(story, "leaders", Level::normal));
    // A map that takes none at this level is no way for ships either: the officer goes on alone.
    story.stations[2].map.bring.ships->choose = Number{{5, 5, 0}};
    CHECK(fleet_ahead(story, "ships", Level::normal));
    CHECK_FALSE(fleet_ahead(story, "ships", Level::hard));
    Run hard = run;
    hard.level = Level::hard;
    CHECK(after_fork(story, hard, 1).bag.ships.front().officer == -1);
    const Run left = after_fork(story, run, 0);
    CHECK(left.bag.leaders == run.bag.leaders);
    CHECK(left.bag.ships.front().officer == -1);
    CHECK(after_fork(story, run, 1).bag == run.bag);
}

TEST_CASE("campaign fleet: what a later map takes, this one not counted (#2863)", "[campaign][bag]") {
    Campaign story;
    Station fork{.id = "fork", .kind = StationKind::fork};
    fork.fork.options = {{.id = "a", .to = "first"}, {.id = "b", .to = "last"}};
    story.stations = {fork, {.id = "first"}, {.id = "last"}};
    auto& first = story.stations[1];
    auto& last = story.stations[2];
    first.links.push_back({.to = "last"});
    first.map.bring.ships.emplace();
    first.map.bring.designs = true;
    last.map.bring.leaders.emplace();
    const auto all = taken_behind(story, "fork", Level::normal);
    CHECK((all.leaders && all.ships && all.designs));
    const auto behind = taken_behind(story, "first", Level::normal);
    CHECK((behind.leaders && !behind.ships && !behind.designs));
    const auto none = taken_behind(story, "last", Level::normal);
    CHECK_FALSE((none.leaders || none.ships || none.designs));
    last.map.bring.leaders->choose = Number{{1, 1, 0}};
    CHECK(taken_behind(story, "first", Level::normal).leaders);
    CHECK_FALSE(taken_behind(story, "first", Level::hard).leaders);
    // Which ship: by its size and by its officer, who needs a map that takes both (#2886).
    const sim::FleetShip large{.design = {.hull = 3}}, pilot{.design = {.hull = 1}, .officer = 4};
    CHECK((all.takes(large) && !all.takes(pilot)));  // ships and leaders, but on two maps
    CHECK_FALSE((behind.takes(large) || behind.takes(pilot)));
    CHECK((behind.officer_alone && all.officer_alone));
    last.map.bring.ships.emplace().max_hull = 2;
    const auto both = taken_behind(story, "first", Level::normal);
    CHECK((!both.takes(large) && both.takes(pilot) && !both.officer_alone));
    CHECK_FALSE(taken_behind(story, "first", Level::hard).takes(pilot));  // no leaders there
    CHECK_FALSE(both.takes({.design = {.hull = 3}, .officer = 4}));
}

TEST_CASE("campaign fleet: nothing waits for a map that can never take it (#3017)", "[campaign][bag]") {
    constexpr int kGun = 77, kScreen = 88, kScreenField = 5;  // made-up technologies of two parts
    const auto rules = std::make_shared<sim::TurnRules>();
    rules->design.weapon[3][0] = kGun;
    rules->design.shield[2][0] = kScreen;
    rules->research.app_field[kScreen] = kScreenField;
    rules->research.field_cost[kScreenField] = 900;
    Campaign story;
    story.stations = {{.id = "here"}, {.id = "next"}, {.id = "last"}};
    story.stations[0].links.push_back({.to = "next"});
    story.stations[1].links.push_back({.to = "last"});
    auto& next = story.stations[1].map;
    auto& last = story.stations[2].map;
    for (Map* map : {&next, &last}) {
        map->bring.leaders.emplace();
        map->bring.ships.emplace();
        map->bring.designs = true;
    }
    sim::FleetShip gunner{.design = {.hull = 1}}, screened{.design = {.hull = 1, .shield = 2}};
    gunner.design.weapons[0].weapon = 3;
    const sim::FleetShip plain{.design = {.hull = 1}}, pilot{.design = {.hull = 1}, .officer = 4},
        other{.design = {.hull = 1}, .officer = 5};
    const auto behind = [&](Level level = Level::normal) { return taken_behind(story, "here", level, rules); };

    // A part that only one of the maps locks: the other one takes it.
    next.research.locked = {{kGun}};
    CHECK((behind().takes(gunner) && behind().takes_design(gunner)));
    last.research.locked = {{kGun}};
    CHECK_FALSE((behind().takes(gunner) || behind().takes_design(gunner)));
    CHECK((behind().takes(plain) && behind().takes_design(plain)));
    // What the campaign locks holds on every map without words of its own, and so does what costs too much there.
    next.research.locked.reset();
    last.research.locked.reset();
    story.research.locked = {{kGun}};
    CHECK_FALSE(behind().takes(gunner));
    story.research.locked.reset();
    CHECK((behind().takes(screened) && behind().takes_design(screened)));
    story.research.max_cost = Number{{1000, 500, 500}};
    CHECK_FALSE((behind().takes(screened) || behind().takes_design(screened)));
    CHECK(behind(Level::easy).takes(screened));
    story.research.max_cost.reset();

    // Without tactical battles no plans come in; the ships themselves do.
    next.tactical_combat = false;
    CHECK(behind().takes_design(plain));
    last.tactical_combat = false;
    CHECK_FALSE(behind().takes_design(plain));
    CHECK(behind().takes(plain));

    // A leader who is kept for the story on every later map, and the ship he is aboard.
    next.reserved_leaders = {4};
    CHECK((behind().takes_leader(4) && behind().takes_officer(pilot) && behind().takes(pilot)));
    last.reserved_leaders = {4};
    CHECK_FALSE((behind().takes_leader(4) || behind().takes_officer(pilot) || behind().takes(pilot)));
    CHECK((behind().takes_leader(5) && behind().takes_officer(other) && behind().takes(other)));
    // He would go alone only to a map that no ships follow, and that one keeps him, too.
    next.bring.ships.reset();
    last.bring.ships.reset();
    CHECK_FALSE(behind().takes_officer(pilot));
    CHECK(behind().takes_officer(other));
}

TEST_CASE("campaign fleet: the author is told when no officer can come with his ship (#2886)", "[campaign][bag]") {
    const auto told = [](const std::string& bring) {
        const auto read = read_campaign(two_maps(bring));
        INFO(sentences_of(read.problems) << sentences_of(read.problems, true));
        REQUIRE(read.campaign);
        return std::ranges::count(read.problems, Fault::officers_stay, &Problem::fault);
    };
    CHECK(told(R"({"ships":{}})") == 1);
    CHECK(told(R"({"ships":{},"leaders":{}})") == 0);
    CHECK(told(R"({"ships":{},"leaders":{"choose":0}})") == 1);
    CHECK(told(R"({"ships":{},"leaders":{"choose":{"easy":2,"normal":1,"hard":0}}})") == 1);
    CHECK(
        told(
            R"({"ships":{"choose":{"easy":2,"normal":1,"hard":0}},"leaders":{"choose":{"easy":2,"normal":1,"hard":0}}})") ==
        0);
    CHECK(told(R"({"ships":{"choose":0}})") == 0);
    CHECK(told(R"({"leaders":{}})") == 0);
}

TEST_CASE("campaign fleet: a mistake of the ships is told once and at its line (#2868, #2869)", "[campaign][bag]") {
    const auto of = [](std::string_view ships) {
        return read_campaign(two_maps("{\"ships\":" + std::string{ships} + "}"));
    };
    for (const std::string choose : {"501", "-1", "2.5", "\"three\"", R"({"easy":5,"normal":5,"hard":501})"}) {
        CAPTURE(choose);
        const auto read = of("{\"choose\":" + choose + R"(,"at_least":2,"reserve":"x"})");
        CHECK_FALSE(read.campaign);
        CHECK_FALSE(has(sentences_of(read.problems), "exceeds choose"));
    }
    CHECK(has(sentences_of(of(R"({"choose":1,"at_least":2,"reserve":"x"})").problems), "exceeds choose"));
    const auto lines = of("{\n\"choose\":3,\n\"at_least\":1,\n\"reserve\":\"nobody\"}");
    const auto found = std::ranges::find(lines.problems, Fault::no_such_design, &Problem::fault);
    REQUIRE(found != lines.problems.end());
    const auto bring = of(R"({"choose":501})");
    REQUIRE_FALSE(bring.problems.empty());
    CHECK(found->line == bring.problems.front().line + 3);
}

TEST_CASE("campaign fleet: more than 500 ships cannot be asked for (#2525)", "[campaign][bag]") {
    const auto with_ships = [](std::string_view ships) {
        return read_campaign(two_maps(R"({"ships":)" + std::string{ships} + "}"));
    };
    CHECK(with_ships(R"({"choose":500})").campaign);
    CHECK_FALSE(with_ships(R"({"choose":501})").campaign);
    CHECK_FALSE(with_ships(R"({"choose":{"easy":501,"normal":5,"hard":5}})").campaign);
    // The longest line that tells of them has room in a save (4096 signs a line, remake_save.cpp).
    Bag along;
    for (int i = 0; i < kShipLimit; ++i) {
        along.ships.push_back({.design = {.name = "R"}});
        along.gone.push_back(i + 1);
    }
    const auto lines = bag_lines(kAlongWord, along);
    CHECK(std::ranges::all_of(lines, [](const std::string& line) { return line.size() <= 4096; }));
    REQUIRE(parse_along(lines));
    CHECK(*parse_along(lines) == along);
}

TEST_CASE("campaign fleet: a run file that is too large forgets its oldest stations (#2525)", "[campaign][bag][runs]") {
    const auto package = package_of(two_maps(R"({"ships":{}})"));
    Run run = start_run(*package, Level::normal, 7);
    RunFile file{.ruler = "R", .files = pack_files(package->files)};
    for (int map = 0; map < 120; ++map) {
        run.bag.ships = test::thousand_ships(map);
        run.attempts = map + 1;
        file.entrances.push_back({.run = run});
    }
    file.current = file.entrances.size() - 1;
    REQUIRE(write_run_file(file).size() > kMaxRunFile);
    for (const std::size_t stands : {file.entrances.size() - 1, std::size_t{0}, std::size_t{3}}) {
        CAPTURE(stands);
        file.current = stands;
        const auto fitting = write_fitting_run_file(file);
        CHECK(fitting.bytes.size() <= kMaxRunFile);
        const auto read = read_run_file(fitting.bytes);
        REQUIRE(read);
        CHECK(read->entrances.size() + fitting.forgotten == file.entrances.size());
        CHECK(read->last() == file.last());  // where he stands stays, also when it is the oldest one
        CHECK(read->entrances.back().run == file.entrances.back().run);
        // The running program can forget the same ones, and one less would have been too few (#2851).
        RunFile shorter = file;
        forget_oldest(shorter, fitting.forgotten);
        CHECK(shorter.entrances == read->entrances);
        CHECK(shorter.current == read->current);
        shorter = file;
        forget_oldest(shorter, fitting.forgotten - 1);
        CHECK(write_run_file(shorter).size() > kMaxRunFile);
    }
}

TEST_CASE("campaign fleet: what has room in a run file keeps every station (#2851)", "[campaign][bag][runs]") {
    const auto package = package_of(two_maps(R"({"ships":{}})"));
    RunFile file{.ruler = "R", .files = pack_files(package->files)};
    Run run = start_run(*package, Level::normal, 7);
    for (int n = 0; n < 5; ++n) {
        run.attempts = n + 1;
        file.entrances.push_back({.run = run});
    }
    file.current = 2;
    const auto fitting = write_fitting_run_file(file);
    CHECK(fitting.forgotten == 0);
    CHECK(fitting.bytes == write_run_file(file));
    const auto left = [&](std::size_t count) {
        RunFile shorter = file;
        forget_oldest(shorter, count);
        std::vector<std::int64_t> out;
        for (const Entrance& e : shorter.entrances) {
            out.push_back(e.run.attempts);
        }
        CHECK(shorter.last().attempts == 3);
        return out;
    };
    CHECK(left(0) == std::vector<std::int64_t>{1, 2, 3, 4, 5});
    CHECK(left(1) == std::vector<std::int64_t>{2, 3, 4, 5});
    CHECK(left(3) == std::vector<std::int64_t>{3, 5});
    CHECK(left(9) == std::vector<std::int64_t>{3});
}

TEST_CASE("campaign fleet: every map of the longest campaign adds three hundred survivors", "[campaign][bag][runs]") {
    constexpr int kMaps = static_cast<int>(kMaxStations) - 1, kEach = 300;
    const auto package = package_of(two_maps(R"({"ships":{}})"));
    Run run = start_run(*package, Level::normal, 7);
    const auto survivor = [](int n) {
        return sim::FleetShip{.design = {.name = "Ship" + std::to_string(n)},
                              .experience = n % kEach,
                              .captured = n % kEach == 2,
                              .refitting = n % kEach == 3};
    };
    std::vector<std::uint8_t> bytes;
    // What waits: the newest thousand, as when the ones before are given up.
    const auto oldest = [](int map) { return std::max((map + 1) * kEach - kMostWaiting, 0); };
    {
        RunFile file{.ruler = "R", .files = pack_files(package->files)};
        for (int map = 0; map < kMaps; ++map) {
            const auto gone = oldest(map) - (map > 0 ? oldest(map - 1) : 0);
            run.bag.ships.erase(run.bag.ships.begin(), run.bag.ships.begin() + gone);
            for (int ship = 0; ship < kEach; ++ship) {
                run.bag.ships.push_back(survivor(map * kEach + ship));
            }
            file.entrances.push_back({.run = run});
        }
        run.bag.ships.erase(run.bag.ships.begin() + 17);
        file.entrances.push_back({.run = run});
        bytes = write_run_file(file);
    }
    CHECK(bytes.size() < kMaxRunFile);
    const auto read = read_run_file(bytes);
    REQUIRE(read);
    REQUIRE(read->entrances.size() == static_cast<std::size_t>(kMaps) + 1);
    for (int map = 0; map < kMaps; ++map) {
        const auto& ships = read->entrances[static_cast<std::size_t>(map)].run.bag.ships;
        bool same = ships.size() == static_cast<std::size_t>(std::min((map + 1) * kEach, kMostWaiting));
        for (std::size_t i = 0; same && i < ships.size(); ++i) {
            same = ships[i] == survivor(oldest(map) + static_cast<int>(i));
        }
        CAPTURE(map);
        CHECK(same);
    }
    CHECK(read->entrances.back().run.bag == run.bag);
    const auto saved = run_lines(run);
    const auto back = parse_run(saved);
    REQUIRE(back);
    CHECK(back->bag == run.bag);
}

TEST_CASE("campaign fleet: a run and a first-turn save keep ships, parts and decisions", "[campaign][bag][runs]") {
    const auto package = package_of(two_maps(R"({"ships":{},"designs":true,"leaders":{}})"));
    Run run = start_run(*package, Level::normal, 7);
    run.bag.leaders = {{12, 340}};
    sim::FleetShip ship{.design = {.name = "A %/B", .hull = 1, .picture = 8, .shield = 2, .computer = 1},
                        .drive = 3,
                        .armour = 1,
                        .level = 4,
                        .experience = 281,
                        .officer = 12};
    ship.design.weapons[1] = {.weapon = 2, .count = 3, .arc = 1, .mods = 2};
    ship.design.specials[0] = 9;
    run.bag.ships.push_back(ship);
    run.bag.designs.push_back({.design = ship.design, .source = 4});
    const RunFile file{.ruler = "R", .entrances = {{.run = run}}, .files = pack_files(package->files)};
    const auto read = read_run_file(write_run_file(file));
    REQUIRE(read);
    CHECK(read->last().bag == run.bag);
    CHECK(begin_again(*read, 0, 9).last().bag == run.bag);
    Bag along = run.bag;
    along.ships.front().source = 0;
    along.ship_results = {sim::ShipPass::ready};
    along.design_results = {sim::ShipPass::ready};
    along.command_cost = 30;
    along.missing = 2;
    const auto lines = bag_lines(kAlongWord, along);
    REQUIRE(parse_along(lines));
    CHECK(*parse_along(lines) == along);
    REQUIRE(parse_along(lines, &run.bag));
    Bag changed = run.bag;
    changed.ships.front().experience++;
    CHECK_FALSE(parse_along(lines, &changed));
    changed = run.bag;
    changed.designs.clear();
    CHECK_FALSE(parse_along(lines, &changed));
    Bag forged = along;
    forged.gone = {1};
    CHECK(*parse_along(bag_lines(kAlongWord, forged), &run.bag) == forged);
    forged.gone = {2};
    CHECK_FALSE(parse_along(bag_lines(kAlongWord, forged), &run.bag));
    forged = along;
    forged.ships.front().source = 1;
    CHECK_FALSE(parse_along(bag_lines(kAlongWord, forged), &run.bag));
    forged = along;
    forged.ship_results.front() = sim::ShipPass::left;
    CHECK_FALSE(parse_along(bag_lines(kAlongWord, forged), &run.bag));
    const auto old = package_of(two_maps(R"({"money":{}})"));
    Run stranger = start_run(*old, Level::normal, 7);
    stranger.bag = run.bag;
    CHECK(has(check_run(*old, stranger), "no ships"));
    stranger.bag.ships.clear();
    CHECK(has(check_run(*old, stranger), "no designs"));
    CHECK(pick_lines(run, along).back() == "ship 0");
    along.ship_results.assign(kMostWaiting, sim::ShipPass::space);
    const auto many = parse_along(bag_lines(kAlongWord, along));
    REQUIRE(many);
    CHECK(many->ship_results == along.ship_results);
}

namespace {
// Every number of a ship at the highest that fleet_numbers() takes, each in a ship of its own, the last ship with all.
std::vector<sim::FleetShip> highest_ships() {
    using sim::FleetShip;
    constexpr std::uint8_t kWeapon = 39;
    const std::vector<void (*)(FleetShip&)> fields{
        [](FleetShip& s) { s.drive = sim::kDesignDrives - 1; },
        [](FleetShip& s) { s.armour = sim::kDesignArmours - 1; },
        [](FleetShip& s) { s.level = sim::kMostCrewLevel; },
        [](FleetShip& s) { s.experience = sim::kMostCrewExperience; },
        [](FleetShip& s) { s.officer = sim::kLeaderSlotCount - 1; },
        [](FleetShip& s) { s.captured = s.refitting = true; },
        [](FleetShip& s) { s.design.shield = sim::kDesignShields - 1; },
        [](FleetShip& s) { s.design.computer = sim::kDesignComputers - 1; },
        [](FleetShip& s) {
            s.design.hull = sim::kDesignLargestHull;
            s.design.picture = sim::kDesignLargestPicture;
        },
        [](FleetShip& s) {
            s.design.weapons.fill({.weapon = kWeapon, .count = 127, .arc = 16, .mods = 0x7FFF, .ammo = 20});
        },
        [](FleetShip& s) {
            for (std::size_t i = 0; i < s.design.specials.size(); ++i) {
                s.design.specials[i] = static_cast<std::uint8_t>(i + 1);
            }
            // Every device behind the eight places.
            s.extra = ((std::uint64_t{1} << (sim::kDesignSpecials - 1)) - 1) & ~((std::uint64_t{2} << 8U) - 1);
        },
        [](FleetShip& s) { s.design.name = std::string(15, '\xF4'); }};
    std::vector<FleetShip> out;
    FleetShip all{.design = {.name = "A"}};
    for (const auto& highest : fields) {
        FleetShip one{.design = {.name = "A"}};
        highest(one);
        highest(all);
        out.push_back(std::move(one));
    }
    out.push_back({.design = {.name = "A"}, .kind = sim::kLastShipKind, .experience = sim::kMostCrewExperience});
    out.push_back(std::move(all));
    return out;
}
}  // namespace

TEST_CASE("campaign fleet: every number of a ship comes back at its highest value (#2850)", "[campaign][bag][runs]") {
    const auto ships = highest_ships();
    for (std::size_t i = 0; i < ships.size(); ++i) {
        CAPTURE(i);
        const sim::FleetShip& ship = ships[i];
        REQUIRE(sim::fleet_numbers(ship));
        // A ship that waits, and behind it a twin: it has no officer and may have another crew and name.
        Run run;
        run.bag.leaders = {{sim::kLeaderSlotCount - 1, 340}};
        run.bag.ships = {ship};
        auto twin = ship;
        twin.officer = -1;
        auto first = twin;
        first.level = first.experience = 0;
        first.design.name = "B";
        run.bag.ships.push_back(first);
        run.bag.ships.push_back(twin);
        const auto lines = bag_lines(kBagWord, run.bag);
        CHECK(std::ranges::any_of(lines, [](const std::string& line) { return line.starts_with("bag twin "); }));
        Bag back;
        for (const std::string& line : lines) {
            CAPTURE(line);
            CHECK(read_bag_line(line, back));
        }
        CHECK(back == run.bag);
        // The same ship as an arrival, from the last place of the fullest bag, and as one that the author gives.
        Bag along;
        along.leaders = run.bag.leaders;
        along.ships = {ship, twin};
        along.ships.front().source = kMostWaiting - 1;
        const auto arrived = parse_along(bag_lines(kAlongWord, along));
        REQUIRE(arrived);
        CHECK(*arrived == along);
        // Its design; a plan has no crew.
        if (ship.kind == 0) {
            auto plan = twin;
            plan.level = plan.experience = 0;
            plan.captured = plan.refitting = false;
            plan.extra = 0;  // a design has the eight places of BUILD, only a ship can have more devices
            plan.source = sim::kDesignScratchSlot - 1;
            Bag plans;
            plans.designs = {plan};
            for (const auto word : {kBagWord, kAlongWord}) {
                Bag read;
                for (const std::string& line : bag_lines(word, plans)) {
                    CHECK(read_bag_line(line, read));
                }
                CHECK(read == plans);
            }
        }
    }
    // One more than the highest is no ship.
    for (const auto* bad :
         {"1000 0 0 0 0 0 -1", "-1 5 0 0 0 0 -1", "-1 0 7 0 0 0 -1", "-1 0 0 7 0 0 -1", "-1 0 0 0 6 0 -1",
          "-1 0 0 0 0 32767 -1", "-1 0 0 0 0 0 67", "-1 0 -1 0 0 0 -1", "-1 0 0 0 0 -1 -1"}) {
        CAPTURE(bad);
        Bag bag;
        CHECK_FALSE(read_bag_line(std::string{"along ship "} + bad + " 0:0:0:0///A", bag));
    }
}

TEST_CASE("campaign fleet: a run and a save with a crew above a thousand, as 0.167.0 wrote them (#2850)",
          "[campaign][bag][runs]") {
    const auto package = package_of(two_maps(R"({"ships":{}})"));
    Run run = start_run(*package, Level::normal, 7);
    auto lines = run_lines(run);
    // The line as that program wrote it, not as this one does.
    lines.emplace_back("bag ship -1 0 3 1 4 1001 -1 1:8:2:1/2,3,1,2,0/9/A%20B");
    const auto saved = parse_run(lines);
    REQUIRE(saved);
    REQUIRE(saved->bag.ships.size() == 1);
    CHECK(saved->bag.ships.front().experience == 1001);
    CHECK(run_lines(*saved) == lines);
    const RunFile file{.ruler = "R", .entrances = {{.run = *saved}}, .files = pack_files(package->files)};
    const auto read = read_run_file(write_run_file(file));
    INFO((read ? std::string{} : read.error().text));
    REQUIRE(read);
    CHECK(read->last() == *saved);
    const std::vector<std::string> along{"along ship 0 0 3 1 4 1001 -1 1:8:2:1/2,3,1,2,0/9/A%20B", "along fleet 0 0"};
    CHECK(parse_along(along, &saved->bag));
}

TEST_CASE("campaign fleet: strangers cannot put unchecked parts into a run or save", "[campaign][bag]") {
    Bag twins;
    CHECK_FALSE(read_bag_line("bag twin 0 1 4", twins));
    REQUIRE(read_bag_line("bag ship -1 0 1 1 0 0 -1 0:0:0:0///A", twins));
    CHECK_FALSE(read_bag_line("bag twin 1 0 0", twins));
    CHECK_FALSE(read_bag_line("bag twin 0 6 0", twins));
    CHECK_FALSE(read_bag_line("bag twin 0 0 32768", twins));
    CHECK_FALSE(read_bag_line("bag twin 0 0 5 Bad%00", twins));
    CHECK_FALSE(read_bag_line("bag ship -1 0 1 1 0 0 -1 extra 1 0:0:0:0///A", twins));
    for (const auto* bad :
         {"ship -1 3 0 0 0 0 -1 0:0:0:0///A", "ship -1 0 7 0 0 0 -1 0:0:0:0///A", "ship -1 0 1 7 0 0 -1 0:0:0:0///A",
          "ship -1 0 1 1 6 0 -1 0:0:0:0///A", "ship -1 0 1 1 0 32768 -1 0:0:0:0///A",
          "ship -1 0 1 1 0 0 67 0:0:0:0///A", "ship -1 0 1 1 0 0 12 0:0:0:0///A", "design 5 0 1 1 0 0 -1 0:0:0:0///A",
          "design 1 2 1 1 0 0 -1 0:0:0:0///A"}) {
        CAPTURE(bad);
        Bag bag;
        CHECK_FALSE(read_bag_line(std::string{"bag "} + bad, bag));
        CHECK_FALSE(parse_along(std::vector<std::string>{std::string{"along "} + bad}));
    }
    for (const auto* bad :
         {"6:0:0:0///A", "0:8:0:0///A", "0:0:6:0///A", "0:0:0:6///A", "0:0:0:0///A%00", "0:0:0:0//39/A",
          "0:0:0:0//1,1/A", "0:0:0:0/40,1,1,0,0//A", "0:0:0:0/1,128,1,0,0//A", "0:0:0:0/1,1,3,0,0//A",
          "0:0:0:0/1,1,1,32768,0//A", "0:0:0:0/1,1,1,0,21//A", "0:0:0:0/0,1,1,0,0//A", "0:0:0:0///0123456789abcdef"}) {
        CAPTURE(bad);
        Bag bag;
        CHECK_FALSE(read_bag_line(std::string{"bag ship -1 0 1 1 0 0 -1 "} + bad, bag));
        CHECK_FALSE(read_bag_line(std::string{"along design 0 0 1 1 0 0 -1 "} + bad, bag));
    }
}

TEST_CASE("campaign: reserve leaders for the story, with hints on the ways to them (#2543)", "[campaign][bag]") {
    const auto second = [](std::string_view limit) {
        const auto maps = two_maps(R"({ "leaders": { "choose": )" + std::string{limit} + " } }");
        return test::with(maps, R"("id": "second",)", R"("id": "second", "reserved_leaders": [0],
            "at_start": [{ "do": "give_leader", "who": "player", "number": 66 }],)");
    };
    const auto read = read_campaign(second("1"));
    REQUIRE(read.campaign);
    CHECK(read_campaign(second(R"({ "easy": 67, "normal": 2, "hard": 0 })")).campaign);
    CHECK_FALSE(read_campaign(second(R"({ "easy": 68, "normal": 2, "hard": 0 })")).campaign);
    CHECK_FALSE(read_campaign(second(R"({ "easy": 67, "normal": 2, "hard": -1 })")).campaign);
    CHECK(read.campaign->station("second")->map.reserved_leaders == std::vector<int>{0});
    CHECK(std::ranges::count(read.problems, Fault::leader_earlier, &Problem::fault) == 2);
    CHECK(std::ranges::count(read.problems, Fault::leader_brought, &Problem::fault) == 2);
    for (const auto& p : read.problems) {
        CHECK(p.warning);
        CHECK(p.station == "second");
        CHECK_FALSE(p.text.empty());
        CHECK_FALSE(p.text_de.empty());
    }
    CHECK(std::ranges::count(read_campaign(second("0")).problems, Fault::leader_brought, &Problem::fault) == 0);
    const auto safe = test::with(second("1"), R"("places": [)", R"("reserved_leaders": [0, 66], "places": [)");
    REQUIRE(read_campaign(safe).campaign);
    CHECK(read_campaign(safe).problems.empty());
    for (const auto* bad : {"[0, 0]", "[67]", "[-1]", "1", "[true]"}) {
        CAPTURE(bad);
        CHECK_FALSE(read_campaign(test::with(second("1"), "[0]", bad)).campaign);
    }
    for (const auto* bad : {R"("number": 67)", R"("number": -1)", R"("number": [0])", R"("number": 5, "extra": 0)"}) {
        CHECK_FALSE(read_campaign(test::with(second("1"), R"("number": 66)", bad)).campaign);
    }
    const auto extra = test::with(second("1"), R"("number": 66)", R"("number": 66, "amount": 1)");
    CHECK_FALSE(read_campaign(extra).campaign);
    CHECK_FALSE(read_campaign(
                    test::with(extra, R"("do": "give_leader", "who": "player")", R"("do": "allow", "kind": "leader")"))
                    .campaign);
    CHECK_FALSE(read_campaign(test::with(second("1"), R"("do": "give_leader")", R"("do": "allow", "kind": "leader")"))
                    .campaign);
}

TEST_CASE("campaign: a leader in an answer is checked only along paths to its map (#2543)", "[campaign]") {
    const auto maps =
        test::with(two_maps(""), R"("id": "second",)", R"("id": "second", "briefing": { "scene": "offer" },)");
    const auto talk = test::with(maps, R"("nodes": [)", R"("scenes": [
        { "id": "offer", "talk": [{ "text": "first.title" }], "answers": [
          { "id": "yes", "text": "good.title", "then": [{ "do": "give_leader", "who": "player", "number": 12 }] },
          { "id": "no", "text": "bad.title" }] }], "nodes": [)");
    const auto behind = read_campaign(talk);
    REQUIRE(behind.campaign);
    CHECK(std::ranges::count(behind.problems, Fault::leader_earlier, &Problem::fault) == 1);
    const auto fork = test::with(test::with(talk, R"("start": "first")", R"("start": "fork")"), R"("to": "second")",
                                 R"("to": "good")");
    const auto beside = read_campaign(test::with(fork, R"("nodes": [)", R"("nodes": [
        { "id": "fork", "kind": "choice", "title": "first.title", "text": "first.title", "options": [
          { "id": "one", "text": "first.title", "to": "first" },
          { "id": "two", "text": "good.title", "to": "second" }] },)"));
    REQUIRE(beside.campaign);
    CHECK(std::ranges::count(beside.problems, Fault::leader_earlier, &Problem::fault) == 0);
}

TEST_CASE("campaign: old marks have no reservations and bad reservation bits are refused (#2543)", "[campaign]") {
    const auto old = parse_marks(std::vector<std::string>{"service 0 3 1"}, 0);
    REQUIRE(old);
    CHECK(mark_lines(*old) == std::vector<std::string>{"service 0 3 1"});
    const auto gift = parse_marks(std::vector<std::string>{"guardian 2"}, 0);
    REQUIRE(gift);
    CHECK(mark_lines(*gift) == std::vector<std::string>{"guardian 2"});
    CHECK_FALSE(parse_marks(std::vector<std::string>{"guardian 2", "guardian 2"}, 0));
    for (const auto* bad :
         {"guardian 1", "guardian 3", "reserved 1 0 1", "reserved 0 3 1", "reserved 0 2 8", "reserved 0 1 -1"}) {
        CHECK_FALSE(parse_marks(std::vector<std::string>{bad}, 0));
    }
}

TEST_CASE("campaign bag: a map that no other one comes before is told, but only as a warning (#2488)",
          "[campaign][bag]") {
    const std::string first = test::with(two_maps(""), "\"places\": [", "\"bring\": { \"money\": {} },\n\"places\": [");
    const ReadResult read = read_campaign(first);
    REQUIRE(read.campaign);
    REQUIRE(read.problems.size() == 1);
    INFO(read.problems[0].sentence() << "\n" << read.problems[0].sentence(true));
    CHECK(read.problems[0].warning);
    CHECK(read.problems[0].fault == Fault::nothing_to_bring);
    CHECK(has(read.problems[0].text, "Nothing can come along to \"first\""));
    CHECK(read.problems[0].station == "first");
    // Behind a map and a story between them something can come.
    const std::string told = test::with(
        test::with(two_maps(R"({ "money": {} })"), "\"to\": \"second\"", "\"to\": \"tale\""), "{ \"id\": \"second\"",
        "{ \"id\": \"tale\", \"kind\": \"sequence\", \"title\": \"first.title\", \"steps\": [{ \"show\": \"text\", "
        "\"text\": \"hello\" }], \"links\": [{ \"to\": \"second\" }] },\n{ \"id\": \"second\"");
    CHECK(std::ranges::none_of(read_campaign(told).problems,
                               [](const Problem& p) { return p.fault == Fault::nothing_to_bring; }));
}

TEST_CASE("campaign bag: the end of a map fills the run, a new try begins with the old bag (#2488)",
          "[campaign][bag][run]") {
    const auto package = package_of(two_maps(R"({ "money": {} })"));
    const Campaign& c = package->campaign;
    const Run begun = start_run(*package, Level::normal, 3);
    CHECK(begun.bag.empty());
    const Station& first = *c.station("first");
    sim::MissionState state = start_map(begun, make_mission(c, first.map, begun.level));
    const auto ended = [&](std::string result) {
        state.result = std::move(result);
        return after_map(c, begun, first, state, {.station = "first", .result = state.result, .turns = 4}, kFull);
    };
    const Run second = ended("won");
    CHECK(second.station == "second");
    CHECK(second.bag == kFull);
    // Lost without a way: once more from the start, with what he had there.
    const auto again =
        package_of(test::with(two_maps(R"({ "money": {} })"), ", { \"on\": \"lost\", \"to\": \"bad\" }", ""));
    const Station& map = *again->campaign.station("first");
    state.result = "lost";
    const Run retry =
        after_map(again->campaign, begun, map, state, {.station = "first", .result = "lost", .turns = 4}, kFull);
    CHECK(retry.station == "first");
    CHECK(retry.attempts == 2);
    CHECK(retry.bag.empty());
    // Two ways to a station with different bags are two visits.
    Run other = second;
    other.bag.money = 1;
    CHECK(same_visit(second, second));
    CHECK_FALSE(same_visit(second, other));
}

TEST_CASE("campaign bag: its lines come back, in a save and in the file of a run (#2488)", "[campaign][bag][runs]") {
    const auto package = package_of(two_maps(R"({ "money": {} })"));
    Run run = start_run(*package, Level::normal, 3);
    const std::vector<std::string> plain = run_lines(run);
    CHECK(std::ranges::none_of(plain, [](const std::string& l) { return l.starts_with("bag"); }));
    run.results.push_back({.station = "first", .result = "won", .turns = 4});
    run.station = "second";
    run.again = 2;
    run.bag = kFull;
    const std::vector<std::string> lines = run_lines(run);
    CHECK(std::ranges::find(lines, "bag money 250") != lines.end());
    CHECK(std::ranges::find(lines, "bag technologies 3,17,211") != lines.end());
    CHECK(std::ranges::find(lines, "bag leader 12 340") != lines.end());
    CHECK(std::ranges::find(lines, "bag fields 1,73") != lines.end());
    CHECK(std::ranges::find(lines, "bag levels 75 3") != lines.end());
    CHECK(lines.back() == "again 2");  // a save looks for it there
    const auto back = parse_run(lines);
    REQUIRE(back);
    CHECK(*back == run);
    CHECK(check_run(*package, *back).empty());

    const RunFile file{.ruler = "R", .entrances = {{.run = run}}, .files = pack_files(package->files)};
    const auto read = read_run_file(write_run_file(file));
    REQUIRE(read);
    CHECK(read->last().bag == kFull);
    CHECK(begin_again(*read, 0, 9).last().bag == kFull);

    // The full table of technologies fits into a line.
    Run most = run;
    most.bag.technologies.clear();
    for (int t = 1; t < sim::kResearchApps; ++t) {
        most.bag.technologies.push_back(t);
    }
    const auto full = parse_run(run_lines(most));
    REQUIRE(full);
    CHECK(full->bag == most.bag);
}

TEST_CASE("campaign bag: made-up lines are refused, and a bag in a campaign that takes nothing along (#2488)",
          "[campaign][bag]") {
    const auto package = package_of(two_maps(R"({ "money": {} })"));
    Run run = start_run(*package, Level::normal, 3);
    const std::vector<std::string> plain = run_lines(run);
    for (const std::string bad : {"bag",
                                  "bag ",
                                  "bag gold 5",
                                  "bag money",
                                  "bag money 0",
                                  "bag money -5",
                                  "bag money 1000000001",
                                  "bag money 5 ",
                                  "bag money 5 5",
                                  "bag money 0x5",
                                  "bag money 99999999999999999999",
                                  "bag  money 5",
                                  "bag technologies",
                                  "bag technologies 0",
                                  "bag technologies 212",
                                  "bag technologies 5,5",
                                  "bag technologies 7,3",
                                  "bag technologies 3,",
                                  "bag technologies ,3",
                                  "bag technologies 3,,4",
                                  "bag technologies 3 4",
                                  "bag technologies -3",
                                  "bag fields",
                                  "bag fields 0",
                                  "bag fields 74",
                                  "bag fields 2,1",
                                  "bag fields 82",
                                  "bag levels",
                                  "bag levels 75",
                                  "bag levels 74 1",
                                  "bag levels 83 1",
                                  "bag levels 75 0",
                                  "bag levels 75 256",
                                  "bag levels 75 1 1",
                                  "bag leader",
                                  "bag leader 5",
                                  "bag leader -1 0",
                                  "bag leader 67 0",
                                  "bag leader 5 -1",
                                  "bag leader 5 30001",
                                  "bag leader 5 1 1",
                                  "bag leader x 1"}) {
        INFO(bad);
        std::vector<std::string> lines = plain;
        lines.push_back(bad);
        CHECK_FALSE(parse_run(lines));
        lines.back().replace(0, 3, "along");
        CHECK_FALSE(parse_along(lines));
    }
    for (const auto& twice : std::vector<std::vector<std::string>>{{"bag money 5", "bag money 5"},
                                                                   {"bag technologies 5", "bag technologies 6"},
                                                                   {"bag leader 5 1", "bag leader 5 2"},
                                                                   {"bag fields 5", "bag fields 6"},
                                                                   {"bag levels 75 1", "bag levels 75 2"},
                                                                   {"bag leader 5 1", "bag leader 4 2"}}) {
        INFO(twice[0] << " | " << twice[1]);
        std::vector<std::string> lines = plain;
        lines.insert(lines.end(), twice.begin(), twice.end());
        CHECK_FALSE(parse_run(lines));
    }
    // What came along is told among the lines of the map; those of others are passed over there.
    const auto along = parse_along(std::vector<std::string>{"goal open 1 0", "along money 7", "ship 4 0 free"});
    REQUIRE(along);
    CHECK(along->money == 7);
    CHECK(parse_mission(std::vector<std::string>{"along money 7"}));

    run.bag.money = 5;
    CHECK(check_run(*package, run).empty());
    const auto without = package_of(two_maps(""));
    Run stranger = start_run(*without, Level::normal, 3);
    CHECK(check_run(*without, stranger).empty());
    stranger.bag.money = 5;
    CHECK(has(check_run(*without, stranger), "takes nothing along"));
}
