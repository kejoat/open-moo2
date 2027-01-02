// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The faults of the guide that its reader and its first tester found (#1069, #1079, #1080, #1085, #1087, #1088, #1097,
// #1405 to #1409), each played with the tutorial or a changed copy of it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_tmp.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/colonies_list_screen.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/tactical_screen.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"
#include "tutorial_play.hpp"

using namespace openmoo2;
using namespace openmoo2::test::tutorial;

namespace {

// Steps by their number from 0.
constexpr std::size_t kLook = 6, kBuild = 8, kPeople = 9, kScout = 10, kLanded = 15;
constexpr const char* kAnyTime = "\"saving\": \"any_time\"";
constexpr const char* kNever = "\"saving\": \"never\"";

ui::InputEvent key(ui::Key which, int number = 0, char character = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = which;
    e.number = static_cast<decltype(e.number)>(number);
    e.character = static_cast<decltype(e.character)>(character);
    return e;
}

// A new play with its own folder.
fs::path folder(const std::string& name) {
    const fs::path root = test::unique_root(name);
    fs::remove_all(root);
    fs::create_directories(root / "saves");
    return root;
}

// Until the box of this step stands over the map.
void go_to(Play& play, std::size_t step) {
    while (!(play.guide->step() == step && play.guide->layer().shown() && play.stack.top()->name() == "galaxy-map") &&
           play.ticks < kMostTicks) {
        play.step();
    }
    REQUIRE(play.guide->step() == step);
}

// A click as the program hands it on; whether the screens got it.
bool click(Play& play, render::Point at) {
    bool got = false;
    for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
        ui::InputEvent e = mouse(type, at);
        if (!play.guide->mouse(e)) {
            got = got || type == ui::InputEvent::Type::mouse_down;
            play.stack.handle(e);
        }
    }
    return got;
}

void wait(Play& play, int ticks) {
    for (int i = 0; i < ticks; ++i) {
        play.step();
    }
}

// The middle of a button of the box: 0 NEXT or SKIP STEP, 1 END GUIDE.
render::Point box_button(const Play& play, std::size_t n) {
    const render::Rect r = play.guide->layer().layout().value().buttons.at(n);
    return {r.x + r.w / 2, r.y + r.h / 2};
}

// Whether the box of this step stands over the screen (the one of the step before stays until the next drawing).
bool box_of(Play& play, std::size_t step, std::string_view screen) {
    const auto& box = play.guide->layer().shown();
    return play.guide->step() == step && box && play.stack.top()->name() == screen &&
           box->title.find(" " + std::to_string(step + 1) + "/") != std::string::npos;
}

// Presses NEXT and SKIP STEP by hand until the box of this step is there: the guide then does nothing by itself.
void skip_to(Play& play, std::size_t step, std::string_view screen = "galaxy-map") {
    while (!box_of(play, step, screen) && play.ticks < kMostTicks) {
        if (play.ticks % 40 == 0 && play.guide->layer().layout()) {
            click(play, box_button(play, 0));
        }
        play.step();
    }
    INFO("stopped at step " << play.guide->step() + 1 << " on '" << play.stack.top()->name() << "'");
    REQUIRE(box_of(play, step, screen));
}

// Every ship of a group is gone, as after SCRAP.
void lose_ships(Play& play, int group) {
    auto game = std::make_shared<save::SaveFile>(*play.session.save);
    auto state = save::to_turn_state(*game, "s");
    REQUIRE(state.has_value());
    constexpr int kMode = 0x64, kGone = 5;
    int lost = 0;
    for (int s = 0; s < static_cast<int>(state->ships.marks().size()); ++s) {
        if (sim::ship_group(state->ships, s) == group) {
            state->ships.w8(s, kMode, kGone);
            state->ships.set_mark(s, 0);
            ++lost;
        }
    }
    REQUIRE(lost > 0);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "s").has_value());
    play.session.save = game;
}

std::string data_dir() {
    return content::environment_variable("MOO2_LBX_DIR");
}

}  // namespace

TEST_CASE("guide faults: a question beside the game keeps both answers (#1069, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-question"), 0, 40);
    go_to(play, kBuild);  // its way has a question with YES
    auto art = ui::load_confirm_box_art(*play.session.assets);
    auto fonts = play.session.assets->fonts();
    REQUIRE((art && fonts));
    for (const bool beside : {true, false}) {
        for (const int way : {0, 1, 2}) {  // a click on NO, Escape, the letter
            CAPTURE(beside, way);
            int answers = 0;
            auto box = std::make_unique<ui::ConfirmBoxScreen>(*art, *fonts, "Leave?", [&](bool) { ++answers; });
            if (beside) {
                box->set_beside_game();
            }
            const auto buttons = box->held_buttons();
            REQUIRE(buttons.size() == 2);
            const render::Rect no = buttons[1].field;
            play.stack.request(ui::Transition::push(std::move(box)));
            play.stack.tick();
            play.guide->tick();
            play.stack.draw(play.surface);
            play.guide->draw(play.surface);
            REQUIRE(play.stack.top()->name() == "confirm-box");
            CHECK(play.guide->layer().shown().has_value() == !beside);  // over the map, which is on the way
            const render::Point at = play.stack.top()->in_picture(render::Point{no.x + no.w / 2, no.y + no.h / 2});
            const ui::InputEvent press = way == 1 ? key(ui::Key::escape) : key(ui::Key::character, 0, 'n');
            const bool free = way == 0 ? click(play, at) : !play.guide->key(press);
            CHECK(free == beside);
            if (play.stack.top()->name() == "confirm-box") {
                play.stack.handle(key(ui::Key::escape));
            }
            play.stack.tick();
            REQUIRE(play.stack.top()->name() == "galaxy-map");
        }
    }
}

