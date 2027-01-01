// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What a review of the chart's page found (#1948): presses near an edge and on answers that stand close together, the
// list after it was dragged, keys while the mouse holds something, what is asked for when its station goes, pages that
// are turned, and the warning before work is lost. No game data needed.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "chart_table.hpp"
#include "editor_desk.hpp"
#include "openmoo2/ui/access.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui;
using namespace openmoo2::ui::chart_spot;

namespace {

void grow_answers(Table& t, const std::string& choice, std::size_t count) {
    while (t.work().chart().find(choice)->ways.size() < count) {
        REQUIRE(t.work()
                    .change_chart("a", [&](const editor::ChartEdit& e) { return e.add_answer(choice); })
                    .fault.en.empty());
    }
}
// A campaign on a disk that takes nothing.
std::unique_ptr<editor::Work> without_disk() {
    auto work = editor::Work::begin("en", std::filesystem::path{std::string(4000, 'x')}, 1, made_up_look());
    REQUIRE(work.has_value());
    return std::move(*work);
}

}  // namespace

TEST_CASE("chart page review: a way of a choice asked for from the page Campaign", "[ui][editor][chart][review]") {
    for (const bool given_up : {false, true}) {
        Table t({1280, 720});
        REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
        t.click(kPart + 2);
        const std::string choice = t.of_kind(StationKind::choice);
        for (std::size_t way = 0; way < 2; ++way) {
            const auto plate = t.chart().plate({choice, way});
            REQUIRE(plate.has_value());
            t.fields.click({plate->x + plate->w / 2, plate->y + plate->h / 2});
            REQUIRE(t.chart().picking() == WayRef{choice, way});
            if (given_up) {
                t.fields.key(Key::escape);
            } else {
                t.click_card("end");
            }
            CHECK_FALSE(t.chart().picking().has_value());
        }
        t.click(kPart + 1);
        CHECK(t.has(kReply));
        CHECK(t.has(kWay));
        CHECK(t.has(kWay + 1));
    }
}

TEST_CASE("chart page review: a press near the edge keeps the picture still", "[ui][editor][chart][review]") {
    Table t({960, 540});
    // One scene after the other, far beyond the edge; then a row of them below.
    std::string last = "map";
    for (int n = 0; n < 12; ++n) {
        last = t.work().add_station("s", StationKind::scene, last).station;
    }
    t.desk->place.chart.detail = 2;
    t.desk->place.chart.station = "map";
    t.fields.stack.set_canvas({1000, 540}, {.now = true});
    t.fields.stack.set_canvas({960, 540}, {.now = true});
    const render::Rect area = t.spot(kChart).rect;
    // The last card whose middle is in sight, close to the edge.
    std::string edge;
    std::int32_t right = 0;
    for (const editor::ChartStation& s : t.work().chart().stations) {
        if (const auto r = t.chart().card(s.id); r && r->x + r->w / 2 > right) {
            right = r->x + r->w / 2;
            edge = s.id;
        }
    }
    REQUIRE(edge != "map");
    REQUIRE(t.chart().card(edge)->x + t.chart().card(edge)->w > area.x + area.w - 40);
    const render::Point at = t.middle_of(edge);
    const editor::Cell cell = t.work().chart().find(edge)->cell;
    const std::size_t steps = t.work().document().steps();
    t.fields.click(at);
    CHECK(t.chart().station() == edge);
    CHECK_FALSE(t.chart().picking().has_value());
    CHECK(t.middle_of(edge) == at);  // it stands where it was pressed
    // A short drag inside its own place moves nothing.
    t.desk->place.chart.station = "map";
    t.fields.drag(at, {at.x + 6, at.y});
    CHECK(t.work().chart().find(edge)->cell == cell);
    CHECK(t.work().document().steps() == steps);
}

