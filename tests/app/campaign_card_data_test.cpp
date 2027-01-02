// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The page after a map and the card of a campaign in the running program (#2929; needs MOO2_LBX_DIR): the sample "the
// caravan" from its first map to its card in both languages, what follows what, and the same from the file of the run
// after the program has ended at the page. OPENMOO2_PICTURES_DIR: a folder for pictures of every window at three sizes.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "../test_tmp.hpp"
#include "keep_picture.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/ui/campaign_pages.hpp"
#include "openmoo2/ui/campaign_stations_screen.hpp"
#include "openmoo2/ui/surface.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;
using test::StoryProgram;

namespace {

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

// The whole picture as the player sees it at the sizes that are looked at first.
void keep(StoryProgram& p, const std::string& name) {
    const std::string folder = content::environment_variable("OPENMOO2_PICTURES_DIR");
    if (folder.empty()) {
        return;
    }
    for (const render::Size size : {render::Size{1280, 540}, render::Size{960, 720}, render::Size{640, 480}}) {
        p.stack.set_canvas(size);
        p.stack.tick();
        ui::Surface surface;
        p.stack.draw(surface);
        test::keep_picture(fs::path{folder} / std::format("{}-{}x{}.ppm", name, size.w, size.h), surface.pixels(),
                           surface.palette());
    }
}

// Every goal of the map is reached, after so many turns that were really played.
void win(StoryProgram& p, int turns) {
    for (int n = 0; n < turns; ++n) {
        p.session.pending_reports.clear();
        p.session.pending_news.clear();
        const std::string error = app::end_turn(p.session);
        INFO(error);
        REQUIRE(error.empty());
    }
    p.session.pending_reports.clear();
    p.session.pending_news.clear();
    p.end_map_as([](sim::MissionState& state) {
        state.result = "won";
        for (sim::GoalProgress& g : state.goals) {
            g.state = sim::GoalState::reached;
        }
    });
}

// What is told until the player has the map or the menu, a line for each window: its name and its first words.
std::string told(StoryProgram& p, const std::string& picture) {
    std::string out;
    for (int n = 0; n < 40; ++n) {
        for (int k = 0; k < 5 && p.top() == "galaxy-map"; ++k) {
            p.stack.tick();
        }
        if (!p.tells()) {
            return out;
        }
        const std::string words = p.box();
        out += p.top() + " " + words.substr(0, words.find(':')) + "\n";
        CHECK(p.stack.size() == 2);  // the map and this window: none of those before is left behind it
        keep(p, std::format("{}-{}", picture, n + 1));
        p.stack.next_key_counts();  // no player: each window is read once, with and without its picture
        p.press(ui::Key::enter);
    }
    return out;
}

}  // namespace