TEST_CASE("guide faults: while the guide clicks only help and settings pass (#1079, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-keys"), 0, 40);
    go_to(play, kBuild);
    const auto check = [&] {
        for (int f = 1; f <= 12; ++f) {
            CAPTURE(f);
            CHECK(play.guide->key(key(ui::Key::function, f)) == (f != 1 && f != 10));
        }
        CHECK(play.guide->key(key(ui::Key::character, 0, 't')));
    };
    check();  // in the lock
    while (play.stack.top()->name() == "galaxy-map" && play.ticks < kMostTicks) {
        play.step();  // the guide presses SKIP STEP itself and goes on
    }
    REQUIRE(play.guide->step() == kBuild);
    check();  // at work
}

TEST_CASE(
    "guide faults: help keeps its way through the lock on another key, an order on F1 has none (#1080, needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-own-keys"), 0, 40);
    go_to(play, kScout);
    const ConfigParse own = parse_config("key_help = F2, none\nkey_end_turn = F1, none\nkey_colonies = none, none\n");
    CHECK(own.warnings.empty());
    play.settings = own.config.comfort;
    CHECK(play.guide->key(key(ui::Key::function, 1)));
    CHECK_FALSE(play.guide->key(key(ui::Key::function, 2)));
    CHECK_FALSE(play.guide->key(key(ui::Key::function, 10)));
    CHECK(play.guide->key(key(ui::Key::function, 4)));
}

TEST_CASE("guide faults: a step whose ships are gone says so and ends (#1079, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool saved : {false, true}) {
        CAPTURE(saved);
        const fs::path root = folder("guide-gone");
        const fs::path campaign = saved ? changed_copy(root, {{kNever, kAnyTime}}) : fs::path{};
        Play play(data_dir(), root, 0, 40, campaign);
        go_to(play, kScout);
        lose_ships(play, 0);
        for (int i = 0; i < 20 && play.stack.top()->name() == "galaxy-map"; ++i) {
            play.step();
        }
        if (saved) {  // the game goes on without the guide, and its goals follow
            CHECK(play.stack.top()->name() == "titled-box");
            CHECK_FALSE(play.guide->running());
            play.stack.next_key_counts();  // no player: the test does not wait
            play.stack.handle(key(ui::Key::enter));
            for (int i = 0; i < 20; ++i) {
                play.step();
            }
            CHECK(play.stack.top()->name() == "campaign-goals");
            continue;
        }
        CHECK(play.stack.top()->name() == "confirm-box");
        play.stack.handle(key(ui::Key::escape));
        for (int i = 0; i < 200; ++i) {
            play.step();
        }
        CHECK(play.stack.top()->name() == "galaxy-map");  // asked once
    }
}

TEST_CASE("guide faults: a map that is played again has its guide (#1085, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = folder("guide-again");
    Play play(data_dir(), root, 0, 40,
              changed_copy(root, {{kNever, kAnyTime},
                                  {"\"goals\": [",
                                   "\"failures\": [{\"id\": \"late\", \"when\": {\"is\": "
                                   "\"turn_reached\", \"turn\": 2}}], \"goals\": ["}}));
    // To the defeat at the end of the first turn, then "Try again" on the page after the map (#2929).
    while (play.ticks < kMostTicks && !(play.session.campaign && play.session.campaign->run.attempts == 2)) {
        play.step();
        const std::string_view name = play.stack.top()->name();
        if (play.session.campaign && play.session.campaign->map_ended() && play.ticks % 20 == 0 &&
            (name == "titled-box" || name == "confirm-box" || name == "campaign-result")) {
            play.stack.next_key_counts();  // no player: the test does not wait
            play.stack.handle(key(ui::Key::enter));
        }
    }
    REQUIRE(play.session.campaign);
    REQUIRE(play.session.campaign->run.attempts == 2);
    CHECK(play.guide->running());
    go_to(play, kLook);
    // A game that was saved before the first step of the map was done, and is loaded.
    REQUIRE(app::save_to_slot(play.session, 3, "first").empty());
    auto again = std::make_shared<app::CampaignGame>(*play.session.campaign);
    again->guide_step = 0;
    play.session.campaign.reset();
    play.guide->tick();
    play.session.campaign = again;
    go_to(play, kLook);
}

