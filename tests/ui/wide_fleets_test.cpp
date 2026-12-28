// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The fleets screen on a canvas wider than the original's 640 columns (#164): more columns of ships, every click area
// where its part is drawn, and 640 columns are the original. Synthetic data only.
#include "openmoo2/ui/wide_fleets.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "held_walk.hpp"
#include "openmoo2/ui/fleets_screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

// Canvas widths, and the colours that mark each part of the made-up art.
constexpr std::array<std::int32_t, 5> kWidths{640, 854, 960, 1120, 1280};
constexpr std::uint8_t kDimScrap = 201, kRelocateOn = 202, kSupportOn = 203, kCombatOn = 204, kShip = 205,
                       kMarked = 206, kThumb = 207;

// A one-colour picture and the art of the screen.
std::shared_ptr<const render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// Every column has a colour of its own in turn: 1 + x % 190.
std::shared_ptr<const render::Sprite> striped_background() {
    auto s = std::make_shared<render::Sprite>(*block(640, 480, 0));
    for (std::size_t i = 0; i < s->bytes.size(); ++i) {
        s->bytes[i] = static_cast<std::uint8_t>(1 + i % 640 % 190);
    }
    return s;
}

std::shared_ptr<const ui::FleetsArt> art() {
    auto a = std::make_shared<ui::FleetsArt>();
    a->background = striped_background();
    for (auto& picture : a->small_icons) {
        picture[0] = block(10, 9, 200);
    }
    auto table = std::make_shared<formats::StringTable>();
    table->strings.assign(400, "text");
    a->texts.h = table;
    a->dim_scrap = block(73, 28, kDimScrap);
    a->relocate_on = block(89, 28, kRelocateOn);
    a->support[1] = block(61, 19, kSupportOn);
    a->combat[1] = block(60, 19, kCombatOn);
    a->selected_box = block(59, 58, kMarked);
    a->thumb = block(1, 235, kThumb);
    a->ships[0] = block(11, 11, kShip);
    return a;
}

