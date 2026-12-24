// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The answers of the dialog of a monster that asks for money (issue #262), without pictures.
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>

#include "openmoo2/ui/monster_demand_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = at;
    return e;
}

// Input events for the screen under test.
ui::Transition::Kind click(ui::MonsterDemandScreen& screen, render::Point at) {
    const auto down = screen.handle(mouse(ui::InputEvent::Type::mouse_down, at)).kind;
    const auto up = screen.handle(mouse(ui::InputEvent::Type::mouse_up, at)).kind;
    return down == ui::Transition::Kind::stay ? up : down;
}

// The dialog and the answer it got.
struct Dialog {
    std::optional<int> answer{};
    ui::MonsterDemandScreen screen;
    explicit Dialog(bool can_pay) : screen(std::make_shared<ui::MonsterDemandArt>(), model(can_pay)) {}
    ui::MonsterDemandScreen::Model model(bool can_pay) {
        ui::MonsterDemandScreen::Model m;
        m.can_pay = can_pay;
        m.star = 1;
        m.map.map_scale = 10;
        m.map.stars = {{.name = "a", .x = 100, .y = 100}, {.name = "b", .x = 300, .y = 200}};
        m.answer = [this](int star) { answer = star; };
        return m;
    }
};

// Its two buttons, and where the star of the demand is drawn.
constexpr render::Point kRefuse{200, 320};
constexpr render::Point kPay{400, 320};
const render::Point kStarA{302 + (100 * 100 * 10) / 3419, 156 + (100 * 100 * 10) / 4256};

}  // namespace

TEST_CASE("monster demand: paying leads to the choice of another star", "[ui][battle]") {
    Dialog d(true);
    using State = ui::MonsterDemandScreen::State;
    CHECK(click(d.screen, kStarA) == ui::Transition::Kind::stay);  // the map answers only after ACCEPT
    CHECK_FALSE(d.answer.has_value());
    CHECK(click(d.screen, kPay) == ui::Transition::Kind::stay);
    CHECK(d.screen.state() == State::choose_star);
    CHECK(click(d.screen, kStarA) == ui::Transition::Kind::pop);
    CHECK(d.answer == 0);
}

TEST_CASE("monster demand: the stars' pictures go on from one dialog to the next (#277)", "[ui][battle]") {
    const auto art = std::make_shared<ui::MonsterDemandArt>();
    ui::MonsterDemandScreen::Model m;
    m.map.map_scale = 10;
    m.map.stars = {{.name = "a", .x = 100, .y = 100, .picture = 0}, {.name = "b", .x = 300, .y = 200, .picture = 0}};
    const ui::MonsterDemandScreen first(art, m);
    CHECK(art->running->map_stars[0] == 2);
    const ui::MonsterDemandScreen second(art, m);
    CHECK(art->running->map_stars[0] == 4);
    const ui::MonsterDemandScreen third(art, m);
    CHECK(art->running->map_stars[0] == ui::kMapStarFrames - 1);  // the last picture stays
}

TEST_CASE("monster demand: a refusal is possible in every state, without the money nothing else", "[ui][battle]") {
    Dialog poor(false);
    CHECK(click(poor.screen, kPay) == ui::Transition::Kind::stay);
    CHECK(poor.screen.state() == ui::MonsterDemandScreen::State::no_money);
    CHECK(click(poor.screen, kStarA) == ui::Transition::Kind::stay);
    CHECK_FALSE(poor.answer.has_value());
    CHECK(click(poor.screen, kRefuse) == ui::Transition::Kind::pop);
    CHECK(poor.answer == -1);

    Dialog rich(true);
    (void)click(rich.screen, kPay);
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(rich.screen.handle(escape).kind == ui::Transition::Kind::pop);
    CHECK(rich.answer == -1);
}

// Seen in the original (2026-12-24): the pressed picture follows the pointer, a star or button counts at the release.
TEST_CASE("monster demand: buttons and stars count where the button is let go (#235)", "[ui][battle]") {
    ui::ScreenStack stack;
    std::optional<int> answer;
    ui::MonsterDemandScreen::Model m;
    m.can_pay = true;
    m.star = 1;
    m.map.map_scale = 10;
    m.map.stars = {{.name = "a", .x = 100, .y = 100}, {.name = "b", .x = 300, .y = 200}};
    m.answer = [&answer](int star) { answer = star; };
    auto owned = std::make_unique<ui::MonsterDemandScreen>(std::make_shared<ui::MonsterDemandArt>(), std::move(m));
    const ui::MonsterDemandScreen& screen = *owned;
    stack.push(std::move(owned));
    using Type = ui::InputEvent::Type;
    using State = ui::MonsterDemandScreen::State;
    const auto drag = [&stack](render::Point from, render::Point to) {
        stack.handle(mouse(Type::mouse_down, from));
        stack.handle(mouse(Type::mouse_move, to));
        stack.handle(mouse(Type::mouse_up, to));
    };
    stack.handle(mouse(Type::mouse_down, kPay));
    CHECK(screen.state() == State::demand);  // held, not yet clicked
    stack.handle(mouse(Type::mouse_move, {300, 100}));
    stack.handle(mouse(Type::mouse_up, {300, 100}));
    CHECK(screen.state() == State::demand);  // let go beside it
    drag({300, 100}, kPay);
    CHECK(screen.state() == State::choose_star);
    stack.handle(mouse(Type::mouse_down, kStarA));
    CHECK_FALSE(answer.has_value());
    stack.handle(mouse(Type::mouse_up, kStarA));
    CHECK(answer == 0);
}
