// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Talks with answers, dates and playing on as an author writes them (#2101): what is read, each mistake with its line
// in both languages, a file that wants to go round for ever, the lines of a save, and the points of who plays on.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/campaign/src/checks.hpp"
#include "campaign_support.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/campaign/start.hpp"
#include "openmoo2/campaign/texts.hpp"

using namespace openmoo2;
using namespace openmoo2::campaign;
using openmoo2::test::small_campaign;
using openmoo2::test::with;

namespace {

constexpr std::string_view kMessage = R"({ "do": "message", "from": "rival", "text": "hello" })";

// The small campaign with a talk of two scenes on its map, one before its briefing, and one in a sequence behind it.
std::string talks() {
    std::string json = with(small_campaign(), "\"nodes\": [", R"("scenes": [
{ "id": "first_word", "talk": [{ "text": "word" }] },
{ "id": "offer", "room": { "scene": "audience", "race": 5 }, "talk": [{ "by": "rival", "text": "offer.one" }],
"answers": [
{ "id": "why", "text": "offer.why", "reply": [{ "by": "rival", "text": "offer.because" }], "again": true },
{ "id": "price", "text": "offer.price", "needs": { "is": "treasury", "who": "player", "at_least": 200 }, "needs_text": "offer.poor", "to": "price" },
{ "id": "no", "text": "offer.no", "then": [{ "do": "create_ships", "who": "rival", "place": "gate", "design": "raider", "group": "angry" }] }] },
{ "id": "price", "talk": [{ "by": "rival", "text": "price.one" }], "answers": [
{ "id": "pay", "text": "price.pay", "then": [{ "do": "give_money", "who": "player", "amount": -200 }, { "do": "end_map", "outcome": "bought" }] },
{ "id": "leave", "text": "price.leave" }] },
{ "id": "plain", "talk": [{ "text": "plain.one" }], "answers": [
{ "id": "yes", "text": "plain.yes", "then": [{ "do": "add", "variable": "trust", "value": 3 }] },
{ "id": "maybe", "text": "plain.maybe", "needs": { "is": "flag", "variable": "met" }, "needs_text": "plain.not_met", "again": true }] }],
"nodes": [
{ "id": "tale", "kind": "sequence", "title": "tale.title", "steps": [{ "show": "scene", "scene": "plain" }], "links": [{ "to": "good" }] },)");
    json = with(std::move(json), "\"goals\": [", R"("date": 41237, "briefing": { "scene": "first_word" },
"designs": [{ "id": "raider", "hull": 0 }],
"goals": [)");
    json = with(std::move(json), kMessage, R"({ "do": "scene", "scene": "offer" })");
    json = with(std::move(json), "\"triggers\": [", R"("triggers": [
{ "id": "later", "when": { "all": [{ "is": "after", "event": "hello", "turns": 2 }, { "is": "after", "goal": "rich", "turns": 0 }, { "is": "after", "scene": "offer", "turns": { "easy": 5, "normal": 4, "hard": 3 } }] }, "then": [] },
{ "id": "talked", "when": { "any": [{ "is": "asked_for", "who": "player", "whom": "rival" }, { "is": "turn_reached", "turn": 9 }] }, "then": [] },)");
    json = with(std::move(json), R"({ "on": "lost", "to": "bad" })",
                R"({ "on": "bought", "to": "tale" }, { "on": "lost", "to": "bad" })");
    return json;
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
    const std::string json = with(talks(), from, to);
    const ReadResult r = read_campaign(json);
    const auto found = std::ranges::find_if(
        r.problems, [&](const Problem& p) { return p.sentence(false).find(en) != std::string::npos; });
    INFO("looked for: " << en << "\n" << sentences_of(r.problems) << "\n" << sentences_of(r.problems, true));
    REQUIRE(found != r.problems.end());
    CHECK(found->warning == warning);
    CHECK(found->sentence(true).find(de) != std::string::npos);
    CHECK(r.campaign.has_value() == warning);
    const std::size_t place = json.find(at.empty() ? to : at);
    REQUIRE(place != std::string::npos);
    CHECK(found->line == 1 + static_cast<std::uint32_t>(
                                 std::count(json.begin(), json.begin() + static_cast<std::ptrdiff_t>(place), '\n')));
}

}  // namespace

TEST_CASE("campaign talks: answers, dates and the new conditions come as the author wrote them", "[campaign]") {
    const Campaign c = read(talks());
    REQUIRE(c.scenes.size() == 4);
    const Scene& offer = c.scenes[1];
    REQUIRE(offer.answers.size() == 3);
    CHECK(offer.answers[0].again);
    CHECK(offer.answers[0].reply.at(0).text == "offer.because");
    CHECK(offer.answers[1].to == "price");
    CHECK(offer.answers[1].needs_text == "offer.poor");
    const Station& first = *c.station("first");
    CHECK(first.map.date == 41237);
    CHECK(first.map.first_scene == "first_word");
    // The map shows all three, the one an answer leads to among them.
    CHECK(scenes_of(c, first) == std::vector<std::size_t>{0, 1, 2});
    CHECK(scenes_of(c, *c.station("tale")) == std::vector<std::size_t>{3});
    CHECK(ship_groups(first.map) == std::vector<std::string>{"angry"});  // made by an answer

    const sim::Mission mission = make_mission(c, first.map, Level::hard);
    CHECK(mission.first_scene == 0);
    CHECK(mission.turns_kept);
    CHECK(mission.asks_kept);
    REQUIRE(mission.talks.size() == 4);
    CHECK(mission.talks[0].answers.empty());
    CHECK(mission.talks[1].speakers == std::vector<int>{1});
    REQUIRE(mission.talks[1].answers.size() == 3);
    CHECK(mission.talks[1].answers[1].to == 2);
    CHECK(mission.talks[1].answers[1].needs.at(0).amount == 200);
    CHECK(mission.talks[1].answers[2].then.at(0).index == 0);
    CHECK(mission.talks[3].answers.empty());  // of a sequence: no map asks it
    const sim::MissionCondition& later = mission.triggers.at(0).when;
    CHECK(later.parts.at(0).kind == sim::ConditionKind::since_event);
    CHECK(later.parts.at(0).index == 2);
    CHECK(later.parts.at(1).index == 1);
    CHECK(later.parts.at(2).index == 1);
    CHECK(later.parts.at(2).amount == 3);

    // Without any of it the map is as it was: nothing more is kept, nothing more is saved.
    const Campaign plain = read(small_campaign());
    const sim::Mission before = make_mission(plain, plain.station("first")->map, Level::normal);
    CHECK(before.talks.empty());
    CHECK_FALSE((before.turns_kept || before.asks_kept));
    CHECK(before.first_scene == -1);
    CHECK(plain.station("first")->map.date == kUsualDate);
}

TEST_CASE("campaign talks: each mistake is a sentence with its line, in both languages", "[campaign][authors]") {
    // A talk only goes on.
    says(R"({ "id": "leave", "text": "price.leave" })", R"({ "id": "leave", "text": "price.leave", "to": "offer" })",
         "leads to \"offer\", which does not stand behind it", "führt zu \"offer\", und die steht nicht dahinter");
    says(R"({ "id": "leave", "text": "price.leave" })", R"({ "id": "leave", "text": "price.leave", "to": "price" })",
         "leads to \"price\", which does not", "führt zu \"price\"");
    says(R"({ "id": "leave", "text": "price.leave" })",
         R"({ "id": "leave", "text": "price.leave", "then": [{ "do": "scene", "scene": "offer" }] })",
         "leads to \"offer\", which does not", "führt zu \"offer\"");
    says(R"("to": "price")", R"("to": "prize")", "There is no scene \"prize\"", "Es gibt keine Szene \"prize\"");
    says(R"("again": true },)", R"("again": true, "to": "price" },)", "\"again\" and \"to\" exclude each other",
         "\"again\" und \"to\" schließen sich aus");
    // One answer can always be given and ends it.
    says(R"({ "id": "yes", "text": "plain.yes", "then")",
         R"({ "id": "yes", "text": "plain.yes", "again": true, "then")",
         "question in the scene \"plain\" may have no end", "Frage in der Szene \"plain\" hat vielleicht kein Ende",
         false, R"({ "id": "plain")");
    says(R"("id": "maybe")", R"("id": "yes")", "two of the answer yes", "die Antwort yes gibt es zweimal", false,
         R"("id": "yes", "text": "plain.maybe")");
    // What an answer asks for and does.
    says(R"("needs": { "is": "treasury", "who": "player", "at_least": 200 })",
         R"("needs": { "is": "owns_star", "who": "player", "place": "door" })", "There is no place \"door\"",
         "\"door\"");
    says(R"("amount": -200 })", R"("amount": -200 }, { "do": "end_goal", "goal": "poor", "state": "failed" })",
         "goal \"poor\"", "\"poor\"");
    says(R"("needs_text": "offer.poor", )", "", "why this answer is closed", "warum diese Antwort verschlossen ist",
         true, "\"offer.price\"");
    says(R"("text": "offer.no", )", R"("text": "offer.no", "needs_text": "offer.poor", )", "this one has no \"needs\"",
         "diese hat kein \"needs\"");
    says(R"("text": "offer.no", )", "", "an answer needs \"text\"", "eine Antwort braucht \"text\"", false,
         "\"id\": \"no\"");
    says(R"("text": "offer.no", )", R"("text": "offer.no", "tone": 3, )", "an answer does not know \"tone\"",
         "eine Antwort kennt \"tone\" nicht");
    says(R"("by": "rival", "text": "offer.because")", R"("by": "stranger", "text": "offer.because")",
         "the empire \"stranger\" speaks", "das Reich \"stranger\"");
    // Between two maps.
    says(R"("needs": { "is": "flag", "variable": "met" }, "needs_text": "plain.not_met")",
         R"("needs": { "is": "turn_reached", "turn": 3 }, "needs_text": "plain.not_met")",
         "\"plain\" is shown between two maps, and an answer in it needs a map",
         "\"plain\" wird zwischen zwei Karten gezeigt");
    says(R"({ "do": "add", "variable": "trust", "value": 3 })", R"({ "do": "end_map", "outcome": "won" })",
         "an answer in it needs a map", "eine Antwort darin braucht eine Karte");
    // The new conditions.
    says(R"("event": "hello", "turns": 2)", R"("event": "hullo", "turns": 2)", "no event \"hullo\" on this map",
         "kein Ereignis \"hullo\"");
    says(R"("event": "hello", "turns": 2)", R"("turns": 2)", "one of them", "eines davon");
    says(R"("event": "hello", "turns": 2)", R"("event": "hello", "goal": "rich", "turns": 2)", "one of them",
         "eines davon");
    says(R"("event": "hello", "turns": 2)", R"("event": "hello")", "needs \"turns\"", "braucht \"turns\"");
    says(R"("scene": "offer", "turns")", R"("scene": "offers", "turns")", "There is no scene \"offers\"",
         "keine Szene \"offers\"");
    says(R"("who": "player", "whom": "rival" }, { "is": "turn_reached")",
         R"("who": "third", "whom": "rival" }, { "is": "turn_reached")", "the player's own empire",
         "das Reich des Spielers");
    says(R"(, { "is": "turn_reached", "turn": 9 }])", "]", "Only a player who talks to that empire",
         "Das sieht nur, wer mit diesem Reich spricht", true, "\"id\": \"talked\"");
    says(R"("scene": "offer", "turns")", R"("scene": "plain", "turns")", "never shows the scene \"plain\"",
         "zeigt die Szene \"plain\" nie", true);
    // The head of a map.
    says(R"("date": 41237)", R"("date": 4123)", "4123 does not fit here (date)", "4123 passt hier nicht (date)");
    says(R"("scene": "first_word" })", R"("scene": "last_word" })", "There is no scene \"last_word\"",
         "keine Szene \"last_word\"");
    says(R"("briefing": { "scene": "first_word" })", R"("briefing": { })", "\"pages\" is missing", "\"pages\" fehlt");
}

TEST_CASE("campaign talks: parts that wait for each other are told, but not where another way leads out (#2321)",
          "[campaign][authors]") {
    // `events` and what the goal "rich" waits for; the result: how many are said to wait in a circle.
    const auto circles = [](const std::string& events, const std::string& rich, bool script = false) {
        std::string json = with(small_campaign(), "\"triggers\": [", "\"triggers\": [" + events + ", ");
        json = with(std::move(json), R"({ "is": "treasury", "who": "player", "at_least": 500 })", rich);
        if (script) {
            json = with(std::move(json), "\"nodes\": [", "\"script\": \"script/main.lua\", \"nodes\": [");
        }
        const ReadResult r = read_campaign(json);
        INFO(sentences_of(r.problems));
        CHECK(r.campaign.has_value());
        return std::ranges::count_if(r.problems, [](const Problem& p) {
            return p.warning && p.sentence(false).find("in a circle") != std::string::npos;
        });
    };
    const auto event = [](const std::string& id, const std::string& when, const std::string& then = "") {
        return R"({ "id": ")" + id + R"(", "when": )" + when + R"(, "then": [)" + then + "] }";
    };
    const auto after = [](const std::string& kind, const std::string& id) {
        return R"({ "is": "after", ")" + kind + R"(": ")" + id + R"(", "turns": 2 })";
    };
    const std::string money = R"({ "is": "treasury", "who": "player", "at_least": 500 })";
    const std::string turn = R"({ "is": "turn_reached", "turn": 5 })";
    CHECK(circles(event("a", after("event", "hello")), money) == 0);
    CHECK(circles(event("a", after("event", "a")), money) == 1);
    CHECK(circles(event("a", after("goal", "rich")), after("event", "a")) == 2);
    CHECK(circles(event("a", after("goal", "rich")), R"({ "is": "goal", "goal": "rich" })") == 1);
    // Three in a ring; "d" only waits for one of them.
    const std::string ring = event("b", after("event", "c")) + ", " + event("c", after("event", "a")) + ", " +
                             event("d", after("event", "a"));
    const auto first = [&](const std::string& when) { return circles(event("a", when) + ", " + ring, money); };
    const std::string b = after("event", "b");
    CHECK(first(b) == 3);
    CHECK(first(R"({ "all": [)" + b + ", " + turn + "] }") == 3);
    CHECK(first(R"({ "any": [)" + b + ", " + turn + "] }") == 0);
    CHECK(first(R"({ "not": )" + b + " }") == 0);
    CHECK(first(R"({ "some": [)" + b + ", " + turn + R"(], "count": 1 })") == 0);
    CHECK(first(R"({ "some": [)" + b + ", " + turn + R"(], "count": 2 })") == 3);
    // An event or a script can end the goal in another way.
    const std::string ends = event("e", turn, R"({ "do": "end_goal", "goal": "rich", "state": "reached" })");
    CHECK(circles(event("a", after("goal", "rich")) + ", " + ends, after("event", "a")) == 0);
    CHECK(circles(event("a", after("goal", "rich")), after("event", "a"), true) == 0);
}

TEST_CASE("campaign talks: what waits some turns for the only required goal is told (#2436)", "[campaign][authors]") {
    // One more event with this condition, and how many are said to come after the victory.
    const auto late = [](const std::string& when, const std::string& goals = "") {
        std::string json = with(small_campaign(), "\"triggers\": [",
                                R"("triggers": [{ "id": "late", "when": )" + when + R"(, "then": [] }, )");
        if (!goals.empty()) {
            json = with(std::move(json), "\"goals\": [", "\"goals\": [" + goals + ", ");
        }
        const ReadResult r = read_campaign(json);
        INFO(sentences_of(r.problems));
        CHECK(r.campaign.has_value());
        return std::ranges::count_if(r.problems, [](const Problem& p) {
            return p.warning && p.sentence(false).find("plays on after the victory") != std::string::npos &&
                   p.sentence(true).find("nach dem Sieg weiterspielt") != std::string::npos;
        });
    };
    const auto after = [](const std::string& turns) {
        return R"({ "is": "after", "goal": "hold", "turns": )" + turns + " }";
    };
    const std::string turn = R"({ "is": "turn_reached", "turn": 5 })", three = after("3");
    CHECK(late(three) == 1);
    CHECK(late(after(R"({ "easy": 0, "normal": 0, "hard": 2 })")) == 1);
    CHECK(late(after("0")) == 0);
    CHECK(late(turn) == 0);
    CHECK(late(R"({ "all": [)" + three + ", " + turn + "] }") == 1);
    CHECK(late(R"({ "any": [)" + three + ", " + turn + "] }") == 0);
    CHECK(late(R"({ "not": )" + three + " }") == 0);
    CHECK(late(R"({ "some": [)" + three + ", " + turn + R"(], "count": 1 })") == 0);
    CHECK(late(R"({ "some": [)" + three + ", " + turn + R"(], "count": 2 })") == 1);
    // With a second required goal the map goes on; one that is not required changes nothing.
    const auto second = [&](const char* need) {
        return R"({ "id": "more", "need": ")" + std::string{need} + R"(", "text": "hello", "when": )" + turn + " }";
    };
    CHECK(late(three, second("required")) == 0);
    CHECK(late(three, second("optional")) == 1);
}

TEST_CASE("campaign talks: at most six answers with 40 lines of reply each", "[campaign][authors]") {
    const auto many = [](std::size_t answers, std::size_t lines) {
        std::string list, reply;
        for (std::size_t i = 0; i < lines; ++i) {
            reply += std::string{i == 0 ? "" : ", "} + R"({ "text": "plain.one" })";
        }
        for (std::size_t i = 0; i < answers; ++i) {
            list += R"({ "id": "a)" + std::to_string(i) + R"(", "text": "plain.yes", "reply": [)" + reply + "] }, ";
        }
        return with(talks(), R"({ "id": "yes", "text")", list + R"({ "id": "yes", "text")");
    };
    CHECK(read_campaign(many(4, 40)).campaign.has_value());
    CHECK_FALSE(read_campaign(many(5, 1)).campaign.has_value());
    CHECK_FALSE(read_campaign(many(4, 41)).campaign.has_value());
}

TEST_CASE("campaign talks: the answers of one map have at most 2000 effects together", "[campaign][authors]") {
    // A chain of scenes with six answers of 64 effects each; every map that shows the first one holds them all.
    const auto chain = [](std::size_t length) {
        std::string effects, scenes;
        for (std::size_t i = 0; i < 64; ++i) {
            effects += std::string{i == 0 ? "" : ","} + R"({"do":"add","variable":"trust","value":1})";
        }
        for (std::size_t n = 0; n < length; ++n) {
            scenes += R"(, { "id": "s)" + std::to_string(n) + R"(", "talk": [{ "text": "plain.one" }], "answers": [)";
            for (std::size_t a = 0; a < 6; ++a) {
                scenes += std::string{a == 0 ? "" : ","} + R"({"id":"a)" + std::to_string(a) +
                          R"(","text":"plain.yes","then":[)" + effects + "]" +
                          (a == 0 && n + 1 < length ? R"(,"to":"s)" + std::to_string(n + 1) + "\"" : std::string{}) +
                          "}";
            }
            scenes += "] }";
        }
        std::string json = with(talks(), "\"again\": true }] }],", "\"again\": true }] }" + scenes + "],");
        return with(std::move(json), R"({ "do": "scene", "scene": "offer" })",
                    R"({ "do": "scene", "scene": "offer" }, { "do": "scene", "scene": "s0" })");
    };
    CHECK(read(chain(5)).station("first")->map.answer_effects.size() <= kMaxAnswerEffects);
    const ReadResult r = read_campaign(chain(6));
    CHECK_FALSE(r.campaign.has_value());
    const std::string told = sentences_of(r.problems);
    INFO(told);
    CHECK(told.find("more than 2000 effects") != std::string::npos);
    CHECK(sentences_of(r.problems, true).find("mehr als 2000 Wirkungen") != std::string::npos);
}

