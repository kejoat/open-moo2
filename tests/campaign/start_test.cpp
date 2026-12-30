// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a campaign leaves open at its start (#994): the forms of an option, every mistake with its sentence in both
// languages, the answers as text and in a run, and the campaign made from them.
#include "openmoo2/campaign/start.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/campaign/src/checks.hpp"
#include "campaign_support.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/sim/custom_race.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::with;

namespace {

constexpr std::string_view kPlayer = "\"player\": { \"race\": 3, \"banner\": 2 },";
constexpr std::string_view kGalaxy = "\"galaxy\": { \"source\": \"generated\", \"seed\": 7, \"size\": 0 },";
constexpr std::string_view kPlaces = "\"places\": [{ \"id\": \"gate\", \"star\": 3 }],\n";
constexpr std::string_view kLost =
    "\"failures\": [{ \"id\": \"gate_lost\", \"when\": { \"is\": \"owns_star\", \"who\": \"rival\", \"place\": "
    "\"gate\" }, \"hold_turns\": 2 }],\n";
constexpr std::string_view kEmpires =
    "[{ \"id\": \"rival\", \"control\": \"computer\" }, { \"id\": \"player\", \"control\": \"human\" }, { \"id\": "
    "\"third\", \"control\": \"computer\" }]";
constexpr std::string_view kGoalId = "{ \"id\": \"hold\", \"need\": \"required\",";
constexpr std::string_view kWon = "{ \"on\": \"won\", \"to\": \"good\" }";

// The small campaign without stars of its own, so that everything may be open.
std::string open_campaign_json() {
    std::string out = with(small_campaign(), "\"seed\": 7", "\"seed\": \"random\"");
    out = with(out, kPlaces, "");
    return with(out, kLost, "");
}
// The same with other words in some places.
std::string changed(std::initializer_list<std::pair<std::string_view, std::string_view>> all) {
    std::string out = open_campaign_json();
    for (const auto& [from, to] : all) {
        out = with(out, from, to);
    }
    return out;
}
std::string player(std::string_view text) {
    return "\"player\": { " + std::string{text} + " },";
}
// With "choices" and a map that takes them.
std::string with_choices(std::string_view choices, std::string_view galaxy = "\"size\": \"as_chosen\"") {
    return changed({{kPlayer, std::string{kPlayer} + " \"choices\": { " + std::string{choices} + " },"},
                    {"\"seed\": \"random\", \"size\": 0", "\"seed\": \"random\", " + std::string{galaxy}}});
}

Campaign read(const std::string& json) {
    ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    return *r.campaign;
}
bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}
// The sentences about a file that is refused, or (`warning`) that opens with a warning.
void says(const std::string& json, std::string_view english, std::string_view german, bool warning = false) {
    const ReadResult r = read_campaign(json);
    const std::string en = sentences_of(r.problems), de = sentences_of(r.problems, true);
    INFO(en << "\n" << de);
    CHECK(r.campaign.has_value() == warning);
    CHECK(contains(en, english));
    CHECK(contains(de, german));
}

Campaign sample() {
    const auto files =
        read_folder(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs/design/campaign-format/three-ways");
    REQUIRE(files);
    const auto package = open_package(*files);
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    INFO(sentences_of((*package)->warnings));
    CHECK((*package)->warnings.empty());
    return (*package)->campaign;
}

}  // namespace

TEST_CASE("campaign start: a campaign without the new parts asks nothing and stays the same object", "[campaign]") {
    const auto package = open_package(test::small_files());
    REQUIRE(package);
    const Campaign& c = (*package)->campaign;
    CHECK_FALSE(c.unsettled);
    CHECK_FALSE(asks_anything(c));
    CHECK(first_choices(c) == Choices{});
    const Run plain = start_run(**package, Level::hard, 9);
    const Run same = start_run(**package, Level::hard, 9, first_choices(c));
    CHECK(plain == same);
    CHECK(run_lines(plain) == run_lines(same));
    CHECK(std::ranges::none_of(run_lines(same), [](const std::string& l) { return l.starts_with("chosen"); }));
    CHECK(settled(*package, same) == *package);
    CHECK(c.race == 3);
    CHECK(c.banner == 2);
}

TEST_CASE("campaign start: the forms of an option", "[campaign]") {
    const Campaign one = read(with_choices("\"size\": 2"));
    CHECK(one.open.at(StartOption::size).values == std::vector{2});
    CHECK_FALSE(asks_anything(one));
    CHECK(settled(one, first_choices(one), Level::normal).station("first")->map.size == 2);

    const Campaign list = read(with_choices("\"size\": [3, 1]"));
    CHECK(list.open.at(StartOption::size).values == std::vector{3, 1});
    CHECK(first_choices(list).at(StartOption::size) == 3);  // the first one is where the window begins
    CHECK(asks_anything(list));

    const std::string others = std::string{"\"empires\": "} + std::string{kEmpires} + ", \"others\": \"as_chosen\"";
    const auto players = [&](std::string_view form) {
        return read(with(with_choices("\"players\": " + std::string{form}, "\"size\": 1"),
                         std::string{"\"empires\": "} + std::string{kEmpires}, others));
    };
    const Campaign range = players("{ \"from\": 3, \"to\": 6, \"begins_with\": 5 }");
    CHECK(range.open.at(StartOption::players).values == std::vector{3, 4, 5, 6, kByLot});
    CHECK(first_choices(range).at(StartOption::players) == 5);
    const Campaign drawn = players("{ \"from\": 3, \"to\": 6, \"drawn\": true }");
    CHECK_FALSE(asks_anything(drawn));
    CHECK(first_choices(drawn).at(StartOption::players) == kByLot);

    const Campaign all = read(changed({{kPlayer, player("\"race\": \"ask\", \"banner\": \"ask\"")}}));
    CHECK(all.open.at(StartOption::race).values.size() == 14);
    CHECK(all.open.at(StartOption::race).allows(kOwnRace));
    CHECK(all.open.at(StartOption::banner).values.size() == 13);
}

