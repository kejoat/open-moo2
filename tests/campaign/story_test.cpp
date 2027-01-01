// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A story that branches (#1778): sequences and choices between the maps, ways and pages that ask for flags and
// counters, every way of the sample with three endings, each mistake of an author, and the choices in a save.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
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

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// The small campaign with a sequence and a choice behind its map: first -> tale -> fork -> good or bad.
constexpr std::string_view kWon = "{ \"on\": \"won\", \"to\": \"good\" }";
constexpr std::string_view kGood = "{ \"id\": \"good\", \"kind\": \"ending\"";
constexpr std::string_view kTale =
    R"({ "id": "tale", "kind": "sequence", "title": "tale.title",
"steps": [{ "show": "text", "text": "tale.one" }, { "show": "text", "when": { "is": "flag", "variable": "met" }, "text": "tale.met" }],
"then": [{ "do": "add", "variable": "trust", "value": 3 }],
"links": [{ "when": { "is": "counter", "variable": "trust", "at_least": 10 }, "to": "good" }, { "to": "fork" }] },
)";
constexpr std::string_view kFork =
    R"({ "id": "fork", "kind": "choice", "title": "fork.title", "text": "fork.text",
"options": [
{ "id": "open", "text": "fork.open", "to": "bad" },
{ "id": "shut", "text": "fork.shut", "needs": { "is": "flag", "variable": "met" }, "needs_text": "fork.why", "then": [{ "do": "set_flag", "variable": "met", "value": false }, { "do": "add", "variable": "trust", "value": -100 }], "to": "good" }] },
)";
std::string story() {
    std::string json = with(small_campaign(), kWon, "{ \"on\": \"won\", \"to\": \"tale\" }");
    return with(std::move(json), kGood, std::string{kTale} + std::string{kFork} + std::string{kGood});
}

Campaign read(const std::string& json) {
    ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign.has_value());
    return std::move(*r.campaign);
}

// A mistake (or a warning) with both sentences and a line.
void says(const std::string& json, std::string_view en, std::string_view de, bool warning = false) {
    const ReadResult r = read_campaign(json);
    const auto found =
        std::ranges::find_if(r.problems, [&](const Problem& p) { return contains(p.sentence(false), en); });
    INFO("looked for: " << en << "\n" << sentences_of(r.problems) << "\n" << sentences_of(r.problems, true));
    REQUIRE(found != r.problems.end());
    CHECK(found->warning == warning);
    CHECK(found->line > 0);
    CHECK_FALSE(found->station.empty());
    CHECK(contains(found->sentence(true), de));
    CHECK(r.campaign.has_value() == warning);
}

std::shared_ptr<const Package> sample() {
    const auto files = read_folder(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs" / "design" / "campaign-format" /
                                   "three-endings");
    REQUIRE(files);
    const auto package = open_package(*files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    INFO(sentences_of((*package)->warnings));
    CHECK((*package)->warnings.empty());
    return *package;
}

// The run after its map ended so, with the flags the map has set.
Run played(const Campaign& c, const Run& run, std::string result, const std::vector<std::int64_t>& variables) {
    const Station& map = *c.station(run.station);
    REQUIRE(map.kind == StationKind::map);
    sim::MissionState state = start_map(run, make_mission(c, map.map, run.level));
    state.variables = variables;
    state.result = std::move(result);
    return after_map(c, run, map, state, {.station = map.id, .result = state.result, .turns = 9});
}

template <class T>
std::vector<std::string> texts_of(const std::vector<T>& pages) {
    std::vector<std::string> out;
    for (const T& p : pages) {
        out.push_back(p.text);
    }
    return out;
}
using Texts_ = std::vector<std::string>;

}  // namespace

TEST_CASE("campaign story: a sequence changes the story, then its links are looked at in their order", "[campaign]") {
    const Campaign c = read(story());
    CHECK(c.station("tale")->kind == StationKind::sequence);
    CHECK(c.station("fork")->kind == StationKind::fork);
    Run run{.level = Level::normal, .station = "tale", .variables = {0, 5}};
    CHECK(texts_of(pages_now(c, run, c.station("tale")->sequence.steps)) == Texts_{"tale.one"});
    Run next = after_sequence(c, run);
    CHECK(next.station == "fork");
    CHECK(next.variables == std::vector<std::int64_t>{0, 8});
    // The way asks for what the sequence itself has changed, and a counter stays within its limits.
    run.variables = {1, 9};
    CHECK(texts_of(pages_now(c, run, c.station("tale")->sequence.steps)) == Texts_{"tale.one", "tale.met"});
    next = after_sequence(c, run);
    CHECK(next.station == "good");
    CHECK(next.variables == std::vector<std::int64_t>{1, 10});
    CHECK(after_sequence(c, next) == next);  // an ending is none
}

TEST_CASE("campaign story: a choice is noted, changes the story and leads on; a closed option does nothing",
          "[campaign]") {
    const Campaign c = read(story());
    const Fork& fork = c.station("fork")->fork;
    REQUIRE(fork.options.size() == 2);
    Run run{.level = Level::normal, .station = "fork", .variables = {0, 8}};
    CHECK(holds(c, fork.options[0].needs, run.variables, run.level));
    CHECK_FALSE(holds(c, fork.options[1].needs, run.variables, run.level));
    CHECK(after_fork(c, run, 1) == run);
    CHECK(after_fork(c, run, 2) == run);
    CHECK(after_fork(c, run, 0).station == "bad");
    run.variables = {1, 8};
    const Run next = after_fork(c, run, 1);
    CHECK(next.station == "good");
    CHECK(next.variables == std::vector<std::int64_t>{0, 0});
    REQUIRE(next.decisions.size() == 1);
    CHECK(next.decisions[0] == Decision{.station = "fork", .option = "shut"});
}