// One own fleet of `ships` equal warships, slots from 10.
sim::FleetsView fleet_of(std::size_t ships) {
    sim::FleetsView v;
    v.viewer = 1;
    v.map_scale = 15;
    v.officers = true;
    sim::PlanetsMapStar star;
    star.x = 300;
    star.y = 200;
    v.stars.push_back(star);
    v.star_facts.resize(1);
    v.own_ships = static_cast<std::uint16_t>(ships);
    sim::FleetSight f;
    f.owner = 1;
    f.picture = 1;
    f.spot = sim::FleetSpot::star_primary;
    f.star = 0;
    v.icons = {f};
    v.ships.resize(1);
    for (std::size_t i = 0; i < ships; ++i) {
        sim::FleetsShip s;
        s.slot = static_cast<std::uint16_t>(10 + i);
        v.ships[0].push_back(s);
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
ui::InputEvent press(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_down, at);
}
ui::InputEvent release() {
    return mouse(ui::InputEvent::Type::mouse_up, {0, 0});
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

TEST_CASE("wide fleets: 640 columns are the original's layout", "[ui][fleets][wide]") {
    const auto l = ui::FleetsLayout::for_width(640);
    CHECK(l == ui::FleetsLayout{});
    CHECK(l.ships() == ui::kFleetsGridShips);
    CHECK(l.cell_at(0) == render::Point{ui::kFleetsCellLeft, ui::kFleetsCellTop});
    CHECK(l.cell_at(19) == render::Point{ui::kFleetsCellLeft + 3 * 62, ui::kFleetsCellTop + 4 * 60});
    for (const std::size_t shown : {0U, 1U, 7U, 20U}) {
        CHECK(l.help(shown).areas == ui::help::fleets(shown).areas);
    }
    CHECK(ui::FleetsLayout::for_width(200).width == 640);
    CHECK(ui::FleetsLayout::for_width(855).width == 854);
}

TEST_CASE("wide fleets: more columns of ships, and the picture fills every width", "[ui][fleets][wide]") {
    CHECK(ui::FleetsLayout::for_width(854).columns == 7);
    CHECK(ui::FleetsLayout::for_width(960).columns == 9);
    CHECK(ui::FleetsLayout::for_width(1120).columns == 11);
    CHECK(ui::FleetsLayout::for_width(1280).columns == 14);
    for (std::int32_t width = 640; width <= 1280; width += 2) {
        CAPTURE(width);
        const auto l = ui::FleetsLayout::for_width(width);
        // The last cell ends where the original's does, seen from the right, but for the plate beside the grid.
        const std::int32_t right = l.cell_at(l.columns - 1).x + ui::kFleetsCellStepX;
        CHECK(l.grid_x >= 0);
        CHECK(ui::kFleetsUpAt.x + l.extra() - right >= ui::kFleetsUpAt.x - 595 + l.grid_x);
        std::int32_t next = 0;
        for (const ui::PictureBand& band : l.bands()) {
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
    const auto l = ui::FleetsLayout::for_width(854);
    const render::Framebuffer8 wide = ui::make_wide_fleets_picture(*striped_background(), l);
    REQUIRE(wide.width() == 854);
    for (const std::int32_t y : {0, 100, 390, 440, 479}) {
        CHECK(wide.at({0, y}) == 1);
        CHECK(wide.at({853, y}) == 1 + 639 % 190);
    }
    CHECK(std::ranges::find(wide.pixels(), 0) == wide.pixels().end());  // no gap left
}

TEST_CASE("wide fleets: a plate is put together from strips", "[ui][wide]") {
    render::Framebuffer8 original({640, 480}, 1);
    original.fill_rect({10, 20, 5, 2}, 2);
    original.fill_rect({10, 30, 5, 3}, 3);
    const std::array<render::Rect, 2> strips{{{10, 20, 5, 2}, {10, 30, 5, 3}}};
    render::Framebuffer8 out({20, 20}, 9);
    ui::fill_with_plate(out, original, {4, 5, 12, 6}, strips, 1);
    for (std::int32_t y = 0; y < 20; ++y) {
        const bool inside = y >= 5 && y < 11;
        CHECK(out.at({3, y}) == 9);
        CHECK(out.at({16, y}) == 9);
        CHECK(out.at({4, y}) == (!inside ? 9 : y < 8 || y == 10 ? 3 : 2));
        CHECK(out.at({15, y}) == out.at({4, y}));
    }
}

TEST_CASE("wide fleets: every part is clicked where it is drawn", "[ui][fleets][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        int asked = 0;
        ui::FleetsHooks hooks;
        hooks.scrap_facts = [](const std::vector<std::uint16_t>&) { return sim::ScrapFacts{}; };
        hooks.ask = [&](const std::string&, const std::function<ui::Transition(bool)>&) {
            ++asked;
            return ui::Transition::stay();
        };
        int leaders = 0;
        hooks.leaders = [&] {
            ++leaders;
            return ui::Transition::stay();
        };
        auto owned = std::make_unique<ui::FleetsScreen>(fleet_of(100), art(), hooks);
        ui::FleetsScreen& screen = *owned;
        ui::ScreenStack stack;
        stack.set_canvas_width(width);
        stack.push(std::move(owned));
        ui::Surface s;
        stack.draw(s);
        REQUIRE(s.width() == width);
        const ui::FleetsLayout& l = screen.layout();
        REQUIRE(l.width == width);

        // Each cell shows a ship and marks the one it shows.
        for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
            const render::Point at = l.cell_at(cell);
            CHECK(s.pixels().at({at.x + 29, at.y + 30}) == kShip);
            stack.handle(press({at.x + 5, at.y + 50}));
            stack.handle(release());
            CHECK(screen.selected_slots().size() == static_cast<std::size_t>(cell + 1));
            CHECK(screen.selected_slots().back() == 10 + cell);
        }
        stack.draw(s);
        CHECK(s.pixels().at({l.cell_at(l.ships() - 1).x + 2, 300}) == kMarked);
        CHECK(first_of(s, 390, kDimScrap) == std::nullopt);

        // The scroll bar, the wheel over the last column, the keys.
        CHECK(first_of(s, 200, kThumb) == ui::kFleetsThumbAt.x + width - 640);
        const std::int32_t last = l.rows_of(100) - ui::kFleetsGridRows;
        stack.handle(press({ui::kFleetsDownAt.x + width - 640 + 3, ui::kFleetsDownAt.y + 5}));
        CHECK(screen.state().first_row == 1);
        const render::Point corner = l.cell_at(0);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {corner.x + 5, corner.y + 5}));
        CHECK(screen.state().hover_ship == l.columns);
        stack.handle(press({ui::kFleetsUpAt.x + width - 640 + 3, ui::kFleetsUpAt.y + 5}));
        CHECK(screen.state().first_row == 0);
        ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, l.cell_at(l.columns - 1));
        wheel.wheel = -100;
        stack.handle(wheel);
        CHECK(screen.state().first_row == last);
        CHECK(screen.state().hover_ship == last * l.columns + l.columns - 1);  // what K would take now
        // The bar follows a held button, the ships it crosses beside the field do not react.
        const std::int32_t bar = ui::kFleetsBarField.x + width - 640 + 5;
        stack.handle(press({bar, ui::kFleetsBarField.y}));
        CHECK(screen.state().first_row == 0);
        const auto marked = screen.selected_slots();
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {corner.x + 5, corner.y + 5}));
        CHECK(screen.state().first_row == 0);
        CHECK(screen.state().hover_ship == -1);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {bar, 320}));
        CHECK(screen.state().first_row == last);
        stack.handle(release());
        CHECK(screen.selected_slots() == marked);

        // The buttons.
        stack.handle(press({ui::kFleetsScrapAt.x + width - 640 + 5, 390}));
        CHECK(asked == 1);
        stack.handle(press({ui::kFleetsLeadersAt.x + 5, 440}));
        CHECK(leaders == 1);
        const auto support = first_of(s, 440, kSupportOn);
        const auto combat = first_of(s, 440, kCombatOn);
        REQUIRE(support);
        REQUIRE(combat);
        stack.handle(press({*support + 5, 440}));
        CHECK_FALSE(screen.state().support);
        stack.handle(press({*combat + 5, 440}));
        CHECK(screen.state().support);  // one of the two is always on
        CHECK_FALSE(screen.state().combat);
        stack.handle(press({*combat + 5, 440}));
        stack.handle(press({ui::kFleetsRelocateAt.x + (width - 640) / 2 + 5, 390}));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {ui::kFleetsRelocateAt.x + (width - 640) / 2 + 5, 390}));
        CHECK(screen.state().mode == ui::FleetsMode::relocate);
        stack.draw(s);
        CHECK(first_of(s, 390, kRelocateOn) == ui::kFleetsRelocateAt.x + (width - 640) / 2);
        CHECK(first_of(s, 390, kDimScrap) == ui::kFleetsScrapAt.x + width - 640);
        ui::InputEvent key;
        key.type = ui::InputEvent::Type::key_down;
        key.key = ui::Key::character;
        key.character = 'r';
        stack.handle(key);
        CHECK(screen.state().mode == ui::FleetsMode::orders);
        CHECK(screen.click_sound({ui::kFleetsReturnAt.x + width - 640 + 5, 440}) == ui::ClickSound::button);
        if (width > 640) {
            stack.handle(press({ui::kFleetsReturnAt.x + 5, 470}));  // below where RETURN was
            CHECK(stack.size() == 1);
        }
        stack.handle(press({ui::kFleetsReturnAt.x + width - 640 + 5, 440}));
        CHECK(stack.empty());
    }
}

