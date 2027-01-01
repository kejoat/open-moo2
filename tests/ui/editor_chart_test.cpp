// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The chart of the campaign editor (#1948) without game data: on a canvas of every width, stories built with the mouse
// alone and with the keys alone, and the lines between the cards. Pictures, room for the words and speed:
// editor_chart_data_test.cpp.
#include "openmoo2/ui/editor_chart.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "../../src/ui/src/chart_ways.hpp"
#include "../editor/text_bench.hpp"
#include "chart_table.hpp"
#include "lost_press.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/editor_rules.hpp"
#include "openmoo2/ui/key_help_screen.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui;
using namespace openmoo2::ui::chart_spot;

namespace {

constexpr std::array<render::Size, 14> kCanvases{{{640, 480},
                                                  {640, 600},
                                                  {854, 480},
                                                  {958, 540},
                                                  {960, 540},
                                                  {1024, 768},
                                                  {1280, 720},
                                                  {1366, 768},
                                                  {1598, 900},
                                                  {1600, 900},
                                                  {1720, 720},
                                                  {1920, 540},
                                                  {2560, 720},
                                                  {3840, 1080}}};

struct LargeBoxes {
    explicit LargeBoxes(bool on) {
        AccessSettings access;
        access.large_boxes = on;
        set_access_look(access);
    }
    ~LargeBoxes() { set_access_look({}); }
    LargeBoxes(const LargeBoxes&) = delete;
    LargeBoxes& operator=(const LargeBoxes&) = delete;
    LargeBoxes(LargeBoxes&&) = delete;
    LargeBoxes& operator=(LargeBoxes&&) = delete;
};

}  // namespace

TEST_CASE("editor, chart: every part has its place on every canvas", "[ui][editor][chart]") {
    for (const bool large : {false, true}) {
        const LargeBoxes boxes(large);
        for (const render::Size canvas : kCanvases) {
            Table t(canvas);
            REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
            const std::string choice = t.of_kind(StationKind::choice);
            while (t.work().chart().find(choice)->ways.size() < editor::kMostAnswers) {
                (void)t.work().change_chart("a", [&](const editor::ChartEdit& e) { return e.add_answer(choice); });
            }
            CHECK(t.fields.stack.picture_size() == canvas);
            const auto look = [&](const std::string& what) {
                const auto all = t.spots();
                for (std::size_t i = 0; i < all.size(); ++i) {
                    const render::Rect a = all[i].rect;
                    INFO("canvas " << canvas.w << " x " << canvas.h << (large ? ", larger" : "") << ", " << what
                                   << ", spot " << all[i].id << " at " << a.x << ", " << a.y << ", " << a.w << " x "
                                   << a.h);
                    CHECK(
                        (a.w > 0 && a.h > 0 && a.x >= 0 && a.y >= 0 && a.x + a.w <= canvas.w && a.y + a.h <= canvas.h));
                    for (std::size_t k = i + 1; k < all.size(); ++k) {
                        INFO("and " << all[k].id);
                        CHECK(apart(a, all[k].rect));
                    }
                }
            };
            for (const editor::ChartStation& s : std::vector(t.work().chart().stations)) {
                t.desk->place.chart.station = s.id;
                for (const auto tab : {ChartPlace::Tab::chart, ChartPlace::Tab::station, ChartPlace::Tab::campaign}) {
                    t.desk->place.chart.tab = tab;
                    look(s.id + ", tab " + std::to_string(static_cast<int>(tab)));
                }
            }
        }
    }
}

TEST_CASE("editor, chart: Tab reaches everything once and comes back", "[ui][editor][chart]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1920, 1080}}) {
        Table t(canvas);
        REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
        for (const StationKind kind :
             {StationKind::map, StationKind::scene, StationKind::choice, StationKind::ending}) {
            for (int part = 0; part < 3; ++part) {
                t.desk->place.chart.station = t.of_kind(kind);
                t.fields.key(Key::page_down);
                std::set<int> wanted, seen;
                for (const auto& s : t.spots()) {
                    if (s.enabled) {
                        wanted.insert(s.id);
                    }
                }
                const int first = t.focus();
                for (std::size_t n = 0; n < wanted.size(); ++n) {
                    INFO("canvas " << canvas.w << ", kind " << static_cast<int>(kind) << ", part " << part << ", at "
                                   << t.focus());
                    CHECK(seen.insert(t.focus()).second);
                    t.fields.key(Key::tab);
                }
                CHECK(seen == wanted);
                CHECK(t.focus() == first);
            }
        }
    }
}

