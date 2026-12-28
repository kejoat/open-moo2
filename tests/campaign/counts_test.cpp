// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The conditions on what a map counts (#1814), as an author writes them: read, checked with line and value, put into
// words in both languages, handed to the simulation, and kept in a save. The sample "the-count" uses them.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/campaign/texts.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::small_files;
using openmoo2::test::with;
using Kind = sim::ConditionKind;

namespace {

constexpr std::string_view kRich = R"({ "is": "treasury", "who": "player", "at_least": 500 })";

// The small campaign with this condition in the place of its optional goal's.
std::string asks(std::string_view when) {
    return with(small_campaign(), kRich, when);
}
bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

Campaign read(const std::string& json) {
    ReadResult r = read_campaign(json);
    INFO(json << "\n" << sentences_of(r.problems));
    REQUIRE(r.campaign.has_value());
    return std::move(*r.campaign);
}

}  // namespace

TEST_CASE("campaign counts: every condition is read with its optional fields and reaches the simulation",
          "[campaign][counts]") {
    struct Case {
        std::string_view json;
        Kind kind;
        int who, whom, star, hull;
        std::int64_t amount;
    };
    const std::vector<Case> cases{
        {R"({ "is": "battle_won", "who": "player" })", Kind::battle_won, 0, -1, -1, -1, 1},
        {R"({ "is": "battle_won", "who": "player", "whom": "rival", "place": "gate", "count": 3 })", Kind::battle_won,
         0, 1, 3, -1, 3},
        {R"({ "is": "battle_lost", "who": "third", "count": 2 })", Kind::battle_lost, 2, -1, -1, -1, 2},
        {R"({ "is": "battle_fought", "who": "player", "place": "gate" })", Kind::battle_fought, 0, -1, 3, -1, 1},
        {R"({ "is": "ships_lost", "who": "player", "hull": 2 })", Kind::ships_lost, 0, -1, -1, 2, 1},
        {R"({ "is": "ships_destroyed", "who": "player", "whom": "rival", "count": 5 })", Kind::ships_destroyed, 0, 1,
         -1, -1, 5},
        {R"({ "is": "colonies_lost", "who": "player" })", Kind::colonies_lost, 0, -1, -1, -1, 1},
        {R"({ "is": "thefts", "who": "rival", "whom": "player", "count": 2 })", Kind::thefts, 1, 0, -1, -1, 2},
        {R"({ "is": "spies_lost", "who": "player" })", Kind::spies_lost, 0, -1, -1, -1, 1},
        {R"({ "is": "spies_caught", "who": "player" })", Kind::spies_caught, 0, -1, -1, -1, 1},
        {R"({ "is": "hungry_turns", "who": "player", "count": { "easy": 9, "normal": 6, "hard": 3 } })",
         Kind::hungry_turns, 0, -1, -1, -1, 6},
        {R"({ "is": "technologies", "who": "player", "count": 20 })", Kind::technologies, 0, -1, -1, -1, 20},
        {R"({ "is": "ships", "who": "player", "hull": 0, "count": 4 })", Kind::ships, 0, -1, -1, 0, 4},
        {R"({ "is": "ships_moving", "who": "player" })", Kind::ships_moving, 0, -1, -1, -1, 1},
        {R"({ "is": "troops_at", "who": "player", "place": "gate", "count": 8 })", Kind::troops_at, 0, -1, 3, -1, 8},
        {R"({ "is": "self_fed", "who": "player" })", Kind::self_fed, 0, -1, -1, -1, 1},
        {R"({ "is": "guard_gone", "place": "gate" })", Kind::guard_gone, -1, -1, 3, -1, 1},
        {R"({ "is": "colonies", "who": "player", "place": "gate", "count": 2 })", Kind::colonies, 0, -1, 3, -1, 2},
        {R"({ "is": "population", "who": "player", "place": "gate", "at_least": 8 })", Kind::population, 0, -1, 3, -1,
         8},
    };
    for (const Case& c : cases) {
        INFO(c.json);
        const Campaign campaign = read(asks(c.json));
        const sim::Mission mission = make_mission(campaign, campaign.stations[0].map, Level::normal);
        const sim::MissionCondition& when = mission.goals[1].when;
        CHECK(when.kind == c.kind);
        CHECK(when.who == c.who);
        CHECK(when.whom == c.whom);
        CHECK(when.star == c.star);
        CHECK(when.hull == c.hull);
        CHECK(when.amount == c.amount);
        CHECK(mission.bases.empty());
    }
    // A list of buildings, and the group.
    Campaign c = read(asks(R"({ "is": "building", "who": "player", "number": [7, 8, 9], "count": 2 })"));
    const sim::Mission m = make_mission(c, c.stations[0].map, Level::normal);
    CHECK(m.goals[1].when.number == 7);
    CHECK(m.goals[1].when.also == std::vector<int>{8, 9});
    c = read(asks(R"({ "some": [{ "is": "battle_won", "who": "player" }, { "is": "self_fed", "who": "player" }, )"
                  R"({ "not": { "is": "ships_lost", "who": "player" } }], "count": 2 })"));
    const sim::Mission some = make_mission(c, c.stations[0].map, Level::normal);
    CHECK(some.goals[1].when.kind == Kind::some);
    CHECK(some.goals[1].when.parts.size() == 3);
    CHECK(some.goals[1].when.amount == 2);
}

