// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The build screen on a canvas wider than the original's 640 columns (#164): wider lists, a long building list in two
// columns, every click area where its part is drawn, and 640 columns are the original. Synthetic data only.
#include "openmoo2/ui/wide_build.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "height_change.hpp"
#include "held_walk.hpp"
#include "openmoo2/ui/build_screen.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/refit_popup.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/wide_landscape.hpp"
#include "width_change.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<std::int32_t, 6> kWidths{704, 854, 960, 1120, 1148, 1280};

// A one-colour picture.
std::shared_ptr<render::Sprite> block(std::int32_t w, std::int32_t h, std::uint8_t colour) {
    auto s = std::make_shared<render::Sprite>();
    s->size = {w, h};
    s->coding = render::Sprite::Coding::raw;
    s->bytes.assign(static_cast<std::size_t>(w * h), colour);
    return s;
}

// Every column has a colour of its own in turn: 1 + x % 190. Value 0 = hole, as in the pictures of the game.
std::shared_ptr<render::Sprite> striped_frame() {
    auto s = block(640, 480, 0);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const bool list = x >= 9 && x < 186 && y >= 10 && y < 470;
            const bool ships = x >= 482 && x < 630 && y >= 10 && y < 308;
            const bool panel = x >= 204 && x < 462 && y >= 114 && y < 304;
            if (!list && !ships && !panel) {
                s->bytes[static_cast<std::size_t>(y * 640 + x)] = static_cast<std::uint8_t>(1 + x % 190);
            }
        }
    }
    return s;
}

// Every letter is `font` + 4 pixels wide, two pixels between the letters.
render::FontSet plain_fonts() {
    render::FontSet fonts;
    for (std::size_t i = 0; i < fonts.faces.size(); ++i) {
        fonts.faces[i].height = 7 + 2 * static_cast<std::int32_t>(i);
        fonts.faces[i].hspace = 2;
        fonts.faces[i].advance.fill(static_cast<std::uint8_t>(4 + i));
    }
    return fonts;
}

// Made-up art of the build screen.
std::shared_ptr<ui::BuildScreenArt> art() {
    auto a = std::make_shared<ui::BuildScreenArt>();
    a->frame = striped_frame();
    a->cancel = block(62, 19, 1);
    a->ok = block(64, 19, 1);
    a->auto_build = block(134, 22, 1);
    a->repeat = block(113, 21, 1);
    a->refit = block(61, 19, 1);
    a->design = block(61, 19, 1);
    a->confirm = std::make_shared<ui::ConfirmBoxArt>();
    a->texts.tech = std::make_shared<const std::vector<std::string>>(std::vector<std::string>(400, "bld"));
    return a;
}

// A colony that can build the buildings 1 .. `buildings`.
sim::BuildScreenView view(std::int16_t buildings) {
    sim::BuildScreenView v;
    v.colony = 4;
    v.design_buttons = true;
    v.queue.fill(sim::kQueueEmpty);
    v.queue[0] = sim::kQueueTradeGoods;
    for (std::int16_t id = 1; id <= buildings; ++id) {
        v.building_ids.push_back(id);
    }
    v.ships = {{sim::kQueueFreighters, false}, {sim::kQueueGap, false}, {sim::kQueueSpy, false}};
    return v;
}

// Mouse events at a canvas position.
ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}
// Input events for the screen under test.
ui::InputEvent down(render::Point at) {
    return mouse(ui::InputEvent::Type::mouse_down, at);
}

// The middle of a button of the original's size at its place in the layout.
render::Point on_button(render::Point at, const ui::BuildLayout& l) {
    return {at.x + l.buttons_x() + 20, at.y + 8};
}

}  // namespace

