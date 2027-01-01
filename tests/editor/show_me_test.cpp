// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// One list of all mistakes and gaps of a campaign (#2491), without its page: each kind of mistake leads to the place
// where its author changes it, texts of another language are counted instead of told one by one, and nothing is hidden
// by something else.
#include "openmoo2/editor/show_me.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
using Where = Target::Where;
namespace fs = std::filesystem;

namespace {

std::unique_ptr<Work> new_work() {
    auto work = Work::begin("en", test::unique_root("show-me"), 100, test::made_up_look());
    REQUIRE(work.has_value());
    return std::move(*work);
}
JsonValue json(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    INFO(text);
    REQUIRE(read.value.has_value());
    return *read.value;
}
Path main_at(std::vector<Step> more) {
    more.insert(more.begin(), std::string{"campaign.json"});
    return more;
}
Path node_at(const Work& work, const std::string& station, std::vector<Step> more = {}) {
    const ChartStation* s = work.chart().find(station);
    REQUIRE(s != nullptr);
    more.insert(more.begin(), {std::string{"nodes"}, s->node});
    return main_at(std::move(more));
}
Path text_at(const std::string& key, const std::string& language = "en") {
    return {std::format("text/{}.json", language), key};
}
// Somebody has written these changes into the files by hand; the campaign is opened again.
std::unique_ptr<Work> by_hand(const Work& work, std::vector<Command> commands) {
    Document document = work.document();
    const auto done = document.change("by hand", std::move(commands));
    INFO((done ? std::string{} : done.error().en));
    REQUIRE(done.has_value());
    const fs::path root = test::own_root("show-me-hand"), folder = work_folder(root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto opened = Work::open(folder, root, test::made_up_look());
    REQUIRE(opened.has_value());
    return std::move(*opened);
}
std::string added(Work& work, StationKind kind, const std::string& station) {
    const Work::Did did = work.add_station("add", kind, station);
    INFO(did.fault.en);
    REQUIRE(did.fault.en.empty());
    return did.station;
}
// The name of the text that a member of campaign.json names.
std::string key_at(const Work& work, const Path& named) {
    const JsonValue* v = work.document().find(named);
    REQUIRE(v != nullptr);
    REQUIRE(v->is_string());
    return v->string;
}
std::string all_of(const Work& work) {
    std::string out;
    for (const Point& p : work.points()) {
        out += p.text.en + "\n";
    }
    return out;
}
// Where the one point goes whose sentence has these words.
Target target(const Work& work, std::string_view words) {
    const auto has = [&](const Point& p) { return p.text.en.find(words) != std::string::npos; };
    INFO("looked for: " << words << "\n" << all_of(work));
    REQUIRE(std::ranges::count_if(work.points(), has) == 1);
    return work.target_of(*std::ranges::find_if(work.points(), has));
}
bool stops(const Work& work) {
    return std::ranges::any_of(work.points(), [](const Point& p) { return p.kind == Advice::Kind::stop; });
}
constexpr std::string_view kNobody = "Hello {empire:nobody}!";  // a placeholder nothing fills

}  // namespace

TEST_CASE("show me: a way, a title, a page and an answer are found on the chart", "[editor][showme]") {
    const auto base = new_work();
    const std::string choice = added(*base, StationKind::choice, "map");
    const std::string scene = added(*base, StationKind::scene, "map");
    REQUIRE(base->change_chart("p", [&](const ChartEdit& e) { return e.add_page(scene); }).fault.en.empty());

    // An answer that leads nowhere: the way itself.
    const auto open = by_hand(
        *base, {erase_value(node_at(*base, choice, {std::string{"options"}, std::size_t{1}, std::string{"to"}}))});
    const Target way = target(*open, "leads nowhere yet");
    CHECK(way.where == Where::way);
    CHECK(way.station == choice);
    CHECK(way.number == 1);

    const Path title = node_at(*base, choice, {std::string{"title"}});
    const auto unnamed = by_hand(*base, {set_value(text_at(key_at(*base, title)), text_value(""))});
    const Target name = target(*unnamed, "is empty");
    CHECK(name.where == Where::title);
    CHECK(name.station == choice);

    const Path page = node_at(*base, scene, {std::string{"steps"}, std::size_t{1}, std::string{"text"}});
    const auto wrong_page = by_hand(*base, {set_value(text_at(key_at(*base, page)), text_value(kNobody))});
    const Target second = target(*wrong_page, "empire:nobody");
    CHECK(second.where == Where::page);
    CHECK(second.station == scene);
    CHECK(second.number == 1);

    const Path answer = node_at(*base, choice, {std::string{"options"}, std::size_t{1}, std::string{"text"}});
    const auto wrong_answer = by_hand(*base, {set_value(text_at(key_at(*base, answer)), text_value(kNobody))});
    const Target words = target(*wrong_answer, "empire:nobody");
    CHECK(words.where == Where::answer);
    CHECK(words.station == choice);
    CHECK(words.number == 1);

    const Path question = node_at(*base, choice, {std::string{"text"}});
    const auto wrong_question = by_hand(*base, {set_value(text_at(key_at(*base, question)), text_value(kNobody))});
    CHECK(target(*wrong_question, "empire:nobody").where == Where::page);
}

TEST_CASE("show me: what comes along into a map before which there is none is switched off on the chart",
          "[editor][showme]") {
    const auto base = new_work();
    const auto first =
        by_hand(*base, {set_value(node_at(*base, "map", {std::string{"bring"}}), json(R"({ "money": {} })"))});
    const Target there = target(*first, "can come along");
    CHECK(there.where == Where::station);
    CHECK(there.station == "map");
    REQUIRE(first->change_chart("off", [](const ChartEdit& e) { return e.set_bring("map", false); }).fault.empty());
    CHECK(all_of(*first).find("can come along") == std::string::npos);
    // A limit inside of it is written by hand: there the file is named.
    const auto limit = by_hand(
        *base, {set_value(node_at(*base, "map", {std::string{"bring"}}), json(R"({ "money": { "percent": 900 } })"))});
    const Target file = target(*limit, "does not fit here");
    CHECK(file.where == Where::file);
    CHECK(file.line > 0);
}

TEST_CASE("show me: ships without a reserve and a reserved leader are changed at the map (#2525, #2543)",
          "[editor][showme]") {
    const auto base = new_work();
    const auto ships = by_hand(*base, {set_value(node_at(*base, "map", {std::string{"bring"}}),
                                                 json(R"({ "ships": { "at_least": 0, "reserve": "nobody" } })"))});
    const Target reserve = target(*ships, "nobody");
    CHECK(reserve.where == Where::file);  // no row has the name of a design (#2867)
    CHECK(reserve.file == "campaign.json");
    CHECK(reserve.line > 0);
    const auto twice =
        by_hand(*base, {set_value(node_at(*base, "map", {std::string{"reserved_leaders"}}), json("[3, 3]"))});
    const Target leader = target(*twice, "twice");
    CHECK(leader.where == Where::station);
    CHECK(leader.station == "map");
    CHECK(leader.member == "reserved_leaders");  // the row stands at the leader who is meant (#2867)
    CHECK(leader.number == 3);
    for (const std::string wrong : {"[67]", "[-1]", "5", "[true]"}) {
        CAPTURE(wrong);
        const auto list =
            by_hand(*base, {set_value(node_at(*base, "map", {std::string{"reserved_leaders"}}), json(wrong))});
        REQUIRE_FALSE(list->points().empty());
        const Target file = list->target_of(list->points().front());
        CHECK(file.where == Where::file);  // the row cannot mend it
        CHECK(file.line > 0);
    }
    REQUIRE(twice->change_chart("off", [](const ChartEdit& e) { return e.toggle_leader("map", 3); }).fault.empty());
}

TEST_CASE("show me: a leader who could be hired earlier: the title of that map, and his row (#2866, #2867)",
          "[editor][showme]") {
    const auto base = new_work();
    REQUIRE(base->tell_story("s", Story::two_maps).fault.en.empty());
    std::string first, second;
    for (const ChartStation& s : base->chart().stations) {
        if (s.kind == StationKind::map) {
            (s.behind_map ? second : first) = s.id;
        }
    }
    REQUIRE((!first.empty() && !second.empty()));
    const auto story = by_hand(*base, {set_value(text_at(key_at(*base, node_at(*base, first, {std::string{"title"}}))),
                                                 text_value("The deep well")),
                                       set_value(node_at(*base, second, {std::string{"at_start"}}),
                                                 json(R"([{ "do": "give_leader", "who": "player", "number": 12 }])"))});
    const auto found = std::ranges::find_if(
        story->points(), [](const Point& p) { return p.text.en.find("already join") != std::string::npos; });
    INFO(all_of(*story));
    REQUIRE(found != story->points().end());
    CHECK(found->text.en.find("\"The deep well\"") != std::string::npos);
    CHECK(found->text.de.find("\"The deep well\"") != std::string::npos);
    const Target row = story->target_of(*found);
    CHECK(row.where == Where::station);
    CHECK(row.member == "reserved_leaders");
    CHECK(row.number == 12);
}

TEST_CASE("show me: the name of the campaign, the start, a station nobody comes to", "[editor][showme]") {
    const auto base = new_work();
    // The first map has the title of the campaign until it gets one of its own: the campaign is meant.
    const auto unnamed = by_hand(*base, {set_value(text_at("title"), text_value(std::string(70, 'a')))});
    CHECK(target(*unnamed, "one line of at most").where == Where::campaign);

    const auto no_start = by_hand(*base, {erase_value(main_at({std::string{"start"}}))});
    const Target start = target(*no_start, "no beginning");
    CHECK(start.where == Where::way);
    CHECK(start.station.empty());

    const std::string scene = added(*base, StationKind::scene, "map");
    const auto alone = by_hand(
        *base, {set_value(node_at(*base, "map", {std::string{"links"}}), json(R"([{ "on": "won", "to": "end" }])"))});
    const Target lonely = target(*alone, "Nobody ever gets to");
    CHECK(lonely.where == Where::station);
    CHECK(lonely.station == scene);
}

TEST_CASE("show me: the pages of a map", "[editor][showme]") {
    const auto base = new_work();
    const Path briefing =
        node_at(*base, "map", {std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}});
    const auto words = by_hand(*base, {set_value(text_at(key_at(*base, briefing)), text_value(kNobody))});
    const Target before = target(*words, "empire:nobody");
    CHECK(before.where == Where::words);
    CHECK(before.station == "map");

