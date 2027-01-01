// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reading a campaign (#620): the model, every kind of mistake with its sentence, the texts and the packed files.
#include <algorithm>
#include <catch2/generators/catch_generators.hpp>
#include <filesystem>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "../work_time.hpp"
#include "campaign_support.hpp"
#include "openmoo2/campaign/campaign.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/sim/remembered_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"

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
    // "none" takes the rules of the original, but not its slips where the Remake was always right (#1030).
    const ReadResult none = read_campaign(
        with(small_campaign(), "\"start\": \"first\",", "\"start\": \"first\", \"rules\": { \"preset\": \"none\" },"));
    INFO(sentences_of(none.problems));
    REQUIRE(none.campaign);
    CHECK(none.campaign->rule_options == sim::read_saved_options(sim::rule_option_registry(), {}));
    CHECK(none.campaign->rule_options.size() < c.rule_options.size());
    // A switch that was taken out because it did nothing is no problem of the campaign (#1150).
    for (const std::string sign : {"", "-"}) {
        CAPTURE(sign);
        const ReadResult old =
            read_campaign(with(small_campaign(), "\"start\": \"first\",",
                               "\"start\": \"first\", \"rules\": { \"preset\": \"none\", \"options\": [ \"" + sign +
                                   "fix.events.arrival_without_zoom\" ] },"));
        INFO(sentences_of(old.problems));
        REQUIRE(old.campaign);
        CHECK(old.problems.empty());
        CHECK(old.campaign->rule_options == none.campaign->rule_options);
    }
    // No map ever followed the player's window (#1083), and nobody can choose that any more (#1430).
    const ReadResult window =
        read_campaign(with(small_campaign(), "\"start\": \"first\",",
                           "\"start\": \"first\", \"rules\": { \"options\": [\"opt.galaxy.fit_window\"] },"));
    CHECK(sentences_of(window.problems).find("does not exist") != std::string::npos);
    // The wide galaxies of before stay what they were.
    const ReadResult wide =
        read_campaign(with(small_campaign(), "\"start\": \"first\",",
                           "\"start\": \"first\", \"rules\": { \"options\": [\"opt.galaxy.wide_21_9\"] },"));
    REQUIRE(wide.campaign);
    CHECK(wide.problems.empty());
    const auto shape = sim::galaxy_options_from(options_for(*wide.campaign, wide.campaign->station("first")->map));
    CHECK(shape.shape == sim::GalaxyShape::wide_21_9);
    CHECK(shape.shape_same_stars);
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
        {"\"start\": \"first\"", "\"start\": \"nowhere\"", "The way leads to \"nowhere\""},
        {"\"start\": \"first\",", "\"start\": \"first\", \"start\": \"first\",", "for the second time"},
        {"\"start\": \"first\",", "\"start\": \"first\", \"colour\": 1,", "does not know \"colour\""},
        {"\"start\": \"first\"", "\"start\": \"First!\"", "must be an id"},
        {"\"format\": \"openmoo2-campaign\"", "\"format\": \"other\"", "\"format\" must be"},
        {"\"format_version\": \"1.0\"", "\"format_version\": \"2.0\"",
         "has the format 2.0, which this version of the program cannot read. A newer OpenMOO2"},
        {"\"format_version\": \"1.0\"", "\"format_version\": 1.0", "\"format_version\" must be like"},
        {"\"race\": 3", "\"race\": 13", "\"race\" is 0 to 12 or \"own\", not 13"},
        {"\"race\": 3", "\"race\": 3.5", "not 3.5"},
        {"\"race\": 3", "\"race\": \"asks\"", "\"race\" is 0 to 12 or \"own\", not \"asks\""},
        {"\"type\": \"flag\"", "\"type\": \"word\"", "must be one of flag, counter"},
        {"\"id\": \"trust\"", "\"id\": \"met\"", "two of the variable met"},
        {"\"kind\": \"map\"", "\"kind\": \"hub\"", "\"kind\" must be one of map, ending, sequence, choice"},
        {"\"kind\": \"map\",", "\"kind\": \"map\", \"map_of\": \"first\",",
         "cannot play that yet: \"map_of\" of a map"},
        {"\"seed\": 7", "\"seed\": \"random\"", "A place names a star, but every run has another galaxy"},
        {"\"seed\": 7", "\"seed\": -1", "from 0 to 4294967295."},
        {"\"source\": \"generated\"", "\"source\": \"hand_made\"", "cannot play that yet: a hand-made galaxy"},
        {"\"id\": \"third\", \"control\": \"computer\"", "\"id\": \"third\", \"control\": \"human\"", "not 2"},
        {"\"id\": \"third\"", "\"id\": \"rival\"", "two of the empire rival"},
        {"\"id\": \"third\",", "\"id\": \"third\", \"race\": 3,", "The race of \"third\" is on this map already"},
        {"\"id\": \"third\",", "\"id\": \"third\", \"banner\": 2,", "The banner of \"third\" is taken"},
        {"{ \"id\": \"gate\", \"star\": 3 }", "{ \"id\": \"gate\", \"star\": 3 }, { \"id\": \"door\", \"star\": 3 }",
         "\"door\" and \"gate\" are the same star"},
        {"\"control\": \"human\"", "\"control\": \"human\", \"race\": 4", "it stands in \"player\""},
        {"\"is\": \"owns_systems\", \"who\": \"player\"", "\"is\": \"owns_systems\", \"who\": \"nobody\"",
         "There is no empire \"nobody\""},
        {"\"is\": \"owns_systems\"", "\"is\": \"dances\"", "there is no condition \"dances\""},
        {"\"is\": \"owns_systems\"", "\"is\": \"fleet_strength\"",
         "cannot play that yet: the condition \"fleet_strength\""},
        {"\"count\": 3", "\"turn\": 3", "does not know \"turn\""},
        {"\"at_least\": 500", "\"at_least\": \"many\"", "\"at_least\" must be a whole number"},
        {"\"place\": \"gate\"", "\"place\": \"door\"", "There is no place \"door\""},
        {"\"do\": \"message\"", "\"do\": \"spawn_monster\"", "cannot play that yet: the effect \"spawn_monster\""},
        {"\"do\": \"message\"", "\"do\": \"sing\"", "there is no effect \"sing\""},
        {"\"easy\": 30, ", "", "needs \"easy\""},
        {"{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"heaven\" }",
         "The way leads to \"heaven\""},
        {"{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"peace\", \"to\": \"good\" }",
         "waits for the result \"peace\""},
        {"{ \"on\": \"won\", \"to\": \"good\" }", "{ \"on\": \"won\", \"to\": \"first\" }", "makes a circle"},
        {"\"need\": \"required\"", "\"need\": \"optional\"", "The map \"first\" cannot be won"},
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
    CHECK(contains(at,
                   "campaign.json, line 13, station first: 0 does not fit here (count): it is a whole number from 1"));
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
    CHECK(contains(told(std::string(2 * 1024 * 1024, ' ')), "at most 1048576 are possible"));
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
        CHECK((p.warning || contains(p.text, "cannot play that yet")));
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
    REQUIRE((*package)->warnings.size() == 1);  // the German file is missing: one slip, one sentence
    CHECK((*package)->warnings[0].fault == Fault::language_missing);
    CHECK(contains(sentences_of((*package)->warnings), "text/de.json: There are no texts in the language de at all"));
    CHECK((*package)->texts.find("title", "de") == "Small");
    CHECK((*package)->texts.find("no.such.key", "de") == "no.such.key");

    PackageFiles files = small_files();
    files.files[1].second = "{ \"title\": \"Small\" }";
    const auto missing = open_package(files);
    REQUIRE_FALSE(missing);
    CHECK(contains(sentences_of(missing.error()),
                   "text/en.json, station first: A text is missing: \"first.title\" (en)"));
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
    // The German dative (#1051): the name itself while nobody says another one.
    CHECK(fill_placeholders("{race_dat:5} {race_dat:6} {race_dat:x}", context) == "Fives 6 {race_dat:x}");
    names.race_dative = [](int r) { return r == 5 ? std::string{"Fivesn"} : std::string{}; };
    CHECK(fill_placeholders("{race:5} {race_dat:5}", context) == "Fives Fivesn");
    CHECK(unknown_placeholders("{race_dat:5} {race_dat}") == std::vector<std::string>{"race_dat"});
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
    CHECK(failure_sentence(texts, map.failures[0], context) ==
          "The empire Rivals holds the system Sol, 2 turns in a row");
    context.language = "de";
    context.date_separator = ',';
    context.money_unit = "MC";
    CHECK(goal_sentence(texts, map.goals[1], context) == "500 MC ansparen");  // the unit of the map (#873)
    CHECK(goal_sentence(texts, map.goals[0], context) ==
          "3 Sternsysteme halten, 2 Spielzüge hintereinander, bis Sternzeit 3502,0");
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