TEST_CASE("guide faults: a guide of the first turns leaves goals and result to the map (#1087, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = folder("guide-short");
    Play play(data_dir(), root, 0, 40, changed_copy(root, {{kNever, kAnyTime}}));
    go_to(play, kLook);
    const auto buttons = play.guide->layer().layout().value().buttons;
    click(play, {buttons[1].x + 20, buttons[1].y + 8});  // END GUIDE
    for (int i = 0; i < 20; ++i) {
        play.step();
    }
    CHECK_FALSE(play.guide->running());
    CHECK(play.stack.top()->name() == "campaign-goals");
    CHECK(play.session.campaign->guide_step == 32);
    CHECK_FALSE(play.session.campaign->guide_to_end);
}

TEST_CASE("guide faults: a page no box can hold is named (#1088, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-long-page"), 0, 0);  // opens the data
    const fs::path root = folder("guide-long-page-copy");
    const fs::path copy = changed_copy(root, {});
    std::string text;
    {
        std::ifstream in(copy / "text" / "de.json", std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const std::string at = "\"step.look.1\": \"";
    REQUIRE(text.find(at) != std::string::npos);
    std::string words;
    for (int i = 0; i < 120; ++i) {
        words += "Worte ";
    }
    text.insert(text.find(at) + at.size(), words);
    std::ofstream(copy / "text" / "de.json", std::ios::binary | std::ios::trunc) << text;
    play.options.campaign = content::to_utf8(copy);
    const auto started = app::start_campaign_folder(play.options, play.session);
    REQUIRE_FALSE(started.has_value());
    INFO(started.error());
    CHECK(started.error().find("step.look.1") != std::string::npos);
    CHECK(started.error().find("de.json") != std::string::npos);
    CHECK(started.error().find("en.json") == std::string::npos);
}

TEST_CASE("guide faults: over the question for the new star's name the box speaks of it (#1097, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-star-name"), 0, 40);
    const auto question = [&]() -> const ui::Screen* {
        const auto* landing = dynamic_cast<const ui::LandingScreen*>(play.stack.top());
        return landing != nullptr ? landing->overlay() : nullptr;
    };
    while (!(play.guide->step() == kLanded && play.stack.top()->name() == "landing") && play.ticks < kMostTicks) {
        play.step();
    }
    int drawn = 0;  // the box is made anew when the picture is drawn
    while ((question() == nullptr || drawn == 0) && play.ticks < kMostTicks) {
        if (question() == nullptr && play.ticks % 10 == 0) {
            click(play, {300, 100});  // by hand: while SKIP STEP is at work no letter counts
        }
        play.step();
        drawn += question() != nullptr && play.ticks % 4 == 0 ? 1 : 0;
    }
    REQUIRE(question() != nullptr);
    REQUIRE(play.guide->layer().shown().has_value());
    CHECK(play.guide->step() == kLanded);
    const ui::TutorialBox box = play.guide->layer().shown().value();
    CHECK(box.text.find("This star is yours now") != std::string::npos);
    REQUIRE(box.mark.has_value());
    CHECK(box.mark->kind == ui::TutorialMarkKind::button);
    CHECK_FALSE(play.guide->layer().crowded());
    CHECK_FALSE(play.guide->key(key(ui::Key::character, 0, 'x')));  // a letter of the name
    CHECK_FALSE(click(play, {5, 5}));                               // beside the mark nothing reacts
    while (question() != nullptr && play.ticks < kMostTicks) {
        play.step();  // SKIP STEP presses ACCEPT
    }
    CHECK(play.guide->running());
}