    std::string other = base->plan().fingerprint;
    other.back() = other.back() == '0' ? '1' : '0';
    const auto galaxy = by_hand(
        *base,
        {set_value(node_at(*base, "map", {std::string{"galaxy"}, std::string{"fingerprint"}}), text_value(other))});
    CHECK(target(*galaxy, "another galaxy").where == Where::galaxy);

    const auto race =
        by_hand(*base, {set_value(node_at(*base, "map", {std::string{"empires"}, std::size_t{1}, std::string{"race"}}),
                                  number_value(base->plan().race))});
    REQUIRE(stops(*race));
    const Target who = race->target_of(race->points().front());
    INFO(all_of(*race));
    CHECK(who.where == Where::who);
    CHECK(who.station == "map");
    CHECK(who.number == 1);
    // The second opponent is the one with the fixed people, not the first.
    Plan two = base->plan();
    two.rivals.push_back({.id = "rival_2", .race = 3});
    const auto more = new_work();
    REQUIRE(more->change("two", two).empty());
    const auto second =
        by_hand(*more, {set_value(node_at(*more, "map", {std::string{"empires"}, std::size_t{2}, std::string{"race"}}),
                                  number_value(more->plan().race))});
    REQUIRE(stops(*second));
    CHECK(second->target_of(second->points().front()).where == Where::who);
    CHECK(second->target_of(second->points().front()).number == 2);