TEST_CASE("wide build: 640 columns are the original's layout", "[ui][build][wide]") {
    const auto l = ui::BuildLayout::for_width(640);
    CHECK(l == ui::BuildLayout{});
    CHECK(ui::BuildLayout::for_width(200).width == 640);
    CHECK(ui::BuildLayout::for_width(855).width == 854);
    CHECK(l.help().areas == ui::help::build().areas);
    for (const std::size_t count : {1U, 23U, 24U, 42U, 50U}) {
        const ui::BuildListPlace b = l.buildings(count);
        CHECK(b.columns == 1);
        CHECK(b.width == ui::kBuildLeftWidth);
        CHECK(b.at(0) == render::Point{ui::kBuildLeftX, ui::kBuildListTop});
    }
    // The rows of the original's field table: 172 wide from x 13, 139 wide from x 485 (#1651).
    CHECK(l.buildings(5).field(1) == render::Rect{13, 39, 172, 19});
    CHECK(l.ships(5).field(0).x == 485);
    CHECK(l.ships(5).field(0).w == 139);
    CHECK(l.buildings(23).pitch == 19);
    CHECK(l.buildings(24).pitch == 18);
    CHECK(l.buildings(42).pitch == 10);
    CHECK(l.ships(16).pitch == 18);
    CHECK(l.ships(16).x == ui::kBuildRightX);
}

TEST_CASE("wide build: the three panels share the extra columns", "[ui][build][wide]") {
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto l = ui::BuildLayout::for_width(w);
        CHECK(l.left + l.middle + l.right == w - 640);
        CHECK(l.left > 0);
        CHECK(l.middle > 0);
        CHECK(l.right > 0);
        for (const ui::PictureBand& band : l.bands()) {
            CHECK(ui::inserted_columns(band.inserts).size() == static_cast<std::size_t>(w));
        }
    }
}

TEST_CASE("wide build: every name of a list is found where it stands", "[ui][build][wide]") {
    for (const std::int32_t w : kWidths) {
        const auto l = ui::BuildLayout::for_width(w);
        for (std::size_t count = 1; count <= 50; ++count) {
            CAPTURE(w, count);
            for (const ui::BuildListPlace& p : {l.buildings(count), l.ships(count)}) {
                for (std::size_t i = 0; i < count; ++i) {
                    const render::Point at = p.at(i);
                    REQUIRE(p.entry_at(at) == i);
                    REQUIRE(p.entry_at({at.x + p.width, at.y + p.pitch - 1}) == i);  // the field's last column (#1651)
                    REQUIRE(p.field(i) == render::Rect{at.x, at.y, p.width + 1, p.pitch});
                    REQUIRE(at.y + p.pitch <= 480);
                }
                CHECK_FALSE(p.entry_at({p.x - 1, 100}));
                CHECK_FALSE(p.entry_at({p.x + p.step * (p.columns - 1) + p.width + 1, 100}));
                CHECK_FALSE(p.entry_at({p.x, ui::kBuildListTop - 1}));
            }
        }
    }
}

TEST_CASE("wide build: a long building list stands in two columns with the full pitch", "[ui][build][wide]") {
    CHECK(ui::BuildLayout::for_width(704).buildings(42).columns == 1);
    for (const std::int32_t w : {854, 1280}) {
        const auto l = ui::BuildLayout::for_width(w);
        CHECK(l.buildings(23).columns == 1);
        const ui::BuildListPlace p = l.buildings(41);
        CHECK(p.columns == 2);
        CHECK(p.rows == 21);
        CHECK(p.pitch == 19);
        CHECK(p.at(21).y == ui::kBuildListTop);
        CHECK(p.at(21).x > p.at(0).x + p.width);
        // Below the last row of the first column there is nothing, not a name of the second one.
        const auto below = p.entry_at({p.x + 5, ui::kBuildListTop + 19 * 21 + 5});
        REQUIRE(below);
        CHECK(*below >= 41);
    }
}