TEST_CASE("campaign: given empires, designs and the effects on ships, treaties and presents (#621)", "[campaign]") {
    // Parts of the map, as an author writes them.
    const std::string designs = R"("designs": [
{ "id": "guard", "name": "hello", "hull": 1, "picture": 2, "drive": 0, "armour": 2, "shield": 1, "computer": 0,
  "weapons": [{ "number": 3, "count": 2, "arc": "all" }, { "number": 21, "count": 4 }], "specials": [11] },
{ "id": "settlers", "kind": "colony_ship" }],)";
    const auto with_effects = [&](const std::string& effects, const std::string& ships) {
        return with(small_campaign(), "\"goals\": [", ships + "\"at_start\": [" + effects + "], \"goals\": [");
    };
    const std::string make =
        R"({ "do": "create_ships", "who": "rival", "place": "gate", "design": "guard", "count": { "easy": 1, "normal": 2, "hard": 3 }, "group": "watch", "hold": true })";
    const std::string all =
        make + R"(, { "do": "create_ships", "who": "player", "place": "gate", "design": "settlers" },
{ "do": "order", "group": "watch", "order": "free" }, { "do": "remove_group", "group": "watch" },
{ "do": "give_technology", "who": "rival", "number": 40 },
{ "do": "give_building", "who": "rival", "place": "gate", "orbit": 2, "number": 7 },
{ "do": "create_colony", "who": "third", "place": "gate", "count": 4 },
{ "do": "set_treaty", "who": "player", "whom": "third", "treaty": "alliance" },
{ "do": "declare_war", "who": "rival", "whom": "player" },
{ "do": "lock_treaty", "who": "rival", "whom": "player", "turns": 12 },
{ "do": "change_relation", "who": "rival", "whom": "third", "amount": -30 },
{ "do": "change_planet", "place": "gate", "orbit": 1, "climate": 8, "minerals": 3 },
{ "do": "change_planet", "place": "gate", "orbit": 0, "climate": 2, "minerals": 0, "size": 4 })";
    const std::string json =
        with(with(with_effects(all, designs), "\"id\": \"rival\",",
                  "\"id\": \"rival\", \"race\": 5, \"banner\": 4, \"personality\": 1, \"ruler\": \"hello\","),
             "\"is\": \"owns_star\", \"who\": \"rival\", \"place\": \"gate\"",
             "\"is\": \"group_at\", \"group\": \"watch\", \"place\": \"gate\", \"count\": 2");
    const ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    const Map& map = r.campaign->station("first")->map;
    CHECK(map.empires[0].race == 5);
    CHECK(map.empires[0].personality == 1);
    CHECK(map.empires[2].race == -1);
    CHECK(ship_groups(map) == std::vector<std::string>{"watch"});
    REQUIRE(map.designs.size() == 2);
    CHECK(map.designs[0].parts.weapons[0].arc == 16);

    const sim::Mission mission = make_mission(*r.campaign, map, Level::hard);
    using Order = sim::CampaignOrderKind;
    CHECK(mission.groups == 1);
    REQUIRE(mission.designs.size() == 2);
    CHECK(mission.designs[0].drive == 0);
    CHECK(mission.designs[1].kind == sim::CampaignDesign::Kind::colony_ship);
    REQUIRE(mission.at_start.size() == 13);
    const sim::CampaignOrder& ships = mission.at_start[0];
    CHECK(ships.kind == Order::create_ships);
    CHECK(ships.who == 1);
    CHECK(ships.star == 3);
    CHECK(ships.index == 0);
    CHECK(ships.number == 0);
    CHECK(ships.amount == 3);
    CHECK(ships.hold);
    CHECK(mission.at_start[1].index == -1);
    CHECK(mission.at_start[1].number == 1);
    CHECK(mission.at_start[2].kind == Order::hold_group);
    CHECK_FALSE(mission.at_start[2].hold);
    CHECK(mission.at_start[5].orbit == 2);
    CHECK(mission.at_start[6].orbit == -1);
    CHECK(mission.at_start[7].treaty == sim::TreatyKind::alliance);
    CHECK(mission.at_start[9].amount == 12);
    CHECK(mission.at_start[11].kind == Order::change_planet);
    CHECK(mission.at_start[11].orbit == 1);
    CHECK(mission.at_start[11].number == 8);
    CHECK(mission.at_start[11].amount == 3);
    CHECK(mission.at_start[11].index == -1);  // the size stays
    CHECK(mission.at_start[12].index == 4);
    CHECK(mission.failures[0].when.index == 0);
    CHECK(mission.failures[0].when.star == 3);
    const std::vector<TextUse> uses = used_texts(*r.campaign);
    CHECK(std::ranges::count(uses, "hello", &TextUse::key) == 1);

    // The mistakes an author makes with them.
    const auto wrong = [&](const std::string& effect, const std::string& ships_of_map, std::string_view sentence) {
        const std::string text = told(with_effects(effect, ships_of_map));
        INFO(text);
        CHECK(contains(text, sentence));
    };
    wrong(make, "", "There is no ship \"guard\"");
    wrong(with(make, "\"who\": \"rival\"", "\"who\": \"player\""), designs, "Only the ships of a computer player");
    wrong(with(make, "\"group\": \"watch\", ", ""), designs, "\"hold\" needs a \"group\"");
    wrong(with(make, "\"hard\": 3", "\"hard\": 21"), designs, "from 1 to 20");
    wrong(R"({ "do": "remove_group", "group": "ghosts" })", designs, "brings the ships \"ghosts\"");
    wrong(make + R"(, { "do": "order", "group": "watch", "order": "move" })", designs,
          "cannot play that yet: the order \"move\"");
    wrong(make + R"(, { "do": "order", "group": "watch", "order": "dance" })", designs, "one of stay, free");
    wrong(R"({ "do": "declare_war", "who": "rival", "whom": "rival" })", "", "\"rival\" stands on both sides");
    wrong(R"({ "do": "lock_treaty", "who": "rival", "whom": "player" })", "", "needs \"turns\"");
    wrong(make, with(designs, "\"hull\": 1", "\"hull\": 6"), "from 0 to 5");
    wrong(make, with(designs, "\"id\": \"settlers\"", "\"id\": \"settlers\", \"hull\": 1"), "does not know \"hull\"");
    wrong(make, with(designs, "\"id\": \"settlers\"", "\"id\": \"guard\""), "two of the design guard");
}

