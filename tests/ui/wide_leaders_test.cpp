// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The leaders screen on a canvas wider than the original's 640 columns (#164): wider rows, more columns of ships, every
// click area where its part is drawn, and 640 columns are the original. Synthetic data only.
#include "openmoo2/ui/wide_leaders.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/ui/leaders_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

// Canvas widths, and the colours that mark each part of the made-up art.
constexpr std::array<std::int32_t, 5> kWidths{640, 854, 960, 1120, 1280};
constexpr std::uint8_t kPortrait = 201, kShipTab = 202, kColonyTab = 203, kDullHire = 204, kShip = 205, kThumb = 206,
                       kStar = 207, kShipTabOn = 208, kColonyTabOn = 209;

// A one-colour picture and the art of the screen.
std::shared_ptr<render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// Every column has a colour of its own in turn: 1 + x % 190.
std::shared_ptr<const render::Sprite> striped(std::int32_t w, std::int32_t h) {
    auto s = block(w, h, 0);
    for (std::int32_t i = 0; i < w * h; ++i) {
        s->bytes[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(1 + i % w % 190);
    }
    return s;
}

std::shared_ptr<const ui::LeadersArt> art() {
    auto a = std::make_shared<ui::LeadersArt>();
    a->background = striped(640, 480);
    a->fleet_box = striped(330, 189);
    a->colony_box = striped(329, 189);
    a->hire_bar = block(237, 30, 199);
    a->ship_tab = {block(140, 23, kShipTab), block(140, 23, kShipTabOn)};
    a->colony_tab = {block(150, 23, kColonyTab), block(150, 23, kColonyTabOn)};
    a->prev = block(35, 21, 1);
    a->next = block(35, 21, 1);
    a->return_button = block(80, 27, 1);
    a->scroll_up = block(10, 19, 1);
    a->scroll_down = block(11, 21, 1);
    a->dull_hire = block(74, 27, kDullHire);
    a->thumb = block(1, 124, kThumb);
    for (auto& star : a->map_stars) {
        star = block(5, 5, kStar);
    }
    auto fleets = std::make_shared<ui::FleetsArt>();
    for (auto& picture : fleets->small_icons) {
        picture[0] = block(10, 9, 200);
    }
    fleets->ships[0] = block(11, 11, kShip);
    a->fleets = fleets;
    return a;
}

// Two officers and three colony leaders, three stars, one own fleet of `ships` warships.
sim::LeadersView view_of(std::size_t ships) {
    sim::LeadersView v;
    v.viewer = 1;
    v.map_scale = 15;
    for (std::size_t kind = 0; kind < 2; ++kind) {
        for (std::size_t i = 0; i < 2 + kind; ++i) {
            sim::LeaderRow row;
            row.record = static_cast<std::uint8_t>(10 * kind + i);
            v.rows[kind].push_back(row);
        }
    }
    for (std::int32_t k = 0; k < 3; ++k) {
        sim::LeadersStar star;
        star.map.x = static_cast<std::uint16_t>(100 + 200 * k);
        star.map.y = 200;
        v.stars.push_back(star);
        v.fleets.stars.push_back(star.map);
    }
    v.has_colony = {true, false, true};
    v.capital_star = 0;
    v.fleets.viewer = 1;
    v.fleets.map_scale = 15;
    v.fleets.star_facts.resize(3);
    sim::FleetSight f;
    f.owner = 1;
    f.picture = 1;
    f.spot = sim::FleetSpot::star_primary;
    f.star = 0;
    v.fleets.icons = {f};
    v.fleets.ships.resize(1);
    for (std::size_t i = 0; i < ships; ++i) {
        sim::FleetsShip s;
        s.slot = static_cast<std::uint16_t>(10 + i);
        v.fleets.ships[0].push_back(s);
    }
    return v;
}

// Input events for the screen under test.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}
// Input events for the screen under test.
ui::InputEvent move(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_move, at);
}
ui::InputEvent press(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_down, at);
}

// Pressed and let go: the buttons act on the release (docs/re/input-fields.md).
void click(ui::ScreenStack& stack, const ui::InputEvent& down) {
    stack.handle(down);
    ui::InputEvent up = down;
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
}