TEST_CASE("wide build: a list takes the largest font that fits", "[ui][build][wide]") {
    const render::FontSet fonts = plain_fonts();
    const render::TextStyle base{.font = 4};
    const std::vector<std::string> names{"a", "0123456789"};  // 100 pixels in font 4, 90 with one between the letters
    const auto style = [&](std::int32_t width, std::int32_t pitch, bool wide) {
        return ui::build_list_style(fonts, base, {.width = width, .pitch = pitch}, names, wide);
    };
    CHECK(style(100, 19, true).font == 4);
    CHECK_FALSE(style(100, 19, true).hspace);
    CHECK(style(99, 19, true).font == 4);
    CHECK(style(99, 19, true).hspace == 1);
    CHECK(style(89, 19, true).font == 3);
    CHECK(style(100, 18, true).font == 4);
    CHECK(style(100, 15, true).font == 3);
    // The original: by the pitch alone, then the next smaller font.
    CHECK(style(100, 19, false).font == 4);
    CHECK(style(99, 19, false).font == 3);
    CHECK_FALSE(style(99, 19, false).hspace);
    CHECK(style(100, 18, false).font == 2);
    CHECK(style(100, 10, false).font == 1);
}

TEST_CASE("wide build: the frame fills the width, its holes stay open and the buttons move as a whole",
          "[ui][build][wide]") {
    const auto frame = striped_frame();
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto l = ui::BuildLayout::for_width(w);
        const render::Sprite wide = ui::make_wide_build_frame(*frame, l);
        REQUIRE(wide.size == render::Size{w, 480});
        render::Framebuffer8 picture(wide.size, 250);
        render::draw_sprite(picture, wide, {0, 0}, nullptr);
        const auto open = [&](std::int32_t x, std::int32_t y) { return picture.at({x, y}) == 250; };
        for (const std::int32_t y : {10, 200, 307}) {
            CHECK_FALSE(open(8, y));
            CHECK(open(9, y));
            CHECK(open(185 + l.left, y));
            CHECK_FALSE(open(186 + l.left, y));
            CHECK_FALSE(open(481 + l.ships_x(), y));
            CHECK(open(482 + l.ships_x(), y));
            CHECK(open(629 + w - 640, y));
            CHECK_FALSE(open(630 + w - 640, y));
        }
        CHECK(open(204 + l.panel_x(), 150));
        CHECK(open(461 + l.ships_x(), 150));
        CHECK_FALSE(open(462 + l.ships_x(), 150));
        for (std::int32_t x = 0; x < w; ++x) {  // no gap in the rails and on the plate
            REQUIRE_FALSE(open(x, 5));
            REQUIRE_FALSE(open(x, 475));
            REQUIRE((x < 482 + l.ships_x() || !open(x, 320)));
            REQUIRE((x < 482 + l.ships_x() || !open(x, 420)));
        }
        for (std::int32_t x = 490; x < 625; ++x) {
            REQUIRE(picture.at({x + l.buttons_x(), 388}) == 1 + x % 190);
        }
    }
}

TEST_CASE("wide build: the landscape is the colony screen's own, in the build screen's place", "[ui][build][wide]") {
    // Ground below row 200 with hills that repeat every 97 columns; 0 = sky.
    auto picture = std::make_shared<render::Sprite>();
    picture->size = {640, 480};
    picture->coding = render::Sprite::Coding::raw;
    picture->bytes.assign(std::size_t{640} * 480, 0);
    for (std::int32_t x = 0; x < 640; ++x) {
        for (std::int32_t y = 200 + std::abs(x % 97 - 48); y < 480; ++y) {
            picture->bytes[static_cast<std::size_t>(y * 640 + x)] =
                static_cast<std::uint8_t>(40 + (x * 7 + y * 3) % 90);
        }
    }
    ui::ColonyScreenArt colony;
    colony.backdrop = picture;
    for (std::size_t i = 0; i < colony.base_palette.size(); ++i) {
        colony.base_palette[i] = {static_cast<std::uint8_t>(i / 4), static_cast<std::uint8_t>(i / 4),
                                  static_cast<std::uint8_t>(i / 4)};
    }
    const auto wide = ui::wide_colony_backdrop(colony);
    REQUIRE(wide);
    CHECK(wide->size == render::Size{640 + 2 * ui::kLandscapeRoom, 480});
    CHECK(ui::wide_colony_backdrop(colony) == wide);  // kept, not made again
    ui::ColonyScreenArt same = colony;
    same.backdrop = std::make_shared<render::Sprite>(*picture);  // another object, the same picture
    CHECK(ui::wide_colony_backdrop(same) == wide);
    render::Framebuffer8 whole(wide->size, 0);
    render::draw_sprite(whole, *wide, {0, 0}, nullptr);

    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto l = ui::BuildLayout::for_width(w);
        const auto build = ui::colony_landscape_art(colony, l.landscape());
        CHECK(build->wide_backdrop == wide);
        ui::Surface surface;
        surface.set_width(w);
        ui::draw_colony_backdrop(surface, *build);
        for (std::int32_t y = 0; y < 480; y += 7) {
            for (std::int32_t x = 0; x < w; ++x) {
                const std::int32_t from = x - l.landscape_x() + ui::kLandscapeRoom;
                const std::uint8_t expected = from >= 0 && from < wide->size.w ? whole.at({from, y}) : 0;
                REQUIRE(surface.pixels().at({x, y}) == expected);
            }
        }
        // At 640 columns nothing is continued: the original's picture alone.
        CHECK(ui::colony_landscape_art(colony, {})->wide_backdrop == nullptr);
    }
}