TEST_CASE("campaign counts: the numbers of the start are kept once for all who ask", "[campaign][counts]") {
    std::string json =
        asks(R"({ "is": "population", "who": "player", "of_start": { "easy": 50, "normal": 75, "hard": 90 } })");
    json = with(json, R"({ "is": "owns_star", "who": "rival", "place": "gate" })",
                R"({ "any": [{ "not": { "is": "population", "who": "player", "of_start": 20 } }, )"
                R"({ "is": "technologies", "who": "rival", "count": 5, "since": "start" }, )"
                R"({ "is": "colonies", "who": "rival", "place": "gate", "of_start": 200 }, )"
                R"({ "is": "owns_systems", "who": "rival", "of_start": 300 }] })");
    const Campaign c = read(json);
    const Map& map = c.stations[0].map;
    const sim::Mission m = make_mission(c, map, Level::normal);
    REQUIRE(m.bases.size() == 4);
    CHECK(m.goals[1].when.of_start);
    CHECK(m.goals[1].when.amount == 75);
    CHECK(m.goals[1].when.base == 0);
    const auto& any = m.failures[0].when.parts;
    CHECK(any[0].parts[0].base == 0);
    CHECK(any[1].base == 1);
    CHECK(any[1].since_start);
    CHECK(any[2].base == 2);
    CHECK(m.bases[2].star == 3);
    CHECK(any[3].base == 3);
    CHECK_FALSE(m.bases[1].since_start);
    // The guide asks the same table.
    CHECK(resolve_condition(c, map, Level::normal, map.goals[1].when).base == 0);
    CHECK(sim::start_mission(m, {0, 5}).bases.size() == 4);
}

