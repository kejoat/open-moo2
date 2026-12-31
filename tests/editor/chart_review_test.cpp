// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a review of the campaign's chart found (#1948), without its page: files written by hand in which something is
// missing or shared, ways with conditions, titles and texts of the author. And one truth: whatever is done to a story,
// the chart and the game's own reader agree whether it can be played.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

std::unique_ptr<Work> new_work(std::string_view language = "en") {
    auto work = Work::begin(language, test::unique_root("chart-review"), 100, test::made_up_look());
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
// Somebody has written these changes into the files by hand; the campaign is opened again.
std::unique_ptr<Work> by_hand(const Work& work, std::vector<Command> commands,
                              const Work::Look& look = test::made_up_look()) {
    Document document = work.document();
    const auto done = document.change("by hand", std::move(commands));
    INFO((done ? std::string{} : done.error().en));
    REQUIRE(done.has_value());
    const fs::path root = test::unique_root("chart-by-hand"), folder = work_folder(root) / "hand";
    for (const auto& [name, text] : document.files().files) {
        fs::create_directories((folder / name).parent_path());
        std::ofstream(folder / name, std::ios::binary) << text;
    }
    auto opened = Work::open(folder, root, look);
    REQUIRE(opened.has_value());
    return std::move(*opened);
}
std::string added(Work& work, StationKind kind, const std::string& station) {
    const Work::Did did = work.add_station("add", kind, station);
    INFO(did.fault.en);
    REQUIRE(did.fault.en.empty());
    return did.station;
}
bool plays(const Document& document) {
    return campaign::open_package(document.files()).has_value();
}
bool good(const std::vector<Point>& points) {
    return std::ranges::none_of(points, [](const Point& p) { return p.kind == Advice::Kind::stop; });
}
std::string text_at(const Document& document, const Path& at) {
    const JsonValue* v = document.find(at);
    return v != nullptr && v->is_string() ? v->string : std::string{};
}

}  // namespace

TEST_CASE("chart review: a campaign without a start is given one", "[editor][chart][review]") {
    const auto base = new_work();
    const auto work = by_hand(*base, {erase_value(main_at({std::string{"start"}}))});
    REQUIRE_FALSE(work->points().empty());
    CHECK(work->points().front().repair == Point::Repair::begin);
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK(work->points().empty());
    CHECK(plays(work->document()));
}

TEST_CASE("chart review: a campaign without stations refuses new ones in words", "[editor][chart][review]") {
    const auto base = new_work();
    for (const bool there : {false, true}) {
        const Path nodes = main_at({std::string{"nodes"}});
        const auto work = by_hand(*base, {there ? set_value(nodes, number_value(3)) : erase_value(nodes)});
        CHECK_FALSE(good(work->points()));
        for (const StationKind kind :
             {StationKind::map, StationKind::scene, StationKind::choice, StationKind::ending}) {
            CHECK_FALSE(work->add_station("a", kind, WayRef{}).fault.en.empty());
            CHECK_FALSE(work->add_station("a", kind, "map").fault.en.empty());
        }
        CHECK_FALSE(work->tell_story("s", Story::choice).fault.en.empty());
    }
}

TEST_CASE("chart review: a new way stands behind those with a condition", "[editor][chart][review]") {
    const auto base = new_work();
    const auto work = by_hand(
        *base, {insert_value(main_at({std::string{"variables"}}), json(R"([{ "id": "brave", "type": "flag" }])")),
                set_value(node_at(*base, "map", {std::string{"links"}}),
                          json(R"([{ "on": "won", "when": { "is": "flag", "variable": "brave" }, "to": "end" }])"))});
    CHECK_FALSE(good(work->points()));  // the reader: what if nobody was brave?
    const std::string other = added(*work, StationKind::ending, "map");
    const JsonValue* links = work->document().find(node_at(*work, "map", {std::string{"links"}}));
    REQUIRE(links != nullptr);
    REQUIRE(links->items.size() == 2);
    CHECK(links->items[0].find("when") != nullptr);
    CHECK(links->items[1].find("to")->string == other);
    CHECK(work->points().empty());
    CHECK(plays(work->document()));
}

TEST_CASE("chart review: another people is refused while a map by hand is made for the old one",
          "[editor][chart][review]") {
    const auto base = new_work();
    const std::string second = added(*base, StationKind::map, "map");
    const auto work = by_hand(
        *base, {set_value(node_at(*base, second, {std::string{"game"}}), json(R"({ "random_events": false })"))});
    REQUIRE(work->chart().find(second)->by_hand);
    REQUIRE(good(work->points()));
    Plan plan = work->plan();
    REQUIRE(plan.map == "map");
    plan.race = 2;
    const Words fault = work->change("race", plan);
    CHECK(fault.en.find(work->chart().find(second)->title) != std::string::npos);
    CHECK(fault.de.find(work->chart().find(second)->title) != std::string::npos);
    CHECK(fault.en.find("people") == std::string::npos);  // "race", as everywhere (#2081)
    CHECK(work->plan().race != 2);
    // Everything else on the first map goes on.
    plan = work->plan();
    plan.size = 1;
    CHECK(work->change("size", plan).empty());
}