TEST_CASE("editor, chart: a choice and two endings with the mouse alone", "[ui][editor][chart]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1600, 900}}) {
        for (const Language language : {Language::english, Language::german}) {
            INFO("canvas " << canvas.w);
            // From the first page of the guide.
            Table t(canvas, language, EditorPage::name);
            t.click(editor_spot::kStory);
            const bool narrow = canvas.w < kConsoleMiddle;
            t.click_card("map");
            t.click(kAdd + 2);
            const std::string choice = t.of_kind(StationKind::choice);
            CHECK(t.chart().station() == choice);
            CHECK(t.target("map", 0) == choice);
            t.click(kAdd + 3);
            const std::string second = t.of_kind(StationKind::ending, 1);
            CHECK(t.target(choice, 0) == "end");
            CHECK(t.target(choice, 1) == second);
            // One more map behind the first answer: press the way, then add.
            t.click_card(choice);
            if (narrow) {
                t.click(kPart + 1);
            }
            t.click(kWay);
            REQUIRE(t.chart().picking().has_value());
            t.click(kAdd);
            const std::string map = t.of_kind(StationKind::map, 1);
            CHECK(t.target(choice, 0) == map);
            CHECK(t.target(map, 0) == "end");
            // The defeat there leads to the second ending: press the way, then the station.
            if (narrow) {
                t.click(kPart + 1);
            }
            t.click(kWay + 1);
            t.click_card(second);
            CHECK_FALSE(t.chart().picking().has_value());
            CHECK(t.target(map, 1) == second);
            // Its words.
            if (narrow) {
                t.click(kPart);
            }
            t.click_card(second);
            if (narrow) {
                t.click(kPart + 1);
            }
            t.click(kStationTitle);
            t.fields.ctrl('a');
            t.fields.type("Alone");
            t.click(kPage);
            t.fields.ctrl('a');
            t.fields.type("Nobody came.");
            t.click(editor_spot::kShow);
            CHECK(t.shown == std::vector<std::string>{"Alone|Nobody came."});
            t.whole();
            t.click(editor_spot::kPlay);
            CHECK(t.played == 1);
            // Back: every step can be taken away with one key of the frame.
            for (int n = 0; n < 40 && t.spot(editor_spot::kUndo).enabled; ++n) {
                t.click(editor_spot::kUndo);
            }
            CHECK(t.work().chart().stations.size() == 2);
            CHECK(t.work().guide_shows_all());
            if (narrow && !t.has(kChart)) {
                t.click(editor_spot::kBack);
            }
            t.click(editor_spot::kBack);
            CHECK(t.page().page() == EditorPage::name);  // where it came from
        }
    }
}

TEST_CASE("editor, chart: the same with the keys alone", "[ui][editor][chart]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1600, 900}}) {
        INFO("canvas " << canvas.w);
        Table t(canvas, Language::english, EditorPage::name);
        t.press(editor_spot::kStory);
        const bool narrow = canvas.w < kConsoleMiddle;
        t.tab_to(kChart);
        t.walk_to("map");
        t.fields.type("c");
        const std::string choice = t.of_kind(StationKind::choice);
        CHECK(t.chart().station() == choice);
        t.fields.type("e");
        const std::string second = t.of_kind(StationKind::ending, 1);
        CHECK(t.target(choice, 1) == second);
        t.walk_to(choice);
        const auto to_station = [&] {
            if (narrow) {
                t.fields.key(Key::enter);  // the list opens a page over it
            }
        };
        to_station();
        t.press(kWay);
        REQUIRE(t.chart().picking().has_value());
        CHECK(t.focus() == kChart);
        t.fields.type("m");
        const std::string map = t.of_kind(StationKind::map, 1);
        CHECK(t.target(choice, 0) == map);
        CHECK(t.focus() == kChart);
        to_station();
        t.press(kWay + 1);
        t.walk_to(second);
        t.fields.key(Key::enter);
        CHECK(t.target(map, 1) == second);
        CHECK(t.focus() == kWay + 1);  // back where it began
        t.tab_to(kStationTitle);
        t.fields.type("Far away");
        CHECK(t.work().chart().find(map)->title == "Far away");
        // A pick that is given up changes nothing.
        t.press(kWay);
        t.fields.key(Key::escape);
        CHECK_FALSE(t.chart().picking().has_value());
        CHECK(t.target(map, 0) == "end");
        // Taken out again with Delete.
        if (narrow) {
            t.fields.key(Key::escape);
        }
        t.tab_to(kChart);
        t.walk_to(map);
        t.fields.key(Key::del);
        CHECK(t.work().chart().find(map) == nullptr);
        CHECK(t.target(choice, 0) == "end");
        t.whole();
        t.press(editor_spot::kPlay);
        CHECK(t.played == 1);
        for (int n = 0; n < 40 && !t.work().undo_name().empty(); ++n) {
            t.fields.ctrl('z');
        }
        CHECK(t.work().chart().stations.size() == 2);
        t.fields.ctrl('y');
        CHECK(t.work().chart().stations.size() == 3);
    }
}

TEST_CASE("editor, chart: every ready-made story by mouse and by keys", "[ui][editor][chart]") {
    for (const bool keys : {false, true}) {
        for (int n = 0; n < static_cast<int>(editor::kStories); ++n) {
            INFO("story " << n << ", keys " << keys);
            Table t(keys ? render::Size{640, 480} : render::Size{1280, 720});
            if (keys) {
                t.press(kPart + 2);
                t.press(kReadyStory + n);
            } else {
                t.click(kPart + 2);
                t.click(kReadyStory + n);
            }
            CHECK(t.work().chart().maps >= 1);
            CHECK(t.chart().status().starts_with("There it is"));
            t.whole();
        }
    }
}