// The leftmost pixel of a colour in a row.
std::optional<std::int32_t> first_of(const ui::Surface& s, std::int32_t y, std::uint8_t colour) {
    for (std::int32_t x = 0; x < s.width(); ++x) {
        if (s.pixels().at({x, y}) == colour) {
            return x;
        }
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("wide leaders: 640 columns are the original's layout", "[ui][leaders][wide]") {
    const auto l = ui::LeadersLayout::for_width(640);
    CHECK(l == ui::LeadersLayout{});
    CHECK(l.ships() == 15);
    CHECK(l.cell_at(0) == ui::kLeaderGridAt);
    CHECK(l.cell_at(14) == render::Point{ui::kLeaderGridAt.x + 4 * 62, ui::kLeaderGridAt.y + 2 * 60});
    CHECK(l.map().box == ui::kLeaderMapBox);
    const std::array<int, 4> skills{1, 0, 3, 2};
    for (const bool ship_page : {false, true}) {
        for (const std::size_t ships : {0U, 4U, 15U}) {
            CHECK(l.help(ship_page, skills, ships).areas == ui::help::leaders(ship_page, skills, ships).areas);
        }
    }
    CHECK(ui::LeadersLayout::for_width(200).width == 640);
    CHECK(ui::LeadersLayout::for_width(855).width == 854);
}

TEST_CASE("wide leaders: wider rows, more ships, and the picture fills every width", "[ui][leaders][wide]") {
    CHECK(ui::LeadersLayout::for_width(854).columns == 7);
    CHECK(ui::LeadersLayout::for_width(960).columns == 9);
    CHECK(ui::LeadersLayout::for_width(1280).columns == 14);
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        CAPTURE(width);
        const auto l = ui::LeadersLayout::for_width(width);
        CHECK(l.rows_growth == l.extra() - (l.columns - 5) * 62);
        CHECK(l.rows_growth >= std::min(l.extra(), 60));
        CHECK(l.rows_growth < 122);
        for (std::size_t page = 0; page < 2; ++page) {
            std::int32_t next = 0;
            for (const ui::PictureBand& band : l.bands(page)) {
                REQUIRE(band.top == next);
                next = band.bottom;
                std::int32_t at = 0;
                for (const ui::ColumnInsert& i : band.inserts) {
                    REQUIRE(i.at >= at);
                    REQUIRE(i.count >= 0);
                    REQUIRE(i.length >= 1);
                    REQUIRE(i.from >= 0);
                    REQUIRE(i.from + i.length <= 640);
                    at = i.at;
                }
                REQUIRE(ui::inserted_columns(band.inserts).size() == static_cast<std::size_t>(width));
            }
            REQUIRE(next == 480);
        }
    }
}

TEST_CASE("wide leaders: the ship page is clicked where it is drawn", "[ui][leaders][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        auto owned = std::make_unique<ui::LeadersScreen>(view_of(100), art());
        ui::LeadersScreen& screen = *owned;
        ui::ScreenStack stack;
        stack.set_canvas_width(width);
        stack.push(std::move(owned));
        ui::Surface s;
        stack.draw(s);
        REQUIRE(s.width() == width);
        const ui::LeadersLayout& l = screen.layout();
        REQUIRE(l.width == width);
        const std::int32_t dx = width - 640;

        // The tabs: the ship officers' one is at the end of the wider row.
        const auto tab = first_of(s, 20, kShipTab);
        REQUIRE(tab == ui::kLeaderShipTabAt.x + l.rows_growth);
        click(stack, press({*tab + 5, 20}));
        CHECK(screen.state().page == 0);
        stack.draw(s);
        CHECK(first_of(s, 20, kShipTabOn) == *tab);
        CHECK(first_of(s, 450, kDullHire) == ui::kLeaderHireAt.x + l.rows_growth);

        // A leader is scanned up to the row's end.
        stack.handle(move({296 + l.rows_growth, 60}));
        CHECK(screen.state().hover == 0);
        stack.handle(move({299 + l.rows_growth, 60}));
        CHECK(screen.state().hover == -1);

        for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
            const render::Point at = l.cell_at(cell);
            CHECK(s.pixels().at({at.x + 29, at.y + 30}) == kShip);
            stack.handle(move({at.x + 5, at.y + 5}));
            CHECK(screen.state().hover_ship == cell);
        }
        CHECK(l.cell_at(l.columns - 1).x + 57 < ui::kLeaderScrollBar.x + dx);
        CHECK(first_of(s, 100, kThumb) == ui::kLeaderScrollBar.x + dx);
        click(stack, press({ui::kLeaderScrollDownAt.x + dx + 3, ui::kLeaderScrollDownAt.y + 5}));
        CHECK(screen.state().first_row == 1);
        stack.handle(move({l.cell_at(0).x + 5, l.cell_at(0).y + 5}));
        CHECK(screen.state().hover_ship == l.columns);
        click(stack, press({ui::kLeaderScrollUpAt.x + dx + 3, ui::kLeaderScrollUpAt.y + 5}));
        CHECK(screen.state().first_row == 0);
        stack.handle(press({ui::kLeaderBarField.x + dx + 5, 166}));
        const std::int32_t end = screen.state().first_row;
        CHECK(end == l.rows_of(100) - 3);
        stack.handle(move({ui::kLeaderBarField.x + dx + 5, 45}));
        CHECK(screen.state().first_row == 0);

        if (width > 640) {
            click(stack, press({ui::kLeaderReturnAt.x + 45, 450}));  // where RETURN was
            CHECK(stack.size() == 1);
        }
        click(stack, press({ui::kLeaderReturnAt.x + dx + 5, 450}));
        CHECK(stack.empty());
    }
}

