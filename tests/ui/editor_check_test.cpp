// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The list of everything that is wrong or missing in a campaign (#2491) without game data: how it is opened and left,
// where SHOW ME leads for each kind of mistake, repairs, and the same with the mouse alone and with the keys alone on a
// canvas of every width. The words and their room: editor_check_data_test.cpp.
#include "openmoo2/ui/editor_check.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/ui/src/editor_parts.hpp"
#include "../editor/made_up_galaxy.hpp"
#include "../test_tmp.hpp"
#include "field_stack.hpp"
#include "lost_press.hpp"
#include "openmoo2/campaign/package.hpp"
#include "openmoo2/core/json.hpp"
#include "openmoo2/core/utf8.hpp"
#include "openmoo2/editor/chart_edit.hpp"
#include "openmoo2/editor/named_texts.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/editor_keys.hpp"
#include "openmoo2/ui/editor_rules.hpp"
#include "openmoo2/ui/editor_texts.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui;
using namespace openmoo2::ui::check_spot;
using chart_spot::kListAll;
using chart_spot::kShowMe;
using editor::Path;
using editor::StationKind;
using editor::Step;
using editor_spot::kBack;
using editor_spot::kRepair;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view kNobody = "Hello {empire:nobody}!";  // a placeholder nothing fills

JsonValue json(std::string_view text) {
    const JsonParseResult read = parse_json(text);
    INFO(text);
    REQUIRE(read.value.has_value());
    return *read.value;
}
Path in_file(std::vector<Step> more) {
    more.insert(more.begin(), std::string{"campaign.json"});
    return more;
}

// A desk with one of the large pages, and the hands of an author.
struct Hands {
    FieldStack fields{false};
    std::shared_ptr<EditorDesk> desk = std::make_shared<EditorDesk>();
    int played = 0, left = 0;
    fs::path root = own_root("editor-check");

    // `damage` = what somebody has written into the files by hand.
    using Damage = std::function<std::vector<editor::Command>(editor::Work&)>;
    explicit Hands(const Damage& damage = {}, render::Size canvas = {1280, 720}, Language language = Language::english,
                   EditorPage page = EditorPage::chart) {
        auto work = editor::Work::begin(language == Language::german ? "de" : "en", root, 100, made_up_look());
        REQUIRE(work.has_value());
        desk->work = std::move(*work);
        if (damage) {
            write(damage(*desk->work));
        }
        desk->place.page = page;
        fields.stack.set_canvas(canvas, {.now = true});
        fields.stack.push(std::make_unique<Above>());
        EditorHost host;
        host.play = [this] {
            ++played;
            return Transition::stay();
        };
        host.leave = [this] {
            ++left;
            return Transition::pop();
        };
        fields.stack.push(open_editor_page(nullptr, nullptr, desk, language, std::move(host)));
        fields.stack.tick();
    }
    void write(std::vector<editor::Command> commands) {
        editor::Document document = desk->work->document();
        const auto done = document.change("by hand", std::move(commands));
        INFO((done ? std::string{} : done.error().en));
        REQUIRE(done.has_value());
        const fs::path folder = editor::work_folder(root) / "hand";
        for (const auto& [name, text] : document.files().files) {
            fs::create_directories((folder / name).parent_path());
            std::ofstream(folder / name, std::ios::binary) << text;
        }
        auto opened = editor::Work::open(folder, root, made_up_look());
        REQUIRE(opened.has_value());
        desk->work = std::move(*opened);
    }
    [[nodiscard]] editor::Work& work() { return *desk->work; }
    template <class Page>
    [[nodiscard]] Page& page() {
        auto* screen = dynamic_cast<Page*>(fields.stack.top());
        REQUIRE(screen != nullptr);
        return *screen;
    }
    [[nodiscard]] bool on_list() { return dynamic_cast<CheckScreen*>(fields.stack.top()) != nullptr; }
    [[nodiscard]] CheckScreen& list() { return page<CheckScreen>(); }
    [[nodiscard]] std::vector<EditorScreen::Spot> spots() {
        const Screen* top = fields.stack.top();
        if (const auto* chart = dynamic_cast<const ChartScreen*>(top)) {
            return chart->spots();
        }
        if (const auto* rules = dynamic_cast<const MapRulesScreen*>(top)) {
            return rules->spots();
        }
        if (const auto* texts = dynamic_cast<const TextsScreen*>(top)) {
            return texts->spots();
        }
        return on_list() ? list().spots() : page<EditorScreen>().spots();
    }
    [[nodiscard]] bool has(int id) {
        const auto all = spots();
        return std::ranges::find(all, id, &EditorScreen::Spot::id) != all.end();
    }
    void click(int id) {
        const auto all = spots();
        const auto at = std::ranges::find(all, id, &EditorScreen::Spot::id);
        INFO("spot " << id);
        REQUIRE(at != all.end());
        REQUIRE(at->enabled);
        fields.click({at->rect.x + at->rect.w / 2, at->rect.y + at->rect.h / 2});
    }
    void function(std::uint8_t number) {
        InputEvent e;
        e.key = Key::function;
        e.number = number;
        fields.stack.handle(e);
    }
    void open_list() {
        function(7);
        REQUIRE(on_list());
    }
    // The row whose sentence has these words is chosen.
    void choose(std::string_view words) {
        const auto& all = work().points();
        const auto has_words = [&](const editor::Point& p) { return p.text.en.find(words) != std::string::npos; };
        const auto at = std::ranges::find_if(all, has_words);
        INFO("looked for " << words);
        REQUIRE(at != all.end());
        fields.key(Key::home);
        for (auto n = at - all.begin(); n > 0; --n) {
            fields.key(Key::down);
        }
        REQUIRE(list().chosen() == static_cast<std::size_t>(at - all.begin()));
    }
    // SHOW ME for it, and BACK to the list, where the same row is still chosen.
    void round(std::string_view words, const std::function<void()>& there) {
        INFO("point: " << words);
        open_list();
        choose(words);
        const std::size_t row = list().chosen();
        fields.key(Key::enter);
        REQUIRE_FALSE(on_list());
        there();
        for (int n = 0; n < 3 && !on_list(); ++n) {  // a way that is asked for is let go first
            fields.key(Key::escape);
        }
        REQUIRE(on_list());
        CHECK(list().chosen() == row);
        CHECK(left == 0);
        fields.key(Key::escape);
        CHECK_FALSE(on_list());
    }
};