TEST_CASE("campaign story: conditions in groups, the difficulty and the links of a map", "[campaign]") {
    const std::string both =
        R"({ "all": [{ "not": { "is": "flag", "variable": "met" } }, )"
        R"({ "any": [{ "is": "counter", "variable": "trust", "at_least": { "easy": 1, "normal": 6, )"
        R"("hard": 9 } }, { "is": "difficulty", "level": "hard" }] }] })";
    const Campaign c = read(
        with(story(), "{ \"on\": \"won\", \"to\": \"tale\" }",
             "{ \"on\": \"won\", \"when\": " + both + ", \"to\": \"fork\" }, { \"on\": \"won\", \"to\": \"tale\" }"));
    const Station& first = *c.station("first");
    const auto to = [&](std::vector<std::int64_t> variables, Level level) {
        return next_station(c, first, "won", variables, level);
    };
    CHECK(to({0, 5}, Level::easy) == "fork");
    CHECK(to({0, 5}, Level::normal) == "tale");
    CHECK(to({0, 6}, Level::normal) == "fork");
    CHECK(to({0, 0}, Level::hard) == "fork");
    CHECK(to({1, 9}, Level::hard) == "tale");
    CHECK(next_station(c, first, "lost", {0, 9}, Level::hard) == "bad");
}

TEST_CASE("campaign story: what the race decides is decided at the start, the rest waits for the story", "[campaign]") {
    const std::string five = R"({ "is": "chosen", "option": "race", "one_of": [5] })";
    const std::string met = R"({ "is": "flag", "variable": "met" })";
    std::string json = with(story(), "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2");
    json = with(json, "\"needs\": " + met, "\"needs\": { \"all\": [" + five + ", " + met + "] }");
    json = with(json, "\"when\": " + met + ", \"text\": \"tale.met\"",
                "\"when\": { \"any\": [" + five + ", " + met + "] }, \"text\": \"tale.met\"");
    const Campaign c = read(json);
    Choices choices = first_choices(c);
    const Campaign three = settled(c, choices, Level::normal);
    choices.set(StartOption::race, 5);
    const Campaign fifth = settled(c, choices, Level::normal);
    const Run run{.level = Level::normal, .station = "fork", .variables = {1, 5}};
    CHECK_FALSE(holds(three, three.station("fork")->fork.options[1].needs, run.variables, run.level));
    CHECK(three.station("fork")->fork.options.size() == 2);  // it stays, closed
    CHECK(holds(fifth, fifth.station("fork")->fork.options[1].needs, run.variables, run.level));
    CHECK_FALSE(holds(fifth, fifth.station("fork")->fork.options[1].needs, {0, 5}, run.level));
    const Run fresh{.level = Level::normal, .station = "tale", .variables = {0, 5}};
    CHECK(pages_now(three, fresh, three.station("tale")->sequence.steps).size() == 1);
    CHECK(pages_now(fifth, fresh, fifth.station("tale")->sequence.steps).size() == 2);
}

TEST_CASE("campaign story: each mistake is a sentence with its line, in both languages", "[campaign][authors]") {
    const std::string good = story();
    const std::string_view needs =
        "\"needs\": { \"is\": \"flag\", \"variable\": \"met\" }, \"needs_text\": "
        "\"fork.why\", ";
    const auto changed = [&](std::string_view from, std::string_view to) { return with(good, from, to); };
    // The ways.
    says(changed(", { \"to\": \"fork\" }] }", "] }"), "put a last link without \"when\" behind them",
         "Setze einen letzten Weg ohne \"when\" dahinter");
    says(changed("{ \"on\": \"won\", \"to\": \"tale\" }",
                 "{ \"on\": \"won\", \"when\": { \"is\": \"flag\", \"variable\": \"met\" }, \"to\": \"tale\" }"),
         "the story stops here", "hört die Geschichte hier auf");
    says(changed("{ \"to\": \"fork\" }] }", "{ \"on\": \"won\", \"to\": \"fork\" }] }"), "a sequence has none",
         "Eine Folge hat keines");
    says(changed("\"text\": \"fork.open\", \"to\": \"bad\"", "\"text\": \"fork.open\", \"to\": \"nowhere\""),
         "no such station", "diese Station gibt es nicht");
    says(changed("\"text\": \"fork.open\", \"to\": \"bad\"", "\"text\": \"fork.open\", \"to\": \"first\""),
         "makes a circle", "ist ein Kreis");
    says(changed("{ \"to\": \"fork\" }] }", "{ \"to\": \"bad\" }] }"), "Nobody ever gets to \"fork\"",
         "Zu \"fork\" kommt niemand", true);
    says(changed("{ \"when\": { \"is\": \"counter\", \"variable\": \"trust\", \"at_least\": 10 }, \"to\": \"good\" }, ",
                 "{ \"to\": \"good\" }, "),
         "is never taken", "geht niemand", true);
    // The options.
    says(changed("\"text\": \"fork.open\", \"to\"",
                 "\"text\": \"fork.open\", \"needs_text\": \"fork.why\", "
                 "\"needs\": { \"is\": \"flag\", \"variable\": \"met\" }, \"to\""),
         "one must have none", "Eine darf keines haben");
    says(changed(needs, "\"needs\": { \"is\": \"flag\", \"variable\": \"met\" }, "), "without \"needs_text\"",
         "ohne \"needs_text\"", true);
    says(changed(needs, "\"needs_text\": \"fork.why\", "), "has no \"needs\"", "hat kein \"needs\"");
    says(changed("\"id\": \"shut\"", "\"id\": \"open\""), "two of the option open", "die Möglichkeit open gibt es");
    says(changed("{ \"id\": \"open\", \"text\": \"fork.open\", \"to\": \"bad\" },", ""), "options", "options");
    // What only a map can answer or do.
    says(changed(needs,
                 "\"needs\": { \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 5 }, "
                 "\"needs_text\": \"fork.why\", "),
         "\"needs\" stands outside of a map", "\"needs\" steht außerhalb einer Karte");
    says(changed("{ \"do\": \"set_flag\", \"variable\": \"met\", \"value\": false }",
                 "{ \"do\": \"give_money\", \"who\": \"player\", \"amount\": 5 }"),
         "only \"set_flag\" and \"add\" are possible", "Nur \"set_flag\" und \"add\" sind möglich");
    says(changed("{ \"do\": \"add\", \"variable\": \"trust\", \"value\": 3 }",
                 "{ \"do\": \"end_map\", \"outcome\": \"won\" }"),
         "only \"set_flag\" and \"add\" are possible", "Nur \"set_flag\" und \"add\" sind möglich");
    // The variables.
    says(changed("\"is\": \"flag\", \"variable\": \"met\" }, \"needs_text\"",
                 "\"is\": \"flag\", \"variable\": \"seen\" }, \"needs_text\""),
         "nothing with the name \"seen\"", "nichts mit dem Namen \"seen\"");
    says(changed("\"is\": \"counter\", \"variable\": \"trust\"", "\"is\": \"counter\", \"variable\": \"met\""),
         "is a flag, not a counter", "nicht ein Zähler");
    says(changed("{ \"do\": \"add\", \"variable\": \"trust\", \"value\": 3 }",
                 "{ \"do\": \"add\", \"variable\": \"luck\", \"value\": 3 }"),
         "nothing with the name \"luck\"", "nichts mit dem Namen \"luck\"");
    // What a later version plays.
    says(changed("{ \"show\": \"text\", \"text\": \"tale.one\" }", "{ \"show\": \"picture\" }"),
         "cannot play that yet: a step \"picture\"", "noch nicht spielen: ein Schritt \"picture\"");
    says(changed("{ \"show\": \"text\", \"text\": \"tale.one\" }",
                 "{ \"show\": \"text\", \"music\": 3, \"text\": \"tale.one\" }"),
         "cannot play that yet: \"music\"", "noch nicht spielen: \"music\"");
    says(changed("{ \"show\": \"text\", \"text\": \"tale.one\" }", "{ \"show\": \"song\", \"text\": \"tale.one\" }"),
         "\"show\" must be one of text, game_scene", "\"show\" kann text, game_scene");
    says(changed("\"text\": \"fork.text\",", "\"text\": \"fork.text\", \"picture\": { \"file\": \"media/a.png\" },"),
         "cannot play that yet: \"picture\"", "noch nicht spielen: \"picture\"");
}