TEST_CASE("chart page review: with six answers the one under the pointer is taken", "[ui][editor][chart][review]") {
    for (int detail = 0; detail < 4; ++detail) {
        for (std::size_t way = 0; way < editor::kMostAnswers; ++way) {
            INFO("cards of size " << detail << ", answer " << way);
            Table t({1600, 900});
            REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
            const std::string choice = t.of_kind(StationKind::choice), second = t.of_kind(StationKind::map, 1);
            grow_answers(t, choice, editor::kMostAnswers);
            for (std::size_t w = 0; w < editor::kMostAnswers; ++w) {
                (void)t.work().change_chart("w",
                                            [&](const editor::ChartEdit& e) { return e.lead({choice, w}, "end"); });
            }
            t.desk->place.chart.detail = detail;
            const auto from = t.chart().socket({choice, way});
            REQUIRE(from.has_value());
            t.drag(*from, t.middle_of(second));
            for (std::size_t w = 0; w < editor::kMostAnswers; ++w) {
                CHECK(t.target(choice, w) == (w == way ? second : "end"));
            }
        }
        // The word that lies on top is the one that is clicked.
        Table t({1600, 900});
        REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
        const std::string choice = t.of_kind(StationKind::choice);
        grow_answers(t, choice, editor::kMostAnswers);
        t.desk->place.chart.detail = detail;
        const auto plate = t.chart().plate({choice, editor::kMostAnswers - 1});
        REQUIRE(plate.has_value());
        t.fields.click({plate->x + plate->w / 2, plate->y + plate->h / 2});
        INFO("cards of size " << detail);
        CHECK(t.chart().picking() == WayRef{choice, editor::kMostAnswers - 1});
    }
}

TEST_CASE("chart page review: on the smallest cards no answer of a choice is taken by chance",
          "[ui][editor][chart][review]") {
    Table t({1600, 900});
    REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
    const std::string choice = t.of_kind(StationKind::choice), second = t.of_kind(StationKind::map, 1);
    grow_answers(t, choice, editor::kMostAnswers);
    t.desk->place.chart.detail = 4;
    const std::size_t steps = t.work().document().steps();
    for (std::size_t way = 0; way < editor::kMostAnswers; ++way) {
        INFO("answer " << way);
        const auto from = t.chart().socket({choice, way});
        REQUIRE(from.has_value());
        t.desk->place.chart.station = "map";
        t.fields.click(*from);
        CHECK(t.chart().station() == choice);
        CHECK_FALSE(t.chart().picking().has_value());
        t.desk->place.chart.station = "map";
        t.fields.drag(*from, t.middle_of(second));
        CHECK(t.chart().station() == choice);
        CHECK(t.work().document().steps() == steps);
    }
    // A map has one way for the victory and one for the defeat, far enough from each other.
    const auto won = t.chart().socket({second, 0});
    REQUIRE(won.has_value());
    t.fields.click(*won);
    CHECK(t.chart().picking() == WayRef{second, 0});
}

TEST_CASE("chart page review: a line of the list is hit where it is seen", "[ui][editor][chart][review]") {
    Table t({640, 480});
    std::string last = "map";
    for (int n = 0; n < 30; ++n) {
        last = t.work().add_station("s", StationKind::scene, last).station;
    }
    t.desk->place.chart.scroll = {};
    t.desk->place.chart.station = "map";
    const render::Rect area = t.spot(kChart).rect;
    const auto first = t.chart().card("map");
    REQUIRE(first.has_value());
    const std::int32_t pitch = first->h;
    // Dragged by half a line: the lines stand as before, and so does what a click hits.
    const render::Point grip{area.x + 100, area.y + 5 * pitch};
    t.drag(grip, {grip.x, grip.y - pitch / 2});
    t.fields.click({area.x + 100, area.y + pitch - 2});
    CHECK(t.chart().station() == "map");
    // To the very end: the last line is there, and below it is nothing.
    for (int n = 0; n < 6; ++n) {
        t.drag({area.x + 100, area.y + area.h - 5}, {area.x + 100, area.y + 5});
    }
    const auto end = t.chart().card("end");
    REQUIRE(end.has_value());
    CHECK((end->y - area.y) % pitch == 0);
    CHECK(end->y + end->h <= area.y + area.h);
    t.click_card("end");
    CHECK(t.chart().station() == "end");
    if (end->y + end->h + 2 < area.y + area.h) {
        const std::string before = t.chart().station();
        t.fields.click({area.x + 100, area.y + area.h - 1});
        CHECK(t.chart().station() == before);
    }
}