std::string added(editor::Work& work, StationKind kind, const std::string& station) {
    const auto did = work.add_station("add", kind, station);
    REQUIRE(did.fault.en.empty());
    return did.station;
}
Path node(const editor::Work& work, const std::string& station, std::vector<Step> more) {
    const editor::ChartStation* s = work.chart().find(station);
    REQUIRE(s != nullptr);
    more.insert(more.begin(), {std::string{"nodes"}, s->node});
    return in_file(std::move(more));
}
// The text that a member of campaign.json names gets other words.
editor::Command words(const editor::Work& work, const Path& named, std::string_view text) {
    const JsonValue* key = work.document().find(named);
    REQUIRE(key != nullptr);
    return editor::set_value({std::string{"text/en.json"}, key->string}, editor::text_value(text));
}
// So many events that speak of an opponent who is not there.
std::vector<editor::Command> many_mistakes(editor::Work& work, std::size_t count) {
    JsonValue events = json("[]");
    for (std::size_t n = 0; n < count; ++n) {
        events.items.push_back(
            json(std::format(R"({{ "id": "gone_{}", "when": {{ "is": "eliminated", "who": "nobody" }},
            "then": [{{ "do": "end_map", "outcome": "won" }}] }})",
                             n)));
    }
    return {editor::set_value(node(work, "map", {std::string{"triggers"}}), std::move(events))};
}

}  // namespace

TEST_CASE("editor, list of mistakes: opened from every large page, and back to it", "[ui][editor][showme]") {
    const auto damage = [](editor::Work& work) { return many_mistakes(work, 2); };
    for (const EditorPage from : {EditorPage::chart, EditorPage::console, EditorPage::rules}) {
        for (const bool keys : {false, true}) {
            INFO("page " << static_cast<int>(from) << ", keys " << keys);
            Hands h(damage, {1280, 720}, Language::english, from);
            if (from == EditorPage::rules) {
                h.desk->place.rules.station = "map";
            }
            if (keys) {
                h.function(7);
            } else {
                h.click(kListAll);
            }
            REQUIRE(h.on_list());
            CHECK(h.list().rows().size() == 2);
            CHECK(h.list().status() == "2 mistakes stop the campaign. More may come up after that.");
            if (keys) {
                h.fields.key(Key::escape);
            } else {
                h.click(kBack);
            }
            CHECK_FALSE(h.on_list());
            CHECK(h.desk->place.page == from);
            CHECK(h.left == 0);
        }
    }
    // The pages of the guide are for the first ten minutes: they have no list.
    Hands guide(damage, {1280, 720}, Language::english, EditorPage::tasks);
    guide.function(7);
    CHECK_FALSE(guide.on_list());
    CHECK_FALSE(guide.has(kListAll));
}

TEST_CASE("editor, list of mistakes: nothing is missing", "[ui][editor][showme]") {
    Hands h;
    CHECK(h.has(kListAll));  // behind it lies the way to all texts, too
    h.open_list();
    CHECK(h.list().rows().empty());
    CHECK(h.list().status() == "No mistake found.");
    for (const Key key : {Key::down, Key::up, Key::home, Key::end, Key::page_down, Key::enter, Key::tab}) {
        h.fields.key(key);
    }
    h.function(8);
    h.fields.stack.tick();
    if (!h.on_list()) {  // Enter was on BACK
        h.open_list();
    }
    h.function(5);
    CHECK(h.played == 1);
}

TEST_CASE("editor, list of mistakes: SHOW ME leads to the chart, to the right field", "[ui][editor][showme]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1600, 900}}) {
        INFO("canvas " << canvas.w);
        std::string choice, scene;
        const auto story = [&](editor::Work& work) {
            choice = added(work, StationKind::choice, "map");
            scene = added(work, StationKind::scene, "map");
            REQUIRE(
                work.change_chart("p", [&](const editor::ChartEdit& e) { return e.add_page(scene); }).fault.en.empty());
        };
        const auto option = [](std::size_t number, const char* member) {
            return std::vector<Step>{std::string{"options"}, number, std::string{member}};
        };
        {
            Hands h(
                [&](editor::Work& work) {
                    story(work);
                    return std::vector{editor::erase_value(node(work, choice, option(1, "to")))};
                },
                canvas);
            h.round("leads nowhere yet", [&] { CHECK(h.page<ChartScreen>().picking() == editor::WayRef{choice, 1}); });
        }
        {
            Hands h(
                [&](editor::Work& work) {
                    story(work);
                    const std::vector<Step> second{std::string{"steps"}, std::size_t{1}, std::string{"text"}};
                    return std::vector{words(work, node(work, choice, {std::string{"title"}}), ""),
                                       words(work, node(work, scene, second), kNobody)};
                },
                canvas);
            h.round("is empty", [&] {
                CHECK(h.page<ChartScreen>().station() == choice);
                CHECK(h.page<ChartScreen>().focus() == chart_spot::kStationTitle);
            });
            h.round("empire:nobody", [&] {
                CHECK(h.page<ChartScreen>().station() == scene);
                CHECK(h.page<ChartScreen>().focus() == chart_spot::kPage);
                CHECK(h.desk->place.chart.page == 1);
                CHECK(h.has(chart_spot::kPage));
            });
        }
        Hands h(
            [&](editor::Work& work) {
                story(work);
                return std::vector{
                    words(work, node(work, choice, {std::string{"options"}, std::size_t{1}, std::string{"text"}}),
                          kNobody),
                    words(work, in_file({std::string{"package"}, std::string{"title"}}), std::string(70, 'a'))};
            },
            canvas);
        h.round("empire:nobody", [&] {
            CHECK(h.page<ChartScreen>().station() == choice);
            CHECK(h.page<ChartScreen>().focus() == chart_spot::kReply + 1);
            CHECK(h.desk->place.chart.answer == 1);
        });
        h.round("one line of at most", [&] { CHECK(h.page<ChartScreen>().focus() == chart_spot::kCampaignTitle); });
    }
}