TEST_CASE("campaign start: every mistake has a sentence in both languages", "[campaign]") {
    says(with_choices("\"size\": 7"), "\"size\" is 0 to 3, not 7", "Zeile 5: \"size\" ist 0 bis 3, nicht 7");
    says(with_choices("\"size\": [1]"), "write the value without brackets", "Schreibe ihn ohne Klammern");
    says(with_choices("\"size\": [1, 1]"), "the value 1 twice", "den Wert 1 zweimal");
    says(with_choices("\"size\": { \"from\": 2, \"to\": 1 }"), "must be the smaller one",
         "muss die kleinere Zahl sein");
    says(with_choices("\"size\": { \"from\": 0, \"to\": 1, \"begins_with\": 3 }"), "cannot begin with 3",
         "kann nicht mit 3 beginnen");
    says(with_choices("\"size\": { \"from\": 0 }"), "needs \"from\" and \"to\"", "braucht \"from\" und \"to\"");
    says(with_choices("\"size\": 1, \"tactical_combat\": 1"), "is true or false", "ist true oder false");
    says(with_choices("\"size\": 1, \"players\": 14"), "\"players\" is 2 to 13", "\"players\" ist 2 bis 13");
    // A map takes what nobody asks for, and the other way round.
    says(with_choices("\"age\": 1"), "but \"choices\" has no \"size\"", "aber \"choices\" hat kein \"size\"");
    says(with_choices("\"size\": 1, \"age\": \"ask\""), "but no map takes it", "aber keine Karte nimmt es", true);
    // The race.
    says(changed({{kPlayer, player("\"race\": 13, \"banner\": 2")}}), "\"race\" is 0 to 12 or \"own\", not 13",
         "\"race\" ist 0 bis 12 oder \"own\", nicht 13");
    says(changed({{kPlayer, player("\"race\": { \"from\": 1, \"to\": 2 }, \"banner\": 2")}}), "write a list",
         "Schreibe eine Liste");
    says(changed({{kPlayer, player("\"race\": 3, \"own_race\": { \"picks\": 5 }, \"banner\": 2")}}),
         "only for a campaign whose \"race\" can be \"own\"", "deren \"race\" auch \"own\" sein kann");
    const auto own = [&](std::string_view fields) {
        return changed(
            {{kPlayer, player("\"race\": \"own\", \"own_race\": { " + std::string{fields} + " }, \"banner\": 2")}});
    };
    says(own("\"picks\": 51"), "\"picks\" is 0 to 50, not 51", "\"picks\" ist 0 bis 50, nicht 51");
    says(own("\"closed\": [{ \"pick\": 0 }]"), "all four governments are closed",
         "alle vier Regierungen sind gesperrt");
    says(own("\"closed\": [{ \"pick\": 17, \"options\": [1] }]"), "the pick 17 has no \"options\"",
         "die Eigenschaft 17 hat keine \"options\"");
    says(own("\"closed\": [{ \"pick\": 15, \"options\": [0] }]"), "1 (rich home) and -1 (poor home)",
         "1 (reiche Heimat) und -1 (arme Heimat)");
    says(own("\"closed\": [4]"), "an entry of \"closed\" is like", "ein Eintrag von \"closed\" ist wie");
    says(own("\"picks\": 0, \"give_back\": 0"), "only a race without any pick is left",
         "bleibt nur ein Volk ohne jede Eigenschaft", true);
    // An empire of the race the player may take.
    const auto rival = [&](std::string_view fields) {
        return changed({{kPlayer, player("\"race\": [3, 5], \"banner\": 2")},
                        {"\"id\": \"third\",", "\"id\": \"third\", " + std::string{fields}}});
    };
    says(rival("\"race\": 5,"), "the player may be race 5 himself", "der Spieler kann selbst das Volk 5 sein");
    CHECK(read(rival("\"race\": 5, \"instead\": 3,")).station("first")->map.empires[2].instead == 3);
    says(with(rival("\"race\": 5, \"instead\": 7,"), "\"id\": \"rival\", \"control\"",
              "\"id\": \"rival\", \"race\": 7, \"control\""),
         "the race 7 in \"instead\" is on this map already", "das Volk 7 in \"instead\" ist schon auf dieser Karte");
    says(rival("\"race\": 6, \"instead\": 7,"), "\"instead\" is never used", "\"instead\" wird nie gebraucht", true);
    // Room for the empires.
    const auto crowd = [&](std::string_view others) {
        return changed({{kEmpires, std::string{kEmpires} + ", \"others\": " + std::string{others}}});
    };
    says(crowd("13"), "13 empires do not fit into a galaxy of size 0", "13 Reiche passen nicht in eine Galaxie");
    says(crowd("2"), "but 3 are listed", "aber 3 stehen in der Liste");
    CHECK(read(crowd("6")).station("first")->map.others == 6);
    // Rules.
    const auto rules = [&](std::string_view open) {
        return changed({{kPlayer, std::string{kPlayer} + " \"rules\": { \"open\": " + std::string{open} + " },"}});
    };
    says(rules("[\"opt.no.such\"]"), "there is no rule option \"opt.no.such\"", "steht nicht zur Auswahl");
    says(rules("[\"opt.galaxy.fit_window\"]"), "there is no rule option", "steht nicht zur Auswahl");
    const Campaign wide = read(rules("[\"opt.galaxy.wide\"]"));  // of before #1430: it opens the shape
    CHECK(rule_is_open(wide, "opt.galaxy.shape_32_9"));
    CHECK(read(rules("[\"opt.galaxy.no_wormholes\"]")).open.open_rules.size() == 1);
    CHECK(read(rules("\"ask\"")).open.open_rules_all);
    // The level.
    const auto level = [&](std::string_view fields) {
        return changed({{kPlayer, std::string{kPlayer} + " \"difficulty\": { " + std::string{fields} + " },"}});
    };
    says(level("\"levels\": [\"brave\"]"), "\"levels\" has easy, normal and hard",
         "\"levels\" kennt easy, normal und hard");
    says(level("\"levels\": [\"easy\"], \"game_levels\": \"ask\""), "exclude each other", "schließen sich aus");
    CHECK(read(level("\"levels\": [\"easy\", \"hard\"]")).open.levels == std::array{true, false, true});
}