TEST_CASE("campaign: raids and closed roads are read, and their mistakes are named (#2928)", "[campaign][raids]") {
    using Kind = sim::CampaignDesign::Kind;
    using Order = sim::CampaignOrderKind;
    const std::string designs = R"("designs": [{ "id": "small", "kind": "invader", "hull": 4, "name": "hello" },
{ "id": "beast", "kind": "monster", "monster": 0 }, { "id": "guard", "hull": 1 }],)";
    const auto with_effects = [&](const std::string& effects, const std::string& ships) {
        return with(small_campaign(), "\"goals\": [", ships + "\"at_start\": [" + effects + "], \"goals\": [");
    };
    const std::string raid =
        R"({ "do": "create_ships", "who": "invaders", "place": "gate", "design": "small", "count": { "easy": 1, "normal": 2, "hard": 3 }, "group": "raid", "hold": true })";
    const std::string beasts = R"({ "do": "create_ships", "who": "monsters", "place": "gate", "design": "beast" })";
    const std::string road =
        R"({ "do": "game_event", "event": "closed_road", "turns": { "easy": 1, "normal": 5, "hard": 100 } })";
    const ReadResult r = read_campaign(with_effects(
        raid + ", " + beasts + ", " + road + R"(, { "do": "order", "group": "raid", "order": "free" })", designs));
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    const Map& map = r.campaign->station("first")->map;
    const sim::Mission mission = make_mission(*r.campaign, map, Level::hard);
    REQUIRE(mission.at_start.size() == 4);
    CHECK(mission.designs[0].kind == Kind::invader);
    CHECK(mission.designs[0].hull == 4);
    CHECK(mission.designs[1].kind == Kind::beast);
    CHECK(mission.designs[1].monster == 0);
    CHECK(mission.at_start[0].kind == Order::create_ships);
    CHECK(mission.at_start[0].who == -1);
    CHECK(mission.at_start[0].amount == 3);
    CHECK(mission.at_start[0].hold);
    CHECK(mission.at_start[1].who == -1);
    CHECK(mission.at_start[1].index == -1);
    CHECK(mission.at_start[2].kind == Order::close_roads);
    CHECK(mission.at_start[2].amount == 100);

    const auto wrong = [&](const std::string& effect, const std::string& ships_of_map, std::string_view sentence) {
        const std::string text = told(with_effects(effect, ships_of_map));
        INFO(text);
        CHECK(contains(text, sentence));
    };
    wrong(with(raid, "invaders", "monsters"), designs, "The ships \"small\" do not belong to those who get them");
    wrong(with(raid, "invaders", "rival"), designs, "The ships \"small\" do not belong to those who get them");
    wrong(with(raid, "\"small\"", "\"guard\""), designs, "The ships \"guard\" do not belong to those who get them");
    wrong(with(raid, "invaders", "pirates"), designs, "There is no empire \"pirates\"");
    wrong(R"({ "do": "give_money", "who": "invaders", "amount": 5 })", designs, "There is no empire \"invaders\"");
    wrong(with(raid, "\"group\": \"raid\", ", ""), designs, "\"hold\" needs a \"group\"");
    wrong(raid, with(designs, "\"hull\": 4", "\"hull\": 5"), "from 0 to 4");
    wrong(raid, with(designs, "\"monster\": 0", "\"monster\": 5"), "from 0 to 4");
    wrong(raid, with(designs, ", \"hull\": 4", ""), "needs \"hull\"");
    wrong(raid, with(designs, "\"monster\": 0", "\"hull\": 0"), "does not know \"hull\"");
    wrong(with(road, "100", "101"), designs, "from 1 to 100");
    wrong(with(road, "closed_road", "plague"), designs, "closed_road");
    wrong(R"({ "do": "game_event", "event": "closed_road" })", designs, "needs \"turns\"");
    // Nobody can have one of the two words as his id.
    const std::string taken = with(small_campaign(), "\"id\": \"third\"", "\"id\": \"monsters\"");
    CHECK(contains(told(taken), "An empire cannot be called \"monsters\""));
}