    const auto no_goal = by_hand(*base, {set_value(node_at(*base, "map", {std::string{"goals"}}), json("[]"))});
    const Target goals = target(*no_goal, "Nobody can win this map");
    CHECK(goals.where == Where::rule);
    CHECK(goals.station == "map");
}

TEST_CASE("show me: goals, events and the name of a star", "[editor][showme]") {
    const auto base = new_work();
    // A goal about an opponent that is not there.
    const std::size_t goals = base->plan().tasks.size();
    const auto goal = by_hand(
        *base, {insert_value(
                   node_at(*base, "map", {std::string{"goals"}, goals}),
                   json(R"({ "id": "gone", "need": "optional", "when": { "is": "eliminated", "who": "nobody" } })"))});
    const Target gone = target(*goal, "nobody");
    CHECK(gone.where == Where::rule);
    REQUIRE(gone.at.size() >= 2);
    CHECK(gone.at[0] == Step{std::string{"goals"}});
    CHECK(gone.at[1] == Step{goals});

    // The words of an event.
    REQUIRE(base->change_rules("e", "map", [](const RuleEdit& e) { return e.add_event(EventCard::message); })
                .fault.en.empty());
    const Path text =
        node_at(*base, "map",
                {std::string{"triggers"}, std::size_t{0}, std::string{"then"}, std::size_t{0}, std::string{"text"}});
    const auto message = by_hand(*base, {set_value(text_at(key_at(*base, text)), text_value(kNobody))});
    const Target event = target(*message, "empire:nobody");
    CHECK(event.where == Where::rule);
    REQUIRE_FALSE(event.at.empty());
    CHECK(event.at[0] == Step{std::string{"triggers"}});

    // A star with a name that has no room is named in the goal that speaks of it.
    Plan plan = base->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(base->change("s", plan).empty());
    const Path star = name_named(base->document(), base->plan().tasks.back().place, "map");
    REQUIRE_FALSE(star.empty());
    const auto two =
        by_hand(*base, {set_value(main_at({std::string{"package"}, std::string{"languages"}}), json(R"(["en", "de"])")),
                        set_value({std::string{"text/de.json"}}, json("{}")),
                        set_value(text_at(key_at(*base, star), "de"), text_value("Ein viel zu langer Name"))});
    const auto long_name = std::ranges::find_if(
        two->points(), [](const Point& p) { return p.kind == Advice::Kind::stop && p.file == "text/de.json"; });
    INFO(all_of(*two));
    REQUIRE(long_name != two->points().end());
    // The German name is wrong: the field on the page of goals has the English one, which is right.
    const Target german = two->target_of(*long_name);
    CHECK(german.where == Where::texts);  // the table with both languages (#2515)
    CHECK(german.member == "de");
    CHECK(german.text_key == key_at(*base, star));
    // The same mistake in the main language leads there.
    const auto one = by_hand(*base, {set_value(text_at(key_at(*base, star)), text_value("Much too long a name"))});
    INFO(all_of(*one));
    REQUIRE(std::ranges::count(one->points(), Advice::Kind::stop, &Point::kind) == 1);
    const Target named = one->target_of(one->points().front());
    CHECK(named.where == Where::rule);
    CHECK(named.member == "place");
    REQUIRE(named.at.size() >= 2);
    CHECK(named.at[1] == Step{base->plan().tasks.size() - 1});
}

TEST_CASE("show me: what no page can change is named with its file and line", "[editor][showme]") {
    const auto base = new_work();
    const auto summary =
        by_hand(*base, {insert_value(main_at({std::string{"package"}, std::string{"summary"}}), text_value("summary")),
                        set_value(text_at("summary"), text_value(std::string(500, 'a')))});
    REQUIRE(summary->points().size() == 1);
    const Target about = summary->target_of(summary->points().front());
    CHECK(about.where == Where::file);
    CHECK(about.file == "text/en.json");
    CHECK(about.line > 1);

    // A map made by hand has no pages of the guide.
    const Path briefing =
        node_at(*base, "map", {std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}});
    const auto hand =
        by_hand(*base, {set_value(node_at(*base, "map", {std::string{"game"}}), json(R"({ "random_events": false })")),
                        set_value(text_at(key_at(*base, briefing)), text_value(kNobody))});
    REQUIRE(hand->plan_of("map") == nullptr);
    const Target words = target(*hand, "empire:nobody");
    CHECK(words.where == Where::file);
    CHECK(words.file == "text/en.json");
    CHECK(words.station == "map");

    const auto no_file = by_hand(
        *base, {set_value(main_at({std::string{"package"}, std::string{"languages"}}), json(R"(["en", "de"])"))});
    const Target language = target(*no_file, "at all");
    CHECK(language.where == Where::texts);  // the table begins the file (#2515)
    CHECK(language.member == "de");
    CHECK_FALSE(stops(*no_file));
}

