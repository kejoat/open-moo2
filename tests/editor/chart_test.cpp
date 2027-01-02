// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chart of a campaign without its page (#1948): reading it, every step on it and back, ready-made stories, what is
// missing with its repair, and that nothing written by hand is lost. Whatever comes out goes through the game's reader.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../campaign/campaign_support.hpp"
#include "../test_tmp.hpp"
#include "kept_copies.hpp"
#include "made_up_galaxy.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/campaign/texts.hpp"
#include "openmoo2/core/json_write.hpp"
#include "openmoo2/editor/work.hpp"

using namespace openmoo2;
using namespace openmoo2::editor;
namespace fs = std::filesystem;

namespace {

std::unique_ptr<Work> new_work(const fs::path& folder = {}, std::string_view language = "en") {
    auto work = Work::begin(language, folder, 100, test::made_up_look());
    REQUIRE(work.has_value());
    return std::move(*work);
}
std::shared_ptr<const campaign::Package> played(const Work& work) {
    auto package = campaign::open_package(work.document().files());
    INFO((package ? std::string{} : campaign::sentences_of(package.error())));
    REQUIRE(package.has_value());
    return *package;
}
std::string bytes(const Document& document) {
    std::string out;
    for (const auto& [name, text] : document.files().files) {
        out += name + "\n" + text + "\n";
    }
    return out;
}
Document sample(const char* name) {
    const auto files = campaign::read_folder(fs::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format" / name);
    REQUIRE(files.has_value());
    auto document = Document::open(*files);
    REQUIRE(document.has_value());
    return std::move(*document);
}
std::string added(Work& work, StationKind kind, const std::string& station) {
    const Work::Did did = work.add_station("add", kind, station);
    INFO(did.fault.en);
    REQUIRE(did.fault.en.empty());
    return did.station;
}
// Where the ways of a station lead, as their titles.
std::vector<std::string> ways(const Work& work, const std::string& station) {
    std::vector<std::string> out;
    for (const ChartWay& w : work.chart().find(station)->ways) {
        out.push_back(w.to);
    }
    return out;
}
bool good(const Work& work) {
    return std::ranges::none_of(work.points(), [](const Point& p) { return p.kind == Advice::Kind::stop; });
}
void no_card_twice(const Chart& chart) {
    std::set<Cell> cells;
    for (const ChartStation& s : chart.stations) {
        INFO(s.id << " at " << s.cell.column << ", " << s.cell.row);
        CHECK(cells.insert(s.cell).second);
    }
}

}  // namespace

TEST_CASE("chart: one map and its ending, and a sample with everything", "[editor][chart]") {
    const auto work = new_work();
    CHECK(work->guide_shows_all());
    REQUIRE(work->chart().stations.size() == 2);
    CHECK(work->chart().start.front().to == "map");
    CHECK(ways(*work, "map") == std::vector<std::string>{"end", ""});
    CHECK_FALSE(work->chart().find("map")->by_hand);
    CHECK(work->points().empty());

    const Chart chart = read_chart(sample("three-endings"));
    CHECK(chart.stations.size() == 9);
    CHECK(chart.maps == 2);
    CHECK_FALSE(chart.by_hand);  // it remembers things, and events can do that (#2100)
    const ChartStation* crossing = chart.find("crossing");
    REQUIRE(crossing != nullptr);
    CHECK(crossing->kind == StationKind::choice);
    CHECK(crossing->by_hand);
    REQUIRE(crossing->ways.size() == 3);
    CHECK(crossing->ways[0].to == "dawn");
    CHECK(crossing->ways[1].only_if.en == "\"full chest\"");
    const ChartStation* dawn = chart.find("dawn");
    REQUIRE(dawn->ways.size() == 2);
    CHECK(dawn->ways[0].only_if.de == "\"trust\" ist 5 oder mehr");
    CHECK_FALSE(chart.find("night")->victory);
    CHECK(chart.find("storm")->cell == Cell{4, 2});  // where its author has put it
    CHECK(chart.find("letter")->pages == 3);
    no_card_twice(chart);
}

TEST_CASE("chart: a map without a goal is one line, in the words of the editor (#3018)", "[editor][chart]") {
    for (const std::string_view language : {"en", "de"}) {
        INFO(language);
        const auto work = new_work({}, language);
        Plan to = work->plan();
        to.tasks.clear();
        REQUIRE(work->change("a goal removed", to).empty());
        for (const Point& p : work->points()) {
            UNSCOPED_INFO(p.text.en);  // told when the number of lines is wrong
        }
        REQUIRE(work->points().size() == 1);
        const Point& only = work->points().front();
        CHECK(only.kind == Advice::Kind::stop);
        CHECK(only.text.en.starts_with("Nobody can win this map yet"));
        CHECK(only.text.de.starts_with("Diese Karte kann noch niemand gewinnen"));
    }
}

TEST_CASE("chart: a story with a choice and two endings, and back to one map", "[editor][chart]") {
    for (const std::string_view language : {"en", "de"}) {
        const auto work = new_work({}, language);
        const std::string before = bytes(work->document());
        const std::string choice = added(*work, StationKind::choice, "map");
        CHECK(ways(*work, "map") == std::vector<std::string>{choice, ""});
        CHECK(ways(*work, choice) == std::vector<std::string>{"end", "end"});  // whole at once
        CHECK(good(*work));
        const std::string second = added(*work, StationKind::ending, choice);
        CHECK(ways(*work, choice) == std::vector<std::string>{"end", second});
        const std::string lost = added(*work, StationKind::ending, "map");
        CHECK(ways(*work, "map") == std::vector<std::string>{choice, lost});
        CHECK_FALSE(work->chart().find(lost)->victory);
        CHECK(good(*work));
        const auto package = played(*work);
        CHECK(package->warnings.empty());
        CHECK(package->campaign.stations.size() == 5);
        no_card_twice(work->chart());
        // Every way is taken: a way has to be chosen for one more ending.
        CHECK_FALSE(work->add_station("add", StationKind::ending, "map").fault.en.empty());
        // Back by taking them out again; the guide shows it again.
        for (const std::string& id : {lost, second, choice}) {
            const auto did = work->change_chart("remove", [&](const ChartEdit& edit) { return edit.remove(id); });
            CHECK(did.fault.en.empty());
        }
        CHECK(work->guide_shows_all());
        CHECK(work->points().empty());
        const std::string words = *work->document().files().find(language == "de" ? "text/de.json" : "text/en.json");
        CHECK(words.find("choice") == std::string::npos);  // their texts went with them
        while (work->undo()) {
        }
        CHECK(bytes(work->document()) == before);
    }
}

TEST_CASE("chart: a new station stands inside the way, whatever its kind", "[editor][chart]") {
    for (const StationKind kind : {StationKind::map, StationKind::scene, StationKind::choice}) {
        INFO(kind_words(kind).en);
        const auto work = new_work();
        // Behind the map, before the ending, before everything.
        const std::string behind = added(*work, kind, "map");
        CHECK(ways(*work, "map").front() == behind);
        CHECK(ways(*work, behind).front() == "end");
        const std::string before = added(*work, kind, "end");
        CHECK(ways(*work, behind).front() == before);
        CHECK(ways(*work, before).front() == "end");
        const auto first = work->add_station("add", kind, WayRef{});
        REQUIRE(first.fault.en.empty());
        CHECK(work->chart().start.front().to == first.station);
        CHECK(ways(*work, first.station).front() == "map");
        CHECK(good(*work));
        no_card_twice(work->chart());
        const auto package = played(*work);
        CHECK(package->warnings.empty());
        CHECK(package->campaign.start == first.station);
        if (kind == StationKind::map) {  // each with a galaxy and an opponent of its own
            std::set<std::uint32_t> seeds;
            std::set<int> rivals;
            for (const ChartStation& s : work->chart().stations) {
                if (const Plan* plan = work->plan_of(s.id)) {
                    seeds.insert(plan->seed);
                    rivals.insert(plan->rivals.front().race);
                    CHECK_FALSE(plan->begin.empty());
                }
            }
            CHECK(seeds.size() == 4);
            CHECK(rivals.size() == 4);
        }
    }
}

TEST_CASE("chart: ways lead anywhere but in a circle", "[editor][chart]") {
    const auto work = new_work();
    const std::string scene = added(*work, StationKind::scene, "map");
    const std::string choice = added(*work, StationKind::choice, scene);
    const auto lead = [&](const WayRef& way, const std::string& to) {
        return work->change_chart("w", [&](const ChartEdit& edit) { return edit.lead(way, to); }).fault.en.empty();
    };
    CHECK_FALSE(lead({choice, 0}, "map"));
    CHECK_FALSE(lead({choice, 0}, choice));
    CHECK_FALSE(lead({choice, 0}, "nobody"));
    CHECK_FALSE(lead({}, ""));
    CHECK(lead({"map", 1}, choice));  // after a defeat the story goes on
    CHECK(ways(*work, "map") == std::vector<std::string>{scene, choice});
    CHECK(good(*work));
    CHECK(lead({"map", 1}, ""));  // and is tried again
    CHECK(ways(*work, "map") == std::vector<std::string>{scene, ""});
    CHECK(played(*work)->warnings.empty());
    CHECK(before(work->chart(), choice) == std::set<std::string, std::less<>>{"map", scene, choice});
}

TEST_CASE("chart: what is missing is said, and one press repairs it", "[editor][chart]") {
    const auto work = new_work();
    const std::string choice = added(*work, StationKind::choice, "map");
    const auto lead = [&](const WayRef& way, const std::string& to) {
        REQUIRE(work->change_chart("w", [&](const ChartEdit& edit) { return edit.lead(way, to); }).fault.en.empty());
    };
    // An answer, a map and a scene that lead nowhere.
    lead({choice, 1}, "");
    REQUIRE_FALSE(work->points().empty());
    CHECK(work->points().front().kind == Advice::Kind::stop);
    CHECK(work->points().front().station == choice);
    CHECK(work->points().front().text.en.find("We take another way.") != std::string::npos);
    CHECK_FALSE(campaign::open_package(work->document().files()).has_value());
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK(good(*work));
    (void)played(*work);
    REQUIRE(work->change_chart("x", [&](const ChartEdit& edit) { return edit.remove("end"); }).fault.en.empty());
    CHECK_FALSE(good(*work));
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK(good(*work));
    lead({"map", 0}, "");
    CHECK_FALSE(good(*work));
    // The sentences have titles, never ids or words of the file.
    REQUIRE(work->type_title("t", choice, "Whom to trust?").empty());
    for (const Point& p : work->points()) {
        INFO(p.text.en);
        CHECK(p.text.en.find("links") == std::string::npos);
        CHECK(p.text.en.find('_') == std::string::npos);
    }
    lead({"map", 0}, choice);
    // A station nobody comes to is taken out.
    const std::string scene = added(*work, StationKind::scene, "map");
    lead({"map", 0}, choice);
    REQUIRE(work->points().size() == 1);
    CHECK(work->points().front().kind == Advice::Kind::look);
    CHECK(work->points().front().station == scene);
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK(work->chart().find(scene) == nullptr);
    CHECK(work->points().empty());
    // A goal of a map that cannot come true.
    Plan plan = work->plan();
    plan.tasks.front().count = 60;
    REQUIRE(work->change("c", plan).empty());
    REQUIRE(work->points().size() == 1);
    CHECK(work->points().front().repair == Point::Repair::plan);
    REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
    CHECK(work->points().empty());
}

TEST_CASE("chart: every ready-made story can be played, and the first map stays", "[editor][chart][story]") {
    for (const std::string_view language : {"en", "de"}) {
        const auto work = new_work({}, language);
        Plan plan = work->plan();
        plan.begin = "My own words.";
        plan.tasks.front().count = 2;
        REQUIRE(work->change("c", plan).empty());
        for (std::size_t n = 0; n < kStories; ++n) {
            INFO("story " << n << " " << language);
            const std::string before = bytes(work->document());
            const std::size_t steps = work->document().steps();
            const Work::Did did = work->tell_story("story", static_cast<Story>(n));
            INFO(did.fault.en);
            REQUIRE(did.fault.en.empty());
            CHECK(work->document().steps() == steps + 1);
            CHECK(work->points().empty());
            const auto package = played(*work);
            CHECK(package->warnings.empty());
            no_card_twice(work->chart());
            const Plan* mine = work->plan_of("map");
            REQUIRE(mine != nullptr);
            CHECK(mine->begin == "My own words.");
            CHECK(mine->tasks.front().count == 2);
            // Every title once, so nobody mixes them up.
            std::set<std::string> titles;
            for (const ChartStation& s : work->chart().stations) {
                INFO(s.id);
                CHECK_FALSE(s.title.empty());
                CHECK(titles.insert(s.title).second);
            }
            constexpr std::array<std::size_t, kStories> kMaps{1, 2, 2, 3, 1}, kEndings{1, 1, 2, 1, 2};
            CHECK(work->chart().maps == kMaps[n]);
            CHECK(static_cast<std::size_t>(std::ranges::count(work->chart().stations, StationKind::ending,
                                                              &ChartStation::kind)) == kEndings[n]);
            REQUIRE(work->undo());
            CHECK(bytes(work->document()) == before);
            REQUIRE(work->redo());
        }
        // From the largest one straight back.
        REQUIRE(work->tell_story("story", Story::one_map).fault.en.empty());
        CHECK(work->guide_shows_all());
    }
}

TEST_CASE("chart: another people for the player keeps every map playable", "[editor][chart]") {
    const auto work = new_work();
    const std::string second = added(*work, StationKind::map, "map");
    const int rival = work->plan_of(second)->rivals.front().race;
    REQUIRE(work->show_map("map"));
    Plan plan = work->plan();
    REQUIRE(plan.map == "map");
    const std::string before = work->plan_of(second)->fingerprint;
    const int old = plan.race;
    plan.race = rival;  // the opponent of the other map
    REQUIRE(work->change("race", plan).empty());
    CHECK(work->plan_of(second)->rivals.front().race == old);
    CHECK(work->plan_of(second)->fingerprint != before);
    CHECK(work->plan_of(second)->fingerprint == test::made_up_galaxy(*work->plan_of(second)).fingerprint);
    CHECK(good(*work));
    (void)played(*work);
    REQUIRE(work->undo());  // one step
    CHECK(work->plan_of(second)->fingerprint == before);
    CHECK(work->plan().race == old);
}

TEST_CASE("chart: two maps can have places with the same name for the file", "[editor][chart]") {
    const auto work = new_work();
    const std::string second = added(*work, StationKind::map, "map");
    for (const std::string& map : {std::string{"map"}, second}) {
        REQUIRE(work->show_map(map));
        Plan plan = work->plan();
        plan.tasks.push_back(*new_task(Card::settle, plan, work->galaxy(), false));
        plan.tasks.back().name = map == "map" ? "First" : "Second";
        REQUIRE(work->change("s", plan).empty());
    }
    CHECK(work->plan_of("map")->tasks.back().name == "First");
    CHECK(work->plan_of(second)->tasks.back().name == "Second");
    (void)played(*work);
}

TEST_CASE("chart: titles, pages and answers are typed as one step each", "[editor][chart]") {
    const auto work = new_work();
    // The map shares its name with the campaign until it gets one of its own.
    const std::size_t steps = work->document().steps();
    for (const char* text : {"T", "Th", "The ring"}) {
        REQUIRE(work->type_title("t", "map", text).empty());
    }
    work->finish_typing();
    CHECK(work->document().steps() == steps + 1);
    CHECK(work->chart().find("map")->title == "The ring");
    CHECK(work->plan().title == own_title("en"));
    REQUIRE(work->undo());
    CHECK(work->chart().find("map")->title == own_title("en"));
    // A text that is left empty gets the program's words, in the same step.
    const std::string scene = added(*work, StationKind::scene, "map");
    const Path at = page_of(work->document(), *work->chart().find(scene)).named;
    REQUIRE(work->type_text("w", at, "", own_page(StationKind::scene, true)).empty());
    CHECK(page_of(work->document(), *work->chart().find(scene)).words.empty());
    work->finish_typing();
    CHECK(page_of(work->document(), *work->chart().find(scene)).words == own_page(StationKind::scene, true).en);
    // Pages.
    const auto change = [&](auto&& make) { return work->change_chart("p", make).fault.en.empty(); };
    CHECK_FALSE(change([&](const ChartEdit& e) { return e.remove_page(scene, 0); }));
    CHECK(change([&](const ChartEdit& e) { return e.add_page(scene); }));
    CHECK(work->chart().find(scene)->pages == 2);
    CHECK(change([&](const ChartEdit& e) { return e.remove_page(scene, 0); }));
    CHECK(work->chart().find(scene)->pages == 1);
    // Answers: two to six.
    const std::string choice = added(*work, StationKind::choice, scene);
    CHECK_FALSE(change([&](const ChartEdit& e) { return e.remove_answer(choice, 0); }));
    for (std::size_t n = kFewestAnswers; n < kMostAnswers; ++n) {
        CHECK(change([&](const ChartEdit& e) { return e.add_answer(choice); }));
    }
    CHECK_FALSE(change([&](const ChartEdit& e) { return e.add_answer(choice); }));
    CHECK(good(*work));
    CHECK(change([&](const ChartEdit& e) { return e.remove_answer(choice, 2); }));
    CHECK(work->chart().find(choice)->ways.size() == kMostAnswers - 1);
    CHECK(change([&](const ChartEdit& e) { return e.set_victory("end", false); }));
    CHECK_FALSE(work->chart().find("end")->victory);
    CHECK(played(*work)->warnings.empty());
}

// Whatever the author has written in the other answers stays, and UNDO brings back the one that went.
TEST_CASE("chart: exactly the chosen answer goes, with its words and its way (#2750)", "[editor][chart]") {
    const auto work = new_work();
    const std::string choice = added(*work, StationKind::choice, "map");
    const std::string second = added(*work, StationKind::ending, choice);
    std::vector<std::string> words, to;
    while (work->chart().find(choice)->ways.size() < 4) {
        REQUIRE(work->change_chart("more", [&](const ChartEdit& e) { return e.add_answer(choice); }).fault.empty());
    }
    for (std::size_t n = 0; n < 4; ++n) {
        Path text = work->chart().find(choice)->ways[n].at;
        text.emplace_back(std::string{"text"});
        words.push_back("My own answer " + std::to_string(n));
        REQUIRE(work->type_text("t", text, words.back(), {}).empty());
        work->finish_typing();
        to.push_back(n % 2 == 0 ? "end" : second);
        REQUIRE(work->change_chart("way", [&](const ChartEdit& e) { return e.lead({choice, n}, to.back()); })
                    .fault.empty());
    }
    const auto said = [&] {
        std::vector<std::string> out;
        for (const ChartWay& way : work->chart().find(choice)->ways) {
            out.push_back(way.name);
        }
        return out;
    };
    REQUIRE(said() == words);
    REQUIRE(ways(*work, choice) == to);
    const std::string before = bytes(work->document());
    for (std::size_t gone = 0; gone < words.size(); ++gone) {
        CAPTURE(gone);
        REQUIRE(work->change_chart("less", [&](const ChartEdit& e) { return e.remove_answer(choice, gone); })
                    .fault.empty());
        auto words_left = words, to_left = to;
        words_left.erase(words_left.begin() + static_cast<std::ptrdiff_t>(gone));
        to_left.erase(to_left.begin() + static_cast<std::ptrdiff_t>(gone));
        CHECK(said() == words_left);
        CHECK(ways(*work, choice) == to_left);
        CHECK(bytes(work->document()).find(words[gone]) == std::string::npos);  // in no file any more
        REQUIRE(work->undo());
        CHECK(bytes(work->document()) == before);
    }
}

TEST_CASE("chart: parts made by hand stay word for word through every step", "[editor][chart][review]") {
    for (const char* name : {"three-endings", "two-roads", "the-ledger", "the-watch", "three-ways", "the-count"}) {
        INFO(name);
        Document document = sample(name);
        const std::string before = bytes(document);
        const Chart chart = read_chart(document);
        // Everything is moved, joined and undone; what no page shows is the same in the file at any time.
        for (const ChartStation& s : chart.stations) {
            INFO(s.id);
            const ChartEdit edit{document, chart};
            const auto moved = edit.move(s.id, {50, 50});
            REQUIRE(moved.has_value());
            REQUIRE(document.change("m", moved->commands).has_value());
            const JsonValue* node = document.find({std::string{"campaign.json"}, std::string{"nodes"}, s.node});
            JsonValue old = *sample(name).find({std::string{"campaign.json"}, std::string{"nodes"}, s.node});
            JsonValue now = *node;
            for (JsonValue* v : {&old, &now}) {
                std::erase_if(v->members, [](const JsonMember& m) { return std::string_view{m.key} == "at"; });
            }
            CHECK(same_json(old, now));
            CHECK(campaign::open_package(document.files()).has_value());
            REQUIRE(document.undo());
            CHECK(bytes(document) == before);
            if (const auto removed = edit.remove(s.id)) {
                REQUIRE(document.change("r", removed->commands).has_value());
                CHECK(read_chart(document).stations.size() + 1 == chart.stations.size());
                REQUIRE(document.undo());
                CHECK(bytes(document) == before);
            }
        }
    }
}

TEST_CASE("chart: a condition keeps its words when its way gets another target", "[editor][chart][review]") {
    Document document = sample("three-endings");
    const Chart chart = read_chart(document);
    const auto change = ChartEdit{document, chart}.lead({"dawn", 0}, "tower");
    REQUIRE(change.has_value());
    REQUIRE(document.change("w", change->commands).has_value());
    const std::string text = document.file_text("campaign.json");
    CHECK(text.find("\"at_least\": 5 }, \"to\": \"tower\"") != std::string::npos);
}

TEST_CASE("chart: a campaign of several maps is opened, changed and saved", "[editor][chart]") {
    const fs::path root = test::unique_root("chart-save");
    const auto work = new_work(root);
    REQUIRE(work->tell_story("story", Story::choice).fault.en.empty());
    REQUIRE(work->save_now());
    auto again = Work::open(work->folder(), root, test::made_up_look());
    REQUIRE(again.has_value());
    CHECK_FALSE((*again)->guide_shows_all());
    CHECK((*again)->chart().stations.size() == work->chart().stations.size());
    CHECK(bytes((*again)->document()) == bytes(work->document()));
    CHECK((*again)->has_map());
    // Another program makes a story of it that was written by hand: it is taken, and undo brings the own one back.
    const Document other = sample("two-roads");
    for (const auto& [name, text] : other.files().files) {
        fs::create_directories((work->folder() / name).parent_path());
        std::ofstream(work->folder() / name, std::ios::binary) << text;
    }
    work->look_outside();
    REQUIRE(work->lamp() == Work::Lamp::outside);
    CHECK(test::answer(*work, true).empty());
    CHECK_FALSE(work->has_map());
    CHECK(work->chart().find("siege") != nullptr);
    CHECK(work->plan().title != "");
    REQUIRE(work->undo());
    CHECK(work->has_map());
    fs::remove_all(root);
}

TEST_CASE("chart: a map whose galaxy cannot be made is opened and can be put right", "[editor][chart][review]") {
    const fs::path root = test::unique_root("chart-no-galaxy");
    const auto work = new_work(root);
    const std::string second = added(*work, StationKind::map, "map");
    REQUIRE(work->save_now());
    const std::uint32_t bad = work->plan_of(second)->seed;
    const Work::Look look = [&](const Plan& plan, const std::string& /*rules*/) -> Expected<GalaxyFacts, Words> {
        if (plan.seed == bad) {
            return Unexpected<Words>{{"no such galaxy", "keine solche Galaxie"}};
        }
        return test::made_up_galaxy(plan);
    };
    auto again = Work::open(work->folder(), root, look);
    REQUIRE(again.has_value());
    Work& now = **again;
    for (int n = 0; n < 10; ++n) {
        (void)now.look_at_next_map();
    }
    CHECK_FALSE(now.look_at_next_map());  // asked once, not for ever
    CHECK(now.galaxy_of_map("map") != nullptr);
    CHECK(now.galaxy_of_map(second) == nullptr);
    REQUIRE(now.show_map(second));
    CHECK(now.galaxy().stars.empty());
    REQUIRE(now.another_galaxy("g", bad + 1).empty());
    CHECK_FALSE(now.galaxy().stars.empty());
    CHECK(now.points().empty());
    fs::remove_all(root);
}

TEST_CASE("chart: any steps in any order, then all of them back", "[editor][chart][random]") {
    for (unsigned seed = 0; seed < 12; ++seed) {
        INFO("seed " << seed);
        std::minstd_rand random(seed + 1);
        const auto pick = [&](std::size_t count) {
            return static_cast<std::size_t>(random()) % std::max<std::size_t>(count, 1);
        };
        const auto work = new_work();
        const std::string before = bytes(work->document());
        for (int n = 0; n < 60; ++n) {
            const std::vector<ChartStation>& all = work->chart().stations;
            const std::string id = all[pick(all.size())].id, to = all[pick(all.size())].id;
            const std::size_t way = pick(work->chart().find(id)->ways.size());
            const Cell cell{static_cast<int>(pick(8)), static_cast<int>(pick(5))};
            const auto kind = static_cast<StationKind>(pick(4));
            switch (pick(8)) {
                case 0:
                case 1:
                    (void)work->add_station("a", kind, id);
                    break;
                case 2:
                    (void)work->add_station("a", kind, WayRef{id, way}, cell);
                    break;
                case 3:
                    (void)work->change_chart("r", [&](const ChartEdit& e) { return e.remove(id); });
                    break;
                case 4:
                    (void)work->change_chart("w",
                                             [&](const ChartEdit& e) { return e.lead({id, way}, pick(4) ? to : ""); });
                    break;
                case 5:
                    (void)work->change_chart("m", [&](const ChartEdit& e) { return e.move(id, cell); });
                    break;
                case 6:
                    (void)work->change_chart(
                        "p", [&](const ChartEdit& e) { return pick(2) ? e.add_page(id) : e.add_answer(id); });
                    break;
                default:
                    if (!work->points().empty()) {
                        (void)work->repair("r", work->points().front());
                    }
                    break;
            }
            no_card_twice(work->chart());
            // The chart and the reader agree whether the campaign can be played.
            const bool playable = campaign::open_package(work->document().files()).has_value();
            INFO("step " << n);
            CHECK(playable == good(*work));
        }
        // Whatever is missing now, the repairs make it whole.
        for (int n = 0; n < 200 && !work->points().empty(); ++n) {
            REQUIRE(work->points().front().repair != Point::Repair::none);
            REQUIRE(work->repair("r", work->points().front()).fault.en.empty());
        }
        CHECK(work->points().empty());
        CHECK(played(*work)->warnings.empty());
        while (work->undo()) {
        }
        CHECK(bytes(work->document()) == before);
    }
}

TEST_CASE("chart: whether the player may stay on a won map, for all and for one (#2444)", "[editor][chart]") {
    const auto work = new_work();
    REQUIRE(work->tell_story("s", Story::two_maps).fault.en.empty());
    std::vector<std::string> maps;
    for (const ChartStation& s : work->chart().stations) {
        if (s.kind == StationKind::map) {
            maps.push_back(s.id);
        }
    }
    REQUIRE(maps.size() == 2);
    const auto set = [&](const std::string& station, bool allowed) {
        const auto did =
            work->change_chart("stay", [&](const ChartEdit& edit) { return edit.set_play_on(station, allowed); });
        CHECK(did.fault.en.empty());
    };
    const auto may = [&] {
        const Chart& c = work->chart();
        return std::vector<bool>{c.play_on, c.find(maps[0])->play_on, c.find(maps[1])->play_on};
    };
    const auto written = [&] {
        std::size_t count = 0;
        for (const auto& [name, text] : work->document().files().files) {
            for (std::size_t at = text.find("play_on"); at != std::string::npos; at = text.find("play_on", at + 1)) {
                ++count;
            }
        }
        return count;
    };
    CHECK(may() == std::vector<bool>{true, true, true});
    CHECK(written() == 0);
    set("", false);
    CHECK(may() == std::vector<bool>{false, false, false});
    set(maps[1], true);
    CHECK(may() == std::vector<bool>{false, false, true});
    CHECK(written() == 2);
    // The game reads it so, and the map does not count as one made by hand.
    const auto package = campaign::open_package(work->document().files());
    REQUIRE(package.has_value());
    CHECK_FALSE((*package)->campaign.play_on);
    CHECK((*package)->campaign.station(maps[1])->map.play_on == std::optional{true});
    CHECK_FALSE(work->chart().find(maps[1])->by_hand);
    set(maps[1], false);  // as the campaign says: no word of its own
    CHECK(written() == 1);
    set("", true);
    CHECK(written() == 0);
    CHECK(may() == std::vector<bool>{true, true, true});
    // Not for a station that is no map.
    const auto ending = std::ranges::find(work->chart().stations, StationKind::ending, &ChartStation::kind);
    REQUIRE(ending != work->chart().stations.end());
    const std::string end = ending->id;
    const auto did = work->change_chart("stay", [&](const ChartEdit& edit) { return edit.set_play_on(end, false); });
    CHECK_FALSE(did.fault.en.empty());
}

TEST_CASE("chart: medals, points, ranks and lines of one's own come and go, what a hand has written stays (#2929)",
          "[editor][chart]") {
    const auto work = new_work();
    REQUIRE(work->tell_story("s", Story::two_maps).fault.en.empty());
    std::string map, end;
    for (const ChartStation& s : work->chart().stations) {
        (s.kind == StationKind::map ? map : end) = s.id;
    }
    const auto files_before = work->document().files().files;
    const auto change = [&](const auto& step) {
        const auto did = work->change_chart("card", step);
        INFO(did.fault.en);
        CHECK(did.fault.en.empty());
    };
    const auto read = [&] {
        const auto package = campaign::open_package(work->document().files());
        INFO((package ? std::string{} : campaign::sentences_of(package.error())));
        REQUIRE(package.has_value());
        return *package;
    };
    using campaign::Level;
    change([&](const ChartEdit& e) { return e.set_medal(map, false, 60); });
    change([&](const ChartEdit& e) { return e.set_medal(map, true, 40); });
    change([&](const ChartEdit& e) { return e.set_points(end, 50); });
    change([&](const ChartEdit& e) { return e.toggle_ranks(); });
    change([&](const ChartEdit& e) { return e.toggle_line(map); });
    change([&](const ChartEdit& e) { return e.toggle_line(end); });
    CHECK(work->chart().find(map)->silver_turns == 60);
    CHECK(work->chart().find(map)->gold_turns == 40);
    CHECK(work->chart().find(end)->points == 50);
    CHECK(work->chart().ranks);
    CHECK_FALSE(work->chart().find(map)->by_hand);  // the guide and the other pages go on with such a map
    CHECK_FALSE(work->chart().find(end)->by_hand);
    {
        const auto package = read();
        const campaign::Campaign& c = package->campaign;
        CHECK(c.station(map)->map.silver_turns.at(Level::hard) == 60);
        CHECK(c.station(map)->map.gold_turns.at(Level::easy) == 40);
        CHECK(c.station(end)->ending.points.at(Level::normal) == 50);
        REQUIRE(c.ranks.size() == campaign::kMostRanks);
        CHECK(c.ranks.front().points == 0);
        CHECK(package->texts.find(c.ranks.back().name, "en") == "Admiral");
        CHECK(c.station(map)->map.result_lines.size() == 1);
        CHECK(c.station(end)->ending.card_lines.size() == 1);
    }
    change([&](const ChartEdit& e) { return e.set_medal(map, true, 0); });
    CHECK(work->chart().find(map)->silver_turns == 60);
    change([&](const ChartEdit& e) { return e.set_medal(map, false, 0); });
    change([&](const ChartEdit& e) { return e.set_points(end, 0); });
    change([&](const ChartEdit& e) { return e.toggle_ranks(); });
    change([&](const ChartEdit& e) { return e.toggle_line(map); });
    change([&](const ChartEdit& e) { return e.toggle_line(end); });
    CHECK(work->document().files().files == files_before);  // not a word of it is left, in no language

    // A number for each difficulty, several lines, one with a condition: this page does not touch them.
    const std::string folder = std::string{OPENMOO2_SOURCE_DIR} + "/docs/design/campaign-format/the-caravan";
    auto caravan = campaign::read_folder(folder);
    REQUIRE(caravan.has_value());
    for (auto& [name, text] : caravan->files) {
        if (const auto at = text.find("\"silver_turns\": 60"); at != std::string::npos) {
            text.replace(at, 18, "\"silver_turns\": { \"easy\": 9, \"normal\": 8, \"hard\": 7 }");
        }
    }
    const auto document = Document::open(*caravan);
    REQUIRE(document.has_value());
    const Chart chart = read_chart(*document);
    const ChartEdit edit(*document, chart);
    CHECK(chart.find("well")->silver_turns == kAwardByHand);
    CHECK(chart.find("well")->gold_turns == 40);
    CHECK(chart.find("well")->own_lines == OwnLines::one);
    CHECK(chart.find("sea")->own_lines == OwnLines::by_hand);
    CHECK_FALSE(edit.set_medal("well", false, 50).has_value());
    CHECK(edit.set_medal("well", true, 50).has_value());
    CHECK_FALSE(edit.toggle_line("sea").has_value());
    CHECK_FALSE(edit.set_points("well", 5).has_value());
    CHECK_FALSE(edit.set_medal("sea", true, 5).has_value());

    // The highest rank can be reached: of two maps that exclude each other only one counts.
    const auto story = Document::open(test::small_files(test::two_ways()));
    REQUIRE(story.has_value());
    const Chart ways = read_chart(*story);
    const auto ranks = ChartEdit(*story, ways).toggle_ranks();
    REQUIRE(ranks.has_value());
    const auto list = std::ranges::find_if(ranks->commands, [](const Command& c) {
        return c.at == Path{std::string{"campaign.json"}, std::string{"ranks"}};
    });
    REQUIRE(list != ranks->commands.end());
    const JsonValue* const most = list->value.items.back().find("points");
    REQUIRE(most != nullptr);
    CHECK(most->integer == 100 + 40 + 30 + 50);  // first, left, the good ending; not the 30 of the other map as well
}

TEST_CASE("chart: what comes along into a map is switched on and off, limits by hand stay (#2488)", "[editor][chart]") {
    const auto work = new_work();
    REQUIRE(work->tell_story("s", Story::two_maps).fault.en.empty());
    std::string second;
    for (const ChartStation& s : work->chart().stations) {
        second = s.kind == StationKind::map && s.behind_map ? s.id : second;
    }
    REQUIRE_FALSE(second.empty());
    // Nothing comes before the first one.
    CHECK(std::ranges::count_if(work->chart().stations, [](const ChartStation& s) {
              return s.kind == StationKind::map && !s.behind_map;
          }) == 1);
    const std::string before = work->document().file_text("campaign.json");
    const auto set = [&](bool all) {
        return work->change_chart("along", [&](const ChartEdit& edit) { return edit.set_bring(second, all); });
    };
    CHECK_FALSE(work->chart().find(second)->brings);
    CHECK(set(true).fault.en.empty());
    CHECK(work->chart().find(second)->brings);
    CHECK_FALSE(work->chart().find(second)->brings_part);
    CHECK_FALSE(work->chart().find(second)->by_hand);  // the guide can go on with the map
    const auto package = campaign::open_package(work->document().files());
    REQUIRE(package.has_value());
    const campaign::Bring& bring = (*package)->campaign.station(second)->map.bring;
    CHECK((bring.money && bring.technologies && bring.leaders));
    CHECK(campaign::fills_bag((*package)->campaign));
    const auto toggle = [&](bool designs) {
        return work->change_chart("fleet", [&](const ChartEdit& edit) { return edit.toggle_fleet(second, designs); });
    };
    REQUIRE(toggle(false).fault.en.empty());
    REQUIRE(toggle(true).fault.en.empty());
    REQUIRE(set(false).fault.en.empty());
    CHECK_FALSE(work->chart().find(second)->brings_part);
    const auto fleet = campaign::open_package(work->document().files());
    REQUIRE(fleet.has_value());
    const auto& only = (*fleet)->campaign.station(second)->map.bring;
    CHECK(only.ships);
    CHECK(only.designs);
    CHECK_FALSE(only.leaders);
    REQUIRE(toggle(true).fault.en.empty());
    REQUIRE(toggle(false).fault.en.empty());
    CHECK(work->document().file_text("campaign.json") == before);
    REQUIRE(set(true).fault.en.empty());
    CHECK(set(false).fault.en.empty());
    CHECK(work->document().file_text("campaign.json") == before);

    // What was written about the ships by hand comes back with the switch, but not behind another step: it could name a
    // design or a group that is gone since (#2525).
    {
        const std::string ours = R"({"choose":4,"max_hull":2,"at_least":0,"group":"veterans"})";
        const auto by_hand = parse_json(ours).value;
        REQUIRE(by_hand.has_value());
        REQUIRE(work->change_chart("hand", [&](const ChartEdit& e) { return e.toggle_fleet(second, false, &*by_hand); })
                    .fault.en.empty());
        const auto written = [&] {
            const auto now = campaign::open_package(work->document().files());
            REQUIRE(now.has_value());
            return (*now)->campaign.station(second)->map.bring.ships;
        };
        REQUIRE(written());
        const auto ours_again = [&] {
            const auto now = written();
            return now && now->max_hull == 2 && now->group == "veterans" &&
                   now->choose.at(campaign::Level::normal) == 4;
        };
        REQUIRE(work->toggle_fleet("off", second, false).fault.en.empty());
        CHECK_FALSE(written());
        CHECK(work->chart().find(second)->ships_off);  // the page keeps the switch for as long
        // A look at another map changes nothing (#2851).
        const auto other = std::ranges::find_if(work->chart().stations, [&](const ChartStation& s) {
            return s.kind == StationKind::map && s.id != second;
        });
        REQUIRE(other != work->chart().stations.end());
        for (const std::string& map : {std::string{other->id}, second}) {
            REQUIRE(work->show_map(map));
            CHECK(work->chart().find(second)->ships_off);
        }
        REQUIRE(work->toggle_fleet("on", second, false).fault.en.empty());
        CHECK(ours_again());
        REQUIRE(work->toggle_fleet("off", second, false).fault.en.empty());
        REQUIRE(work->toggle_fleet("plans", second, true).fault.en.empty());
        CHECK_FALSE(work->chart().find(second)->ships_off);
        REQUIRE(work->toggle_fleet("on", second, false).fault.en.empty());
        REQUIRE(written());
        CHECK(written()->group.empty());  // empty: all that fit
        // Undo brings every state back that was there.
        REQUIRE(work->undo());
        REQUIRE(work->undo());
        CHECK_FALSE(written());
        CHECK_FALSE(work->chart().find(second)->ships_off);
        REQUIRE(work->undo());
        CHECK(ours_again());
        REQUIRE(work->toggle_fleet("off", second, false).fault.en.empty());
        CHECK(work->document().file_text("campaign.json") == before);
    }

    // The limits of the money, the technologies and the leaders come back with their lamp, too (#2871).
    {
        const auto limits = parse_json(R"({"money":{"percent":50,"max":300},"leaders":{"choose":2}})").value;
        REQUIRE(limits.has_value());
        REQUIRE(work->change_chart("hand", [&](const ChartEdit& e) { return e.set_bring(second, true, &*limits); })
                    .fault.en.empty());
        const std::string with_limits = work->document().file_text("campaign.json");
        CHECK(work->chart().find(second)->brings_part);
        REQUIRE(work->toggle_bring("off", second).fault.en.empty());
        CHECK_FALSE(work->chart().find(second)->brings);
        CHECK(work->document().file_text("campaign.json") == before);
        REQUIRE(work->toggle_bring("on", second).fault.en.empty());
        CHECK(work->document().file_text("campaign.json") == with_limits);
        // Behind another step they are forgotten, as those of the ships.
        REQUIRE(work->toggle_bring("off", second).fault.en.empty());
        REQUIRE(work->toggle_fleet("plans", second, true).fault.en.empty());
        REQUIRE(work->toggle_fleet("plans", second, true).fault.en.empty());
        REQUIRE(work->toggle_bring("on", second).fault.en.empty());
        CHECK_FALSE(work->chart().find(second)->brings_part);
        REQUIRE(work->toggle_bring("off", second).fault.en.empty());
        CHECK(work->document().file_text("campaign.json") == before);
    }

    // Written by hand: shown as it is, and another change leaves it alone.
    CHECK(set(true).fault.en.empty());
    campaign::PackageFiles files = work->document().files();
    for (auto& [name, text] : files.files) {
        if (const std::size_t at = text.find("\"money\": {}"); at != std::string::npos) {
            text.replace(at, 11, "\"money\": { \"percent\": 50 }");
        }
    }
    const auto document = Document::open(files);
    REQUIRE(document.has_value());
    const Chart chart = read_chart(*document);
    CHECK(chart.find(second)->brings);
    CHECK(chart.find(second)->brings_part);
    // Not for a station that is no map.
    const auto ending = std::ranges::find(work->chart().stations, StationKind::ending, &ChartStation::kind);
    REQUIRE(ending != work->chart().stations.end());
    const std::string end = ending->id;
    CHECK_FALSE(
        work->change_chart("along", [&](const ChartEdit& edit) { return edit.set_bring(end, true); }).fault.en.empty());
}
