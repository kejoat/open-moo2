// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the page after a map and the card tell (#2929): a run reckoned on paper, ranks, the way with the places not
// seen, the author's lines, and the part `card` of saves and run files beside older and later programs.
#include "openmoo2/campaign/card.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/run_file.hpp"
#include "openmoo2/campaign/start.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;

namespace {

std::shared_ptr<const Package> package_of(std::string json) {
    const auto package = open_package(test::small_files(std::move(json)));
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    return *package;
}

// What the reader says about the file, mistakes and warnings.
std::string said_about(std::string json) {
    std::string out;
    for (const Problem& p : read_campaign(json).problems) {
        out += p.sentence() + "\n";
    }
    return out;
}

MapNumbers some_numbers(std::int64_t base) {
    MapNumbers out;
    for (std::size_t i = 0; i < kFigures; ++i) {
        out.figures.at(i) = base + static_cast<std::int64_t>(i);
    }
    out.leaders = {0b110U, 0U, 1U};
    return out;
}

// A story with a choice: first -> fork -> (left -> good | right -> bad | bad), both maps small.
std::string two_ways() {
    const auto map = [](std::string_view id, std::string_view to) {
        return "{ \"id\": \"" + std::string{id} +
               R"(", "kind": "map", "title": "title", "galaxy": { "source": "generated", "seed": 8, "size": 0 },
"empires": [{ "id": "me", "control": "human" }, { "id": "other", "control": "computer" }],
"goals": [{ "id": "one", "need": "required", "points": 30, "when": { "is": "turn_reached", "turn": 5 } }],
"links": [{ "on": "won", "to": ")" +
               std::string{to} + "\" }] },\n";
    };
    const std::string fork =
        R"({ "id": "fork", "kind": "choice", "title": "title", "text": "title", "options": [
{ "id": "l", "text": "title", "to": "left" }, { "id": "r", "text": "title", "to": "right" }, { "id": "b", "text": "title", "to": "bad" }] },
)";
    std::string json = test::with(test::small_campaign(), "{ \"on\": \"won\", \"to\": \"good\" }",
                                  "{ \"on\": \"won\", \"to\": \"fork\" }");
    return test::with(std::move(json), "{ \"id\": \"good\"",
                      fork + map("left", "good") + map("right", "bad") + "{ \"id\": \"good\"");
}

}  // namespace

TEST_CASE("campaign card: the sums of a run are those on paper", "[campaign][card]") {
    Run run;
    run.results = {{.station = "a", .result = "won", .turns = 20, .points = 150},
                   {.station = "b", .result = "won", .turns = 30, .attempts = 3, .points = 20}};
    MapNumbers a, b;
    a.set(Figure::battles_won, 3);
    a.set(Figure::ships_lost, 2);
    a.set(Figure::failed_turns, 0);
    b.set(Figure::battles_won, 4);
    b.set(Figure::failed_turns, 17);
    run.numbers = {a, b};
    CHECK(sum_of(run, Figure::battles_won) == 7);
    CHECK(turns_with_failed(run) == 20 + 30 + 17);
    CHECK(sum_of(run, Figure::ships_lost) == kNotKnown);  // the second map does not know it: no sum that is too small
    CHECK(sum_of(Run{}, Figure::battles_won) == kNotKnown);
    run.numbers.pop_back();  // of an older program
    CHECK(sum_of(run, Figure::battles_won) == kNotKnown);
    CHECK(numbers_of(run, 1) == MapNumbers{});
}