TEST_CASE("campaign talks: every word is looked for, and {date} only where there is one", "[campaign]") {
    PackageFiles files = test::small_files(with(talks(), "[\"en\", \"de\"]", "[\"en\"]"));
    auto package = open_package(files);
    REQUIRE_FALSE(package);
    const std::string missing = sentences_of(package.error());
    INFO(missing);
    std::string more;
    for (const std::string key :
         {"word", "offer.one", "offer.why", "offer.because", "offer.price", "offer.poor", "offer.no", "price.one",
          "price.pay", "price.leave", "plain.one", "plain.yes", "plain.maybe", "plain.not_met", "tale.title"}) {
        CHECK(missing.find("\"" + key + "\"") != std::string::npos);
        more += "\"" + key + "\": \"It is {date}.\", ";
    }
    files.files[1].second =
        with(files.files[1].second, "{ \"title\": \"Small\"", "{ " + more + "\"title\": \"{date}\"");
    package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    // Only the title of the campaign stands where no map is.
    const std::string told = sentences_of((*package)->warnings);
    INFO(told);
    CHECK((*package)->warnings.size() == 1);
    CHECK(told.find("{date}") != std::string::npos);

    TextContext context;
    CHECK(fill_placeholders("{date}", context) == "{date}");
    context.now = 41240;
    context.date_separator = ',';
    CHECK(fill_placeholders("{date}", context) == "4124,0");
    CHECK(stardate_text(3, '.') == "3500.3");
    // The sentences of the game write the date the player sees.
    const Campaign& c = (*package)->campaign;
    context.campaign = &c;
    context.map = &c.station("first")->map;
    CHECK(condition_sentence((*package)->texts, {.kind = sim::ConditionKind::turn_reached, .amount = same_number(9)},
                             context) == "Last until stardate 4124,6");
}

