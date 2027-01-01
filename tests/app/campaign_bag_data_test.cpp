// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The sample "the-caravan" (#2488) in the running program, its three maps in a row in both languages: what the player
// has at the end of a map comes along with the names of his data on a page before the briefing, also when the program
// ends between two maps, and he plays on with it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/app/src/campaign_boxes.hpp"
#include "../../src/app/src/campaign_leaders.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/campaign_game.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/render/text.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/ui/assets.hpp"
#include "story_program.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kTreasury = 0x32, kExperience = 0x24, kStatus = 0x39, kEmployer = 0x3A;

sim::TurnState state_of(const app::Session& s) {
    auto state = save::to_turn_state(*s.save, "s");
    REQUIRE(state.has_value());
    return std::move(*state);
}
std::int64_t money(const app::Session& s) {
    return static_cast<std::int32_t>(state_of(s).players.u32(0, kTreasury));
}
// How often a leader stands in the lists of the empires, whether he serves or only offers.
std::vector<int> employers(const app::Session& s, int leader) {
    const sim::TurnState state = state_of(s);
    return {state.leaders.i8(leader, kEmployer), state.leaders.u8(leader, kStatus),
            state.leaders.u16(leader, kExperience)};
}
// The player has so much and these leaders at the end of the map.
void at_the_end(app::Session& s, std::int64_t treasury, const std::vector<campaign::BagLeader>& leaders) {
    auto game = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    state->players.w32(0, kTreasury, treasury);
    for (const campaign::BagLeader& l : leaders) {
        state->leaders.w8(l.number, kStatus, 0);
        state->leaders.w8(l.number, kEmployer, 0);
        state->leaders.w16(l.number, kExperience, l.experience);
    }
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    s.save = game;
}

// Every technology that a research field holds, but for the endless levels.
void know_everything(app::Session& s) {
    constexpr int kTech = 0x117, kFirstLevel = 204;
    auto game = std::make_shared<save::SaveFile>(*s.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    for (int t = 1; t < kFirstLevel; ++t) {
        state->players.w8(0, kTech + t, 3);
    }
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    s.save = game;
}

// Stop before Enter would accept the default leaders.
void read_to_leaders(test::StoryProgram& p) {
    for (int i = 0; i < 20 && p.top() != "campaign-leaders"; ++i) {
        p.read(1);
    }
    REQUIRE(p.top() == "campaign-leaders");
}

void click(test::StoryProgram& p, render::Point point) {
    for (int i = 0; i < ui::kMarkRestTicks; ++i) {
        p.stack.tick();
    }
    const auto* screen = p.stack.top();
    const auto at = screen->in_picture(point);
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        if (p.stack.top() == screen) {
            p.stack.handle({.type = type, .pos = at});
        }
    }
}

}  // namespace

TEST_CASE("campaign fleet: choose between two survivors before the briefing (#2525, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign(
        "the-caravan", {{"campaign.json", R"("leaders": { "choose": 2 })", R"("ships": { "choose": 1 })"}});
    for (const auto language : {Language::english, Language::german}) {
        test::StoryProgram p{dir, test::unique_root("campaign-fleet-data") / "saves", language};
        p.start(package);
        p.read();
        REQUIRE(app::end_turn(p.session).empty());
        auto game = std::make_shared<save::SaveFile>(*p.session.save);
        auto state = state_of(p.session);
        state.num_ships = 2;  // no other survivor
        for (int i = 0; i < 2; ++i) {
            for (int k = 0; k < sim::kShipRecord; ++k) {
                state.ships.w8(i, k, 0);
            }
            state.ships.w8(i, 0, 'A' + i);
            state.ships.w8(i, 0x13, 1);
            state.ships.w16(i, 0x72, 72 - i);  // A is marked at the start
            state.ships.w16(i, 0x74, -1);
        }
        REQUIRE_FALSE(save::apply_turn_state(*game, state, "s").has_value());
        p.session.save = game;
        p.end_map_as([](sim::MissionState& map) { map.result = "won"; });
        read_to_leaders(p);
        ui::Surface surface;
        p.stack.draw(surface);
        p.press(ui::Key::space);
        p.press(ui::Key::down);
        p.press(ui::Key::space);
        p.press(ui::Key::enter);
        REQUIRE(p.session.campaign->run.station == "pass");
        const auto& along = p.session.campaign->along;
        REQUIRE(along.ships.size() == 1);
        CHECK(along.ships.front().design.name == "B");
        CHECK(along.ships.front().experience == 71);
        CHECK(along.ship_results.front() == sim::ShipPass::left);
    }
}