TEST_CASE("campaign start: a map with stars of its own leaves nothing open that moves them", "[campaign]") {
    const std::string open_size = with(small_campaign(), kGalaxy,
                                       "\"galaxy\": { \"source\": \"generated\", \"seed\": 7, \"size\": "
                                       "\"as_chosen\" },");
    const auto choices = [](const std::string& json, std::string_view what) {
        return with(json, kPlayer, std::string{kPlayer} + " " + std::string{what});
    };
    says(choices(open_size, "\"choices\": { \"size\": [0, 1] },"), "this map has fixed stars (\"seed\": 7)",
         "diese Karte hat feste Sterne (\"seed\": 7)");
    CHECK(read(choices(open_size, "\"choices\": { \"size\": 0 },")).unsettled);  // one value moves nothing
    says(choices(small_campaign(), "\"rules\": { \"open\": [\"opt.galaxy.no_wormholes\"] },"),
         "changes the galaxy, but the map first has fixed stars", "aber die Karte first hat feste Sterne");
    // All rules are open, but for those of the galaxy.
    const Campaign ask = read(choices(small_campaign(), "\"rules\": { \"open\": \"ask\" },"));
    CHECK_FALSE(rule_is_open(ask, "opt.galaxy.no_wormholes"));
    CHECK(rule_is_open(ask, "fix.ui.queue_moves"));
    // Another race moves its home planet, so the fingerprint must not speak of that.
    const auto races = [&](std::string_view print) {
        return with(with(small_campaign(), kPlayer, player("\"race\": [3, 5], \"banner\": 2")), "\"seed\": 7",
                    "\"seed\": 7" + std::string{print});
    };
    const std::string digits(64, 'a');
    says(races(", \"fingerprint\": \"2-" + digits + "\""), "needs the fingerprint that begins with \"3-\"",
         "der mit \"3-\" beginnt");
    CHECK(read(races(", \"fingerprint\": \"3-" + digits + "\"")).unsettled);
    says(races(""), "the program notices it", "bemerkt es das Programm", true);
}

TEST_CASE("campaign start: ways by race are checked for every race", "[campaign]") {
    const std::string race = player("\"race\": [3, 5, \"own\"], \"banner\": 2");
    const std::string for_five = "\"when\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, ";
    // Nobody but race 5 is led on.
    says(changed({{kPlayer, race}, {kWon, "{ \"on\": \"won\", " + for_five + "\"to\": \"good\" }"}}),
         "no link leads on for the race 3 after the result \"won\"", "für das Volk 3 führt nach dem Ergebnis \"won\"");
    const Campaign two = read(changed(
        {{kPlayer, race}, {kWon, "{ \"on\": \"won\", " + for_five + "\"to\": \"bad\" }, " + std::string{kWon}}}));
    Choices choices = first_choices(two);
    CHECK(settled(two, choices, Level::normal).station("first")->links.size() == 2);
    choices.set(StartOption::race, 5);
    const Campaign five = settled(two, choices, Level::normal);
    CHECK(next_station(five, *five.station("first"), "won", {0, 0}, Level::normal) == "bad");
    // A required goal for one race only.
    says(changed({{kPlayer, race},
                  {kGoalId, std::string{kGoalId} +
                                " \"only_if\": { \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] },"}}),
         "an own race has no required goal here", "ein eigenes Volk hat hier kein Ziel");
    // What nobody can choose, and what is not known at the start.
    const auto lost_if = [&](std::string_view condition) {
        return changed({{kPlayer, race},
                        {"\"triggers\": [{ \"id\": \"hello\",",
                         "\"triggers\": [{ \"id\": \"hello\", \"only_if\": " + std::string{condition} + ","}});
    };
    says(lost_if("{ \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [11] }"), "this is never true",
         "Das trifft nie zu", true);
    says(lost_if("{ \"is\": \"chosen\", \"option\": \"size\", \"one_of\": [1] }"), "which the campaign does not set",
         "das die Kampagne nicht festlegt");
    says(lost_if("{ \"is\": \"war\", \"who\": \"player\", \"whom\": \"rival\" }"), "is decided at the start",
         "wird beim Start der Kampagne entschieden");
    says(lost_if("{ \"is\": \"flag\", \"variable\": \"met\" }"), "cannot play that yet: a flag or a counter",
         "noch nicht spielen: ein Schalter");
    says(lost_if("{ \"is\": \"race_pick\", \"pick\": 0 }"), "every race has a government",
         "jedes Volk hat eine Regierung");
    // The first station.
    says(changed({{"\"start\": \"first\"", "\"start\": [{ \"to\": \"first\" }, { \"to\": \"first\" }]"}}),
         "need a \"when\" each", "braucht ein \"when\"");
}

TEST_CASE("campaign start: the answers decide the maps, the goals and the pages", "[campaign]") {
    const Campaign c = sample();
    CHECK(asks_picks(c));
    // Race 2 begins at another station.
    Choices two = first_choices(c);
    CHECK(two.at(StartOption::race) == 2);
    two.set(StartOption::size, 1);
    const Campaign shelter = settled(c, two, Level::easy);
    CHECK(shelter.start == "shelter");
    CHECK(shelter.race == 2);
    CHECK_FALSE(shelter.unsettled);
    const Map& market = shelter.station("market")->map;
    CHECK(market.size == 1);
    CHECK(market.random_events == false);
    CHECK(market.empires.size() == 4);  // the two of the list and two nameless ones
    CHECK(empire_number(market, "rival") == 1);
    CHECK(market.goals.size() == 1);
    CHECK(market.briefing.size() == 2);
    CHECK(shelter.station("home")->ending.epilogue.size() == 2);
    // Race 9 is the rival's, who takes another one; race 4 has a goal of its own.
    Choices nine = two;
    nine.set(StartOption::race, 9);
    CHECK(settled(c, nine, Level::easy).start == "market");
    CHECK(settled(c, nine, Level::easy).station("market")->map.empires[1].race == 4);
    Choices four = two;
    four.set(StartOption::race, 4);
    CHECK(settled(c, four, Level::easy).station("market")->map.goals.size() == 2);
    CHECK(settled(c, four, Level::easy).station("market")->map.empires[1].race == 9);
    // An own race: its picture is off the map too, and its picks decide a goal.
    auto own = parse_choices(
        c, "race=own,picture=4,picks=2/0/0/0/2/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0", Level::easy);
    INFO((own ? std::string{} : own.error()));
    REQUIRE(own);
    const Campaign mine = settled(c, *own, Level::easy);
    CHECK(mine.race == 4);
    CHECK(mine.own_picks == own->picks);
    CHECK(mine.station("market")->map.goals.back().id == "learn");
    CHECK(mine.station("market")->map.briefing.size() == 2);
    // The rules.
    Choices rules = two;
    rules.rules_on = {"opt.galaxy.no_wormholes"};
    const Campaign ruled = settled(c, rules, Level::easy);
    CHECK(std::ranges::count(ruled.rule_options, "opt.galaxy.no_wormholes") == 1);
    CHECK(ruled.rule_options.size() == c.rule_options.size() + 1);
}