TEST_CASE("campaign counts: a wrong condition is told with file, line and value in both languages",
          "[campaign][counts]") {
    struct Case {
        std::string_view json, en, de;
    };
    const std::vector<Case> cases{
        {R"({ "is": "battle_won", "who": "player", "count": 0 })", "0 does not fit here (count)",
         "0 passt hier nicht (count)"},
        {R"({ "is": "battle_won", "who": "player", "whom": "nobody" })", "There is no empire \"nobody\"",
         "kein Reich \"nobody\""},
        {R"({ "is": "battle_won", "who": "player", "whom": "player" })", "\"player\" stands on both sides",
         "\"player\" steht auf beiden Seiten"},
        {R"({ "is": "battle_won", "who": "player", "place": "door" })", "There is no place \"door\"",
         "keinen Ort \"door\""},
        {R"({ "is": "battles_won", "who": "player" })", "do you mean \"battle_won\"?", "meinst du \"battle_won\"?"},
        {R"({ "is": "hungry_turns", "who": "player", "place": "gate" })",
         "the condition \"hungry_turns\" does not know \"place\"",
         "die Bedingung \"hungry_turns\" kennt \"place\" nicht"},
        {R"({ "is": "ships_lost", "who": "player", "hull": 6 })", "6 does not fit here (hull)",
         "6 passt hier nicht (hull)"},
        {R"({ "is": "guard_gone" })", "the condition \"guard_gone\" needs \"place\"",
         "die Bedingung \"guard_gone\" braucht \"place\""},
        {R"({ "is": "technologies", "who": "player", "count": 5, "since": "turn" })",
         "\"since\" must be one of start, not \"turn\"", "\"since\" kann start sein, nicht \"turn\""},
        {R"({ "is": "technologies", "who": "player" })", "the condition \"technologies\" needs \"count\"",
         "die Bedingung \"technologies\" braucht \"count\""},
        {R"({ "is": "population", "who": "player", "of_start": 1001 })", "1001 does not fit here (of_start)",
         "1001 passt hier nicht (of_start)"},
        {R"({ "is": "population", "who": "player", "at_least": 5, "of_start": 50 })",
         "has \"at_least\" and \"of_start\": only one of them can count",
         "hat \"at_least\" und \"of_start\": Nur eines davon kann zählen"},
        {R"({ "is": "treasury", "who": "player", "of_start": 50 })", "does not know \"of_start\"",
         "kennt \"of_start\" nicht"},
        {R"({ "is": "building", "who": "player", "number": [7, 99] })", "99 does not fit here (number)",
         "99 passt hier nicht (number)"},
        {R"({ "is": "building", "who": "player", "number": [] })", "There are 0 of them (number)",
         "Es sind 0 davon (number)"},
        {R"({ "is": "technology", "who": "player", "number": [7, 9] })", "does not fit here (number)",
         "passt hier nicht (number)"},
        {R"({ "some": [{ "is": "self_fed", "who": "player" }] })", "a group of conditions needs \"count\"",
         "eine Gruppe von Bedingungen braucht \"count\""},
        {R"({ "some": [{ "is": "self_fed", "who": "player" }, { "is": "ships", "who": "player" }], "count": 3 })",
         "3 does not fit here (count): it is a whole number from 1 to 2", "3 passt hier nicht (count)"},
        {R"({ "all": [{ "is": "self_fed", "who": "player" }], "count": 1 })", "does not know \"count\"",
         "kennt \"count\" nicht"},
    };
    for (const Case& c : cases) {
        INFO(c.json);
        const ReadResult r = read_campaign(asks(c.json));
        const auto found = std::ranges::find_if(r.problems, [&](const Problem& p) { return contains(p.text, c.en); });
        INFO(sentences_of(r.problems) << "\n" << sentences_of(r.problems, true));
        REQUIRE(found != r.problems.end());
        CHECK_FALSE(r.campaign.has_value());
        CHECK(contains(found->text_de, c.de));
        CHECK(found->line == 14);
        CHECK(contains(found->sentence(), "campaign.json, line 14, station first: "));
    }
}

TEST_CASE("campaign counts: what is true from the first turn on is told as a warning", "[campaign][counts]") {
    const std::string no_loss = R"({ "not": { "is": "ships_lost", "who": "player" } })";
    const auto warned = [](const std::string& json) {
        const ReadResult r = read_campaign(json);
        INFO(sentences_of(r.problems));
        CHECK(r.campaign.has_value());
        return sentences_of(r.problems);
    };
    const std::string alone = warned(asks(no_loss));
    INFO(alone);
    CHECK(contains(alone, "line 14, station first: \"rich\" comes true after the first turn already"));
    CHECK(contains(warned(with(small_campaign(),
                               R"({ "is": "owns_star", "who": "rival", "place": "gate" }, "hold_turns": 2)", no_loss)),
                   "\"gate_lost\" comes true"));
    CHECK(warned(asks(no_loss + ", \"hold_turns\": 40")).empty());
    CHECK(warned(asks(R"({ "all": [{ "is": "turn_reached", "turn": 9 }, )" + no_loss + "] }")).empty());
    CHECK(warned(asks(R"({ "not": { "is": "ships", "who": "player", "count": 9 } })")).empty());
    // One level without a wait is enough.
    CHECK(contains(warned(asks(no_loss + R"(, "hold_turns": { "easy": 1, "normal": 20, "hard": 40 })")),
                   "\"rich\" comes true after the first turn already: nothing"));
    // Per cent of the start: what is there already.
    const auto share = [](std::string_view of_start) {
        return asks(R"({ "is": "population", "who": "player", "of_start": )" + std::string{of_start} + " }");
    };
    CHECK(contains(warned(share("50")), "\"rich\" comes true after the first turn already: it asks for no more"));
    CHECK(contains(warned(share(R"({ "easy": 100, "normal": 120, "hard": 150 })")), "it asks for no more"));
    CHECK(warned(share("101")).empty());
}