TEST_CASE("campaign card: the caravan from its first page to its card (needs MOO2_LBX_DIR)",
          "[app][campaign][card][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign("the-caravan");
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        const std::string tongue = german ? "de" : "en";
        CAPTURE(tongue);
        const fs::path saves = test::unique_root("campaign-card") / "saves";
        StoryProgram p{dir, saves, language};
        p.start(package);
        p.read();
        win(p, 3);
        REQUIRE(p.top() == "campaign-result");
        const std::string first = p.box();
        INFO(first);
        CHECK(first.starts_with(german ? "Sieg: Der Brunnen\n" : "Victory: The well\n"));
        CHECK(contains(first, german ? "Spielzüge: 3\n" : "Turns: 3\n"));
        CHECK(contains(first, german ? "Medaille: Gold\n" : "Medal: gold\n"));
        CHECK(contains(first, german ? "Punkte: 200\n" : "Points: 200\n"));  // 60 + 40, and 100 for the speed
        CHECK(contains(first, german ? "Kolonien: 1\n" : "Colonies: 1\n"));
        CHECK(contains(first, german ? "Kann mitkommen: " : "Can come along: "));
        CHECK(contains(first, german ? ", deine Technologien." : ", your technologies."));  // the unit is the data's
        CHECK(contains(first, german ? "Die Truhen sind voll." : "The chests are full."));
        CHECK_FALSE(contains(first, german ? "Spielzeit" : "Playing time"));  // a run by a machine measures none

        {  // The program ends hard at this page: it comes again out of the file of the run.
            StoryProgram q{dir, saves, language};
            q.go_on();
            REQUIRE(q.top() == "campaign-result");
            const std::string again = q.box();
            INFO(again);
            CHECK(again.starts_with(german ? "Sieg: Der Brunnen\n" : "Victory: The well\n"));
            CHECK(contains(again, german ? "Ziele erreicht: 2 / 2\n" : "Goals reached: 2 / 2\n"));
            CHECK(contains(again, german ? "Kolonien: 1\n" : "Colonies: 1\n"));
            CHECK(contains(again, german ? "Kann mitkommen: " : "Can come along: "));
            CHECK(contains(again, german ? "Die Truhen sind voll." : "The chests are full."));
        }

        // The page, then what has come, the briefing and the goals: nothing twice, and nothing in between.
        const std::string order = told(p, "way-" + tongue);
        CHECK(order == (german
                            ? "campaign-result Sieg\ntitled-box Was mitkommt\ntitled-box Der Pass\ntitled-box Ziele\n"
                            : "campaign-result Victory\ntitled-box What comes along\ntitled-box The pass\n"
                              "titled-box Goals\n"));
        p.read();  // the name of the home star

        // The second map is lost once: the page asks, and its first button begins the map anew.
        p.end_map_as([](sim::MissionState& state) { state.result = "lost"; });
        REQUIRE(p.top() == "campaign-result");
        const auto* page = dynamic_cast<const ui::CampaignPage*>(p.stack.top());
        REQUIRE(page != nullptr);
        CHECK(page->buttons().count() == 2);
        CHECK_FALSE(contains(p.box(), german ? "Medaille" : "Medal"));
        keep(p, "lost-" + tongue);
        p.stack.next_key_counts();
        p.press(ui::Key::enter);
        p.read();
        REQUIRE(p.session.campaign);
        CHECK(p.session.campaign->run.station == "pass");
        CHECK(p.session.campaign->run.attempts == 2);
        win(p, 2);
        p.read();
        REQUIRE(p.session.campaign->run.station == "coast");
        win(p, 2);
        for (int n = 0; n < 10 && p.top() != "campaign-card"; ++n) {
            p.press(ui::Key::enter);
        }
        REQUIRE(p.top() == "campaign-card");
        keep(p, "card-" + tongue);
        const std::string card = p.box();
        INFO(card);
        CHECK(card.starts_with(german ? "Kampagne gewonnen: Die Karawane\nDas Meer\nMeister der Straße "
                                      : "Campaign won: The caravan\nThe sea\nMaster of the road "));
        CHECK(contains(card,
                       german ? "1  Der Brunnen | Gold | 3 | 1 | 2 / 2 | " : "1  The well | gold | 3 | 1 | 2 / 2 | "));
        CHECK(
            contains(card, german ? "2  Der Pass | Gold | 2 | 2 | 1 / 1 | " : "2  The pass | gold | 2 | 2 | 1 / 1 | "));
        CHECK(contains(card, german ? "Zusammen |  | 7 | 4 | 4 / 4 | " : "In all |  | 7 | 4 | 4 / 4 | "));
        CHECK(contains(card, german ? "Spielzüge mit Fehlversuchen: 7\n" : "Turns with failed attempts: 7\n"));
        CHECK(contains(card, german ? "niemand blieb zurück" : "nobody was left behind"));
        CHECK_FALSE(contains(card, german ? "jedem Gasthaus" : "every inn"));  // only on hard
        p.press(ui::Key::enter);
        CHECK(p.top() == "main-menu");
        fs::remove_all(saves.parent_path());
    }
}

TEST_CASE("campaign card: another way leads from the card to the stations (needs MOO2_LBX_DIR)",
          "[app][campaign][card][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path saves = test::unique_root("campaign-card-again") / "saves";
    StoryProgram p{dir, saves};
    p.start(test::sample_campaign());
    p.read();
    REQUIRE(app::write_auto_save(p.session).empty());
    p.end_map("won");
    p.read();
    p.choose(0);
    for (int n = 0; n < 10 && p.top() != "campaign-card"; ++n) {
        p.press(ui::Key::enter);
    }
    REQUIRE(p.top() == "campaign-card");
    const std::string card = p.box();
    INFO(card);
    CHECK(contains(card, "Not seen yet: "));
    CHECK(contains(card, " ?"));
    CHECK_FALSE(contains(card, "Medal"));    // the sample has none
    CHECK_FALSE(contains(card, "Battles"));  // it ended before a turn: nothing to compare, and no row of dashes
    keep(p, "card-branches");
    const auto* page = dynamic_cast<const ui::CampaignPage*>(p.stack.top());
    REQUIRE(page != nullptr);
    ui::Surface surface;
    p.stack.draw(surface);
    REQUIRE(page->buttons().count() == 2);
    const render::Rect r = page->buttons().rect(1);
    for (int n = 0; n <= ui::kMarkRestTicks; ++n) {
        p.stack.tick();
    }
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        ui::InputEvent e;
        e.type = type;
        e.button = ui::MouseButton::left;
        e.pos = {r.x + r.w / 2, r.y + r.h / 2};
        p.stack.handle(e);
    }
    CHECK(p.top() == "campaign-stations");
    const auto* stations = dynamic_cast<const ui::CampaignStationsScreen*>(p.stack.top());
    REQUIRE(stations != nullptr);
    // The run is at its end: every line begins anew, none goes on with it.
    CHECK(std::ranges::none_of(stations->rows(), &ui::StationRow::go_on));
    p.press(ui::Key::escape);
    CHECK(p.top() == "campaign-card");  // it stays below
    fs::remove_all(saves.parent_path());
}