TEST_CASE("campaign: the guide of a map is read, and its mistakes are named (#532)", "[campaign]") {
    const std::string ships =
        R"("designs": [{ "id": "scout", "hull": 0 }], "at_start": [{ "do": "remove_ships", "who": "player" },
{ "do": "create_ships", "who": "player", "place": "gate", "design": "scout", "group": "eyes" }], )";
    const std::string steps = R"("guide": { "steps": [
{ "id": "look", "pages": [{ "text": "hello" }, { "text": "title" }], "way": [{ "on": "galaxy-map", "mark": "star", "place": "gate" }, { "on": "star-system-popup", "mark": "button", "button": "back", "text": "first.title" }], "until": { "is": "left", "screen": "star-system-popup", "instead": "colony" }, "look_at": "gate" },
{ "id": "send", "pages": [{ "text": "hello" }], "way": [{ "on": "galaxy-map", "mark": "fleet", "group": "eyes" }], "until": { "is": "sent", "group": "eyes", "place": "gate" } },
{ "id": "choose", "pages": [{ "text": "hello" }], "way": [{ "on": "colony-popup", "mark": "button", "button": ["invade", "bombard"] }], "until": { "is": "turn_reached", "turn": 4 } },
{ "id": "bye", "pages": [{ "text": "good.title" }], "way": [{ "on": "galaxy-map" }] }] }, )";
    const auto json = [&](const std::string& guide) {
        return with(small_campaign(), "\"goals\": [", ships + guide + "\"goals\": [");
    };
    const ReadResult r = read_campaign(json(steps));
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    const Map& map = r.campaign->station("first")->map;
    CHECK(map.guide.only_marked);
    REQUIRE(map.guide.steps.size() == 4);
    const GuideStep& look = map.guide.steps[0];
    CHECK(look.pages == std::vector<std::string>{"hello", "title"});
    CHECK(look.end == GuideEnd::left);
    CHECK(look.instead == "colony");
    CHECK(look.look_at == "gate");
    REQUIRE(look.way.size() == 2);
    CHECK(look.way[0].mark == GuideMark::star);
    CHECK(look.way[1].buttons == std::vector{GuideButton::back});
    CHECK(map.guide.steps[1].end == GuideEnd::sent);
    CHECK(map.guide.steps[2].way[0].buttons.size() == 2);
    REQUIRE(map.guide.steps[2].when.size() == 1);
    CHECK(resolve_condition(*r.campaign, map, Level::easy, map.guide.steps[2].when[0]).amount == 4);
    CHECK(map.guide.steps[3].end == GuideEnd::read);
    CHECK(make_mission(*r.campaign, map, Level::easy).at_start[0].kind == sim::CampaignOrderKind::remove_ships);
    CHECK(std::ranges::count(used_texts(*r.campaign), "first.title", &TextUse::key) == 1);

    // The screens of a new game, with a guide or without: what the campaign has set does not react there (#994).
    const auto screens = [](const std::string& text) {
        return with(text, "\"banner\": 2", "\"banner\": 2, \"screens\": \"new_game\"");
    };
    CHECK(read_campaign(screens(json(steps))).campaign);
    CHECK(read_campaign(screens(small_campaign())).campaign);
    CHECK(read_campaign(screens(json(with(steps, "\"guide\": {", "\"guide\": { \"only_marked\": false,")))).campaign);

    const auto wrong = [&](std::string_view from, std::string_view to, std::string_view sentence) {
        const std::string text = told(json(with(steps, from, to)));
        INFO(text);
        CHECK(contains(text, sentence));
    };
    wrong("\"group\": \"eyes\" }]", "\"group\": \"ears\" }]", "brings the ships \"ears\"");
    wrong("\"mark\": \"star\"", "\"mark\": \"moon\"", "one of none, button, star");
    wrong("\"button\": \"back\"", "\"button\": \"forth\"", "one of research");
    wrong("\"mark\": \"star\", \"place\": \"gate\"", "\"mark\": \"star\"", "needs \"place\"");
    wrong("\"id\": \"send\"", "\"id\": \"look\"", "two of the step of the guide look");
    wrong("\"look_at\": \"gate\"", "\"look_at\": \"nowhere\"", "nowhere");
    wrong("\"on\": \"colony-popup\"", "\"on\": \"Colony Popup\"", "the name of a screen");
    wrong("\"is\": \"sent\", \"group\"", "\"is\": \"sent\", \"count\": 1, \"group\"", "does not know \"count\"");
}

TEST_CASE(
    "campaign: a text of a guide may have a second one for the light, which is checked and may be missing (#2501)",
    "[campaign]") {
    Texts texts;
    texts.set("en", "a", "corners");
    texts.set("en", "a.light", "frame");
    texts.set("en", "b", "plain");
    texts.set("de", "b", "schlicht");
    CHECK(texts.with_light("a", "en") == "a.light");
    CHECK(texts.with_light("a", "de") == "a.light");  // both come from the main language
    CHECK(texts.with_light("b", "en") == "b");
    texts.set("de", "a", "Ecken");
    CHECK(texts.with_light("a", "de") == "a");  // rather the author's German than English
    texts.set("en", "b.light", "framed");
    CHECK(texts.with_light("b", "de") == "b");

    const auto files = read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial");
    REQUIRE(files);
    const auto with_line = [&](std::string_view line) {
        PackageFiles changed = *files;
        const auto german =
            std::ranges::find(changed.files, "text/de.json", &std::pair<std::string, std::string>::first);
        REQUIRE(german != changed.files.end());
        german->second = with(german->second, "{", "{\n  " + std::string{line} + ",");
        const auto package = open_package(changed);
        REQUIRE(package);
        return sentences_of((*package)->warnings);
    };
    CHECK(with_line("\"step.look.1.light\": \"Der Stern im Ring.\"").empty());  // in one language only
    CHECK(contains(with_line("\"step.look.1.light\": \"Der Stern {place:gat}.\""), "{place:gat}"));
}

TEST_CASE("campaign: the tutorial that comes with the program can be played (#532)", "[campaign]") {
    const auto files = read_folder(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "campaigns" / "tutorial");
    INFO((files ? std::string{} : files.error()));
    REQUIRE(files);
    const auto package = open_package(*files);
    if (!package) {
        FAIL(sentences_of(package.error()));
    }
    CHECK((*package)->warnings.empty());  // every text is there in both languages
    const Campaign& c = (*package)->campaign;
    CHECK(c.saving == Saving::never);
    CHECK(c.new_game_screens);
    CHECK(c.station(c.start)->map.guide.steps.size() >= 20);
}

TEST_CASE("campaign: the name of a place must fit into a star (#807)", "[campaign]") {
    for (const std::string_view good :
         {"Needle Eye", "Nadel\xC3\xB6hr", "\xC3\x84\xC3\x96\xC3\x9C\xC3\xA4\xC3\xB6\xC3\xBC\xC3\x9F", "12345678901234",
          "\xC3\xBC"
          "234567890123"
          "\xC3\xBC",
          "Ann's 2nd (a)"}) {
        INFO(good);
        CHECK(star_name_fault(good).empty());
    }
    CHECK(contains(star_name_fault("123456789012345"), "has 15 characters, a star has room for 14"));
    CHECK(contains(star_name_fault(""), "empty"));
    CHECK(contains(star_name_fault("Gate "), "blank at an end"));
    CHECK(contains(star_name_fault("G{ruler}"), "has the character {"));
    CHECK(contains(star_name_fault("A > B"), "has the character >"));  // an accented letter in French fonts
    CHECK(contains(star_name_fault("Caf\xC3\xA9"), "fonts do not have"));
    CHECK_FALSE(star_name_fault("Two\nlines").empty());
    CHECK_FALSE(star_name_fault("Half\xC3").empty());

    // In a campaign: file, line and station of every language that is wrong; nothing is cut.
    PackageFiles files = small_files(with(small_campaign(), "\"star\": 3", "\"star\": 3, \"name\": \"gate.name\""));
    files.files[1].second =
        with(files.files[1].second, "\"title\": \"Small\"", "\"title\": \"Small\", \"gate.name\": \"Gate\"");
    CHECK(open_package(files).has_value());
    // Signs that only other languages lack: older campaigns with them still open, the maker is warned (#1592).
    for (const std::string name : {"A & B", "X=1", "<Gate>", "A `B"}) {
        INFO(name);
        PackageFiles older = files;
        older.files[1].second = with(older.files[1].second, "\"Gate\"", "\"" + name + "\"");
        const auto opened = open_package(older);
        REQUIRE(opened.has_value());
        CHECK(contains(sentences_of((*opened)->warnings), "The star cannot be called"));
    }
    for (const std::string name : {"A | B", "Much too long & more"}) {
        PackageFiles older = files;
        older.files[1].second = with(older.files[1].second, "\"Gate\"", "\"" + name + "\"");
        CHECK_FALSE(open_package(older).has_value());
    }
    files.files.emplace_back("text/de.json", "{\n\"title\": \"Klein\",\n\"gate.name\": \"Das viel zu lange Tor\"\n}");
    const auto wrong = open_package(files);
    REQUIRE_FALSE(wrong.has_value());
    const std::string text = sentences_of(wrong.error());
    INFO(text);
    CHECK(contains(text, "text/de.json, line 3, station first: The star cannot be called \"Das viel zu lange Tor\""));
    CHECK(contains(text, "(the place gate)"));
    CHECK_FALSE(contains(text, "text/en.json, line"));
}

