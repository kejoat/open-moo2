// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The score screen and the hall of fame table without game data: input and the follow-up step
// (docs/re/hall-of-fame.md). Data-gated comparison with captures: score_screen_data_test.cpp.
#include "openmoo2/ui/score_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent click(ui::MouseButton button) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = {320, 240};
    return e;
}

// Input events for the screen under test.
ui::InputEvent key(ui::Key which = ui::Key::space) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = which;
    return e;
}

}  // namespace

TEST_CASE("score screen: a key or a left click goes on, nothing else does", "[ui][score]") {
    int followed = 0;
    ui::ScoreScreen screen(sim::ScoreView{}, std::make_shared<ui::ScoreArt>(), [&followed] {
        ++followed;
        return ui::Transition::pop();
    });
    openmoo2::test::walk_held(screen);
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    CHECK(screen.handle(move).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(click(ui::MouseButton::right)).kind == ui::Transition::Kind::stay);
    CHECK(followed == 0);
    CHECK(screen.handle(click(ui::MouseButton::left)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::pop);
    CHECK(followed == 2);
}

TEST_CASE("hall of fame screen: any key, a left or a right click closes it, or goes to the follow-up (#1849)",
          "[ui][score]") {
    ui::HallScreen plain(sim::HallOfFame{}, std::make_shared<ui::HallArt>());
    CHECK(plain.handle(click(ui::MouseButton::right)).kind == ui::Transition::Kind::pop);
    CHECK(plain.handle(click(ui::MouseButton::middle)).kind == ui::Transition::Kind::stay);
    CHECK(plain.handle(key()).kind == ui::Transition::Kind::pop);
    ui::HallScreen chained(sim::HallOfFame{}, std::make_shared<ui::HallArt>(), [] { return ui::Transition::quit(); });
    CHECK(chained.handle(click(ui::MouseButton::left)).kind == ui::Transition::Kind::quit);
    CHECK(chained.handle(click(ui::MouseButton::right)).kind == ui::Transition::Kind::quit);
}

TEST_CASE("score screen and table: the original's keys in Classic", "[ui][score]") {
    using Kind = ui::Transition::Kind;
    const auto art = std::make_shared<ui::ScoreArt>();
    const auto opened = [&art] {
        return ui::ScoreScreen(sim::ScoreView{}, art, {}, "text", ui::EndPageKeys::original);
    };
    // The page: Escape, Enter and the left button open the message; other keys and the right button do nothing.
    for (const ui::InputEvent& e : {key(ui::Key::escape), key(ui::Key::enter), click(ui::MouseButton::left)}) {
        auto screen = opened();
        CHECK(screen.handle(e).kind == Kind::stay);
        CHECK(screen.message_open());
    }
    auto screen = opened();
    CHECK(screen.handle(key()).kind == Kind::stay);
    CHECK(screen.handle(click(ui::MouseButton::right)).kind == Kind::stay);
    CHECK_FALSE(screen.message_open());
    // The message box: Enter and either button close it, Escape and other keys do not.
    REQUIRE(screen.handle(key(ui::Key::enter)).kind == Kind::stay);
    REQUIRE(screen.message_open());
    CHECK(screen.handle(key(ui::Key::escape)).kind == Kind::stay);
    CHECK(screen.handle(key()).kind == Kind::stay);
    CHECK(screen.handle(click(ui::MouseButton::middle)).kind == Kind::stay);
    CHECK(screen.handle(key(ui::Key::enter)).kind == Kind::pop);
    CHECK(screen.handle(click(ui::MouseButton::left)).kind == Kind::pop);
    CHECK(screen.handle(click(ui::MouseButton::right)).kind == Kind::pop);

    ui::HallScreen table(sim::HallOfFame{}, std::make_shared<ui::HallArt>(), {}, ui::EndPageKeys::original);
    CHECK(table.handle(key()).kind == Kind::stay);
    CHECK(table.handle(click(ui::MouseButton::right)).kind == Kind::stay);
    CHECK(table.handle(key(ui::Key::escape)).kind == Kind::pop);
    CHECK(table.handle(key(ui::Key::enter)).kind == Kind::pop);
    CHECK(table.handle(click(ui::MouseButton::left)).kind == Kind::pop);
}

TEST_CASE("score screen and table: a click counts when the button is let go", "[ui][score]") {
    ui::ScreenStack stack;
    ui::InputEvent up = click(ui::MouseButton::left);
    up.type = ui::InputEvent::Type::mouse_up;
    SECTION("page and box") {
        auto page = std::make_unique<ui::ScoreScreen>(sim::ScoreView{}, std::make_shared<ui::ScoreArt>(),
                                                      std::function<ui::Transition()>{}, "text");
        const ui::ScoreScreen& shown = *page;
        stack.reset(std::move(page));
        stack.handle(up);  // the release of the click that ended the clip before
        CHECK_FALSE(shown.message_open());
        stack.handle(click(ui::MouseButton::left));
        CHECK_FALSE(shown.message_open());
        stack.handle(up);
        CHECK(shown.message_open());
        stack.handle(click(ui::MouseButton::left));
        CHECK_FALSE(stack.finished());
        stack.handle(up);
        CHECK(stack.finished());
    }
    SECTION("table") {
        stack.reset(std::make_unique<ui::HallScreen>(sim::HallOfFame{}, std::make_shared<ui::HallArt>()));
        stack.handle(click(ui::MouseButton::left));
        CHECK_FALSE(stack.finished());
        stack.handle(up);
        CHECK(stack.finished());
    }
    SECTION("table, right button") {
        for (const auto keys : {ui::EndPageKeys::any_key, ui::EndPageKeys::original}) {
            stack.reset(std::make_unique<ui::HallScreen>(sim::HallOfFame{}, std::make_shared<ui::HallArt>(),
                                                         std::function<ui::Transition()>{}, keys));
            up.button = ui::MouseButton::right;
            stack.handle(click(ui::MouseButton::right));
            stack.handle(up);
            CHECK(stack.finished() == (keys == ui::EndPageKeys::any_key));
        }
    }
}

TEST_CASE("hall of fame: the glow of the entered row swells and fades one step every six passes", "[ui][score]") {
    ui::HallGlow glow(3, 0);
    std::vector<int> seen;
    for (int step = 0; step < 16; ++step) {
        for (int pass = 0; pass < ui::HallGlow::kPassesPerStep; ++pass) {
            const int before = glow.phase_of(3);
            glow.pass();
            CHECK((pass == ui::HallGlow::kPassesPerStep - 1) == (glow.phase_of(3) != before));
        }
        seen.push_back(glow.phase_of(3));
    }
    CHECK(seen == std::vector<int>{1, 2, 3, 4, 5, 6, 5, 4, 3, 2, 1, 0, -1, 0, 1, 2});
    CHECK(glow.phase_of(4) == 0);  // the other rows keep their colours
    ui::HallGlow none;
    for (int pass = 0; pass < 30; ++pass) {
        none.pass();
    }
    CHECK(none.phase_of(0) == 0);
}

TEST_CASE("score screen: drawing without fonts or pictures does not fail", "[ui][score]") {
    ui::Surface surface;
    ui::draw_score(surface, ui::ScoreArt{}, sim::ScoreView{});
    ui::draw_hall(surface, ui::HallArt{}, sim::HallOfFame{});
    SUCCEED();
}

TEST_CASE("height change: the score and the hall of fame", "[ui][tall]") {
    auto score = std::make_shared<ui::ScoreArt>();
    score->background = test::patterned_painting();
    test::check_height_change([&] { return std::make_unique<ui::ScoreScreen>(sim::ScoreView{}, score); },
                              ui::kScoreLargestCanvas);
    auto hall = std::make_shared<ui::HallArt>();
    hall->background = test::patterned_painting();
    test::check_height_change([&] { return std::make_unique<ui::HallScreen>(sim::HallOfFame{}, hall); },
                              ui::kScoreLargestCanvas);
}

TEST_CASE("score screen and table: a click in any new row goes on", "[ui][score][tall]") {
    for (const std::int32_t y : {0, 479, 480, 599}) {
        CAPTURE(y);
        ui::ScreenStack stack;
        stack.set_canvas({960, 600});
        stack.push(std::make_unique<ui::HallScreen>(sim::HallOfFame{}, std::make_shared<ui::HallArt>()));
        ui::InputEvent e = click(ui::MouseButton::left);
        e.pos = {4, y};
        stack.handle(e);
        e.type = ui::InputEvent::Type::mouse_up;
        stack.handle(e);
        CHECK(stack.finished());
    }
}

TEST_CASE("width change: the score and the hall of fame", "[ui][wide]") {
    auto score = std::make_shared<ui::ScoreArt>();
    score->background = test::patterned_painting();
    test::check_width_change([&] { return std::make_unique<ui::ScoreScreen>(sim::ScoreView{}, score); });
    auto hall = std::make_shared<ui::HallArt>();
    hall->background = test::patterned_painting();
    test::check_width_change([&] { return std::make_unique<ui::HallScreen>(sim::HallOfFame{}, hall); });
}

TEST_CASE("score screen: the factor of a race keeps its zero, whole tenths stay as in the original (#1707)",
          "[ui][score]") {
    const auto text = [](int sum, int percent, int score) {
        sim::FinalScore parts;
        parts.total = static_cast<decltype(parts.total)>(sum);
        parts.percent = static_cast<decltype(parts.percent)>(percent);
        parts.score = static_cast<decltype(parts.score)>(score);
        return ui::score_total_text(parts);
    };
    CHECK(text(100, 100, 100) == "100");
    CHECK(text(100, 240, 240) == "(100 x 2.40) 240");
    CHECK(text(100, 200, 200) == "(100 x 2.0) 200");
    CHECK(text(100, 205, 205) == "(100 x 2.05) 205");  // before: 2.5
    CHECK(text(100, 5, 5) == "(100 x .05) 5");
}