TEST_CASE("chart page review: while a way asks for its target nothing else goes", "[ui][editor][chart][review]") {
    const auto asked = [](Table& t, std::size_t way) {
        REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
        const std::string choice = t.of_kind(StationKind::choice);
        grow_answers(t, choice, 3);
        t.click_card(choice);
        t.click(kWay + static_cast<int>(way));
        REQUIRE(t.chart().picking().has_value());
        return choice;
    };
    {
        INFO("Delete, with another station lit");
        Table t({1280, 720});
        const std::string choice = asked(t, 0);
        const std::size_t count = t.work().chart().stations.size();
        t.walk_to("end");
        t.fields.key(Key::del);
        CHECK(t.work().chart().stations.size() == count);
        CHECK(t.chart().picking() == WayRef{choice, 0});
        CHECK_FALSE(t.spot(editor_spot::kRemoveTask).enabled);
    }
    {
        INFO("an answer that goes");
        Table t({1280, 720});
        const std::string choice = asked(t, 1);
        t.desk->place.chart.answer = 0;
        const std::string third = t.target(choice, 2);
        t.click(kAnswerLess);
        CHECK_FALSE(t.chart().picking().has_value());
        t.click_card("end");
        CHECK(t.target(choice, 1) == third);
    }
    {
        INFO("a ready-made story");
        Table t({1600, 900});
        (void)asked(t, 1);
        t.click(kReadyStory + 1);
        CHECK_FALSE(t.chart().picking().has_value());
    }
    {
        INFO("files from outside");
        Table t({1280, 720});
        (void)asked(t, 1);
        REQUIRE(t.work().save_now());
        std::filesystem::path file = t.work().folder() / "text" / "en.json";
        std::ofstream(file, std::ios::binary | std::ios::app) << "\n";
        t.desk->work->look_outside();
        REQUIRE(t.desk->work->question());
        t.desk->take_version = true;
        t.fields.stack.tick();
        CHECK_FALSE(t.chart().picking().has_value());
    }
}

TEST_CASE("chart page review: a page that is turned is a text of its own", "[ui][editor][chart][review]") {
    const auto page = [](Table& t, const std::string& scene, std::size_t number) {
        return editor::page_of(t.work().document(), *t.work().chart().find(scene), number).words;
    };
    const auto two_pages = [](Table& t) {
        t.click_card("map");
        t.click(kAdd + 1);
        t.click(kPageMore);
        t.click(kPageBefore);
        return t.of_kind(StationKind::scene);
    };
    {
        INFO("the marking of the page before");
        Table t({1280, 720});
        const std::string scene = two_pages(t);
        const std::string second = page(t, scene, 1);
        t.click(kPage);
        t.fields.ctrl('a');
        t.click(kPageAfter);
        t.fields.type("X");
        CHECK(page(t, scene, 1) == second + "X");
        CHECK(page(t, scene, 0) == second);
    }
    {
        INFO("an empty page before");
        Table t({1280, 720});
        const std::string scene = two_pages(t);
        t.click(kPage);
        t.fields.ctrl('a');
        t.fields.key(Key::del);
        t.click(kPageAfter);
        t.fields.type("X");
        CHECK(page(t, scene, 0) == editor::own_page(StationKind::scene, true).en);
        t.whole();
    }
    {
        INFO("a long page that goes");
        Table t({1280, 720});
        (void)two_pages(t);
        t.click(kPageAfter);
        t.click(kPage);
        for (int n = 0; n < 60; ++n) {
            t.fields.key(Key::enter);
        }
        REQUIRE(t.desk->place.chart.first_line > 0);
        t.click(kPageLess);
        CHECK(t.desk->place.chart.first_line == 0);
    }
}