TEST_CASE("campaign start: a goal that is not for this race leaves nothing behind", "[campaign]") {
    // Race 5 has no goal "rich"; an event shows it, another asks for it, and the goal itself would make ships.
    const std::string json = changed(
        {{kPlayer, player("\"race\": [3, 5], \"banner\": 2")},
         {"{ \"id\": \"rich\", \"need\": \"optional\",",
          "{ \"id\": \"rich\", \"need\": \"optional\", \"only_if\": { \"not\": { \"is\": \"chosen\", \"option\": "
          "\"race\", \"one_of\": [5] } }, \"then\": [{ \"do\": \"set_flag\", \"variable\": \"met\", \"value\": true "
          "}],"},
         {"{ \"is\": \"turn_reached\", \"turn\": 3 }, \"then\": [",
          "{ \"any\": [{ \"is\": \"goal\", \"goal\": \"rich\" }, { \"is\": \"turn_reached\", \"turn\": 3 }] }, "
          "\"then\": [{ \"do\": \"show_goal\", \"goal\": \"rich\" }, "}});
    const Campaign c = read(json);
    Choices choices = first_choices(c);
    const Map three = settled(c, choices, Level::normal).station("first")->map;
    CHECK(three.goals.size() == 2);
    CHECK(three.triggers[0].then.size() == 2);
    choices.set(StartOption::race, 5);
    const Campaign other = settled(c, choices, Level::normal);
    const Map& five = other.station("first")->map;
    CHECK(five.goals.size() == 1);
    CHECK(five.triggers[0].then.size() == 1);
    const sim::Mission mission = make_mission(other, five, Level::normal);
    REQUIRE(mission.triggers.size() == 1);
    CHECK(mission.triggers[0].when.kind == sim::ConditionKind::turn_reached);  // the goal can never be the reason
}

TEST_CASE("campaign start: conditions of a map lose what the start has decided", "[campaign]") {
    const auto when = [&](std::string_view condition, int race) {
        const Campaign c =
            read(changed({{kPlayer, player("\"race\": [3, 5], \"banner\": 2")},
                          {"{ \"is\": \"treasury\", \"who\": \"player\", \"at_least\": 500 }", condition}}));
        Choices choices = first_choices(c);
        choices.set(StartOption::race, race);
        return settled(c, choices, Level::normal).station("first")->map.goals[1].when;
    };
    const std::string both =
        "{ \"all\": [{ \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }, { \"is\": \"treasury\", \"who\": "
        "\"player\", \"at_least\": 500 }] }";
    CHECK(when(both, 5).kind == sim::ConditionKind::treasury);  // so the goals window says "Save 500 BC"
    CHECK(when(both, 3).asks == Asks::never);
    CHECK(when("{ \"not\": " + both + " }", 3).asks == Asks::always);
    const std::string either = with(both, "\"all\"", "\"any\"");
    CHECK(when(either, 5).asks == Asks::always);
    CHECK(when(either, 3).kind == sim::ConditionKind::treasury);
}

TEST_CASE("campaign start: the answers in a run and on the command line", "[campaign]") {
    const Campaign c = sample();
    const auto choices = parse_choices(
        c,
        "race=own,picture=6,picks=2/0/0/0/3/0/0/0/0/0/0/0/0/0/0/-1/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0,size=1,players=lot,"
        "tactical_combat=false,rule=+opt.galaxy.no_wormholes",
        Level::normal);
    INFO((choices ? std::string{} : choices.error()));
    REQUIRE(choices);
    CHECK(choices->picks->at(15) == -1);
    Package package{.campaign = c, .sha256 = "abc"};
    const Run run = start_run(package, Level::normal, 77, *choices);
    CHECK(run.station == "market");
    const int drawn = run.choices.at(StartOption::players);
    CHECK((drawn >= 3 && drawn <= 5));
    CHECK(start_run(package, Level::normal, 77, *choices) == run);  // the seed decides
    std::vector<int> seen;
    for (std::uint32_t seed = 0; seed < 60; ++seed) {
        seen.push_back(start_run(package, Level::normal, seed, *choices).choices.at(StartOption::players));
    }
    for (const int n : {3, 4, 5}) {
        CHECK(std::ranges::count(seen, n) > 0);
    }
    CHECK(std::ranges::minmax(seen).max == 5);
    // Into the save and back.
    const std::vector<std::string> lines = run_lines(run);
    const auto back = parse_run(lines);
    INFO((back ? std::string{} : back.error()));
    REQUIRE(back);
    CHECK(*back == run);
    CHECK(check_choices(c, back->choices).empty());
    // Damaged lines, and answers the campaign does not allow.
    const std::vector<std::string_view> damaged{"chosen size 1",    "chosen size 9x",    "chosen colour 3",
                                                "chosen picks 1/2", "chosen rule opt.x", "chosen players 14",
                                                "chosen size"};
    for (const std::string_view line : damaged) {
        INFO(line);
        std::vector<std::string> bad = lines;
        bad.emplace_back(line);
        CHECK_FALSE(parse_run(bad));
    }
    const auto refused = [&](std::string_view text) {
        const auto r = parse_choices(c, text, Level::easy);
        CHECK_FALSE(r);
        return r ? std::string{} : r.error();
    };
    CHECK(contains(refused("race=7"), "race cannot be 7"));
    CHECK(contains(refused("size=3"), "size cannot be 3"));
    CHECK(contains(refused("random_events=true"), "does not ask for random_events"));
    CHECK(contains(refused("weather=rain"), "is no choice"));
    CHECK(contains(refused("race=own,picture=2"), "cannot have the picture of race 2"));
    CHECK(contains(refused("race=own,picks=2/0/0/3/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0/0"),
                   "the pick 3 (3) is closed"));
    CHECK(contains(refused("rule=+fix.ui.queue_moves"), "is set by the campaign"));
    Choices missing = first_choices(c);
    missing.set(StartOption::size, -1);
    CHECK(contains(check_choices(c, missing), "the answer for size is missing"));
}

TEST_CASE("campaign start: the five levels of the game count as easy, normal and hard", "[campaign]") {
    const Campaign c =
        read(changed({{kPlayer, std::string{kPlayer} + " \"difficulty\": { \"game_levels\": \"ask\" },"}}));
    const Package package{.campaign = c, .sha256 = "abc"};
    const std::vector<Level> levels{Level::easy, Level::easy, Level::normal, Level::hard, Level::hard};
    for (int n = 0; n < 5; ++n) {
        Choices choices = first_choices(c);
        choices.set(StartOption::game_level, n);
        const Run run = start_run(package, Level::normal, 1, choices);
        const auto level = static_cast<std::size_t>(n);
        CHECK(run.level == levels[level]);
        CHECK(settled(c, run.choices, run.level).game_levels[static_cast<std::size_t>(run.level)] == n);
    }
}