TEST_CASE("campaign: many warnings never hide a mistake", "[campaign]") {
    // A file of a newer format has any number of unknown keys; behind them stands a real mistake.
    std::string keys;
    for (int i = 0; i < 200; ++i) {
        keys += "\"k" + std::to_string(i) + "\": 1, ";
    }
    const std::string newer = with(with(small_campaign(), "\"1.0\"", "\"1.7\""), "\"start\":", keys + "\"start\":");
    const ReadResult good = read_campaign(newer);
    CHECK(good.campaign);
    CHECK(good.problems.size() <= 2 * kMaxProblems);
    CHECK(contains(told(with(newer, "\"race\": 3", "\"race\": 77")), "\"race\" is 0 to 12"));
    CHECK(contains(told(with(newer, "\"to\": \"good\"", "\"to\": \"nowhere\"")), "nowhere"));
    CHECK(contains(told(with(newer, "\"start\": \"first\"", "\"start\": \"nowhere\"")), "nowhere"));
}

TEST_CASE("campaign: a language without its texts does not hide a missing text", "[campaign]") {
    // 60 messages, none translated into the first language, the last one missing in the default language as well.
    std::string events, texts;
    for (int i = 0; i < 60; ++i) {
        const std::string n = std::to_string(i);
        events += "{ \"id\": \"e" + n +
                  "\", \"when\": { \"is\": \"turn_reached\", \"turn\": 3 }, \"then\": [{ \"do\": \"message\", "
                  "\"text\": \"line." +
                  n + "\" }] }, ";
        texts += i < 59 ? "\"line." + n + "\": \"x\", " : "";
    }
    PackageFiles files = small_files(with(with(small_campaign(), "[\"en\", \"de\"]", "[\"de\", \"en\"]"),
                                          "{ \"id\": \"hello\"", events + "{ \"id\": \"hello\""));
    files.files[1].second = with(files.files[1].second, "{ \"title\"", "{ " + texts + "\"title\"");
    const auto package = open_package(files);
    REQUIRE_FALSE(package.has_value());
    CHECK(contains(sentences_of(package.error()), "text/en.json, station first: A text is missing: \"line.59\" (en)"));
}

TEST_CASE("campaign: an event may be the only way to win a map", "[campaign]") {
    const std::string optional = with(small_campaign(), "\"need\": \"required\"", "\"need\": \"optional\"");
    CHECK(contains(told(optional), "cannot be won"));
    const std::string event = "{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }";
    const ReadResult won =
        read_campaign(with(optional, event, event + ", { \"do\": \"end_map\", \"outcome\": \"won\" }"));
    INFO(sentences_of(won.problems));
    CHECK(won.campaign);
    CHECK(contains(told(with(optional, event, event + ", { \"do\": \"end_map\", \"outcome\": \"lost\" }")),
                   "cannot be won"));
}

TEST_CASE("campaign: a building that does not stay is no present", "[campaign]") {
    const std::string event = "{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }";
    for (const int number : {11, 17, 37, 44, 48}) {
        INFO("building " << number);
        CHECK(contains(told(with(small_campaign(), event,
                                 "{ \"do\": \"give_building\", \"who\": \"rival\", \"place\": \"gate\", \"number\": " +
                                     std::to_string(number) + " }")),
                       "does not stay"));
    }
}

TEST_CASE("campaign: a file of texts in a language the campaign does not name is left out", "[campaign]") {
    PackageFiles files = small_files(with(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"), "\"star\": 3",
                                          "\"star\": 3, \"name\": \"gate.name\""));
    files.files[1].second =
        with(files.files[1].second, "\"title\": \"Small\"", "\"title\": \"Small\", \"gate.name\": \"Gate\"");
    files.files.emplace_back("text/de.json", "{ \"gate.name\": \"Das viel zu lange Tor\" }");
    const auto package = open_package(files);
    REQUIRE(package.has_value());
    CHECK((*package)->texts.find("gate.name", "de") == "Gate");
    CHECK(contains(sentences_of((*package)->warnings), "text/de.json"));
}