TEST_CASE("chart page review: Escape while something is dragged only lets go", "[ui][editor][chart][review]") {
    enum class Grip : std::uint8_t { line, card, sky, button };
    for (const Grip grip : {Grip::line, Grip::card, Grip::sky, Grip::button}) {
        INFO("what is held: " << static_cast<int>(grip));
        Table t({1600, 900});
        REQUIRE(t.work().tell_story("s", editor::Story::choice).fault.en.empty());
        const std::string choice = t.of_kind(StationKind::choice);
        const std::size_t steps = t.work().document().steps();
        const render::Rect area = t.spot(kChart).rect, add = t.spot(kAdd).rect;
        const render::Point from = grip == Grip::line   ? *t.chart().socket({choice, 1})
                                   : grip == Grip::card ? t.middle_of(choice)
                                   : grip == Grip::sky  ? render::Point{area.x + 60, area.y + area.h - 40}
                                                        : render::Point{add.x + 5, add.y + 5};
        const render::Point to = t.middle_of("map");
        t.fields.mouse(Type::mouse_down, from);
        t.fields.mouse(Type::mouse_move, {to.x, to.y + 40});
        // Letters and Undo wait as long as the button is held.
        t.fields.type("s");
        t.fields.ctrl('z');
        t.fields.key(Key::del);
        CHECK(t.work().document().steps() == steps);
        t.fields.key(Key::escape);
        CHECK(t.left == 0);
        REQUIRE(dynamic_cast<ChartScreen*>(t.fields.stack.top()) != nullptr);
        t.fields.mouse(Type::mouse_move, to);
        t.fields.mouse(Type::mouse_up, to);
        CHECK(t.work().document().steps() == steps);
        CHECK_FALSE(t.chart().picking().has_value());
    }
}

TEST_CASE("chart page review: SHOW ME and F8 lead to what can be seen", "[ui][editor][chart][review]") {
    const auto lonely = [](Table& t) {
        const std::string scene = t.work().add_station("s", StationKind::scene, std::string_view{"map"}).station;
        (void)t.work().change_chart("w", [](const editor::ChartEdit& e) { return e.lead({"map", 0}, "end"); });
        REQUIRE(t.work().points().size() == 1);
        t.desk->place.chart.station = "map";
        return scene;
    };
    const auto next = [](Table& t) {
        InputEvent e;
        e.key = Key::function;
        e.number = 8;
        t.fields.stack.handle(e);
    };
    for (const bool by_key : {false, true}) {
        INFO("with F8: " << by_key);
        Table t({640, 480});
        const std::string scene = lonely(t);
        t.click(kPart + 2);
        by_key ? next(t) : t.click(kShowMe);
        CHECK(t.chart().station() == scene);
        CHECK(t.has(kStationTitle));
        CHECK(t.has(t.focus()));
    }
    {
        INFO("the message of an undo stands where SHOW ME stood");
        Table t({1280, 720});
        (void)lonely(t);
        t.click_card("map");
        t.click(kAdd + 1);  // one more step, which is taken back: the lonely scene stays
        for (int n = 0; n < 120 && t.focus() != kShowMe; ++n) {
            t.fields.key(Key::tab);
        }
        REQUIRE(t.focus() == kShowMe);
        t.fields.ctrl('z');
        CHECK(t.chart().status().find("Taken back") != std::string::npos);
        REQUIRE_FALSE(t.work().points().empty());
        CHECK(t.has(t.focus()));
    }
    // From the text of a page to a map: the keys are at something that is there.
    Table t({1280, 720});
    (void)lonely(t);
    editor::Plan plan = t.work().plan();
    plan.tasks.front().count = 60;
    REQUIRE(t.work().change("c", plan).empty());
    REQUIRE(t.work().points().size() == 2);
    t.click_card("end");
    t.click(kPage);
    for (int n = 0; n < 3; ++n) {
        next(t);
        INFO("station " << t.chart().station() << ", spot " << t.focus());
        CHECK(t.has(t.focus()));
    }
}