TEST_CASE("editor, list of mistakes: SHOW ME leads to the pages of a map", "[ui][editor][showme]") {
    for (const render::Size canvas : {render::Size{640, 480}, render::Size{1280, 720}, render::Size{1600, 900}}) {
        INFO("canvas " << canvas.w);
        const Path pages{std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}};
        Hands text([&](editor::Work& work) { return std::vector{words(work, node(work, "map", pages), kNobody)}; },
                   canvas);
        text.round("empire:nobody", [&] {
            CHECK(text.page<EditorScreen>().page() == EditorPage::console);
            CHECK(text.page<EditorScreen>().focus() == editor_spot::kArea);
            CHECK(text.has(editor_spot::kArea));
        });

        Hands galaxy(
            [&](editor::Work& work) {
                std::string other = work.plan().fingerprint;
                other.back() = other.back() == '0' ? '1' : '0';
                return std::vector{editor::set_value(
                    node(work, "map", {std::string{"galaxy"}, std::string{"fingerprint"}}), editor::text_value(other))};
            },
            canvas);
        galaxy.round("another galaxy", [&] { CHECK(galaxy.page<EditorScreen>().page() == EditorPage::galaxy); });

        Hands events([](editor::Work& work) { return many_mistakes(work, 3); }, canvas);
        events.open_list();
        events.choose("nobody");
        events.fields.key(Key::down);
        events.fields.key(Key::enter);
        REQUIRE(events.page<MapRulesScreen>().chosen() != nullptr);
        CHECK(events.page<MapRulesScreen>().chosen()->ref == editor::RuleRef{editor::RuleKind::event, 1});
        CHECK(events.desk->place.rules.station == "map");
        CHECK(events.desk->place.rules.member == "who");  // the keys are at the field that is wrong
        events.fields.key(Key::escape);
        REQUIRE(events.on_list());
        CHECK(events.list().chosen() == 1);
    }
}

TEST_CASE("editor, list of mistakes: a star gets its name where a goal speaks of it", "[ui][editor][showme]") {
    Hands h([](editor::Work& work) {
        editor::Plan plan = work.plan();
        plan.tasks.push_back(*editor::new_task(editor::Card::settle, plan, work.galaxy(), false));
        plan.tasks.back().name = "Lantern";
        REQUIRE(work.change("s", plan).empty());
        const Path star = editor::name_named(work.document(), work.plan().tasks.back().place, "map");
        return std::vector{words(work, star, "A name that is far too long")};
    });
    h.open_list();
    h.fields.key(Key::home);
    h.fields.key(Key::enter);
    REQUIRE(h.page<MapRulesScreen>().focus() == rules_spot::kNameField);
    h.fields.type("Lamp");  // all of it was marked
    CHECK(h.work().points().empty());
}

TEST_CASE("editor, list of mistakes: what is changed in a file says which one", "[ui][editor][showme]") {
    Hands h([](editor::Work& /*work*/) {
        return std::vector{editor::insert_value(in_file({std::string{"package"}, std::string{"summary"}}),
                                                editor::text_value("summary")),
                           editor::set_value({std::string{"text/en.json"}, std::string{"summary"}},
                                             editor::text_value(std::string(500, 'a')))};
    });
    h.open_list();
    REQUIRE(h.list().rows().size() == 1);
    CHECK(h.list().rows().front().file.find("text/en.json, line ") != std::string::npos);
    CHECK_FALSE(h.has(kShowMe));
    h.fields.key(Key::enter);
    REQUIRE(h.on_list());
    CHECK(h.list().status().find("text/en.json") != std::string::npos);
    CHECK(h.list().status().size() < 100);
}

TEST_CASE("editor, list of mistakes: repaired one after the other, each a step to undo", "[ui][editor][showme]") {
    for (const bool keys : {false, true}) {
        INFO("keys " << keys);
        Hands h([](editor::Work& work) { return many_mistakes(work, 4); });
        h.open_list();
        const std::size_t before = h.work().points().size();
        REQUIRE(before == 4);
        for (std::size_t n = before; n > 0; --n) {
            if (keys) {
                for (int t = 0; t < 20 && h.list().focus() != kRepair; ++t) {
                    h.fields.key(Key::tab);
                }
                REQUIRE(h.list().focus() == kRepair);
                h.fields.key(Key::enter);
            } else {
                h.click(kRepair);
            }
            CHECK(h.work().points().size() == n - 1);
        }
        CHECK(h.list().status() == "No mistake found.");
        CHECK(campaign::open_package(h.work().document().files()).has_value());
        for (std::size_t n = 0; n < before; ++n) {
            h.fields.ctrl('z');
        }
        CHECK(h.work().points().size() == before);
        CHECK(h.work().undo_name().empty());
    }
}