// Right clicks on a grid of places on every screen of the way, while a player does what the box says. A right click
// may open a window that explains something; it never leaves the screen, ends a step or changes the game.
TEST_CASE("guide faults: a right click explains and never leads out of the guide (#1405, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-right"), 0, 0);
    play.stack.set_system_pointer(true);
    const auto right_clicks = [&] {
        const ui::Screen* const screen = play.stack.top();
        const std::string name{screen->name()};
        const std::size_t step = play.guide->step();
        const auto game = play.session.save;
        int explained = 0;
        for (std::int32_t y = 10; y < 480; y += 29) {
            for (std::int32_t x = 10; x < 640; x += 37) {
                for (const auto type : {ui::InputEvent::Type::mouse_down, ui::InputEvent::Type::mouse_up}) {
                    ui::InputEvent e = mouse(type, {x, y});
                    e.button = ui::MouseButton::right;
                    if (!play.guide->mouse(e)) {
                        play.stack.handle(e);
                    }
                }
                explained += play.stack.top() != screen ? 1 : 0;
                for (int i = 0; i < 5 && play.stack.top() != screen; ++i) {
                    play.stack.handle(key(ui::Key::escape));
                    play.stack.tick();
                }
                INFO("right click at " << x << "," << y << " on '" << name << "', step " << step + 1);
                REQUIRE(play.stack.top() == screen);
                REQUIRE(play.guide->step() == step);
                REQUIRE(play.session.save == game);
            }
        }
        return explained;
    };
    std::set<std::string> screens;
    std::set<std::pair<std::size_t, std::string>> seen;
    int explained = 0, on_rules = 0;
    for (int rest = 0; !play.over() && play.ticks < kMostTicks; ++rest) {
        play.step();
        const std::string name{play.stack.top()->name()};
        if (!play.guide->running() && name == "titled-box") {
            play.stack.next_key_counts();  // no player: the test does not wait
            play.stack.handle(key(ui::Key::enter));
            continue;
        }
        if (rest < 40 || play.ticks % 4 != 0) {
            continue;
        }
        const bool boxed = play.guide->layer().shown().has_value();
        if (!boxed && name != "notice-box") {
            continue;
        }
        rest = 0;
        // A place where any click goes on has no mark: there the right button goes on, too.
        if (boxed && play.guide->layer().shown()->mark && seen.emplace(play.guide->step(), name).second) {
            const int here = right_clicks();
            explained += here;
            on_rules += name == "rules" ? here : 0;
            screens.insert(name);
        }
        if (!boxed) {
            click(play, {320, 240});
        } else if (const ui::TutorialBox box = *play.guide->layer().shown(); box.buttons.front() == "Next") {
            click(play, box_button(play, 0));
        } else if (!box.mark) {
            click(play, {320, 240});
        } else {
            const bool banners = box.mark->kind == ui::TutorialMarkKind::line && box.mark->parts.size() > 1;
            const render::Rect at = banners ? box.mark->parts.back() : box.mark->place;
            const std::int32_t off = name == "tactical" && at.y < 480 - 129 ? ui::kSystemPointerHot : 0;
            click(play, {at.x + at.w / 2 - off, at.y + at.h / 2 - off});
        }
    }
    INFO("stopped at step " << play.guide->step() + 1 << " on '" << play.stack.top()->name() << "'");
    CHECK(play.over());
    CHECK(screens.contains("rules"));
    CHECK(screens.contains("build"));
    CHECK(screens.contains("tactical"));
    CHECK(screens.size() >= 15);
    CHECK(explained > 0);
    CHECK(on_rules > 0);  // on an option the page still explains
}

TEST_CASE(
    "guide faults: at a missile warning the box says so, and nothing is locked or clicked away (#1920, needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-warning"), 0, 0);
    bool warned = false;
    for (int rest = 0; !warned && play.ticks < kMostTicks; ++rest) {
        play.step();
        if (rest < 40 || play.ticks % 4 != 0) {
            continue;
        }
        rest = 0;
        if (!play.guide->layer().shown()) {  // a window of the game between two boxes
            if (play.stack.top()->name() != "galaxy-map") {
                play.stack.handle(key(ui::Key::escape));
            }
            continue;
        }
        auto* battle = dynamic_cast<ui::TacticalScreen*>(play.stack.top());
        if (battle == nullptr || battle->run() == nullptr || !battle->waiting()) {
            click(play, box_button(play, 0));
            continue;
        }
        // A warning stands, and every other ship is far from what is looked at.
        auto& s =
            const_cast<sim::TacticalState&>(battle->run()->state);  // NOLINT(cppcoreguidelines-pro-type-const-cast)
        std::vector<std::array<int, 2>> before;
        for (int i = 0; i < s.combat.count; ++i) {
            before.push_back({s.combat.ships.u8(i, sim::sf::grid_x), s.combat.ships.u8(i, sim::sf::grid_y)});
        }
        const auto warning_before = s.step_word;
        const int x = s.combat.ships.u8(s.current, sim::sf::grid_x), y = s.combat.ships.u8(s.current, sim::sf::grid_y);
        for (int i = 1; i < s.combat.count; ++i) {
            if (i != s.current) {
                s.combat.ships.w8(i, sim::sf::grid_x, x < sim::kTacticalGridW / 2 ? sim::kTacticalGridW - 4 : 1);
                s.combat.ships.w8(i, sim::sf::grid_y, y < sim::kTacticalGridH / 2 ? sim::kTacticalGridH - 4 : 1);
            }
        }
        s.step_word = 1;
        wait(play, 8);
        REQUIRE(play.guide->layer().shown());
        if (!play.guide->layer().shown()->text.starts_with("Missiles")) {
            // This step asks for something else.
            for (int i = 0; i < s.combat.count; ++i) {
                s.combat.ships.w8(i, sim::sf::grid_x, before[static_cast<std::size_t>(i)][0]);
                s.combat.ships.w8(i, sim::sf::grid_y, before[static_cast<std::size_t>(i)][1]);
            }
            s.step_word = warning_before;
            click(play, box_button(play, 0));
            continue;
        }
        warned = true;
        CHECK_FALSE(play.guide->layer().shown()->mark);
        const std::size_t step = play.guide->step();
        ui::InputEvent elsewhere = mouse(ui::InputEvent::Type::mouse_down, {320, 100});
        CHECK_FALSE(play.guide->mouse(elsewhere));  // nothing is locked
        play.guide->press_lost();
        click(play, box_button(play, 0));  // the guide does the step: it leaves the warning to the player
        wait(play, 120);
        CHECK(s.step_word == 1);
        CHECK(play.guide->step() == step);
    }
    CHECK(warned);
}