TEST_CASE("campaign counts: a required goal that can never be reached any more needs an end of the map",
          "[campaign][counts]") {
    const std::string hold = R"("when": { "is": "owns_systems", "who": "player", "count": 3 }, "hold_turns": 2, )"
                             R"("until_turn": { "easy": 30, "normal": 20, "hard": 10 })";
    const std::string goal =
        R"("when": { "not": { "is": "ships_lost", "who": "player", "count": 2 } }, "hold_turns": 40)";
    const std::string gate = R"("when": { "is": "owns_star", "who": "rival", "place": "gate" }, "hold_turns": 2)";
    const auto warned = [](const std::string& json) {
        const ReadResult r = read_campaign(json);
        INFO(sentences_of(r.problems));
        CHECK(r.campaign.has_value());
        return contains(sentences_of(r.problems), "\"hold\" can never be reached any more, but the map goes on");
    };
    const std::string alone = with(small_campaign(), hold, goal);
    CHECK(warned(alone));
    const auto fails = [&](std::string_view when) { return with(alone, gate, "\"when\": " + std::string{when}); };
    CHECK_FALSE(warned(fails(R"({ "is": "ships_lost", "who": "player", "count": 2 })")));
    CHECK_FALSE(
        warned(fails(R"({ "any": [{ "is": "self_fed", "who": "rival" }, { "is": "ships_lost", "who": "player" }] })")));
    CHECK(warned(fails(R"({ "is": "ships_lost", "who": "player", "count": 3 })")));             // too late
    CHECK(warned(fails(R"({ "is": "ships_lost", "who": "rival", "count": 2 })")));              // another one's
    CHECK(warned(fails(R"({ "is": "ships_lost", "who": "player", "hull": 3, "count": 2 })")));  // only large ones
    CHECK_FALSE(warned(with(small_campaign(), hold, goal + ", \"until_turn\": 60")));           // it ends by itself
    const std::string event = R"("when": { "is": "turn_reached", "turn": 3 }, "then": [)";
    CHECK_FALSE(warned(with(alone, event,
                            R"("when": { "is": "ships_lost", "who": "player" }, "then": [)"
                            R"({ "do": "end_goal", "goal": "hold", "state": "failed" }, )")));
}

TEST_CASE("campaign counts: a map counts only when one of its conditions asks for it", "[campaign][counts]") {
    const auto counts = [](const std::string& json) {
        const Campaign c = read(json);
        return make_mission(c, c.stations[0].map, Level::normal).counts;
    };
    CHECK_FALSE(counts(small_campaign()));
    CHECK_FALSE(counts(asks(R"({ "is": "technologies", "who": "player", "count": 5, "since": "start" })")));
    CHECK(counts(asks(R"({ "is": "thefts", "who": "player" })")));
    CHECK(counts(asks(
        R"({ "all": [{ "is": "self_fed", "who": "player" }, { "not": { "is": "battle_lost", "who": "player" } }] })")));
    CHECK(counts(
        with(small_campaign(), R"({ "is": "turn_reached", "turn": 3 })", R"({ "is": "battle_won", "who": "rival" })")));
}

TEST_CASE("campaign counts: what cannot come back is asked for in the first turns", "[campaign][counts]") {
    const auto package = open_package(small_files());
    REQUIRE(package);
    const Campaign c = read(asks(R"({ "not": { "is": "ships_lost", "who": "player" } }, "hold_turns": 40)"));
    const Map& map = c.stations[0].map;
    for (const bool german : {false, true}) {
        const TextContext context{.campaign = &c, .map = &map, .language = german ? "de" : "en"};
        const Texts& texts = (*package)->texts;
        CHECK(goal_sentence(texts, map.goals[1], context) ==
              (german ? "Kein Schiff verlieren, in den ersten 40 Spielzügen" : "Lose no ship, in the first 40 turns"));
        // Anything else can begin again.
        Goal again = map.goals[1];
        again.when = map.failures[0].when;
        CHECK(contains(goal_sentence(texts, again, context),
                       german ? "40 Spielzüge hintereinander" : "40 turns in a row"));
    }
}