TEST_CASE("wide fleets: a held button marks the ships it crosses in every column", "[ui][fleets][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        ui::FleetsScreen screen(fleet_of(100), art());
        openmoo2::test::walk_held(screen);
        screen.set_canvas_width(width);
        const ui::FleetsLayout& l = screen.layout();
        screen.handle(press({l.cell_at(0).x + 10, l.cell_at(0).y + 10}));
        for (std::int32_t column = 1; column < l.columns; ++column) {
            screen.handle(
                mouse(ui::InputEvent::Type::mouse_move, {l.cell_at(column).x + 10, l.cell_at(column).y + 10}));
        }
        screen.handle(release());
        screen.handle(
            mouse(ui::InputEvent::Type::mouse_move, {l.cell_at(l.columns).x + 10, l.cell_at(l.columns).y + 10}));
        CHECK(screen.selected_slots().size() == static_cast<std::size_t>(l.columns));
    }
}

TEST_CASE("wide fleets: the help areas move with what they explain", "[ui][fleets][wide]") {
    for (const std::int32_t width : kWidths) {
        CAPTURE(width);
        const auto l = ui::FleetsLayout::for_width(width);
        const auto record = [&](std::int32_t x, std::int32_t y, std::size_t shown) {
            return l.help(shown).record_at({x, y});
        };
        const std::int32_t dx = width - 640;
        CHECK(record(ui::kFleetsUpAt.x + dx + 5, 200, 3) == 361);
        CHECK(record(100, 300, 3) == 366);  // the ship data
        CHECK(record(ui::kFleetsAllAt.x + 5, 390, 3) == 368);
        CHECK(record(ui::kFleetsRelocateAt.x + dx / 2 + 5, 390, 3) == 369);
        CHECK(record(ui::kFleetsScrapAt.x + dx + 5, 390, 3) == 370);
        CHECK(record(ui::kFleetsLeadersAt.x + 5, 440, 3) == 371);
        CHECK(record(ui::kFleetsSupportAt.x + dx / 2 + 5, 440, 3) == 372);
        CHECK(record(ui::kFleetsCombatAt.x + dx / 2 + 5, 440, 3) == 373);
        CHECK(record(ui::kFleetsReturnAt.x + dx + 5, 440, 3) == 374);
        for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
            const render::Point at = l.cell_at(cell);
            const auto place = record(at.x + 28, at.y + 28, 3);
            CHECK(place == (cell < 3 ? std::nullopt : std::optional<std::size_t>{360}));
            CHECK(record(at.x + 28, at.y + 28, 0) == 360);
        }
    }
}