TEST_CASE("check list: texts of another language are one line with their number", "[editor][showme]") {
    const auto base = new_work();
    const std::string scene = added(*base, StationKind::scene, "map");
    const std::vector<NamedText> texts = named_texts(base->document());
    REQUIRE(texts.size() > 5);
    JsonValue words = json("{}");
    for (std::size_t i = 0; i + 1 < texts.size(); ++i) {
        words.members.push_back({texts[i].key, text_value("Wort")});
    }
    const Path languages = main_at({std::string{"package"}, std::string{"languages"}});
    const auto one = by_hand(
        *base, {set_value(languages, json(R"(["en", "de"])")), set_value({std::string{"text/de.json"}}, words)});
    REQUIRE(one->points().size() == 1);
    CHECK(one->points().front().kind == Advice::Kind::look);
    CHECK(one->points().front().text.en == "1 text has no German version.");
    CHECK(one->points().front().text.de == "1 Text hat keine deutsche Fassung.");
    CHECK(one->target_of(one->points().front()).where == Where::texts);  // the table with both languages (#2515)
    CHECK(one->target_of(one->points().front()).member == "de");
    CHECK(one->points().front().station.empty());  // it is about the campaign: no card is lit for it

    // Another language, too: each has a line of its own.
    const auto two = by_hand(
        *base, {set_value(languages, json(R"(["en", "de", "pl"])")), set_value({std::string{"text/de.json"}}, words),
                set_value({std::string{"text/pl.json"}}, json("{}"))});
    REQUIRE(two->points().size() == 2);
    CHECK(two->points()[1].text.en == std::format("{} texts have no version in the language \"pl\".", texts.size()));
    CHECK_FALSE(stops(*two));
}

TEST_CASE("check list: missing translations and other mistakes hide nothing", "[editor][showme]") {
    const auto base = new_work();
    std::string last = "map";
    for (int n = 0; n < 40; ++n) {
        last = added(*base, StationKind::scene, last);
    }
    const Path languages = main_at({std::string{"package"}, std::string{"languages"}});
    const Path text = node_at(*base, last, {std::string{"steps"}, std::size_t{0}, std::string{"text"}});
    const auto work = by_hand(
        *base, {set_value(languages, json(R"(["en", "de"])")), set_value({std::string{"text/de.json"}}, json("{}")),
                set_value(text_at(key_at(*base, text)), text_value(kNobody))});
    // More than fifty texts are not translated, and the reader tells the placeholder after them.
    REQUIRE(named_texts(work->document()).size() > campaign::kMaxProblems);
    CHECK(work->points().size() == 2);
    CHECK(target(*work, "empire:nobody").station == last);
    CHECK(work->untold() == 0);

    // Two mistakes at one station are two lines: a way that is missing says nothing about the goals.
    // Only the defeat has a way: without any the reader would not come to the goals.
    const auto both = by_hand(
        *new_work(),
        {set_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"links"}}),
                   json(R"([{ "on": "lost", "to": "end" }])")),
         insert_value(
             main_at({std::string{"nodes"}, std::size_t{0}, std::string{"goals"}, std::size_t{0}}),
             json(R"({ "id": "gone", "need": "optional", "when": { "is": "eliminated", "who": "nobody" } })"))});
    INFO(all_of(*both));
    CHECK(std::ranges::count(both->points(), Advice::Kind::stop, &Point::kind) == 2);
    CHECK(target(*both, "a way or an ending is missing").where == Where::way);
    CHECK(target(*both, "nobody").where == Where::rule);
    CHECK(both->more_behind());  // the texts were not looked at yet
    CHECK_FALSE(work->more_behind());

    // A list without a way says the same as the way that is missing: one line, not two.
    const auto none = by_hand(
        *new_work(), {set_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"links"}}), json("[]"))});
    INFO(all_of(*none));
    CHECK(std::ranges::count(none->points(), Advice::Kind::stop, &Point::kind) == 1);
}

TEST_CASE("check list review: every text without a translation is found, however many there are",
          "[editor][showme][review]") {
    const auto base = new_work();
    std::string last = "map";
    for (int n = 0; n < 40; ++n) {
        last = added(*base, StationKind::scene, last);
    }
    REQUIRE(base->begin_language("l", "de").fault.empty());
    const std::size_t count = named_texts(base->document()).size();
    REQUIRE(count > campaign::kMaxProblems);
    std::size_t untold = 1;
    CHECK(std::ranges::count_if(base->document().check(&untold), [](const Finding& f) {
              return f.problem.fault == campaign::Fault::translation_missing;
          }) == static_cast<std::ptrdiff_t>(count));
    CHECK(untold == 0);
}

TEST_CASE("check list review: a text the table does not have is named with its file and line",
          "[editor][showme][review]") {
    const auto base = new_work();
    const auto of_map = [&](std::vector<Step> more) { return node_at(*base, "map", std::move(more)); };
    REQUIRE(base->begin_language("l", "de").fault.empty());
    const auto text = [](const char* file, const char* key, std::string_view words) {
        return set_value({std::string{file}, std::string{key}}, text_value(words));
    };
    // The second text of a guide's page, only in German: the English file has no line for it.
    const auto work = by_hand(
        *base,
        {set_value(
             of_map({std::string{"guide"}}),
             json(R"({ "steps": [{ "id": "one", "pages": [{ "text": "lead" }], "way": [{ "on": "galaxy-map" }] }] })")),
         text("text/en.json", "lead", "Look."), text("text/de.json", "lead", "Schau."),
         text("text/de.json", "lead.light", kNobody)});
    const Target there = target(*work, "empire:nobody");
    CHECK(there.where == Where::file);
    CHECK(there.file == "text/de.json");
    CHECK(there.line > 0);
    // With an English one it stands in the table, and that very text is meant.
    const auto both = by_hand(*work, {text("text/en.json", "lead.light", "Look at the light.")});
    CHECK(target(*both, "empire:nobody").where == Where::texts);
    CHECK(target(*both, "empire:nobody").text_key == "lead.light");
}