TEST_CASE("chart review: galaxies are made with the campaign's own rules", "[editor][chart][review]") {
    std::vector<std::string> rules;
    const Work::Look look = [&](const Plan& plan, const std::string& said) -> Expected<GalaxyFacts, Words> {
        rules.push_back(said);
        GalaxyFacts out = test::made_up_galaxy(plan);
        out.fingerprint.back() = said.empty() ? 'a' : 'b';
        return out;
    };
    const auto base = new_work();
    const auto work = by_hand(
        *base,
        {set_value(main_at({std::string{"rules"}}), json(R"({ "preset": "none", "options": ["opt.galaxy.no_wormholes"],
                                                             "open": ["opt.galaxy.no_space_monsters"] })"))},
        look);
    const std::string second = added(*work, StationKind::map, "map");
    REQUIRE_FALSE(rules.empty());
    for (const std::string& said : rules) {
        CHECK(said.find("\"none\"") != std::string::npos);
        CHECK(said.find("opt.galaxy.no_wormholes") != std::string::npos);
        CHECK(said.find("no_space_monsters") == std::string::npos);  // that is asked at the start
    }
    CHECK(work->plan_of(second)->fingerprint.back() == 'b');
}

TEST_CASE("chart review: a ready-made story keeps the name an author has given to the map", "[editor][chart][review]") {
    for (std::size_t n = 0; n < kStories; ++n) {
        INFO("story " << n);
        const auto work = new_work();
        REQUIRE(work->type_title("t", "map", "The ring").empty());
        REQUIRE(work->tell_story("s", static_cast<Story>(n)).fault.en.empty());
        CHECK(work->chart().find("map")->title == "The ring");
    }
}

TEST_CASE("chart review: without the station between them a victory leads into no defeat", "[editor][chart][review]") {
    const auto work = new_work();
    const std::string second = added(*work, StationKind::map, "map");
    const std::string lost = added(*work, StationKind::ending, second);
    const auto remove = [&](const std::string& id) {
        REQUIRE(work->change_chart("r", [&](const ChartEdit& e) { return e.remove(id); }).fault.en.empty());
    };
    remove("end");
    remove(second);
    const ChartStation* map = work->chart().find("map");
    REQUIRE(map->ways.size() == 2);
    CHECK(map->ways[0].to.empty());
    CHECK_FALSE(good(work->points()));  // and the chart says so
    CHECK(work->chart().find(lost) != nullptr);

    // The same when the file names the defeat first.
    const auto base = new_work();
    const std::string middle = added(*base, StationKind::map, "map");
    const std::string sad = added(*base, StationKind::ending, middle);
    const auto hand = by_hand(*base, {move_value(node_at(*base, middle, {std::string{"links"}, std::size_t{0}}), 1)});
    REQUIRE(hand->chart().find(middle)->ways.front().to == sad);
    REQUIRE(hand->change_chart("r", [&](const ChartEdit& e) { return e.remove(middle); }).fault.en.empty());
    CHECK(hand->chart().find("map")->ways.front().to == "end");
}

TEST_CASE("chart review: a way with a condition stays open where only a defeat is left beside it (#2074)",
          "[editor][chart][review]") {
    const auto base = new_work();
    const std::string scene = added(*base, StationKind::scene, "map");
    const std::string sad = added(*base, StationKind::ending, "map");  // behind the defeat of the map
    REQUIRE_FALSE(base->chart().find(sad)->victory);
    const std::string hard = R"("when": { "is": "difficulty", "level": "hard" })";
    const auto links = [&](const std::string& text) {
        return by_hand(*base, {set_value(node_at(*base, scene, {std::string{"links"}}), json(text))});
    };
    const auto without_end = [](Work& work) {
        REQUIRE(work.change_chart("r", [](const ChartEdit& e) { return e.remove("end"); }).fault.en.empty());
    };
    const auto work = links("[{ " + hard + R"(, "to": "end" }, { "to": ")" + sad + "\" }]");
    REQUIRE(good(work->points()));
    without_end(*work);
    const ChartStation* s = work->chart().find(scene);
    REQUIRE(s->ways.size() == 2);
    CHECK(s->ways[0].open());
    CHECK_FALSE(s->ways[0].only_if.en.empty());
    CHECK(s->ways[1].to == sad);
    CHECK_FALSE(good(work->points()));
    CHECK_FALSE(plays(work->document()));
    // One press gives it an ending again, and the condition is still there.
    const Point p = work->points().front();
    REQUIRE(p.repair == Point::Repair::ending);
    REQUIRE(work->repair("r", p).fault.en.empty());
    CHECK(good(work->points()));
    CHECK(plays(work->document()));
    const ChartWay now = work->chart().find(scene)->ways[0];
    CHECK_FALSE(now.only_if.en.empty());
    CHECK(work->chart().find(now.to)->victory);
    // Where another victory is left beside it, the way goes as before.
    const auto other = links("[{ " + hard + R"(, "to": "end" }, { "to": ")" + sad + "\" }]");
    const std::string second = added(*other, StationKind::map, sad);
    without_end(*other);
    REQUIRE(other->chart().find(second) != nullptr);
    CHECK(other->chart().find(scene)->ways.size() == 1);
    // Two defeats behind the victory are the author's wish: one of them goes, and the story can still be played.
    const auto both = links("[{ " + hard + R"(, "to": "end" }, { "to": ")" + sad + "\" }]");
    REQUIRE(both->change_chart("d", [](const ChartEdit& e) { return e.set_victory("end", false); }).fault.en.empty());
    REQUIRE(good(both->points()));
    without_end(*both);
    CHECK(both->chart().find(scene)->ways.size() == 1);
    CHECK(good(both->points()));
    CHECK(plays(both->document()));
    // The story comes to the scene from a victory and from a defeat: the victory still keeps its way open.
    const auto mixed = links("[{ " + hard + R"(, "to": "end" }, { "to": ")" + sad + "\" }]");
    const std::vector<ChartWay> of_map = mixed->chart().find("map")->ways;
    const auto lost = std::ranges::find(of_map, WayKind::lost, &ChartWay::kind);
    REQUIRE(lost != of_map.end());
    const WayRef defeat{"map", static_cast<std::size_t>(lost - of_map.begin())};
    REQUIRE(mixed->change_chart("l", [&](const ChartEdit& e) { return e.lead(defeat, scene); }).fault.en.empty());
    without_end(*mixed);
    REQUIRE(mixed->chart().find(scene)->ways.size() == 2);
    CHECK(mixed->chart().find(scene)->ways[0].open());
    CHECK_FALSE(good(mixed->points()));
}