TEST_CASE("campaign counts: the sentences of goals and failures in both languages", "[campaign][counts]") {
    const auto package = open_package(small_files());
    REQUIRE(package);
    NameSource names;
    names.empire = [](int e) { return e == 1 ? std::string{"Rivals"} : std::string{"Thirds"}; };
    names.place_star = [](int) { return std::string{"Sol"}; };
    names.building = names.hull = [](int n) { return "N" + std::to_string(n); };
    struct Case {
        std::string_view json, goal_en, goal_de, fact_en, fact_de;
    };
    const std::vector<Case> cases{
        {R"({ "is": "battle_won", "who": "player" })", "Win a battle", "Eine Schlacht gewinnen",
         "You have won a battle", "Du hast eine Schlacht gewonnen"},
        {R"({ "is": "battle_won", "who": "player", "whom": "rival", "place": "gate", "count": 3 })",
         "Win 3 battles against the empire Rivals in the system Sol",
         "3 Schlachten gegen das Reich Rivals im System Sol gewinnen",
         "You have won at least 3 battles against the empire Rivals in the system Sol",
         "Du hast mindestens 3 Schlachten gegen das Reich Rivals im System Sol gewonnen"},
        {R"({ "is": "battle_lost", "who": "rival", "whom": "player", "count": 2 })",
         "Rivals: Lose 2 battles against you", "Rivals: 2 Schlachten gegen dich verlieren",
         "The empire Rivals has lost at least 2 battles against you",
         "Das Reich Rivals hat mindestens 2 Schlachten gegen dich verloren"},
        {R"({ "not": { "is": "ships_lost", "who": "player" } })", "Lose no ship", "Kein Schiff verlieren",
         "You have lost no ship", "Du hast kein Schiff verloren"},
        {R"({ "not": { "is": "ships_lost", "who": "player", "hull": 2, "count": 3 } })",
         "Lose fewer than 3 ships (class N2 or larger)", "Weniger als 3 Schiffe (Klasse N2 oder größer) verlieren",
         "You have lost fewer than 3 ships (class N2 or larger)",
         "Du hast weniger als 3 Schiffe (Klasse N2 oder größer) verloren"},
        {R"({ "is": "ships_destroyed", "who": "player", "whom": "rival", "count": 5 })",
         "Destroy 5 ships of the empire Rivals", "5 Schiffe von dem Reich Rivals zerstören",
         "You have destroyed at least 5 ships of the empire Rivals",
         "Du hast mindestens 5 Schiffe von dem Reich Rivals zerstört"},
        {R"({ "is": "colonies_lost", "who": "player", "count": 2 })", "Lose 2 colonies", "2 Kolonien verlieren",
         "You have lost at least 2 colonies", "Du hast mindestens 2 Kolonien verloren"},
        {R"({ "is": "thefts", "who": "player", "whom": "rival" })", "Steal a technology from the empire Rivals",
         "Eine Technologie von dem Reich Rivals stehlen", "You have stolen a technology from the empire Rivals",
         "Du hast eine Technologie von dem Reich Rivals gestohlen"},
        {R"({ "is": "spies_caught", "who": "player", "count": 2 })", "Catch 2 foreign spies", "2 fremde Spione fangen",
         "You have caught at least 2 foreign spies", "Du hast mindestens 2 fremde Spione gefangen"},
        {R"({ "not": { "is": "hungry_turns", "who": "player" } })", "Let no colony go hungry",
         "Keine Kolonie hungern lassen", "You have had no hungry colony", "Du hattest keine hungernde Kolonie"},
        {R"({ "is": "hungry_turns", "who": "player", "count": 4 })", "Have a hungry colony in 4 turns",
         "In 4 Spielzügen eine hungernde Kolonie haben", "You have had a hungry colony in at least 4 turns",
         "Du hattest in mindestens 4 Spielzügen eine hungernde Kolonie"},
        {R"({ "is": "technologies", "who": "player", "count": 6, "since": "start" })", "Gain 6 new technologies",
         "6 neue Technologien erlangen", "You have gained at least 6 new technologies",
         "Du hast mindestens 6 neue Technologien erlangt"},
        {R"({ "is": "technologies", "who": "player", "count": 20 })", "Know 20 technologies",
         "20 Technologien besitzen", "You know at least 20 technologies", "Du besitzt mindestens 20 Technologien"},
        {R"({ "is": "ships_moving", "who": "player", "count": 2 })", "Have 2 ships under way",
         "2 Schiffe unterwegs haben", "You have at least 2 ships under way", "Du hast mindestens 2 Schiffe unterwegs"},
        {R"({ "is": "troops_at", "who": "player", "place": "gate", "count": 8 })",
         "Have 8 units of troops in the system Sol", "8 Einheiten Bodentruppen im System Sol haben",
         "You have at least 8 units of troops in the system Sol",
         "Du hast mindestens 8 Einheiten Bodentruppen im System Sol"},
        {R"({ "is": "population", "who": "player", "of_start": 150 })", "Have 150% of the population of the start",
         "150 % der Bevölkerung vom Anfang haben", "You have at least 150% of the population of the start",
         "Du hast mindestens 150 % der Bevölkerung vom Anfang"},
        {R"({ "is": "colonies", "who": "player", "place": "gate", "count": 2 })", "Have 2 colonies in the system Sol",
         "2 Kolonien im System Sol besitzen", "You have at least 2 colonies in the system Sol",
         "Du hast mindestens 2 Kolonien im System Sol"},
        {R"({ "is": "building", "who": "player", "number": [7, 8] })", "Build N7 or N8", "N7 oder N8 bauen",
         "You have the building N7 or N8", "Du hast das Gebäude N7 oder N8"},
        {R"({ "is": "guard_gone", "place": "gate" })", "Free the system Sol of its guard",
         "Das System Sol von seinem Wächter befreien", "The guard of the system Sol is gone",
         "Der Wächter des Systems Sol ist fort"},
        {R"({ "is": "self_fed", "who": "player" })", "Grow the food of every colony on its own ground",
         "Jede Kolonie mit eigener Nahrung versorgen", "All colonies of yours grow the food they eat",
         "Alle Kolonien deines Reiches versorgen sich selbst mit Nahrung"},
        {R"({ "some": [{ "is": "battle_won", "who": "player" }, { "is": "ships", "who": "player", "count": 9 }], "count": 1 })",
         "At least 1 of these: Win a battle; Have 9 ships",
         "Mindestens 1 davon: Eine Schlacht gewinnen; 9 Schiffe haben",
         "At least 1 of these: You have won a battle; You have at least 9 ships",
         "Mindestens 1 davon: Du hast eine Schlacht gewonnen; Du hast mindestens 9 Schiffe"},
    };
    for (const Case& c : cases) {
        const Campaign campaign = read(asks(c.json));
        const Map& map = campaign.stations[0].map;
        for (const bool german : {false, true}) {
            const TextContext context{
                .campaign = &campaign, .map = &map, .names = &names, .language = german ? "de" : "en"};
            CHECK(condition_sentence((*package)->texts, map.goals[1].when, context) ==
                  (german ? c.goal_de : c.goal_en));
            Failure lost;
            lost.when = map.goals[1].when;
            lost.hold_turns = same_number(1);
            CHECK(failure_sentence((*package)->texts, lost, context) == (german ? c.fact_de : c.fact_en));
        }
    }
}

