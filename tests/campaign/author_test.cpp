// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What somebody who writes a campaign by hand meets (#1723): every sentence in both languages, one slip one sentence,
// warnings of what the player would not see, and the pages for a first campaign as they are written.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/campaign/src/checks.hpp"
#include "../test_tmp.hpp"
#include "campaign_support.hpp"
#include "openmoo2/campaign/fault_words.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::small_files;
using openmoo2::test::with;
namespace fs = std::filesystem;

namespace {

bool has(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// Everything that is told about the files, mistakes and warnings.
std::vector<Problem> told(PackageFiles files, FilesFrom from = FilesFrom::author) {
    const auto package = open_package(std::move(files), from);
    return package ? (*package)->warnings : package.error();
}

// One campaign in English alone, with one text changed.
PackageFiles english(std::string text) {
    PackageFiles files = small_files(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"));
    files.files[1].second =
        with(files.files[1].second, "\"We, {empire:rival}, saw {ruler} at {place:gate}.\"", "\"" + text + "\"");
    return files;
}

std::string read_text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    std::string text{std::istreambuf_iterator<char>(in), {}};
    std::erase(text, '\r');
    return text;
}

}  // namespace

TEST_CASE("campaign authors: every mistake has its sentence in English and in German", "[campaign][authors]") {
    struct Slip {
        std::string_view from, to, en, de;
    };
    const std::string_view start = "\"start\": \"first\",", hello =
                                                                "{ \"do\": \"message\", \"from\": \"rival\", "
                                                                "\"text\": \"hello\" }";
    const std::vector<Slip> slips{
        {start, "\"start\": \"first\", \"startt\": 1,", "do you mean \"start\"?", "meinst du \"start\"?"},
        {start, "\"start\": \"first\", \"colour\": 1,", "possible are $schema, format", "m\u00F6glich sind $schema"},
        {start, "\"start\": \"First!\",", "must be an id", "muss eine id sein"},
        {start, "\"start\": \"nowhere\",", "no such station", "diese Station gibt es nicht"},
        {start, "\"start\": \"first\", \"saving\": \"no\",", "must be one of any_time, never", "kann any_time, never"},
        {start, "\"start\": \"first\", \"rules\": 5,", "must stand in brackets { }", "in Klammern { } stehen"},
        {start, "\"start\": \"first\", \"rules\": { \"options\": [\"fix.no.such\"] },", "does not exist",
         "gibt es nicht"},
        {start,
         "\"start\": \"first\", \"rules\": { \"options\": [\"opt.galaxy.more_planets\", \"opt.galaxy.fewer_planets\"] "
         "},",
         "exclude each other", "passen nicht zusammen"},
        {"\"format_version\": \"1.0\"", "\"format_version\": 1.0", "with quotation marks",
         "mit Anf\u00FChrungszeichen"},
        {"\"format_version\": \"1.0\"", "\"format_version\": \"2.0\"", "A newer OpenMOO2 may",
         "Ein neueres OpenMOO2 kann"},
        {"\"format_version\": \"1.0\"", "\"format_version\": \"1.7\"", "(format 1.7)", "(Format 1.7)"},
        {"\"format\": \"openmoo2-campaign\"", "\"format\": \"mine\"", "must be \"openmoo2", "muss \"openmoo2"},
        {"\"id\": \"test.small\"", "\"id\": \"My Campaign\"", "at least one dot", "mindestens ein Punkt"},
        {"\"version\": \"1.0.0\"", "\"version\": \"1\"", "must be like \"1.0.0\"", "muss wie \"1.0.0\""},
        {"\"default_language\": \"en\"", "\"default_language\": \"fr\"", "main language is fr", "Hauptsprache ist fr"},
        {"[\"en\", \"de\"]", "[\"English\"]", "must be like \"en\"", "muss wie \"de\""},
        {"\"title\": \"title\"", "\"title\": \"My title!\"", "the words themselves stand there",
         "Die Worte selbst stehen dort"},
        {"\"star\": 3", "\"star\": \"3\"", "without quotation marks", "ohne Anf\u00FChrungszeichen"},
        {"\"star\": 3", "\"star\": 999", "whole number from 0 to 253", "ganze Zahl von 0 bis 253"},
        {"\"id\": \"third\"", "\"id\": \"rival\"", "two of the empire rival", "das Reich rival gibt es zweimal"},
        {"\"id\": \"third\", \"control\": \"computer\"", "\"id\": \"third\", \"control\": \"human\"", "one empire with",
         "hat ein Reich mit"},
        {"\"control\": \"human\"", "\"control\": \"human\", \"race\": 4", "stands in \"player\"",
         "sondern in \"player\""},
        {"\"is\": \"owns_systems\"", "\"is\": \"owns_system\"", "do you mean \"owns_systems\"?",
         "meinst du \"owns_systems\"?"},
        {"\"is\": \"owns_systems\"", "\"is\": \"dances\"", "there is no condition \"dances\"",
         "es gibt keine Bedingung \"dances\""},
        {"\"count\": 3", "\"cuont\": 3", "do you mean \"count\"?", "meinst du \"count\"?"},
        {"\"count\": 3", "\"turn\": 3", "possible are is, who, count", "m\u00F6glich sind is, who, count"},
        {"\"do\": \"message\"", "\"do\": \"mesage\"", "do you mean \"message\"?", "meinst du \"message\"?"},
        {"\"do\": \"message\"", "\"do\": \"hand_over_star\"", "cannot play that yet: the effect \"hand_over_star\"",
         "noch nicht spielen: die Wirkung \"hand_over_star\""},
        {"\"do\": \"message\"", "\"do\": 5", "the name of an effect", "der Name einer Wirkung"},
        {hello, "{ \"do\": \"set_flag\", \"variable\": \"met\", \"value\": \"yes\" }", "true or false",
         "true oder false"},
        {hello, "{ \"do\": \"set_flag\", \"variable\": \"trust\", \"value\": true }", "is a counter, not a flag",
         "ein Z\u00E4hler"},
        {hello, "{ \"do\": \"give_building\", \"who\": \"rival\", \"place\": \"gate\", \"number\": 11 }",
         "does not stay", "bleibt nicht"},
        {hello, "{ \"do\": \"remove_group\", \"group\": \"ghosts\" }", "brings the ships \"ghosts\"",
         "bringt die Schiffe \"ghosts\""},
        {"\"need\": \"required\"", "\"need\": \"optional\"", "\"usual_victory\": \"wins_map\"",
         "ist nicht zu gewinnen"},
        {"\"from\": \"rival\"", "\"from\": \"rivall\"", "no empire \"rivall\"", "kein Reich \"rivall\""},
        {"\"seed\": 7", "\"seed\": 7, \"fingerprint\": \"abc\"", "copy it from the log", "aus der Logdatei"},
        {"\"type\": \"counter\", \"min\": 0", "\"type\": \"counter\", \"min\": 50", "the smaller number",
         "die kleinere Zahl"},
        {"\"goals\": [", "\"map_of\": \"first\", \"goals\": [", "\"map_of\" of a map", "\"map_of\" einer Karte"},
        {"\"goals\": [", "\"briefing\": { \"pages\": [{ \"text\": \"hello\", \"picture\": {} }] }, \"goals\": [",
         "\"picture\" of a page", "\"picture\" (eine Seite"},
    };
    for (const Slip& s : slips) {
        const std::vector<Problem> problems = told(small_files(with(small_campaign(), s.from, s.to)));
        const std::string en = sentences_of(problems), de = sentences_of(problems, true);
        INFO(s.to << "\n" << en << "\n" << de);
        CHECK(has(en, s.en));
        CHECK(has(de, s.de));
        for (const Problem& p : problems) {
            CHECK_FALSE(p.text_de.empty());
            CHECK(p.text != p.text_de);
        }
    }
}

TEST_CASE("campaign authors: what a file of texts can have wrong is told in both languages", "[campaign][authors]") {
    for (const auto& [text, en, de] : std::vector<std::array<std::string, 3>>{
             {"{ \"title\": \"Small\"\n\"hello\": \"x\" }", "text/en.json, line 1: a comma is missing",
              "text/en.json, Zeile 1: am Ende dieser Zeile fehlt ein Komma"},
             {"[1]", "one list in brackets", "eine einzige Liste in Klammern"},
             {"{ \"Title\": \"x\" }", "small letters", "keinen Umlaut"},
             {"{ \"title\": 5 }", "a text between quotation marks", "zwischen Anf\u00FChrungszeichen"},
             {"{ \"title\": \"a\\u0007\" }", "control character", "Steuerzeichen"},
             {"{ \"title\": \"" + std::string(4001, 'x') + "\" }", "at most 4000 letters",
              "h\u00F6chstens 4000 Buchstaben"},
         }) {
        PackageFiles files = small_files(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"));
        files.files[1].second = text;
        const std::vector<Problem> problems = told(files);
        INFO(sentences_of(problems) << "\n" << sentences_of(problems, true));
        CHECK(has(sentences_of(problems), en));
        CHECK(has(sentences_of(problems, true), de));
        // One slip, one sentence: not every text of the campaign is missing, too.
        CHECK(problems.size() == 1);
    }
}

TEST_CASE("campaign authors: a misspelt name is one mistake, and a text with nearly the right name is named",
          "[campaign][authors]") {
    for (const auto& [from, to, says] : std::vector<std::array<std::string, 3>>{
             {"\"goals\": [", "\"gaols\": [", "do you mean \"goals\"?"},
             {"\"control\": \"human\"", "\"contrl\": \"human\"", "do you mean \"control\"?"},
             {"\"licence\"", "\"license\"", "do you mean \"licence\"?"},
         }) {
        std::vector<Problem> problems = told(small_files(with(small_campaign(), from, to)));
        INFO(sentences_of(problems));
        std::erase_if(problems, [](const Problem& p) { return p.warning; });
        CHECK(problems.size() == 1);
        CHECK(has(problems.at(0).text, says));
    }
    // What is only missing stays told, also where another name of the object is near ("who" and "whom").
    CHECK(has(sentences_of(told(small_files(with(small_campaign(), "\"goals\": [", "\"gaolss_and_more\": [")))),
              "\"goals\" is missing: a list [ ] with 1 to 12 entries"));
    const std::string war = R"({ "do": "declare_war", "who": "rival" })";
    CHECK(has(sentences_of(told(small_files(
                  with(small_campaign(), R"({ "do": "message", "from": "rival", "text": "hello" })", war)))),
              "needs \"whom\""));

    PackageFiles files = small_files(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"));
    files.files[1].second = with(files.files[1].second, "\"first.title\"", "\"first.titel\"");
    const std::vector<Problem> text = told(files);
    REQUIRE(text.size() == 1);
    CHECK(text[0].line == 1);
    CHECK(has(text[0].text, "\"first.title\" (en). There is one with the name \"first.titel\", which nothing uses."));
    // Another short word is no slip, and neither is one that is in use.
    PackageFiles other = small_files(
        with(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"), "\"text\": \"hello\"", "\"text\": \"gone\""));
    other.files[1].second = with(other.files[1].second, "{ ", "{ \"long\": \"x\", ");
    CHECK(has(sentences_of(told(other)), "A text is missing: \"gone\" (en)."));
    CHECK_FALSE(has(sentences_of(told(other)), "\"long\""));
    files.files[1].second = with(files.files[1].second, "\"first.titel\"", "\"first\"");
    CHECK(has(sentences_of(told(files)), "A text is missing: \"first.title\" (en)."));
}

TEST_CASE("campaign authors: a file with thousands of unknown names is no long work", "[campaign][authors]") {
    // As many as a file may hold. Counted are the names compared letter by letter, not the time.
    std::string names, conditions, effects;
    for (int i = 0; i < 20'000; ++i) {
        names += std::format("\"word{:05}\": 1, ", i);  // as long as many a real one
    }
    for (int i = 0; i < 60; ++i) {
        effects += std::format("{}{{ \"do\": \"mesage\" }}", i > 0 ? ", " : "");
    }
    for (int i = 0; i < 199; ++i) {
        conditions +=
            std::format("{{ \"id\": \"c{}\", \"when\": {{ \"is\": \"group_alove\" }}, \"then\": [{}] }}, ", i, effects);
    }
    constexpr std::size_t kMost =
        50 * 2 * 40;  // the mistakes that are told, looked for twice, among all names there are
    for (const std::string& json : {with(small_campaign(), "\"goals\": [", names + "\"goals\": ["),
                                    with(small_campaign(), "\"triggers\": [", "\"triggers\": [" + conditions)}) {
        REQUIRE(json.size() < kMaxTextFile);
        const std::size_t before = names_compared();
        const ReadResult read = read_campaign(json);
        CHECK_FALSE(read.campaign);
        CHECK(names_compared() - before <= kMost);
    }
    // A name that is much longer or shorter is not looked at.
    const std::size_t before = names_compared();
    CHECK(nearest("unknown_name_that_is_long", std::vector<std::string_view>{"goals", "links"}).empty());
    CHECK(names_compared() == before);
    CHECK(nearest("gaols", std::vector<std::string_view>{"links", "goals"}) == "goals");
}

TEST_CASE("campaign authors: a line is named once", "[campaign][authors]") {
    const std::string text = sentences_of(told(small_files("{\n\"format\": \"openmoo2-campaign\"\n\"start\": 1 }")));
    INFO(text);
    CHECK(text.starts_with("campaign.json, line 2: a comma is missing at the end of this line"));
    CHECK(text.find("line 2") == text.rfind("line 2"));
    CHECK_FALSE(has(text, "line 3"));
}

TEST_CASE("campaign authors: the numbered mistakes have one sentence, with a hint for who writes the file",
          "[campaign][authors]") {
    for (int i = 1; i < static_cast<int>(Fault::cannot_open); ++i) {
        const auto fault = static_cast<Fault>(i);
        const std::vector<std::string> values{"v_1", "v_2", "v_3", "v_4"};
        const auto blank = [](std::string_view id) {
            std::string out{id};
            std::ranges::replace(out, '_', ' ');
            return out;
        };
        const Said file = fault_words(fault, values, "the_gate"),
                   editor = fault_words(fault, values, "the_gate", blank);
        INFO(i << "\n" << file.en << "\n" << file.de << "\n" << editor.en << "\n" << editor.de);
        CHECK_FALSE(file.en.empty());
        CHECK(file.en != file.de);
        for (const Said& said : {file, editor}) {
            CHECK_FALSE(has(said.en + said.de, "%"));
            CHECK_FALSE(has(said.en + said.de, "?"));
        }
        // The same words, but for the ids and what stands in brackets at the end.
        CHECK(blank(file.en).starts_with(blank(editor.en)));
        CHECK(blank(file.de).starts_with(blank(editor.de)));
        CHECK_FALSE(has(editor.en, "the_gate"));
    }
}

TEST_CASE("campaign authors: signs the game has no letters for are told, those it has are not", "[campaign][authors]") {
    CHECK(told(english("Gr\u00F6\u00DFe \u2013 \u201Eja\u201C, wait\u2026 {ruler} & {empire:rival}: 100 % (a/b)\\nnew"))
              .empty());
    const std::vector<Problem> foreign = told(english("Caf\u00E9 \u0416 \u00E9 {place:gate}"));
    REQUIRE(foreign.size() == 1);
    INFO(foreign[0].sentence() << "\n" << foreign[0].sentence(true));
    CHECK(foreign[0].warning);
    CHECK(foreign[0].line == 1);
    CHECK(foreign[0].station == "first");
    CHECK(has(foreign[0].text, "\"hello\" has signs that the letters of the game do not have: \u00E9 \u0416. "));
    CHECK(has(foreign[0].text_de, "Fragezeichen"));
    // Under these the German fonts keep their umlauts; braces of a placeholder are none.
    const std::vector<Problem> turned = told(english("Ship #1 [new] {ruler}"));
    REQUIRE(turned.size() == 1);
    CHECK(turned[0].fault == Fault::signs_of_german_letters);
    CHECK(has(turned[0].text, "has # [ ]"));
    // A save with such a text goes on.
    CHECK(open_package(english("Caf\u00E9 #1"), FilesFrom::save).has_value());
}

TEST_CASE("campaign authors: a link behind one that fits everything is told", "[campaign][authors]") {
    const std::string traitor =
        R"({ "do": "message", "from": "rival", "text": "hello" }, { "do": "end_map", "outcome": "traitor" })";
    const std::string json =
        with(small_campaign(), R"({ "do": "message", "from": "rival", "text": "hello" })", traitor);
    const auto links = [&](std::string_view list) {
        std::vector<Problem> out =
            read_campaign(with(json, R"([{ "on": "won", "to": "good" }, { "on": "lost", "to": "bad" }])", list))
                .problems;
        INFO(sentences_of(out));
        std::erase_if(out, [](const Problem& p) { return p.fault != Fault::link_never_taken; });
        return out;
    };
    const auto wrong = links(R"([{ "to": "good" }, { "on": "traitor", "to": "bad" }])");
    REQUIRE(wrong.size() == 1);
    CHECK(wrong[0].warning);
    CHECK(has(wrong[0].text, "The way to \"bad\" is never taken: the way to \"good\" stands before it"));
    CHECK(links(R"([{ "on": "won", "to": "good" }, { "on": "won", "to": "bad" }, { "on": "traitor", "to": "bad" }])")
              .size() == 1);
    // The right order, a defeat behind an open link, and one before it that is not there for every race.
    CHECK(links(R"([{ "on": "traitor", "to": "bad" }, { "to": "good" }])").empty());
    CHECK(links(R"([{ "to": "good" }, { "on": "lost", "to": "bad" }])").empty());
    CHECK(links(R"([{ "when": { "is": "difficulty", "level": "easy" }, "to": "good" }, { "to": "bad" }])").empty());
    // The run does as the sentence says.
    const ReadResult read =
        read_campaign(with(json, R"([{ "on": "won", "to": "good" }, { "on": "lost", "to": "bad" }])",
                           R"([{ "to": "good" }, { "on": "traitor", "to": "bad" }])"));
    REQUIRE(read.campaign);
    CHECK(next_station(*read.campaign, *read.campaign->station("first"), "traitor", {0, 0}, Level::normal) == "good");
}

TEST_CASE("campaign authors: a file with a wrong name is told, and a whole language that is missing in one sentence",
          "[campaign][authors]") {
    const fs::path folder = test::unique_root("campaign-authors") / "mine";
    fs::create_directories(folder / "text");
    const PackageFiles files = small_files();
    const auto write = [&](const std::string& name, const std::string& text) {
        std::ofstream(folder / name, std::ios::binary) << text;
    };
    write("campaign.json", files.files[0].second);
    write("text/en.json", files.files[1].second);
    write("text/de.json.txt", files.files[1].second);
    write("text/notes.md", "mine");
    write("cover.png", "x");
    auto read = read_folder(folder);
    REQUIRE(read);
    CHECK(read->files.size() == 2);
    const std::string all = sentences_of(told(*read));
    INFO(all);
    CHECK(has(all, "The file text/de.json.txt is not used."));
    CHECK(has(all, "text/de.json: There are no texts in the language de at all."));
    CHECK_FALSE(has(all, "notes.md"));
    CHECK_FALSE(has(all, "cover.png"));
    CHECK(told(*read).size() == 2);
    // It is no part of the campaign: the check number stays, and a save does not hold it.
    CHECK((*open_package(*read))->sha256 == (*open_package(files))->sha256);
    CHECK(unpack_files(pack_files(*read))->passed_over.empty());

    // The same in the main language is a mistake, once and not for every text.
    fs::rename(folder / "text" / "en.json", folder / "text" / "english.json");
    const std::vector<Problem> none = told(*read_folder(folder));
    INFO(sentences_of(none));
    CHECK(std::ranges::count(none, false, &Problem::warning) == 1);
    CHECK(has(sentences_of(none), "The file text/english.json is not used."));
    // Beside campaign.json instead of in the folder.
    fs::rename(folder / "text" / "english.json", folder / "en.json");
    CHECK(has(sentences_of(told(*read_folder(folder))), "The file en.json is not used."));
}

TEST_CASE("campaign authors: the pages for a first campaign can be followed as they are written",
          "[campaign][authors]") {
    const fs::path docs = fs::path{OPENMOO2_SOURCE_DIR} / "docs";
    const auto sample = read_folder(docs / "design" / "campaign-format" / "two-roads");
    REQUIRE(sample);
    const auto finished = open_package(*sample);
    INFO((finished ? std::string{} : sentences_of(finished.error())));
    REQUIRE(finished);
    CHECK((*finished)->warnings.empty());
    for (const auto& [name, language] :
         {std::pair{"campaign-first.md", "en"}, std::pair{"campaign-first.de.md", "de"}}) {
        INFO(name);
        const std::string page = read_text(docs / name);
        std::vector<std::string> blocks;  // the pieces of files, in the order of the page
        constexpr std::string_view kBegin = "```json\n", kEnd = "\n```";
        for (std::size_t at = page.find(kBegin); at != std::string::npos; at = page.find(kBegin, at + 1)) {
            const std::size_t from = at + kBegin.size();
            blocks.push_back(page.substr(from, page.find(kEnd, from) - from));
        }
        REQUIRE(blocks.size() == 9);
        const std::string text_file = std::format("text/{}.json", language);
        // Step 1: one map.
        const auto opened = [&](const std::string& campaign, const std::string& texts) {
            return open_package({{{"campaign.json", campaign}, {text_file, texts}}});
        };
        const auto first = opened(blocks[0], blocks[1]);
        INFO((first ? std::string{} : sentences_of(first.error())));
        REQUIRE(first);
        CHECK((*first)->warnings.empty());
        // Step 4: the event before the links, the line behind the last text.
        const std::string more = with(blocks[1], "\n}", ",\n" + blocks[3] + "\n}");
        const auto speaks = opened(with(blocks[0], "      \"links\"", blocks[2] + "\n      \"links\""), more);
        INFO((speaks ? std::string{} : sentences_of(speaks.error())));
        REQUIRE(speaks);
        CHECK((*speaks)->warnings.empty());
        CHECK((*speaks)->campaign.station("valley")->map.triggers.size() == 1);
        // Step 5: two maps. Only the other language is not there yet, as step 6 says.
        const auto parts = opened(blocks[4], with(more, "\n}", ",\n" + blocks[5] + "\n}"));
        INFO((parts ? std::string{} : sentences_of(parts.error())));
        REQUIRE(parts);
        REQUIRE((*parts)->warnings.size() == 1);
        CHECK((*parts)->warnings[0].fault == Fault::language_missing);
        CHECK((*parts)->campaign.stations.size() == (*finished)->campaign.stations.size());
        if (std::string_view{language} == "en") {
            std::string shipped = *sample->find("campaign.json");
            std::erase(shipped, '\r');
            CHECK(shipped == blocks[4] + "\n");
        }
        for (const char* const key : {"greeting", "siege.briefing", "alone.text"}) {
            CHECK((*parts)->texts.find(key, language) == (*finished)->texts.find(key, language));
        }
        // The way the page tells: peace ends the story, a victory leads to the second map.
        const Station& valley = *(*parts)->campaign.station("valley");
        CHECK(next_station((*parts)->campaign, valley, "peace", {}, Level::normal) == "together");
        CHECK(next_station((*parts)->campaign, valley, "won", {}, Level::normal) == "siege");
        CHECK(next_station((*parts)->campaign, valley, "lost", {}, Level::normal).empty());
        // The hint for trying the second map at once gives a warning, no mistake.
        const auto second = opened(with(blocks[4], "\"start\": \"valley\"", "\"start\": \"siege\""),
                                   with(more, "\n}", ",\n" + blocks[5] + "\n}"));
        INFO((second ? std::string{} : sentences_of(second.error())));
        CHECK(second.has_value());
        // Step 7: the event shows a talk in a room instead of its message.
        std::string event = blocks[7];
        event.erase(0, event.find('"'));
        std::string rooms = with(blocks[4], "  \"nodes\": [", blocks[6] + "\n  \"nodes\": [");
        // The line the page gives for the neighbour: a race of its own on both maps, the one of the room (#2328).
        constexpr std::string_view kPlain = R"({ "id": "neighbour", "control": "computer" })";
        constexpr std::string_view kRaced = R"({ "id": "neighbour", "control": "computer", "race": 9 })";
        CHECK(page.find(kRaced) != std::string::npos);
        CHECK(blocks[6].find(R"("scene": "audience", "race": 9)") != std::string::npos);
        rooms = with(with(rooms, std::string{kPlain}, std::string{kRaced}), std::string{kPlain}, std::string{kRaced});
        rooms =
            with(rooms, "\"then\": [{ \"do\": \"message\", \"from\": \"neighbour\", \"text\": \"greeting\" }]", event);
        const auto talks = opened(rooms, with(more, "\n}",
                                              ",\n" + blocks[5] +
                                                  ",\n\"visit.one\": \"1\", \"visit.two\": \"2\", "
                                                  "\"visit.clerk\": \"3\"\n}"));
        INFO((talks ? std::string{} : sentences_of(talks.error())));
        REQUIRE(talks);
        INFO(sentences_of((*talks)->warnings));
        CHECK((*talks)->warnings.size() == 1);  // the other language
        CHECK((*talks)->campaign.scenes.size() == 1);
        // And the player answers.
        const auto answers = opened(
            with(rooms, "\n    }\n  ],\n  \"nodes\"", ",\n" + blocks[8] + "\n    }\n  ],\n  \"nodes\""),
            with(more, "\n}",
                 ",\n" + blocks[5] +
                     ",\n\"visit.one\": \"1\", \"visit.two\": \"2\", \"visit.clerk\": \"3\", \"visit.why\": \"4\", "
                     "\"visit.because\": \"5\", \"visit.pact\": \"6\", \"visit.no\": \"7\"\n}"));
        INFO((answers ? std::string{} : sentences_of(answers.error())));
        REQUIRE(answers);
        CHECK((*answers)->warnings.size() == 1);
        CHECK((*answers)->campaign.scenes.front().answers.size() == 3);
    }
}