TEST_CASE("editor, list of mistakes: everything has its place on every canvas", "[ui][editor][showme]") {
    constexpr std::array<render::Size, 9> kCanvases{{{640, 480},
                                                     {640, 600},
                                                     {854, 480},
                                                     {960, 540},
                                                     {1280, 720},
                                                     {1600, 900},
                                                     {1920, 540},
                                                     {2560, 720},
                                                     {3840, 1080}}};
    for (const bool large : {false, true}) {
        AccessSettings access;
        access.large_boxes = large;
        set_access_look(access);
        for (const Language language : {Language::english, Language::german}) {
            for (const render::Size canvas : kCanvases) {
                INFO("canvas " << canvas.w << " x " << canvas.h << ", large " << large);
                Hands h([](editor::Work& work) { return many_mistakes(work, 60); }, canvas, language);
                h.open_list();
                const std::size_t count = h.work().points().size();
                REQUIRE(count == campaign::kMaxProblems);
                CHECK(h.list().status().find("10") != std::string::npos);  // so many are not told
                const auto spots = h.list().spots();
                for (const auto& s : spots) {
                    CHECK(s.rect.x >= 0);
                    CHECK(s.rect.x + s.rect.w <= canvas.w);
                    CHECK(s.rect.y + s.rect.h <= canvas.h);
                    for (const auto& other : spots) {
                        const bool apart =
                            s.rect.x + s.rect.w <= other.rect.x || other.rect.x + other.rect.w <= s.rect.x ||
                            s.rect.y + s.rect.h <= other.rect.y || other.rect.y + other.rect.h <= s.rect.y;
                        INFO(s.id << " and " << other.id);
                        CHECK((s.id == other.id || apart));
                    }
                }
                // The chosen row is always whole and in the list, wherever the keys go.
                const render::Rect area = spots.front().rect;
                const auto in_sight = [&] {
                    const auto r = h.list().row_rect(h.list().chosen());
                    REQUIRE(r.has_value());
                    CHECK(r->y >= area.y);
                    CHECK(r->y + r->h <= area.y + area.h);
                    CHECK(r->h == h.list().rows()[h.list().chosen()].height);
                };
                for (std::size_t n = 0; n + 1 < count; ++n) {
                    h.fields.key(Key::down);
                    in_sight();
                }
                CHECK(h.list().chosen() == count - 1);
                h.fields.key(Key::home);
                CHECK(h.list().chosen() == 0);
                in_sight();
                h.fields.key(Key::page_down);
                in_sight();
                h.fields.key(Key::end);
                CHECK(h.list().chosen() == count - 1);
                in_sight();
                h.function(8);  // round the end
                CHECK(h.list().chosen() == 0);
                in_sight();
            }
        }
    }
    set_access_look({});
}

TEST_CASE("editor, list of mistakes: texts of another language belong to the whole campaign", "[ui][editor][showme]") {
    std::string scene;
    Hands h([&](editor::Work& work) {
        scene = added(work, StationKind::scene, "map");
        // Everything has a German version but the words of the scene.
        const Path last = node(work, scene, {std::string{"steps"}, std::size_t{0}, std::string{"text"}});
        const std::string missing = work.document().find(last)->string;
        JsonValue german = json("{}");
        for (const editor::NamedText& text : editor::named_texts(work.document())) {
            if (text.key != missing) {
                german.members.push_back({text.key, editor::text_value("Wort")});
            }
        }
        return std::vector{
            editor::set_value(in_file({std::string{"package"}, std::string{"languages"}}), json(R"(["en", "de"])")),
            editor::set_value({std::string{"text/de.json"}}, std::move(german))};
    });
    h.open_list();
    REQUIRE(h.list().rows().size() == 1);
    CHECK(h.list().rows().front().station == "Campaign");
    h.fields.key(Key::enter);
    // In the table of all texts, ready to be written there (#2515).
    TextsScreen& texts = h.page<TextsScreen>();
    CHECK(texts.table().rows[texts.chosen()].station == scene);
    CHECK(texts.focus() == texts_spot::kOtherText);
    h.fields.type("Hallo");
    h.fields.key(Key::escape);
    h.fields.key(Key::escape);
    REQUIRE(h.on_list());
    CHECK(h.work().points().empty());
}

TEST_CASE("editor, list of mistakes: the mouse alone", "[ui][editor][showme]") {
    Hands h([](editor::Work& work) { return many_mistakes(work, 60); });
    h.open_list();
    const auto second = h.list().row_rect(1);
    REQUIRE(second.has_value());
    const render::Point at{second->x + 60, second->y + second->h / 2};
    h.fields.click(at);
    CHECK(h.list().chosen() == 1);
    CHECK(h.on_list());
    InputEvent wheel;
    wheel.type = InputEvent::Type::mouse_wheel;
    wheel.pos = at;
    wheel.wheel = -1;
    for (int n = 0; n < 100; ++n) {
        h.fields.stack.handle(wheel);
    }
    CHECK(h.list().row_rect(h.work().points().size() - 1).has_value());  // the last one, and no empty list
    CHECK_FALSE(h.list().row_rect(1).has_value());
    wheel.wheel = 1;
    for (int n = 0; n < 100; ++n) {
        h.fields.stack.handle(wheel);
    }
    REQUIRE(h.list().row_rect(0).has_value());
    h.click(kNextPoint);
    CHECK(h.list().chosen() == 2);
    h.click(kBefore);
    CHECK(h.list().chosen() == 1);
    h.click(kShowMe);
    REQUIRE(h.page<MapRulesScreen>().chosen() != nullptr);
    CHECK(h.page<MapRulesScreen>().chosen()->ref.number == 1);
}

