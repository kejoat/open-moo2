// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Slips of an author that the checks have to name before somebody plays the campaign: a map one of the races cannot
// win, numbers the game does not have, a value twice, a name that is cut. A game that was saved with one of them still
// opens.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/script.hpp"
#include "openmoo2/campaign/start.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::small_files;
using openmoo2::test::with;

namespace {

constexpr std::string_view kPlayer = "\"player\": { \"race\": 3, \"banner\": 2 },";
constexpr std::string_view kTwoRaces = "\"player\": { \"race\": [3, 5], \"banner\": 2 },";
constexpr std::string_view kOwns = "{ \"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }";
constexpr std::string_view kTreasury = "{ \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }";
constexpr std::string_view kMessage = "{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }";
constexpr std::string_view kEnglishOnly = "[\"en\"]";
constexpr std::string_view kBoth = "[\"en\", \"de\"]";

using Changes = std::initializer_list<std::pair<std::string_view, std::string_view>>;

std::string changed(Changes all, std::string out = small_campaign()) {
    for (const auto& [from, to] : all) {
        out = with(std::move(out), from, to);
    }
    return out;
}
// The small campaign without stars of its own, for two races.
std::string for_two(Changes all) {
    return changed(all, changed({{"\"seed\": 7", "\"seed\": \"random\""},
                                 {"\"places\": [{ \"id\": \"gate\", \"star\": 3 }],\n", ""},
                                 {"\"failures\": [{ \"id\": \"gate_lost\", \"when\": { \"is\": \"owns_star\", \"who\": "
                                  "\"rival\", \"place\": \"gate\" }, \"hold_turns\": 2 }],\n",
                                  ""},
                                 {kPlayer, kTwoRaces}}));
}
bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// What the checks say of a file: a mistake with this sentence, and only a warning when a saved game brings it.
void says(const std::string& json, std::string_view english, std::string_view german) {
    const ReadResult r = read_campaign(json);
    const std::string en = sentences_of(r.problems), de = sentences_of(r.problems, true);
    INFO(en << "\n" << de);
    CHECK_FALSE(r.campaign.has_value());
    CHECK(contains(en, english));
    CHECK(contains(de, german));
    const ReadResult saved = read_campaign(json, "campaign.json", FilesFrom::save);
    INFO(sentences_of(saved.problems));
    CHECK(saved.campaign.has_value());
}
void opens(const std::string& json) {
    const ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    CHECK(r.campaign.has_value());
}
// Everything that is told about the files of a campaign that opens.
std::string warnings_of(const PackageFiles& files) {
    const auto package = open_package(files);
    if (!package) {
        INFO(sentences_of(package.error()));
        REQUIRE(package.has_value());
    }
    return sentences_of((*package)->warnings);
}

}  // namespace

TEST_CASE("campaign checks: a goal that waits for a goal of another race can never be reached", "[campaign]") {
    const auto waits = [&](std::string_view when) {
        return for_two(
            {{kOwns, when},
             {"\"id\": \"rich\",",
              "\"id\": \"rich\", \"only_if\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] },"}});
    };
    const std::string after = "{ \"is\": \"after\", \"goal\": \"rich\", \"turns\": 2 }";
    says(waits(after), "the race 3 can never reach the goal hold", "das Volk 3 kann das Ziel hold nie erreichen");
    opens(waits("{ \"any\": [" + after + ", " + std::string{kOwns} + "] }"));
    opens(waits("{ \"not\": " + after + " }"));
    // The last look before the first turn, when every answer is given.
    ReadResult r = read_campaign(waits(after), "campaign.json", FilesFrom::save);
    REQUIRE(r.campaign);
    Choices choices = first_choices(*r.campaign);
    choices.set(StartOption::race, 3);
    CHECK(lost_map(settled(*r.campaign, choices, Level::normal), Level::normal) == "first");
    choices.set(StartOption::race, 5);
    CHECK(lost_map(settled(*r.campaign, choices, Level::normal), Level::normal).empty());
}