TEST_CASE("chart review: ways that cover every people need no other one", "[editor][chart][review]") {
    const auto base = new_work();
    const std::string other = added(*base, StationKind::ending, "map");
    // Two peoples can be chosen, and each has a way of its own.
    const auto race = [](int number, const std::string& to) {
        return R"({ "on": "won", "when": { "is": "chosen", "option": "race", "one_of": [)" + std::to_string(number) +
               R"(] }, "to": ")" + to + "\" }";
    };
    const auto work =
        by_hand(*base, {set_value(main_at({std::string{"player"}, std::string{"race"}}), json("[5, 6]")),
                        erase_value(node_at(*base, "map", {std::string{"galaxy"}, std::string{"fingerprint"}})),
                        set_value(node_at(*base, "map", {std::string{"links"}}),
                                  json("[" + race(5, "end") + ", " + race(6, other) + "]"))});
    const auto package = campaign::open_package(work->document().files());
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    CHECK(good(work->points()));
}

TEST_CASE("chart review: a text two maps share belongs to the other one, too", "[editor][chart][review]") {
    const auto base = new_work();
    const std::string second = added(*base, StationKind::map, "map");
    for (const std::string& map : {std::string{"map"}, second}) {
        REQUIRE(base->show_map(map));
        Plan plan = base->plan();
        plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
        plan.tasks.back().name = "Lantern";
        REQUIRE(base->change("s", plan).empty());
    }
    const auto places = [&](const Work& work, const std::string& map) {
        return node_at(work, map, {std::string{"places"}, std::size_t{0}, std::string{"name"}});
    };
    const auto briefing = [&](const Work& work, const std::string& map) {
        return node_at(work, map, {std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}});
    };
    const std::string name = text_at(base->document(), places(*base, "map"));
    const std::string words = text_at(base->document(), briefing(*base, "map"));
    REQUIRE_FALSE(name.empty());
    const auto shared = [&] {
        return by_hand(*base, {set_value(places(*base, second), text_value(name)),
                               set_value(briefing(*base, second), text_value(words))});
    };
    {
        INFO("the goal of one map goes");
        const auto work = shared();
        REQUIRE(work->show_map("map"));
        Plan plan = work->plan();
        plan.tasks.pop_back();
        REQUIRE(work->change("g", plan).empty());
        CHECK(work->plan_of(second)->tasks.back().name == "Lantern");
        CHECK(plays(work->document()));
    }
    {
        INFO("one map gets other words, typed and by a step");
        const auto work = shared();
        REQUIRE(work->show_map("map"));
        const std::string before = work->plan_of(second)->begin;
        const std::size_t steps = work->document().steps();
        REQUIRE(work->type(Work::Text::begin, "t", "M").empty());
        REQUIRE(work->type(Work::Text::begin, "t", "Mine").empty());
        REQUIRE(work->type(Work::Text::place, "t", "Beacon", work->plan().tasks.back().place).empty());
        work->finish_typing();
        CHECK(work->document().steps() == steps + 2);
        CHECK(work->plan().begin == "Mine");
        CHECK(work->plan().tasks.back().name == "Beacon");
        CHECK(work->plan_of(second)->begin == before);
        CHECK(work->plan_of(second)->tasks.back().name == "Lantern");
        CHECK(plays(work->document()));
        const auto again = shared();
        REQUIRE(again->show_map("map"));
        Plan plan = again->plan();
        plan.begin = "Mine";
        plan.tasks.back().name = "Beacon";
        REQUIRE(again->change("c", plan).empty());
        CHECK(again->plan() == plan);
        CHECK(again->plan_of(second)->begin == before);
        CHECK(again->plan_of(second)->tasks.back().name == "Lantern");
    }
    {
        INFO("the pages of two scenes");
        const auto made = new_work();
        const std::string one = added(*made, StationKind::scene, "map"), two = added(*made, StationKind::scene, one);
        const auto page = [&](const std::string& id) {
            return node_at(*made, id, {std::string{"steps"}, std::size_t{0}, std::string{"text"}});
        };
        const auto work = by_hand(*made, {set_value(page(two), text_value(text_at(made->document(), page(one))))});
        const auto words_of = [&](const std::string& id) { return page_of(work->document(), *work->chart().find(id)); };
        REQUIRE(work->type_text("t", words_of(one).named, "Only here.", own_question()).empty());
        CHECK(words_of(one).words == "Only here.");
        CHECK(words_of(two).words == own_page(StationKind::scene, true).en);
    }
}