TEST_CASE("campaign card: the turns and the time of failed attempts go along to the one that counts",
          "[campaign][card]") {
    const auto package = package_of(test::with(test::small_campaign(), ", { \"on\": \"lost\", \"to\": \"bad\" }", ""));
    const Station& first = *package->campaign.station("first");
    const Run run = start_run(*package, Level::normal, 99);
    sim::MissionState state = start_map(run, make_mission(package->campaign, first.map, run.level));
    MapNumbers numbers;
    numbers.set(Figure::seconds, 100);
    numbers.set(Figure::battles_won, 1);

    state.result = "lost";
    const Run second = after_map(package->campaign, run, first, state, {.result = "lost", .turns = 12}, {}, numbers);
    REQUIRE(second.attempts == 2);
    CHECK(second.tried == Tried{.turns = 12, .seconds = 100});
    const Run third = after_map(package->campaign, second, first, state, {.result = "lost", .turns = 5}, {}, numbers);
    CHECK(third.tried == Tried{.turns = 17, .seconds = 200});
    state.result = "won";
    const Run behind = after_map(package->campaign, third, first, state,
                                 {.station = "first", .result = "won", .turns = 9, .attempts = 3}, {}, numbers);
    REQUIRE(behind.numbers.size() == 1);
    CHECK(behind.numbers[0].at(Figure::failed_turns) == 17);
    CHECK(behind.numbers[0].at(Figure::seconds) == 300);
    CHECK_FALSE(behind.tried);
    CHECK(turns_with_failed(behind) == 26);

    // An attempt an older program has played: the sum is not known, and never too small.
    Run gap = third;
    gap.tried.reset();
    const Run from_gap =
        after_map(package->campaign, gap, first, state, {.station = "first", .result = "won"}, {}, numbers);
    CHECK(from_gap.numbers.at(0).at(Figure::failed_turns) == kNotKnown);
    CHECK(from_gap.numbers.at(0).at(Figure::seconds) == kNotKnown);
    CHECK(from_gap.numbers.at(0).at(Figure::battles_won) == 1);
    // Who gives no numbers gets a run as it was before there was a card.
    const Run plain = after_map(package->campaign, run, first, state, {.station = "first", .result = "won"});
    CHECK(plain.numbers.empty());
}

TEST_CASE("campaign card: no medals and no points where no map and no ending has any", "[campaign][card]") {
    const auto of = [](const std::string& json) { return awards_of(package_of(json)->campaign); };
    const std::string all = test::small_campaign();
    CHECK(of(all).medals);
    CHECK(of(all).points);
    const std::string no_medals = test::with(all, "\"medals\": { \"gold_turns\": 5, \"silver_turns\": 10 },", "");
    CHECK_FALSE(of(no_medals).medals);
    CHECK(of(no_medals).points);
    const std::string only_ending = test::with(test::with(no_medals, "\"points\": 100,", ""), "\"points\": 40,", "");
    CHECK(of(only_ending).points);
    const std::string nothing = test::with(only_ending, ", \"points\": 50", "");
    CHECK_FALSE(of(nothing).points);
    CHECK_FALSE(rank_of(package_of(nothing)->campaign, Run{}, Ending{}));
    // Gold alone gives a medal and no points for speed.
    const Awards gold = of(test::with(nothing, "\"links\":", "\"medals\": { \"gold_turns\": 5 }, \"links\":"));
    CHECK(gold.medals);
    CHECK_FALSE(gold.points);
    const Awards silver = of(test::with(nothing, "\"links\":", "\"medals\": { \"silver_turns\": 5 }, \"links\":"));
    CHECK(silver.medals);
    CHECK(silver.points);
    const Awards never = of(test::with(all, "\"start\": \"first\",", "\"start\": \"first\", \"saving\": \"never\","));
    CHECK_FALSE(never.medals);
    CHECK_FALSE(never.points);
}