TEST_CASE("campaign: a placeholder with a wrong id is told", "[campaign]") {
    PackageFiles files = small_files(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"));
    CHECK((*open_package(files))->warnings.empty());
    files.files[1].second = with(files.files[1].second, "{empire:rival}", "{empire:rivall} {place:gat} {counter:trus}");
    const auto package = open_package(files);
    REQUIRE(package.has_value());
    const std::string text = sentences_of((*package)->warnings);
    INFO(text);
    CHECK(contains(text, "{empire:rivall}"));
    CHECK(contains(text, "{place:gat}"));
    CHECK(contains(text, "{counter:trus}"));
}

TEST_CASE("campaign: a text knows the places and empires of its own map, an ending those of the map before it",
          "[campaign]") {
    // The first map leads to the endings; a second one has neither the place nor the empire.
    const std::string second =
        "{ \"id\": \"second\", \"kind\": \"map\", \"title\": \"second.title\", "
        "\"galaxy\": { \"source\": \"generated\", \"seed\": 8, \"size\": 0 }, "
        "\"empires\": [{ \"id\": \"me\", \"control\": \"human\" }, { \"id\": \"other\", \"control\": \"computer\" }], "
        "\"goals\": [{ \"id\": \"one\", \"need\": \"required\", \"when\": { \"is\": \"turn_reached\", \"turn\": 5 } "
        "}], "
        "\"links\": [{ \"on\": \"won\", \"to\": \"late\" }] },\n"
        "{ \"id\": \"late\", \"kind\": \"ending\", \"title\": \"good.title\", \"result\": \"victory\", "
        "\"epilogue\": [{ \"text\": \"late.text\" }] },\n";
    std::string json =
        with(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"), "{ \"id\": \"good\", \"kind\": \"ending\"",
             second + "{ \"id\": \"good\", \"kind\": \"ending\"");
    json = with(with(json, "\"points\": 50", "\"points\": 50, \"epilogue\": [{ \"text\": \"hello\" }]"),
                "{ \"on\": \"lost\", \"to\": \"bad\" }", "{ \"on\": \"lost\", \"to\": \"second\" }");
    json = with(json, "\"to\": \"late\" }", "\"to\": \"late\" }, { \"on\": \"lost\", \"to\": \"bad\" }");
    PackageFiles files = small_files(json);
    files.files[1].second =
        with(files.files[1].second, "{ \"title\"",
             "{ \"second.title\": \"At {place:gate}\", \"late.text\": \"{empire:other}, {empire:rival}\", \"title\"");
    const auto package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package.has_value());
    const std::string text = sentences_of((*package)->warnings);
    INFO(text);
    CHECK(contains(text,
                   "station second: The text \"second.title\" names something that is not there: the player would see "
                   "{place:gate}"));
    CHECK(contains(
        text,
        "station late: The text \"late.text\" names something that is not there: the player would see {empire:rival}"));
    CHECK_FALSE(contains(text, "{empire:other}"));
    CHECK_FALSE(contains(text, "station good"));  // the epilogue after the map that has them
    CHECK((*package)->warnings.size() == 2);
}

TEST_CASE("campaign: a number behind the end of its list is told and stays as it is", "[campaign]") {
    CHECK(
        unknown_placeholders("{race:12} {race_dat:12} {leader:66} {technology:211} {building:48} {star:828}").empty());
    CHECK(
        unknown_placeholders("{race:13} {race_dat:13} {leader:67} {technology:212} {building:49} {star:829}").size() ==
        6);
    NameSource names;
    names.race = [](int) { return std::string{"another word"}; };
    names.star = [](int n) { return "Star" + std::to_string(n); };
    CHECK(fill_placeholders("{race:50}", {.names = &names}) == "{race:50}");
    CHECK(fill_placeholders("{star:12} {star:900}", {.names = &names}) == "Star12 {star:900}");  // #1208
}

TEST_CASE("campaign: rule options that exclude each other are told, the campaign can still be played", "[campaign]") {
    const auto read = [](std::string_view options) {
        return read_campaign(with(small_campaign(), "\"start\": \"first\",",
                                  "\"start\": \"first\", \"rules\": { \"options\": [" + std::string{options} + "] },"));
    };
    const ReadResult two = read("\"opt.galaxy.more_planets\", \"opt.galaxy.fewer_planets\"");
    CHECK(two.campaign);
    CHECK(contains(sentences_of(two.problems), "exclude each other"));
    CHECK(read("\"opt.galaxy.more_planets\", \"opt.galaxy.no_wormholes\"").problems.empty());
    // One of the two is taken away again.
    CHECK(
        read(R"("opt.galaxy.more_planets", "opt.galaxy.fewer_planets", "-opt.galaxy.fewer_planets")").problems.empty());
}

TEST_CASE("campaign: a name that will be cut is told", "[campaign]") {
    PackageFiles files = small_files(
        with(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"),
             "\"goals\":", "\"designs\": [{ \"id\": \"guard\", \"name\": \"guard.name\", \"hull\": 1 }], \"goals\":"));
    files.files[0].second = with(files.files[0].second, "\"banner\": 2", "\"banner\": 2, \"ruler\": \"my.ruler\"");
    const std::string plain = files.files[1].second;
    const auto told_for = [&](std::string_view ruler, std::string_view ship) {
        files.files[1].second = with(
            plain, "{ \"title\"",
            "{ \"my.ruler\": \"" + std::string{ruler} + "\", \"guard.name\": \"" + std::string{ship} + "\", \"title\"");
        const auto package = open_package(files);
        REQUIRE(package.has_value());
        return sentences_of((*package)->warnings);
    };
    CHECK(told_for("12345678901234", "123456789012345").empty());
    const std::string text = told_for("123456789012345", "1234567890123456");
    INFO(text);
    CHECK(contains(text, "\"my.ruler\" is too long: only the first 14"));
    CHECK(contains(text, "\"guard.name\" is too long: only the first 15"));
}

TEST_CASE("campaign: what loses a map is written as a fact, not as a task (#1205)", "[campaign]") {
    const auto package = open_package(small_files());
    REQUIRE(package);
    const Campaign& c = (*package)->campaign;
    NameSource names;
    names.empire = [](int e) { return e == 1 ? std::string{"Rivals"} : std::string{"Thirds"}; };
    names.place_star = [](int) { return std::string{"Sol"}; };
    names.building = names.technology = names.leader = [](int n) { return "N" + std::to_string(n); };
    TextContext context{.campaign = &c, .map = &c.station("first")->map, .names = &names, .language = "en"};
    using Kind = sim::ConditionKind;
    const auto is = [](Kind kind, std::string who = {}, std::int64_t amount = 1) {
        Condition out;
        out.kind = kind;
        out.who = std::move(who);
        out.whom = "third";
        out.place = "gate";
        out.number = 7;
        out.amount = same_number(amount);
        return out;
    };
    const auto of = [](Kind kind, std::vector<Condition> parts) {
        Condition out;
        out.kind = kind;
        out.parts = std::move(parts);
        return out;
    };
    const auto say = [&](const Condition& when) {
        Failure lost;
        lost.when = when;
        lost.hold_turns = same_number(1);
        return failure_sentence((*package)->texts, lost, context);
    };
    CHECK(say(is(Kind::turn_reached, {}, 100)) == "The stardate 3510.0 is reached");
    CHECK(say(is(Kind::eliminated, "rival")) == "The empire Rivals is destroyed");
    CHECK(say(is(Kind::war, "player")) == "You are at war with the empire Thirds");
    CHECK(say(is(Kind::ships_at, "rival", 3)) == "The empire Rivals has at least 3 ships in the system Sol");
    CHECK(say(of(Kind::negation, {is(Kind::owns_systems, "player", 2)})) == "You hold fewer than 2 star systems");
    CHECK(say(of(Kind::negation, {is(Kind::owns_systems, "player", 1)})) == "You hold no star system");
    CHECK(say(of(Kind::negation, {is(Kind::owns_star, "player")})) == "You do not hold the system Sol");
    CHECK(say(of(Kind::negation, {is(Kind::treasury, "player", 50)})) == "You have less than 50 BC");
    // The opposite of "both" is "one of them not".
    const std::vector<Condition> two{is(Kind::contact, "player"), is(Kind::technology, "rival")};
    CHECK(say(of(Kind::all, two)) == "You have met the empire Thirds and the empire Rivals knows the technology N7");
    CHECK(say(of(Kind::negation, {of(Kind::all, two)})) ==
          "You have not met the empire Thirds or the empire Rivals does not know the technology N7");
    // A goal stays a task.
    CHECK(condition_sentence((*package)->texts, is(Kind::eliminated, "rival"), context) == "Destroy the empire Rivals");
    context.language = "de";
    context.date_separator = ',';
    CHECK(say(is(Kind::turn_reached, {}, 100)) == "Die Sternzeit 3510,0 ist erreicht");
    CHECK(say(is(Kind::eliminated, "rival")) == "Das Reich Rivals ist vernichtet");
    CHECK(say(is(Kind::war, "rival")) == "Das Reich Rivals führt einen Krieg mit dem Reich Thirds");
    CHECK(say(is(Kind::treaty, "player")) == "Zwischen dir und dem Reich Thirds besteht ein Nichtangriffspakt");
    CHECK(say(of(Kind::negation, {is(Kind::owns_star, "player")})) == "Du hältst das System Sol nicht");
    CHECK(say(of(Kind::negation, {is(Kind::colonies, "player", 1)})) == "Du hast keine Kolonie im System Sol");
    CHECK(say(of(Kind::any, two)) ==
          "Du bist dem Reich Thirds begegnet oder das Reich Rivals besitzt die Technologie N7");
    // Every kind has a sentence, both ways and in both languages.
    for (const char* language : {"en", "de"}) {
        context.language = language;
        for (int k = 0; k <= static_cast<int>(Kind::guard_gone); ++k) {
            const auto kind = static_cast<Kind>(k);
            if (kind == Kind::all || kind == Kind::any || kind == Kind::negation || kind == Kind::some) {
                continue;
            }
            INFO(language << " " << k);
            const bool story =
                kind == Kind::flag || kind == Kind::counter || kind == Kind::goal || kind == Kind::difficulty;
            const std::string yes = say(is(kind, "rival")), no = say(of(Kind::negation, {is(kind, "rival")}));
            CHECK_FALSE(yes.empty());
            CHECK((yes != no) == !story);
        }
    }
}

TEST_CASE("campaign: at_start that ends the map is told, the campaign still opens (#1215)", "[campaign]") {
    const auto told = [](std::string_view start, std::string_view then) {
        std::string json = with(small_campaign(), "\"goals\": [", std::string{start} + "\"goals\": [");
        json = with(json, "\"at_least\": 500 } }", "\"at_least\": 500 }" + std::string{then} + " }");
        const ReadResult read = read_campaign(json);
        CHECK(read.campaign);
        return sentences_of(read.problems);
    };
    const std::string end = R"({ "do": "end_map", "outcome": "won" })";
    CHECK(contains(told("\"at_start\": [" + end + "], ", ""), "before it has begun"));
    // By way of a goal, too.
    const std::string reach = R"("at_start": [{ "do": "end_goal", "goal": "rich", "state": "reached" }], )";
    CHECK(contains(told(reach, ", \"then\": [" + end + "]"), "before it has begun"));
    CHECK(told(reach, "").empty());
}

TEST_CASE("campaign: goals that reach each other are looked at once (#1215)", "[campaign]") {
    constexpr int kGoals = 12, kEach = 6;
    std::string goals;
    for (int g = 0; g < kGoals; ++g) {
        std::string then;
        for (int k = 1; k <= kEach; ++k) {
            then += std::format(R"({}{{ "do": "end_goal", "goal": "g{}", "state": "reached" }})", k > 1 ? ", " : "",
                                (g + k) % kGoals);
        }
        goals += std::format(R"({}{{ "id": "g{}", "need": "required", "when": {{ "is": "turn_reached", "turn": 5 }}, )"
                             R"("then": [{}] }})",
                             g > 0 ? ", " : "", g, then);
    }
    std::string json = small_campaign();
    const std::size_t from = json.find("\"goals\": ["), to = json.find("\"failures\"");
    REQUIRE(to > from);
    json.replace(
        from, to - from,
        R"("at_start": [{ "do": "end_goal", "goal": "g0", "state": "reached" }], "goals": [)" + goals + "],\n");
    ReadResult read;
    CHECK(test::worked_seconds_of([&] { read = read_campaign(json); }) < 5.0);
    INFO(sentences_of(read.problems));
    CHECK(read.campaign);
    CHECK(read.problems.empty());  // none of them ends the map
}

TEST_CASE("campaign: a text is read once, however many stations show it", "[campaign]") {
    const std::string piece = GENERATE("{}", "{ruler}", "{place:gate}");
    constexpr int kEndings = 197, kTexts = 30, kLanguages = 30;
    std::string pages, texts;
    std::string text;
    while (text.size() + piece.size() <= kMaxTextLength) {
        text += piece;
    }
    for (int t = 0; t < kTexts; ++t) {
        pages += std::format("{}{{ \"text\": \"t{}\" }}", t > 0 ? ", " : "", t);
        texts += std::format(", \"t{}\": \"{}\"", t, text);
    }
    std::string endings;
    for (int e = 0; e < kEndings; ++e) {
        endings += std::format(
            "{{ \"id\": \"e{}\", \"kind\": \"ending\", \"title\": \"title\", \"result\": \"victory\", "
            "\"epilogue\": [{}] }},\n",
            e, pages);
    }
    std::string languages = "\"en\"";
    PackageFiles files = small_files();
    files.files[1].second = with(files.files[1].second, " }", texts + " }");
    for (int l = 1; l < kLanguages; ++l) {
        const std::string name{static_cast<char>('a' + l % 26), static_cast<char>('p' + l / 26)};
        languages += ", \"" + name + "\"";
        files.files.emplace_back("text/" + name + ".json", files.files[1].second);
    }
    files.files[0].second =
        with(with(small_campaign(), "[\"en\", \"de\"]", "[" + languages + "]"),
             "{ \"id\": \"good\", \"kind\": \"ending\"", endings + "{ \"id\": \"good\", \"kind\": \"ending\"");
    std::string told;
    bool opened = false;
    CHECK(test::worked_seconds_of([&] {
              const auto package = open_package(std::move(files));
              opened = package.has_value();
              told = package ? std::string{} : sentences_of(package.error());
          }) < 15.0);
    INFO(piece << "\n" << told);
    CHECK(opened);
}

TEST_CASE("campaign: an ending of two maps knows only what both of them have (#1207)", "[campaign]") {
    // The second map has the empire of the first one, but not its place.
    const std::string second =
        "{ \"id\": \"second\", \"kind\": \"map\", \"title\": \"title\", "
        "\"galaxy\": { \"source\": \"generated\", \"seed\": 8, \"size\": 0 }, "
        "\"empires\": [{ \"id\": \"me\", \"control\": \"human\" }, { \"id\": \"rival\", \"control\": \"computer\" }], "
        "\"goals\": [{ \"id\": \"one\", \"need\": \"required\", \"when\": { \"is\": \"turn_reached\", \"turn\": 5 } "
        "}], "
        "\"links\": [{ \"on\": \"won\", \"to\": \"good\" }, { \"on\": \"lost\", \"to\": \"bad\" }] },\n";
    std::string json =
        with(with(small_campaign(), "[\"en\", \"de\"]", "[\"en\"]"), "{ \"id\": \"good\", \"kind\": \"ending\"",
             second + "{ \"id\": \"good\", \"kind\": \"ending\"");
    json = with(json, "\"points\": 50", "\"points\": 50, \"epilogue\": [{ \"text\": \"end.text\" }]");
    json = with(json, "{ \"on\": \"lost\", \"to\": \"bad\" }", "{ \"on\": \"lost\", \"to\": \"second\" }");
    PackageFiles files = small_files(json);
    files.files[1].second = with(files.files[1].second, " }", ", \"end.text\": \"{place:gate} {empire:rival}\" }");
    const auto package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package.has_value());
    const std::string text = sentences_of((*package)->warnings);
    INFO(text);
    CHECK(contains(
        text,
        "station good: The text \"end.text\" names something that is not there: the player would see {place:gate}"));
    CHECK((*package)->warnings.size() == 1);
}