TEST_CASE("chart review: a defeat that leads to a missing station is tried again", "[editor][chart][review]") {
    const auto base = new_work();
    const std::string lost = added(*base, StationKind::ending, "map");
    const auto spoilt = [&] {
        return by_hand(*base,
                       {set_value(node_at(*base, "map", {std::string{"links"}, std::size_t{1}, std::string{"to"}}),
                                  text_value("gone"))});
    };
    {
        const auto work = spoilt();
        REQUIRE_FALSE(good(work->points()));
        const auto did = work->change_chart("w", [&](const ChartEdit& e) { return e.lead({"map", 1}, {}); });
        CHECK(did.fault.en.empty());
        CHECK(good(work->points()));
        CHECK(plays(work->document()));
    }
    const auto work = spoilt();
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK(good(work->points()));
    CHECK(work->chart().find("map")->ways[1].to.empty());
}

TEST_CASE("chart review: no two stations are called the same by the program", "[editor][chart][review]") {
    for (const std::string_view language : {"en", "de"}) {
        const auto work = new_work(language);
        const std::string second = added(*work, StationKind::map, "map");
        const std::string third = added(*work, StationKind::map, second);
        REQUIRE(work->change_chart("r", [&](const ChartEdit& e) { return e.remove(second); }).fault.en.empty());
        const std::string next = added(*work, StationKind::map, third);
        CHECK(work->chart().find(next)->title != work->chart().find(third)->title);
    }
}

TEST_CASE("chart review: an ending is a defeat when only a defeat leads to it", "[editor][chart][review]") {
    const auto work = new_work();
    const auto scene = work->add_station("s", StationKind::scene, WayRef{"map", 1});
    REQUIRE(scene.fault.en.empty());
    const std::string sad = added(*work, StationKind::ending, scene.station);
    CHECK_FALSE(work->chart().find(sad)->victory);
    CHECK(page_of(work->document(), *work->chart().find(sad)).words == own_page(StationKind::ending, false).en);
    // Behind a map that is won after the defeat the story can still end well.
    const auto second = work->add_station("m", StationKind::map, WayRef{scene.station, 0});
    REQUIRE(second.fault.en.empty());
    const auto happy = work->add_station("e", StationKind::ending, WayRef{second.station, 0});
    REQUIRE(happy.fault.en.empty());
    CHECK(work->chart().find(happy.station)->victory);
}

TEST_CASE("chart review: a blank at the end of a star's name is told on every map", "[editor][chart][review]") {
    const auto base = new_work();
    const std::string second = added(*base, StationKind::map, "map");
    for (const std::string& map : {std::string{"map"}, second}) {
        INFO("on " << map);
        REQUIRE(base->show_map(map));
        Plan plan = base->plan();
        if (plan.tasks.back().card != Card::settle) {
            plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
            REQUIRE(base->change("s", plan).empty());
        }
        const std::string name = text_at(
            base->document(), node_at(*base, map, {std::string{"places"}, std::size_t{0}, std::string{"name"}}));
        const auto work = by_hand(*base, {set_value({std::string{"text/en.json"}, name}, text_value("Lantern "))});
        REQUIRE_FALSE(plays(work->document()));
        CHECK_FALSE(good(work->points()));
        CHECK(work->show_map("map"));
        CHECK(work->advice().kind == Advice::Kind::stop);  // the pages of the guide know it, too
        REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
        CHECK(good(work->points()));
        CHECK(plays(work->document()));
    }
}

TEST_CASE("chart review: a map put in after a defeat keeps victory and defeat apart", "[editor][chart][review]") {
    for (const bool on_ending : {false, true}) {
        INFO((on_ending ? "the ending is chosen" : "the way after the defeat is chosen"));
        const auto work = new_work();
        REQUIRE(work->tell_story("s", Story::last_stand).fault.en.empty());
        const ChartStation first = *work->chart().find("map");
        const std::string sad = first.ways[1].to, good_end = first.ways[0].to;
        REQUIRE_FALSE(work->chart().find(sad)->victory);
        const Work::Did did = on_ending ? work->add_station("m", StationKind::map, std::string_view{sad})
                                        : work->add_station("m", StationKind::map, WayRef{"map", 1});
        REQUIRE(did.fault.en.empty());
        CHECK(work->chart().find("map")->ways[0].to == good_end);
        CHECK(work->chart().find("map")->ways[1].to == did.station);
        const ChartStation* made = work->chart().find(did.station);
        REQUIRE(made->ways.size() == 2);
        CHECK(made->ways[0].to.empty());
        CHECK(made->ways[1].to == sad);
        // The victory is still open, and one press closes it with a good end.
        REQUIRE(work->points().front().repair == Point::Repair::ending);
        CHECK(work->points().front().way == WayRef{did.station, 0});
        REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
        CHECK(work->chart().find(work->chart().find(did.station)->ways[0].to)->victory);
        CHECK(good(work->points()));
        CHECK(plays(work->document()));
    }
}

