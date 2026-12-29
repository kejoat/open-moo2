// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Somebody speaks (#1937): the scenes of a campaign and the steps with a room or a clip, each mistake of an author, a
// scene that waits in a save, and the sample that uses each room once.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/start.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::with;

namespace {

constexpr std::string_view kNodes = "\"nodes\": [";
constexpr std::string_view kMessage = R"({ "do": "message", "from": "rival", "text": "hello" })";

// The small campaign with two scenes: one on its map, one in a sequence behind it, which has a step of each kind.
std::string rooms() {
    std::string json = with(small_campaign(), kNodes, R"("scenes": [
{ "id": "offer", "room": { "scene": "audience", "race": 5 }, "talk": [
{ "by": "rival", "text": "offer.one" },
{ "by": { "leader": 12 }, "when": { "is": "flag", "variable": "met" }, "text": "offer.two" }] },
{ "id": "plain", "talk": [{ "by": { "name": "keeper" }, "text": "plain.one" }] }],
"nodes": [
{ "id": "tale", "kind": "sequence", "title": "tale.title", "steps": [
{ "show": "text", "text": "tale.one" },
{ "show": "game_scene", "scene": "council", "race": 2, "by": { "name": "keeper" }, "text": "tale.hall" },
{ "show": "game_video", "clip": "defeat", "text": "tale.film" },
{ "show": "scene", "scene": "plain" }], "links": [{ "to": "good" }] },)");
    json = with(std::move(json), kMessage, R"({ "do": "scene", "scene": "offer" })");
    return with(std::move(json), "{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"tale\" }");
}

Campaign read(const std::string& json) {
    ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign.has_value());
    return std::move(*r.campaign);
}

// A mistake (or a warning) with both sentences and the line of `at` in the changed file.
void says(std::string_view from, std::string_view to, std::string_view en, std::string_view de, bool warning = false,
          std::string_view at = {}) {
    const std::string json = with(rooms(), from, to);
    const ReadResult r = read_campaign(json);
    const auto found = std::ranges::find_if(
        r.problems, [&](const Problem& p) { return p.sentence(false).find(en) != std::string::npos; });
    INFO("looked for: " << en << "\n" << sentences_of(r.problems) << "\n" << sentences_of(r.problems, true));
    REQUIRE(found != r.problems.end());
    CHECK(found->warning == warning);
    CHECK(found->file == "campaign.json");
    CHECK(found->sentence(true).find(de) != std::string::npos);
    CHECK(r.campaign.has_value() == warning);
    const std::size_t place = json.find(at.empty() ? to : at);
    REQUIRE(place != std::string::npos);
    CHECK(found->line == 1 + static_cast<std::uint32_t>(
                                 std::count(json.begin(), json.begin() + static_cast<std::ptrdiff_t>(place), '\n')));
}

std::vector<int> indices(const std::vector<sim::WaitingScene>& scenes) {
    std::vector<int> out;
    for (const sim::WaitingScene& s : scenes) {
        out.push_back(s.scene);
    }
    return out;
}

}  // namespace

TEST_CASE("campaign rooms: scenes and the steps with a room, a clip or a scene are read", "[campaign]") {
    const Campaign c = read(rooms());
    REQUIRE(c.scenes.size() == 2);
    const Scene& offer = *c.scene("offer");
    CHECK(offer.room == Room{.kind = RoomKind::audience, .race = 5});
    REQUIRE(offer.talk.size() == 2);
    CHECK(offer.talk[0].by == Speaker{.empire = "rival"});
    CHECK(offer.talk[1].by == Speaker{.leader = 12});
    CHECK(c.scene("plain")->room.kind == RoomKind::box);
    CHECK(c.scene("nobody") == nullptr);
    const std::vector<Step>& steps = c.station("tale")->sequence.steps;
    REQUIRE(steps.size() == 4);
    CHECK(steps[0].kind == StepKind::text);
    CHECK(steps[1].kind == StepKind::room);
    CHECK(steps[1].room == Room{.kind = RoomKind::council, .race = 2});
    CHECK(steps[1].by == Speaker{.name = "keeper"});
    CHECK(steps[2].kind == StepKind::clip);
    CHECK(kClipNames.at(static_cast<std::size_t>(steps[2].clip)) == "defeat");
    CHECK(steps[3].kind == StepKind::scene);
    // The rules of the map name the scene by its place.
    const sim::Mission mission = make_mission(c, c.station("first")->map, Level::normal);
    CHECK(mission.scenes == 2);
    REQUIRE(mission.triggers.at(0).then.size() == 1);
    CHECK(mission.triggers[0].then[0].kind == sim::CampaignOrderKind::show_scene);
    CHECK(mission.triggers[0].then[0].index == 0);
    CHECK(scenes_of(c, *c.station("first")) == std::vector<std::size_t>{0});
    CHECK(scenes_of(c, *c.station("tale")) == std::vector<std::size_t>{1});
    // A line for a flag is said when the flag is set.
    CHECK(shown_now(c, offer.talk, {0, 5}, Level::normal).size() == 1);
    CHECK(shown_now(c, offer.talk, {1, 5}, Level::normal).size() == 2);
}