TEST_CASE("campaign: too many ship groups are refused in one sentence", "[campaign]") {
    std::string effects;
    for (std::size_t g = 0; g < kMaxGroups + 1; ++g) {
        effects +=
            std::format(R"({}{{ "id": "t{}", "when": {{ "is": "turn_reached", "turn": 3 }}, "then": [{{ "do": )"
                        R"("create_ships", "who": "rival", "place": "gate", "design": "guard", "group": "g{}" }}] }})",
                        g > 0 ? ", " : "", g, g);
    }
    std::string json = small_campaign();
    const std::size_t from = json.find("\"triggers\": ["), to = json.find("\"medals\"");
    REQUIRE(to > from);
    json.replace(from, to - from,
                 R"("designs": [{ "id": "guard", "name": "hello", "hull": 1, "picture": 2, "drive": 0, "armour": 2, )"
                 R"("shield": 1, "computer": 0 }], "triggers": [)" +
                     effects + "],\n");
    const std::string text = sentences_of(read_campaign(json).problems);
    INFO(text);
    CHECK(contains(text, "more than 64 groups of ships"));
}

// Every check that was added after campaigns could be saved, and that the game can do without (campaign.md, "Checks and
// saved games"): the author is refused, the player's save is not (#1410).
TEST_CASE("campaign: a check that came later does not close a saved game", "[campaign]") {
    const std::string event = "{ \"do\": \"message\", \"from\": \"rival\", \"text\": \"hello\" }";
    const std::string place = "{ \"id\": \"gate\", \"star\": 3 }";
    PackageFiles long_name =
        small_files(with(small_campaign(), place, "{ \"id\": \"gate\", \"star\": 3, \"name\": \"gate.name\" }"));
    long_name.files[1].second = with(long_name.files[1].second, "\"title\": \"Small\"",
                                     "\"title\": \"Small\", \"gate.name\": \"A gate that is too long\"");
    const std::vector<std::pair<PackageFiles, std::string>> later{
        {small_files(with(small_campaign(), event,
                          "{ \"do\": \"give_building\", \"who\": \"rival\", \"place\": \"gate\", \"number\": 11 }")),
         "does not stay"},
        {long_name, "The star cannot be called"},
        {small_files(with(small_campaign(), place, place + ", { \"id\": \"door\", \"star\": 3 }")),
         "are the same star"}};
    for (const auto& [files, sentence] : later) {
        INFO(sentence);
        const auto refused = open_package(files);
        REQUIRE_FALSE(refused.has_value());
        CHECK(contains(sentences_of(refused.error()), sentence));
        const auto saved = open_package(files, FilesFrom::save);
        INFO((saved ? std::string{} : sentences_of(saved.error())));
        REQUIRE(saved.has_value());
        CHECK(contains(sentences_of((*saved)->warnings), sentence));
    }
    // The same files have the same number, so the run still belongs to them.
    CHECK((*open_package(small_files(), FilesFrom::save))->sha256 == (*open_package(small_files()))->sha256);
    // What the game cannot do without stays a mistake.
    CHECK_FALSE(
        open_package(small_files(with(small_campaign(), "\"to\": \"good\"", "\"to\": \"nowhere\"")), FilesFrom::save));
    CHECK_FALSE(open_package(small_files(with(small_campaign(), "\"place\": \"gate\"", "\"place\": \"door\"")),
                             FilesFrom::save));
    PackageFiles cut = small_files();
    cut.files[0].second.resize(cut.files[0].second.size() / 2);
    CHECK_FALSE(open_package(cut, FilesFrom::save));
}