TEST_CASE("chart review: without the map after a defeat the defeat leads into no victory", "[editor][chart][review]") {
    const auto base = new_work();
    const auto second = base->add_station("m", StationKind::map, WayRef{"map", 1});
    REQUIRE(second.fault.en.empty());
    REQUIRE(base->change_chart("w", [&](const ChartEdit& e) { return e.lead({second.station, 0}, "end"); })
                .fault.en.empty());
    const auto remove = [](Work& work, const std::string& id) {
        REQUIRE(work.change_chart("r", [&](const ChartEdit& e) { return e.remove(id); }).fault.en.empty());
    };
    {
        INFO("the map is tried again");
        const auto work = by_hand(*base, {});
        remove(*work, second.station);
        CHECK(work->chart().find("map")->ways[0].to == "end");
        CHECK(work->chart().find("map")->ways[1].to.empty());
        CHECK(good(work->points()));
    }
    {
        INFO("its own defeat takes the place");
        const auto work = by_hand(*base, {});
        const std::string sad = added(*work, StationKind::ending, second.station);
        REQUIRE_FALSE(work->chart().find(sad)->victory);
        remove(*work, second.station);
        CHECK(work->chart().find("map")->ways[1].to == sad);
        CHECK(good(work->points()));
    }
    {
        INFO("behind a scene the way stays open");
        const auto work = by_hand(*base, {});
        const auto scene = work->add_station("s", StationKind::scene, WayRef{"map", 1});
        REQUIRE(scene.fault.en.empty());
        remove(*work, second.station);
        CHECK(work->chart().find(scene.station)->ways[0].to.empty());
        CHECK_FALSE(good(work->points()));
    }
}

TEST_CASE("chart review: a map made for another galaxy is told and made anew", "[editor][chart][review]") {
    const Work::Look look = [](const Plan& plan, const std::string& said) -> Expected<GalaxyFacts, Words> {
        GalaxyFacts out = test::made_up_galaxy(plan);
        out.fingerprint.back() = said.empty() ? 'a' : 'b';
        return out;
    };
    auto begun = Work::begin("en", test::unique_root("chart-review"), 100, look);
    REQUIRE(begun.has_value());
    (void)added(**begun, StationKind::map, "map");
    const auto work =
        by_hand(**begun, {set_value(main_at({std::string{"rules"}}), json(R"({ "preset": "none" })"))}, look);
    while (work->look_at_next_map()) {
    }
    REQUIRE(plays(work->document()));  // the reader makes no galaxy, so it cannot know
    int told = 0;
    while (!good(work->points()) && told < 3) {
        const Point p = work->points().front();
        INFO(p.text.en << " on " << p.station);
        CHECK(p.text.en.find("another galaxy") != std::string::npos);
        CHECK(p.button.en == "Make it anew");
        REQUIRE(work->show_map(p.station));
        CHECK(work->advice().repaired.has_value());  // the pages of the guide have the button, too
        REQUIRE(work->repair("r", p).fault.en.empty());
        ++told;
    }
    CHECK(told == 2);
    for (const char* id : {"map", "map_2"}) {
        CHECK(work->plan_of(id)->fingerprint.back() == 'b');
    }
    CHECK(work->document().steps() == 2);
    // Of two kinds of fingerprints nobody can say whether they are of one galaxy.
    Plan plan = *work->plan_of("map");
    const GalaxyFacts facts = test::made_up_galaxy(plan);
    plan.fingerprint = std::string(64, 'c');
    const auto points = points_of(work->document(), work->chart(), {}, {plan}, [&](const Plan&) { return &facts; });
    CHECK(std::ranges::none_of(points, [](const Point& p) { return p.button.en == "Make it anew"; }));
}

TEST_CASE("chart review: a last way without a condition is offered as an ending", "[editor][chart][review]") {
    const auto base = new_work();
    const std::string scene = added(*base, StationKind::scene, "map");
    for (const std::string& id : {std::string{"map"}, scene}) {
        for (const std::string_view when :
             {R"("is": "flag", "variable": "brave")", R"("is": "chosen", "option": "race", "one_of": [3])"}) {
            INFO(id << " " << when);
            const std::string on = id == "map" ? R"("on": "won", )" : "", to = id == "map" ? scene : "end";
            const auto work = by_hand(
                *base,
                {insert_value(main_at({std::string{"variables"}}), json(R"([{ "id": "brave", "type": "flag" }])")),
                 set_value(node_at(*base, id, {std::string{"links"}}),
                           json("[{ " + on + "\"when\": { " + std::string{when} + " }, \"to\": \"" + to + "\" }]"))});
            REQUIRE_FALSE(plays(work->document()));
            const Point p = work->points().front();
            CHECK(p.repair == Point::Repair::ending);
            CHECK(p.button.en == "An ending");
            CHECK(p.text.en.find("not made with the editor") == std::string::npos);
            CHECK(p.way == WayRef{id, 1});
            REQUIRE(work->repair("r", p).fault.en.empty());
            CHECK(good(work->points()));
            CHECK(plays(work->document()));
        }
    }
}

TEST_CASE("chart review: a place called like its text shares nothing", "[editor][chart][review]") {
    const auto base = new_work();
    Plan plan = base->plan();
    plan.tasks.push_back(*new_task(Card::settle, plan, base->galaxy(), false));
    plan.tasks.back().name = "Lantern";
    REQUIRE(base->change("s", plan).empty());
    const std::string id = base->plan().tasks.back().place;
    const Path name = node_at(*base, "map", {std::string{"places"}, std::size_t{0}, std::string{"name"}});
    const auto work = by_hand(*base, {set_value({std::string{"text/en.json"}, id}, text_value("Lantern")),
                                      erase_value({std::string{"text/en.json"}, text_at(base->document(), name)}),
                                      set_value(name, text_value(id))});
    REQUIRE(good(work->points()));
    REQUIRE(work->type(Work::Text::place, "t", "Beacon", id).empty());
    work->finish_typing();
    CHECK(text_at(work->document(), name) == id);
    CHECK(text_at(work->document(), {std::string{"text/en.json"}, id}) == "Beacon");
}