TEST_CASE("campaign rooms: only a scene that waits stands in the save", "[campaign]") {
    const Campaign c = read(rooms());
    sim::MissionState state = sim::start_mission(make_mission(c, c.station("first")->map, Level::normal), {0, 5});
    const auto scene_lines = [&state] {
        return std::ranges::count_if(mission_lines(state),
                                     [](const std::string& line) { return line.starts_with("scene "); });
    };
    CHECK(scene_lines() == 0);
    state.scenes = {{.scene = 1, .turn = 3}};
    CHECK(scene_lines() == 1);
    state.scenes.clear();  // as after it was shown
    CHECK(scene_lines() == 0);
}

TEST_CASE("campaign rooms: a campaign without them is the one of before", "[campaign]") {
    const Campaign c = read(small_campaign());
    CHECK(c.scenes.empty());
    const sim::Mission mission = make_mission(c, c.station("first")->map, Level::normal);
    CHECK(mission.scenes == 0);
}

TEST_CASE("campaign rooms: each mistake is a sentence with its line and value, in both languages",
          "[campaign][authors]") {
    constexpr std::string_view kRoom = R"("room": { "scene": "audience", "race": 5 })";
    // The room.
    says(kRoom, R"("room": { "scene": "kitchen" })",
         R"("scene" must be one of audience, news, invaders, council, leader)", R"("scene" kann audience, news)");
    says(kRoom, R"("room": { "scene": "audience" })", R"(needs "race")", R"(braucht "race")");
    says(kRoom, R"("room": { "scene": "audience", "race": 13 })", "13 does not fit here (race)",
         "13 passt hier nicht (race)");
    says(kRoom, R"("room": { "scene": "news", "race": 5 })", R"("race" is for the rooms)",
         R"("race" gibt es nur in den Räumen)");
    says(kRoom, R"("room": { "scene": "leader" })", R"(needs "leader")", R"(braucht "leader")");
    says(kRoom, R"("room": { "scene": "leader", "leader": 67 })", "67 does not fit here (leader)",
         "67 passt hier nicht (leader)");
    says(kRoom, R"("room": { "scene": "news", "leader": 3 })", "who speaks stands in \"by\"",
         "wer spricht, steht in \"by\"");
    says(kRoom, R"("room": { "scene": "news", "colour": 3 })", "does not know \"colour\"", "kennt \"colour\" nicht");
    // The speaker.
    says(R"("by": "rival")", R"("by": "stranger")", "In the scene \"offer\" the empire \"stranger\" speaks",
         "In der Szene \"offer\" spricht das Reich \"stranger\"");
    says(R"("by": "rival")", R"("by": 7)", "\"by\" must be the id of an empire",
         "\"by\" muss die id eines Reichs sein");
    says(R"("by": "rival")", R"("by": { })", "one of them", "eines davon");
    says(R"("by": "rival")", R"("by": { "leader": 1, "name": "keeper" })", "one of them", "eines davon");
    says(R"("by": { "leader": 12 })", R"("by": { "leader": 99 })", "99 does not fit here", "99 passt hier nicht");
    says(R"({ "id": "plain", "talk": [{ "by": { "name": "keeper" })", R"({ "id": "plain", "talk": [{ "by": "rival")",
         "it is shown between two maps", "zwischen zwei Karten gezeigt");
    says(R"("race": 2, "by": { "name": "keeper" })", R"("race": 2, "by": "rival")", "\"by\" names the empire rival",
         "\"by\" nennt das Reich rival");
    // The names of scenes.
    says(R"({ "do": "scene", "scene": "offer" })", R"({ "do": "scene", "scene": "offers" })",
         "There is no scene \"offers\"", "Es gibt keine Szene \"offers\"");
    says(R"("show": "scene", "scene": "plain")", R"("show": "scene", "scene": "plane")", "There is no scene \"plane\"",
         "Es gibt keine Szene \"plane\"");
    says(R"("id": "plain")", R"("id": "offer")", "two of the scene offer", "die Szene offer gibt es zweimal", false,
         R"({ "id": "offer", "talk")");
    says(R"({ "show": "scene", "scene": "plain" })", R"({ "show": "text", "text": "tale.one" })",
         "Nobody ever hears the scene \"plain\"", "Die Szene \"plain\" hört niemand", true, R"("id": "plain")");
    says(R"("variable": "met" }, "text": "offer.two")", R"("variable": "seen" }, "text": "offer.two")",
         "nothing with the name \"seen\"", "nichts mit dem Namen \"seen\"");
    says(R"({ "is": "flag", "variable": "met" }, "text": "offer.two")",
         R"({ "is": "treasury", "who": "rival", "at_least": 3 }, "text": "offer.two")", "stands outside of a map",
         "steht außerhalb einer Karte");
    // The clip.
    says(R"("clip": "defeat")", R"("clip": "defeet")", "do you mean \"defeat\"?", "meinst du \"defeat\"?");
    says(R"("clip": "defeat", )", "", "needs \"clip\"", "braucht \"clip\"", false, "\"game_video\"");
    // Between two maps the galaxy does not change.
    says(R"("links": [{ "to": "good" }] },)",
         R"("then": [{ "do": "scene", "scene": "plain" }], "links": [{ "to": "good" }] },)",
         "only \"set_flag\" and \"add\" are possible", "Nur \"set_flag\" und \"add\" sind möglich");
}

