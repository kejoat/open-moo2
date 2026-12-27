// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The original's scroll bars (#275): the arithmetic of both kinds, checked with places read from captures of the
// original, and the hold of the left button on every list that has one.
#include "openmoo2/ui/scroll_bar.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>

#include "openmoo2/ui/planets_list_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, std::int32_t x, std::int32_t y) {
    ui::InputEvent e;
    e.type = type;
    e.pos = {x, y};
    return e;
}

constexpr auto kDown = ui::InputEvent::Type::mouse_down;
constexpr auto kMove = ui::InputEvent::Type::mouse_move;
constexpr auto kUp = ui::InputEvent::Type::mouse_up;

}  // namespace

TEST_CASE("scroll bar: the bar's centre goes to the pointer, the list follows a jump", "[ui][scroll]") {
    // The fleets screen with 21 rows of ships: the bar is 55 high in a track of 234 pixels from y 86.
    ui::ScrollBar bar{.visible = 5, .track = 234};
    bar.follow(21, 0);
    CHECK(bar.height() == 55);
    CHECK(bar.top() == 0);
    bar.hold(200 - 86);
    CHECK(bar.top() == 173 - 86);
    CHECK(bar.first == 7);  // (234 - 27 - 120) * 10 / 111
    bar.hold(210 - 86);     // less than half a bar from there: the bar moves, the list stays
    CHECK(bar.top() == 183 - 86);
    CHECK(bar.first == 7);
    bar.hold(240 - 86);
    CHECK(bar.first == 11);
    bar.hold(500);
    CHECK(bar.first == 16);
    CHECK(bar.top() == 234 - 2 * 27);
    bar.hold(-20);
    CHECK(bar.first == 0);
    CHECK(bar.top() == 0);
}

TEST_CASE("scroll bar: the original's places after a change of the fleet (#861)", "[ui][scroll]") {
    // Read from the original's memory (DOSBox, 2026-12-24). Fleets screen, 25 ships in 7 rows, then 49 in 13.
    ui::ScrollBar fleets{.visible = 5, .track = 234};
    fleets.follow(7, 0);
    fleets.misplace(13, 0, fleets.height());
    CHECK(fleets.position == 151);
    CHECK(fleets.first == 0);
    fleets.scroll(1);
    CHECK(fleets.position == 133);
    // Ship officers, 49 ships in 10 rows scrolled by two, then 25 in 5 and 3 in 1.
    ui::ScrollBar officers{.visible = 3, .track = 121};
    officers.follow(10, 0);
    CHECK(officers.position == 103);
    officers.scroll(1);
    officers.scroll(1);
    CHECK(officers.position == 79);
    officers.misplace(5, officers.first, 73);
    CHECK(officers.position == 85);
    CHECK(officers.first == 2);
    officers.follow(5, 2);  // drawing it again changes nothing
    CHECK(officers.position == 85);
    officers.misplace(1, officers.first, 121);
    CHECK(officers.position == 61);
    CHECK(officers.first == 0);
    // From row five a list of five rows starts at the top.
    officers.misplace(5, 5, 73);
    CHECK(officers.position == 85);
    CHECK(officers.first == 0);
}

TEST_CASE("scroll bar: the arrows move it by whole steps of the track", "[ui][scroll]") {
    ui::ScrollBar bar{.visible = 5, .track = 234};
    bar.follow(21, 0);
    bar.scroll(2);
    CHECK(bar.first == 2);
    CHECK(bar.top() == 2 * 11);
    bar.scroll(100);
    CHECK(bar.first == 16);
    CHECK(bar.top() == 234 - 2 * 27);
    ui::ScrollBar other{.visible = 5, .track = 234};
    other.follow(21, 2);  // put there by something else than the bar
    CHECK(other.top() == 2 * 11);
    other.follow(3, 0);
    CHECK(other.height() == 234);
    other.scroll(1);
    other.hold(100);
    CHECK(other.first == 0);
    CHECK(other.top() == 0);
    other.follow(0, 0);
    other.hold(100);
    CHECK(other.first == 0);
}