TEST_CASE("campaign talks: a talk on its way, the turns of things and playing on come back out of a save",
          "[campaign]") {
    const Campaign c = read(talks());
    const sim::Mission mission = make_mission(c, c.station("first")->map, Level::normal);
    sim::MissionState state = sim::start_mission(mission, {0, 5});
    state.scenes = {{.scene = 1, .turn = 3, .used = 5, .reply = 2},
                    {.scene = 0, .turn = 0, .before = true},
                    {.scene = 2, .turn = 4}};
    state.goal_turns = {-1, 7};
    state.scene_turns = {0, 3};
    state.asked = 6;
    state.goals[0].state = sim::GoalState::reached;
    state.play_on = sim::PlayOn::chosen;
    state.won_turn = 8;
    REQUIRE(sim::fits_mission(mission, state));
    std::vector<std::string> lines = mission_lines(state);
    CHECK(std::ranges::count(lines, "scene 2 4") == 1);  // one that only waits looks as before
    CHECK(std::ranges::count(lines, "talk 1 3 5 2 0") == 1);
    lines.push_back(date_line(41237));
    const auto back = parse_mission(lines);
    REQUIRE(back);
    CHECK(*back == state);
    CHECK(parse_date(lines) == 41237);
    CHECK(parse_date(std::vector<std::string>{"date 5", "date x", "goal open 1 0"}) == kUsualDate);
    for (const char* const line :
         {"talk 1 3 5 2",     "talk 200 3 0 -1 0", "talk 1 -3 0 -1 0", "talk 1 3 64 -1 0",  "talk 1 3 -1 -1 0",
          "talk 1 3 0 6 0",   "talk 1 3 0 -2 0",   "talk 1 3 0 -1 2",  "reached 12 3",      "reached -1 3",
          "reached 1 -3",     "reached 1",         "shown 200 1",      "asked 0",           "asked -3",
          "asked 4294967296", "play_on none 0",    "play_on maybe 3",  "play_on chosen -1", "play_on chosen"}) {
        INFO(line);
        CHECK_FALSE(parse_mission(std::vector<std::string>{line}));
    }
    for (const std::vector<std::string>& twice :
         std::vector<std::vector<std::string>>{{"talk 1 3 0 -1 1", "scene 1 3"},
                                               {"reached 1 3", "reached 1 4"},
                                               {"asked 2", "asked 2"},
                                               {"play_on chosen 3", "play_on chosen 3"}}) {
        CHECK_FALSE(parse_mission(twice));
    }
}