TEST_CASE("campaign checks: a map that waits for an event or a talk of another race cannot be won (#3047)",
          "[campaign]") {
    const std::string only = "\"only_if\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, ";
    const std::string talk =
        "\"scenes\": [{ \"id\": \"talk\", \"talk\": [{ \"text\": \"hello\" }], \"answers\": [{ \"id\": \"b\", "
        "\"text\": "
        "\"hello\" }] }],\n\"nodes\": [";
    const std::string shows = "{ \"do\": \"scene\", \"scene\": \"talk\" }";
    const std::string later =
        "\"when\": { \"is\": \"after\", %, \"turns\": 1 }, \"then\": [{ \"do\": \"end_map\", \"outcome\": \"won\" }] "
        "}, ";
    // The event "hello" belongs to `who` and shows the talk; what wins waits for the event or for the talk.
    const auto map = [&](const std::string& who, const std::string& waits_for, bool by_goal) {
        const std::string after = "{ \"is\": \"after\", " + waits_for + ", \"turns\": 1 }";
        std::string second = later;
        second.replace(second.find('%'), 1, waits_for);
        std::vector<std::pair<std::string, std::string>> changes{
            {"\"nodes\": [", talk},
            {"{ \"id\": \"hello\",", (by_goal ? "" : "{ \"id\": \"wins\", " + second) + "{ \"id\": \"hello\", " + who},
            {std::string{kMessage}, shows}};
        if (by_goal) {
            changes.emplace_back(std::string{kOwns}, after);
        } else {
            changes.emplace_back("\"id\": \"hold\", \"need\": \"required\"",
                                 "\"id\": \"hold\", \"need\": \"optional\"");
        }
        std::string json = for_two({});
        for (const auto& [from, to] : changes) {
            json = with(std::move(json), from, to);
        }
        return json;
    };
    for (const std::string waits_for : {"\"event\": \"hello\"", "\"scene\": \"talk\""}) {
        CAPTURE(waits_for);
        says(map(only, waits_for, false), "the race 3 has no required goal here", "das Volk 3 hat hier kein Ziel");
        says(map(only, waits_for, true), "the race 3 can never reach the goal hold",
             "das Volk 3 kann das Ziel hold nie erreichen");
        opens(map("", waits_for, false));
        opens(map("", waits_for, true));
    }
}

TEST_CASE("campaign checks: a defeat by an event needs a word of the author (#3048)", "[campaign]") {
    const std::string lost = "{ \"do\": \"end_map\", \"outcome\": \"lost\" }";
    const std::string note = "\"hello\" ends the map as a defeat";
    const auto of = [&](const std::string& then, std::string_view lines = {}) {
        std::string json = with(small_campaign(), kMessage, then);
        if (!lines.empty()) {
            json = with(std::move(json), "\"places\":", std::string{lines} + "\"places\":");
        }
        return warnings_of(small_files(json));
    };
    CHECK(contains(of(lost), note));
    CHECK_FALSE(contains(of(std::string{kMessage} + ", " + lost), note));  // somebody says it right before
    CHECK_FALSE(contains(of("{ \"do\": \"end_map\", \"outcome\": \"won\" }"), note));
    CHECK_FALSE(contains(of(lost, "\"result_lines\": [{ \"on\": \"lost\", \"text\": \"hello\" }], "), note));
    // Without "on" a line stands on no page of a defeat.
    CHECK(contains(of(lost, "\"result_lines\": [{ \"text\": \"hello\" }], "), note));
}