TEST_CASE("wide leaders: the stars and the arrows of the colony page", "[ui][leaders][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        ui::LeadersScreen screen(view_of(3), art());
        openmoo2::test::walk_held(screen);
        screen.set_canvas_width(width);
        const ui::LeadersLayout& l = screen.layout();
        ui::Surface s;
        s.set_width(width);
        screen.draw(s);
        const render::Point third = ui::leaders_star_at(view_of(3), 2, l);
        CHECK(s.pixels().at(third) == kStar);
        CHECK(third.x == ui::leaders_star_at(view_of(3), 2).x + l.middle());
        screen.handle(press(third));
        CHECK(screen.state().star == 2);
        CHECK(screen.state().chosen == 2);
        screen.handle(press({ui::kLeaderNextAt.x + width - 640 + 5, ui::kLeaderNextAt.y + 5}));
        CHECK(screen.state().star == 0);
        screen.handle(press({ui::kLeaderPrevAt.x + l.rows_growth + 5, ui::kLeaderPrevAt.y + 5}));
        CHECK(screen.state().star == 2);
    }
}

TEST_CASE("wide leaders: the portraits show through the holes of the background", "[ui][leaders][wide]") {
    auto a = std::make_shared<ui::LeadersArt>(*art());
    for (std::uint8_t record = 10; record < 13; ++record) {
        a->portraits[record] = block(73, 88, kPortrait);
    }
    // A background of rows coded as a plain picture has no holes: the frame covers the portrait at every width.
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        ui::LeadersScreen screen(view_of(3), a);
        screen.set_canvas_width(width);
        ui::Surface s;
        s.set_width(width);
        screen.draw(s);
        CHECK(s.pixels().at({50, 80}) == 1 + 50);
        auto open = std::make_shared<ui::LeadersArt>(*a);
        open->background = block(640, 480, 0);  // colour 0 is see-through
        ui::LeadersScreen seen(view_of(3), open);
        seen.set_canvas_width(width);
        seen.draw(s);
        CHECK(s.pixels().at({50, 80}) == kPortrait);
    }
}

TEST_CASE("wide leaders: the help areas move with what they explain", "[ui][leaders][wide]") {
    const std::array<int, 4> skills{1, 1, 1, 1};
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        const auto l = ui::LeadersLayout::for_width(width);
        const std::int32_t dx = width - 640;
        const std::int32_t left = l.rows_growth;
        for (const bool ship_page : {false, true}) {
            const ui::ScreenHelp help = l.help(ship_page, skills, 3);
            const auto record = [&](std::int32_t x, std::int32_t y) { return help.record_at({x, y}); };
            CHECK(record(50, 20) == 313);
            CHECK(record(160 + left, 20) == 314);
            CHECK(record(295 + left, 130) == (ship_page ? 328 : 316));
            CHECK(record(330 + left, 215) == (ship_page ? 330 : 319));
            CHECK(record(466 + l.middle(), 215) == (ship_page ? 329 : 318));
            CHECK(record(572 + dx, 215) == (ship_page ? 331 : 320));
            CHECK(record(310 + left, 300) == (ship_page ? 332 : 321));
            CHECK(record(620 + dx, 300) == (ship_page ? 332 : 321));
            CHECK(record(466 + l.middle(), 420) == 322);
            CHECK(record(310 + left, 450) == 323);
            CHECK(record(390 + left, 450) == 324);
            CHECK(record(475 + left, 450) == 325);
            CHECK(record(560 + dx, 450) == 326);
        }
        const ui::ScreenHelp ship_page = l.help(true, skills, 3);
        CHECK(ship_page.record_at({616 + dx, 30}) == 334);
        CHECK(ship_page.record_at({616 + dx, 100}) == 335);
        for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
            const render::Point at = l.cell_at(cell);
            CHECK(ship_page.record_at({at.x + 28, at.y + 28}) ==
                  (cell < 3 ? std::nullopt : std::optional<std::size_t>{333}));
        }
    }
}

TEST_CASE("width change: the leaders screen", "[ui][wide]") {
    test::check_width_change([] { return std::make_unique<ui::LeadersScreen>(view_of(100), art()); });
}
