// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The diplomacy screen without game data: the treaty text, the mood slider hover and leaving the screen
// (docs/re/diplomacy-screen.md). Data-gated comparison with captures: races_screen_data_test.cpp.
#include "openmoo2/ui/races_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <optional>

#include "held_walk.hpp"
#include "lost_press.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;

namespace {

// Made-up texts and a view with two empires.
ui::RacesTexts texts() {
    ui::RacesTexts t;
    t.research = "R: ";
    t.trade = "T: ";
    t.giving = "G \x82%";
    t.receiving = "V \x82%";
    t.treaties = {"none", "pact", "alliance", "peace", "limited", "war"};
    return t;
}

sim::RacesView two_empires() {
    sim::RacesView view;
    for (std::uint8_t i = 0; i < 2; ++i) {
        sim::RaceRow row;
        row.empire = static_cast<std::uint8_t>(i + 1);
        row.contact = true;
        view.rows.push_back(row);
    }
    view.rows[1].eliminated = true;
    return view;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    e.button = ui::MouseButton::left;
    return e;
}

}  // namespace

TEST_CASE("races screen: treaty text lines, units and the empty first line", "[ui][races]") {
    sim::RaceRow row;
    CHECK(ui::races_treaty_text(texts(), row, 0) == "none");
    row.treaty = 3;
    CHECK(ui::races_treaty_text(texts(), row, 0) == "PEACE");
    row.treaty = 6;  // total war reads as war
    CHECK(ui::races_treaty_text(texts(), row, 0) == "WAR");
    row.treaty = 2;
    row.research = true;
    row.research_rp = -12;
    row.trade = true;
    row.trade_bc = 25;
    CHECK(ui::races_treaty_text(texts(), row, 0) == "ALLIANCE\rR: -12BC\rT: 25BC");
    row.research_rp = 18;
    CHECK(ui::races_treaty_text(texts(), row, 0) == "ALLIANCE\rR: 18RP\rT: 25BC");
    CHECK(ui::races_treaty_text(texts(), row, 1) == "ALLIANCE\rR: 18FP\rT: 25MC");
    row.tribute_taken = 2;
    CHECK(ui::races_treaty_text(texts(), row, 0) == "ALLIANCE\rR: 18RP\rT: 25BC\rV 10%");
    row.tribute_paid = 1;  // paying takes the first line of the two
    CHECK(ui::races_treaty_text(texts(), row, 0) == "ALLIANCE\rR: 18RP\rT: 25BC\rG 5%");
    row.treaty = 0;  // no treaty word: the first line stays empty
    row.research = false;
    row.tribute_paid = 0;
    row.tribute_taken = 0;
    CHECK(ui::races_treaty_text(texts(), row, 0) == "\rT: 25BC");
}

TEST_CASE("races screen: the pointer on a living met empire's slider hovers it", "[ui][races]") {
    ui::RacesScreen screen(two_empires(), std::make_shared<ui::RacesArt>());
    openmoo2::test::walk_held(screen);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 108, 100));
    CHECK(screen.state().hover == 0);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 108, 200));  // the eliminated one has no slider
    CHECK(screen.state().hover == -1);
    screen.handle(mouse(ui::InputEvent::Type::mouse_move, 400, 100));
    CHECK(screen.state().hover == -1);
}

TEST_CASE("races screen: Escape and the RETURN button leave, other keys do nothing", "[ui][races]") {
    ui::RacesScreen screen(two_empires(), std::make_shared<ui::RacesArt>());
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
    ui::InputEvent enter = escape;
    enter.key = ui::Key::enter;
    CHECK(screen.handle(enter).kind == ui::Transition::Kind::stay);
    CHECK(screen.handle(mouse(ui::InputEvent::Type::mouse_down, 570, 442)).kind == ui::Transition::Kind::pop);
    CHECK(screen.handle(mouse(ui::InputEvent::Type::mouse_down, 100, 442)).kind == ui::Transition::Kind::stay);
}

