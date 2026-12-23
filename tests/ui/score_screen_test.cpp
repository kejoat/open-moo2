// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The score screen and the hall of fame table without game data: input and the follow-up step
// (docs/re/hall-of-fame.md). Data-gated comparison with captures: score_screen_data_test.cpp.
#include "openmoo2/ui/score_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

#include "width_change.hpp"

using namespace openmoo2;

namespace {

ui::InputEvent click(ui::MouseButton button) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.button = button;
    e.pos = {320, 240};
    return e;
}

ui::InputEvent key() {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::key_down;
    e.key = ui::Key::space;
    return e;
}

}  // namespace

TEST_CASE("score screen: a key or a left click goes on, nothing else does", "[ui][score]") {
    int followed = 0;
    ui::ScoreScreen screen(sim::ScoreView{}, std::make_shared<ui::ScoreArt>(), [&followed] {
        ++followed;
        return ui::Transition::pop();
    });
    ui::InputEvent move;
    move.type = ui::InputEvent::Type::mouse_move;
    CHECK(screen.handle(move).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(click(ui::MouseButton::right)).kind == ui::Transition::Kind::stay);
    CHECK(followed == 0);
    CHECK(screen.handle(click(ui::MouseButton::left)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(key()).kind == ui::Transition::Kind::pop);
    CHECK(followed == 2);
}

TEST_CASE("hall of fame screen: any key or left click closes it, or goes to the follow-up", "[ui][score]") {
    ui::HallScreen plain(sim::HallOfFame{}, std::make_shared<ui::HallArt>());
    CHECK(plain.handle(click(ui::MouseButton::right)).kind == ui::Transition::Kind::stay);
    CHECK(plain.handle(key()).kind == ui::Transition::Kind::pop);
    ui::HallScreen chained(sim::HallOfFame{}, std::make_shared<ui::HallArt>(), [] { return ui::Transition::quit(); });
    CHECK(chained.handle(click(ui::MouseButton::left)).kind == ui::Transition::Kind::quit);
}

TEST_CASE("score screen: drawing without fonts or pictures does not fail", "[ui][score]") {
    ui::Surface surface;
    ui::draw_score(surface, ui::ScoreArt{}, sim::ScoreView{});
    ui::draw_hall(surface, ui::HallArt{}, sim::HallOfFame{});
    SUCCEED();
}

TEST_CASE("width change: the score and the hall of fame", "[ui][wide]") {
    auto score = std::make_shared<ui::ScoreArt>();
    score->background = test::patterned_painting();
    test::check_width_change([&] { return std::make_unique<ui::ScoreScreen>(sim::ScoreView{}, score); });
    auto hall = std::make_shared<ui::HallArt>();
    hall->background = test::patterned_painting();
    test::check_width_change([&] { return std::make_unique<ui::HallScreen>(sim::HallOfFame{}, hall); });
}