TEST_CASE("campaign story: a choice that is wrong for every race is told once", "[campaign][authors]") {
    const std::string json = with(with(story(), "\"race\": 3, \"banner\": 2", "\"race\": \"ask\", \"banner\": 2"),
                                  ", { \"to\": \"fork\" }] }", "] }");
    const std::string text = sentences_of(read_campaign(json).problems);
    INFO(text);
    const std::size_t at = text.find("the story stops here");
    REQUIRE(at != std::string::npos);
    CHECK(text.find("the story stops here", at + 1) == std::string::npos);
}

TEST_CASE("campaign story: the texts of sequences and choices are looked for, also what they name", "[campaign]") {
    PackageFiles files = test::small_files(with(story(), "[\"en\", \"de\"]", "[\"en\"]"));
    std::string& texts = files.files[1].second;
    auto package = open_package(files);
    REQUIRE_FALSE(package);
    const std::string missing = sentences_of(package.error());
    INFO(missing);
    for (const char* const key :
         {"tale.title", "tale.one", "tale.met", "fork.title", "fork.text", "fork.open", "fork.shut", "fork.why"}) {
        CHECK(contains(missing, std::string{"\""} + key + "\""));
    }
    texts = with(texts, "{ \"title\"",
                 "{ \"tale.title\": \"T\", \"tale.one\": \"At {place:gate}\", \"tale.met\": \"{empire:rival}\", "
                 "\"fork.title\": \"F\", \"fork.text\": \"{place:door}\", \"fork.open\": \"{counter:trust}\", "
                 "\"fork.shut\": \"S \u00E9\", \"fork.why\": \"W\", \"title\"");
    texts = with(texts, "\"good.title\": \"Good\"", "\"good.title\": \"Good {place:gate}\"");
    package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    // The places of the map before are known, also behind two stations; another one is not. A sign is told.
    const std::string told = sentences_of((*package)->warnings);
    INFO(told);
    CHECK_FALSE(contains(told, "{place:gate}"));
    CHECK_FALSE(contains(told, "{empire:rival}"));
    CHECK(contains(told, "{place:door}"));
    CHECK(contains(told, "fork.shut"));
    CHECK((*package)->warnings.size() == 2);
}

TEST_CASE("campaign story: stations nobody reaches may go round in a ring, the campaign opens with warnings",
          "[campaign][authors]") {
    // The sample with rings of one and of two sequences, one of them with a way to an ending.
    auto files = read_folder(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs" / "design" / "campaign-format" /
                             "three-endings");
    REQUIRE(files);
    const auto ring = [](const std::string& id, const std::string& links) {
        return "{ \"id\": \"" + id +
               "\", \"kind\": \"sequence\", \"title\": \"title\", \"steps\": [{ \"show\": \"text\", "
               "\"text\": \"dawn.text\" }], \"links\": [" +
               links + "] }, ";
    };
    for (auto& [name, text] : files->files) {
        if (name == "campaign.json") {
            const std::size_t at = text.find("\"nodes\": [");
            REQUIRE(at != std::string::npos);
            text.insert(at + 10,
                        ring("a", "{ \"to\": \"a\" }") + ring("b", "{ \"to\": \"c\" }") +
                            ring("c",
                                 "{ \"when\": { \"is\": \"flag\", \"variable\": \"beaten\" }, \"to\": \"b\" }, "
                                 "{ \"to\": \"night\" }"));
        }
    }
    for (const FilesFrom from : {FilesFrom::author, FilesFrom::save}) {
        const auto package = open_package(*files, from);
        INFO((package ? std::string{} : sentences_of(package.error())));
        REQUIRE(package);
        const std::string told = sentences_of((*package)->warnings);
        INFO(told);
        for (const char* const id : {"a", "b", "c"}) {
            CHECK(contains(told, std::string{"Nobody ever gets to \""} + id + "\""));
        }
    }
}