TEST_CASE("editor, chart: cards, lines and new stations are dragged", "[ui][editor][chart]") {
    Table t({1600, 900});
    REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
    const std::string choice = t.of_kind(StationKind::choice), second = t.of_kind(StationKind::map, 1);
    // A line from its edge to another station.
    const auto from = t.chart().socket({choice, 1});
    REQUIRE(from.has_value());
    t.drag(*from, t.middle_of(second));
    CHECK(t.target(choice, 1) == second);
    // To one it comes from: refused with a sentence.
    const auto again = t.chart().socket({second, 0});
    REQUIRE(again.has_value());
    const std::string before = t.target(second, 0);
    t.drag(*again, t.middle_of("map"));
    CHECK(t.target(second, 0) == before);
    CHECK(t.chart().status().find("circle") != std::string::npos);
    // A card to a free place, and onto another one: they change places.
    const editor::Cell old = t.work().chart().find(second)->cell;
    const render::Point at = t.middle_of(second);
    t.drag(at, {at.x, at.y + 250});
    const editor::Cell now = t.work().chart().find(second)->cell;
    CHECK(now.column == old.column);
    CHECK(now.row > old.row);
    const editor::Cell of_map = t.work().chart().find("map")->cell;
    t.drag(t.middle_of(second), t.middle_of("map"));
    CHECK(t.work().chart().find(second)->cell == of_map);
    CHECK(t.work().chart().find("map")->cell == now);
    t.click(kArrange);
    // A new scene into a line, behind a card, and to a free place.
    const auto carry = [&](int id, render::Point to) {
        const render::Rect r = t.spot(id).rect;
        t.drag({r.x + r.w / 2, r.y + r.h / 2}, to);
    };
    const auto plate = t.chart().plate({"map", 0});
    REQUIRE(plate.has_value());
    const std::string after_map = t.target("map", 0);
    carry(kAdd + 1, {plate->x + plate->w / 2, plate->y + plate->h / 2});
    const std::string scene = t.target("map", 0);
    CHECK(scene != after_map);
    CHECK(t.target(scene, 0) == after_map);
    carry(kAdd + 1, t.middle_of(scene));
    CHECK(t.target(scene, 0) != after_map);
    const std::size_t count = t.work().chart().stations.size();
    const render::Rect area = t.spot(kChart).rect;
    carry(kAdd + 1, {area.x + 200, area.y + area.h - 60});
    CHECK(t.work().chart().stations.size() == count + 1);
    CHECK(t.work().points().size() <= 1);  // at most a station nobody comes to any more
    // Let go beside the chart it is no click and no new station.
    carry(kAdd + 1, {10, 10});
    CHECK(t.work().chart().stations.size() == count + 1);
}

TEST_CASE("editor, chart: the line at the bottom shows the place and repairs it", "[ui][editor][chart]") {
    for (const bool keys : {false, true}) {
        Table t({1280, 720});
        const auto press = [&](int id) { keys ? t.press(id) : t.click(id); };
        (void)t.work().change_chart("r", [](const editor::ChartEdit& e) { return e.remove("end"); });
        CHECK(t.chart().status().find("a way or an ending is missing") != std::string::npos);
        CHECK_FALSE(t.spot(editor_spot::kPlay).enabled);
        press(kShowMe);  // the way asks for its target at once
        REQUIRE(t.chart().picking() == WayRef{"map", 0});
        press(kShowMe);  // given up
        CHECK_FALSE(t.chart().picking().has_value());
        press(editor_spot::kRepair);
        CHECK(t.spot(editor_spot::kPlay).enabled);
        CHECK(t.chart().status() == "No mistake found.");
        t.whole();
    }
}

TEST_CASE("editor, chart: the pages of a map lead back to it", "[ui][editor][chart]") {
    Table t({1280, 720});
    t.click_card("map");
    t.fields.type("m");
    const std::string second = t.of_kind(StationKind::map, 1);
    for (int n = 0; n < 4; ++n) {
        for (const std::string& map : {std::string{"map"}, second}) {
            t.click_card(map);
            t.click(kMapPage + n);
            CHECK(t.work().plan().map == map);
            if (n == 2) {  // goals and events have a page of their own (#2100)
                auto* rules = dynamic_cast<MapRulesScreen*>(t.fields.stack.top());
                REQUIRE(rules != nullptr);
                CHECK(rules->where().station == map);
            } else {
                CHECK(t.page().page() == (n < 2 ? static_cast<EditorPage>(n + 1) : EditorPage::console));
            }
            t.fields.key(Key::escape);
            CHECK(t.chart().station() == map);
        }
    }
    // The words after the victory belong to a map only when it leads to an ending.
    t.click_card("map");
    t.click(kMapPage + 3);
    CHECK_FALSE(t.spot(editor_spot::kWhich + 1).enabled);
    t.fields.key(Key::escape);
    t.click_card(second);
    t.click(kMapPage + 3);
    CHECK(t.spot(editor_spot::kWhich + 1).enabled);
    t.fields.key(Key::escape);
    // Undo on a page until the map is gone: the chart shows the rest.
    for (const int page : {1, 2}) {
        t.click_card(second);
        t.click(kMapPage + page);
        for (int n = 0; n < 20 && dynamic_cast<ChartScreen*>(t.fields.stack.top()) == nullptr; ++n) {
            t.fields.ctrl('z');
        }
        CHECK(t.work().chart().find(second) == nullptr);
        CHECK(t.chart().station() == "map");
        for (int n = 0; n < 20; ++n) {
            t.fields.ctrl('y');
        }
        REQUIRE(t.work().chart().find(second) != nullptr);
    }
}

TEST_CASE("editor, chart: another canvas keeps what is typed and chosen in sight", "[ui][editor][chart]") {
    Table t({1600, 900});
    REQUIRE(t.work().tell_story("s", editor::Story::three_acts).fault.en.empty());
    const std::string scene = t.of_kind(StationKind::scene, 1);
    t.click_card(scene);
    t.click(kPage);
    t.fields.ctrl('a');
    t.fields.type("Half a sent");
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{3840, 1080}}) {
        t.fields.stack.set_canvas(canvas, {.now = true});
        INFO("canvas " << canvas.w);
        CHECK(t.focus() == kPage);
        CHECK(t.has(kPage));
        CHECK(t.chart().station() == scene);
        t.fields.type("e");
    }
    CHECK(editor::page_of(t.work().document(), *t.work().chart().find(scene)).words == "Half a senteee");
    // A way that is asked for, too.
    t.click(kWay);
    t.fields.stack.set_canvas({640, 480}, {.now = true});
    CHECK(t.chart().picking().has_value());
    CHECK(t.has(kChart));
}

