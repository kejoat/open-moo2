// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Stories with several stations out of the campaign editor, in the program with the player's own data (#1948): built
// with the keys alone, played as a test to each of their endings, and opened again from the list. Needs MOO2_LBX_DIR;
// writes only into a folder of its own.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../test_tmp.hpp"
#include "editor_program.hpp"
#include "openmoo2/app/campaign_editor.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/choice_box.hpp"
#include "openmoo2/ui/editor_chart.hpp"
#include "openmoo2/ui/titled_box.hpp"

using namespace openmoo2;
using namespace openmoo2::test;
using namespace openmoo2::ui::chart_spot;
namespace fs = std::filesystem;

namespace {

ui::ChartScreen& chart_of(Program& p) {
    auto* screen = dynamic_cast<ui::ChartScreen*>(p.stack.top());
    REQUIRE(screen != nullptr);
    return *screen;
}

void tab_to(Program& p, int spot) {
    for (int n = 0; n < 120 && chart_of(p).focus() != spot; ++n) {
        p.press(ui::Key::tab);
    }
    INFO("spot " << spot);
    REQUIRE(chart_of(p).focus() == spot);
}
// Tab to a spot of the chart and Enter.
void press(Program& p, int spot) {
    tab_to(p, spot);
    p.press(ui::Key::enter);
}

// From MAKE YOUR OWN to the chart.
void open_chart(Program& p) {
    p.stack.set_canvas({1280, 720}, {.now = true});  // the picture with the panel beside it
    p.open_list();
    p.press(ui::Key::tab);
    p.press(ui::Key::enter);
    REQUIRE(p.stack.top()->name() == "campaign-editor");
    for (int n = 0; n < 100 && p.editor().focus() != ui::editor_spot::kStory; ++n) {
        p.press(ui::Key::tab);
    }
    p.press(ui::Key::enter);
    CHECK(chart_of(p).station() == "map");
}

// Plays the story as a test: every goal counts as reached, and at a choice the answer with this number is taken. Gives
// the titles of the boxes; it ends at the chart.
std::vector<std::string> play_to_the_end(Program& p, char answer) {
    press(p, ui::editor_spot::kPlay);
    app::EditorTestBar bar(p.session, p.stack);
    std::vector<std::string> titles;
    int maps = 0;
    for (int guard = 0; guard < 600 && p.stack.top()->name() != "campaign-editor"; ++guard) {
        const std::string_view name = p.stack.top()->name();
        if (const auto* box = dynamic_cast<const ui::TitledBoxScreen*>(p.stack.top())) {
            titles.push_back(box->title());
            p.press(ui::Key::enter);
        } else if (name.starts_with("campaign-") && name != "campaign-editor") {  // the page after a map, the card
            titles.emplace_back(name);
            p.press(ui::Key::enter);
        } else if (dynamic_cast<const ui::ChoiceBoxScreen*>(p.stack.top()) != nullptr) {
            titles.emplace_back("?");
            for (int n = 0; n <= ui::kMarkRestTicks; ++n) {  // somebody has seen the box
                p.stack.tick();
            }
            p.press(ui::Key::character, answer);
        } else if (name != "galaxy-map") {
            p.press(ui::Key::enter);  // the name of the home star
        } else {
            for (int n = 0; n < 5; ++n) {
                p.stack.tick();
            }
            if (p.stack.top()->name() == "galaxy-map" && bar.key(press_of(ui::Key::character, 'g', true))) {
                ++maps;
            }
        }
    }
    INFO(maps << " goals");
    REQUIRE(p.stack.top()->name() == "campaign-editor");
    CHECK_FALSE(app::editor_test_runs(p.session));
    return titles;
}

bool has(const std::vector<std::string>& titles, std::string_view title) {
    return std::ranges::find(titles, title) != titles.end();
}

}  // namespace

TEST_CASE("campaign chart: a choice is built with the keys and played to both endings (needs MOO2_LBX_DIR)",
          "[app][editor][chart][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-chart");
    fs::create_directories(root);
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        Program p(dir, root, save::SidecarMode::modern, language);
        open_chart(p);
        // M behind the map, C behind the new one, E for its second answer; then a name for each ending.
        for (const char letter : {'m', 'c', 'e'}) {
            p.press(ui::Key::character, letter);
        }
        const auto name_it = [&](std::string_view station, std::string_view words) {
            for (int n = 0; n < 20 && chart_of(p).station() != station; ++n) {
                p.press(n % 2 == 0 ? ui::Key::up : ui::Key::right);
            }
            REQUIRE(chart_of(p).station() == station);
            tab_to(p, kStationTitle);
            for (const char c : words) {
                p.press(ui::Key::character, c);
            }
            tab_to(p, kChart);
        };
        name_it("ending", "aaa");
        name_it("end", "bbb");
        const editor::Work& work = chart_of(p).work();
        INFO((work.points().empty() ? std::string{} : work.points().front().text.en));
        CHECK(work.points().empty());
        // The galaxies are those the game itself makes.
        const std::string first = work.plan_of("map")->fingerprint, second = work.plan_of("map_2")->fingerprint;
        CHECK(first != second);
        const std::vector<std::string> one = play_to_the_end(p, '1');
        CHECK(has(one, "?"));
        CHECK(has(one, "campaign-result"));
        CHECK(has(one, "campaign-card"));  // the author sees what a player will see (#2929)
        CHECK(has(one, "bbb"));
        CHECK_FALSE(has(one, "aaa"));
        const std::vector<std::string> two = play_to_the_end(p, '2');
        CHECK(has(two, "aaa"));
        CHECK_FALSE(has(two, "bbb"));
        CHECK(has(two, german ? "Karte 2" : "Map 2"));
        // Left, and opened again from the list: the chart comes at once.
        for (int n = 0; n < 5 && p.stack.top()->name() == "campaign-editor"; ++n) {
            p.press(ui::Key::escape);
        }
        REQUIRE(p.stack.top()->name() == "campaign-list");
        p.press(ui::Key::tab);
        p.press(ui::Key::tab);  // START, CHANGE
        p.press(ui::Key::enter);
        CHECK(chart_of(p).work().chart().stations.size() == 5);
        CHECK(chart_of(p).work().chart().find("ending")->title == "aaa");
        p.press(ui::Key::escape);
        fs::remove_all(root / "work");
    }
}