TEST_CASE("check list review: a map with far too many goals is opened without a plan for each of them",
          "[editor][showme][review]") {
    const auto base = new_work();
    JsonValue goals = json("[]");
    constexpr int kMany = 1000;
    for (int n = 0; n < kMany; ++n) {
        goals.items.push_back(json(std::format(
            R"({{ "id": "g{}", "need": "optional", "when": {{ "is": "owns_systems", "who": "player", "count": 60 }} }})",
            n)));
    }
    const auto work = by_hand(*base, {set_value(node_at(*base, "map", {std::string{"goals"}}), std::move(goals))});
    REQUIRE_FALSE(work->points().empty());
    CHECK(std::ranges::none_of(work->points(), [](const Point& p) { return p.plan.has_value(); }));
    CHECK(work->points().size() <= 2 * campaign::kMaxProblems + 10);
}

TEST_CASE("check list review: a name the game takes with a hint does not stop the campaign",
          "[editor][showme][review]") {
    const auto work = new_work();
    Plan plan = work->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, work->galaxy(), false));
    plan.tasks.back().name = "A & B";
    REQUIRE(work->change("s", plan).empty());
    INFO(all_of(*work));
    CHECK_FALSE(stops(*work));
    CHECK(campaign::open_package(work->document().files()).has_value());
}

TEST_CASE("check list: more than fifty mistakes say how many are left", "[editor][showme]") {
    const auto base = new_work();
    JsonValue events = json("[]");
    constexpr std::size_t kWrong = 60;
    for (std::size_t n = 0; n < kWrong; ++n) {
        events.items.push_back(
            json(std::format(R"({{ "id": "gone_{}", "when": {{ "is": "eliminated", "who": "nobody" }},
            "then": [{{ "do": "end_map", "outcome": "won" }}] }})",
                             n)));
    }
    const auto work = by_hand(*base, {set_value(node_at(*base, "map", {std::string{"triggers"}}), events)});
    const auto told = static_cast<std::size_t>(std::ranges::count(work->points(), Advice::Kind::stop, &Point::kind));
    CHECK(told == campaign::kMaxProblems);
    CHECK(work->untold() == kWrong - campaign::kMaxProblems);
}

// ---- what the review of #2491 found ---------------------------------------------------------------------------------

TEST_CASE("check list review: looking at a campaign changes nothing in it", "[editor][showme][review]") {
    const auto base = new_work();
    const Path briefing =
        node_at(*base, "map", {std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}});
    const std::string name = key_at(*base, briefing);
    const JsonValue words = *base->document().find(text_at(name));
    for (const bool misspelt : {false, true}) {  // the text is not there, or it stands under a wrong name
        INFO("misspelt " << misspelt);
        std::vector<Command> damage{erase_value(text_at(name))};
        if (misspelt) {
            damage.push_back(set_value(text_at(name + "s"), words));
        }
        const auto work = by_hand(*base, std::move(damage));
        const auto files = work->document().files().files;
        REQUIRE(stops(*work));
        const std::size_t points = work->points().size();
        REQUIRE(work->show_map("map"));
        work->finish_typing();  // as every page does when it is left
        CHECK(work->document().files().files == files);
        CHECK(work->undo_name().empty());
        CHECK(work->points().size() == points);
        CHECK(work->lamp() == Work::Lamp::saved);
    }
    // What was typed here and left empty is filled all the same, and what was undone can be done again.
    const auto work = new_work();
    REQUIRE(work->type(Work::Text::begin, "t", "").empty());
    work->finish_typing();
    CHECK_FALSE(work->plan().begin.empty());
    REQUIRE(work->type(Work::Text::begin, "t", "Mine").empty());
    work->finish_typing();
    REQUIRE(work->undo());
    const std::string redo = work->redo_name();
    REQUIRE_FALSE(redo.empty());
    work->finish_typing();
    CHECK(work->redo_name() == redo);
}

TEST_CASE("check list review: the guide's advice is all there, and what stops the map comes first",
          "[editor][showme][review]") {
    const auto work = new_work();
    // Too many systems (a hint), then a star nobody can settle (a stop).
    Plan plan = work->plan();
    plan.tasks.clear();
    plan.tasks.push_back(*new_task(Card::hold, plan, work->galaxy(), false));
    plan.tasks.back().count = kMostSystems;
    plan.tasks.push_back(*new_task(Card::settle, plan, work->galaxy(), false));
    plan.tasks.back().star = 7;  // the black hole of the made-up galaxy
    const std::vector<Advice> all = all_advice(plan, work->galaxy());
    REQUIRE(all.size() >= 2);
    CHECK(all.front().kind == Advice::Kind::look);
    CHECK(advice_for(plan, work->galaxy()).kind == Advice::Kind::stop);
    REQUIRE(work->change("c", plan).empty());
    INFO(all_of(*work));
    CHECK(stops(*work));
    CHECK(work->points().front().kind == Advice::Kind::stop);
    CHECK(target(*work, "cannot be settled").at ==
          Path{std::string{"goals"}, std::size_t{1}, std::string{"when"}, std::string{"place"}});
    CHECK(target(*work, "Systems you can settle").at ==
          Path{std::string{"goals"}, std::size_t{0}, std::string{"when"}, std::string{"count"}});
    CHECK(work->advice().kind == Advice::Kind::stop);  // PLAY of the guide is dim, too
    // Each repair takes its own away, and at last nothing is left.
    for (std::size_t left = work->points().size(); left > 0; --left) {
        REQUIRE(work->points().size() == left);
        REQUIRE(work->points().front().repair == Point::Repair::plan);
        REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    }
    CHECK(work->points().empty());
    // Two goals about one star are one mistake.
    Plan twice = work->plan();
    twice.tasks.clear();
    for (int n = 0; n < 2; ++n) {
        twice.tasks.push_back(*new_task(Card::settle, twice, work->galaxy(), false));
    }
    REQUIRE(twice.tasks[0].place != twice.tasks[1].place);
    twice.tasks[1].star = twice.tasks[0].star;
    REQUIRE(work->change("c", twice).empty());
    INFO(all_of(*work));
    CHECK(std::ranges::count(work->points(), Advice::Kind::stop, &Point::kind) == 1);
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK_FALSE(stops(*work));
}