TEST_CASE("campaign: a description the list cannot show at once is a warning (#1843)", "[campaign]") {
    const auto warned = [](std::size_t letters) {
        PackageFiles files = small_files(
            with(small_campaign(), "\"title\": \"title\",", "\"title\": \"title\", \"summary\": \"about\","));
        files.files[1].second = with(files.files[1].second, "\"title\": \"Small\"",
                                     "\"title\": \"Small\", \"about\": \"" + std::string(letters, 'x') + "\"");
        const auto package = open_package(files);
        REQUIRE(package);
        return std::ranges::any_of((*package)->warnings,
                                   [](const Problem& p) { return p.fault == Fault::summary_long; });
    };
    CHECK_FALSE(warned(kSummaryLetters));
    CHECK(warned(kSummaryLetters + 1));
}

TEST_CASE("campaign: a long title and an empty one are warnings, the campaign opens (#2001)", "[campaign]") {
    const auto warned = [](const std::string& title, Fault fault) {
        PackageFiles files = small_files();
        files.files[1].second =
            with(files.files[1].second, "\"first.title\": \"First\"", "\"first.title\": \"" + title + "\"");
        const auto package = open_package(files);
        REQUIRE(package);
        return std::ranges::any_of((*package)->warnings, [&](const Problem& p) { return p.fault == fault; });
    };
    CHECK_FALSE(warned(std::string(kTitleSigns, 'x'), Fault::title_long));
    CHECK(warned(std::string(kTitleSigns + 1, 'x'), Fault::title_long));
    CHECK(warned("two\\nlines", Fault::title_long));
    CHECK(warned("", Fault::text_empty));
    CHECK(warned("   ", Fault::text_empty));
    CHECK_FALSE(warned("First", Fault::text_empty));
}

TEST_CASE("campaign: a counter the player sees has a name, and a bar needs its full number (#2927)", "[campaign]") {
    const std::string_view trust = "\"min\": 0, \"max\": 10, \"start\": 5 }";
    const ReadResult before = read_campaign(small_campaign());
    REQUIRE(before.campaign);
    CHECK(before.campaign->variables[1].show.empty());  // a campaign of before shows none
    CHECK_FALSE(before.campaign->variables[1].bar);
    const ReadResult r = read_campaign(
        with(small_campaign(), trust, "\"min\": -3, \"max\": 10, \"start\": 5, \"show\": \"hello\", \"bar\": true }"));
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    CHECK(r.campaign->variables[1].show == "hello");
    CHECK(r.campaign->variables[1].bar);
    CHECK(read_campaign(with(small_campaign(), trust, "\"start\": 5, \"show\": \"hello\" }")).campaign.has_value());

    struct Case {
        std::string_view to, says;
    };
    for (const Case& c : {Case{"\"max\": 10, \"bar\": true }", "has a \"bar\" but no \"show\""},
                          {"\"start\": 5, \"show\": \"hello\", \"bar\": true }", "needs a \"max\" above 0"},
                          {"\"min\": -9, \"max\": 0, \"show\": \"hello\", \"bar\": true }", "needs a \"max\" above 0"},
                          {"\"max\": 10, \"show\": \"two words\" }", "\"show\""},
                          {"\"max\": 10, \"show\": \"hello\", \"bar\": 1 }", "\"bar\""}}) {
        const std::string all = told(with(small_campaign(), trust, c.to));
        INFO(c.to << "\n" << all);
        CHECK(contains(all, c.says));
    }
    // A flag has no number to show.
    CHECK(contains(told(with(small_campaign(), "\"type\": \"flag\"", "\"type\": \"flag\", \"show\": \"hello\"")),
                   "does not know \"show\""));
    // Its name is a text like every other: a missing one is told.
    const auto package = open_package(small_files(
        with(small_campaign(), trust, "\"min\": 0, \"max\": 10, \"start\": 5, \"show\": \"count.trust\" }")));
    REQUIRE_FALSE(package.has_value());
    CHECK(contains(sentences_of(package.error()), "count.trust"));
}