TEST_CASE("campaign start: an own race within the limits of a campaign", "[campaign][sim]") {
    sim::CustomRace race;
    race.limits.picks = 6;
    race.limits.close(3, 3);
    race.limits.close(15, -1);
    race.limits.close(17, std::nullopt);
    race.limits.close(0, 1);
    sim::RaceRules rules{};
    for (auto& group : rules.stat_cost) {
        group = {-2, 3, 6};
    }
    CHECK(race.picks_left(rules) == 6);
    race.drop_closed();
    CHECK(race.government == 0);  // the usual one is closed
    using Click = sim::CustomRace::Click;
    CHECK(race.click_stat(rules, 2, 2) == Click::refused_closed);
    CHECK(race.stat[2] == 0);
    CHECK(race.stat_look(rules, 2, 2) == sim::PickLook::disabled);
    CHECK(race.click_stat(rules, 2, 1) == Click::done);
    CHECK(race.picks_left(rules) == 3);
    CHECK(race.click_government(rules, 1) == Click::refused_closed);
    CHECK(race.click_ability(rules, 6) == Click::refused_closed);  // the poor home
    CHECK(race.click_ability(rules, 5) == Click::done);            // the rich one is another option of the same pick
    CHECK(race.click_ability(rules, 8) == Click::refused_closed);  // pick 17 stands behind the two homes
    race.limits.give_back = 2;
    CHECK(race.click_stat(rules, 0, 0) == Click::done);
    CHECK(race.click_stat(rules, 1, 0) == Click::refused_penalties);
    race.clear();
    CHECK(race.limits.picks == 6);
    CHECK(race.government == 0);
    // Without a campaign nothing is closed and the numbers are the game's.
    CHECK(sim::RaceLimits{} == sim::CustomRace{}.limits);
    CHECK(sim::RaceLimits{}.picks == sim::kCustomRaceBudget);
}

namespace {
// The small campaign with other rules; without stars of its own unless `fixed`.
std::string with_rules(std::string_view fields, bool fixed = false) {
    const std::string line = std::string{kPlayer} + " \"rules\": { " + std::string{fields} + " },";
    return with(fixed ? small_campaign() : open_campaign_json(), kPlayer, line);
}
std::shared_ptr<const Package> package_of(const std::string& json, FilesFrom from = FilesFrom::author) {
    const auto package = open_package(test::small_files(json), from);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    return *package;
}
// Whether a run with these answers begins, and whether its save is taken again. Both ends must agree.
bool begins(const Package& package, const Choices& choices, bool& loads) {
    const Run run = start_run(package, Level::normal, 4242, choices);
    const auto back = parse_run(run_lines(run));
    const auto files = unpack_files(pack_files(package.files));
    REQUIRE(files);
    const auto again = open_package(*files, FilesFrom::save);
    loads = back && again && check_run(**again, *back).empty() && *back == run;
    return check_new_run(package, run).empty();
}
}  // namespace

TEST_CASE("campaign start: what begins can be saved and loaded, for every kind of choice", "[campaign]") {
    const std::string all_open =
        "\"size\": \"ask\", \"age\": \"ask\", \"tech_level\": \"ask\", \"tactical_combat\": \"ask\", "
        "\"random_events\": \"ask\", \"invaders\": \"ask\", \"players\": \"ask\"";
    std::string open =
        with_choices(all_open, "\"size\": \"as_chosen\", \"age\": \"as_chosen\", \"tech_level\": \"as_chosen\"");
    open = with(open, kPlayer,
                player("\"race\": \"ask\", \"banner\": \"ask\"") +
                    " \"difficulty\": { \"game_levels\": \"ask\" }, \"rules\": { \"open\": \"ask\" },");
    open = with(open, kEmpires,
                std::string{kEmpires} +
                    ", \"others\": \"as_chosen\", \"game\": { \"tactical_combat\": \"as_chosen\", \"random_events\": "
                    "\"as_chosen\", \"invaders\": \"as_chosen\" }");
    // The three listed empires need three to choose from.
    open = with(open, "\"players\": \"ask\"", "\"players\": { \"from\": 3, \"to\": 13 }");
    const std::string fixed = with_rules("\"open\": \"ask\"", true);
    const std::string few = with_rules("\"open\": [\"opt.galaxy.wide\", \"fix.ui.queue_moves\"]");
    const auto registry = sim::rule_option_registry();
    for (const std::string& json : {open, fixed, few}) {
        const auto package = package_of(json);
        const Campaign& c = package->campaign;
        const Choices first = first_choices(c);
        const auto agree = [&](const Choices& choices, bool must) {
            bool loads = false;
            const bool starts = begins(*package, choices, loads);
            CHECK((!starts || loads));
            CHECK((!must || starts));
        };
        agree(first, true);
        for (std::size_t k = 0; k < kStartOptions; ++k) {
            const auto option = static_cast<StartOption>(k);
            for (const int value : c.open.options[k].values) {
                INFO(to_string(option) << " " << value);
                Choices one = first;
                if (first.at(option) < 0) {
                    continue;
                }
                one.set(option, value);
                if (option == StartOption::race && value == kOwnRace) {
                    const auto own = parse_choices(c, "race=own", Level::normal);
                    REQUIRE(own);
                    one = *own;
                }
                agree(one, true);
            }
        }
        // Every rule there is, switched on and off: the open ones begin, the others are refused before.
        for (const sim::RuleOptionDef& d : registry) {
            for (const bool on : {true, false}) {
                INFO(d.id << " " << on);
                Choices one = first;
                (on ? one.rules_on : one.rules_off).emplace_back(d.id);
                const bool free = rule_is_open(c, d.id) && sim::selectable_in(d, sim::RuleMode::remake);
                bool loads = false;
                const bool starts = begins(*package, one, loads);
                CHECK((!starts || loads));
                CHECK(starts == free);
            }
        }
    }
    // More changed rules than "open" may name are read again.
    Choices many;
    for (int n = 0; n < 300; ++n) {
        CHECK(read_choice("rule", "+opt.test.number" + std::to_string(n), many));
    }
}

