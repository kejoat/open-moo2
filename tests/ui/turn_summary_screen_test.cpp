// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn summary window without game data: pages, the chosen row, what closes it (docs/re/turn-reports.md section 4).
#include "openmoo2/ui/turn_summary_screen.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2;

namespace {

ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.button = ui::MouseButton::left;
    e.pos = {x, y};
    return e;
}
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

TEST_CASE("turn summary: a row opens its subject, the arrows turn pages, a click outside closes", "[ui][messages]") {
    std::vector<std::size_t> opened;
    const auto open = [&opened](std::size_t row) {
        opened.push_back(row);
        return ui::Transition::stay();
    };
    // Without pictures every row counts as one line: 15 rows of 18 pixels fill a page.
    ui::TurnSummaryScreen screen(std::make_shared<const ui::TurnSummaryArt>(), std::vector<std::string>(20, "row"),
                                 open);
    CHECK(screen.pages() == 2);
    CHECK(screen.chosen() == 0);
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