TEST_CASE("campaign counts: a map in a save keeps its counts, and a damaged line is refused", "[campaign][counts]") {
    sim::MissionState state;
    state.goals.push_back({});
    state.bases = {14, 3};
    using Count = sim::MapCountKind;
    state.counts.add(Count::battle_won, 0, 1, 14, 2);
    state.counts.add(Count::battle_drawn, 0, 11, 3);
    state.counts.add(Count::ship_lost, 0, -1, -1);
    state.counts.add(Count::hungry_turn, 0, -1, -1, 7);
    const std::vector<std::string> lines = mission_lines(state);
    CHECK(lines == std::vector<std::string>{"goal open 1 0", "start 14", "start 3", "count battle_won 0 1 14 2",
                                            "count battle_drawn 0 11 3 1", "count ship_lost 0 -1 -1 1",
                                            "count hungry_turn 0 -1 -1 7"});
    const auto back = parse_mission(lines);
    REQUIRE(back.has_value());
    CHECK(*back == state);
    // A map that has counted nothing is written as before.
    CHECK(mission_lines(sim::MissionState{}).empty());
    for (const std::string_view bad :
         {"count battle_won 0 1 14", "count battle_won 0 1 14 2 9", "count dance 0 1 14 2", "count battle_won 0 1 x 2",
          "count battle_won 0 1 14 0", "count battle_won 0 1 14 -2", "count battle_won -1 1 14 2",
          "count battle_won 99 1 14 2", "count battle_won 0 1 14 1000000001", "count battle_won 4294967296 1 14 2",
          "count", "start -1", "start", "start 1 2"}) {
        INFO(bad);
        const auto read = parse_mission(std::vector<std::string>{std::string{bad}});
        REQUIRE_FALSE(read.has_value());
        CHECK(contains(read.error(), "map line 1"));
    }
    // Two blanks are no word: the program would write such a run as one it does not read itself.
    CHECK_FALSE(parse_run(std::vector<std::string>{"campaign a.b 1.0.0  ", "seed 7", "level normal", "station a 1"}));
    CHECK(parse_run(std::vector<std::string>{"campaign a.b 1.0.0 ff", "seed 7", "level normal", "station a 1"}));
    // Twice the same, or in another order: nobody has written that.
    std::vector<std::string> twice = lines;
    twice.push_back(lines.back());
    CHECK_FALSE(parse_mission(twice).has_value());
    std::vector<std::string> turned = lines;
    std::swap(turned[3], turned[5]);
    CHECK_FALSE(parse_mission(turned).has_value());
    // The largest table there can be still fits into the section of a save (1 MiB).
    sim::MissionState full;
    for (int winner = 0; winner < 30; ++winner) {
        for (int loser = 0; loser < 30; ++loser) {
            for (int star = 0; star < 20; ++star) {
                full.counts.add(Count::battle_drawn, winner, loser, 60000 + star, sim::kHighestMapCount);
            }
        }
    }
    CHECK(full.counts.rows().size() > sim::kMostMapCounts);
    std::size_t bytes = 0;
    const std::vector<std::string> all = mission_lines(full);
    for (const std::string& line : all) {
        bytes += line.size() + 1;
    }
    CHECK(bytes < 900U * 1024);
    const auto again = parse_mission(all);
    REQUIRE(again.has_value());
    CHECK(*again == full);
}