TEST_CASE("campaign start: with fixed stars the shape of the galaxy is closed, too", "[campaign]") {
    const Campaign fixed = read(with_rules("\"open\": \"ask\"", true));
    CHECK_FALSE(rule_is_open(fixed, "opt.galaxy.shape_16_9"));
    CHECK_FALSE(rule_is_open(fixed, "opt.galaxy.wide"));
    const Campaign free = read(with_rules("\"open\": \"ask\""));
    CHECK(rule_is_open(free, "opt.galaxy.shape_16_9"));
    // The shape "Window" of before (#1430) is no rule any more.
    const auto window = parse_choices(free, "rule=+opt.galaxy.fit_window", Level::normal);
    REQUIRE_FALSE(window);
    CHECK(contains(window.error(), "no rule option"));
    CHECK_FALSE(parse_choices(free, "rule=+opt.no.such", Level::normal).has_value());
}

TEST_CASE("campaign start: the rules a player may change fit together", "[campaign][rules]") {
    const std::string two = "\"options\": [\"opt.galaxy.fewer_planets\", \"opt.galaxy.more_planets\"]";
    says(with_rules(two + ", \"open\": [\"fix.ui.queue_moves\"]"), "exclude each other", "müssen sie zusammenpassen");
    says(with_rules(two), "exclude each other", "exclude each other", true);  // nothing is open: as before
    // A save goes on.
    CHECK(open_package(test::small_files(with_rules(two + ", \"open\": [\"fix.ui.queue_moves\"]")), FilesFrom::save));
    // On the command line one step takes the place of another, as a click does it.
    const Campaign c = read(with_rules("\"options\": [\"opt.galaxy.fewer_planets\"], \"open\": \"ask\""));
    const auto more = parse_choices(c, "rule=+opt.galaxy.more_planets", Level::normal);
    REQUIRE(more);
    CHECK(more->rules_off == std::vector<std::string>{"opt.galaxy.fewer_planets"});
    CHECK_FALSE(
        parse_choices(c, "rule=+opt.galaxy.more_planets,rule=+opt.galaxy.fewer_planets", Level::normal).has_value());
}

TEST_CASE("campaign start: the rows of the galaxy in campaigns that exist (#1693 to #1698)", "[campaign][rules]") {
    // Any step opens the whole setting, as each had a line of its own before.
    for (const std::string id : {"opt.galaxy.more_planets", "opt.galaxy.triple_stars", "opt.galaxy.shape_32_9"}) {
        const Campaign c = read(with_rules("\"open\": [\"" + id + "\"]"));
        CHECK(rule_is_open(c, id));
    }
    // How many monsters and whether there are any was one setting: whoever opened the one opened both.
    CHECK(rule_is_open(read(with_rules("\"open\": [\"opt.galaxy.no_space_monsters\"]")),
                       "opt.galaxy.more_space_monsters"));
    CHECK(rule_is_open(read(with_rules("\"open\": [\"opt.galaxy.more_space_monsters\"]")),
                       "opt.galaxy.no_space_monsters"));
    CHECK_FALSE(
        rule_is_open(read(with_rules("\"open\": [\"opt.galaxy.more_space_monsters\"]")), "opt.galaxy.more_specials"));
    // Fewer stars hold fewer empires: only a campaign that names them has them.
    const Campaign stars = read(with_rules("\"open\": [\"opt.galaxy.double_stars\"]"));
    CHECK(rule_is_open(stars, "opt.galaxy.quarter_more_stars"));
    CHECK_FALSE(rule_is_open(stars, "opt.galaxy.half_stars"));
    CHECK_FALSE(parse_choices(stars, "rule=+opt.galaxy.half_stars", Level::normal).has_value());
    const Campaign few = read(with_rules("\"open\": [\"opt.galaxy.three_quarter_stars\"]"));
    CHECK(rule_is_open(few, "opt.galaxy.half_stars"));
    CHECK(rule_is_open(few, "opt.galaxy.double_stars"));
}

TEST_CASE("campaign start: a rule that is retired later is no damage to a save", "[campaign][rules]") {
    const Campaign c = read(with_rules("\"open\": [\"opt.galaxy.wide\"]"));
    for (const std::string id : {"fix.events.arrival_without_zoom", "opt.of.another.time"}) {
        Choices choices = first_choices(c);
        choices.rules_on = {id};
        CHECK(check_choices(c, choices).empty());
        CHECK(chosen_rules(c, choices) == c.rule_options);
        const Package package{.campaign = c, .sha256 = "abc"};
        CHECK_FALSE(check_new_run(package, start_run(package, Level::normal, 1, choices)).empty());  // nor a choice
    }
    Choices closed = first_choices(c);
    closed.rules_on = {"fix.ui.queue_moves"};
    CHECK(contains(check_choices(c, closed), "is set by the campaign"));
}

TEST_CASE("campaign start: a race that cannot win a map is named", "[campaign]") {
    const std::string race = player("\"race\": [3, 5], \"banner\": 2");
    const std::string four = "{ \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [3] }";
    const std::string five = "{ \"is\": \"chosen\", \"option\": \"race\", \"one_of\": [5] }";
    const std::string turn = "{ \"is\": \"turn_reached\", \"turn\": 3 }";
    const std::string event = "\"triggers\": [{ \"id\": \"hello\",";
    const auto ends = [&](const std::string& only_if) {
        return "\"triggers\": [{ \"id\": \"end\", " + only_if + "\"when\": " + turn +
               ", \"then\": [{ \"do\": \"end_map\", \"outcome\": \"won\" }] }, { \"id\": \"hello\",";
    };
    const auto without_goal = [&](const std::string& trigger) {
        return changed({{kPlayer, race}, {kGoalId, "{ \"id\": \"hold\", \"need\": \"optional\","}, {event, trigger}});
    };
    // No required goal, an event for one race only.
    says(without_goal(ends("\"only_if\": " + four + ", ")), "the race 5 has no required goal here",
         "das Volk 5 hat hier kein Ziel");
    CHECK(read(without_goal(ends(""))).unsettled);
    // A required goal that is never true for one of them.
    const std::string owns = "{ \"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }";
    const auto goal = [&](const std::string& when) { return changed({{kPlayer, race}, {owns, when}}); };
    says(goal("{ \"all\": [" + five + ", " + owns + "] }"), "the race 3 can never reach the goal hold",
         "das Volk 3 kann das Ziel hold nie erreichen");
    says(goal("{ \"not\": { \"any\": [" + five + ", " + owns + "] } }"), "the race 5 can never reach the goal hold",
         "das Volk 5 kann das Ziel hold nie erreichen");
    CHECK(read(goal("{ \"any\": [" + five + ", " + owns + "] }")).unsettled);
    // By way of another goal that is not there.
    says(with(goal("{ \"is\": \"goal\", \"goal\": \"rich\" }"), "\"id\": \"rich\",",
              "\"id\": \"rich\", \"only_if\": " + five + ","),
         "the race 3 can never reach the goal hold", "das Volk 3 kann das Ziel hold nie erreichen");
    // One race wins by the goal, the other one by the event: both have their way.
    const Campaign both = read(changed({{kPlayer, race},
                                        {kGoalId, std::string{kGoalId} + " \"only_if\": " + four + ","},
                                        {event, ends("\"only_if\": " + five + ", ")}}));
    CHECK(both.unsettled);
    // What hangs on picks is only a warning.
    says(goal("{ \"all\": [{ \"is\": \"race_pick\", \"pick\": 17 }, " + owns + "] }"), "hangs on its picks",
         "hängt von den Eigenschaften", true);
}