TEST_CASE("editor, list of mistakes: a button held when the window loses the focus is forgotten (#1507)",
          "[ui][editor][showme][lost-press]") {
    Hands h([](editor::Work& work) { return many_mistakes(work, 20); });
    int acts = 0;
    const auto make = [&] {
        h.desk->place = {.page = EditorPage::check};
        EditorHost host;
        host.play = host.leave = [&acts] {
            ++acts;
            return Transition::stay();
        };
        return std::make_unique<CheckScreen>(nullptr, nullptr, h.desk, Language::english, std::move(host));
    };
    lost_press::More more;
    more.grid = false;
    more.acts = [&] { return acts + static_cast<int>(h.work().document().steps()); };
    more.shows = [](const Screen& screen) {
        const auto& list = dynamic_cast<const CheckScreen&>(screen);
        const auto row = list.row_rect(0);
        return std::format("{} {} {} {}", list.focus(), list.chosen(), row ? row->y : -1, list.status());
    };
    for (const EditorScreen::Spot& s : make()->spots()) {  // the buttons, and the middle of the list
        more.points.push_back({s.rect.x + s.rect.w / 2, s.rect.y + s.rect.h / 2});
    }
    lost_press::check<CheckScreen>(make, more);
}

TEST_CASE("editor, list of mistakes review: a held repair does not become KEEP MINE", "[ui][editor][showme][review]") {
    for (const EditorPage page : {EditorPage::check, EditorPage::chart, EditorPage::console, EditorPage::rules}) {
        INFO("page " << static_cast<int>(page));
        Hands h([](editor::Work& work) {  // nobody can win: a mistake with a repair, on every page
            return std::vector<editor::Command>{
                editor::set_value(node(work, "map", {std::string{"goals"}}), json("[]"))};
        });
        REQUIRE(h.work().show_map("map"));
        h.desk->place = {.page = page};
        h.desk->place.rules.station = "map";
        h.desk->place.chart.station = "map";
        h.fields.stack.push(open_editor_page(nullptr, nullptr, h.desk, Language::english, {}));
        h.fields.stack.tick();
        const auto all = h.spots();
        const auto button = std::ranges::find(all, kRepair, &EditorScreen::Spot::id);
        REQUIRE(button != all.end());
        InputEvent e;
        e.pos = {button->rect.x + button->rect.w / 2, button->rect.y + button->rect.h / 2};
        e.button = MouseButton::left;
        e.type = InputEvent::Type::mouse_down;
        h.fields.stack.handle(e);
        // Another program saves while the button is held.
        const fs::path file = h.work().folder() / "text" / "en.json";
        std::ofstream(file, std::ios::binary | std::ios::app) << "\n";
        h.work().look_outside();
        REQUIRE(h.work().lamp() == editor::Work::Lamp::outside);
        CHECK(h.has(editor_spot::kChooseVersion));
        CHECK_FALSE(h.has(kRepair));
        e.type = InputEvent::Type::mouse_up;
        h.fields.stack.handle(e);
        CHECK(h.work().lamp() == editor::Work::Lamp::outside);  // the author still has to choose
        REQUIRE(h.work().question());
        h.desk->take_version = false;
        h.fields.stack.tick();
        CHECK(h.work().lamp() != editor::Work::Lamp::outside);
    }
}

TEST_CASE("editor, chart: SHOW ME in the line at the bottom leads to the field, too", "[ui][editor][chart][showme]") {
    Hands h([](editor::Work& work) {
        const std::string choice = added(work, StationKind::choice, "map");
        return std::vector{
            words(work, node(work, choice, {std::string{"options"}, std::size_t{0}, std::string{"text"}}), kNobody)};
    });
    h.click(kShowMe);
    CHECK(h.page<ChartScreen>().focus() == chart_spot::kReply);
    // From there BACK is the usual one: nobody has come from the list.
    h.fields.key(Key::escape);
    CHECK_FALSE(h.on_list());
}

TEST_CASE("editor, list of mistakes: F1 has its keys", "[ui][editor][showme][comforts]") {
    Hands h;
    h.open_list();
    CHECK(editor_keys_of(h.list()).data() == editor_key_help(EditorKeys::check).data());
    for (const EditorKeys page : {EditorKeys::console, EditorKeys::chart, EditorKeys::rules}) {
        const auto lines = editor_key_help(page);
        CHECK(std::ranges::any_of(lines, [](const KeyHelp& l) { return l.keys_english == "F7"; }));
    }
}

TEST_CASE("editor, list of mistakes: a mistake in the second language is mended in the table",
          "[ui][editor][showme][texts]") {
    Hands h([](editor::Work& work) {
        editor::Plan plan = work.plan();
        plan.tasks.push_back(*editor::new_task(editor::Card::settle, plan, work.galaxy(), false));
        plan.tasks.back().name = "Lantern";
        REQUIRE(work.change("s", plan).empty());
        const Path star = editor::name_named(work.document(), work.plan().tasks.back().place, "map");
        JsonValue german = json("{}");
        for (const editor::NamedText& text : editor::named_texts(work.document())) {
            german.members.push_back({text.key, editor::text_value(text.named == star ? "Viel zu lang hier" : "Wort")});
        }
        return std::vector{
            editor::set_value(in_file({std::string{"package"}, std::string{"languages"}}), json(R"(["en", "de"])")),
            editor::set_value({std::string{"text/de.json"}}, std::move(german))};
    });
    h.open_list();
    REQUIRE(h.list().rows().size() == 1);
    CHECK(h.list().rows().front().file == "In the language German");
    h.fields.key(Key::enter);
    TextsScreen& texts = h.page<TextsScreen>();
    CHECK(texts.table().rows[texts.chosen()].words == "Lantern");
    CHECK(texts.focus() == texts_spot::kOtherText);
    h.fields.type("Laterne");  // all of it was marked
    CHECK(h.work().points().empty());
    CHECK(texts.table().rows[texts.chosen()].words == "Lantern");  // the English name is as it was
    h.function(7);
    CHECK(h.on_list());
}