TEST_CASE("wide fleets: another width keeps the first ship in sight", "[ui][fleets][wide]") {
    ui::FleetsScreen screen(fleet_of(100), art());
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, {400, 100});
    wheel.wheel = -7;
    screen.handle(wheel);
    REQUIRE(screen.state().first_row == 7);  // ship 28
    screen.set_canvas_width(854);
    CHECK(screen.state().first_row == 4);  // ship 28 again
    screen.set_canvas_width(1280);
    CHECK(screen.state().first_row == 2);
    screen.handle(wheel);
    CHECK(screen.state().first_row == 3);  // eight rows of fourteen
    screen.set_canvas_width(640);
    CHECK(screen.state().first_row == 10);
}

TEST_CASE("width change: the fleets screen", "[ui][wide]") {
    test::check_width_change([] { return std::make_unique<ui::FleetsScreen>(fleet_of(100), art()); });
}

// ---- more than 480 rows (#504) ----------------------------------------------------------------------------------

TEST_CASE("tall fleets: whole rows of ships, the picture fills every height", "[ui][fleets][wide][tall]") {
    const render::Sprite picture = *striped_background();
    for (const std::int32_t width : kWidths) {
        const auto same = ui::FleetsLayout::for_canvas({width, 480});
        CHECK(same == ui::FleetsLayout::for_width(width));
        CHECK(same.grid_rows() == ui::kFleetsGridRows);
        CHECK(same.track() == ui::kFleetsTrack);
        for (const std::int32_t more : {1, 45, 53, 60, 120, 240}) {
            CAPTURE(width, more);
            const auto l = ui::FleetsLayout::for_canvas({width, 480 + more});
            CHECK(l.grid_rows() == 5 + more / 60);
            CHECK(l.cell_at(l.ships() - 1).y == 53 + 60 * (l.grid_rows() - 1));
            for (const auto& inserts : {l.panel_inserts(), l.grid_inserts()}) {
                CHECK(ui::inserted_rows(inserts, 480).size() == static_cast<std::size_t>(480 + more));
            }
            const render::Framebuffer8 tall = ui::make_wide_fleets_picture(picture, l);
            const render::Framebuffer8 wide = ui::make_wide_fleets_picture(picture, same);
            REQUIRE(tall.size() == render::Size{width, 480 + more});
            // Above the first cut and below the last one it is the picture of 480 rows.
            for (const std::int32_t y : {0, 100, 231}) {
                CHECK(std::ranges::equal(tall.row(y), wide.row(y)));
            }
            for (const std::int32_t y : {440, 460, 479}) {
                CHECK(std::ranges::equal(tall.row(y + more), wide.row(y)));
            }
        }
    }
}