TEST_CASE("campaign story: a chain as long as a campaign can be is looked through", "[campaign]") {
    std::string chain;
    constexpr std::size_t kLong = kMaxStations - 3;
    for (std::size_t i = kLong; i-- > 0;) {  // the last one first, so that the names go the whole way at once
        chain += "{ \"id\": \"s" + std::to_string(i) + "\", \"kind\": \"sequence\", \"title\": \"hello\", " +
                 "\"steps\": [{ \"show\": \"text\", \"text\": \"hello\" }], \"links\": [{ \"to\": \"" +
                 (i + 1 < kLong ? "s" + std::to_string(i + 1) : std::string{"good"}) + "\" }] },\n";
    }
    const std::string json =
        with(with(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"), kWon, "{ \"on\": \"won\", \"to\": \"s0\" }"),
             kGood, chain + std::string{kGood});
    const auto package = open_package(test::small_files(json));
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    CHECK((*package)->warnings.empty());  // the names of the map reach the last one
    Run run{.level = Level::normal, .station = "s0", .variables = {0, 5}};
    for (std::size_t i = 0; i < kLong; ++i) {
        run = after_sequence((*package)->campaign, run);
    }
    CHECK(run.station == "good");
}

TEST_CASE("campaign story: what lies behind an option that is closed to a race is not on its way", "[campaign]") {
    // Only race 5 can take "shut", and only it has a goal on the map behind it.
    const std::string five = R"({ "is": "chosen", "option": "race", "one_of": [5] })";
    const std::string behind =
        "{ \"id\": \"behind\", \"kind\": \"map\", \"title\": \"hello\", \"galaxy\": { \"source\": \"generated\", "
        "\"seed\": 9, \"size\": 1, \"fingerprint\": \"3-" +
        std::string(64, 'a') +
        "\" }, \"empires\": [{ \"id\": \"me\", \"control\": \"human\" }, "
        "{ \"id\": \"other\", \"control\": \"computer\" }], \"goals\": [{ \"id\": \"only\", \"need\": \"required\", "
        "\"only_if\": " +
        five +
        ", \"when\": { \"is\": \"turn_reached\", \"turn\": 5 } }], "
        "\"links\": [{ \"on\": \"won\", \"to\": \"good\" }] },\n";
    std::string json = with(story(), "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2");
    json = with(json, "\"needs\": { \"is\": \"flag\", \"variable\": \"met\" }", "\"needs\": " + five);
    json = with(json, "\"value\": -100 }], \"to\": \"good\"", "\"value\": -100 }], \"to\": \"behind\"");
    json = with(json, kFork.substr(0, 14), behind + std::string{kFork.substr(0, 14)});
    json = with(json, "\"seed\": 7", "\"seed\": \"random\"");
    json = with(json, "\"places\": [{ \"id\": \"gate\", \"star\": 3 }],", "");
    json = with(json, "\"is\": \"owns_star\", \"who\": \"rival\", \"place\": \"gate\"",
                "\"is\": \"eliminated\", \"who\": \"player\"");
    const Campaign c = read(json);
    Choices choices = first_choices(c);
    const Campaign three = settled(c, choices, Level::normal);
    CHECK(lost_map(three, Level::normal).empty());
    CHECK(three.station("fork")->fork.options.size() == 2);  // it is still seen
    CHECK(ways_of(*three.station("fork")).size() == 1);      // and leads nowhere
    CHECK(first_maps(three, "fork").empty());
    choices.set(StartOption::race, 5);
    const Campaign fifth = settled(c, choices, Level::normal);
    CHECK(lost_map(fifth, Level::normal).empty());
    REQUIRE(first_maps(fifth, "fork").size() == 1);
    CHECK(first_maps(fifth, "fork")[0]->id == "behind");
    // The same before anybody has chosen, for what the windows say.
    CHECK(first_maps(c, "fork", {.race = 3}).empty());
    CHECK(first_maps(c, "fork", {.race = 5}).size() == 1);
}

TEST_CASE("campaign story: an end of the author's own needs a way whatever the flags are", "[campaign][authors]") {
    const std::string ends =
        with(small_campaign(), "\"then\": [{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }]",
             "\"then\": [{ \"do\": \"end_map\", \"outcome\": \"fled\" }]");
    const std::string flag = "{ \"when\": { \"is\": \"flag\", \"variable\": \"met\" }, \"to\": \"bad\" }";
    const std::string won{kWon};
    says(with(ends, kWon, won + ", " + flag), "the story stops here", "hört die Geschichte hier auf");
    // With a way that always fits it is right, and so is a campaign whose end hangs on the race alone, as before.
    CHECK(read_campaign(with(ends, kWon, won + ", " + flag + ", { \"to\": \"bad\" }")).campaign.has_value());
    const std::string race =
        "{ \"when\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, \"to\": \"bad\" }";
    CHECK(read_campaign(with(with(ends, "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2"), kWon,
                             won + ", " + race + ", { \"on\": \"lost\", \"to\": \"bad\" }"))
              .campaign.has_value());
}

TEST_CASE("campaign story: before the first map a text can name no place", "[campaign]") {
    std::string json =
        with(with(story(), "[\"en\", \"de\"]", "[\"en\"]"), "\"start\": \"first\"", "\"start\": \"tale\"");
    json = with(with(json, "{ \"to\": \"fork\" }] }", "{ \"to\": \"first\" }] }"),
                "{ \"on\": \"won\", \"to\": \"tale\" }", "{ \"on\": \"won\", \"to\": \"fork\" }");
    PackageFiles files = test::small_files(json);
    files.files[1].second = with(files.files[1].second, "{ \"title\"",
                                 "{ \"tale.title\": \"T\", \"tale.one\": \"At {place:gate}\", \"tale.met\": \"M\", "
                                 "\"fork.title\": \"F\", \"fork.text\": \"At {place:gate}\", \"fork.open\": \"O\", "
                                 "\"fork.shut\": \"S\", \"fork.why\": \"W\", \"title\"");
    const auto package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    const std::string told = sentences_of((*package)->warnings);
    INFO(told);
    CHECK(contains(told, "station tale: The text \"tale.one\""));
    CHECK_FALSE(contains(told, "\"fork.text\""));
    const std::vector<const Station*> maps = first_maps((*package)->campaign, "tale");
    REQUIRE(maps.size() == 1);
    CHECK(maps[0]->id == "first");
}

TEST_CASE("campaign story: every way of the sample leads to one of its three endings", "[campaign]") {
    const auto package = sample();
    const Campaign& c = package->campaign;
    struct Way {
        std::string_view first, choice, second, ending;
        bool chest;
        std::size_t pages;  // of the epilogue
    };
    const std::vector<Way> ways{
        {"won", "share", "", "harbour", false, 1},  {"won", "share", "", "harbour", true, 2},
        {"lost", "share", "", "harbour", false, 2}, {"lost", "share", "", "harbour", true, 3},
        {"won", "build", "won", "tower", true, 1},  {"won", "build", "lost", "night", true, 1},
        {"lost", "build", "won", "tower", true, 1}, {"won", "wait", "won", "tower", false, 1},
        {"won", "wait", "lost", "night", false, 1}, {"lost", "wait", "won", "tower", false, 1},
        {"lost", "wait", "lost", "night", true, 1},
    };
    std::set<std::string> reached;
    for (const Level level : {Level::easy, Level::normal, Level::hard}) {
        const Campaign now = settled(c, {}, level);
        for (const Way& way : ways) {
            INFO(way.first << " " << way.choice << " " << way.second << ", chest " << way.chest);
            Run run = start_run(*package, level, 3);
            CHECK(run.station == "letter");
            CHECK(pages_now(now, run, now.station("letter")->sequence.steps).size() ==
                  (level == Level::hard ? std::size_t{3} : std::size_t{2}));
            run = after_sequence(now, run);
            REQUIRE(run.station == "lamps");
            run = played(now, run, std::string{way.first}, {0, way.chest ? 1 : 0, run.variables[2]});
            if (way.first == "lost") {
                CHECK(run.station == "retreat");
                run = after_sequence(now, run);
            }
            REQUIRE(run.station == "crossing");
            const Fork& fork = now.station("crossing")->fork;
            CHECK(holds(now, fork.options[1].needs, run.variables, level) == way.chest);
            const auto option = std::ranges::find(fork.options, way.choice, &ForkOption::id) - fork.options.begin();
            run = after_fork(now, run, static_cast<std::size_t>(option));
            if (!way.second.empty()) {
                REQUIRE(run.station == "storm");
                CHECK(pages_now(now, run, now.station("storm")->map.briefing).size() ==
                      (way.first == "lost" ? std::size_t{2} : std::size_t{1}));
                run = played(now, run, std::string{way.second}, run.variables);
            }
            if (run.station == "dawn") {
                run = after_sequence(now, run);
            }
            CHECK(run.station == way.ending);
            reached.insert(run.station);
            const Ending& ending = now.station(run.station)->ending;
            CHECK(pages_now(now, run, ending.epilogue).size() == way.pages);
            // The way a save goes.
            const auto back = parse_run(run_lines(run));
            REQUIRE(back);
            CHECK(*back == run);
            CHECK(check_run(*package, *back).empty());
            CHECK(run.decisions == std::vector<Decision>{{.station = "crossing", .option = std::string{way.choice}}});
        }
    }
    CHECK(reached == std::set<std::string>{"harbour", "night", "tower"});
    for (const TextUse& use : used_texts(c)) {
        INFO(use.key);
        CHECK(package->texts.has(use.key, "en"));
        CHECK(package->texts.has(use.key, "de"));
    }
}

TEST_CASE("campaign story: a save keeps the choices, and a damaged one is refused", "[campaign][saves]") {
    PackageFiles files = test::small_files(with(story(), "[\"en\", \"de\"]", "[\"en\"]"));
    files.files[1].second = with(files.files[1].second, "{ \"title\"",
                                 "{ \"tale.title\": \"T\", \"tale.one\": \"1\", \"tale.met\": \"M\", "
                                 "\"fork.title\": \"F\", \"fork.text\": \"X\", \"fork.open\": \"O\", "
                                 "\"fork.shut\": \"S\", \"fork.why\": \"W\", \"title\"");
    const auto package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    Run run = start_run(**package, Level::normal, 7);
    // Without a choice a run is written as it was before there were any.
    const std::vector<std::string> plain{"campaign test.small 1.0.0 " + (*package)->sha256,
                                         "seed 7",
                                         "level normal",
                                         "station first 1",
                                         "variable 0",
                                         "variable 5"};
    CHECK(run_lines(run) == plain);
    run.decisions = {{.station = "fork", .option = "shut"}};
    std::vector<std::string> lines = run_lines(run);
    CHECK(lines.back() == "choice fork shut");
    REQUIRE(parse_run(lines));
    CHECK(*parse_run(lines) == run);
    CHECK(check_run(**package, run).empty());
    CHECK(check_new_run(**package, run).empty());

    for (const std::string line : {"choice", "choice fork", "choice fork shut again", "choice Fork shut",
                                   "choice fork sh-ut", "choice fork open"}) {  // the last one: the fork came once
        INFO(line);
        std::vector<std::string> broken = lines;
        broken.push_back(line);
        const auto read = parse_run(broken);
        REQUIRE_FALSE(read);
        CHECK(contains(read.error(), line));
    }
    // Names the campaign does not have.
    for (const Decision& d : {Decision{"fork", "none"}, Decision{"tale", "shut"}, Decision{"gone", "shut"}}) {
        INFO(d.station << " " << d.option);
        run.decisions = {d};
        CHECK(contains(check_run(**package, run), "no choice " + d.station + " with an option " + d.option));
    }
}

TEST_CASE("campaign story: the first map behind a story decides what the windows at the start offer", "[campaign]") {
    // Eight empires at most fit into the small first galaxy, whether a sequence stands before it or not.
    const std::string empires = "\"empires\": [{ \"id\": \"rival\"";
    std::string json =
        with(story(), "\"player\": {", "\"choices\": { \"players\": { \"from\": 3, \"to\": 13 } }, \"player\": {");
    json = with(with(json, "\"seed\": 7", "\"seed\": \"random\""), "\"places\": [{ \"id\": \"gate\", \"star\": 3 }],",
                "\"others\": \"as_chosen\",");
    json = with(json, "\"is\": \"owns_star\", \"who\": \"rival\", \"place\": \"gate\"",
                "\"is\": \"eliminated\", \"who\": \"player\"");
    const Campaign plain = read(json);
    Choices choices = first_choices(plain);
    const int most = room_at_start(plain, choices, Level::normal);
    CHECK(most < 13);
    json = with(json, "\"start\": \"first\"", "\"start\": \"tale\"");
    json = with(with(json, "{ \"to\": \"fork\" }] }", "{ \"to\": \"first\" }] }"),
                "{ \"on\": \"won\", \"to\": \"tale\" }", "{ \"on\": \"won\", \"to\": \"fork\" }");
    CHECK(room_at_start(read(json), choices, Level::normal) == most);
}

namespace {

// No mistake and no warning that holds these words.
void silent(const std::string& json, std::string_view words) {
    const ReadResult r = read_campaign(json);
    const auto opened = open_package(openmoo2::test::small_files(json));
    const std::string all = sentences_of(opened ? (*opened)->warnings : opened.error());
    INFO(all);
    CHECK(r.campaign.has_value());
    CHECK_FALSE(contains(all, words));
}

// A warning of the whole package with both sentences and its line.
void warns(const PackageFiles& files, std::string_view en, std::string_view de) {
    const auto opened = open_package(files);
    INFO((opened ? sentences_of((*opened)->warnings) : sentences_of(opened.error())));
    REQUIRE(opened);
    const auto found =
        std::ranges::find_if((*opened)->warnings, [&](const Problem& p) { return contains(p.sentence(false), en); });
    REQUIRE(found != (*opened)->warnings.end());
    CHECK(found->warning);
    CHECK(contains(found->sentence(true), de));
}

}  // namespace

TEST_CASE("campaign story: a goal that can never be reached is told (#1959)", "[campaign][authors]") {
    const std::string hold = "\"hold_turns\": 2, \"until_turn\": { \"easy\": 30, \"normal\": 20, \"hard\": 10 }";
    const auto held = [&](const char* to) { return with(small_campaign(), hold, to); };
    silent(held("\"hold_turns\": 30, \"until_turn\": 30"), "until_turn");
    warns(openmoo2::test::small_files(held("\"hold_turns\": 31, \"until_turn\": 30")), "cannot be reached before",
          "nicht zu erreichen");
    // On one level only.
    warns(openmoo2::test::small_files(held("\"hold_turns\": { \"easy\": 2, \"normal\": 2, \"hard\": 11 }, "
                                           "\"until_turn\": { \"easy\": 30, \"normal\": 20, \"hard\": 10 }")),
          "cannot be reached before", "nicht zu erreichen");
    const std::string when = "\"when\": { \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }";
    const auto rich = [&](const char* to) { return with(small_campaign(), when, to); };
    warns(openmoo2::test::small_files(rich("\"until_turn\": 30, \"when\": { \"is\": \"turn_reached\", \"turn\": 31 }")),
          "cannot be reached before", "nicht zu erreichen");
    const std::string counter = "\"text\": \"title\", \"when\": { \"is\": \"counter\", \"variable\": \"trust\", ";
    silent(rich((counter + "\"at_least\": 10 }").c_str()), "of its counter");
    warns(openmoo2::test::small_files(rich((counter + "\"at_least\": 11 }").c_str())), "of its counter",
          "seines Zählers");
}

TEST_CASE("campaign story: links by difficulty and a way that only one race has (#1960)", "[campaign][authors]") {
    const auto level = [](const char* name, const char* to) {
        return std::format(R"({{ "on": "won", "when": {{ "is": "difficulty", "level": "{}" }}, "to": "{}" }})", name,
                           to);
    };
    const std::string three = level("easy", "good") + ", " + level("normal", "good") + ", " + level("hard", "bad");
    says(with(small_campaign(), kWon, three), "the story stops here", "hört die Geschichte hier auf");
    CHECK(read_campaign(with(small_campaign(), kWon, three + ", { \"on\": \"won\", \"to\": \"good\" }"))
              .campaign.has_value());
    const std::string ends =
        with(small_campaign(), "\"then\": [{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }]",
             "\"then\": [{ \"do\": \"end_map\", \"outcome\": \"fled\" }]");
    const std::string race =
        "{ \"when\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, \"to\": \"bad\" }";
    says(with(with(ends, "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2"), kWon,
              std::string{kWon} + ", " + race + ", { \"on\": \"lost\", \"to\": \"bad\" }"),
         "the map would start again", "Die Karte begänne von vorn", true);
}

TEST_CASE("campaign story: a goal on a flag without words is told (#1963)", "[campaign][authors]") {
    const std::string when = "\"when\": { \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }";
    const std::string flag = "\"when\": { \"is\": \"flag\", \"variable\": \"met\" }";
    warns(openmoo2::test::small_files(with(small_campaign(), when, flag)), "has no \"text\"", "hat keinen");
    silent(with(small_campaign(), when, "\"text\": \"title\", " + flag), "has no \"text\"");
}

TEST_CASE("campaign story: a script does not hide a map that nothing wins (#1961)", "[campaign][authors]") {
    const std::string json = with(with(small_campaign(), "\"need\": \"required\"", "\"need\": \"optional\""),
                                  "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": [");
    const auto files = [](const std::string& campaign, const char* script) {
        PackageFiles out = openmoo2::test::small_files(campaign);
        out.files.emplace_back("script/main.lua", script);
        std::ranges::sort(out.files);
        return out;
    };
    warns(files(json, "on('turn_end', function() act.add('trust', 1) end)"), "cannot be won", "nicht zu gewinnen");
    const auto ends = open_package(files(json, "on('turn_end', function() act.end_map('won') end)"));
    REQUIRE(ends);
    CHECK_FALSE(contains(sentences_of((*ends)->warnings), "cannot be won"));
    warns(files(with(json, kWon, std::string{kWon} + ", { \"on\": \"paece\", \"to\": \"bad\" }"),
                "on('turn_end', function() act.end_map('won') end)"),
          "paece", "paece");
}

TEST_CASE("campaign story: a text that only the script shows is checked in every language (#1962)",
          "[campaign][authors]") {
    PackageFiles files = openmoo2::test::small_files(
        with(small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    std::string german = openmoo2::test::small_texts();
    for (auto& [name, text] : files.files) {
        if (name == "text/en.json") {
            text = with(text, "{ ", "{ \"help\": \"Help, {empire:nobody}.\", ");
        }
    }
    files.files.emplace_back("text/de.json", german);
    files.files.emplace_back("script/main.lua", "on('turn_end', function() act.message('help') end)");
    std::ranges::sort(files.files);
    warns(files, "\"help\" is not translated", "nicht übersetzt");
    warns(files, "{empire:nobody}", "{empire:nobody}");
}

TEST_CASE("campaign story: an event for one race does not warn another of a restart (#1960)", "[campaign][authors]") {
    std::string json = with(small_campaign(), "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2");
    json = with(std::move(json), "\"then\": [{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }]",
                "\"only_if\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, "
                "\"then\": [{ \"do\": \"end_map\", \"outcome\": \"fled\" }]");
    const std::string race =
        "{ \"when\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, \"to\": \"bad\" }";
    silent(with(json, kWon, std::string{kWon} + ", " + race + ", { \"on\": \"lost\", \"to\": \"bad\" }"),
           "map would start again");
}

TEST_CASE("campaign story: links by difficulty after a result of its own get the rule once (#1960)",
          "[campaign][authors]") {
    std::string json = with(small_campaign(), "\"race\": 3, \"banner\": 2", "\"race\": \"ask\", \"banner\": 2");
    json = with(std::move(json), "\"then\": [{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }]",
                "\"then\": [{ \"do\": \"end_map\", \"outcome\": \"fled\" }]");
    const std::string hard = "{ \"when\": { \"is\": \"difficulty\", \"level\": \"hard\" }, \"to\": \"bad\" }";
    json = with(std::move(json), kWon, std::string{kWon} + ", " + hard + ", { \"on\": \"lost\", \"to\": \"bad\" }");
    const auto opened = open_package(openmoo2::test::small_files(json));
    REQUIRE(opened);
    const std::string all = sentences_of((*opened)->warnings);
    INFO(all);
    CHECK(contains(all, "the map starts again: put a last link without"));
    CHECK_FALSE(contains(all, "for the race"));
    CHECK(std::ranges::count_if((*opened)->warnings, [](const Problem& p) {
              return contains(p.sentence(false), "the map starts again");
          }) == 1);
}

TEST_CASE("campaign story: a level that is not offered brings no warning, a hidden goal gets one (#1959, #1963)",
          "[campaign][authors]") {
    const std::string when = "\"when\": { \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }";
    const std::string counter =
        "\"text\": \"title\", \"when\": { \"is\": \"counter\", \"variable\": \"trust\", "
        "\"at_least\": { \"easy\": 5, \"normal\": 10, \"hard\": 20 } }";
    const std::string levels = with(with(small_campaign(), when, counter), "\"nodes\": [",
                                    "\"difficulty\": { \"levels\": [\"easy\", \"normal\"] },\n\"nodes\": [");
    silent(levels, "of its counter");
    warns(openmoo2::test::small_files(with(small_campaign(), when, counter)), "(Hard)", "(Schwer)");
    // Two reasons on two levels are two sentences (#2823): out of time on Normal, out of reach on Hard.
    const auto two = open_package(openmoo2::test::small_files(with(
        small_campaign(),
        R"("when": { "is": "owns_systems", "who": "player", "count": 3 }, "hold_turns": 2, "until_turn": { "easy": 30, "normal": 20, "hard": 10 })",
        R"("text": "title", "when": { "is": "counter", "variable": "trust", "at_least": { "easy": 1, "normal": 1, "hard": 99 } }, "hold_turns": 5, "until_turn": { "easy": 10, "normal": 2, "hard": 10 })")));
    INFO((two ? sentences_of((*two)->warnings) : sentences_of(two.error())));
    REQUIRE(two);
    const auto told = [&](Fault fault) {
        const auto at = std::ranges::find((*two)->warnings, fault, &Problem::fault);
        return at != (*two)->warnings.end() ? at->values.at(1) : std::string{};
    };
    CHECK(told(Fault::goal_too_late) == "Normal");
    CHECK(told(Fault::goal_too_high) == "Hard");
    warns(openmoo2::test::small_files(
              with(small_campaign(), when, "\"hidden\": true, \"when\": { \"is\": \"flag\", \"variable\": \"met\" }")),
          "has no \"text\"", "hat keinen");
}

TEST_CASE("campaign story: a script text that only the other language has says that nothing is shown (#1962)",
          "[campaign][authors]") {
    PackageFiles files = openmoo2::test::small_files(
        with(small_campaign(), "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
    files.files.emplace_back("text/de.json", with(openmoo2::test::small_texts(), "{ ", "{ \"help\": \"Hilfe\", "));
    files.files.emplace_back("script/main.lua", "on('turn_end', function() act.message('help') end)");
    std::ranges::sort(files.files);
    const auto opened = open_package(files);
    REQUIRE(opened);
    const std::string all = sentences_of((*opened)->warnings);
    INFO(all);
    CHECK(contains(all, "A text is missing: \"help\""));
    CHECK_FALSE(contains(all, "The other language is shown"));
}

// Two sequences that lead to each other and that no way from the start reaches (#2354): the campaign opens with a
// warning, for nobody comes there. A run of somebody else that stands there would be told for ever.
TEST_CASE("campaign story: a run beside the ways of the story is refused, one on them is not", "[campaign][saves]") {
    const std::string ring = R"({ "id": "one", "kind": "sequence", "title": "first.title",
"steps": [{ "show": "text", "when": { "is": "flag", "variable": "met" }, "text": "title" }], "links": [{ "to": "two" }] },
{ "id": "two", "kind": "sequence", "title": "first.title",
"steps": [{ "show": "text", "when": { "is": "flag", "variable": "met" }, "text": "title" }], "links": [{ "to": "one" }] },
)";
    std::string json = with(with(small_campaign(), kGood, ring + std::string{kGood}), "[\"en\", \"de\"]", "[\"en\"]");
    const auto package = open_package(test::small_files(json));
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    CHECK(std::ranges::count((*package)->warnings, Fault::never_reached, &Problem::fault) == 2);
    Run run = start_run(**package, Level::normal, 7);
    for (const char* on_the_way : {"first", "good", "bad"}) {
        INFO(on_the_way);
        run.station = on_the_way;
        CHECK(check_run(**package, run).empty());
    }
    for (const char* beside : {"one", "two"}) {
        run.station = beside;
        CHECK(
            contains(check_run(**package, run), std::string{"no way of the campaign leads to the station "} + beside));
    }
    run.station = "gone";
    CHECK(contains(check_run(**package, run), "no station gone"));
}

TEST_CASE("campaign story: a map that is lost before its goal can be reached is told (#2887)", "[campaign][authors]") {
    const std::string goal =
        R"("when": { "is": "owns_systems", "who": "player", "count": 3 }, "hold_turns": 2, "until_turn": { "easy": 30, "normal": 20, "hard": 10 })";
    const std::string failure = R"("when": { "is": "owns_star", "who": "rival", "place": "gate" }, "hold_turns": 2)";
    const std::string event =
        R"("when": { "is": "turn_reached", "turn": 3 }, "then": [{ "do": "message", "from": "rival", "text": "hello" }])";
    const std::string survive = with(small_campaign(), goal, R"("when": { "is": "turn_reached", "turn": 80 })");
    const auto turn = [](const std::string& n) { return R"({ "is": "turn_reached", "turn": )" + n + " }"; };
    // The levels on which it is told, "" = not at all.
    const auto told = [](const std::string& json, const std::string& script = {}) {
        PackageFiles files = openmoo2::test::small_files(
            script.empty() ? json : with(json, "\"nodes\": [", "\"script\": \"script/main.lua\",\n\"nodes\": ["));
        if (!script.empty()) {
            files.files.emplace_back("script/main.lua", script);
            std::ranges::sort(files.files);
        }
        const auto opened = open_package(files);
        INFO((opened ? sentences_of((*opened)->warnings) : sentences_of(opened.error())));
        REQUIRE(opened);
        const auto at = std::ranges::find((*opened)->warnings, Fault::goal_lost_before, &Problem::fault);
        return at == (*opened)->warnings.end() ? std::string{} : at->values.at(0) + ": " + at->values.at(1);
    };
    const auto by_event = [&](const std::string& when, const std::string& outcome = "lost") {
        return with(survive, event,
                    "\"when\": " + when + R"(, "then": [{ "do": "end_map", "outcome": ")" + outcome + "\" }]");
    };
    const std::string all = "hold: Easy, Normal, Hard";
    // An event counts before the goals of its turn.
    CHECK(told(by_event(turn("80"))) == all);
    CHECK(told(by_event(turn("81"))).empty());
    CHECK(told(by_event(turn(R"({ "easy": 90, "normal": 81, "hard": 60 })"))) == "hold: Hard");
    // Certain by then, whatever else happens; or not certain at all.
    const std::string money = R"({ "is": "treasury", "who": "player", "at_least": 500 })";
    CHECK(told(by_event(R"({ "any": [)" + money + ", " + turn("70") + "] }")) == all);
    CHECK(told(by_event(R"({ "all": [)" + money + ", " + turn("70") + "] }")).empty());
    CHECK(told(by_event(R"({ "all": [)" + turn("20") + ", " + turn("80") + "] }")) == all);
    // A victory of an event, or of the game itself, comes in time; and nobody knows what a script does.
    CHECK(told(by_event(turn("80"), "won")).empty());
    CHECK(told(by_event(turn("80")), "on('turn_end', function() end)").empty());
    // A defeat of the list counts behind the goals, and with its "hold_turns" later still.
    const auto by_defeat = [&](const std::string& n, const std::string& hold) {
        return with(survive, failure, "\"when\": " + turn(n) + hold);
    };
    CHECK(told(by_defeat("79", "")) == all);
    CHECK(told(by_defeat("80", "")).empty());
    CHECK(told(by_defeat("78", ", \"hold_turns\": 2")) == all);
    CHECK(told(by_defeat("79", ", \"hold_turns\": 2")).empty());
    // A goal that may be missed is no reason.
    CHECK(told(with(with(by_event(turn("80")), R"("need": "required")", R"("need": "optional")"),
                    R"("need": "optional", "points": 40)", R"("need": "required", "points": 40)"))
              .empty());
    warns(openmoo2::test::small_files(by_event(turn("80"))), "The map is lost before \"hold\"",
          "Die Karte ist verloren, bevor");
}