// ---- what the review of #2491 found ---------------------------------------------------------------------------------

TEST_CASE("editor, list of mistakes review: opening it, SHOW ME and BACK change nothing in the campaign",
          "[ui][editor][showme][review]") {
    for (const EditorPage from : {EditorPage::chart, EditorPage::console, EditorPage::rules}) {
        INFO("page " << static_cast<int>(from));
        Hands h(
            [](editor::Work& work) {
                const Path briefing = node(
                    work, "map", {std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}});
                return std::vector{
                    editor::erase_value({std::string{"text/en.json"}, work.document().find(briefing)->string})};
            },
            {1280, 720}, Language::english, from);
        const auto files = h.work().document().files().files;
        const std::size_t points = h.work().points().size();
        REQUIRE(points > 0);
        h.open_list();
        for (std::size_t n = 0; n < points; ++n) {
            h.fields.key(Key::enter);
            for (int back = 0; back < 3 && !h.on_list(); ++back) {
                h.fields.key(Key::escape);
            }
            REQUIRE(h.on_list());
            h.fields.key(Key::down);
        }
        h.fields.key(Key::escape);
        CHECK(h.work().document().files().files == files);
        CHECK(h.work().undo_name().empty());
        CHECK(h.work().points().size() == points);
    }
}

TEST_CASE("editor, list of mistakes review: the chosen line stays the same while the list fills up",
          "[ui][editor][showme][review]") {
    Hands h([](editor::Work& work) {
        // Eight maps whose goal asks for too much, which only their galaxies tell, and a hint of the reader.
        std::string last = "map";
        for (int n = 0; n < 8; ++n) {
            last = added(work, StationKind::map, last);
            REQUIRE(work.show_map(last));
            editor::Plan plan = work.plan();
            plan.tasks.clear();
            plan.tasks.push_back(*editor::new_task(editor::Card::hold, plan, work.galaxy(), false));
            plan.tasks.back().count = editor::kMostSystems;
            REQUIRE(work.change("c", plan).empty());
        }
        return std::vector{words(work, in_file({std::string{"package"}, std::string{"title"}}), std::string(70, 'a'))};
    });
    h.function(7);
    REQUIRE(h.on_list());
    h.fields.key(Key::end);
    const std::string chosen = h.work().points()[h.list().chosen()].text.en;
    REQUIRE(chosen.find("one line of at most") != std::string::npos);
    const std::size_t before = h.work().points().size();
    for (int n = 0; n < 100; ++n) {
        h.fields.stack.tick();
    }
    REQUIRE(h.work().points().size() > before + 4);
    CHECK(h.work().points()[h.list().chosen()].text.en == chosen);
    CHECK(h.list().row_rect(h.list().chosen()).has_value());
}

TEST_CASE("editor, list of mistakes review: BACK leads to the guide again, and to the map it was about",
          "[ui][editor][showme][review]") {
    std::string second;
    Hands h(
        [&](editor::Work& work) {
            second = added(work, StationKind::map, "map");
            const Path briefing = node(
                work, second, {std::string{"briefing"}, std::string{"pages"}, std::size_t{0}, std::string{"text"}});
            return std::vector{words(work, briefing, kNobody)};
        },
        {1280, 720}, Language::english, EditorPage::tasks);
    REQUIRE(h.work().show_map("map"));
    const auto large = editor_spot::kConsole;
    h.click(large);  // from the fourth page of the guide to the large page
    REQUIRE(h.page<EditorScreen>().page() == EditorPage::console);
    h.open_list();
    h.choose("empire:nobody");
    h.fields.key(Key::enter);
    REQUIRE(h.page<EditorScreen>().page() == EditorPage::console);
    CHECK(h.work().plan().map == second);
    h.fields.key(Key::escape);
    REQUIRE(h.on_list());
    h.fields.key(Key::escape);
    REQUIRE(h.page<EditorScreen>().page() == EditorPage::console);
    CHECK(h.work().plan().map == "map");
    h.fields.key(Key::escape);
    CHECK(h.page<EditorScreen>().page() == EditorPage::tasks);  // the guide, not the chart
}

TEST_CASE("editor, list of mistakes review: what was said about one line goes with the next",
          "[ui][editor][showme][review]") {
    Hands h([](editor::Work& work) {
        const std::string choice = added(work, StationKind::choice, "map");
        return std::vector{
            words(work, node(work, choice, {std::string{"options"}, std::size_t{0}, std::string{"text"}}), kNobody),
            editor::insert_value(in_file({std::string{"package"}, std::string{"summary"}}),
                                 editor::text_value("summary")),
            editor::set_value({std::string{"text/en.json"}, std::string{"summary"}},
                              editor::text_value(std::string(500, 'a')))};
    });
    h.open_list();
    REQUIRE(h.list().rows().size() == 2);
    const bool first = !h.list().rows()[0].file.empty();  // the one that is changed in a file
    h.fields.key(first ? Key::home : Key::end);
    h.fields.key(Key::enter);
    REQUIRE(h.on_list());
    CHECK(h.list().status().find("text/en.json") != std::string::npos);
    h.fields.key(first ? Key::down : Key::up);
    CHECK(h.list().status().find("text/en.json") == std::string::npos);
    CHECK(h.has(kShowMe));
    const auto lines = editor_key_help(EditorKeys::check);
    CHECK(std::ranges::any_of(lines, [](const KeyHelp& l) { return l.keys_english == "F8"; }));
}