TEST_CASE("tall fleets: every part is clicked where it is drawn", "[ui][fleets][wide][tall]") {
    for (const std::int32_t width : kWidths) {
        for (const std::int32_t more : {45, 53, 60, 120, 240}) {
            CAPTURE(width, more);
            int leaders = 0;
            ui::FleetsHooks hooks;
            hooks.leaders = [&leaders] {
                ++leaders;
                return ui::Transition::stay();
            };
            auto owned = std::make_unique<ui::FleetsScreen>(fleet_of(200), art(), std::move(hooks));
            ui::FleetsScreen& screen = *owned;
            ui::ScreenStack stack;
            stack.set_canvas({width, 480 + more});
            stack.push(std::move(owned));
            ui::Surface s;
            stack.draw(s);
            REQUIRE(s.pixels().size() == render::Size{width, 480 + more});
            const ui::FleetsLayout& l = screen.layout();
            const std::int32_t dx = width - 640;
            const auto click = [&stack](render::Point at) {
                stack.handle(press(at));
                stack.handle(mouse(ui::InputEvent::Type::mouse_up, at));
            };
            for (std::int32_t cell = 0; cell < l.ships(); ++cell) {
                const render::Point at = l.cell_at(cell);
                CHECK(s.pixels().at({at.x + 29, at.y + 30}) == kShip);
                click({at.x + 1, at.y + 1});
                CHECK(screen.selected_slots().size() == static_cast<std::size_t>(cell + 1));
            }
            // The scroll bar: arrows, both ends of the track, the picture as long as the track.
            const std::int32_t last = l.rows_of(200) - l.grid_rows();
            click({ui::kFleetsDownAt.x + dx + 3, ui::kFleetsDownAt.y + l.grid_down() + 5});
            CHECK(screen.state().first_row == 1);
            click({ui::kFleetsUpAt.x + dx + 3, ui::kFleetsUpAt.y + 5});
            CHECK(screen.state().first_row == 0);
            const std::int32_t bar = ui::kFleetsBarField.x + dx + 5;
            stack.handle(press({bar, ui::kFleetsBarField.y + l.track()}));
            CHECK(screen.state().first_row == last);
            stack.handle(release());
            CHECK(s.pixels().at({ui::kFleetsThumbAt.x + dx, ui::kFleetsThumbAt.y + l.track()}) == kThumb);
            CHECK(s.pixels().at({ui::kFleetsThumbAt.x + dx, ui::kFleetsThumbAt.y + l.track() + 1}) != kThumb);

            // The two rows of buttons.
            CHECK(first_of(s, 390 + more, kDimScrap) == ui::kFleetsScrapAt.x + dx);
            click({ui::kFleetsLeadersAt.x + 5, 440 + more});
            CHECK(leaders == 1);
            const auto support = first_of(s, 440 + more, kSupportOn);
            REQUIRE(support);
            stack.handle(press({*support + 5, 440 + more}));  // the art has no picture of the filter off
            CHECK_FALSE(screen.state().support);
            click({ui::kFleetsRelocateAt.x + dx / 2 + 5, 390 + more});
            CHECK(screen.state().mode == ui::FleetsMode::relocate);
            CHECK(screen.click_sound({ui::kFleetsAllAt.x + 5, 390 + more}) == ui::ClickSound::none);  // no field now
            const ui::ScreenHelp help = l.help(3);
            CHECK(help.record_at({ui::kFleetsAllAt.x + 5, 390 + more}) == 368);
            CHECK(help.record_at({ui::kFleetsReturnAt.x + dx + 5, 440 + more}) == 374);
            CHECK(help.record_at({100, 460 + more}) == 366);
            const render::Point corner = l.cell_at(l.ships() - 1);
            CHECK(help.record_at({corner.x + 28, corner.y + 28}) == 360);
            click({ui::kFleetsReturnAt.x + dx + 5, 440 + more});
            CHECK(stack.empty());
        }
    }
}

TEST_CASE("tall fleets: another height keeps the first ship in sight", "[ui][fleets][tall]") {
    ui::FleetsScreen screen(fleet_of(100), art());
    ui::InputEvent wheel = mouse(ui::InputEvent::Type::mouse_wheel, {400, 100});
    wheel.wheel = -7;
    screen.handle(wheel);
    screen.set_canvas({640, 600});
    CHECK(screen.state().first_row == 7);
    wheel.wheel = -100;
    screen.handle(wheel);
    CHECK(screen.state().first_row == 18);  // 25 rows of four, seven of them in sight
    screen.set_canvas({640, 480});
    CHECK(screen.state().first_row == 18);
}

TEST_CASE("tall fleets: a smaller size of the picture only for a fleet that fills most of its grid (#454)",
          "[ui][fleets][picture-size]") {
    const render::Size automatic{960, 540};
    const render::Size finer{1280, 720};
    const auto cells = [](render::Size canvas) {
        return static_cast<std::size_t>(ui::FleetsLayout::for_canvas(canvas).ships());
    };
    REQUIRE(cells(finer) > cells(automatic));
    CHECK_FALSE(ui::FleetsScreen(fleet_of(cells(automatic)), art()).shows_more(finer, automatic));
    CHECK(ui::FleetsScreen(fleet_of(std::max(cells(automatic) + 1, (cells(finer) * 3 + 3) / 4)), art())
              .shows_more(finer, automatic));
    CHECK_FALSE(ui::FleetsScreen(fleet_of(cells(finer)), art()).shows_more({1920, 1080}, finer));
    // The largest fleet decides, also when another one is shown.
    sim::FleetsView two = fleet_of(3);
    two.icons.push_back(two.icons.front());
    two.ships.push_back(fleet_of(cells(finer)).ships.front());
    CHECK(ui::FleetsScreen(two, art()).shows_more(finer, automatic));
}
