// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn summary window without game data: pages, the chosen row, what closes it (docs/re/turn-reports.md section 4).
#include "openmoo2/ui/turn_summary_screen.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "held_walk.hpp"
#include "key_walk.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}
// Input events for the screen under test.
ui::InputEvent click(std::int32_t x, std::int32_t y) {
    return mouse(ui::InputEvent::Type::mouse_down, x, y);
}

}  // namespace

TEST_CASE("turn summary: rows are placed and paged like the original's", "[ui][messages]") {
    // The first page of a recorded list: rows of 2, 2, 3, 2, 2, 1, 1, 1 lines, the next one opens the second page.
    const auto places = ui::place_summary_rows({2, 2, 3, 2, 2, 1, 1, 1, 2, 2});
    const std::vector<std::int32_t> y{103, 141, 179, 237, 275, 313, 331, 349, 103, 141};
    REQUIRE(places.size() == y.size());
    for (std::size_t i = 0; i < y.size(); ++i) {
        CAPTURE(i);
        CHECK(places[i].y == y[i]);
        CHECK(places[i].page == (i < 8 ? 0 : 1));
    }
    CHECK(ui::place_summary_rows({}).empty());
}

// #702
TEST_CASE("turn summary: the row about colonists on their way names number, planet, turns and date", "[ui][messages]") {
    using ui::settler_row;
    CHECK(settler_row("Sol II", 3, 2, 35021, '.', true, Language::english) ==
          "3 colonists reach Sol II in 2 turns (3502.3).");
    CHECK(settler_row("Sol II", 1, 1, 35029, '.', true, Language::english) ==
          "1 colonist reaches Sol II next turn (3503.0).");
    CHECK(settler_row("Sol II", 2, 1, 35021, '.', false, Language::english) ==
          "2 colonists reach Sol II next turn (3502.2), but your colony there is gone.");
    CHECK(settler_row("Sol II", 1, 1, 35021, ',', true, Language::german) ==
          render::utf8_to_font_text("1 Kolonist erreicht Sol II im nächsten Spielzug (3502,2)."));
    CHECK(settler_row("Sol II", 4, 12, 35021, ',', false, Language::german) ==
          render::utf8_to_font_text("4 Kolonisten erreichen Sol II in 12 Spielzügen (3503,3), aber deine Kolonie dort "
                                    "gibt es nicht mehr."));
}

TEST_CASE("turn summary: a row opens its subject, the arrows turn pages, a click outside closes", "[ui][messages]") {
    std::vector<std::size_t> opened;
    const auto open = [&opened](std::size_t row) {
        opened.push_back(row);
        return ui::Transition::stay();
    };
    // Without pictures every row counts as one line: 15 rows of 18 pixels fill a page.
    ui::TurnSummaryScreen screen(std::make_shared<const ui::TurnSummaryArt>(), std::vector<std::string>(20, "row"),
                                 open);
    CHECK(screen.click_sound({320, 240}) == ui::ClickSound::none);  // recorded in the original (#1402)
    openmoo2::test::walk_held(screen);
    CHECK(screen.pages() == 2);
    CHECK(screen.chosen() == 0);
    // What waits for the release: the arrow down and CLOSE have no pictures here, 15 rows and the map around the
    // window.
    const auto waits = [&screen](render::Point at) {
        const auto fields = screen.held_buttons();
        return std::any_of(fields.begin(), fields.end(), [&](const auto& f) { return f.field.contains(at); });
    };
    CHECK(waits({92, 103}));
    CHECK_FALSE(waits({91, 103}));
    CHECK(waits({399, 112}));
    CHECK_FALSE(waits({200, 114}));  // the gap below a row
    CHECK(waits({30, 200}));
    CHECK(waits({700, 200}));
    CHECK_FALSE(waits({300, 76}));  // the title
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_move, 200, 124));
    CHECK(screen.chosen() == 1);
    (void)screen.handle(mouse(ui::InputEvent::Type::mouse_move, 300, 440));  // off the list: the row stays chosen
    CHECK(screen.chosen() == 1);
    (void)screen.handle(click(445, 360));
    CHECK(screen.page() == 1);
    (void)screen.handle(click(445, 360));  // no further page
    CHECK(screen.page() == 1);
    (void)screen.handle(click(200, 106));
    CHECK(opened == std::vector<std::size_t>{15});
    (void)screen.handle(click(445, 100));
    CHECK(screen.page() == 0);
    CHECK(screen.handle(click(300, 60)).kind == ui::Transition::Kind::stay);  // the window's title bar
    CHECK(screen.handle(click(270, 380)).kind == ui::Transition::Kind::pop);  // CLOSE
    CHECK(screen.handle(click(30, 200)).kind == ui::Transition::Kind::pop);   // the map behind the window
    ui::InputEvent escape;
    escape.type = ui::InputEvent::Type::key_down;
    escape.key = ui::Key::escape;
    CHECK(screen.handle(escape).kind == ui::Transition::Kind::pop);
}

TEST_CASE("turn summary: rows, pages and CLOSE with keys alone in the Remake (#1441)", "[ui][messages][mark]") {
    using ui::Key;
    for (const bool classic : {false, true}) {
        CAPTURE(classic);
        std::vector<std::size_t> opened;
        auto made =
            std::make_unique<ui::TurnSummaryScreen>(std::make_shared<const ui::TurnSummaryArt>(),
                                                    std::vector<std::string>(20, "row"), [&opened](std::size_t row) {
                                                        opened.push_back(row);
                                                        return ui::Transition::stay();
                                                    });
        const auto& screen = *made;
        openmoo2::test::KeyWalk walk(std::move(made), classic);
        if (classic) {
            walk.press({Key::tab, Key::space, Key::home});
            walk.press({Key::page_down, Key::down});  // the original's arrows have no key (#1560)
            CHECK_FALSE(walk.stack.marked_place());
            CHECK(opened.empty());
            CHECK(screen.page() == 0);
            walk.press({Key::enter});  // a click where the pointer is, here beside the window: it closes
            CHECK(walk.stack.finished());
            CHECK(opened.empty());
            continue;
        }
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.press({Key::down, Key::down, Key::down, Key::enter});
        CHECK(opened == std::vector<std::size_t>{2});
        walk.press({Key::page_down});
        CHECK(screen.page() == 1);
        CHECK(openmoo2::test::arrows_reach_all(screen.mark_fields()));
        walk.choose(1);
        CHECK(opened == std::vector<std::size_t>{2, 16});
        walk.press({Key::page_up});
        CHECK(screen.page() == 0);
        walk.choose(screen.mark_fields().places.size() - 1);
        CHECK(walk.stack.finished());
    }
}

TEST_CASE("turn summary: the row under a resting pointer is lit after the wheel", "[ui][messages]") {
    const bool original = GENERATE(false, true);
    CAPTURE(original);
    auto owned = std::make_unique<ui::TurnSummaryScreen>(std::make_shared<const ui::TurnSummaryArt>(),
                                                         std::vector<std::string>(20, "row"),
                                                         [](std::size_t) { return ui::Transition::stay(); });
    const ui::TurnSummaryScreen& screen = *owned;
    ui::ScreenStack stack;
    stack.set_original_keys([original] { return original; });
    stack.push(std::move(owned));
    stack.handle(mouse(ui::InputEvent::Type::mouse_move, 200, 124));
    REQUIRE(screen.chosen() == 1);
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, 200, 124);
    wheel.button = ui::MouseButton::middle;
    wheel.wheel = -1;
    stack.handle(wheel);
    REQUIRE(screen.page() == 1);
    CHECK(screen.chosen() == (original ? 1U : 16U));
}