TEST_CASE("campaign rooms: at most 200 scenes with 1 to 40 lines each", "[campaign][authors]") {
    const auto with_lines = [](std::size_t lines) {
        std::string talk;
        for (std::size_t i = 0; i < lines; ++i) {
            talk += std::string{i == 0 ? "" : ", "} + R"({ "text": "plain.one" })";
        }
        return with(rooms(), R"([{ "by": { "name": "keeper" }, "text": "plain.one" }])", "[" + talk + "]");
    };
    CHECK(read_campaign(with_lines(40)).campaign.has_value());
    CHECK_FALSE(read_campaign(with_lines(41)).campaign.has_value());
    CHECK_FALSE(read_campaign(with_lines(0)).campaign.has_value());
    const auto with_scenes = [](std::size_t more) {
        std::string list;
        for (std::size_t i = 0; i < more; ++i) {
            list += "{ \"id\": \"s" + std::to_string(i) + "\", \"talk\": [{ \"text\": \"plain.one\" }] },\n";
        }
        return with(rooms(), "\"scenes\": [", "\"scenes\": [" + list);
    };
    CHECK(read_campaign(with_scenes(198)).campaign.has_value());
    CHECK_FALSE(read_campaign(with_scenes(199)).campaign.has_value());
}

TEST_CASE("campaign rooms: the words of a scene are looked for and know the map that shows it", "[campaign]") {
    PackageFiles files = test::small_files(with(rooms(), "[\"en\", \"de\"]", "[\"en\"]"));
    auto package = open_package(files);
    REQUIRE_FALSE(package);
    const std::string missing = sentences_of(package.error());
    INFO(missing);
    for (const std::string key : {"offer.one", "offer.two", "plain.one", "keeper", "tale.hall", "tale.film"}) {
        CHECK(missing.find("\"" + key + "\"") != std::string::npos);
    }
    files.files[1].second =
        with(files.files[1].second, "{ \"title\"",
             "{ \"offer.one\": \"{place:gate} {empire:rival}\", \"offer.two\": \"{place:door}\", \"plain.one\": "
             "\"{place:gate}\", \"keeper\": \"K \u00E9\", \"tale.title\": \"T\", \"tale.one\": \"1\", \"tale.hall\": "
             "\"2\", \"tale.film\": \"3\", \"title\"");
    package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    const std::string told = sentences_of((*package)->warnings);
    INFO(told);
    CHECK(told.find("{place:door}") != std::string::npos);
    CHECK(told.find("{place:gate}") == std::string::npos);
    CHECK(told.find("{empire:rival}") == std::string::npos);
    CHECK(told.find("\"keeper\" has signs") != std::string::npos);  // it names the letter
    CHECK((*package)->warnings.size() == 2);
}

