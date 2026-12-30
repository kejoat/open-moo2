// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What research may do in a campaign (#2502), as an author writes it: the block "research" of the campaign and of a
// map, "knows" and "lacks" of an empire, the effects "allow" and "forbid", every mistake with its sentence.
#include "openmoo2/campaign/research.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "campaign_support.hpp"
#include "openmoo2/campaign/texts.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using test::small_campaign;
using test::with;

namespace {

bool has(std::string_view text, std::string_view part) {
    return text.find(part) != std::string_view::npos;
}
std::string of_map(const std::string& members) {
    return with(small_campaign(), "\"places\": [", members + ",\n\"places\": [");
}
std::string of_campaign(const std::string& json, const std::string& members) {
    return with(json, "\"nodes\": [", members + ",\n\"nodes\": [");
}
std::string of_rival(const std::string& members) {
    return with(small_campaign(), "\"id\": \"rival\", ", "\"id\": \"rival\", " + members + ", ");
}
std::string event(const std::string& effect) {
    return with(small_campaign(), R"({ "do": "message", "from": "rival", "text": "hello" })", effect);
}
Campaign read(const std::string& json) {
    ReadResult r = read_campaign(json);
    INFO(sentences_of(r.problems));
    REQUIRE(r.campaign);
    return std::move(*r.campaign);
}

}  // namespace

TEST_CASE("campaign research: a map says it for itself, else the campaign does, each word alone (#2502)",
          "[campaign][research]") {
    const std::string map =
        of_map(R"("research": { "max_cost": { "easy": 2000, "normal": 1000, "hard": 500 }, "locked": [] })");
    const Campaign c =
        read(of_campaign(map, R"("research": { "endless": false, "max_cost": 50, "locked": [40, 12] })"));
    const Map& first = c.station("first")->map;
    const ResearchLimits here = research_on(c, first);
    REQUIRE((here.endless && here.max_cost && here.locked));
    CHECK_FALSE(*here.endless);  // of the campaign
    CHECK(here.max_cost->at(Level::easy) == 2000);
    CHECK(here.max_cost->at(Level::hard) == 500);
    CHECK(here.locked->empty());  // the map says: none
    CHECK_FALSE(locked_by_name(here, 40));
    const ResearchLimits elsewhere = research_on(c, {});
    CHECK(elsewhere.max_cost->at(Level::hard) == 50);
    CHECK(*elsewhere.locked == std::vector<int>{40, 12});
    CHECK(locked_by_name(elsewhere, 12));
    const ResearchLimits nothing = research_on(read(small_campaign()), {});
    CHECK_FALSE((nothing.endless || nothing.max_cost || nothing.locked));
}