TEST_CASE("campaign talks: what the briefing was told with has lines of its own and counts for its map only (#2365)",
          "[campaign]") {
    const Campaign c = read(talks());
    const sim::Mission mission = make_mission(c, c.station("first")->map, Level::normal);
    sim::MissionState state = sim::start_mission(mission, {1, 5});
    Run run{.station = "first", .attempts = 2, .results = {{.station = "before"}}};
    CHECK(briefing_lines(run, state).empty());
    const std::vector<std::string> map = mission_lines(state);
    state.briefed = {0, 5};
    CHECK(mission_lines(state) == map);  // a program from before this reads them, and refuses what it does not know
    const std::vector<std::string> lines = briefing_lines(run, state);
    CHECK(lines == std::vector<std::string>{"map first 2 1", "value 0", "value 5"});
    CHECK(parse_briefing(lines, run) == state.briefed);
    // Of another map, of another try, of the same station behind another map: such a program has kept them.
    for (const auto& change : std::vector<void (*)(Run&)>{
             [](Run& r) { r.station = "second"; }, [](Run& r) { r.attempts = 3; }, [](Run& r) { r.results.clear(); }}) {
        Run other = run;
        change(other);
        CHECK(parse_briefing(lines, other).empty());
    }
    CHECK(parse_briefing({}, run).empty());
    for (const char* const line : {"value", "value x", "value 1 2", "map first 2 1", ""}) {
        INFO(line);
        std::vector<std::string> wrong = lines;
        wrong.emplace_back(line);
        CHECK(parse_briefing(wrong, run).empty());
    }
    std::vector<std::string> many = lines;
    many.resize(1000, "value 1");
    CHECK(parse_briefing(many, run).empty());
}