TEST_CASE("wide build: clicks, pressed buttons and help follow the layout", "[ui][build][wide]") {
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        ui::BuildScreen screen(view(40), art(), nullptr);
        openmoo2::test::walk_held(screen);
        REQUIRE(screen.wide());
        screen.set_canvas_width(w);
        const ui::BuildLayout& l = screen.layout();
        REQUIRE(l == ui::BuildLayout::for_width(w));

        // The last building of the list: entry 41 is building 40.
        const render::Point last = l.buildings(42).at(41);
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, {last.x + 3, last.y + 3}));
        CHECK(screen.state().hover_code == 40);
        screen.handle(down({last.x + 3, last.y + 3}));
        CHECK(screen.editor().queue()[1] == 40);
        const render::Point spy = l.ships(3).at(2);
        screen.handle(down({spy.x + 3, spy.y + 3}));
        CHECK(screen.editor().queue()[2] == sim::kQueueSpy);
        // Both ends of a queue slot.
        const std::int32_t slot_end = ui::kBuildQueueSlotX + l.panel_x() + ui::kBuildQueueSlotWidth + l.middle - 1;
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, {ui::kBuildQueueSlotX + l.panel_x(), 345}));
        CHECK(screen.state().queue_slot == 0);
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, {slot_end, 345}));
        CHECK(screen.state().queue_slot == 0);
        screen.handle(mouse(ui::InputEvent::Type::mouse_move, {slot_end + 1, 345}));
        CHECK(screen.state().queue_slot == -1);

        using enum ui::BuildButton;
        for (const auto& [button, at, record] :
             {std::tuple{ok, ui::kBuildOkAt, 511}, std::tuple{cancel, ui::kBuildCancelAt, 537},
              std::tuple{autobuild, ui::kBuildAutoAt, 507}, std::tuple{repeat, ui::kBuildRepeatAt, 510},
              std::tuple{refit, ui::kBuildRefitAt, 508}, std::tuple{design, ui::kBuildDesignAt, 509}}) {
            CAPTURE(record);
            const render::Point p = on_button(at, l);
            screen.handle(down(p));
            CHECK(screen.state().pressed == button);
            screen.handle(mouse(ui::InputEvent::Type::mouse_move, {300, 200}));
            screen.handle(mouse(ui::InputEvent::Type::mouse_up, {300, 200}));
            const auto areas = screen.help().areas;
            const auto found = std::ranges::find_if(
                areas, [&](const ui::HelpArea& a) { return p.x >= a.x1 && p.x <= a.x2 && p.y >= a.y1 && p.y <= a.y2; });
            REQUIRE(found != areas.end());
            CHECK(found->record == record);
        }
        // The whole screen is the last area, its right edge the canvas'.
        CHECK(screen.help().areas.back().x2 == w - 2);
    }
}