TEST_CASE("campaign counts: a group of which some must hold, with what the start decides", "[campaign][counts]") {
    // The race is asked for at the start: whoever has race 5 needs one thing less.
    const auto file = [](std::string_view count) {
        return with(with(small_campaign(), "\"player\": { \"race\": 3, \"banner\": 2 }",
                         "\"player\": { \"race\": [3, 5], \"banner\": 2 }"),
                    kRich,
                    R"({ "some": [{ "is": "chosen", "option": "race", "one_of": [5] }, )"
                    R"({ "is": "battle_won", "who": "player" }, { "is": "self_fed", "who": "player" }], "count": )" +
                        std::string{count} + " }");
    };
    const auto when = [&](std::string_view count, int race) {
        const Campaign open = read(file(count));
        Choices choices = first_choices(open);
        choices.set(StartOption::race, race);
        const Campaign c = settled(open, choices, Level::normal);
        return c.stations[0].map.goals.size() > 1 ? c.stations[0].map.goals[1].when : Condition{.asks = Asks::never};
    };
    const Condition with_it = when("2", 5), without = when("2", 3);
    CHECK(with_it.kind == Kind::some);
    CHECK(with_it.parts.size() == 2);
    CHECK(with_it.amount.at(Level::normal) == 1);
    CHECK(without.amount.at(Level::normal) == 2);
    CHECK(when("1", 5).asks == Asks::always);
    CHECK(when("3", 5).amount.at(Level::normal) == 2);
    CHECK(when("3", 3).asks == Asks::never);
}

TEST_CASE("campaign counts: the sample opens without a warning and asks for what the map counts",
          "[campaign][counts]") {
    const auto files =
        read_folder(std::filesystem::path{OPENMOO2_SOURCE_DIR} / "docs" / "design" / "campaign-format" / "the-count");
    REQUIRE(files);
    const auto package = open_package(*files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    INFO(sentences_of((*package)->warnings));
    CHECK((*package)->warnings.empty());
    const Campaign& c = (*package)->campaign;
    const sim::Mission harvest = make_mission(c, c.station("harvest")->map, Level::hard);
    CHECK(harvest.bases.size() == 1);
    CHECK(harvest.goals[0].when.amount == 170);
    const sim::Mission border = make_mission(c, c.station("border")->map, Level::easy);
    CHECK(border.goals[0].when.kind == Kind::some);
    CHECK(border.goals[0].when.parts.size() == 5);
    CHECK(border.failures[1].when.amount == 12);
}