TEST_CASE("guide faults: a double click on NEXT turns one page and does no step (#1406, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-double"), 0, 0);
    int turned = 0;
    std::size_t last = 0;
    for (int rest = 0; play.guide->step() < 31 && play.ticks < kMostTicks; ++rest) {
        play.step();
        if (rest < 40 || play.ticks % 4 != 0) {
            continue;
        }
        rest = 0;
        if (!play.guide->layer().shown()) {  // a window of the game between two boxes
            if (play.stack.top()->name() != "galaxy-map") {
                play.stack.handle(key(ui::Key::escape));
            }
            continue;
        }
        const ui::TutorialBox box = *play.guide->layer().shown();
        const render::Point at = box_button(play, 0);
        if (box.buttons.front() != "Next") {
            click(play, at);  // SKIP STEP
            continue;
        }
        const std::size_t step = play.guide->step();
        const std::string screen{play.stack.top()->name()};
        const auto game = play.session.save;
        INFO("step " << step + 1 << " on '" << screen << "'");
        click(play, at);
        wait(play, 8);
        REQUIRE(play.guide->layer().shown());
        const std::string next = play.guide->layer().shown()->text;
        CHECK(next != box.text);
        CHECK(play.guide->layer().layout().value().buttons.front().contains(at));  // the button is there again
        click(play, at);
        wait(play, 90);
        CHECK(play.stack.top()->name() == screen);
        CHECK(play.session.save == game);
        REQUIRE(play.guide->layer().shown());
        CHECK(play.guide->layer().shown()->text == next);
        CHECK(play.guide->step() <= step + 1);
        last = play.guide->step();
        ++turned;
    }
    INFO("stopped at step " << play.guide->step() + 1 << " on '" << play.stack.top()->name() << "'");
    CHECK(turned == 4);  // the first page, both of the battle, and the one before INVADE or BOMBARD
    CHECK(last == 30);
}

TEST_CASE(
    "guide faults: after END GUIDE no second click arrives and the map marks nothing (#1406, #1408, needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = folder("guide-end-mark");
    Play play(data_dir(), root, 0, 0, changed_copy(root, {{kNever, kAnyTime}}));
    skip_to(play, kLook);
    wait(play, 8);
    const auto marked = [&]() -> std::optional<std::size_t> {
        const auto* map = dynamic_cast<const ui::GalaxyMapScreen*>(play.stack.top());
        REQUIRE(map != nullptr);
        return map->viewport().marks.hover_star;
    };
    CHECK(marked().has_value());  // the home star
    const render::Point end = box_button(play, 1);
    CHECK_FALSE(click(play, end));
    CHECK_FALSE(play.guide->running());
    CHECK_FALSE(click(play, end));
    wait(play, 20);
    REQUIRE(play.stack.top()->name() == "campaign-goals");
    const auto* behind = dynamic_cast<const ui::GalaxyMapScreen*>(play.stack.under());
    REQUIRE(behind != nullptr);
    CHECK_FALSE(behind->viewport().marks.hover_star.has_value());  // nor behind the goals
    for (int i = 0; i < 5 && play.stack.top()->name() != "galaxy-map"; ++i) {
        play.stack.next_key_counts();  // no player: the test does not wait
        play.stack.handle(key(ui::Key::enter));
        wait(play, 20);
    }
    // Who closes the goals with keys has the keyboard's light at the home star (#1801): the pointer takes it away, and
    // what the guide marked would still be there.
    ui::InputEvent moved;
    moved.type = ui::InputEvent::Type::mouse_move;
    moved.pos = {30, 30};
    play.stack.handle(moved);
    wait(play, 20);
    CHECK_FALSE(marked().has_value());
}