TEST_CASE("campaign checks: an answer that only one race can give wins the map for nobody else", "[campaign]") {
    const std::string only = "{ \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }";
    // A talk whose first answer does `then` and asks for `needs`; the second one leads to another talk.
    const auto talk = [](const std::string& needs, const std::string& then, const std::string& second = {}) {
        return "\"scenes\": [{ \"id\": \"talk\", \"talk\": [{ \"text\": \"hello\" }], \"answers\": [{ \"id\": \"a\", "
               "\"text\": \"hello\", " +
               needs + "\"then\": [" + then + "] }, { \"id\": \"b\", \"text\": \"hello\" }] }" + second +
               "],\n\"nodes\": [";
    };
    const std::string needs = "\"needs\": " + only + ", \"needs_text\": \"hello\", ";
    const std::string wins = "{ \"do\": \"end_map\", \"outcome\": \"won\" }";
    const std::string shows = "{ \"do\": \"scene\", \"scene\": \"talk\" }";
    const std::string_view optional = "\"id\": \"hold\", \"need\": \"optional\"";
    const std::string_view required = "\"id\": \"hold\", \"need\": \"required\"";
    const auto map = [&](const std::string& scenes, const std::string& then, const std::string& only_if = {}) {
        return for_two({{required, optional},
                        {"\"nodes\": [", scenes},
                        {"{ \"id\": \"hello\",", "{ \"id\": \"hello\", " + only_if},
                        {kMessage, then}});
    };
    const std::string_view en = "the race 3 has no required goal here", de = "das Volk 3 hat hier kein Ziel";
    says(map(talk(needs, wins), shows), en, de);
    opens(map(talk("", wins), shows));
    // The talk itself comes only for the other race.
    says(map(talk("", wins), shows, "\"only_if\": " + only + ", "), en, de);
    // The answer reaches a goal that nothing else reaches.
    const std::string never = "{ \"all\": [" + only + ", " + std::string{kOwns} + "] }";
    const auto reaches = [&](const std::string& asks) {
        return for_two(
            {{kOwns, never},
             {"\"nodes\": [", talk(asks, "{ \"do\": \"end_goal\", \"goal\": \"hold\", \"state\": \"reached\" }")},
             {kMessage, shows}});
    };
    says(reaches(needs), "the race 3 can never reach the goal hold", "das Volk 3 kann das Ziel hold nie erreichen");
    opens(reaches(""));
    // The event that reaches it, or that begins the talk, comes for one race only: by `only_if` or within `when`.
    const std::string turn = "{ \"is\": \"turn_reached\", \"turn\": 5 }";
    const std::string both = "\"when\": { \"all\": [" + only + ", " + turn + "] }, ";
    const std::string gives = "{ \"do\": \"end_goal\", \"goal\": \"hold\", \"state\": \"reached\" }";
    const auto event = [&](const std::string& scenes, const std::string& asks, const std::string& then, bool goal) {
        return for_two(
            {goal ? std::pair{kOwns, std::string_view{never}} : std::pair{required, optional},
             {"\"nodes\": [", scenes},
             {"\"triggers\": [", "\"triggers\": [{ \"id\": \"more\", " + asks + "\"then\": [" + then + "] }, "}});
    };
    const std::string plain = "\"nodes\": [", when = "\"when\": " + turn + ", ";
    const std::string one = "\"only_if\": " + only + ", " + when;
    for (const std::string& asks : {one, both}) {
        INFO(asks);
        says(event(plain, asks, gives, true), "the race 3 can never reach the goal hold",
             "das Volk 3 kann das Ziel hold nie erreichen");
        says(event(talk("", wins), asks, shows, false), en, de);
    }
    opens(event(plain, when, gives, true));
    opens(event(talk("", wins), when, shows, false));
    // By way of a second talk that only one race hears.
    const std::string further =
        ", { \"id\": \"end\", \"talk\": [{ \"text\": \"hello\" }], \"answers\": [{ \"id\": "
        "\"c\", \"text\": \"hello\", \"then\": [" +
        wins + "] }, { \"id\": \"d\", \"text\": \"hello\" }] }";
    const std::string leads = "{ \"do\": \"scene\", \"scene\": \"end\" }";
    says(map(talk(needs, leads, further), shows), en, de);
    opens(map(talk("", leads, further), shows));
    // With the answers of the start.
    const ReadResult r = read_campaign(map(talk(needs, wins), shows), "campaign.json", FilesFrom::save);
    REQUIRE(r.campaign);
    Choices choices = first_choices(*r.campaign);
    choices.set(StartOption::race, 3);
    CHECK(lost_map(settled(*r.campaign, choices, Level::normal), Level::normal) == "first");
    choices.set(StartOption::race, 5);
    CHECK(lost_map(settled(*r.campaign, choices, Level::normal), Level::normal).empty());
}