TEST_CASE("editor, chart: leaving waits until it was said why a text was taken back (#2794)",
          "[ui][editor][chart][limits]") {
    Bench b;
    b.fill(kEn, 40, {words(kEn, b.key(b.begin()), "X")});
    Table t;
    t.desk->work = std::move(b.work);
    t.tab_to(kChart);
    REQUIRE(t.desk->work->type(editor::Work::Text::begin, "t", "").empty());
    t.fields.key(Key::escape);
    CHECK(t.left == 0);
    CHECK(t.chart().status().starts_with("The text says again what it said before"));
    t.fields.key(Key::escape);
    CHECK(t.left == 1);
}

TEST_CASE("editor, chart: leaving waits for the disk, as the guide does", "[ui][editor][chart][review]") {
    Table t;
    t.desk->work = [] {
        auto work = editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, made_up_look());
        REQUIRE(work.has_value());
        return std::move(*work);
    }();
    t.tab_to(kChart);
    t.fields.type("s");
    t.fields.key(Key::escape);
    CHECK(t.left == 0);
    CHECK(t.chart().status().starts_with("Not saved"));
    t.fields.key(Key::escape);
    CHECK(t.left == 1);
}

TEST_CASE("editor, chart: a text that is left empty gets words again, whatever is pressed next",
          "[ui][editor][chart][review]") {
    const std::vector<std::function<void(Table&)>> next{
        [](Table& t) { t.click(kWay); },      [](Table& t) { t.click(editor_spot::kShow); },
        [](Table& t) { t.click(kPageMore); }, [](Table& t) { t.click_card("map"); },
        [](Table& t) { t.click(kAdd + 2); },  [](Table& t) { t.click(editor_spot::kPlay); },
        [](Table& t) { t.click(kPart + 2); }, [](Table& t) { t.press(kPageLess - 1); }};
    for (std::size_t n = 0; n < next.size(); ++n) {
        INFO("press " << n);
        Table t({1280, 720});
        t.click_card("map");
        t.click(kAdd + 1);
        const std::string scene = t.of_kind(StationKind::scene);
        t.click(kPage);
        t.fields.ctrl('a');
        t.fields.key(Key::del);
        REQUIRE(editor::page_of(t.work().document(), *t.work().chart().find(scene)).words.empty());
        next[n](t);
        CHECK(editor::page_of(t.work().document(), *t.work().chart().find(scene)).words ==
              editor::own_page(StationKind::scene, true).en);
        t.whole();
    }
}

TEST_CASE("editor, chart: whatever is held when the window loses the focus is forgotten (#1507)",
          "[ui][editor][chart][lost-press]") {
    Table t({1280, 720});
    REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
    lost_press::More more;
    more.canvas = {1280, 720};
    more.grid = false;
    int acts = 0;
    more.acts = [&] { return acts + static_cast<int>(t.work().document().steps()); };
    more.shows = [](const Screen& screen) {
        const auto& chart = dynamic_cast<const ChartScreen&>(screen);
        const auto card = chart.card("map");
        return std::format("{} {} {} {}", chart.station(), chart.focus(), chart.picking().has_value(),
                           card ? card->x * 10000 + card->y : -1);
    };
    for (const EditorScreen::Spot& s : t.spots()) {
        if (s.id != kChart) {
            more.points.push_back({s.rect.x + s.rect.w / 2, s.rect.y + s.rect.h / 2});
        }
    }
    // A card, the edge a line is pulled from, a word on a line, and the empty sky.
    const std::string choice = t.of_kind(StationKind::choice);
    more.points.push_back(t.middle_of("map"));
    more.points.push_back(*t.chart().socket({choice, 1}));
    const render::Rect plate = *t.chart().plate({"map", 0});
    more.points.push_back({plate.x + 5, plate.y + 5});
    const render::Rect area = t.spot(kChart).rect;
    more.points.push_back({area.x + 60, area.y + area.h - 40});
    lost_press::check<ChartScreen>(
        [&] {
            t.desk->place = {.page = EditorPage::chart};
            t.desk->place.chart.station = choice;
            EditorHost host;
            host.play = host.leave = [&acts] {
                ++acts;
                return Transition::stay();
            };
            return std::make_unique<ChartScreen>(nullptr, nullptr, t.desk, Language::english, std::move(host));
        },
        more);
}

TEST_CASE("editor, chart: files changed outside are taken or kept, and nothing is lost",
          "[ui][editor][chart][review]") {
    for (const bool take : {true, false}) {
        INFO("taken: " << take);
        Table t({1280, 720});
        t.tab_to(kChart);
        t.fields.type("s");
        const std::string scene = t.of_kind(StationKind::scene);
        REQUIRE(t.work().save_now());
        // Another program writes a title; here one is typed at the same time.
        const std::filesystem::path file = t.work().folder() / "text" / "en.json";
        std::string text = t.work().document().file_text("text/en.json");
        const std::size_t at = text.find("\"Scene\"");
        REQUIRE(at != std::string::npos);
        text.replace(at, 7, "\"Theirs\"");
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
        t.tab_to(kStationTitle);
        t.fields.type("Mine");
        for (int n = 0; n < 5 * ScreenStack::kTicksPerSecond; ++n) {
            t.fields.stack.tick();
        }
        REQUIRE(t.work().lamp() == editor::Work::Lamp::outside);
        CHECK(t.chart().status().starts_with("There are two versions"));
        REQUIRE(t.work().question());
        t.desk->take_version = take;  // as the box answers
        t.fields.stack.tick();
        CHECK(t.work().chart().find(scene)->title == (take ? "Theirs" : "Mine"));
        CHECK(t.work().save_now());
        if (take) {  // the own one is one step back
            t.fields.ctrl('z');
            CHECK(t.work().chart().find(scene)->title == "Mine");
        }
        t.whole();
    }
}