TEST_CASE("campaign bag: closing the program at the choice keeps the answer before it (#2524, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package =
        test::sample_campaign("the-caravan", {{"campaign.json", R"("links": [{ "on": "won", "to": "pass" }])",
                                               R"("links": [{ "on": "won", "to": "fork" }])"},
                                              {"campaign.json", R"("nodes": [)", R"("nodes": [
                            { "id": "fork", "kind": "choice", "title": "pass.title", "text": "pass.title", "options": [
                              { "id": "short", "text": "coast.title", "to": "coast" },
                              { "id": "long", "text": "pass.title", "to": "pass" }] },)"}});
    const auto saves = test::unique_root("campaign-closed") / "saves";
    const std::vector<campaign::BagLeader> bag{{7, 80}, {20, 400}, {33, 20}};
    {
        test::StoryProgram p{dir, saves, Language::english};
        p.start(package);
        p.read();
        REQUIRE(app::end_turn(p.session).empty());
        at_the_end(p.session, 500, bag);
        p.end_map_as([](sim::MissionState& state) { state.result = "won"; });
        p.read();
        p.choose(1);
        read_to_leaders(p);
    }  // the window is closed on the page of the choice
    test::StoryProgram p{dir, saves, Language::english};
    p.go_on();
    read_to_leaders(p);  // not the fork again
    p.press(ui::Key::enter);
    p.read(1);
    REQUIRE(p.session.campaign);
    CHECK(p.session.campaign->run.station == "pass");
    CHECK(p.session.campaign->run.decisions.size() == 1);
    CHECK(p.session.campaign->run.bag.leaders == bag);
    CHECK(p.session.campaign->along.leaders == std::vector<campaign::BagLeader>{{7, 80}, {20, 400}});
}

TEST_CASE("campaign fleet: D opens the list of the ships on every page of the report (#2525, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    test::StoryProgram p{dir, test::unique_root("campaign-report") / "saves", Language::english};
    std::string lines;
    for (int i = 0; i < 50; ++i) {
        lines += "\n- line " + std::to_string(i);
    }
    for (const int page : {0, 1, 2}) {
        CAPTURE(page);
        bool left = false;
        p.stack.request(app::show_campaign_boxes(
            p.session, {{.title = "Report", .text = lines, .details = "\n1. Courier"}},
            [&left] {
                left = true;
                return ui::Transition::stay();
            },
            ui::BoxPlace::screen));
        for (int i = 0; i < page; ++i) {
            p.press(ui::Key::enter);
        }
        REQUIRE(p.box().find("- line") != std::string::npos);
        p.press(ui::Key::character, 'd');
        CHECK(p.box().find("Courier") != std::string::npos);
        CHECK_FALSE(left);
        p.press(ui::Key::escape);
        CHECK(left);
    }
}

TEST_CASE("campaign: a reserved leader leaves the choice to the others (#2543, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign(
        "the-caravan", {{"campaign.json", R"("id": "pass",)", R"("id": "pass", "reserved_leaders": [20],)"}});
    test::StoryProgram p{dir, test::unique_root("reserved-leader") / "saves", Language::english};
    p.start(package);
    p.read();
    REQUIRE(app::end_turn(p.session).empty());
    at_the_end(p.session, 500, {{7, 80}, {20, 400}, {33, 20}, {34, 10}});
    p.end_map_as([](sim::MissionState& state) { state.result = "won"; });
    read_to_leaders(p);
    p.press(ui::Key::enter);
    REQUIRE(p.session.campaign->run.station == "pass");
    CHECK(p.session.campaign->along.leaders == std::vector<campaign::BagLeader>{{7, 80}, {33, 20}});
    CHECK(employers(p.session, 20).front() == -1);
}

TEST_CASE("campaign bag: choose, load the first turn and choose again on defeat (#2524, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign("the-caravan");
    for (const auto language : {Language::english, Language::german}) {
        const auto saves = test::unique_root("campaign-leaders") / "saves";
        const std::vector<campaign::BagLeader> bag{{7, 80}, {20, 400}, {33, 20}};
        {
            test::StoryProgram p{dir, saves, language};
            p.start(package);
            p.read();
            REQUIRE(app::end_turn(p.session).empty());
            at_the_end(p.session, 500, bag);
            p.end_map_as([](sim::MissionState& state) { state.result = "won"; });
            read_to_leaders(p);
            CHECK(p.session.campaign->run.station == "well");
            p.press(ui::Key::escape);
            REQUIRE(p.top() == "confirm-box");
            p.press(ui::Key::escape);
            REQUIRE(p.top() == "campaign-leaders");
            ui::Surface surface;
            p.stack.draw(surface);
            p.press(ui::Key::space);  // leave 20 behind
            p.press(ui::Key::down);
            p.press(ui::Key::down);
            p.press(ui::Key::space);  // take 33 instead
            p.press(ui::Key::enter);
            REQUIRE(p.session.campaign->run.station == "pass");
            CHECK(p.session.campaign->along.leaders == std::vector<campaign::BagLeader>{{7, 80}, {33, 20}});
        }
        test::StoryProgram p{dir, saves, language};
        p.go_on();
        REQUIRE(p.session.campaign);
        CHECK(p.session.campaign->chose_leaders);
        CHECK(p.session.campaign->along.leaders == std::vector<campaign::BagLeader>{{7, 80}, {33, 20}});
        p.read();
        CHECK(employers(p.session, 33) == std::vector<int>{0, 0, 20});
        p.end_map_as([](sim::MissionState& state) { state.result = "lost"; });
        p.read();
        REQUIRE(p.top() == "campaign-result");  // its first button: once more from the start
        p.stack.tick();                         // it asks something, so Enter waits a little longer than in a box
        p.press(ui::Key::enter);
        REQUIRE(p.top() == "campaign-leaders");
        p.stack.set_canvas({1280, 720}, {.now = true});
        ui::Surface surface;
        p.stack.draw(surface);
        const auto fonts = p.session.assets->fonts();
        REQUIRE(fonts);
        // The line about the others has no second one: a longer one ran out of the box (#2863).
        render::TextStyle line;
        line.font = ui::kNoticeFont;
        line.outline_style = 0;
        for (const std::string words :
             {"The others wait for a later map.", "The others stay behind for good.",
              "Only leaders wait for a later map.", "Only ships wait for a later map.",
              "Die übrigen warten auf eine spätere Karte.", "Die übrigen bleiben für immer zurück.",
              "Nur Anführer warten auf eine spätere Karte.", "Nur Schiffe warten auf eine spätere Karte."}) {
            CAPTURE(words);
            CHECK(render::text_width(**fonts, line, render::utf8_to_font_text(words)) <= ui::kNoticeTextWidth);
        }
        render::ParagraphStyle style;
        style.font = ui::kNoticeFont;
        style.outline_style = 0;
        const int pitch = render::layout_paragraph(**fonts, style, "A", ui::kNoticeTextWidth).pitch;
        const auto* screen = dynamic_cast<const app::LeaderBox*>(p.stack.top());
        REQUIRE(screen);
        const auto box = screen->layout();
        CHECK(box.at.y >= 0);
        CHECK(box.at.y + box.body_height + ui::kNoticeExtra <= 480);
        click(p, {box.at.x + 35, box.at.y + 42 + 3 * pitch + 2});  // unmark the first default again
        click(p, {box.at.x + ui::kNoticeBoxWidth / 2, box.at.y + 42 + box.body_height - pitch + 2});
        REQUIRE(p.session.campaign->run.attempts == 2);
        CHECK(p.session.campaign->run.bag.leaders == bag);
        CHECK(p.session.campaign->along.leaders == std::vector<campaign::BagLeader>{{7, 80}});
    }
}

TEST_CASE("campaign bag: the sample with three maps in a row, with the player's data (#2488, needs MOO2_LBX_DIR)",
          "[app][campaign][runs][data]") {
    const std::string dir = content::environment_variable("MOO2_LBX_DIR");
    if (dir.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const auto package = test::sample_campaign("the-caravan");
    CHECK(package->warnings.empty());
    const auto won = [](sim::MissionState& state) { state.result = "won"; };
    auto level = campaign::Level::normal;
    SECTION("Normal") {}
    SECTION("Hard") {
        level = campaign::Level::hard;
    }
    const int pass = level == campaign::Level::hard ? 200 : 250;
    const int coast = 500 - pass + 60;
    for (const Language language : {Language::english, Language::german}) {
        const bool german = language == Language::german;
        CAPTURE(german);
        const std::string leaders = render::utf8_to_font_text(german ? "Anführer: " : "leaders: ");
        const std::string_view page = german ? "Was mitkommt: " : "What comes along: ";
        const fs::path saves = test::unique_root("campaign-caravan") / "saves";
        fs::remove_all(saves);
        std::int64_t usual = 0;
        {
            test::StoryProgram p{dir, saves, language};
            p.start(package, level);
            p.read();
            INFO(p.read_all);
            CHECK(p.read_all.find(page) == std::string::npos);  // nothing yet
            usual = money(p.session);
            REQUIRE(app::end_turn(p.session).empty());
            at_the_end(p.session, 500, {{7, 80}, {20, 400}, {33, 20}});
            p.end_map_as(won);
            // The program ends here, before the result is read to its end.
        }
        test::StoryProgram p{dir, saves, language};
        p.go_on();
        read_to_leaders(p);
        p.press(ui::Key::enter);  // keep the two most experienced
        p.read();
        REQUIRE(p.session.campaign);
        REQUIRE(p.session.campaign->run.station == "pass");
        INFO(p.read_all);
        const std::size_t told = p.read_all.find(page);
        REQUIRE(told != std::string::npos);
        const std::string briefing =
            package->texts.find("pass.briefing", german ? "de" : "en").substr(0, 20);  // its first words
        CHECK(told < p.read_all.find(briefing));
        CHECK(p.read_all.find(german ? "Schwierigkeitsgrad" : "difficulty") != std::string::npos);
        CHECK(p.read_all.find("- " + std::to_string(pass) + " ") != std::string::npos);
        CHECK(p.read_all.find("- 2 " + leaders) != std::string::npos);
        CHECK(money(p.session) == usual + pass);
        CHECK(employers(p.session, 20) == std::vector<int>{0, 0, 400});
        CHECK(employers(p.session, 7) == std::vector<int>{0, 0, 80});
        const std::vector<int> behind = employers(p.session, 33);
        CHECK((behind[0] != 0 || behind[1] != 0));

        for (int turn = 0; turn < 3; ++turn) {  // and the game goes on with them
            REQUIRE(app::end_turn(p.session).empty());
        }
        CHECK(employers(p.session, 20)[2] > 400);
        at_the_end(p.session, 60, {});
        know_everything(p.session);  // as at the end of a long map: too many to be named one by one
        p.read_all.clear();
        p.end_map_as(won);
        p.read();
        REQUIRE(p.session.campaign->run.station == "coast");
        CHECK_FALSE(p.session.campaign->chose_leaders);  // no limit on this map
        INFO(p.read_all);
        CHECK(p.read_all.find("- " + std::to_string(coast) + " ") != std::string::npos);
        CHECK(p.read_all.find("- 3 " + leaders) != std::string::npos);
        CHECK(p.read_all.find(german ? " Technologien\n" : " technologies\n") != std::string::npos);
        CHECK(p.session.campaign->along.technologies.size() > 100);
        CHECK(money(p.session) == usual + coast);
        CHECK(employers(p.session, 33) == std::vector<int>{0, 0, 20});
        REQUIRE(app::end_turn(p.session).empty());
    }
}