TEST_CASE("chart page review: the warning before work is lost comes again after more work",
          "[ui][editor][chart][review]") {
    const std::vector<std::function<void(Table&)>> more{[](Table& t) { t.fields.type("s"); },
                                                        [](Table& t) {
                                                            t.tab_to(kStationTitle);
                                                            t.fields.type("More");
                                                            t.tab_to(kChart);
                                                        }};
    for (std::size_t n = 0; n < more.size(); ++n) {
        INFO("work " << n);
        Table t({1280, 720});
        t.desk->work = without_disk();
        t.tab_to(kChart);
        t.fields.type("s");
        t.fields.key(Key::escape);
        REQUIRE(t.left == 0);
        more[n](t);
        t.fields.key(Key::escape);
        CHECK(t.left == 0);
        CHECK(t.chart().status().starts_with("Not saved"));
        t.fields.key(Key::escape);
        CHECK(t.left == 1);
    }
}

TEST_CASE("editor: the warning before work is lost comes again after more work", "[ui][editor][review]") {
    Desk d;
    d.desk->work = without_disk();
    d.fields.type("Mine");
    d.fields.key(Key::escape);
    REQUIRE(d.left == 0);
    d.fields.type(" too");
    d.fields.key(Key::escape);
    CHECK(d.left == 0);
    CHECK(d.screen->status().starts_with("Not saved"));
    d.fields.key(Key::escape);
    CHECK(d.left == 1);
}

TEST_CASE("chart page: larger boxes switched over it keep the cursor and the chosen line in sight (#2080)",
          "[ui][editor][chart][review]") {
    const auto larger = [](bool on) {
        AccessSettings access;
        access.large_boxes = on;
        set_access_look(access);
    };
    {
        INFO("a long text");
        Table t({1280, 720});
        const std::string scene = t.work().add_station("s", StationKind::scene, std::string_view{"map"}).station;
        t.desk->place.chart.station = scene;
        t.click(kPart + 1);
        t.click(kPage);
        for (int n = 0; n < 40; ++n) {
            t.fields.type("a line ");
            t.fields.key(Key::enter);
        }
        larger(true);
        t.fields.mouse(Type::mouse_move, {4, 4});
        const std::size_t first = t.desk->place.chart.first_line;
        t.fields.key(Key::end);  // shows the cursor in any case
        const std::size_t shown = t.desk->place.chart.first_line;
        larger(false);
        CHECK(shown > 0);
        CHECK(first == shown);
    }
    {
        INFO("a line of the list");
        Table t({640, 480});
        std::string last = "map";
        for (int n = 0; n < 30; ++n) {
            last = t.work().add_station("s", StationKind::scene, last).station;
        }
        t.fields.key(Key::home);
        for (int n = 0; n < 40 && t.chart().station() != last; ++n) {
            t.fields.key(Key::down);
            larger(false);
            REQUIRE(t.chart().card(t.chart().station()).has_value());
            larger(true);
            t.fields.mouse(Type::mouse_move, {4, 4});
            const bool there = t.chart().card(t.chart().station()).has_value();
            larger(false);
            t.fields.mouse(Type::mouse_move, {5, 5});
            CHECK(there);
        }
    }
}