TEST_CASE("campaign research: what empires know and lack, and what events allow and forbid (#2502)",
          "[campaign][research]") {
    const Campaign known = read(of_rival(R"("knows": [40, 41], "lacks": [9])"));
    const Empire& rival = known.station("first")->map.empires[0];
    CHECK(rival.knows == std::vector<int>{40, 41});
    CHECK(rival.lacks == std::vector<int>{9});

    const Campaign c = read(event(R"({ "do": "forbid", "kind": "technology", "number": [40, 41], "who": "rival" },
{ "do": "allow", "kind": "technology", "number": 12 })"));
    const Map& map = c.station("first")->map;
    const auto mission = make_mission(c, map, Level::normal);
    REQUIRE(mission.triggers.size() == 1);
    const std::vector<sim::CampaignOrder>& then = mission.triggers[0].then;
    REQUIRE(then.size() == 3);  // an order for each technology
    CHECK(std::ranges::all_of(then, [](const auto& o) { return o.kind == sim::CampaignOrderKind::lock_technology; }));
    CHECK((then[0].number == 40 && then[0].hold && then[0].who == 1));
    CHECK((then[1].number == 41 && then[1].hold && then[1].who == 1));
    CHECK((then[2].number == 12 && !then[2].hold && then[2].who == -1));  // for everybody
}

TEST_CASE("campaign research: every mistake is a sentence with its line (#2502)", "[campaign][research]") {
    struct Case {
        std::string json;
        std::string_view en, de;
    };
    for (const Case& c : std::vector<Case>{
             {of_map(R"("research": true)"), "\"research\" must stand in brackets", "muss in Klammern"},
             {of_map(R"("research": { "endles": false })"), "do you mean \"endless\"", "meinst du \"endless\""},
             {of_map(R"("research": { "endless": 0 })"), "must be true or false", "muss true oder false sein"},
             {of_map(R"("research": { "max_cost": -1 })"), "from 0 to 1000000000", "von 0 bis 1000000000"},
             {of_map(R"("research": { "locked": 40 })"), "must be a list [ ]", "muss eine Liste [ ] sein"},
             {of_map(R"("research": { "locked": [0] })"), "from 1 to 211", "von 1 bis 211"},
             {of_map(R"("research": { "locked": [212] })"), "from 1 to 211", "von 1 bis 211"},
             {of_map(R"("research": { "locked": [40, 40] })"), "the technology 40 stands in \"locked\" twice",
              "die Technologie 40 steht zweimal in \"locked\""},
             {of_map(R"("research": { "locked": [32] })"), "every race has the technology 32 from the beginning",
              "die Technologie 32 hat jedes Volk von Anfang an"},
             {of_campaign(small_campaign(), R"("research": { "locked": ["laser"] })"), "without quotation marks",
              "ohne Anführungszeichen"},
             {of_rival(R"("knows": [40], "lacks": [40])"), "stands in \"knows\" and in \"lacks\"",
              "steht in \"knows\" und in \"lacks\""},
             {of_rival(R"("lacks": [42])"), "changes the government, so nobody can lose it", "ändert die Regierung"},
             {event(R"({ "do": "allow", "number": 40 })"), "needs \"kind\"", "braucht \"kind\""},
             {event(R"({ "do": "allow", "kind": "technology" })"), "\"number\" is missing", "\"number\" fehlt"},
             {event(R"({ "do": "allow", "kind": "technology", "number": [] })"), "There are 0 of them (number)",
              "Es sind 0 davon (number)"},
             {event(R"({ "do": "forbid", "kind": "magic", "number": 40 })"), "one of technology", "technology"},
             {event(R"({ "do": "forbid", "kind": "building", "number": 4 })"),
              "cannot play that yet: \"forbid\" of a building", "\"forbid\" mit \"building\""},
             {event(R"({ "do": "forbid", "kind": "technology", "number": 40, "who": "nobody" })"),
              "no empire \"nobody\"", "kein Reich \"nobody\""},
             {event(R"({ "do": "forbid", "kind": "technology", "number": 40, "turns": 4 })"), "does not know \"turns\"",
              "kennt \"turns\" nicht"},
         }) {
        const ReadResult r = read_campaign(c.json);
        INFO(sentences_of(r.problems) << "\n" << sentences_of(r.problems, true));
        CHECK_FALSE(r.campaign);
        REQUIRE_FALSE(r.problems.empty());
        CHECK(std::ranges::any_of(r.problems, [&](const Problem& p) { return has(p.text, c.en); }));
        CHECK(std::ranges::any_of(r.problems, [&](const Problem& p) { return has(p.text_de, c.de); }));
        CHECK(std::ranges::count(r.problems, false, &Problem::warning) == 1);
        CHECK(r.problems[0].line > 0);
    }
    // More orders at once than a turn carries out.
    std::string many;
    for (int n = 0; n < 17; ++n) {
        many += std::string{many.empty() ? "" : ",\n"} + R"({ "do": "forbid", "kind": "technology", "number": [)";
        for (int t = 1; t <= 16; ++t) {
            many += (t == 1 ? "" : ", ") + std::to_string(t + 40);
        }
        many += "] }";
    }
    CHECK(has(sentences_of(read_campaign(event(many)).problems), "272 things at once, at most 256"));
}

TEST_CASE("campaign research: a goal that waits for a locked technology is told (#2502)", "[campaign][research]") {
    const std::string goal = with(small_campaign(), "\"is\": \"owns_systems\", \"who\": \"player\", \"count\": 3 }",
                                  "\"is\": \"technology\", \"who\": \"player\", \"number\": 40 }");
    const std::string locked = with(goal, "\"places\": [", "\"research\": { \"locked\": [40] },\n\"places\": [");
    const auto told = [](const std::string& json) {
        const ReadResult r = read_campaign(json);
        INFO(sentences_of(r.problems));
        REQUIRE(r.campaign);
        return std::ranges::any_of(r.problems, [](const Problem& p) {
            return p.warning && has(p.text, "the goal hold waits for the technology 40, which is locked here") &&
                   has(p.text_de, "wartet auf die Technologie 40, die hier gesperrt ist");
        });
    };
    CHECK_FALSE(told(goal));
    CHECK(told(locked));
    const std::string frees = R"({ "do": "allow", "kind": "technology", "number": [39, 40] })";
    CHECK_FALSE(told(with(locked, R"({ "do": "message", "from": "rival", "text": "hello" })", frees)));
    CHECK_FALSE(told(with(locked, "\"id\": \"player\", ", "\"id\": \"player\", \"knows\": [40], ")));
}