TEST_CASE("check list review: a mistake that stops the map hides no other one of it", "[editor][showme][review]") {
    // Two stars with names that do not fit.
    const auto base = new_work();
    Plan plan = base->plan();
    for (const char* name : {"Lantern", "Harbour"}) {
        plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
        plan.tasks.back().name = name;
    }
    REQUIRE(base->change("s", plan).empty());
    std::vector<Command> damage;
    for (const char* place :
         {base->plan().tasks[base->plan().tasks.size() - 2].place.c_str(), base->plan().tasks.back().place.c_str()}) {
        damage.push_back(set_value(text_at(key_at(*base, name_named(base->document(), place, "map"))),
                                   text_value("A name that is far too long")));
    }
    const auto stars = by_hand(*base, std::move(damage));
    INFO(all_of(*stars));
    REQUIRE(std::ranges::count(stars->points(), Advice::Kind::stop, &Point::kind) == 2);
    CHECK(stars->target_of(stars->points()[0]).at != stars->target_of(stars->points()[1]).at);

    // A map by hand: only its defeat leads on, and nobody can win it.
    const auto lost = by_hand(
        *new_work(),
        {set_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"links"}}),
                   json(R"([{ "on": "lost", "to": "end" }])")),
         set_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"game"}}),
                   json(R"({ "random_events": false })")),
         set_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"goals"}}),
                   json(R"([{ "id": "may", "need": "optional", "when": { "is": "turn_reached", "turn": 9 } }])"))});
    REQUIRE(lost->plan_of("map") == nullptr);
    INFO(all_of(*lost));
    CHECK(target(*lost, "a way or an ending is missing").where == Where::way);
    (void)target(*lost, "cannot be won");

    // A mistake about the whole map beside a way that is missing in the file.
    const auto both =
        by_hand(*new_work(), {erase_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"links"}})),
                              erase_value(main_at({std::string{"nodes"}, std::size_t{0}, std::string{"galaxy"}}))});
    INFO(all_of(*both));
    CHECK(std::ranges::count(both->points(), Advice::Kind::stop, &Point::kind) == 2);
    CHECK(target(*both, "a way or an ending is missing").where == Where::way);
    (void)target(*both, "galaxy");
}

TEST_CASE("check list review: many stations nobody comes to push nothing out", "[editor][showme][review]") {
    const auto base = new_work();
    std::string last = "map";
    constexpr std::size_t kAlone = 60;
    for (std::size_t n = 0; n < kAlone; ++n) {
        last = added(*base, StationKind::scene, last);
    }
    // The map leads past all of them.
    const auto work = by_hand(
        *base, {set_value(node_at(*base, "map", {std::string{"links"}}), json(R"([{ "on": "won", "to": "end" }])")),
                set_value(text_at("title"), text_value(std::string(70, 'a')))});
    CHECK(std::ranges::count_if(work->points(), [](const Point& p) {
              return p.text.en.starts_with("Nobody ever gets to");
          }) == static_cast<std::ptrdiff_t>(kAlone));
    CHECK(target(*work, "one line of at most").where == Where::campaign);
    CHECK(work->untold() == 0);
    CHECK_FALSE(stops(*work));
}

TEST_CASE("check list review: a file of texts with a mistake says that more may come up", "[editor][showme][review]") {
    const auto base = new_work();
    const auto wrong = by_hand(*base, {set_value(text_at("Wrong.Name"), text_value("x"))});
    REQUIRE(stops(*wrong));
    CHECK(wrong->more_behind());
    const auto lengthy = by_hand(*base, {set_value(text_at("title"), text_value(std::string(5000, 'a')))});
    REQUIRE(stops(*lengthy));
    CHECK(lengthy->more_behind());
    // A star's name is wrong after all texts were read: nothing is behind that.
    Plan plan = base->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(base->change("s", plan).empty());
    const Path star = name_named(base->document(), base->plan().tasks.back().place, "map");
    const auto name = by_hand(*base, {set_value(text_at(key_at(*base, star)), text_value("Much too long a name"))});
    REQUIRE(stops(*name));
    CHECK_FALSE(name->more_behind());
}

TEST_CASE("check list review: a list that is too short is mended on its station", "[editor][showme][review]") {
    const auto base = new_work();
    const std::string choice = added(*base, StationKind::choice, "map");
    const Path options = node_at(*base, choice, {std::string{"options"}});
    const auto one = by_hand(*base, {erase_value(node_at(*base, choice, {std::string{"options"}, std::size_t{1}}))});
    REQUIRE(one->document().find(options)->items.size() == 1);
    REQUIRE(stops(*one));
    INFO(all_of(*one));
    const Target few = one->target_of(one->points().front());
    CHECK(few.where == Where::station);
    CHECK(few.station == choice);
}