TEST_CASE("campaign map: who was hired and the messages of the start have lines of their own (#2702, #2703)",
          "[campaign]") {
    Run run{.station = "first", .attempts = 2};
    sim::MissionState state;
    state.briefed = {3};
    std::vector<std::uint32_t> players;
    std::vector<sim::MissionNews> news;
    CHECK(more_lines(run, players, nullptr).empty());
    CHECK_FALSE(parse_more({}, run).opening.has_value());
    CHECK(parse_more(more_lines(run, players, &news), run).opening == news);  // there were none
    news = {{.who = 1, .text = "first.title"},
            {.text = "hello", .script = true},
            {.kind = sim::MissionNews::Kind::script_stopped},
            {.who = 0, .text = "hello"}};
    players.resize(static_cast<std::size_t>(sim::kHiredMarks) + 3);
    players[static_cast<std::size_t>(sim::kHiredMarks)] = 1U << 30U;
    players[static_cast<std::size_t>(sim::kHiredMarks) + 2] = 2;
    const auto lines = more_lines(run, players, &news);
    REQUIRE(lines.size() == 8);
    CHECK(lines[1] == "hired 0 1073741824");
    const MapMore back = parse_more(lines, run);
    CHECK(back.opening == news);
    CHECK(back.hired == std::array<std::uint32_t, 3>{1U << 30U, 0, 2});
    CHECK(parse_more(more_lines(run, players, nullptr), run).hired == back.hired);  // later than the first turn
    // The program before this one refuses a map with a line it does not know, and forgets all values of a briefing.
    CHECK(mark_lines({.ships = {}, .players = players}).empty());
    CHECK(briefing_lines(run, state) == std::vector<std::string>{"map first 2 0", "value 3"});
    // Of another attempt, or damaged: nothing of it counts.
    Run other = run;
    ++other.attempts;
    CHECK_FALSE(parse_more(lines, other).opening.has_value());
    for (const char* const line : {"message", "message -2 hello", "script 0 two words", "opening", "hired 0 1", "x"}) {
        INFO(line);
        auto wrong = lines;
        wrong.back() = line;
        CHECK_FALSE(parse_more(wrong, run).opening.has_value());
        CHECK(parse_more(wrong, run).hired == MapMore{}.hired);
    }
    for (const char* const line : {"hired 3 1", "hired 0 0", "hired -1 1", "hired 0 4294967296", "stopped"}) {
        INFO(line);
        CHECK(parse_more(std::vector<std::string>{lines.front(), line}, run).hired == MapMore{}.hired);
    }
}