TEST_CASE("campaign start: the number of empires is one the first galaxy holds", "[campaign]") {
    const auto crowd = [](std::string_view players, std::string_view rules) {
        return with(with(with_choices("\"size\": \"ask\", \"players\": " + std::string{players}), kEmpires,
                         std::string{kEmpires} + ", \"others\": \"as_chosen\""),
                    kPlayer, std::string{kPlayer} + std::string{rules});
    };
    const Campaign c =
        read(crowd("{ \"from\": 3, \"to\": 13, \"begins_with\": 12 }", " \"rules\": { \"open\": \"ask\" },"));
    const auto small = parse_choices(c, "size=0", Level::normal);
    REQUIRE(small);
    CHECK(small->at(StartOption::players) == 8);
    const auto refused = parse_choices(c, "players=13,size=0", Level::normal);
    REQUIRE_FALSE(refused);
    CHECK(contains(refused.error(), "13 empires do not fit into the first galaxy, it holds 8"));
    CHECK(parse_choices(c, "players=13,size=0,rule=+opt.galaxy.double_stars", Level::normal));
    // By lot: never more than there is room for, also when the size is the map's own.
    const Campaign own = read(with(with_choices("\"players\": \"ask\"", "\"size\": 0"), kEmpires,
                                   "[{ \"id\": \"rival\", \"control\": \"computer\" }, { \"id\": \"player\", "
                                   "\"control\": \"human\" }], \"others\": \"as_chosen\""));
    const Package package{.campaign = own, .sha256 = "abc"};
    Choices lot = first_choices(own);
    lot.set(StartOption::players, kByLot);
    for (std::uint32_t seed = 0; seed < 60; ++seed) {
        CHECK(start_run(package, Level::normal, seed, lot).choices.at(StartOption::players) <= 8);
    }
    // Ten empires need the author's stars, and the player could take them away.
    const auto ten = [&](std::string_view rules) {
        return with(changed({{kEmpires, std::string{kEmpires} + ", \"others\": 10"}}), kPlayer,
                    std::string{kPlayer} + std::string{rules});
    };
    const std::string stars = " \"rules\": { \"options\": [\"opt.galaxy.half_more_stars\"]";
    CHECK(read(ten(stars + " },")).station("first")->map.others == 10);
    says(ten(stars + ", \"open\": \"ask\" },"), "with every rule in \"open\"", "nicht mit jeder Regel in \"open\"");
    says(ten(stars + ", \"open\": [\"opt.galaxy.triple_stars\"] },"), "it may hold only 8", "vielleicht nur 8");
    CHECK(read(ten(stars + ", \"open\": [\"opt.galaxy.wide\"] },")).station("first")->map.others == 10);
}

TEST_CASE("campaign start: a value that follows the race is not called the campaign's", "[campaign]") {
    const auto by_way = set_by_the_way(sample());
    CHECK(by_way[static_cast<std::size_t>(StartOption::tech_level)]);
    CHECK_FALSE(by_way[static_cast<std::size_t>(StartOption::age)]);
    CHECK_FALSE(by_way[static_cast<std::size_t>(StartOption::random_events)]);
    CHECK_FALSE(by_way[static_cast<std::size_t>(StartOption::size)]);  // the player chooses it
    const auto nothing = set_by_the_way(read(small_campaign()));
    CHECK(std::ranges::count(nothing, true) == 0);
}

TEST_CASE("campaign start: the dense cluster leaves less room, too", "[campaign]") {
    const auto twelve = [&](std::string_view open) {
        const std::string json = changed({{kEmpires, std::string{kEmpires} + ", \"others\": 12"},
                                          {"\"seed\": \"random\", \"size\": 0", "\"seed\": \"random\", \"size\": 1"}});
        return with(json, kPlayer, std::string{kPlayer} + " \"rules\": { \"open\": " + std::string{open} + " },");
    };
    says(twelve("\"ask\""), "it may hold only 11", "vielleicht nur 11");
    says(twelve("[\"opt.galaxy.star_cluster\"]"), "it may hold only 11", "vielleicht nur 11");
    CHECK(read(twelve("[\"opt.galaxy.wide\"]")).station("first")->map.others == 12);
}

TEST_CASE("campaign start: goals that hang on picks or the difficulty open with a warning", "[campaign]") {
    const std::string race = player("\"race\": [3, \"own\"], \"banner\": 2");
    const std::string event = "\"triggers\": [{ \"id\": \"hello\",";
    const std::string second = "{ \"id\": \"rich\", \"need\": \"optional\",";
    for (const std::string asked :
         {"{ \"is\": \"race_pick\", \"pick\": 17 }", "{ \"is\": \"difficulty\", \"level\": \"easy\" }"}) {
        const std::string other = "{ \"not\": " + asked + " }";
        // Two required goals, one for each case.
        says(changed({{kPlayer, race},
                      {kGoalId, std::string{kGoalId} + " \"only_if\": " + asked + ","},
                      {second, "{ \"id\": \"rich\", \"need\": \"required\", \"only_if\": " + other + ","}}),
             "hangs on its picks or on another choice", "hängt von den Eigenschaften", true);
        // Or a goal and an event.
        says(changed({{kPlayer, race},
                      {kGoalId, std::string{kGoalId} + " \"only_if\": " + asked + ","},
                      {event, "\"triggers\": [{ \"id\": \"end\", \"only_if\": " + other +
                                  ", \"when\": { \"is\": \"turn_reached\", \"turn\": 3 }, \"then\": [{ \"do\": "
                                  "\"end_map\", \"outcome\": \"won\" }] }, { \"id\": \"hello\","}}),
             "hangs on its picks or on another choice", "hängt von den Eigenschaften", true);
    }
}