TEST_CASE("editor, list of mistakes review: in a small window its button takes no room from the sentence",
          "[ui][editor][showme][review]") {
    const auto damage = [](editor::Work& work) { return many_mistakes(work, 1); };
    for (const EditorPage from : {EditorPage::chart, EditorPage::console, EditorPage::rules}) {
        INFO("page " << static_cast<int>(from));
        Hands h(damage, {640, 480}, Language::english, from);
        const auto all = h.spots();
        const auto button = std::ranges::find(all, kListAll, &EditorScreen::Spot::id);
        REQUIRE(button != all.end());
        CHECK(button->rect.y < 60);  // beside the tabs, not in the line at the bottom
        for (const auto& s : all) {
            if (s.id != kListAll) {
                const bool apart = s.rect.x + s.rect.w <= button->rect.x ||
                                   button->rect.x + button->rect.w <= s.rect.x ||
                                   s.rect.y + s.rect.h <= button->rect.y || button->rect.y + button->rect.h <= s.rect.y;
                INFO("spot " << s.id);
                CHECK(apart);
            }
        }
    }
}

TEST_CASE("editor, list of mistakes: SHOW ME lights the number the hint is about (#2822)", "[ui][editor][showme]") {
    Hands h([](editor::Work& work) {
        return std::vector{editor::set_value(
            node(work, "map", {std::string{"goals"}, std::size_t{0}, std::string{"when"}, std::string{"count"}}),
            editor::number_value(60))};
    });
    const auto lit = [&] {
        const auto all = h.spots();
        const auto at = std::ranges::find(all, h.page<MapRulesScreen>().focus(), &EditorScreen::Spot::id);
        return at != all.end() ? at->label : std::string{};
    };
    h.round("The goal asks for 60", [&] { CHECK(lit() == "60 systems"); });
}

TEST_CASE("editor, chart: a title takes 60 letters, also when they are umlauts (#2825)", "[ui][editor][chart]") {
    std::string umlauts;
    for (int n = 0; n < 60; ++n) {
        umlauts += "\xC3\xBC";
    }
    for (const int field : {chart_spot::kStationTitle, chart_spot::kCampaignTitle}) {
        Hands h({}, {1920, 1080});
        h.click(field);
        const auto title = [&] {
            return field == chart_spot::kCampaignTitle ? h.work().plan().title : h.work().chart().find("map")->title;
        };
        InputEvent all;
        all.key = Key::character;
        all.character = 'a';
        all.ctrl = true;
        h.fields.stack.handle(all);
        TextEdit whole{false};
        std::string text;
        CHECK(whole.insert(text, umlauts + "x", title_rule(nullptr, 60)));
        CHECK(text == umlauts);  // the 61st letter has no room
        h.fields.clipboard = umlauts + "x";
        h.fields.ctrl('v');
        CHECK(title() == umlauts);
        h.fields.ctrl('a');
        h.fields.type(std::string(70, 'x'));
        CHECK(title() == std::string(60, 'x'));
    }
}

TEST_CASE("editor, chart: the counter of a long text has a row of its own (#2827)", "[ui][editor][chart]") {
    std::string scene;
    Hands h({}, {960, 540});
    scene = added(h.work(), StationKind::scene, "map");
    h.desk->place.chart.station = scene;
    h.desk->place.chart.tab = ChartPlace::Tab::station;
    const auto type = [&](int count) {
        std::string text = "line";
        for (int n = 1; n < count; ++n) {
            text += "\nline";
        }
        const auto page = editor::page_of(h.work().document(), *h.work().chart().find(scene), 0);
        REQUIRE(h.work().type_text("t", page.named, text, {}).empty());
        h.work().finish_typing();
    };
    type(2);
    const std::size_t rows = h.page<ChartScreen>().text_rows();
    REQUIRE(rows > 3);
    type(static_cast<int>(rows));
    CHECK(h.page<ChartScreen>().text_rows() == rows);  // all of it is seen, and nothing is counted
    type(static_cast<int>(rows) + 1);
    CHECK(h.page<ChartScreen>().text_rows() == rows - 1);
}

TEST_CASE("editor: the button for the list leaves the sentence at the bottom its room (#2826)",
          "[ui][editor][showme]") {
    for (const EditorPage from : {EditorPage::chart, EditorPage::console, EditorPage::rules}) {
        INFO("page " << static_cast<int>(from));
        Hands h({}, {960, 540}, Language::german, from);
        const auto all = h.spots();
        const auto button = std::ranges::find(all, kListAll, &EditorScreen::Spot::id);
        REQUIRE(button != all.end());
        CHECK(button->rect.x > 420);  // nothing is to repair: two lines before it hold every sentence
    }
}

TEST_CASE("editor: a sentence at the bottom that needs more than two lines ends in dots (#2826)", "[ui][editor]") {
    const ReadingFont font(kReadingHeights.front());
    const std::int32_t room = font.width("The neighbours claim the gate.");
    const auto lines_of = [&](const std::string& text) { return text_lines(text, room, font.measure()).size(); };
    const std::string two = "The neighbours claim the gate. The time ends.";
    REQUIRE(lines_of(two) == 2);
    CHECK(editor_parts::fitted_sentence(font, two, room) == two);
    for (const std::string& words :
         {two + " It takes longer than that, choose a later turn.",
          std::string{"Für Äcker, Öfen und Übungen fehlt müden Bürgern früher oder später die Zeit."}}) {
        const std::string shown = editor_parts::fitted_sentence(font, words, room);
        INFO(shown);
        CHECK(lines_of(shown) == 2);
        CHECK(shown.ends_with("..."));
        CHECK(is_utf8(shown));  // no letter is cut in half
        CHECK(words.starts_with(shown.substr(0, shown.size() - 3)));
    }
}