TEST_CASE("wide build: a question over the screen stands over the middle panel and is answered there",
          "[ui][build][wide]") {
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        sim::BuildScreenView v = view(3);
        v.ships = {{sim::kQueueSpecialPopFirst, false}};
        v.population = 10;
        v.max_population = 10;
        auto owned = std::make_unique<ui::BuildScreen>(v, art(), nullptr);
        const ui::BuildScreen* screen = owned.get();
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.set_canvas_width(w);
        stack.push(std::move(owned));
        const render::Point android = ui::BuildLayout::for_width(w).ships(1).at(0);
        stack.handle(down({android.x + 3, android.y + 3}));
        CHECK(stack.top() == screen);  // a line of the list waits for the release
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {android.x + 3, android.y + 3}));
        REQUIRE(stack.top() != screen);
        const std::int32_t frame = stack.top()->frame_x();
        CHECK(frame == ui::BuildLayout::for_width(w).landscape_x());
        stack.handle(down({250 + frame, 310}));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {250 + frame, 310}));  // YES
        CHECK(stack.top() == screen);
        CHECK(screen->editor().queue()[1] == sim::kQueueSpecialPopFirst);
    }
}

TEST_CASE("build screen: the field under the pointer counts when the button is let go", "[ui][build][wide]") {
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        auto owned = std::make_unique<ui::BuildScreen>(view(3), art(), nullptr);
        const ui::BuildScreen* screen = owned.get();
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.set_canvas_width(w);
        stack.push(std::move(owned));
        const std::int32_t dx = ui::BuildLayout::for_width(w).buttons_x();
        const render::Point ok{ui::kBuildOkAt.x + dx + 3, ui::kBuildOkAt.y + 3};
        const render::Point repeat{ui::kBuildRepeatAt.x + dx + 3, ui::kBuildRepeatAt.y + 3};
        stack.handle(down(ok));
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, repeat));
        CHECK_FALSE(screen->editor().repeat_mode());
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, repeat));  // pressed on OK, let go on REPEAT BUILD
        CHECK(stack.top() == screen);
        CHECK(screen->editor().repeat_mode());
        stack.handle(down(ok));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {300 + dx, 200}));  // let go beside every field
        CHECK(stack.top() == screen);
    }
}

TEST_CASE("wide build: both refit boxes and a question over them stand over the middle panel", "[ui][build][wide]") {
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        sim::BuildScreenView v = view(3);
        v.refit_known = true;
        v.refit_ships.push_back({.ship = 7, .name = "old", .hull = 1, .officer = 2});
        v.refit_designs[0].named = true;
        v.refit_designs[0].hull = 1;
        const auto a = art();
        auto boxes = std::make_shared<ui::RefitPopupArt>();
        boxes->confirm = std::make_shared<ui::ConfirmBoxArt>();
        a->refit_popups = boxes;
        auto owned = std::make_unique<ui::BuildScreen>(v, a, nullptr);
        const ui::BuildScreen* screen = owned.get();
        ui::ScreenStack stack;
        stack.set_fade_speed(0);
        stack.set_canvas_width(w);
        stack.push(std::move(owned));
        const ui::BuildLayout layout = ui::BuildLayout::for_width(w);
        const std::int32_t frame = layout.landscape_x();
        stack.handle(down(on_button(ui::kBuildRefitAt, layout)));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, on_button(ui::kBuildRefitAt, layout)));
        const ui::Screen* ships = stack.top();
        REQUIRE(ships != screen);
        CHECK(ships->frame_x() == frame);
        const render::Point ship{ui::kRefitShipCentre.x + frame, ui::kRefitShipCentre.y};
        stack.handle(down(ship));
        CHECK(stack.top() == ships);  // it waits for the release
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, ship));
        REQUIRE(stack.top() != ships);  // the question about the leader
        CHECK(stack.top()->frame_x() == frame);
        stack.handle(down({360 + frame, 310}));
        stack.handle(mouse(ui::InputEvent::Type::mouse_up, {360 + frame, 310}));  // NO
        stack.tick();
        const auto* designs = dynamic_cast<const ui::RefitDesignScreen*>(stack.top());
        REQUIRE(designs != nullptr);
        CHECK(designs->frame_x() == frame);
        stack.handle(mouse(ui::InputEvent::Type::mouse_move, {300 + frame, 72}));
        CHECK(designs->state().hover == 0);
    }
}