TEST_CASE("campaign talks: what the race decides about an answer is decided at the start", "[campaign]") {
    const std::string five = R"({ "is": "chosen", "option": "race", "one_of": [5] })";
    std::string json = with(talks(), "\"race\": 3, \"banner\": 2", "\"race\": [3, 5], \"banner\": 2");
    json = with(json, R"("needs": { "is": "treasury", "who": "player", "at_least": 200 })", "\"needs\": " + five);
    const Campaign c = read(json);
    Choices choices = first_choices(c);
    const Campaign three = settled(c, choices, Level::normal);
    choices.set(StartOption::race, 5);
    const Campaign fifth = settled(c, choices, Level::normal);
    sim::TurnState game;
    for (const auto& [campaign, open] : {std::pair{&three, false}, {&fifth, true}}) {
        const sim::Mission mission = make_mission(*campaign, campaign->station("first")->map, Level::normal);
        const sim::MissionState state = sim::start_mission(mission, {0, 5});
        CHECK(mission.talks.at(1).answers.size() == 3);  // it is shown, closed
        CHECK(sim::answer_open(game, mission, state, mission.talks.at(1).answers.at(1)) == open);
    }
}

TEST_CASE("campaign talks: an answer between two maps changes the story at once", "[campaign]") {
    const Campaign c = read(talks());
    Run run{.station = "tale", .variables = {0, 5}};
    const Scene& plain = *c.scene("plain");
    CHECK(after_answer(c, run, plain.answers[0]).variables == std::vector<std::int64_t>{0, 8});
    CHECK(after_answer(c, run, plain.answers[1]) == run);  // closed
}

TEST_CASE("campaign talks: playing on costs no medal and no points", "[campaign]") {
    const Campaign c = read(small_campaign());  // gold up to turn 5, silver up to 10
    const Station& first = *c.station("first");
    const sim::Mission mission = make_mission(c, first.map, Level::normal);
    sim::MissionState state = sim::start_mission(mission, {0, 5});
    state.goals[0].state = sim::GoalState::reached;
    state.result = sim::kMissionWon;
    const MapResult at_once = judge_map(Run{}, first, mission, state, 4);
    CHECK(at_once.medal == Medal::silver);
    state.play_on = sim::PlayOn::chosen;
    state.won_turn = 4;
    const MapResult later = judge_map(Run{}, first, mission, state, 40);
    CHECK(later.medal == at_once.medal);
    CHECK(later.points == at_once.points);
    CHECK(later.turns == 40);
    // The other goal in time as well: gold.
    state.goals[1].state = sim::GoalState::reached;
    CHECK(judge_map(Run{}, first, mission, state, 5).medal == Medal::gold);
    const MapResult too_late = judge_map(Run{}, first, mission, state, 40);
    CHECK(too_late.medal == Medal::silver);
    CHECK(too_late.points == at_once.points + 40);
}