TEST_CASE("guide faults: back on the map the step about people speaks of COLONIES (#1407, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    for (const bool german : {false, true}) {
        CAPTURE(german);
        Play play(data_dir(), folder("guide-people"), 0, 0);
        play.session.language = german ? Language::german : Language::english;
        skip_to(play, kPeople, "colony");
        for (int i = 0; i < 4 && play.stack.top()->name() != "galaxy-map"; ++i) {
            CHECK_FALSE(play.guide->key(key(ui::Key::escape)));
            play.stack.handle(key(ui::Key::escape));
            wait(play, 20);
        }
        REQUIRE(box_of(play, kPeople, "galaxy-map"));
        const std::string text = play.guide->layer().shown()->text;
        CHECK(text.find(german ? "Dr\u00FCcke unten COLONIES" : "Press COLONIES below") != std::string::npos);
        CHECK_FALSE(play.guide->layer().crowded());
        skip_to(play, kPeople + 1);  // SKIP STEP finishes it from here
    }
}

TEST_CASE("guide faults: the summary a right click opens on the list closes with any click (#1409, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-summary"), 0, 0);
    skip_to(play, kBuild);
    const auto middle = [&] {
        const render::Rect r = play.guide->layer().shown().value().mark.value().place;
        return render::Point{r.x + r.w / 2, r.y + r.h / 2};
    };
    CHECK(click(play, middle()));  // COLONIES
    wait(play, 20);
    const auto* list = dynamic_cast<const ui::ColoniesListScreen*>(play.stack.top());
    REQUIRE(list != nullptr);
    CHECK_FALSE(click(play, {600, 240}));  // beside the name nothing reacts
    ui::InputEvent right = mouse(ui::InputEvent::Type::mouse_down, middle());
    right.button = ui::MouseButton::right;
    CHECK_FALSE(play.guide->mouse(right));
    play.stack.handle(right);
    REQUIRE(list->state().summary);
    CHECK(click(play, {600, 240}));
    CHECK(play.stack.top() == list);
    CHECK_FALSE(list->state().summary);
    CHECK_FALSE(click(play, {600, 240}));  // the lock is back
}

// A player who does only what the box says: NEXT, a click on the middle of what is marked, else anywhere. The guide
// itself does nothing here, so a mark beside the place that reacts would hold him up for good.
TEST_CASE(
    "tutorial: who clicks the middle of every mark reaches the end, at every size of the picture and with both "
    "pointers (#1091, #454, needs MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    struct Way {
        std::string_view name;
        render::Size canvas;
        ui::ScreenStack::Chosen chosen;
        bool system;            // the system's pointer, else the original's pictures
        bool changing = false;  // the player goes from one size to the other all the time
    };
    const ui::ScreenStack::Chosen twice{.now = true, .box_factor = 2, .other_canvases = true, .automatic = {960, 540}};
    const ui::ScreenStack::Chosen once{.now = true, .box_factor = 1, .other_canvases = true, .automatic = {854, 480}};
    const std::array<Way, 7> ways{{{"640x480", {640, 480}, {}, true},
                                   {"640x480, original pointer", {640, 480}, {}, false},
                                   {"1280x480 with tiles", {1280, 480}, {}, true},
                                   {"1920x1080 at 1x, boxes twice as large", {1920, 1080}, twice, true},
                                   {"the same, original pointer", {1920, 1080}, twice, false},
                                   {"1280x720 at 1x, boxes in the same dots", {1280, 720}, once, true},
                                   {"1920x1080, now 1x and now automatic", {1920, 1080}, twice, true, true}}};
    for (std::size_t w = 0; w < ways.size(); ++w) {
        const Way& way = ways[w];
        CAPTURE(way.name);
        const bool bombs = w % 2 == 1;
        Play play(data_dir(), folder("guide-marks"), 0, 0);
        play.stack.set_canvas(way.canvas, way.chosen);
        play.stack.set_system_pointer(way.system);
        const std::int32_t hot = way.system ? ui::kSystemPointerHot : ui::kBattlePointerHot;
        bool won = false;
        int clicks = 0, large = 0;
        int same = 0, most = 0;  // clicks on one mark after the other, without anything new
        std::string last;
        std::string crowded;
        for (int rest = 0; !play.over() && play.ticks < kMostTicks; ++rest) {
            play.step();
            won = won || (play.session.campaign && play.session.campaign->state.result == "won");
            const ui::Screen& top = *play.stack.top();
            if (!play.guide->running() && top.name() == "titled-box") {
                play.stack.next_key_counts();            // no player: the test does not wait
                play.stack.handle(key(ui::Key::enter));  // the last box
                continue;
            }
            const auto& box = play.guide->layer().shown();
            if (rest < 12 || play.ticks % 4 != 0) {
                continue;  // the box is made anew when the picture is drawn
            }
            if (!box) {  // a window that only tells something, where the guide is silent: a click closes it
                if (top.name() == "notice-box") {
                    const render::Size picture = play.stack.picture_size();
                    click(play, {picture.w / 2, picture.h / 2});
                    rest = 0;
                }
                continue;
            }
            rest = 0;
            if (++clicks % 3 == 0 && way.changing) {  // as from the page of the settings: this turn no click
                const bool automatic = clicks % 2 == 0;
                play.stack.set_canvas(automatic ? way.chosen.automatic : way.canvas,
                                      automatic ? ui::ScreenStack::Chosen{} : way.chosen);
                continue;
            }
            if (play.guide->layer().crowded()) {
                crowded += std::to_string(play.guide->step() + 1) + " " + std::string{top.name()} + "; ";
            }
            const ui::BoxScale boxes = play.stack.box_scale();
            large += boxes.factor > 1 ? 1 : 0;
            if (box->buttons.front() == "Next") {
                const render::Rect next = play.guide->layer().layout().value().buttons.front();
                click(play, boxes.to_whole(render::Point{next.x + next.w / 2, next.y + next.h / 2}));
                continue;
            }
            if (!box->mark) {
                const render::Size picture = play.stack.picture_size();
                click(play, {picture.w / 2, picture.h / 2});
                continue;
            }
            const ui::TutorialMark& mark = bombs && !box->more_marks.empty() ? box->more_marks.back() : *box->mark;
            const bool banners = mark.kind == ui::TutorialMarkKind::line && mark.parts.size() > 1;
            const render::Rect place = banners ? mark.parts.back() : mark.place;
            const render::Rect at = mark.on_boxes ? boxes.to_whole(place) : place;
            const std::string here = std::to_string(play.guide->step()) + " " + std::string{top.name()} + " " +
                                     std::to_string(at.x) + "," + std::to_string(at.y);
            same = here == last ? same + 1 : 1;
            most = std::max(most, same);
            last = here;
            // The point of the pointer that counts goes to the middle: on the field of a battle it is not the corner.
            const bool field = top.name() == "tactical" && at.y < top.canvas_height() - 129;
            const std::int32_t off = field ? hot : 0;
            CHECK(click(play, {at.x + at.w / 2 - off, at.y + at.h / 2 - off}));
        }
        INFO("stopped at step " << play.guide->step() + 1 << " on '" << play.stack.top()->name() << "' after " << clicks
                                << " clicks; no room for the box at: " << crowded);
        CHECK(play.over());
        CHECK(won);
        CHECK(crowded.empty());
        // A click that counts is followed by some into the time the game needs: a picked line blinks, a turn runs, and
        // TURN rests for 20 ticks after each turn (#1504), so of these clicks (every 12 to 16 ticks) one a turn is
        // lost.
        CHECK(most <= 8);
        CHECK((large > 0) == (way.chosen.box_factor > 1));
    }
}