TEST_CASE("races screen: every action ends its mode, and so does a click on any button", "[ui][races]") {
    ui::RacesScreen screen(two_empires(), std::make_shared<ui::RacesArt>());
    int calls = 0;
    const auto count = [&calls](const sim::RaceRow&) {
        ++calls;
        return ui::Transition::stay();
    };
    screen.set_audience_handler(count);
    screen.set_report_handler(count);
    screen.set_war_handler(count);
    screen.set_ignore_handler(count);
    const auto press = [&screen](const render::Rect& r) {
        screen.handle(mouse(ui::InputEvent::Type::mouse_down, r.x + r.w / 2, r.y + r.h / 2));
    };
    for (std::size_t b = 0; b < ui::kRacesButtons.size(); ++b) {
        press(ui::kRacesButtons[b]);
        CHECK(screen.state().mode == static_cast<ui::RacesMode>(b + 1));
        press(ui::races_portrait_rect(0));
        CHECK(calls == static_cast<int>(b) + 1);
        CHECK(screen.state().mode == ui::RacesMode::none);
    }
    press(ui::races_portrait_rect(0));  // without a mode a portrait does nothing
    CHECK(calls == 4);
    press(ui::kRacesButtons[0]);
    press(ui::kRacesButtons[1]);  // another button only leaves the mode
    CHECK(screen.state().mode == ui::RacesMode::none);
    for (std::size_t b = 0; b < 4; ++b) {  // their keys do the same
        ui::InputEvent letter;
        letter.type = ui::InputEvent::Type::key_down;
        letter.key = ui::Key::character;
        letter.character = "ardi"[b];
        screen.handle(letter);
        CHECK(screen.state().mode == static_cast<ui::RacesMode>(b + 1));
        screen.handle(letter);
        CHECK(screen.state().mode == ui::RacesMode::none);
    }
}

TEST_CASE("races screen: drawing without pictures or fonts leaves a black screen and does not fail", "[ui][races]") {
    ui::RacesScreen screen(two_empires(), std::make_shared<ui::RacesArt>());
    ui::Surface surface;
    screen.draw(surface);
    CHECK(surface.pixels().at({100, 100}) == 0);
}

TEST_CASE("races screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][races][speed]") {
    speed_test::check_screen_speed(
        [] { return std::make_unique<ui::RacesScreen>(two_empires(), std::make_shared<ui::RacesArt>()); });
}

TEST_CASE("lost press: races screen (#1507)", "[ui][lost-press]") {
    lost_press::check<ui::RacesScreen>(
        [] { return std::make_unique<ui::RacesScreen>(two_empires(), std::make_shared<ui::RacesArt>()); });
}

// The original clicks what is under the pointer; in the Remake a held spy mode is a drag and clicks nothing.
TEST_CASE("races screen: a held spy mode slid onto RETURN does not leave the screen", "[ui][races]") {
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {40, 16};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(40 * 16, 33);
    auto art = std::make_shared<ui::RacesArt>();
    for (auto& panel : art->mode_buttons) {
        for (auto& mode : panel) {
            mode = {picture, picture};
        }
    }
    art->return_pressed = picture;  // without its picture RETURN is no button
    int ordered = 0;
    auto screen = std::make_unique<ui::RacesScreen>(two_empires(), art);
    screen->set_spy_mode_handler([&ordered](std::uint8_t, std::uint8_t) {
        ++ordered;
        return true;
    });
    std::optional<render::Point> on;
    for (std::int32_t y = 0; y < 440 && !on; y += 4) {
        for (std::int32_t x = 0; x < 640 && !on; x += 4) {
            (void)screen->handle(mouse(ui::InputEvent::Type::mouse_down, x, y));
            if (ordered > 0) {
                on = render::Point{x, y};
            }
            (void)screen->handle(mouse(ui::InputEvent::Type::mouse_up, x, y));
        }
    }
    REQUIRE(on);
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::RacesScreen>(two_empires(), std::make_shared<ui::RacesArt>()));
    stack.push(std::move(screen));
    stack.handle(mouse(ui::InputEvent::Type::mouse_down, on->x, on->y));
    stack.handle(mouse(ui::InputEvent::Type::mouse_move, 570, 442));
    stack.handle(mouse(ui::InputEvent::Type::mouse_up, 570, 442));
    CHECK(stack.size() == 2);
}