TEST_CASE("campaign chart: every ready-made story can be played to its end (needs MOO2_LBX_DIR)",
          "[app][editor][chart][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-chart-stories");
    fs::create_directories(root);
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    open_chart(p);
    for (int n = 0; n < static_cast<int>(editor::kStories); ++n) {
        INFO("story " << n);
        press(p, kPart + 2);
        press(p, kReadyStory + n);
        const editor::Chart chart = chart_of(p).work().chart();
        const std::vector<std::string> titles = play_to_the_end(p, '1');
        // Everything on the main way was told.
        std::string at = chart.start.front().to;
        while (const editor::ChartStation* s = chart.find(at)) {
            INFO(s->title);
            CHECK((s->kind == editor::StationKind::choice ? has(titles, "?") : has(titles, s->title)));
            at = s->ways.empty() ? std::string{} : s->ways.front().to;
        }
    }
}

TEST_CASE("campaign chart: maps of a campaign with rules of its own are the ones the game makes (needs MOO2_LBX_DIR)",
          "[app][editor][chart][review][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-chart-rules");
    fs::create_directories(root);
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    open_chart(p);
    p.press(ui::Key::character, 's');
    for (int n = 0; n < 5 && p.stack.top()->name() == "campaign-editor"; ++n) {
        p.press(ui::Key::escape);
    }
    REQUIRE(p.stack.top()->name() == "campaign-list");
    // Written by hand: other rules, among them one that changes galaxies.
    const std::vector<fs::path> made = app::campaigns_in(editor::work_folder(root));
    REQUIRE(made.size() == 1);
    std::string text;
    {
        std::ifstream in(made.front() / "campaign.json", std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const std::string usual = "\"preset\": \"recommended\"";
    REQUIRE(text.find(usual) != std::string::npos);
    text.replace(text.find(usual), usual.size(), "\"preset\": \"none\", \"options\": [\"opt.galaxy.no_wormholes\"]");
    std::ofstream(made.front() / "campaign.json", std::ios::binary | std::ios::trunc) << text;
    p.press(ui::Key::tab);
    p.press(ui::Key::tab);  // START, CHANGE
    p.press(ui::Key::enter);
    // The files are another version than the editor has saved: the box asks, and they are taken.
    REQUIRE(p.session.editor_desk.lock()->work->question());
    p.session.editor_desk.lock()->take_version = true;
    p.stack.tick();
    editor::Work& work = *p.session.editor_desk.lock()->work;
    // The first map was made under the other rules: the chart says so, and the game would refuse it.
    while (work.look_at_next_map()) {
    }
    REQUIRE_FALSE(work.points().empty());
    REQUIRE(work.points().front().button.en == "Make it anew");
    REQUIRE(work.repair("g", work.points().front()).fault.en.empty());
    REQUIRE(work.points().empty());
    for (int n = 0; n < 2; ++n) {
        REQUIRE(work.add_station("m", editor::StationKind::map, std::string_view{"map"}).fault.en.empty());
    }
    const std::vector<std::string> titles = play_to_the_end(p, '1');
    CHECK(has(titles, "Map 2"));
    CHECK(has(titles, "Map 3"));
    CHECK(has(titles, "The end"));
}

// How long the galaxy of one map takes, which the chart looks at while nobody does anything. Hidden: run it by its tag.
TEST_CASE("campaign chart: time for the galaxy of a map (needs MOO2_LBX_DIR)", "[.editor-speed][data]") {
    const std::string dir = data_dir();
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = unique_root("campaign-chart-time");
    Program p(dir, root, save::SidecarMode::modern, Language::english);
    open_chart(p);
    editor::Work& work = *p.session.editor_desk.lock()->work;
    const auto begin = std::chrono::steady_clock::now();
    constexpr int kSeeds = 20;
    for (std::uint32_t n = 0; n < kSeeds; ++n) {
        REQUIRE(work.another_galaxy("g", 5000 + n).empty());
    }
    const std::chrono::duration<double, std::milli> all = std::chrono::steady_clock::now() - begin;
    WARN("a galaxy: " << all.count() / kSeeds << " ms");
}