// A page that is longer than its box is told in pieces: NEXT turns them, the marked place reacts and is marked only
// at the last one, and another language begins anew (#2009).
TEST_CASE("guide faults: a long page is turned piece by piece (needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = folder("guide-pieces");
    const fs::path copy = changed_copy(root, {{kNever, kAnyTime}});
    for (const auto& [language, letter] : {std::pair{"de", 'd'}, std::pair{"en", 'e'}}) {
        const fs::path file = copy / "text" / (std::string{language} + ".json");
        std::string text;
        {
            std::ifstream in(file, std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), {});
        }
        const std::string at = "\"step.look.1\": \"";
        const std::size_t from = text.find(at);
        REQUIRE(from != std::string::npos);
        std::size_t to = from + at.size();
        while (text.at(to) != '"' || text.at(to - 1) == '\\') {
            ++to;
        }
        std::string lines;
        for (int k = 1; k <= 10; ++k) {
            lines += std::string{k == 1 ? "" : "\\n"} + letter + std::to_string(k);
        }
        text.replace(from + at.size(), to - from - at.size(), lines);
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    }
    Play play(data_dir(), root, 0, 0, copy);
    play.session.language = Language::german;
    skip_to(play, kLook);
    wait(play, 8);
    const auto shown = [&play] { return play.guide->layer().shown().value(); };
    CHECK(shown().text == "d1\nd2\nd3\nd4\nd5\nd6");
    CHECK(shown().buttons.front() == "Weiter");
    CHECK_FALSE(shown().mark);  // nothing is marked before the page is read
    click(play, box_button(play, 0));
    wait(play, 8);
    CHECK(shown().text == "d7\nd8\nd9\nd10");
    play.session.language = Language::english;
    wait(play, 40);  // new words are deaf to a press for a moment (#1406)
    CHECK(shown().text == "e1\ne2\ne3\ne4\ne5\ne6");
    CHECK_FALSE(shown().mark);
    click(play, box_button(play, 0));
    wait(play, 8);
    CHECK(shown().text == "e7\ne8\ne9\ne10");
    CHECK(play.guide->step() == kLook);
}