TEST_CASE("campaign rooms: what the race decides about a line is decided at the start, the scenes keep their places",
          "[campaign]") {
    const std::string five = R"({ "is": "chosen", "option": "race", "one_of": [5] })";
    std::string json = with(rooms(), "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2");
    json = with(json, R"("by": "rival", "text")", R"("by": "rival", "when": )" + five + R"(, "text")");
    json = with(json, R"({ "is": "flag", "variable": "met" }, "text": "offer.two")", five + R"(, "text": "offer.two")");
    const Campaign c = read(json);
    Choices choices = first_choices(c);
    const Campaign three = settled(c, choices, Level::normal);
    choices.set(StartOption::race, 5);
    const Campaign fifth = settled(c, choices, Level::normal);
    REQUIRE(three.scenes.size() == 2);
    CHECK(three.scenes[0].talk.empty());
    CHECK(three.scenes[1].id == "plain");
    CHECK(fifth.scenes.at(0).talk.size() == 2);
}

TEST_CASE("campaign rooms: scenes that wait come back out of a save in their order; other lines are damaged",
          "[campaign]") {
    const Campaign c = read(rooms());
    const sim::Mission mission = make_mission(c, c.station("first")->map, Level::normal);
    sim::MissionState state = sim::start_mission(mission, {0, 5});
    state.scenes = {{.scene = 1, .turn = 3}, {.scene = 0, .turn = 4}};
    const std::vector<std::string> lines = mission_lines(state);
    CHECK(std::ranges::count(lines, "scene 1 3") == 1);
    const auto back = parse_mission(lines);
    REQUIRE(back);
    CHECK(*back == state);
    CHECK(sim::fits_mission(mission, *back));
    CHECK(indices(back->scenes) == std::vector<int>{1, 0});
    for (const char* const line :
         {"scene", "scene 1", "scene 0 x", "scene -1 3", "scene 200 3", "scene 1 -1", "scene 1 3 0", "scene  1"}) {
        INFO(line);
        CHECK_FALSE(parse_mission(std::vector<std::string>{line}));
    }
    CHECK_FALSE(parse_mission(std::vector<std::string>{"scene 1 3", "scene 1 4"}));  // each waits once
    // One the campaign does not have, or the same twice.
    state.scenes = {{.scene = 2, .turn = 3}};
    CHECK_FALSE(sim::fits_mission(mission, state));
    state.scenes = {{.scene = 1, .turn = 3}, {.scene = 1, .turn = 4}};
    CHECK_FALSE(sim::fits_mission(mission, state));
}

TEST_CASE("campaign rooms: the sample uses each room, without a warning", "[campaign]") {
    const auto files = read_folder(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs" / "design" / "campaign-format" /
                                   "the-visitors");
    REQUIRE(files);
    const auto package = open_package(*files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    INFO(sentences_of((*package)->warnings));
    CHECK((*package)->warnings.empty());
    const Campaign& c = (*package)->campaign;
    std::multiset<RoomKind> used;
    for (const Scene& s : c.scenes) {
        used.insert(s.room.kind);
    }
    RoomKind before = RoomKind::box;
    for (const Station& s : c.stations) {
        for (const Step& step : s.sequence.steps) {
            if (step.kind == StepKind::room && step.room.kind != before) {
                used.insert(before = step.room.kind);
            }
        }
    }
    for (const RoomKind kind :
         {RoomKind::box, RoomKind::audience, RoomKind::news, RoomKind::invaders, RoomKind::council, RoomKind::leader}) {
        CHECK(used.contains(kind));
    }
}