// ---- one truth ------------------------------------------------------------------------------------------------------

namespace {

// Every place of a tree, with the kind of its value.
void places_of(const JsonValue& v, Path& here, std::vector<Path>& all) {
    if (here.size() > 1) {
        all.push_back(here);
    }
    for (std::size_t i = 0; i < v.items.size(); ++i) {
        here.emplace_back(i);
        places_of(v.items[i], here, all);
        here.pop_back();
    }
    for (const JsonMember& m : v.members) {
        here.emplace_back(m.key);
        places_of(m.value, here, all);
        here.pop_back();
    }
}

struct Begin {
    std::string name{};
    Document document;
};
std::vector<Begin> stories() {
    std::vector<Begin> out;
    for (std::size_t n = 0; n < kStories; ++n) {
        const auto work = new_work();
        REQUIRE(work->tell_story("s", static_cast<Story>(n)).fault.en.empty());
        out.push_back({"story " + std::to_string(n), work->document()});
    }
    for (const char* name : {"three-endings", "two-roads", "the-watch", "three-ways", "the-count", "one-map"}) {
        const auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / name);
        REQUIRE(files.has_value());
        auto document = Document::open(*files);
        REQUIRE(document.has_value());
        out.push_back({name, std::move(*document)});
    }
    return out;
}

// What Work asks after each step, without a folder.
struct Judged {
    Chart chart{};
    std::vector<Point> points{};     // without the galaxies: whether a star can be settled the reader does not know
    std::vector<Point> looked_at{};  // with them
    std::set<std::string> other{};   // the maps whose galaxy is not the one of the file
};
Judged judged(const Document& document) {
    Judged out{.chart = read_chart(document)};
    std::vector<Plan> plans;
    for (const ChartStation& s : out.chart.stations) {
        if (s.kind == StationKind::map && !s.by_hand) {
            plans.push_back(std::move(*read_plan(document, s.id)));
        }
    }
    const std::vector<Finding> found = document.check();
    out.points = points_of(document, out.chart, found, plans, [](const Plan&) { return nullptr; });
    std::map<std::string, GalaxyFacts> galaxies;
    for (const Plan& plan : plans) {
        constexpr std::size_t kMostHomes = 3;  // of opponents, in the made-up galaxy
        if (plan.rivals.size() <= kMostHomes) {
            const GalaxyFacts& made = galaxies.emplace(plan.map, test::made_up_galaxy(plan)).first->second;
            if (plan.fingerprint.starts_with("2-") && plan.fingerprint != made.fingerprint) {
                out.other.insert(plan.map);
            }
        }
    }
    out.looked_at = points_of(document, out.chart, found, plans, [&](const Plan& plan) {
        const auto at = galaxies.find(plan.map);
        return at != galaxies.end() ? &at->second : nullptr;
    });
    return out;
}