TEST_CASE("show me: a hint about a goal leads to the value that is wrong (#2822)", "[editor][showme]") {
    const auto base = new_work();
    const auto with_goal = [&](const char* goal) {
        return by_hand(*base, {set_value(node_at(*base, "map", {std::string{"goals"}, std::size_t{0}}), json(goal))});
    };
    const auto many = with_goal(
        R"({ "id": "hold", "need": "required", "when": { "is": "owns_systems", "who": "player", "count": 60 } })");
    const Target count = target(*many, "The goal asks for 60");
    CHECK(count.where == Where::rule);
    CHECK(count.member == "count");
    CHECK(count.at == Path{std::string{"goals"}, std::size_t{0}, std::string{"when"}, std::string{"count"}});
    const auto soon = with_goal(R"({ "id": "hold", "need": "required", "hold_turns": 20, "until_turn": 4,
        "when": { "is": "owns_systems", "who": "player", "count": 2 } })");
    const Target until = target(*soon, "but the time ends with turn 4");
    CHECK(until.where == Where::rule);
    CHECK(until.member == "until_turn");
}

TEST_CASE("check list: a time that is too short is told once, in plain words (#2823)", "[editor][showme]") {
    const auto base = new_work();
    const auto with_goal = [&](const std::string& until) {
        return by_hand(
            *base, {set_value(node_at(*base, "map", {std::string{"goals"}, std::size_t{0}}),
                              json(R"({ "id": "hold", "need": "required", "hold_turns": 20, "until_turn": )" + until +
                                   R"(, "when": { "is": "owns_systems", "who": "player", "count": 2 } })"))});
    };
    const auto one = with_goal("4");
    INFO(all_of(*one));
    CHECK(one->points().size() == 1);
    // The guide does not know numbers for each level: there the reader's own sentence stands, in words, too.
    const auto levels = with_goal(R"({ "easy": 60, "normal": 60, "hard": 4 })");
    INFO(all_of(*levels));
    REQUIRE(levels->points().size() == 1);
    const Point& p = levels->points().front();
    CHECK(p.text.en.find("cannot be reached before its last turn is over (Hard)") != std::string::npos);
    CHECK(p.text.de.find("nicht zu erreichen (Schwer)") != std::string::npos);
    CHECK(p.text.en.find("not made with the editor") == std::string::npos);
    CHECK(p.text.en.find("until_turn") == std::string::npos);
    // SHOW ME lights its last turn, not the goal as a whole.
    const Target there = levels->target_of(p);
    CHECK(there.where == Where::rule);
    CHECK(there.member == "until_turn");
}

TEST_CASE("check list: an empty page is told, and SHOW ME leads to it (#2824)", "[editor][showme]") {
    const auto base = new_work();
    const std::string choice = added(*base, StationKind::choice, "map");
    const std::string scene = added(*base, StationKind::scene, "map");
    const auto empty = [&](const Path& named, const char* words) {
        return by_hand(*base, {set_value(text_at(key_at(*base, named)), text_value(words))});
    };
    for (const char* words : {"", "  "}) {
        const auto page =
            empty(node_at(*base, scene, {std::string{"steps"}, std::size_t{0}, std::string{"text"}}), words);
        const Target there = target(*page, "is empty");
        CHECK(there.where == Where::page);
        CHECK(there.station == scene);
        CHECK_FALSE(stops(*page));  // the campaign can be played all the same
    }
    const auto question = empty(node_at(*base, choice, {std::string{"text"}}), "");
    CHECK(target(*question, "is empty").where == Where::page);
    const auto answer =
        empty(node_at(*base, choice, {std::string{"options"}, std::size_t{0}, std::string{"text"}}), "");
    CHECK(target(*answer, "is empty").where == Where::answer);
}

TEST_CASE("check list: systems are counted in goals the guide has no card for, too (#2821)", "[editor][showme]") {
    const auto base = new_work();
    const auto with_goal = [&](const std::string& goal, const char* difficulty = nullptr) {
        std::vector<Command> commands{
            set_value(node_at(*base, "map", {std::string{"goals"}, std::size_t{0}}), json(goal))};
        if (difficulty != nullptr) {
            commands.push_back(set_value(main_at({std::string{"difficulty"}}), json(difficulty)));
        }
        return by_hand(*base, std::move(commands));
    };
    const std::string systems = R"({ "is": "owns_systems", "who": "player", "count": )";
    const auto goal = [&](const std::string& when) {
        return R"({ "id": "hold", "need": "required", "text": "title", "when": )" + when + " }";
    };
    const auto hints = [](const Work& work) {
        return std::ranges::count_if(work.points(), [](const Point& p) {
            return p.text.en.find("Systems you can settle") != std::string::npos;
        });
    };
    // With words of its own.
    const auto words = with_goal(goal(systems + "99 }"));
    INFO(all_of(*words));
    const Target there = target(*words, "The goal asks for 99.");
    CHECK(there.where == Where::rule);
    CHECK(there.member == "count");
    // With a number for each level: only the levels that count are named.
    const std::string levels = systems + R"({ "easy": 2, "normal": 3, "hard": 99 } })";
    const auto hard = with_goal(goal(levels));
    CHECK(target(*hard, "The goal asks for 99 (Hard).").member == "count");
    CHECK(hints(*with_goal(goal(levels), R"({ "levels": ["easy", "normal"] })")) == 0);
    // Inside a group it counts when nothing else can make up for it.
    const std::string turn = R"({ "is": "turn_reached", "turn": 20 })";
    CHECK(hints(*with_goal(goal(R"({ "all": [)" + turn + ", " + systems + "99 }] }"))) == 1);
    CHECK(hints(*with_goal(goal(R"({ "any": [)" + turn + ", " + systems + "99 }] }"))) == 0);
    CHECK(hints(*with_goal(goal(R"({ "not": )" + systems + "99 } }"))) == 0);
    CHECK(hints(*with_goal(goal(systems + "2 }"))) == 0);
}

