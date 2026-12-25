// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The faults of the guide that its reader and its first tester found (#1069, #1079, #1080, #1085, #1087, #1088, #1097),
// each played with the tutorial or a changed copy of it. Needs MOO2_LBX_DIR.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "../test_tmp.hpp"
#include "openmoo2/app/save_slots.hpp"
#include "openmoo2/core/config_file.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/ui/assets.hpp"
#include "openmoo2/ui/landing_screen.hpp"
#include "openmoo2/ui/message_box.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"
#include "tutorial_play.hpp"

using namespace openmoo2;
using namespace openmoo2::test::tutorial;

namespace {

// Steps by their number from 0.
constexpr std::size_t kLook = 6, kBuild = 8, kScout = 10, kLanded = 15;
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
            play.stack.handle(key(ui::Key::enter));
            for (int i = 0; i < 20; ++i) {
                play.step();
            }
            CHECK(play.stack.top()->name() == "titled-box");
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
    // To the defeat at the end of the first turn, then YES to the question.
    while (play.ticks < kMostTicks && !(play.session.campaign && play.session.campaign->run.attempts == 2)) {
        play.step();
        const std::string_view name = play.stack.top()->name();
        if (play.session.campaign && play.session.campaign->map_ended() && play.ticks % 20 == 0 &&
            (name == "titled-box" || name == "confirm-box")) {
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
    CHECK(play.stack.top()->name() == "titled-box");  // the goals
    CHECK(play.session.campaign->guide_step == 32);
    CHECK_FALSE(play.session.campaign->guide_to_end);
}

TEST_CASE("guide faults: a page no box can hold is named (#1088, needs MOO2_LBX_DIR)",
          "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    Play play(data_dir(), folder("guide-long"), 0, 0);  // opens the data
    const fs::path root = folder("guide-long-copy");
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

TEST_CASE(
    "tutorial: in the battle a click on the middle of the mark counts, whichever pointer is shown (#1091, needs "
    "MOO2_LBX_DIR)",
    "[app][campaign][tutorial][data]") {
    if (data_dir().empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    constexpr std::size_t kNear = 24, kFire = 25;
    for (const std::int32_t width : {640, 1280}) {  // the original's panel, and the tiles
        for (const bool system : {true, false}) {
            CAPTURE(width, system);
            Play play(data_dir(), folder("guide-pointer"), 0, 40);
            play.surface.set_width(width);
            play.stack.set_canvas({width, 480});
            play.stack.set_system_pointer(system);
            while (play.guide->step() < kNear && play.ticks < kMostTicks) {
                play.step();
            }
            REQUIRE(play.guide->step() == kNear);
            // The point of the pointer that counts goes to the middle of what is marked.
            const std::int32_t hot = system ? ui::kSystemPointerHot : ui::kBattlePointerHot;
            int clicks = 0;
            for (int rest = 0; play.guide->step() <= kFire && play.ticks < kMostTicks; ++rest) {
                play.step();
                const auto& box = play.guide->layer().shown();
                if (!box || !box->mark || rest < 12) {
                    continue;
                }
                const render::Rect at = box->mark->place;
                // The small map belongs to the panel, where the corner of every pointer counts.
                const bool panel = at.y >= 480 - 129;
                const std::int32_t off = panel ? 0 : hot;
                CHECK(click(play, {at.x + at.w / 2 - off, at.y + at.h / 2 - off}));
                ++clicks;
                rest = 0;
            }
            CHECK(play.guide->step() == kFire + 1);
            CHECK(clicks ==
                  (width == 640 ? 3 : 2));  // the small map (not needed on a wide picture), the cell, the enemy
        }
    }
}