TEST_CASE("width change: the build screen", "[ui][wide]") {
    const auto pictures = art();
    auto colony = std::make_shared<ui::ColonyScreenArt>();
    colony->backdrop = block(640, 480, 7);
    pictures->colony = colony;
    pictures->fonts = std::make_shared<render::FontSet>(plain_fonts());
    test::check_width_change([&] { return std::make_unique<ui::BuildScreen>(view(40), pictures, nullptr); });
}

TEST_CASE("tall build: queue and buttons move down, the lists and the description get the rows", "[ui][build][tall]") {
    for (const std::int32_t w : {640, 854, 1280}) {
        const auto low = ui::BuildLayout::for_width(w);
        for (const std::int32_t rows : test::kMoreRows) {
            CAPTURE(w, rows);
            ui::BuildScreen screen(view(40), art(), nullptr);
            screen.set_canvas({w, 480 + rows});
            const ui::BuildLayout& l = screen.layout();
            REQUIRE(l == ui::BuildLayout::for_canvas({w, 480 + rows}));
            CHECK(l.landscape() == render::Point{low.landscape_x(), rows});
            // No list gets smaller letters, the last line still ends above the lower rail.
            for (const std::size_t count : {std::size_t{1}, std::size_t{10}, std::size_t{25}, std::size_t{42}}) {
                const auto place = l.buildings(count);
                CHECK((place.columns < low.buildings(count).columns || place.pitch >= low.buildings(count).pitch));
                CHECK(place.at(place.rows - 1).y + place.pitch <= ui::kBuildListBottom + rows);
                const auto ships = l.ships(count);
                CHECK(ships.pitch >= low.ships(count).pitch);
                CHECK(ships.at(count - 1).y + ships.pitch <= ui::kBuildShipListBottom + rows);
            }
            const render::Point last = l.buildings(42).at(41);
            screen.handle(mouse(ui::InputEvent::Type::mouse_move, {last.x + 1, last.y + 1}));
            CHECK(screen.state().hover_code == 40);
            // Every slot of the queue at its first and its last row.
            const std::int32_t x = ui::kBuildQueueSlotX + l.panel_x() + 9;
            for (std::int32_t slot = 0; slot < static_cast<std::int32_t>(sim::kQueueSlots); ++slot) {
                const std::int32_t top = ui::kBuildQueueSlotTop + rows + slot * ui::kBuildQueueSlotPitch;
                screen.handle(mouse(ui::InputEvent::Type::mouse_move, {x, top}));
                CHECK(screen.state().queue_slot == (slot == 0 ? 0 : -1));  // only slot 0 has an item
                screen.handle(down({x, top + 3}));
            }
            screen.handle(mouse(ui::InputEvent::Type::mouse_move, {x, ui::kBuildQueueSlotTop + rows - 1}));
            CHECK(screen.state().queue_slot == -1);

            using enum ui::BuildButton;
            for (const auto& [button, at, record] :
                 {std::tuple{ok, ui::kBuildOkAt, 511}, std::tuple{cancel, ui::kBuildCancelAt, 537},
                  std::tuple{autobuild, ui::kBuildAutoAt, 507}, std::tuple{repeat, ui::kBuildRepeatAt, 510},
                  std::tuple{refit, ui::kBuildRefitAt, 508}, std::tuple{design, ui::kBuildDesignAt, 509}}) {
                CAPTURE(record);
                const render::Point corner{at.x + l.buttons_x(), at.y + rows};
                for (const render::Point p : {corner, render::Point{corner.x + 60, corner.y + 18}}) {
                    screen.handle(down(p));
                    CHECK(screen.state().pressed == button);
                    screen.handle(mouse(ui::InputEvent::Type::mouse_move, {300, 200}));
                    screen.handle(mouse(ui::InputEvent::Type::mouse_up, {300, 200}));
                }
                CHECK(screen.help().record_at({corner.x + 9, corner.y + 9}) == record);
                const auto held = screen.held_buttons();
                CHECK(std::ranges::any_of(held, [&](const ui::HeldButton& b) { return b.at == corner; }));
            }
            // The help of the fields that grow reaches their new ends.
            const auto help = screen.help();
            const auto original = low.help();
            CHECK(help.record_at({20, 469 + rows}) == original.record_at({20, 469}));
            CHECK(help.record_at({490 + l.ships_x(), 308 + rows}) == original.record_at({490 + l.ships_x(), 308}));
            CHECK(help.record_at({300 + l.panel_x(), 302 + rows}) == original.record_at({300 + l.panel_x(), 302}));
            CHECK(help.record_at({300 + l.panel_x(), 465 + rows}) == original.record_at({300 + l.panel_x(), 465}));
            CHECK(help.areas.back().y2 == original.areas.back().y2 + rows);
        }
    }
}