TEST_CASE("chart page: the words of the rest of the editor, and the money of the data (#2080, #2081)",
          "[ui][editor][chart][review]") {
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        INFO((german ? "German" : "English"));
        const std::filesystem::path root = unique_root("chart-words");
        auto begun = editor::Work::begin(german ? "de" : "en", root, 100, made_up_look());
        REQUIRE(begun.has_value());
        editor::Work& first = **begun;
        editor::Plan plan = first.plan();
        editor::Task last = *editor::new_task(editor::Card::survive, plan, first.galaxy(), german);
        last.count = 1;
        editor::Task save = *editor::new_task(editor::Card::money, plan, first.galaxy(), german);
        save.count = 1000;
        save.until = 0;
        plan.tasks = {last, save};
        REQUIRE(first.change("c", plan).empty());
        // The race of the opponent is left open, which only a hand in the file does.
        editor::Document document = first.document();
        const std::string main = "campaign.json", nodes = "nodes", empires = "empires", race = "race";
        REQUIRE(
            document.change("hand", {editor::erase_value({main, nodes, std::size_t{0}, empires, std::size_t{1}, race})})
                .has_value());
        const std::filesystem::path folder = editor::work_folder(root) / "hand";
        for (const auto& [name, text] : document.files().files) {
            std::filesystem::create_directories((folder / name).parent_path());
            std::ofstream(folder / name, std::ios::binary) << text;
        }
        auto opened = editor::Work::open(folder, root, made_up_look());
        REQUIRE(opened.has_value());
        const auto desk = std::make_shared<EditorDesk>();
        desk->work = std::move(*opened);
        desk->place.page = EditorPage::chart;
        auto names = std::make_shared<EditorNames>();
        names->races.fill("Somebody");
        names->money = "MC";  // of German data
        const ChartScreen screen(nullptr, names, desk, language, {});
        const editor::ChartStation& map = *desk->work->chart().find("map");
        const std::string facts = screen.facts_of(map);
        INFO(facts);
        CHECK(facts.find(german ? "gegen ein zufälliges Volk." : "against a random race.") != std::string::npos);
        CHECK(facts.find("1000 MC") != std::string::npos);
        CHECK(facts.find(" BC") == std::string::npos);
        CHECK(screen.line_of(map) == (german ? "Karte, 1 Spielzug" : "Map, 1 turn"));
        plan = first.plan();
        plan.tasks.front().count = 50;
        REQUIRE(first.change("c", plan).empty());
        desk->work = std::move(*begun);
        CHECK(screen.line_of(*desk->work->chart().find("map")) == (german ? "Karte, 50 Spielzüge" : "Map, 50 turns"));
    }
}

TEST_CASE("chart page, page of the goals: a star with BC in its name keeps it with the money of German data (#2080)",
          "[ui][editor][chart][review]") {
    for (const std::string name : {"BC 5", "Alpha BC"}) {
        INFO(name);
        auto begun = editor::Work::begin("en", unique_root("chart-star"), 100, made_up_look());
        REQUIRE(begun.has_value());
        const auto desk = std::make_shared<EditorDesk>();
        desk->work = std::move(*begun);
        editor::Plan plan = desk->work->plan();
        editor::Task settle = *editor::new_task(editor::Card::settle, plan, desk->work->galaxy(), false);
        settle.name = name;
        editor::Task save = *editor::new_task(editor::Card::money, plan, desk->work->galaxy(), false);
        save.count = 1000;
        plan.tasks = {settle, save};
        REQUIRE(desk->work->change("c", plan).empty());
        auto names = std::make_shared<EditorNames>();
        names->races.fill("Somebody");
        names->money = "MC";
        desk->place.page = EditorPage::chart;
        const std::string facts =
            ChartScreen(nullptr, names, desk, Language::english, {}).facts_of(*desk->work->chart().find("map"));
        INFO(facts);
        CHECK(facts.find(" " + name + ",") != std::string::npos);
        CHECK(facts.find("1000 MC") != std::string::npos);
        desk->place.page = EditorPage::tasks;
        const EditorScreen page(nullptr, names, desk, Language::english, {});
        std::string labels;
        for (const EditorScreen::Spot& s : page.spots()) {
            labels += s.label + "|";
        }
        INFO(labels);
        CHECK(labels.find("|" + name + "|") != std::string::npos);
        CHECK(labels.find("|1000 MC|") != std::string::npos);
    }
}