TEST_CASE("scroll bar: a list with more rows than pixels has a bar that is seen and tells the place (#1796)",
          "[ui][scroll][limits]") {
    struct List {
        std::int32_t visible, track, rows;
    };
    // The fleet panel with 307, 925, 1998 and 2000 ships, the planets list with 408 and 1275, the fleets with 2000,
    // the posts of the leaders with 150 stars and their ships with 2000.
    for (const List& l :
         {List{3, 102, 103}, List{3, 102, 309}, List{3, 102, 666}, List{3, 102, 667}, List{10, 407, 408},
          List{10, 407, 1275}, List{5, 234, 500}, List{9, 121, 150}, List{3, 121, 400}}) {
        INFO(l.rows << " rows on " << l.track << " pixels");
        ui::ScrollBar bar{.visible = l.visible, .track = l.track};
        const std::int32_t last = l.rows - l.visible;
        bar.follow(l.rows, 0);
        CHECK(bar.height() >= 8);
        CHECK(bar.top() == 0);
        // Row by row to the end and back: the bar goes with the list and stays on its track.
        std::int32_t top = 0;
        for (std::int32_t row = 1; row <= last; ++row) {
            bar.scroll(1);
            REQUIRE(bar.first == row);
            REQUIRE(bar.top() >= top);
            REQUIRE(bar.top() + bar.height() <= l.track + 1);
            top = bar.top();
            bar.pass();  // drawing it changes nothing
            REQUIRE(bar.first == row);
        }
        CHECK(bar.top() + bar.height() >= l.track - 1);
        bar.scroll(1);
        CHECK(bar.first == last);
        bar.scroll(-l.rows);
        CHECK(bar.first == 0);
        CHECK(bar.top() == 0);
        // Dragged to the middle it shows the middle, dragged to the ends the ends.
        bar.hold(l.track / 2);
        CHECK(std::abs(bar.first - last / 2) <= l.rows / l.track + 1);
        bar.hold(l.track);
        CHECK(bar.first == last);
        bar.hold(0);
        CHECK(bar.first == 0);
        std::int32_t first = 0;
        for (std::int32_t y = 0; y <= l.track; ++y) {
            bar.hold(y);
            REQUIRE(bar.first >= first);
            first = bar.first;
        }
        CHECK(first == last);
        // Put there by something else than the bar.
        ui::ScrollBar other{.visible = l.visible, .track = l.track};
        other.follow(l.rows, last);
        CHECK(other.top() + other.height() >= l.track - 1);
        // Classic keeps the original's way.
        ui::ScrollBar classic{.visible = l.visible, .track = l.track, .whole = false};
        classic.follow(l.rows, 0);
        CHECK(classic.height() == (l.visible * l.track + l.visible - 1) / l.rows);
        classic.scroll(1);
        CHECK(classic.first == 1);
        CHECK(classic.top() == 0);
    }
    // Every list with a pixel for each row is as it was.
    for (const std::int32_t rows : {4, 50, 101, 102}) {
        ui::ScrollBar now{.visible = 3, .track = 102}, classic{.visible = 3, .track = 102, .whole = false};
        for (ui::ScrollBar* bar : {&now, &classic}) {
            bar->follow(rows, 0);
            bar->scroll(2);
            bar->hold(60);
        }
        CHECK(now.first == classic.first);
        CHECK(now.position == classic.position);
        CHECK(now.height() == classic.height());
    }
}

TEST_CASE("scroll bar: the lists whose value counts the rows below the window", "[ui][scroll]") {
    // The colonies list with 13 colonies, track y 40 to 311.
    const auto first = [](std::int32_t y) { return ui::row_at_height(y - 40, 271, 13, 10); };
    CHECK(first(311) == 3);
    CHECK(first(300) == 3);
    CHECK(first(290) == 2);
    CHECK(first(255) == 1);
    CHECK(first(230) == 0);
    CHECK(first(40) == 0);
    CHECK(ui::row_at_height(100, 271, 10, 10) == 0);
    CHECK(ui::row_at_height(100, 271, 4, 10) == 0);
}

TEST_CASE("scroll bar: the left button holds it from a press on the field to the release", "[ui][scroll]") {
    const render::Rect field{10, 10, 5, 100};
    ui::BarHold hold;
    CHECK_FALSE(hold.takes(mouse(kMove, 12, 20), field));
    CHECK_FALSE(hold.takes(mouse(kDown, 5, 20), field));
    CHECK_FALSE(hold.takes(mouse(kMove, 12, 20), field));  // pressed beside it
    ui::InputEvent right = mouse(kDown, 12, 20);
    right.button = ui::MouseButton::right;
    CHECK_FALSE(hold.takes(right, field));
    CHECK(hold.takes(mouse(kDown, 12, 20), field));
    CHECK(hold.takes(mouse(kMove, 12, 60), field));
    CHECK_FALSE(hold.takes(mouse(kMove, 40, 60), field));
    CHECK(hold.held());
    CHECK(hold.takes(mouse(kMove, 12, 61), field));
    CHECK_FALSE(hold.takes(mouse(kUp, 12, 61), field));
    CHECK_FALSE(hold.held());
    CHECK_FALSE(hold.takes(mouse(kMove, 12, 62), field));
    CHECK(hold.takes(mouse(kDown, 112, 20), field, 100));
}

TEST_CASE("planets list: the scroll bar is clicked and dragged, at 640 and on a wide canvas (#275)",
          "[ui][planets][wide]") {
    sim::PlanetsListView view;
    for (std::size_t i = 0; i < 28; ++i) {
        sim::PlanetsListPlanet p;
        p.planet = static_cast<std::uint16_t>(i);
        p.star = static_cast<std::uint16_t>(i);
        p.food = 1;
        p.in_range = true;
        view.planets.push_back(p);
    }
    for (const std::int32_t width : {640, 854, 1120}) {
        CAPTURE(width);
        auto screen = std::make_unique<ui::PlanetsListScreen>(view, std::make_shared<ui::PlanetsListArt>());
        const ui::PlanetsListScreen& list = *screen;
        ui::ScreenStack stack;
        stack.set_canvas_width(width);
        stack.push(std::move(screen));
        const std::int32_t x = 427 + width - 640;
        // Places of the thumb in captures of the original: pointer 350 -> 293..408, 262 -> 205..320.
        stack.handle(mouse(kDown, x, 350));
        CHECK(list.state().thumb == 94);
        const std::size_t low = list.state().first;
        CHECK(low > 0);
        stack.handle(mouse(kMove, x, 330));
        CHECK(list.state().thumb == 114);
        CHECK(list.state().first == low);
        stack.handle(mouse(kMove, x, 262));
        CHECK(list.state().first < low);
        stack.handle(mouse(kMove, 300, 180));  // out of the field: bar and rows stay
        CHECK(list.state().thumb == 182);
        CHECK(list.state().hover_row == -1);
        stack.handle(mouse(kMove, x, 110));
        CHECK(list.state().first == 1);
        stack.handle(mouse(kUp, x, 110));
        stack.handle(mouse(kMove, x, 400));
        CHECK(list.state().first == 1);
        stack.handle(mouse(kMove, 300, 180));
        CHECK(list.state().hover_row >= 0);
    }
}