TEST_CASE("check list: too many systems are told with the number of each level (#2920)", "[editor][showme]") {
    const auto base = new_work();
    const auto with_counts = [&](const char* counts) {
        return by_hand(*base, {set_value(node_at(*base, "map", {std::string{"goals"}, std::size_t{0}}),
                                         json(std::string{R"({ "id": "hold", "need": "required", "text": "title",
        "when": { "is": "owns_systems", "who": "player", "count": )"} +
                                              counts + " } }"))});
    };
    const auto says = [](const Work& work, std::string_view en, std::string_view de) {
        INFO(all_of(work));
        CHECK(std::ranges::any_of(work.points(),
                                  [&](const Point& p) { return p.text.en.ends_with(en) && p.text.de.ends_with(de); }));
    };
    says(*with_counts(R"({ "easy": 2, "normal": 60, "hard": 99 })"), "The goal asks for 60 (Normal), 99 (Hard).",
         "Das Ziel verlangt 60 (Normal), 99 (Schwer).");
    says(*with_counts(R"({ "easy": 50, "normal": 60, "hard": 99 })"),
         "The goal asks for 50 (Easy), 60 (Normal), 99 (Hard).",
         "Das Ziel verlangt 50 (Leicht), 60 (Normal), 99 (Schwer).");
    says(*with_counts(R"({ "easy": 2, "normal": 99, "hard": 99 })"), "The goal asks for 99 (Normal, Hard).",
         "Das Ziel verlangt 99 (Normal, Schwer).");
    says(*with_counts("99"), "The goal asks for 99.", "Das Ziel verlangt 99.");
}

TEST_CASE("check list: a goal and a text are called as the pages call them (#2921)", "[editor][showme]") {
    const auto base = new_work();
    const auto late = by_hand(*base, {set_value(node_at(*base, "map", {std::string{"goals"}, std::size_t{0}}),
                                                json(R"({ "id": "the_hold", "need": "required", "hold_turns": 20,
        "until_turn": { "easy": 60, "normal": 60, "hard": 4 },
        "when": { "is": "owns_systems", "who": "player", "count": 2 } })"))});
    INFO(all_of(*late));
    REQUIRE(late->points().size() == 1);
    const Words& goal = late->points().front().text;
    CHECK(goal.en.starts_with("\"the player holds 2 systems"));
    CHECK(goal.de.starts_with("\"der Spieler hält 2 Systeme"));
    CHECK(goal.en.find("the hold") == std::string::npos);

    const std::string scene = added(*base, StationKind::scene, "map");
    const Path page = node_at(*base, scene, {std::string{"steps"}, std::size_t{0}, std::string{"text"}});
    const std::string key = key_at(*base, page);
    const auto empty = by_hand(*base, {set_value(text_at(key), text_value(""))});
    INFO(all_of(*empty));
    const auto told = std::ranges::find_if(
        empty->points(), [](const Point& p) { return p.text.en.find("is empty") != std::string::npos; });
    REQUIRE(told != empty->points().end());
    CHECK(told->text.en.find(": page 1\" is empty") != std::string::npos);
    CHECK(told->text.de.find(": Seite 1\" ist leer") != std::string::npos);
    CHECK(told->text.en.find(key) == std::string::npos);
}

TEST_CASE("check list: a star that does not exist is one line, and its repair takes it away (#2922)",
          "[editor][showme]") {
    const auto base = new_work();
    Plan to = base->plan();
    auto task = new_task(Card::settle, to, base->galaxy(), false);
    REQUIRE(task.has_value());
    to.tasks = {*task};
    REQUIRE(base->change("settle", to).empty());
    const auto work =
        by_hand(*base, {set_value(node_at(*base, "map", {std::string{"places"}, std::size_t{0}, std::string{"star"}}),
                                  number_value(300))});
    INFO(all_of(*work));
    REQUIRE(work->points().size() == 1);
    const Point p = work->points().front();
    CHECK(p.text.en.find("cannot be settled") != std::string::npos);
    REQUIRE(p.repair == Point::Repair::plan);
    REQUIRE(work->repair("r", p).fault.en.empty());
    INFO(all_of(*work));
    CHECK(work->points().empty());
}

TEST_CASE("check list: a goal that speaks of a technology is called with its name (#2921)", "[editor][showme]") {
    const auto base = new_work();
    const auto work = by_hand(*base, {set_value(node_at(*base, "map", {std::string{"goals"}, std::size_t{0}}),
                                                json(R"({ "id": "learn", "need": "required", "hold_turns": 20,
        "until_turn": { "easy": 60, "normal": 60, "hard": 4 },
        "when": { "is": "technology", "who": "player", "number": 57 } })"))});
    const auto said = [&] {
        const auto p = std::ranges::find_if(work->points(), [](const Point& x) {
            return x.text.en.find("cannot be reached before") != std::string::npos;
        });
        REQUIRE(p != work->points().end());
        return p->text;
    };
    RuleNames names;
    names.data = [](SlotKind kind, int number) {
        return kind == SlotKind::technology && number == 57 ? std::string{"Socks"} : std::string{};
    };
    work->call_by(names);
    INFO(said().en << "\n" << said().de);
    CHECK(said().en.find("Socks") != std::string::npos);
    CHECK(said().de.find("Socks") != std::string::npos);
    CHECK(said().en.find("57") == std::string::npos);
}