TEST_CASE("campaign start: when everything is answered a map that cannot be won is found", "[campaign]") {
    const std::string owns = "{ \"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }";
    const Campaign c = read(changed({{kPlayer, player("\"race\": \"own\", \"banner\": 2")},
                                     {owns, "{ \"all\": [{ \"is\": \"race_pick\", \"pick\": 17 }, " + owns + "] }"}}));
    Choices choices = first_choices(c);
    CHECK(lost_map(settled(c, choices, Level::normal), Level::normal) == "first");
    choices.picks->at(17) = 1;
    CHECK(lost_map(settled(c, choices, Level::normal), Level::normal).empty());
    // No goal is left at all.
    const Campaign none =
        read(changed({{kPlayer, player("\"race\": \"own\", \"banner\": 2")},
                      {kGoalId, std::string{kGoalId} + " \"only_if\": { \"is\": \"race_pick\", \"pick\": 17 },"}}));
    CHECK(lost_map(settled(none, first_choices(none), Level::normal), Level::normal) == "first");
    // The difficulty of the first map is known.
    const Campaign easy =
        read(changed({{kPlayer, player("\"race\": [3, 5], \"banner\": 2")},
                      {owns, "{ \"all\": [{ \"is\": \"difficulty\", \"level\": \"easy\" }, " + owns + "] }"}}));
    CHECK(lost_map(settled(easy, first_choices(easy), Level::easy), Level::easy).empty());
    CHECK(lost_map(settled(easy, first_choices(easy), Level::hard), Level::hard) == "first");
}

TEST_CASE("campaign start: a drawn number of empires stands in nobody's way", "[campaign]") {
    const std::string json =
        with(with(with_choices("\"players\": { \"from\": 3, \"to\": 6, \"drawn\": true }", "\"size\": 1"), kEmpires,
                  std::string{kEmpires} + ", \"others\": \"as_chosen\""),
             kPlayer, player("\"race\": [3, 5], \"banner\": 2"));
    const auto package = package_of(json);
    const auto choices = parse_choices(package->campaign, "race=5", Level::normal);
    INFO((choices ? std::string{} : choices.error()));
    REQUIRE(choices);
    const Run run = start_run(*package, Level::normal, 9, *choices);
    CHECK(run.choices.at(StartOption::players) >= 3);
    CHECK(check_new_run(*package, run).empty());
    // A save in which it was never drawn stays damaged.
    Run damaged = run;
    damaged.choices.set(StartOption::players, kByLot);
    CHECK(contains(check_run(*package, damaged), "never drawn"));
}

TEST_CASE("campaign start: a rule that moves fixed stars is named with its line", "[campaign][rules]") {
    const ReadResult r = read_campaign(with_rules("\"open\": [\"opt.galaxy.wide\"]", true));
    const auto at = std::ranges::find_if(
        r.problems, [](const Problem& p) { return contains(p.text, "changes the galaxy, but the map"); });
    REQUIRE(at != r.problems.end());
    CHECK(at->line == 5);
}

TEST_CASE("campaign start: limits that no own race meets", "[campaign][sim]") {
    sim::RaceRules rules{};
    rules.government_cost = {-4, 0, 7, 6};
    rules.stat_cost[0] = {-3, 2, 4};
    sim::RaceLimits limits{.picks = 5, .give_back = 0};
    CHECK(sim::any_race_fits(rules, limits));
    limits.close(0, 0);
    limits.close(0, 1);
    CHECK_FALSE(sim::any_race_fits(rules, limits));
    limits.give_back = 2;  // the weak side gives three or nothing
    CHECK_FALSE(sim::any_race_fits(rules, limits));
    limits.give_back = 3;
    CHECK(sim::any_race_fits(rules, limits));
    limits.close(1, 1);
    CHECK_FALSE(sim::any_race_fits(rules, limits));
    // A government that gives back more than is allowed is none.
    sim::RaceLimits first{.picks = 0, .give_back = 3};
    for (const int government : {1, 2, 3}) {
        first.close(0, government);
    }
    CHECK_FALSE(sim::any_race_fits(rules, first));
}

TEST_CASE("start: a campaign never offers the rule for the picks of an own race (#1887)", "[campaign][start]") {
    Campaign all;
    all.open.open_rules_all = true;
    Campaign named;
    named.open.open_rules = {"opt.newgame.race_picks_30"};
    for (const std::string_view id : {"opt.newgame.race_picks_0", "opt.newgame.race_picks_30"}) {
        CHECK_FALSE(rule_is_open(all, id));
        CHECK_FALSE(rule_is_open(named, id));
    }
    CHECK(rule_is_open(all, "opt.newgame.post_warp_start"));
}

TEST_CASE("campaign start: the links of a map are worked out once for each race, not for each result (#2519)",
          "[campaign][authors]") {
    // The events of the map can end it in many ways, and its links hang on what happened.
    std::string events, links;
    std::size_t results = 0;
    for (int e = 0; e < 10; ++e) {
        std::string then;
        for (int k = 0; k < 20; ++k, ++results) {
            then += std::string{k == 0 ? "" : ", "} + "{ \"do\": \"end_map\", \"outcome\": \"r" +
                    std::to_string(results) + "\" }";
        }
        events += "{ \"id\": \"ends" + std::to_string(e) +
                  "\", \"when\": { \"is\": \"turn_reached\", \"turn\": 9 }, \"then\": [" + then + "] }, ";
    }
    for (int k = 0; k < 8; ++k) {
        links += R"({ "when": { "is": "flag", "variable": "met" }, "to": "good" }, )";
    }
    std::string json = changed({{kPlayer, player("\"race\": [3, 5], \"banner\": 2")}});
    json = with(std::move(json), "\"triggers\": [", "\"triggers\": [" + events);
    json = with(std::move(json), "\"links\": [", "\"links\": [" + links + R"({ "to": "good" }, )");
    const std::size_t before = links_worked_out();
    const ReadResult read = read_campaign(json);
    INFO(sentences_of(read.problems));
    REQUIRE(read.campaign);
    REQUIRE(read.campaign->unsettled);
    CHECK(links_worked_out() > before);
    CHECK(links_worked_out() - before <= 2 * kMaxLinks);  // two races, one map
    // What is told is as before: without the last link the story would stop.
    const ReadResult stops = read_campaign(with(json, R"({ "to": "good" }, { "on": "won")",
                                                R"({ "on": "won", "when": { "is": "flag", "variable": "met" })"));
    CHECK(sentences_of(stops.problems).find("no \"when\" of these links is true") != std::string::npos);
}