TEST_CASE("editor, chart: a story written by hand is shown, and its parts are not changed", "[ui][editor][chart]") {
    Table t;
    const std::filesystem::path sample =
        std::filesystem::path(OPENMOO2_SOURCE_DIR) / "docs/design/campaign-format/three-endings";
    const std::filesystem::path folder = editor::work_folder(t.root) / "hand";
    std::filesystem::create_directories(folder / "text");
    for (const char* name : {"campaign.json", "text/en.json", "text/de.json"}) {
        std::filesystem::copy_file(sample / name, folder / name);
    }
    auto work = editor::Work::open(folder, t.root, made_up_look());
    REQUIRE(work.has_value());
    t.desk->work = std::move(*work);
    t.desk->place = {.page = EditorPage::chart};
    t.fields.key(Key::tab);
    t.click(kArrange);
    t.click_card("storm");
    CHECK_FALSE(t.has(kMapPage));  // no page of the guide for it
    CHECK(t.spot(kWay).label == "After the storm");
    t.click(kPart + 2);
    CHECK_FALSE(t.spot(kReadyStory + 1).enabled);  // it would throw them away
    const std::string text = t.work().document().file_text("campaign.json");
    CHECK(text.find("\"needs\": { \"is\": \"flag\", \"variable\": \"full_chest\" }") != std::string::npos);
    CHECK(campaign::open_package(t.work().document().files()).has_value());
}

TEST_CASE("editor, chart: a scene with many ways by hand has room, and the keys reach all of them",
          "[ui][editor][chart][review]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{960, 540}, render::Size{1280, 720}}) {
        INFO("canvas " << canvas.w);
        Table t(canvas);
        t.tab_to(kChart);
        t.fields.type("s");
        const std::string scene = t.of_kind(StationKind::scene);
        // Fifteen ways with a condition before the last one.
        campaign::PackageFiles files = t.work().document().files();
        const std::string last = "\"links\": [{ \"to\": \"end\" }]";
        for (auto& [name, text] : files.files) {
            if (const std::size_t at = text.find(last); at != std::string::npos) {
                std::string many = "\"links\": [";
                for (int n = 0; n < 15; ++n) {
                    many += R"({ "when": { "is": "difficulty", "level": "hard" }, "to": "end" }, )";
                }
                text.replace(at, last.size(), many + "{ \"to\": \"end\" }]");
            }
        }
        const std::filesystem::path folder = editor::work_folder(t.root) / "many";
        for (const auto& [name, text] : files.files) {
            std::filesystem::create_directories((folder / name).parent_path());
            std::ofstream(folder / name, std::ios::binary) << text;
        }
        auto work = editor::Work::open(folder, t.root, made_up_look());
        REQUIRE(work.has_value());
        t.desk->work = std::move(*work);
        REQUIRE(t.work().chart().find(scene)->ways.size() == 16);
        t.desk->place.chart = {.tab = ChartPlace::Tab::station, .station = scene};
        const auto all = t.spots();
        for (std::size_t i = 0; i < all.size(); ++i) {
            for (std::size_t k = i + 1; k < all.size(); ++k) {
                INFO(all[i].id << " and " << all[k].id);
                CHECK(apart(all[i].rect, all[k].rect));
            }
        }
        t.tab_to(kStationTitle);
        std::set<int> seen;
        for (int n = 0; n < 60; ++n) {
            t.fields.key(Key::tab);
            if (t.focus() >= kWay && t.focus() < kWay + 16) {
                CHECK(t.has(t.focus()));
                seen.insert(t.focus());
            }
        }
        CHECK(seen.size() == 16);
    }
}

TEST_CASE("editor, chart: a click into a long text stays at its line (#2571)", "[ui][editor][chart]") {
    Table t;
    t.tab_to(kChart);
    t.fields.type("s");
    const std::string scene = t.of_kind(StationKind::scene);
    const auto words = [&] { return editor::page_of(t.work().document(), *t.work().chart().find(scene)).words; };
    std::string text = "line 0";
    for (int n = 1; n < 60; ++n) {
        text += std::format("\nline {}", n);
    }
    REQUIRE(t.work()
                .type_text("t", editor::page_of(t.work().document(), *t.work().chart().find(scene)).named, text, {})
                .empty());
    t.work().finish_typing();
    t.click(kStationTitle);
    t.desk->place.chart.first_line = 0;
    const render::Rect area = t.spot(kPage).rect;
    t.fields.click({area.x + 4, area.y + 6});
    t.fields.type("X");
    CHECK(words().starts_with("Xline 0\n"));
    t.click(kStationTitle);
    t.tab_to(kPage);
    t.fields.type("Y");
    CHECK(words().ends_with("line 59Y"));
}