TEST_CASE("races screen: the wheel with a spy mode held orders nothing on the next page", "[ui][races]") {
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {40, 16};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(40 * 16, 33);
    auto art = std::make_shared<ui::RacesArt>();
    for (auto& panel : art->mode_buttons) {
        for (auto& mode : panel) {
            mode = {picture, picture};
        }
    }
    art->return_pressed = picture;  // without its picture RETURN is no button
    sim::RacesView view;
    for (std::uint8_t i = 0; i < 2 * sim::kRacePanels; ++i) {
        sim::RaceRow row;
        row.empire = static_cast<std::uint8_t>(i + 1);
        row.contact = true;
        row.spy_mode = 9;  // none of the three, so that each of them is an order
        view.rows.push_back(row);
    }
    std::vector<std::uint8_t> asked;
    auto owned = std::make_unique<ui::RacesScreen>(view, art);
    ui::RacesScreen& screen = *owned;
    screen.set_spy_mode_handler([&asked](std::uint8_t empire, std::uint8_t) {
        asked.push_back(empire);
        return true;
    });
    std::optional<render::Point> on;
    for (std::int32_t y = 0; y < 440 && !on; y += 4) {
        for (std::int32_t x = 0; x < 640 && !on; x += 4) {
            (void)screen.handle(mouse(ui::InputEvent::Type::mouse_down, x, y));
            if (!asked.empty()) {
                on = render::Point{x, y};
            }
            (void)screen.handle(mouse(ui::InputEvent::Type::mouse_up, x, y));
        }
    }
    REQUIRE(on);
    ui::ScreenStack stack;
    stack.push(std::make_unique<ui::RacesScreen>(two_empires(), std::make_shared<ui::RacesArt>()));
    stack.push(std::move(owned));
    stack.handle(mouse(ui::InputEvent::Type::mouse_down, on->x, on->y));
    asked.clear();
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, on->x, on->y);
    wheel.button = ui::MouseButton::middle;
    wheel.wheel = -1;
    stack.handle(wheel);
    REQUIRE(screen.state().page == 1);
    CHECK(asked.empty());
    // Let go over another spy mode, and in a second press over RETURN: the press is used up.
    for (const render::Point to : {render::Point{on->x, on->y + 100}, render::Point{570, 442}}) {
        CAPTURE(to.x, to.y);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, to.x, to.y));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, to.x, to.y));
        CHECK(asked.empty());
        REQUIRE(stack.size() == 2);
        CHECK(screen.state().mode == ui::RacesMode::none);
        stack.handle(mouse(ui::InputEvent::Type::mouse_down, on->x, on->y));
        wheel.wheel = screen.state().page == 1 ? 1 : -1;
        stack.handle(wheel);
        asked.clear();
    }
}

TEST_CASE("races screen: the guide marks an empire where it stands, or the button to its page (#1920)",
          "[ui][races][empires]") {
    sim::RacesView view = two_empires();
    view.rows.resize(2);
    for (std::uint8_t k = 3; k < 15; ++k) {
        view.rows.push_back(view.rows.front());
        view.rows.back().empire = k;
    }
    ui::RacesScreen screen(view, std::make_shared<ui::RacesArt>());
    const auto marked = [&](std::size_t row) {
        ui::GuideAnswer out;
        screen.guide_place({.part = ui::GuidePart::empire, .empire = static_cast<int>(screen.view().rows[row].empire)},
                           out);
        REQUIRE(out.mark);
        return out.click;
    };
    const auto middle = [](render::Rect r) { return render::Point{r.x + r.w / 2, r.y + r.h / 2}; };
    const std::size_t far = sim::kRacePanels + 1;
    CHECK(marked(0) == middle(ui::races_portrait_rect(0, {})));
    CHECK(marked(far) == middle(ui::races_page_button(1, {})));
    ui::InputEvent wheel;
    wheel.type = ui::InputEvent::Type::mouse_wheel;
    wheel.wheel = -1;
    screen.handle(wheel);
    REQUIRE(screen.state().page == 1);
    CHECK(marked(far) == middle(ui::races_portrait_rect(1, {})));
    CHECK(marked(0) == middle(ui::races_page_button(0, {})));
}