namespace {
// Stations in a row that all show the same scenes, by an effect of a map or by a step of a sequence.
enum class Shows { maps, sequences };
// `count` such stations: `scenes` of them, each with an answer of 64 effects, or of `most_effects` and with `needs`.
// The last map has the places `last_places`.
std::string shared_scenes(std::size_t count, std::size_t scenes, std::size_t most_effects = 64,
                          const std::string& needs = {}, Shows shows = Shows::maps,
                          const std::string& last_places = {}) {
    std::string effects, talk, show, stations;
    for (std::size_t i = 0; i < most_effects; ++i) {
        effects += std::string{i == 0 ? "" : ","} + R"({"do":"add","variable":"trust","value":1})";
    }
    for (std::size_t n = 0; n < scenes; ++n) {
        const std::string id = "\"s" + std::to_string(n) + "\"";
        talk += (n == 0 ? "" : ",\n") + std::string{R"({ "id": )"} + id +
                R"(, "talk": [{ "text": "word" }], "answers": [{ "id": "a", "text": "title", )" + needs +
                R"("then": [)" + effects + "] }" + (needs.empty() ? "" : R"(, { "id": "b", "text": "title" })") +
                "] }";  // one is always open
        show += std::string{n == 0 ? "" : ", "} + (shows == Shows::maps ? "{ \"do\"" : "{ \"show\"") +
                R"(: "scene", "scene": )" + id + " }";
    }
    for (std::size_t n = 0; n < count; ++n) {
        const std::string next = n + 1 < count ? "m" + std::to_string(n + 1) : "good";
        if (shows == Shows::sequences) {
            stations += R"({ "id": "m)" + std::to_string(n) + R"(", "kind": "sequence", "title": "first.title",
"steps": [)" + show + R"(], "links": [{ "to": ")" +
                        next + "\" }] },\n";
            continue;
        }
        stations += R"({ "id": "m)" + std::to_string(n) + R"(", "kind": "map", "title": "first.title",
"galaxy": { "source": "generated", "seed": 7, "size": 0 },
"empires": [{ "id": "player", "control": "human" }, { "id": "rival", "control": "computer" }],
"places": [)" +
                    (n + 1 == count && !last_places.empty() ? last_places
                     : n % 2 == 0                           ? R"({ "id": "gate", "star": 3 })"
                                                            : "") +
                    R"(],
"at_start": [)" + show +
                    R"(],
"goals": [{ "id": "go", "need": "required", "points": 1, "when": { "is": "turn_reached", "turn": 5 } }],
"links": [{ "on": "won", "to": ")" +
                    next + "\" }] },\n";
    }
    std::string json = with(small_campaign(), "\"nodes\": [", "\"scenes\": [" + talk + "],\n\"nodes\": [\n" + stations);
    json = with(std::move(json), "\"to\": \"good\" }, { \"on\": \"lost\"", "\"to\": \"m0\" }, { \"on\": \"lost\"");
    return with(std::move(json), "[\"en\", \"de\"]", "[\"en\"]");
}
}  // namespace

TEST_CASE("campaign talks: the answers of all maps have at most 50000 effects together", "[campaign][authors]") {
    // Each of these maps is allowed by itself: 30 scenes with 64 effects are 1920.
    const Campaign c = read(shared_scenes(20, 30));
    CHECK(c.station("m19")->map.answer_effects.size() == 1920);
    const ReadResult r = read_campaign(shared_scenes(30, 30));
    CHECK_FALSE(r.campaign.has_value());
    const std::string told = sentences_of(r.problems);
    INFO(told);
    CHECK(r.problems.size() == 1);
    CHECK(told.find("the answers of all maps and sequences have more than 50000 effects together") !=
          std::string::npos);
    CHECK(sentences_of(r.problems, true)
              .find("Die Antworten aller Karten und Folgen haben zusammen mehr als 50000 Wirkungen") !=
          std::string::npos);
    // A sequence costs the checks the same, so it counts as well (#2553).
    CHECK(read_campaign(shared_scenes(20, 30, 64, {}, Shows::sequences)).campaign.has_value());
    const ReadResult between = read_campaign(shared_scenes(30, 30, 64, {}, Shows::sequences));
    CHECK_FALSE(between.campaign.has_value());
    CHECK(sentences_of(between.problems).find("the answers of all maps and sequences have more than 50000 effects") !=
          std::string::npos);
}

TEST_CASE("campaign talks: the answers of all maps have at most 100000 conditions together (#2519)",
          "[campaign][authors]") {
    std::string any;
    for (int i = 0; i < 16; ++i) {
        any += std::string{i == 0 ? "" : ", "} + R"({ "is": "flag", "variable": "met" })";
    }
    any = "{ \"any\": [" + any + "] }";
    const std::string needs =
        "\"needs\": { \"all\": [" + any + ", " + any + ", " + any + "] }, \"needs_text\": \"title\", ";
    constexpr std::size_t kEach = 1 + 3 * 17;  // each group and each part counts
    const Campaign c = read(shared_scenes(20, 30, 1, needs));
    CHECK(answer_conditions(c).together == 20 * 30 * kEach);
    CHECK_FALSE(answer_conditions(c).over);
    REQUIRE(100 * 30 * kEach > kMaxAllAnswerConditions);
    const ReadResult r = read_campaign(shared_scenes(100, 30, 1, needs));
    CHECK_FALSE(r.campaign.has_value());
    const std::string told = sentences_of(r.problems);
    INFO(told);
    CHECK(r.problems.size() == 1);
    CHECK(told.find("the answers of all maps and sequences have more than 100000 conditions together") !=
          std::string::npos);
    CHECK(sentences_of(r.problems, true)
              .find("Die Antworten aller Karten und Folgen haben zusammen mehr als 100000 Bedingungen") !=
          std::string::npos);
    // The same between two maps.
    const Campaign tales = read(shared_scenes(20, 30, 1, needs, Shows::sequences));
    CHECK(answer_conditions(tales).together == 20 * 30 * kEach);
    const ReadResult between = read_campaign(shared_scenes(100, 30, 1, needs, Shows::sequences));
    CHECK_FALSE(between.campaign.has_value());
    CHECK(
        sentences_of(between.problems).find("the answers of all maps and sequences have more than 100000 conditions") !=
        std::string::npos);
}

TEST_CASE("campaign talks: long texts that many scenes share are no long work (#2519)", "[campaign][authors]") {
    // Texts full of names of places that nobody has: for a warning one of them is enough.
    constexpr std::size_t kScenes = 40;
    std::string words;
    for (int i = 0; i < 300; ++i) {
        words += "{place:p" + std::to_string(i) + "}";
    }
    PackageFiles files = test::small_files(shared_scenes(4, kScenes, 1));
    files.files[1].second = with(files.files[1].second, "{ \"title\"", "{ \"word\": \"" + words + "\", \"title\"");
    const std::size_t before = scene_names_gathered();
    const auto package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    CHECK(scene_names_gathered() > before);
    CHECK(scene_names_gathered() - before <= kScenes * (kMaxPlaces + kMaxEmpires + 3));
    CHECK(std::ranges::count((*package)->warnings, Fault::unknown_placeholder, &Problem::fault) > 40);
}

TEST_CASE("campaign talks: a name in a text of the script is looked up once, not at every station (#2552)",
          "[campaign][authors]") {
    // The text names places that only the last of many maps has, so nothing is wrong and nothing ends the search early.
    constexpr std::size_t kMaps = 60, kPlaces = 20;
    std::string places, words;
    for (std::size_t i = 0; i < kPlaces; ++i) {
        const std::string id = "far" + std::to_string(i);
        places += std::string{i == 0 ? "" : ", "} + "{ \"id\": \"" + id + "\", \"star\": " + std::to_string(i) + " }";
        words += "{place:" + id + "}";
    }
    const auto opened = [&](const std::string& names) {
        PackageFiles files = test::small_files(with(shared_scenes(kMaps, 1, 1, {}, Shows::maps, places), "\"nodes\": [",
                                                    "\"script\": \"script/main.lua\",\n\"nodes\": ["));
        files.files[1].second =
            with(files.files[1].second, "{ \"title\"", "{ \"word\": \"W\", \"told\": \"" + names + "\", \"title\"");
        files.files.emplace_back("script/main.lua", "on(\"turn_end\", function() act.message(\"told\") end)");
        std::ranges::sort(files.files);
        const std::size_t before = names_looked_up();
        const auto package = open_package(files);
        INFO((package ? std::string{} : sentences_of(package.error())));
        REQUIRE(package);
        return std::pair{names_looked_up() - before,
                         std::ranges::count((*package)->warnings, Fault::unknown_placeholder, &Problem::fault)};
    };
    const auto [without, none] = opened("nothing");
    const auto [looked, wrong] = opened(words);
    CHECK(none == 0);
    CHECK(wrong == 0);
    CHECK(looked - without == kPlaces);
    // A name that no map has is told all the same.
    CHECK(opened(words + "{place:nowhere}").second == 1);
}

TEST_CASE("campaign talks: a scene may name every place and every empire a map can have (#2519)",
          "[campaign][authors]") {
    std::string places, empires, words = "{date} {ruler}";
    for (std::size_t i = 0; i < kMaxPlaces; ++i) {
        const std::string id = i == 0 ? std::string{"gate"} : "p" + std::to_string(i);
        places += std::string{i == 0 ? "" : ", "} + "{ \"id\": \"" + id + "\", \"star\": " + std::to_string(i) + " }";
        words += " {place:" + id + "}";
    }
    for (std::size_t i = 0; i < kMaxEmpires; ++i) {
        const std::string id = i == 0 ? std::string{"rival"} : i == 1 ? std::string{"player"} : "e" + std::to_string(i);
        empires += std::string{i == 0 ? "" : ", "} + "{ \"id\": \"" + id + "\", \"control\": \"" +
                   (i == 1 ? "human" : "computer") + "\" }";
        words += " {empire:" + id + "}";
    }
    std::string json = with(small_campaign(), R"({ "id": "gate", "star": 3 })", places);
    json = with(
        std::move(json),
        R"({ "id": "rival", "control": "computer" }, { "id": "player", "control": "human" }, { "id": "third", "control": "computer" })",
        empires);
    json = with(std::move(json), "\"nodes\": [", R"("scenes": [{ "id": "all", "talk": [{ "text": "word" }] }],
"nodes": [)");
    json = with(std::move(json), kMessage, R"({ "do": "scene", "scene": "all" })");
    json = with(std::move(json), "\"size\": 0", "\"size\": 3");  // the smallest galaxy has no room for so many empires
    json = with(std::move(json), "[\"en\", \"de\"]", "[\"en\"]");
    PackageFiles files = test::small_files(json);
    files.files[1].second = with(files.files[1].second, "{ \"title\"", "{ \"word\": \"" + words + "\", \"title\"");
    const auto package = open_package(files);
    INFO((package ? sentences_of((*package)->warnings) : sentences_of(package.error())));
    REQUIRE(package);
    CHECK(std::ranges::count((*package)->warnings, Fault::unknown_placeholder, &Problem::fault) == 0);
    // One name too many is told, by its name.
    files.files[1].second = with(files.files[1].second, "{date} {ruler}", "{date} {ruler} {place:nowhere}");
    const auto wrong = open_package(files);
    REQUIRE(wrong);
    CHECK(sentences_of((*wrong)->warnings).find("{place:nowhere}") != std::string::npos);
    CHECK(std::ranges::count((*wrong)->warnings, Fault::unknown_placeholder, &Problem::fault) == 1);
}

TEST_CASE("campaign talks: a scene of many maps is told for each map that lacks a name in it", "[campaign][authors]") {
    PackageFiles files = test::small_files(shared_scenes(4, 2));
    files.files[1].second = with(files.files[1].second, "{ \"title\"",
                                 "{ \"word\": \"{place:gate} of {empire:rival}, {place:gate}\", \"title\"");
    const auto package = open_package(files);
    INFO((package ? std::string{} : sentences_of(package.error())));
    REQUIRE(package);
    std::vector<std::string> told;
    for (const Problem& p : (*package)->warnings) {
        if (p.fault == Fault::unknown_placeholder) {
            told.push_back(p.station + " " + p.values.at(0) + " " + p.values.at(1));
        }
    }
    CHECK(told == std::vector<std::string>{"m1 word place:gate", "m3 word place:gate"});  // the others have the place
    const std::vector<TextUse> uses = used_texts((*package)->campaign);
    CHECK(std::ranges::count(uses, "word", &TextUse::key) == 1);
    CHECK(std::ranges::find(uses, "word", &TextUse::key)->station == "m0");
}

TEST_CASE("campaign talks: the author decides whether the player may stay on a map he has won (#2444)",
          "[campaign][authors]") {
    const auto allowed = [](const std::string& json) {
        const Campaign c = read(json);
        return make_mission(c, c.station("first")->map, Level::normal).may_play_on;
    };
    const auto campaign = [](const std::string& value) {
        return with(small_campaign(), "\"start\": \"first\",", "\"start\": \"first\", \"play_on\": " + value + ",");
    };
    const auto map = [](const std::string& json, const std::string& value) {
        return with(json, "\"places\": [", "\"play_on\": " + value + ", \"places\": [");
    };
    CHECK(allowed(small_campaign()));  // every campaign from before
    CHECK(allowed(campaign("true")));
    CHECK_FALSE(allowed(campaign("false")));
    CHECK_FALSE(allowed(map(small_campaign(), "false")));  // one map alone
    CHECK(allowed(map(campaign("false"), "true")));
    CHECK_FALSE(allowed(map(campaign("true"), "false")));
    for (const std::string& wrong :
         std::vector<std::string>{campaign("\"no\""), campaign("0"), map(small_campaign(), "\"never\"")}) {
        const ReadResult r = read_campaign(wrong);
        CHECK_FALSE(r.campaign.has_value());
        CHECK(sentences_of(r.problems).find("\"play_on\" must be true or false") != std::string::npos);
        CHECK(sentences_of(r.problems, true).find("\"play_on\" muss true oder false sein") != std::string::npos);
    }
}