TEST_CASE("editor, chart: the list has no empty lines while stations are hidden above (#2575)", "[ui][editor][chart]") {
    Table t({640, 480});
    std::string last = "map";
    for (int n = 0; n < 30; ++n) {
        const auto did = t.work().add_station("a", StationKind::scene, last);
        REQUIRE(did.fault.empty());
        last = did.station;
    }
    REQUIRE(t.has(kChart));
    t.tab_to(kChart);
    for (int n = 0; n < 40; ++n) {
        t.fields.key(Key::down);
    }
    REQUIRE(t.desk->place.chart.scroll.y > 0);
    t.fields.stack.set_canvas({640, 1200}, {.now = true});
    t.fields.stack.tick();
    CHECK(t.desk->place.chart.scroll.y == 0);  // all of them have room
}

TEST_CASE("editor, chart: with several beginnings every button of the campaign's page has its place (#2579)",
          "[ui][editor][chart]") {
    for (const std::size_t starts : {std::size_t{2}, std::size_t{4}, std::size_t{6}}) {
        Table t({640, 480});
        campaign::PackageFiles files = t.work().document().files();
        const std::string one = "\"start\": \"map\"";
        std::string many = "\"start\": [";
        for (std::size_t n = 0; n + 1 < starts; ++n) {
            many += R"({ "when": { "is": "difficulty", "level": "hard" }, "to": "map" }, )";
        }
        many += "{ \"to\": \"map\" }]";
        for (auto& [name, text] : files.files) {
            if (const std::size_t at = text.find(one); at != std::string::npos) {
                text.replace(at, one.size(), many);
            }
        }
        const std::filesystem::path folder = editor::work_folder(t.root) / "starts";
        for (const auto& [name, text] : files.files) {
            std::filesystem::create_directories((folder / name).parent_path());
            std::ofstream(folder / name, std::ios::binary) << text;
        }
        auto work = editor::Work::open(folder, t.root, made_up_look());
        REQUIRE(work.has_value());
        t.desk->work = std::move(*work);
        REQUIRE(t.work().chart().start.size() == starts);
        for (const bool large : {false, true}) {
            const LargeBoxes boxes(large);
            for (const render::Size canvas : kCanvases) {
                INFO(starts << " beginnings, " << canvas.w << " x " << canvas.h << ", large " << large);
                t.fields.stack.set_canvas(canvas, {.now = true});
                t.desk->place.chart = {.tab = ChartPlace::Tab::campaign};
                const auto all = t.spots();
                REQUIRE(t.has(kPlayOn));
                // The metal around the button below the lamp stays off its words, too.
                constexpr std::int32_t kMetal = 6;
                CHECK(t.spot(kPlayOn).rect.y + t.spot(kPlayOn).rect.h + kMetal <= t.spot(kGuide).rect.y);
                CHECK(t.has(kStart));
                for (std::size_t i = 0; i < all.size(); ++i) {
                    for (std::size_t k = i + 1; k < all.size(); ++k) {
                        INFO(all[i].id << " and " << all[k].id);
                        CHECK(apart(all[i].rect, all[k].rect));
                    }
                }
            }
        }
    }
}

TEST_CASE("editor, chart: a station carried from its button is drawn where the pointer is (#2582)",
          "[ui][editor][chart]") {
    Table t;
    t.click_card("map");
    const render::Rect button = t.spot(kAdd).rect;
    t.fields.mouse(Type::mouse_down, {button.x + button.w / 2, button.y + button.h / 2});  // it did not move there
    CHECK_FALSE(t.chart().carried().has_value());
    const render::Point over = t.middle_of("map");
    t.fields.mouse(Type::mouse_move, over);
    REQUIRE(t.chart().carried().has_value());
    CHECK(*t.chart().carried() == over);
    t.fields.mouse(Type::mouse_move, {button.x + 4, button.y + 4});
    CHECK_FALSE(t.chart().carried().has_value());
}

// ---- the lines ------------------------------------------------------------------------------------------------------

TEST_CASE("chart: lines run round the cards, never through one", "[ui][editor][chart][ways]") {
    for (const editor::Story story : {editor::Story::choice, editor::Story::three_acts, editor::Story::last_stand}) {
        Table t;
        REQUIRE(t.work().tell_story("s", story).fault.en.empty());
        // Also after somebody has thrown the cards about.
        for (int turn = 0; turn < 12; ++turn) {
            const editor::Chart& chart = t.work().chart();
            for (const ChartDetail& detail : kChartDetails) {
                const ChartDrawing d = draw_chart(chart, detail);
                REQUIRE(d.cards.size() == chart.stations.size());
                std::size_t targets = 0;
                for (const editor::ChartStation& s : chart.stations) {
                    targets += static_cast<std::size_t>(
                        std::ranges::count_if(s.ways, [](const editor::ChartWay& w) { return !w.to.empty(); }));
                }
                CHECK(d.lines.size() == targets + 1);
                for (const ChartLine& line : d.lines) {
                    REQUIRE(line.corners.size() >= 2);
                    for (std::size_t i = 0; i + 1 < line.corners.size(); ++i) {
                        const render::Point a = line.corners[i], b = line.corners[i + 1];
                        INFO("turn " << turn << ", from " << line.way.station << " way " << line.way.way << ": " << a.x
                                     << ", " << a.y << " to " << b.x << ", " << b.y);
                        CHECK((a.x == b.x || a.y == b.y));
                        for (std::size_t c = 0; c < d.cards.size(); ++c) {
                            const render::Rect& r = d.cards[c];
                            const bool through = std::max(a.x, b.x) > r.x + 1 && std::min(a.x, b.x) < r.x + r.w - 1 &&
                                                 std::max(a.y, b.y) > r.y + 1 && std::min(a.y, b.y) < r.y + r.h - 1;
                            INFO("card " << chart.stations[c].id);
                            CHECK_FALSE(through);
                        }
                    }
                }
                // A point of a card belongs to its cell.
                for (std::size_t c = 0; c < d.cards.size(); ++c) {
                    const render::Rect& r = d.cards[c];
                    CHECK(d.cell_at({r.x + r.w / 2, r.y + r.h / 2}, detail) == chart.stations[c].cell);
                }
            }
            const std::string id = chart.stations[static_cast<std::size_t>(turn) % chart.stations.size()].id;
            (void)t.work().change_chart(
                "m", [&](const editor::ChartEdit& e) { return e.move(id, {turn * 5 % 7, turn * 3 % 5}); });
        }
    }
}