TEST_CASE("campaign checks: a weapon that is heavy mount and point defence at once is told", "[campaign]") {
    const auto told = [](std::string_view mods) {
        const ReadResult r =
            read_campaign(changed({{"\"goals\":",
                                    "\"designs\": [{ \"id\": \"guard\", \"hull\": 1, \"weapons\": [{ \"number\": 3, "
                                    "\"count\": 1, \"mods\": " +
                                        std::string{mods} + " }] }],\n\"goals\":"}}));
        CHECK(r.campaign.has_value());
        return sentences_of(r.problems) + sentences_of(r.problems, true);
    };
    CHECK(told("2").empty());
    CHECK(told("4").empty());
    const std::string both = told("6");
    INFO(both);
    CHECK(contains(both, "a weapon is only one of them"));
    CHECK(contains(both, "Eine Waffe ist nur eines davon"));
}

TEST_CASE("campaign checks: technology 0 is none", "[campaign][script]") {
    const auto gives = [](std::string_view number) {
        return changed({{kMessage, "{ \"do\": \"give_technology\", \"who\": \"player\", \"number\": " +
                                       std::string{number} + " }"}});
    };
    const auto knows = [](std::string_view number) {
        return changed(
            {{kTreasury, "{ \"is\": \"technology\", \"who\": \"player\", \"number\": " + std::string{number} + " }"}});
    };
    for (const std::string_view number : {"1", "211"}) {
        opens(gives(number));
        opens(knows(number));
    }
    says(gives("0"), "0 does not fit here (number): it is a whole number from 1 to 211", "von 1 bis 211");
    says(knows("0"), "0 does not fit here (number): it is a whole number from 1 to 211", "von 1 bis 211");
    opens(
        changed({{kTreasury, "{ \"is\": \"leader\", \"who\": \"player\", \"number\": 0 }"}}));  // leaders begin with 0
    // A script asks and orders with the same numbers.
    const auto script = [](const std::string& text) {
        PackageFiles files =
            small_files(with(small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
        files.files.emplace_back("script/main.lua", text);
        std::ranges::sort(files.files);
        const auto package = open_package(files);
        REQUIRE(package.has_value());
        return sentences_of(try_script(**package).problems);
    };
    const auto orders = [&](const std::string& call) { return script("on('turn_end', function() " + call + " end)"); };
    CHECK_FALSE(orders("act.give_technology('player', 0)").empty());
    CHECK_FALSE(orders("local x = game.has_technology('player', 0)").empty());
    CHECK(orders("act.give_technology('player', 1)").empty());
    CHECK(orders("local x = game.has_technology('player', 1)").empty());
}

TEST_CASE("campaign checks: a population is at least one", "[campaign]") {
    const auto least = [](std::string_view kind, std::string_view number) {
        return changed({{kTreasury, "{ \"is\": \"" + std::string{kind} +
                                        "\", \"who\": \"player\", \"at_least\": " + std::string{number} + " }"}});
    };
    says(least("population", "-50"), "-50 does not fit here (at_least): it is a whole number from 1", "von 1 bis");
    says(least("population", "0"), "0 does not fit here (at_least): it is a whole number from 1", "von 1 bis");
    opens(least("population", "1"));
    opens(least("treasury", "-50"));  // debts
    opens(least("income", "-50"));
}

TEST_CASE("campaign checks: no language and no difficulty stands in its list twice", "[campaign]") {
    says(changed({{kBoth, "[\"en\", \"de\", \"en\"]"}}), "\"languages\" has the value \"en\" twice",
         "\"languages\" hat den Wert \"en\" zweimal");
    const auto levels = [](std::string_view list) {
        return changed(
            {{kPlayer, std::string{kPlayer} + " \"difficulty\": { \"levels\": " + std::string{list} + " },"}});
    };
    says(levels("[\"easy\", \"easy\"]"), "\"levels\" has the value \"easy\" twice",
         "\"levels\" hat den Wert \"easy\" zweimal");
    opens(levels("[\"easy\", \"hard\"]"));
    // In a saved game each of them counts once.
    const ReadResult saved =
        read_campaign(changed({{kBoth, "[\"en\", \"de\", \"en\"]"}}), "campaign.json", FilesFrom::save);
    REQUIRE(saved.campaign);
    CHECK(saved.campaign->languages == std::vector<std::string>{"en", "de"});
}

TEST_CASE("campaign checks: a flag in the place of a counter in a text is told", "[campaign]") {
    PackageFiles files = small_files(changed({{kBoth, kEnglishOnly}}));
    const std::string plain = files.files[1].second;
    files.files[1].second = with(plain, "{ruler}", "{ruler} {counter:trust}");
    CHECK(warnings_of(files).empty());
    files.files[1].second = with(plain, "{ruler}", "{ruler} {counter:met}");
    const std::string told = warnings_of(files);
    INFO(told);
    CHECK(contains(told, "{counter:met}"));
    CHECK(contains(told, "text/en.json"));
}

TEST_CASE("campaign checks: technology 0 and building 0 are none in a text, too", "[campaign]") {
    PackageFiles files = small_files(changed({{kBoth, kEnglishOnly}}));
    const std::string plain = files.files[1].second;
    const auto told = [&](const std::string& words) {
        files.files[1].second = with(plain, "{ruler}", "{ruler} " + words);
        return warnings_of(files);
    };
    CHECK(told("{technology:1} {technology:211} {building:1} {building:48} {leader:0} {race:0} {star:0}").empty());
    CHECK(contains(told("{technology:0}"), "{technology:0}"));
    CHECK(contains(told("{building:0}"), "{building:0}"));
}

TEST_CASE("campaign checks: the three dots of an ellipsis count in the name of a ruler or a ship", "[campaign]") {
    PackageFiles files = small_files(changed(
        {{kBoth, kEnglishOnly},
         {"\"goals\":", "\"designs\": [{ \"id\": \"guard\", \"name\": \"guard.name\", \"hull\": 1 }], \"goals\":"},
         {"\"banner\": 2", "\"banner\": 2, \"ruler\": \"my.ruler\""}}));
    const std::string plain = files.files[1].second;
    const auto told_for = [&](std::string_view ruler, std::string_view ship) {
        files.files[1].second = with(
            plain, "{ \"title\"",
            "{ \"my.ruler\": \"" + std::string{ruler} + "\", \"guard.name\": \"" + std::string{ship} + "\", \"title\"");
        return warnings_of(files);
    };
    CHECK(told_for("12345678901\xE2\x80\xA6", "123456789012\xE2\x80\xA6").empty());  // 14 and 15 letters in the game
    const std::string text = told_for("1234567890123\xE2\x80\xA6", "12345678901234\xE2\x80\xA6");
    INFO(text);
    CHECK(contains(text, "\"my.ruler\" is too long: only the first 14"));
    CHECK(contains(text, "\"guard.name\" is too long: only the first 15"));
}

TEST_CASE("campaign checks: a message names the field and the line that are wrong", "[campaign][script]") {
    const auto lines = [](const std::string& json) { return sentences_of(read_campaign(json).problems); };
    // "others" of the map, not "players".
    const std::string others = lines(for_two({{"\"id\": \"third\", \"control\": \"computer\" }],",
                                               "\"id\": \"third\", \"control\": \"computer\" }],\n\"others\": "
                                               "\"as_chosen\","}}));
    INFO(others);
    CHECK(contains(others, "\"others\" is \"as_chosen\" here, but \"choices\" has no \"players\""));
    // The first station has a line.
    const std::string start = lines(changed({{"\"start\": \"first\"", "\"start\": \"nowhere\""}}));
    INFO(start);
    CHECK(contains(start, "campaign.json, line 4: The way leads to \"nowhere\""));
    // A reserve whose name is wrong is there all the same.
    const std::string reserve = lines(changed(
        {{"\"goals\":",
          "\"bring\": { \"ships\": { \"choose\": 2, \"at_least\": 1, \"reserve\": \"Bad!\" } },\n\"goals\":"}}));
    INFO(reserve);
    CHECK(contains(reserve, "\"reserve\" must be an id"));
    CHECK_FALSE(contains(reserve, "needs a reserve design"));
    CHECK(contains(
        lines(changed({{"\"goals\":", "\"bring\": { \"ships\": { \"choose\": 2, \"at_least\": 1 } },\n\"goals\":"}})),
        "needs a reserve design"));
    // A name in a comment of the script is not where the script uses it.
    PackageFiles files =
        small_files(with(small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    files.files.emplace_back("script/main.lua",
                             "-- \"helo\" is a text\n--[[ and\n'helo' ]] on('turn_end', function()\n"
                             "  act.message('helo')\nend)");
    std::ranges::sort(files.files);
    const auto package = open_package(files);
    REQUIRE(package.has_value());
    const std::string script = sentences_of(try_script(**package).problems);
    INFO(script);
    CHECK(contains(script, "script/main.lua, line 4"));
    // A wrong number has no name that could be looked for: no line is better than that of an empty text.
    for (auto& [name, text] : files.files) {
        if (name == "script/main.lua") {
            text = "local note, other = \"\", ''\non('turn_end', function()\n  act.give_technology('player', 0)\nend)";
        }
    }
    const auto numbers = open_package(files);
    REQUIRE(numbers.has_value());
    const ScriptReport tried = try_script(**numbers);
    REQUIRE_FALSE(tried.problems.empty());
    INFO(sentences_of(tried.problems));
    CHECK(tried.problems.front().file == "script/main.lua");
    CHECK(tried.problems.front().line == 0);
}

TEST_CASE("campaign checks: every banner a player can take can be asked for", "[campaign]") {
    const std::string asks = "\"player\": { \"race\": 3, \"banner\": \"ask\" },";
    const auto page = [&](std::string_view number) {
        return changed({{kPlayer, asks},
                        {"\"goals\":",
                         "\"briefing\": { \"pages\": [{ \"text\": \"hello\", \"when\": { \"is\": "
                         "\"chosen\", \"option\": \"banner\", \"one_of\": [" +
                             std::string{number} + "] } }] },\n\"goals\":"}});
    };
    opens(page("7"));
    opens(page("8"));
    opens(page("12"));
    CHECK_FALSE(read_campaign(page("13")).campaign.has_value());
    // On the command line only a colour that the first map has.
    const ReadResult small = read_campaign(changed({{kPlayer, asks}}));
    REQUIRE(small.campaign);
    CHECK(parse_choices(*small.campaign, "banner=7", Level::normal).has_value());
    CHECK_FALSE(parse_choices(*small.campaign, "banner=10", Level::normal).has_value());
    const ReadResult large =
        read_campaign(changed({{kPlayer, asks},
                               {"\"seed\": 7, \"size\": 0", "\"seed\": 7, \"size\": 3"},
                               {"\"id\": \"third\", \"control\": \"computer\" }],",
                                "\"id\": \"third\", \"control\": \"computer\" }],\n\"others\": 10,"}}));
    INFO(sentences_of(large.problems));
    REQUIRE(large.campaign);
    CHECK(parse_choices(*large.campaign, "banner=10", Level::normal).has_value());
}
