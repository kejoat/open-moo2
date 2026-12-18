// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The score screen and the hall of fame table without game data: input and the follow-up step
// (docs/re/hall-of-fame.md). Data-gated comparison with captures: score_screen_data_test.cpp.
#include "openmoo2/ui/score_screen.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>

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

TEST_CASE("score screen: the icon rows keep their counts and races, are shuffled and stay the same per view",
          "[ui][score]") {
    sim::ScoreView view;
    view.turns = 300;
    view.people = 100;
    view.captured_colonists = 5;
    view.people_icons = {0, 0, 0, 0, 0, 3, 3, 3, 7, 7, 7, 7, 7, 7, 9, 9};
    view.eliminated.push_back({1, 4, 0, {}});
    view.eliminated.push_back({2, 6, 0, {}});
    const auto layout = ui::score_icon_layout(view);
    CHECK(layout == ui::score_icon_layout(view));
    std::array<int, 14> people{}, gold{};
    int total_people = 0, total_gold = 0;
    bool shuffled = false;
    for (std::size_t i = 0; i < layout.size(); ++i) {
        const ui::ScoreIcon& icon = layout[i];
        CHECK(icon.job < 3);
        if (icon.gold) {
            ++gold[icon.race];
            ++total_gold;
        } else {
            ++people[icon.race];
            ++total_people;
            shuffled = shuffled || (i < view.people_icons.size() && icon.race != view.people_icons[i]);
        }
    }
    CHECK(total_people == 16);
    CHECK(people[0] == 5);
    CHECK(people[7] == 6);
    CHECK(total_gold == 5);
    CHECK(gold[4] + gold[6] == 5);
    CHECK(shuffled);
    view.turns = 301;
    CHECK_FALSE(layout == ui::score_icon_layout(view));
}
