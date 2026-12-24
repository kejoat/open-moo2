// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading a campaign (#620): the model, every kind of mistake with its sentence, the texts and the packed files.
#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/texts.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::small_files;
using openmoo2::test::with;

namespace {

// All sentences of the reader for a file, one per line.
std::string told(const std::string& json) {
    const ReadResult r = read_campaign(json);
    CHECK_FALSE(r.campaign.has_value());
    return sentences_of(r.problems);
}

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_CASE("campaign: a small campaign is read with all its parts", "[campaign]") {
    const ReadResult r = read_campaign(small_campaign());
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    CHECK(r.problems.empty());
    const Campaign& c = *r.campaign;
    CHECK(c.id == "test.small");
    CHECK(c.saving == Saving::any_time);
    CHECK_FALSE(c.rule_options.empty());  // the recommended rules are the default
    const Station* first = c.station("first");
    REQUIRE(first != nullptr);
    const Map& map = first->map;
    CHECK(map.seed == 7U);
    CHECK(empire_number(map, "player") == 0);  // the human is always the first empire of a game
    CHECK(empire_number(map, "rival") == 1);
    CHECK(empire_number(map, "third") == 2);
    CHECK(empire_number(map, "nobody") == -1);
    CHECK(place_star(map, "gate") == 3);
    REQUIRE(map.goals.size() == 2);
    CHECK(map.goals[0].until_turn.at(Level::hard) == 10);
    CHECK(c.station("bad")->ending.victory == false);

    const sim::Mission hard = make_mission(c, map, Level::hard);
    REQUIRE(hard.goals.size() == 2);
    CHECK(hard.goals[0].until_turn == 10);
    CHECK(hard.goals[0].when.who == 0);
    CHECK(hard.goals[0].when.amount == 3);
    CHECK(hard.failures[0].when.who == 1);
    CHECK(hard.failures[0].when.star == 3);
    CHECK(hard.triggers[0].then[0].text == "hello");
    CHECK(check_places(map, 20).empty());
    CHECK(contains(check_places(map, 3), "gate"));
}

TEST_CASE("campaign: a campaign that must not be saved says so", "[campaign]") {
    const ReadResult r =
        read_campaign(with(small_campaign(), "\"start\": \"first\",", "\"start\": \"first\", \"saving\": \"never\","));
    REQUIRE(r.campaign);
    CHECK(r.campaign->saving == Saving::never);
}

TEST_CASE("campaign: every mistake is a sentence with its line and station", "[campaign]") {
    struct Case {
        std::string_view from, to, says;
    };
    const std::vector<Case> cases{
        {"\"start\": \"first\"", "\"start\": \"nowhere\"", "\"start\" names the station nowhere"},
        {"\"start\": \"first\",", "\"start\": \"first\", \"start\": \"first\",", "duplicate property"},
        {"\"start\": \"first\",", "\"start\": \"first\", \"colour\": 1,", "does not know \"colour\""},
        {"\"start\": \"first\"", "\"start\": \"First!\"", "must be an id"},
        {"\"format\": \"openmoo2-campaign\"", "\"format\": \"other\"", "\"format\" must be"},
        {"\"format_version\": \"1.0\"", "\"format_version\": \"2.0\"", "needs a newer version of OpenMOO2"},
        {"\"format_version\": \"1.0\"", "\"format_version\": 1.0", "\"format_version\" must be like"},
        {"\"race\": 3", "\"race\": 13", "whole number from 0 to 12, not 13"},
        {"\"race\": 3", "\"race\": 3.5", "not 3.5"},
        {"\"race\": 3", "\"race\": \"ask\"", "cannot play it yet"},
        {"\"type\": \"flag\"", "\"type\": \"word\"", "must be one of flag, counter"},
        {"\"id\": \"trust\"", "\"id\": \"met\"", "two of the variable met"},
        {"\"kind\": \"map\"", "\"kind\": \"sequence\"", "a station of the kind \"sequence\" is part of the format"},
        {"\"seed\": 7", "\"seed\": \"random\"", "cannot name a star as a place"},
        {"\"seed\": 7", "\"seed\": -1", "from 0 to 4294967295"},
        {"\"source\": \"generated\"", "\"source\": \"hand_made\"", "a hand-made galaxy is part of the format"},
        {"\"id\": \"third\", \"control\": \"computer\"", "\"id\": \"third\", \"control\": \"human\"", "not 2"},
        {"\"id\": \"third\"", "\"id\": \"rival\"", "two of the empire rival"},
        {"\"id\": \"third\",", "\"id\": \"third\", \"race\": 4,", "\"race\" of an empire"},
        {"\"is\": \"owns_systems\", \"who\": \"player\"", "\"is\": \"owns_systems\", \"who\": \"nobody\"",
         "there is no empire nobody"},
        {"\"is\": \"owns_systems\"", "\"is\": \"dances\"", "there is no condition \"dances\""},
        {"\"is\": \"owns_systems\"", "\"is\": \"battle_won\"", "the condition \"battle_won\" is part of the format"},
        {"\"count\": 3", "\"turn\": 3", "does not know \"turn\""},
        {"\"at_least\": 500", "\"at_least\": \"many\"", "\"at_least\" must be a whole number"},
        {"\"place\": \"gate\"", "\"place\": \"door\"", "there is no place door"},
        {"\"do\": \"message\"", "\"do\": \"spawn_monster\"", "the effect \"spawn_monster\" is part of the format"},
        {"\"do\": \"message\"", "\"do\": \"sing\"", "there is no effect \"sing\""},
        {"\"easy\": 30, ", "", "needs \"easy\""},
        {"{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"heaven\" }",
         "leads to the station heaven"},
        {"{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"peace\", \"to\": \"good\" }", "gives the result peace"},
        {"{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"first\" }", "makes a circle"},
        {"\"need\": \"required\"", "\"need\": \"optional\"", "nothing wins this map"},
    };
    for (const Case& c : cases) {
        const std::string all = told(with(small_campaign(), c.from, c.to));
        INFO(c.to << "\n" << all);
        CHECK(contains(all, c.says));
        CHECK(contains(all, "campaign.json"));
    }
    // The line and the station are named.
    const std::string at = told(with(small_campaign(), "\"count\": 3", "\"count\": 0"));
    INFO(at);
    CHECK(contains(at, "campaign.json, line 13, station first: \"count\" must be a whole number from 1"));
}

TEST_CASE("campaign: a newer minor version is read with warnings", "[campaign]") {
    const ReadResult r = read_campaign(with(with(small_campaign(), "\"1.0\"", "\"1.7\""), "\"start\": \"first\",",
                                            "\"start\": \"first\", \"weather\": \"rain\","));
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    REQUIRE(r.problems.size() == 2);
    CHECK(std::ranges::all_of(r.problems, &Problem::warning));
}

TEST_CASE("campaign: conditions inside conditions have a limit", "[campaign]") {
    const std::string simple = "{ \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }";
    std::string four = simple, five = simple;
    for (int i = 0; i < 3; ++i) {
        four = "{ \"not\": " + four + " }";
    }
    for (int i = 0; i < 4; ++i) {
        five = "{ \"any\": [" + five + "] }";
    }
    CHECK(read_campaign(with(small_campaign(), simple, four)).campaign.has_value());
    CHECK(contains(told(with(small_campaign(), simple, five)), "at most 4 levels"));
}

TEST_CASE("campaign: the number of problems told is limited, and a huge file is refused", "[campaign]") {
    std::string keys;
    for (int i = 0; i < 200; ++i) {
        keys += "\"k" + std::to_string(i) + "\": 1, ";
    }
    const ReadResult r = read_campaign(with(small_campaign(), "\"start\":", keys + "\"start\":"));
    CHECK(r.problems.size() == kMaxProblems);
    CHECK_FALSE(r.campaign);
    CHECK(contains(told(std::string(2 * 1024 * 1024, ' ')), "at most 1048576"));
}

TEST_CASE("campaign: the design's large example names what cannot be played yet, the small one can be played",
          "[campaign]") {
    const auto folder = std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs" / "design" / "campaign-format";
    const auto large = read_folder(folder / "example");
    REQUIRE(large);
    const auto refused = open_package(*large);
    REQUIRE_FALSE(refused);
    for (const Problem& p : refused.error()) {
        INFO(p.sentence());
        CHECK((p.warning || contains(p.text, "cannot play it yet")));
    }
    const auto small = read_folder(folder / "one-map" / "campaign.json");
    REQUIRE(small);
    CHECK(small->files.size() == 3);
    const auto package = open_package(*small);
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    INFO(sentences_of((*package)->warnings));
    CHECK((*package)->warnings.empty());
    CHECK_FALSE(read_folder(folder / "no-such-folder"));
}

TEST_CASE("campaign: missing texts are mistakes in the default language and warnings in others", "[campaign]") {
    const auto package = open_package(small_files());
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    CHECK((*package)->warnings.size() == 5);  // the German file is missing
    CHECK((*package)->texts.find("title", "de") == "Small");
    CHECK((*package)->texts.find("no.such.key", "de") == "no.such.key");

    PackageFiles files = small_files();
    files.files[1].second = "{ \"title\": \"Small\" }";
    const auto missing = open_package(files);
    REQUIRE_FALSE(missing);
    CHECK(contains(sentences_of(missing.error()), "text/en.json, station first: the text first.title is missing"));
    files.files[1].second = "{ \"title\": 5, \"UPPER\": \"x\", \"bell\": \"\\u0007\" }";
    CHECK(contains(sentences_of(open_package(files).error()), "control character"));
    CHECK_FALSE(open_package(PackageFiles{}));
}

TEST_CASE("campaign: placeholders take names of the game, unknown ones stay", "[campaign]") {
    const auto package = open_package(small_files());
    REQUIRE(package);
    const Campaign& c = (*package)->campaign;
    NameSource names;
    names.empire = [](int e) { return "Empire" + std::to_string(e); };
    names.place_star = [](int s) { return "Star" + std::to_string(s); };
    names.race = [](int r) { return r == 5 ? std::string{"Fives"} : std::string{}; };
    names.ruler = "Ada";
    const std::vector<std::int64_t> variables{1, 8};
    const TextContext context{
        .campaign = &c, .map = &c.station("first")->map, .variables = &variables, .names = &names, .language = "en"};
    CHECK(say((*package)->texts, "hello", context) == "We, Empire1, saw Ada at Star3.");
    CHECK(fill_placeholders("{race:5} {race:6} {counter:trust} {counter:none} {what} {race:x} { {", context) ==
          "Fives 6 8 {counter:none} {what} {race:x} { {");
    CHECK(unknown_placeholders("{race:5} {what} {race:x} {ruler:1}") ==
          std::vector<std::string>{"what", "race:x", "ruler:1"});
}

TEST_CASE("campaign: goals without a text get a sentence in both languages", "[campaign]") {
    const auto package = open_package(small_files());
    REQUIRE(package);
    const Campaign& c = (*package)->campaign;
    const Map& map = c.station("first")->map;
    NameSource names;
    names.empire = [](int) { return std::string{"Rivals"}; };
    names.place_star = [](int) { return std::string{"Sol"}; };
    TextContext context{.campaign = &c, .map = &map, .names = &names, .language = "en", .level = Level::normal};
    const Texts& texts = (*package)->texts;
    CHECK(goal_sentence(texts, map.goals[0], context) == "Hold 3 star systems, 2 turns in a row, by stardate 3502.0");
    CHECK(goal_sentence(texts, map.goals[1], context) == "Save 500 BC");
    CHECK(failure_sentence(texts, map.failures[0], context) == "Rivals: holds the system Sol, 2 turns in a row");
    context.language = "de";
    CHECK(goal_sentence(texts, map.goals[0], context) ==
          "3 Sternsysteme halten, 2 Züge hintereinander, bis Sternzeit 3502,0");
}

TEST_CASE("campaign: the files survive a save, damaged bytes are refused", "[campaign]") {
    const PackageFiles files = small_files();
    const std::vector<std::uint8_t> packed = pack_files(files);
    const auto back = unpack_files(packed);
    REQUIRE(back);
    CHECK(back->files == files.files);
    for (std::size_t cut = 0; cut < packed.size(); cut += 97) {
        CHECK_FALSE(unpack_files(std::span{packed}.first(cut)));
    }
    std::vector<std::uint8_t> more = packed;
    more.push_back(0);
    CHECK_FALSE(unpack_files(more));
    PackageFiles stranger = files;
    stranger.files.emplace_back("../evil.exe", "x");
    CHECK_FALSE(unpack_files(pack_files(stranger)));
}