TEST_CASE("editor: the title takes 60 umlauts in the guide and in the table of all texts, too (#2825)",
          "[ui][editor]") {
    std::string umlauts;
    for (int n = 0; n < 60; ++n) {
        umlauts += "\xC3\xBC";
    }
    {
        Hands h({}, {1280, 720}, Language::english, EditorPage::name);
        h.click(editor_spot::kTitle);
        h.fields.ctrl('a');
        h.fields.clipboard = umlauts + "x";
        h.fields.ctrl('v');
        CHECK(h.work().plan().title == umlauts);
    }
    Hands h({}, {1280, 720}, Language::english, EditorPage::texts);
    h.click(texts_spot::kMainText);  // the first line of the table: the name of the campaign
    h.fields.ctrl('a');
    h.fields.clipboard = umlauts + "x";
    h.fields.ctrl('v');
    CHECK(h.work().plan().title == umlauts);
}

TEST_CASE("editor, list of mistakes: SHOW ME for a star that cannot be settled leaves its name alone (#2822)",
          "[ui][editor][showme]") {
    Hands h;
    editor::Plan plan = h.work().plan();
    plan.tasks.push_back(*editor::new_task(editor::Card::settle, plan, h.work().galaxy(), false));
    plan.tasks.back().name = "Lantern";
    plan.tasks.back().star = 7;  // the black hole of the made-up galaxy
    REQUIRE(h.work().change("s", plan).empty());
    h.open_list();
    h.choose("cannot be settled");
    h.fields.key(Key::enter);
    const int focus = h.page<MapRulesScreen>().focus();
    CHECK(focus != rules_spot::kNameField);
    CHECK(focus >= rules_spot::kRuleField);
    const auto all = h.spots();
    const auto at = std::ranges::find(all, focus, &EditorScreen::Spot::id);
    REQUIRE(at != all.end());
    CHECK(at->label == "Lantern");  // the field with the star is lit
    h.fields.type("x");
    CHECK(h.work().plan().tasks.back().name == "Lantern");
}

TEST_CASE("editor: PLAY IT keeps the own version beside the other one, on every page (#2888)", "[ui][editor][check]") {
    for (const EditorPage page :
         {EditorPage::words, EditorPage::chart, EditorPage::rules, EditorPage::check, EditorPage::texts}) {
        CAPTURE(static_cast<int>(page));
        Hands t({}, {1280, 720}, Language::english, page);
        REQUIRE(t.work().type(editor::Work::Text::title, "t", "Mine").empty());
        REQUIRE(t.work().save_now());
        const fs::path folder = t.work().folder();
        std::ofstream(folder / "text" / "en.json", std::ios::binary)
            << R"({"title": "Theirs", "map.briefing": "a", "end.title": "b", "end.text": "c"})";
        t.work().look_outside();
        REQUIRE(t.work().lamp() == editor::Work::Lamp::outside);
        REQUIRE(t.work().type(editor::Work::Text::title, "t", "Mine and better").empty());
        t.fields.stack.tick();
        t.click(editor_spot::kPlay);
        CHECK(t.played == 1);
        const auto again = editor::Work::open(folder, t.root, made_up_look());
        REQUIRE(again.has_value());
        CHECK((*again)->plan().title == "Mine and better");
        fs::remove_all(t.root);
    }
}

TEST_CASE("editor, list of mistakes: F8 right after typing goes to the next one (#2684)", "[ui][editor][showme]") {
    const auto damage = [](editor::Work& work) { return many_mistakes(work, 3); };
    for (const EditorPage from : {EditorPage::chart, EditorPage::rules}) {
        INFO("page " << static_cast<int>(from));
        Hands plain(damage, {1280, 720}, Language::english, from);
        Hands typed(damage, {1280, 720}, Language::english, from);
        for (Hands* h : {&plain, &typed}) {
            h->desk->place.rules.station = "map";
            // The page was opened without a map: a change lets it read this one.
            REQUIRE(h->work().type(editor::Work::Text::title, "title", "A name").empty());
            h->work().finish_typing();
            h->function(8);
            h->function(8);
        }
        REQUIRE(typed.work().type(editor::Work::Text::title, "title", "Another name").empty());
        REQUIRE(typed.work().checking());
        const auto stands = [](Hands& h) {
            const auto& r = h.desk->place.rules;
            return std::format("rule {} of kind {}, tab {}, focus {}", r.rule ? static_cast<int>(r.rule->number) : -1,
                               r.rule ? static_cast<int>(r.rule->kind) : -1, static_cast<int>(r.tab),
                               h.desk->place.focus);
        };
        INFO("before: " << stands(plain) << " / " << stands(typed));
        CHECK((from != EditorPage::rules || plain.desk->place.rules.rule.has_value()));
        plain.function(8);
        typed.function(8);
        INFO("after: " << stands(plain) << " / " << stands(typed));
        CHECK_FALSE(typed.work().checking());
        CHECK(typed.work().points().size() == 3);
        CHECK(typed.desk->place.page == plain.desk->place.page);
        CHECK(typed.desk->place.chart.station == plain.desk->place.chart.station);
        CHECK(typed.desk->place.rules.rule == plain.desk->place.rules.rule);
    }
}