TEST_CASE("editor, chart: a double click does not leave with unsaved work (#2272)", "[ui][editor][chart][clicks]") {
    const bool warned = GENERATE(false, true);  // PLAY IT has warned before
    CAPTURE(warned);
    Table t;
    t.desk->work = [] {
        auto work = editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, made_up_look());
        REQUIRE(work.has_value());
        return std::move(*work);
    }();
    t.tab_to(kChart);
    t.fields.type("s");
    if (warned) {
        t.click(editor_spot::kPlay);
        REQUIRE(t.chart().status().starts_with("Not saved"));
        CHECK(t.played == 0);
    }
    const render::Rect back = t.spot(editor_spot::kBack).rect;
    const auto click = [&](int clicks) {
        InputEvent e;
        e.pos = {back.x + (back.w / 2), back.y + (back.h / 2)};
        e.button = MouseButton::left;
        e.clicks = clicks;
        for (const auto type :
             {InputEvent::Type::mouse_move, InputEvent::Type::mouse_down, InputEvent::Type::mouse_up}) {
            e.type = type;
            t.fields.stack.handle(e);
        }
    };
    click(1);
    CHECK(t.chart().status().starts_with("Not saved"));
    click(2);
    CHECK(t.left == 0);
    click(1);
    CHECK(t.left == 1);
}

TEST_CASE("editor, chart: the lamps for staying after the victory, by mouse and by keys (#2444)",
          "[ui][editor][chart]") {
    Table t({1600, 900});
    const std::string map = t.of_kind(StationKind::map);
    t.desk->place.chart.station = map;
    const auto may = [&] { return std::pair{t.work().chart().play_on, t.work().chart().find(map)->play_on}; };
    REQUIRE(t.spot(kPlayOn).on);
    REQUIRE(t.spot(kMapPlayOn).on);
    t.click(kPlayOn);
    CHECK(may() == std::pair{false, false});
    CHECK_FALSE(t.spot(kPlayOn).on);
    t.press(kMapPlayOn);
    CHECK(may() == std::pair{false, true});
    CHECK(t.chart().station() == map);
    t.press(kPlayOn);
    CHECK(may() == std::pair{true, true});
}

TEST_CASE("editor, chart: reserve two leaders and release each separately (#2543)", "[ui][editor][chart]") {
    for (const auto language : {Language::english, Language::german}) {
        for (const auto size : {render::Size{640, 480}, render::Size{1600, 900}}) {
            Table t(size, language);
            const auto map = t.of_kind(StationKind::map);
            t.desk->place.chart.station = map;
            if (t.has(kPart + 1)) {
                t.press(kPart + 1);
            }
            REQUIRE(t.chart().help_of(kMapReserve));
            CHECK_FALSE(t.spot(kMapReserve).on);
            t.click(kMapReserve);
            CHECK(t.spot(kMapReserve).on);
            t.press(kLeaderBefore);
            CHECK_FALSE(t.spot(kMapReserve).on);
            t.press(kMapReserve);
            CHECK(t.work().chart().find(map)->reserved_leaders == std::vector<int>{0, 66});
            t.click(kLeaderAfter);
            t.click(kMapReserve);
            CHECK(t.work().chart().find(map)->reserved_leaders == std::vector<int>{66});
            t.press(kLeaderBefore);
            t.press(kMapReserve);
            CHECK(t.work().chart().find(map)->reserved_leaders.empty());
            CHECK_FALSE(t.work().chart().find(map)->by_hand);
        }
    }
}

TEST_CASE("editor, chart: medals, points, a line and ranks by mouse and keys at every size (#2929)",
          "[ui][editor][chart]") {
    for (const auto language : {Language::english, Language::german}) {
        for (const auto size : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1600, 900}}) {
            CAPTURE(size.w, language == Language::german);
            Table t(size, language);
            const auto map = t.of_kind(StationKind::map), end = t.of_kind(StationKind::ending);
            const auto show = [&](const std::string& station, int part) {
                t.desk->place.chart.station = station;
                if (t.has(kPart + part)) {
                    t.press(kPart + part);
                }
            };
            show(map, 1);
            for (const int id : {kSilver, kGold, kOwnLine, kPoints, kRanks}) {
                CHECK(t.chart().help_of(id));
            }
            CHECK_FALSE(t.spot(kSilver + 1).enabled);  // nothing to make less
            t.click(kSilver);
            t.press(kGold);
            CHECK(t.work().chart().find(map)->silver_turns == 60);
            CHECK(t.work().chart().find(map)->gold_turns == 40);
            t.press(kSilver + 2);
            t.click(kGold + 1);
            CHECK(t.work().chart().find(map)->silver_turns == 65);
            CHECK(t.work().chart().find(map)->gold_turns == 35);
            t.press(kSilver);
            CHECK_FALSE(t.spot(kSilver).on);
            CHECK(t.spot(kGold).on);
            t.press(kOwnLine);
            CHECK(t.spot(kOwnLine).on);
            show(end, 1);
            t.press(kPoints);
            t.click(kPoints + 2);
            CHECK(t.work().chart().find(end)->points == 60);
            t.press(kOwnLine);
            CHECK(t.spot(kOwnLine).on);
            t.press(kOwnLine);
            CHECK_FALSE(t.spot(kOwnLine).on);
            show(end, 2);
            t.click(kRanks);
            CHECK(t.work().chart().ranks);
            t.press(kRanks);
            CHECK_FALSE(t.work().chart().ranks);
        }
    }
}