TEST_CASE("campaign card: the author's ranks at, below and above their borders", "[campaign][card]") {
    const auto package = package_of(test::with(
        test::small_campaign(), "\"nodes\":",
        R"("ranks": [{ "points": 10, "name": "title" }, { "points": 200, "name": "first.title" }], "nodes":)"));
    const Campaign& c = package->campaign;
    REQUIRE(c.ranks.size() == 2);
    const Ending& ending = c.station("good")->ending;  // 50 points
    const auto rank = [&](std::int64_t points, Level level = Level::normal) {
        Run run;
        run.level = level;
        run.results = {{.station = "first", .result = "won", .points = points, .level = level}};
        const auto now = rank_of(c, run, ending);
        return now ? now->name : std::string{"none"};
    };
    CHECK(rank(149) == "title");
    CHECK(rank(150) == "first.title");
    CHECK(rank(1'000'000) == "first.title");
    CHECK(rank(-41) == "none");
    CHECK(rank(-40) == "title");
    CHECK(rank(104, Level::hard) == "first.title");  // 154 x 130 % = 200
    CHECK(rank(103, Level::hard) == "title");        // 198
}

TEST_CASE("campaign card: without names of the author the rank goes by what could be had", "[campaign][card]") {
    const auto package = package_of(test::small_campaign());
    const Campaign& c = package->campaign;
    const Ending& ending = c.station("good")->ending;
    const auto rank = [&](std::int64_t points) {
        Run run;
        run.results = {{.station = "first", .result = "won", .points = points}};
        CHECK(points_to_have(c, run, ending) == 100 + 40 + 50);
        const auto now = rank_of(c, run, ending);
        REQUIRE(now.has_value());
        CHECK(now->name.empty());
        return now->place;
    };
    CHECK(rank(-50) == 0);
    CHECK(rank(-3) == 0);  // 47 of 190 = 24.7 %
    CHECK(rank(-2) == 1);  // 48 = 25.3 %
    CHECK(rank(45) == 2);  // 95 = exactly half
    CHECK(rank(44) == 1);
    CHECK(rank(139) == 3);
    CHECK(rank(140) == 4);  // all goals and the ending
    CHECK(rank(300) == 4);
}