// By map and end how many of its ways lead a victory to nothing but defeats, or a defeat to nothing but victories.
std::map<std::pair<std::string, WayKind>, int> crossings(const Chart& chart) {
    const auto ends = [&](const std::string& to) {
        std::set<std::string> out, seen;
        std::vector<std::string> todo{to};
        while (!todo.empty()) {
            const std::string at = todo.back();
            todo.pop_back();
            const ChartStation* s = chart.find(at);
            if (s == nullptr || s->kind == StationKind::map || s->kind == StationKind::unknown) {
                out.insert("more");
            } else if (s->kind == StationKind::ending) {
                out.insert(s->victory ? "good" : "bad");
            } else if (seen.insert(at).second) {
                for (const ChartWay& w : s->ways) {
                    if (!w.spare) {
                        todo.push_back(w.to);
                    }
                }
            }
        }
        return out;
    };
    std::map<std::pair<std::string, WayKind>, int> out;
    for (const ChartStation& s : chart.stations) {
        for (const ChartWay& w : s.ways) {
            if (s.kind == StationKind::map && !w.to.empty() &&
                ((w.kind == WayKind::won && ends(w.to) == std::set<std::string>{"bad"}) ||
                 (w.kind == WayKind::lost && ends(w.to) == std::set<std::string>{"good"}))) {
                ++out[{s.id, w.kind}];
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("chart review: the chart and the game agree on every story, however it was changed",
          "[editor][chart][random]") {
    const std::vector<Begin> begins = stories();
    int refused = 0, accepted = 0, others = 0, covered = 0, repaired = 0;
    for (unsigned seed = 0; seed < 330; ++seed) {
        const Begin& begin = begins[seed % begins.size()];
        std::minstd_rand random(seed + 1);
        const auto pick = [&](std::size_t count) {
            return static_cast<std::size_t>(random()) % std::max<std::size_t>(count, 1);
        };
        Document document = begin.document;
        Judged now = judged(document);
        std::string did = "nothing";
        const auto check = [&](int step) {
            INFO(begin.name << ", seed " << seed << ", step " << step << ": " << did);
            const auto package = campaign::open_package(document.files());
            INFO((package ? std::string{"the game takes it"} : campaign::sentences_of(package.error())));
            INFO((now.points.empty() ? std::string{"no point"} : now.points.front().text.en));
            CHECK(package.has_value() == good(now.points));
            // With the galaxies: a map of another one is told with its repair, and nothing that is wrong gets lost.
            for (const std::string& map : now.other) {
                INFO("another galaxy: " << map);
                CHECK(std::ranges::any_of(now.looked_at, [&](const Point& p) {
                    return p.station == map && p.kind == Advice::Kind::stop && p.button.en == "Make it anew";
                }));
            }
            CHECK_FALSE((good(now.looked_at) && (!package || !now.other.empty())));
            others += now.other.empty() ? 0 : 1;
            ++(package ? accepted : refused);
        };
        check(-1);
        // What the chart offers the document takes: a refusal here is a mistake of the chart.
        const auto taken = [&](const ChangeResult& done) {
            INFO(begin.name << ", seed " << seed << ": " << did);
            INFO((done ? std::string{} : done.error().en));
            CHECK(done.has_value());
        };
        const auto carry_out = [&](const ChartResult& change) {
            if (change && !change->commands.empty()) {
                taken(document.change("step", change->commands));
            }
        };
        const NewMap new_map = [&](Card card) -> Expected<Document, Words> {
            Plan plan{.race = 5, .seed = static_cast<std::uint32_t>(pick(1000))};
            plan.title = plan.begin = plan.end = "-";
            plan.rivals.push_back({.id = "rival", .race = 10});
            const GalaxyFacts facts = test::made_up_galaxy(plan);
            plan.fingerprint = facts.fingerprint;
            plan.tasks.push_back(*new_task(card, plan, facts, false));
            return new_document(plan);
        };
        for (int step = 0; step < 14; ++step) {
            const std::vector<ChartStation>& all = now.chart.stations;
            const ChartEdit edit{document, now.chart};
            const std::string id = all.empty() ? std::string{"nobody"} : all[pick(all.size())].id;
            const std::string to = all.empty() ? std::string{"nobody"} : all[pick(all.size())].id;
            const ChartStation* s = now.chart.find(id);
            const WayRef way{pick(6) ? id : std::string{}, pick(s != nullptr ? s->ways.size() : 1)};
            const std::size_t what = pick(15);
            const auto crossed = crossings(now.chart);
            bool joins = false, slip = false;  // a station put in or taken out; something done by hand
            std::optional<Point> repair;
            did = std::to_string(what) + " at " + id + ", way " + std::to_string(way.way) + " to " + to;
            switch (what) {
                case 0:
                case 1: {
                    const auto kind = static_cast<StationKind>(pick(4));
                    const auto map =
                        kind == StationKind::map ? new_map(Card::hold) : Expected<Document, Words>{document};
                    REQUIRE(map.has_value());
                    joins = kind != StationKind::ending;  // one ending behind both is what the author asks for
                    carry_out(pick(3) ? edit.add(kind, way, std::nullopt, &*map) : edit.add_before(kind, id, &*map));
                    break;
                }
                case 2:
                    joins = true;  // also behind a scene with several ways of its own (#2074)
                    carry_out(edit.remove(id));
                    break;
                case 3:
                    carry_out(edit.lead(way, pick(4) ? to : std::string{}));
                    break;
                case 4:
                    carry_out(pick(2) ? edit.add_page(id) : edit.remove_page(id, 0));
                    break;
                case 5:
                    carry_out(pick(2) ? edit.add_answer(id) : edit.remove_answer(id, pick(3)));
                    break;
                case 6:
                    carry_out(edit.set_victory(id, pick(2) == 0));
                    break;
                case 7: {  // one of the repairs that are offered
                    std::vector<Point> offers;
                    std::ranges::copy_if(now.looked_at, std::back_inserter(offers),
                                         [](const Point& p) { return p.repair != Point::Repair::none; });
                    if (offers.empty()) {
                        break;
                    }
                    repair = offers[pick(offers.size())];
                    const Point* offer = &*repair;
                    did += ", repair: " + offer->text.en;
                    const WayRef at = offer->way.value_or(WayRef{});
                    switch (offer->repair) {
                        case Point::Repair::ending:
                            carry_out(edit.add(StationKind::ending, at));
                            break;
                        case Point::Repair::begin:
                            carry_out(edit.lead(at, offer->station));
                            break;
                        case Point::Repair::again:
                            carry_out(edit.lead(at, {}));
                            break;
                        case Point::Repair::remove:
                            carry_out(edit.remove(offer->station));
                            break;
                        case Point::Repair::plan:
                            REQUIRE(offer->plan.has_value());
                            taken(change_plan(document, "repair", *offer->plan));
                            break;
                        case Point::Repair::rule:
                            if (const auto made = RuleEdit{document, offer->station, nullptr}.remove(offer->at)) {
                                taken(document.change("repair", made->commands));
                            }
                            break;
                        case Point::Repair::blank:
                            taken(document.change(
                                "repair", {set_value({offer->file, offer->text_key},
                                                     text_value(trimmed(
                                                         document.find({offer->file, offer->text_key})->string)))}));
                            break;
                        case Point::Repair::none:
                            break;
                    }
                    break;
                }
                case 8: {  // a ready-made story in the place of this one
                    const auto map = std::ranges::find_if(
                        all, [](const ChartStation& x) { return x.kind == StationKind::map && !x.by_hand; });
                    if (auto made = make_story(document, static_cast<Story>(pick(kStories)),
                                               map != all.end() ? map->id : std::string{}, new_map)) {
                        taken(document.take("story", made->files()));
                    }
                    break;
                }
                case 9:
                    (void)document.undo();
                    break;
                default: {  // by hand: something is taken out, shared, given a condition or another target
                    std::vector<Path> places;
                    Path here{std::string{"campaign.json"}};
                    places_of(*document.find(here), here, places);
                    const Path& at = places[pick(places.size())];
                    const Path& from = places[pick(places.size())];
                    did += ", by hand at " + path_text(at);
                    slip = true;
                    const JsonValue* v = document.find(at);
                    if (what == 10) {
                        (void)document.change("hand", {erase_value(at)});
                    } else if (what == 11) {
                        (void)document.change("hand", {set_value(at, *document.find(from))});
                    } else if (what == 12 && v->is_string()) {
                        (void)document.change("hand", {set_value(at, text_value(pick(2) ? "gone" : ""))});
                    } else if (s != nullptr && what == 13 && pick(3) == 0) {
                        // The map belongs to another galaxy now.
                        Path seed_at{std::string{"campaign.json"}, std::string{"nodes"}, s->node, std::string{"galaxy"},
                                     std::string{"seed"}};
                        if (document.find(seed_at) != nullptr) {
                            (void)document.change("hand", {set_value(std::move(seed_at), number_value(4711))});
                        }
                    } else if (s != nullptr && what == 13 &&
                               (s->kind == StationKind::map || s->kind == StationKind::scene)) {
                        // Two ways with conditions that complete each other, or nearly; no other way is left.
                        const std::string a = !s->ways[0].to.empty() ? s->ways[0].to : to;
                        const std::string b = why_not(now.chart, {id, 0}, to) ? a : to;
                        const auto link = [&](int race, const std::string& target) {
                            return std::string{s->kind == StationKind::map ? R"({ "on": "won", )" : "{ "} +
                                   R"("when": { "is": "chosen", "option": "race", "one_of": [)" + std::to_string(race) +
                                   R"(] }, "to": ")" + target + "\" }";
                        };
                        std::vector<Command> hand{
                            set_value({std::string{"campaign.json"}, std::string{"player"}, std::string{"race"}},
                                      json("[5, 6]")),
                            set_value(
                                {std::string{"campaign.json"}, std::string{"nodes"}, s->node, std::string{"links"}},
                                json("[" + link(5, a) + ", " + link(pick(3) ? 6 : 7, b) + "]"))};
                        for (const ChartStation& m : all) {
                            Path mark{std::string{"campaign.json"}, std::string{"nodes"}, m.node, std::string{"galaxy"},
                                      std::string{"fingerprint"}};
                            if (document.find(mark) != nullptr) {
                                hand.push_back(erase_value(std::move(mark)));
                            }
                        }
                        if (document.change("hand", std::move(hand)) &&
                            campaign::open_package(document.files()).has_value()) {
                            ++covered;
                        }
                    } else if (s != nullptr) {
                        // A way of a station gets a condition.
                        const JsonValue ask =
                            json(pick(2) ? R"({ "is": "difficulty", "level": "hard" })"
                                         : R"({ "is": "chosen", "option": "race", "one_of": [2, 4] })");
                        if (way.way < s->ways.size() && !s->ways[way.way].at.empty() && way.station == id) {
                            Path when = s->ways[way.way].at;
                            when.emplace_back(std::string{s->kind == StationKind::choice ? "needs" : "when"});
                            (void)document.change("hand", {set_value(std::move(when), ask)});
                        }
                    }
                    break;
                }
            }
            const Judged before = std::exchange(now, judged(document));
            check(step);
            INFO(begin.name << ", seed " << seed << ", step " << step << ": " << did);
            if (joins) {
                for (const auto& [from, count] : crossings(now.chart)) {
                    const auto was = crossed.find(from);
                    INFO("victory and defeat lead into each other on " << from.first);
                    CHECK(count <= (was != crossed.end() ? was->second : 0));
                }
            }
            if (repair) {
                const auto same = [&](const Judged& at) {
                    return std::ranges::count_if(at.looked_at, [&](const Point& p) {
                        return p.station == repair->station && p.text.en == repair->text.en;
                    });
                };
                // By hand two stations can have one name, and a story several beginnings: then the next one is told.
                const JsonValue* nodes = document.find({std::string{"campaign.json"}, std::string{"nodes"}});
                const bool twins = nodes != nullptr && nodes->items.size() + 1 > before.chart.stations.size() &&
                                   repair->repair == Point::Repair::remove;
                const bool starts = repair->repair == Point::Repair::begin && before.chart.start.size() > 1;
                CHECK((twins || starts || same(now) < same(before)));
                ++repaired;
            }
            if (slip && pick(2) == 0 &&
                document.steps() > 0) {  // else the story stays broken, and hides the next fault
                (void)document.undo();
                now = judged(document);
                did += ", taken back";
                check(step);
            }
        }
    }
    // Both kinds are met often enough to say something.
    INFO(accepted << " can be played, " << refused << " cannot; " << others << " with a map of another galaxy, "
                  << covered << " with ways that complete each other, " << repaired << " repairs");
    CHECK(others > 100);
    CHECK(covered > 20);
    CHECK(repaired > 100);
    CHECK(accepted > 500);
    CHECK(refused > 500);
}