TEST_CASE("editor, chart: the help for bringing leaders explains the player's limit (#2524)", "[ui][editor][chart]") {
    for (const Language language : {Language::english, Language::german}) {
        Table t({640, 480}, language);
        const auto help = t.chart().help_of(kMapBring);
        REQUIRE(help);
        CHECK(help->second.find(R"("leaders": { "choose": 2 })") != std::string::npos);
        CHECK(help->second.find(language == Language::english ? "up to two" : "bis zu zwei") != std::string::npos);
    }
}

TEST_CASE("editor, chart: the lamp for what comes along stands on a map behind another one (#2488)",
          "[ui][editor][chart]") {
    for (const render::Size size : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1600, 900}}) {
        CAPTURE(size.w);
        Table t(size);
        REQUIRE(t.desk->work->tell_story("s", editor::Story::two_maps).fault.en.empty());
        std::string first, second;
        for (const editor::ChartStation& s : t.work().chart().stations) {
            if (s.kind == StationKind::map) {
                (s.behind_map ? second : first) = s.id;
            }
        }
        REQUIRE_FALSE((first.empty() || second.empty()));
        t.desk->place.chart.station = first;
        if (t.has(kPart + 1)) {  // in a small window the station has a page of its own
            t.press(kPart + 1);
        }
        CHECK(t.has(kMapPlayOn));
        CHECK_FALSE(t.has(kMapBring));
        // Ships that a hand has written into the first map: switched off, the lamp stays as long as it can bring them
        // back (#2525).
        CHECK_FALSE(t.has(kBringShips));
        REQUIRE(t.work().toggle_fleet("by hand", first, false).fault.empty());
        t.click(kBringShips);
        REQUIRE(t.has(kBringShips));
        CHECK_FALSE(t.spot(kBringShips).on);
        t.press(kBringShips);
        CHECK(t.spot(kBringShips).on);
        t.press(kBringShips);
        REQUIRE(t.work()
                    .change_chart("else", [&](const editor::ChartEdit& e) { return e.set_play_on(first, false); })
                    .fault.empty());
        CHECK_FALSE(t.has(kBringShips));
        t.desk->place.chart.station = second;
        CHECK_FALSE(t.spot(kMapBring).on);
        CHECK_FALSE(t.spot(kBringShips).on);
        CHECK_FALSE(t.spot(kBringDesigns).on);
        REQUIRE(t.chart().help_of(kBringShips));
        CHECK(t.chart().help_of(kBringShips)->second.find("max_hull") != std::string::npos);
        t.press(kBringShips);
        t.click(kBringDesigns);
        CHECK(t.spot(kBringShips).on);
        CHECK(t.spot(kBringDesigns).on);
        t.press(kMapBring);
        CHECK(t.spot(kMapBring).on);
        CHECK(t.work().chart().find(second)->brings);
        t.click(kMapBring);
        CHECK_FALSE(t.spot(kMapBring).on);
        CHECK(t.spot(kBringShips).on);
        CHECK(t.spot(kBringDesigns).on);
        t.click(kBringShips);
        CHECK_FALSE(t.spot(kBringShips).on);
        CHECK(t.spot(kBringDesigns).on);
        t.press(kBringDesigns);
        CHECK_FALSE(t.spot(kBringDesigns).on);
    }
}

TEST_CASE("editor: F1 lists the keys of the page that is open, and F5 is the editor's (#2446)",
          "[ui][editor][comforts]") {
    const ComfortFeatures on;
    const auto function = [](std::uint8_t number) {
        InputEvent e;
        e.type = InputEvent::Type::key_down;
        e.key = Key::function;
        e.number = number;
        return e;
    };
    const auto lists = [&](const Screen& screen, EditorKeys page) {
        const auto own = editor_keys_of(screen);
        CHECK(own.data() == editor_key_help(page).data());
        CHECK(own.size() <= kKeyHelpRows);
        CHECK(comfort_action(screen.name(), function(1), on) == ComfortAction::help);
        CHECK_FALSE(comfort_action(screen.name(), function(5), on));  // no "There is no game to save"
        for (const KeyHelp& line : own) {
            CHECK(line.english != "Colonies");
            CHECK_FALSE((line.keys_german.empty() || line.german.empty()));
        }
    };
    for (const EditorPage page :
         {EditorPage::name, EditorPage::who, EditorPage::galaxy, EditorPage::tasks, EditorPage::words}) {
        Table t({1280, 720}, Language::english, page);
        lists(*t.fields.stack.top(), EditorKeys::guide);
    }
    Table console({1280, 720}, Language::english, EditorPage::console);
    lists(*console.fields.stack.top(), EditorKeys::console);
    Table t({1280, 720});
    lists(t.chart(), EditorKeys::chart);
    t.fields.stack.handle(function(5));
    CHECK(t.played == 1);  // as the list says
    Table rules({1280, 720}, Language::english, EditorPage::rules);
    lists(*rules.fields.stack.top(), EditorKeys::rules);
    CHECK(editor_keys_of(KeyHelpScreen(nullptr, nullptr, on, Language::english)).empty());
}