TEST_CASE("campaign card: the lines of the author wait for the result and the story", "[campaign][card]") {
    const auto package = package_of(test::with(
        test::with(test::small_campaign(), "\"links\": [{ \"on\": \"won\"",
                   R"("result_lines": [{ "text": "title" }, { "on": "lost", "text": "bad.title" },
{ "when": { "is": "flag", "variable": "met" }, "text": "hello" }], "links": [{ "on": "won")"),
        "\"points\": 50",
        R"("points": 50, "card_lines": [{ "when": { "is": "counter", "variable": "trust", "at_least": 7 }, "text": "good.title" }])"));
    const Campaign& c = package->campaign;
    const std::vector<CardLine>& lines = c.station("first")->map.result_lines;
    REQUIRE(lines.size() == 3);
    using Keys = std::vector<std::string>;
    CHECK(lines_now(c, lines, {0, 5}, Level::normal, "won") == Keys{"title"});
    CHECK(lines_now(c, lines, {1, 5}, Level::normal, "won") == Keys{"title", "hello"});
    CHECK(lines_now(c, lines, {1, 5}, Level::normal, "fled") == Keys{"title", "hello"});
    CHECK(lines_now(c, lines, {1, 5}, Level::normal, "lost") == Keys{"bad.title"});
    const std::vector<CardLine>& card = c.station("good")->ending.card_lines;
    CHECK(lines_now(c, card, {0, 6}, Level::normal, "won").empty());
    CHECK(lines_now(c, card, {0, 7}, Level::normal, "won") == Keys{"good.title"});
    // Their texts are looked for like all others.
    const auto used = used_texts(c);
    CHECK(std::ranges::count(used, "good.title", &TextUse::key) == 1);
}

TEST_CASE("campaign card: mistakes of the author are told", "[campaign][card]") {
    const auto ranks = [](const std::string& list) {
        return said_about(test::with(test::small_campaign(), "\"nodes\":", "\"ranks\": " + list + ", \"nodes\":"));
    };
    const std::string good = said_about(test::small_campaign());
    CHECK(ranks(R"([{ "points": 0, "name": "title" }, { "points": 1, "name": "title" }])") == good);
    CHECK(ranks(R"([{ "points": 5, "name": "title" }, { "points": 5, "name": "title" }])").find("must rise") !=
          std::string::npos);
    CHECK(ranks(R"([{ "points": -1, "name": "title" }])") != good);
    CHECK(ranks(R"([{ "name": "title" }])") != good);
    CHECK(ranks(R"([{ "points": 5 }])") != good);
    std::string six = "[";
    for (int i = 0; i < 6; ++i) {
        six += (i == 0 ? "" : ", ") + std::string{"{ \"points\": "} + std::to_string(i) + ", \"name\": \"title\" }";
    }
    CHECK(ranks(six + "]") != good);
    const auto lines = [](const std::string& list) {
        return said_about(test::with(test::small_campaign(), "\"links\": [{ \"on\": \"won\"",
                                     "\"result_lines\": " + list + ", \"links\": [{ \"on\": \"won\""));
    };
    CHECK(lines(R"([{ "on": "fled", "text": "title" }])").find("waits for the result \"fled\"") != std::string::npos);
    CHECK(lines(R"([{ "on": "lost", "text": "title" }])") == good);
    CHECK(lines(R"([{ "when": { "is": "flag", "variable": "nobody" }, "text": "title" }])") != good);
    CHECK(said_about(test::with(test::small_campaign(), "\"points\": 50",
                                R"("points": 50, "card_lines": [{ "on": "won", "text": "title" }])")) != good);
}

TEST_CASE("campaign card: the way names the places he has come to and what he has not seen", "[campaign][card]") {
    const auto package = package_of(two_ways());
    const Campaign& c = package->campaign;
    Run run = start_run(*package, Level::normal, 7);
    run.results = {{.station = "first", .result = "won"}, {.station = "left", .result = "won"}};
    run.station = "good";
    const StoryWay way = way_through(c, run, {});
    REQUIRE(way.stops.size() == 3);
    CHECK(way.stops[0] == WayStop{.station = "first", .other = 0});
    CHECK(way.stops[1] == WayStop{.station = "left", .other = 2});  // the other map, and the ending at once
    CHECK(way.stops[2] == WayStop{.station = "good", .other = 0});
    CHECK(way.maps_unseen == 1);
    CHECK(way.endings_unseen == 1);
    // What he has seen on another way is not asked for again.
    const std::vector<std::string> seen{"first", "right", "bad"};
    const StoryWay all = way_through(c, run, seen);
    CHECK(all.stops[1].other == 0);
    CHECK(all.maps_unseen + all.endings_unseen == 0);
    // A defeat that leads to another ending is a way not seen, too.
    run.results = {{.station = "first", .result = "lost"}};
    run.station = "bad";
    const StoryWay lost = way_through(c, run, {});
    REQUIRE(lost.stops.size() == 2);
    CHECK(lost.stops[1] == WayStop{.station = "bad", .other = 2});
}

TEST_CASE("campaign card: who served at the end of every map", "[campaign][card]") {
    Run run;
    run.results = {{.station = "a"}, {.station = "b"}};
    run.numbers = {some_numbers(1), some_numbers(2)};
    CHECK(leaders_all_the_way(run) == std::vector<int>{1, 2, 64});
    run.numbers[1].leaders = {0b100U, 0U, 0U};
    CHECK(leaders_all_the_way(run) == std::vector<int>{2});
    run.numbers[1].leaders.reset();
    CHECK(leaders_all_the_way(run).empty());
    run.results.pop_back();
    CHECK(leaders_all_the_way(run).empty());  // one map is no way
}

TEST_CASE("campaign card: its part of a save comes back, and a strange line says nothing", "[campaign][card]") {
    Run run{.campaign = "test.small",
            .version = "1",
            .sha256 = std::string(64, 'a'),
            .station = "third",
            .attempts = 3,
            .results = {{.station = "a", .result = "won", .turns = 20, .points = 9},
                        {.station = "b", .result = "fled", .turns = 4}},
            .numbers = {some_numbers(5), MapNumbers{}},
            .tried = Tried{.turns = 30, .seconds = kNotKnown}};
    const auto read = [&](std::vector<std::string> lines) {
        Run back = run;
        back.numbers.clear();
        back.tried.reset();
        Run* const one = &back;
        read_card(lines, std::span{&one, 1});
        return back;
    };
    const std::vector<std::string> lines = card_lines(run, Playing{.turn = 12, .seconds = 777});
    REQUIRE(lines.size() == 3);
    CHECK(read(lines) == run);
    CHECK(seconds_played(lines, run, 12) == 777);
    CHECK(seconds_played(lines, run, 13) == kNotKnown);  // an older program has played on since
    Run other = run;
    other.attempts = 4;
    CHECK(seconds_played(lines, other, 12) == kNotKnown);
    // The run's own lines know nothing of it: an older program reads the same as before.
    CHECK(run_lines(run) == run_lines(read({})));
    // A later program may write more words and more lines.
    std::vector<std::string> later = lines;
    later[0] += " 5 later";
    later.push_back("medal 1 2 3");
    CHECK(read(later) == run);
    // What is damaged or of another map takes nothing else with it.
    for (const std::string& bad : {std::string{}, std::string{"map"}, std::string{"map 0 a 20"}, std::string(5000, ' '),
                                   test::with(lines[0], "map 0 a 20", "map 0 a 21"),
                                   test::with(lines[0], "map 0 a 20 1 9 5", "map 0 a 20 1 9 x"),
                                   test::with(lines[0], "map 0 a 20 1 9 5", "map 0 a 20 1 9 -2"),
                                   test::with(lines[0], "map 0 a 20 1 9 5", "map 0 a 20 1 9 1000000001")}) {
        INFO(bad);
        const Run back = read({bad, lines[1]});
        CHECK(back.numbers.empty());
        CHECK(back.tried == run.tried);
    }
}

TEST_CASE("campaign card: the file of a run has it in a part that older programs pass over", "[campaign][card][runs]") {
    const auto at = [](std::string station, std::vector<MapResult> results, std::vector<MapNumbers> numbers) {
        return Entrance{.run = {.campaign = "test.small",
                                .version = "1",
                                .sha256 = std::string(64, 'a'),
                                .station = std::move(station),
                                .results = std::move(results),
                                .numbers = std::move(numbers)}};
    };
    const MapResult a{.station = "first", .result = "won", .turns = 3, .points = 10};
    RunFile file{.ruler = "R", .files = {1}};
    (void)take_entrance(file, at("first", {}, {}));
    const auto plain = write_run_file(file);
    (void)take_entrance(file, at("fork", {a}, {some_numbers(1)}));
    file.current = take_entrance(file, at("left", {a}, {some_numbers(1)}));
    const auto bytes = write_run_file(file);
    const auto text = [](const auto& b) { return std::string{b.begin(), b.end()}; };
    CHECK(text(plain).find("card") == std::string::npos);  // nothing to tell: the file as it was before
    REQUIRE(text(bytes).find("card") != std::string::npos);
    CHECK(text(bytes).find("map 0 first") == text(bytes).rfind("map 0 first"));  // each map once
    const auto back = read_run_file(bytes);
    REQUIRE(back.has_value());
    CHECK(*back == file);
    CHECK(write_run_file(*back) == bytes);

    // The same visit, whatever the card knows of it, and the newer attempt brings its own numbers.
    Entrance again = at("left", {a}, {});
    again.run.attempts = 2;
    again.run.tried = Tried{.turns = 8, .seconds = 9};
    CHECK(same_visit(file.entrances[2].run, again.run));
    CHECK(take_entrance(file, again) == 2);
    CHECK(file.entrances[2].run.tried == again.run.tried);
    CHECK(file.entrances[2].run.numbers.size() == 1);
    CHECK_FALSE(begin_again(file, 2, 5).entrances.back().run.tried);  // a new run tries it for the first time
}