TEST_CASE("tall build: the frame grows in its plain rails only", "[ui][build][tall]") {
    // Every row has a colour of its own in turn.
    auto frame = std::make_shared<render::Sprite>(*striped_frame());
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            std::uint8_t& v = frame->bytes[static_cast<std::size_t>(y * 640 + x)];
            v = v == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(1 + y % 200);
        }
    }
    const auto drawn = [](const render::Sprite& s) {
        render::Framebuffer8 fb(s.size, 250);
        render::draw_sprite(fb, s, {0, 0}, nullptr);
        return fb;
    };
    for (const std::int32_t w : {640, 960}) {
        const auto low = drawn(ui::make_wide_build_frame(*frame, ui::BuildLayout::for_width(w)));
        for (const std::int32_t rows : test::kMoreRows) {
            CAPTURE(w, rows);
            const auto layout = ui::BuildLayout::for_canvas({w, 480 + rows});
            const auto high = drawn(ui::make_wide_build_frame(*frame, layout));
            REQUIRE(high.size() == render::Size{w, 480 + rows});
            const auto from = ui::inserted_rows(layout.cuts(), 480);
            int wrong = 0;
            for (std::int32_t y = 0; y < 480 + rows; ++y) {
                const auto a = low.row(from[static_cast<std::size_t>(y)]);
                wrong += std::ranges::equal(a, high.row(y)) ? 0 : 1;
            }
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("tall build: the height changes while the screen is open", "[ui][build][tall]") {
    const auto pictures = art();
    auto colony = std::make_shared<ui::ColonyScreenArt>();
    colony->backdrop = test::patterned_painting();
    pictures->colony = colony;
    pictures->fonts = std::make_shared<render::FontSet>(plain_fonts());
    test::check_height_change([&] { return std::make_unique<ui::BuildScreen>(view(40), pictures, nullptr); });
}

TEST_CASE("wide build screen: the quiet line below the ships is in the middle of their panel (#1053)", "[ui][build]") {
    for (const render::Size canvas : {render::Size{640, 480}, {854, 480}, {1280, 720}, {1280, 960}}) {
        const auto l = ui::BuildLayout::for_canvas(canvas);
        for (const std::size_t rows : {std::size_t{3}, std::size_t{12}, std::size_t{17}, std::size_t{30}}) {
            CAPTURE(canvas.w, canvas.h, rows);
            const render::Rect place = ui::fill_line_place(l, rows);
            // The panel lies between the rails: from 480 to 632 on the original's picture.
            const std::int32_t left = 480 + l.left + l.middle;
            const std::int32_t right = 632 + l.left + l.middle + l.right;
            CHECK(2 * place.x + place.w == left + right);
            // It begins below the last ship and ends at the rail.
            const auto ships = l.ships(rows);
            CHECK(place.y >= ships.at(rows - 1).y + ships.pitch);
            CHECK(place.y + place.h == ui::kBuildShipListBottom + l.rows);
        }
    }
}