namespace {

// Presses the first button of the box, and closes what the game shows between two boxes, until the box of this step
// stands over a battle that waits for an order.
ui::TacticalScreen& battle_of(Play& play, std::size_t step) {
    while (play.ticks < kMostTicks) {
        play.step();
        if (play.ticks % 40 != 0) {
            continue;
        }
        auto* battle = dynamic_cast<ui::TacticalScreen*>(play.stack.top());
        if (box_of(play, step, "tactical") && battle != nullptr && battle->run() != nullptr && battle->waiting()) {
            return *battle;
        }
        if (play.guide->layer().shown()) {
            click(play, box_button(play, 0));
        } else if (play.stack.top()->name() != "galaxy-map") {
            play.stack.handle(key(ui::Key::escape));
        }
    }
    INFO("the battle was not reached");
    REQUIRE(play.ticks < kMostTicks);
    return *dynamic_cast<ui::TacticalScreen*>(play.stack.top());
}

}  // namespace

TEST_CASE("guide faults: NEXT at a missile warning turns no page and reads no step (#2079, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::size_t kNear = 24;  // from 0: the first step with the mark on the radar
    // The step gets a second page, as an author may write it.
    const fs::path root = folder("guide-warning-pages");
    const fs::path campaign = changed_copy(root, {{R"("pages": [{"text": "step.near.1"}])",
                                                   R"("pages": [{"text": "step.near.1"}, {"text": "step.done.1"}])"}});
    Play play(data_dir(), root, 0, 0, campaign);
    ui::TacticalScreen& battle = battle_of(play, kNear);
    const std::string first = play.guide->layer().shown()->text;
    auto& s = const_cast<sim::TacticalState&>(battle.run()->state);  // NOLINT(cppcoreguidelines-pro-type-const-cast)
    // Every other ship is far from what is looked at, and a warning stands.
    const int x = s.combat.ships.u8(s.current, sim::sf::grid_x), y = s.combat.ships.u8(s.current, sim::sf::grid_y);
    for (int i = 1; i < s.combat.count; ++i) {
        if (i != s.current) {
            s.combat.ships.w8(i, sim::sf::grid_x, x < sim::kTacticalGridW / 2 ? sim::kTacticalGridW - 4 : 1);
            s.combat.ships.w8(i, sim::sf::grid_y, y < sim::kTacticalGridH / 2 ? sim::kTacticalGridH - 4 : 1);
        }
    }
    const auto warn = [&](bool on) {
        s.step_word = on ? 1 : 0;
        wait(play, 40);
        REQUIRE(play.guide->layer().shown());
        return play.guide->layer().shown()->text;
    };
    REQUIRE(warn(true).starts_with("Missiles"));
    for (int n = 0; n < 3; ++n) {
        click(play, box_button(play, 0));
        wait(play, 40);
    }
    CHECK(play.guide->step() == kNear);
    CHECK(warn(false) == first);  // the page stands there again
    click(play, box_button(play, 0));
    wait(play, 40);
    const std::string second = play.guide->layer().shown()->text;
    CHECK(second != first);  // and NEXT turns it
    REQUIRE(warn(true).starts_with("Missiles"));
    CHECK(warn(false) == second);
}

TEST_CASE("guide faults: an empty page shows no text of the step before (#2079, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = folder("guide-empty-page");
    const fs::path campaign = changed_copy(root, {});
    const fs::path file = campaign / "text" / "en.json";
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    const std::string name = R"("step.build.1": ")";
    const std::size_t from = text.find(name);
    REQUIRE(from != std::string::npos);
    const std::size_t begin = from + name.size();
    text.erase(begin, text.find('"', begin) - begin);
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    Play play(data_dir(), root, 0, 40, campaign);
    go_to(play, kBuild - 1);
    CHECK_FALSE(play.guide->layer().shown()->text.empty());
    while (!box_of(play, kBuild, "galaxy-map") && play.ticks < kMostTicks) {
        play.step();
    }
    REQUIRE(box_of(play, kBuild, "galaxy-map"));
    CHECK(play.guide->layer().shown()->text.empty());
}

// What the guide costs in every picture, and what making its pages anew would. Hidden: run it by its tag.
TEST_CASE("guide faults: time for a picture of the guide (needs MOO2_LBX_DIR)", "[.guide-speed][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-speed"), 0, 40);
    go_to(play, kBuild);
    const auto metal = ui::load_metal_art(*play.session.assets);
    REQUIRE(metal.has_value());
    const auto time = [](auto&& what) {
        constexpr int kTimes = 400;
        const auto begin = std::chrono::steady_clock::now();
        for (int n = 0; n < kTimes; ++n) {
            what();
        }
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count() / kTimes;
    };
    const std::string text = play.guide->layer().shown()->text;
    std::string longest;
    for (int n = 0; n < 4; ++n) {
        longest += text + " ";
    }
    const double picture = time([&] { play.guide->draw(play.surface); });
    const double split = time([&] { (void)ui::tutorial_text_pages(**metal, text); });
    const double split_long = time([&] { (void)ui::tutorial_text_pages(**metal, longest); });
    WARN("a picture of the guide " << picture << " us; its text of " << text.size() << " letters into pages " << split
                                   << " us, one of " << longest.size() << " letters " << split_long << " us");
}
