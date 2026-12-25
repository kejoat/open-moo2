// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy map and its boxes on a canvas of more than 480 rows (#503, docs/design/tall-screens.md): frame, buttons,
// values, camera, popup places, help areas, tooltips and the tutorial. No game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <memory>
#include <optional>
#include <vector>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/help_areas.hpp"
#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/map_distance_screen.hpp"
#include "openmoo2/ui/map_layout.hpp"
#include "openmoo2/ui/pointer.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/star_system_popup.hpp"
#include "openmoo2/ui/tooltips.hpp"
#include "openmoo2/ui/tutorial_layer.hpp"

using namespace openmoo2;
using ui::MapLayout;

namespace {

// A frame picture whose pixels tell their place, open at the map window as the original's.
render::Sprite open_frame() {
    render::Sprite out;
    out.size = {640, 480};
    for (std::int32_t y = 0; y < 480; ++y) {
        const auto run = [&](std::int32_t from, std::int32_t to) {
            out.runs.push_back({.row = y,
                                .skip_from = from,
                                .column = from,
                                .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                .count = static_cast<decltype(out.runs.back().count)>(to - from)});
            for (std::int32_t x = from; x < to; ++x) {
                out.bytes.push_back(static_cast<std::uint8_t>(1 + (x * 7 + y * 13) % 250));
            }
        };
        if (y >= 22 && y <= 421) {
            run(0, 22);
            run(528, 640);
        } else {
            run(0, 640);
        }
    }
    return out;
}

// Every place of the frame that can be clicked.
std::vector<render::Rect> fields() {
    std::vector<render::Rect> out(ui::kMapButtonFields.begin(), ui::kMapButtonFields.end());
    out.insert(out.end(), ui::kValueBoxes.begin(), ui::kValueBoxes.end());
    return out;
}

sim::GalaxyView tall_view() {
    sim::GalaxyView v;
    v.width = 759;
    v.height = 600;
    v.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    v.stars.push_back({.x = 700, .y = 580, .size = 0, .spectral = sim::StarClass::yellow});
    return v;
}

ui::InputEvent press(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    return e;
}
// Pressed and let go.
void click(ui::ScreenStack& stack, render::Point at) {
    ui::InputEvent e = press(at);
    stack.handle(e);
    e.type = ui::InputEvent::Type::mouse_up;
    stack.handle(e);
}
render::Point middle(const render::Rect& r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}

}  // namespace

TEST_CASE("tall map: no more rows are today's layout, more rows only move and never cut a button",
          "[ui][galaxy][tall]") {
    const std::int32_t width = GENERATE(640, 854, 960, 1280, 1920);
    const MapLayout flat = MapLayout::for_width(width);
    CHECK(MapLayout::for_canvas({width, 480}).area() == flat.area());
    CHECK(MapLayout::for_canvas({width, 0}).height == 480);
    CHECK(flat.original() == (width == 640));
    for (const std::int32_t rows : {0, 1, 45, 53, 60, 120, 240, 600}) {
        CAPTURE(width, rows);
        const MapLayout l = MapLayout::for_canvas({width, 480 + rows});
        CHECK(l.area() == render::ClipRect{22, 22, width - 113, 421 + rows});
        for (const render::Rect& field : fields()) {
            const render::Rect was = flat.place(field);
            const render::Rect now = l.place(field);
            CAPTURE(field.x, field.y);
            CHECK(now.x == was.x);
            CHECK(now.w == was.w);
            CHECK(now.h == was.h);
            const bool value = std::ranges::find(ui::kValueBoxes, field) != ui::kValueBoxes.end();
            // The five boxes stay below the stardate, the rows are free below them (#1055).
            CHECK(now.y - was.y == (field == ui::kGameButton || value ? 0 : rows));
        }
        CHECK(l.moved({580, 33}).y == 33);  // the stardate
        const render::Rect research = l.place(ui::kValueBoxes.back());
        CHECK(l.place(ui::kTurnButton).y - (research.y + research.h) ==
              flat.place(ui::kTurnButton).y - (flat.place(ui::kValueBoxes.back()).y + research.h) + rows);
        for (const ui::PictureZone& zone : l.zones()) {  // all parts get the same number of rows
            CHECK(ui::row_shift(zone.inserts, 479) == rows);
        }
    }
}

TEST_CASE("tall map: the frame fills the canvas, its buttons and boxes are the same pictures", "[ui][galaxy][tall]") {
    const render::Sprite frame = open_frame();
    for (const std::int32_t width : {640, 854, 960, 1280, 1920}) {
        const MapLayout flat = MapLayout::for_width(width);
        const ui::WideFrame before = ui::make_wide_frame(frame, flat);
        for (const std::int32_t rows : {1, 45, 60, 120, 240}) {
            CAPTURE(width, rows);
            const MapLayout l = MapLayout::for_canvas({width, 480 + rows});
            const ui::WideFrame wide = ui::make_wide_frame(frame, l);
            REQUIRE(wide.pixels.size() == render::Size{width, 480 + rows});
            // Open exactly over the map window.
            const render::ClipRect a = l.area();
            int wrong = 0;
            for (std::int32_t y = 0; y < 480 + rows; ++y) {
                for (std::int32_t x = 0; x < width; ++x) {
                    const bool window = x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2;
                    const auto at = static_cast<std::size_t>(y) * static_cast<std::size_t>(width);
                    wrong += (wide.opaque[at + static_cast<std::size_t>(x)] == 0) != window ? 1 : 0;
                }
            }
            CHECK(wrong == 0);
            int other = 0;
            for (const render::Rect& field : fields()) {
                const render::Rect was = flat.place(field);
                const render::Rect now = l.place(field);
                for (std::int32_t y = 0; y < now.h; ++y) {
                    for (std::int32_t x = 0; x < now.w; ++x) {
                        other += wide.pixels.at({now.x + x, now.y + y}) != before.pixels.at({was.x + x, was.y + y});
                    }
                }
            }
            CHECK(other == 0);
        }
    }
}

TEST_CASE("tall map camera: the whole galaxy in the middle, one step closer where it fits", "[ui][galaxy][tall]") {
    const ui::MapExtent huge{.width = 1518, .height = 1200, .whole_scale = 30, .saved_scale = 30};
    struct Case {
        render::Size canvas;
        std::uint16_t scale;
    };
    for (const Case& c : {Case{{1280, 480}, 30}, Case{{640, 600}, 30}, Case{{960, 600}, 30}, Case{{960, 679}, 30},
                          Case{{960, 680}, 20}, Case{{640, 1200}, 30}, Case{{1280, 720}, 20}, Case{{1920, 1080}, 15}}) {
        CAPTURE(c.canvas.w, c.canvas.h);
        const MapLayout l = MapLayout::for_canvas(c.canvas);
        ui::MapExtent seen = huge;
        seen.whole_scale = ui::whole_scale_for(huge, l);
        CHECK(seen.whole_scale == c.scale);
        CHECK(ui::whole_scale_for(seen, l) == c.scale);
        CHECK(ui::whole_scale_for(seen, MapLayout{}) == 30);  // a smaller window again: the scale of the save
        const ui::MapViewport v = ui::MapViewport::whole_galaxy(30, 3).seen_by({}, seen, l);
        const render::ClipRect a = l.area();
        const render::Point first = v.to_screen(0, 0);
        const render::Point last = v.to_screen(1518, 1200);
        CHECK(first.x >= a.x1 - 1);
        CHECK(first.y >= a.y1 - 1);
        CHECK(last.x <= a.x2 + 1);
        CHECK(last.y <= a.y2 + 1);
        CHECK(std::abs((first.x - a.x1) - (a.x2 - last.x)) <= 6);  // whole galaxy units only
        CHECK(std::abs((first.y - a.y1) - (a.y2 - last.y)) <= 6);
    }
    // Zoomed in, the view reaches the galaxy's last row and no further (scrolling at the window's edge, #437).
    const MapLayout l = MapLayout::for_canvas({960, 540});
    const ui::MapCamera end = ui::scrolled({.scale = 10, .middle = {759, 600}}, huge, l, {9999, 9999});
    CHECK(ui::view_corner(end, huge, l) == render::Point{1518 - 826, 1200 - 460});
}

TEST_CASE("tall map camera: a wide galaxy takes the height it can use (#432)", "[ui][galaxy][tall]") {
    const ui::MapExtent wide{.width = 1821, .height = 1000, .whole_scale = 36, .saved_scale = 36};
    CHECK(ui::whole_scale_for(wide, MapLayout::for_canvas({960, 480})) == 25);
    CHECK(ui::whole_scale_for(wide, MapLayout::for_canvas({960, 540})) == 23);   // now the width decides
    CHECK(ui::whole_scale_for(wide, MapLayout::for_canvas({1280, 540})) == 22);  // 460 rows
    // A small one is not drawn larger than the original's closest scale, but never smaller than with 480 rows.
    const ui::MapExtent small{.width = 607, .height = 333, .whole_scale = 12, .saved_scale = 12};
    CHECK(ui::whole_scale_for(small, MapLayout::for_width(960)) == 9);
    CHECK(ui::whole_scale_for(small, MapLayout::for_canvas({960, 540})) == 9);
    CHECK(ui::whole_scale_for(small, MapLayout::for_canvas({1920, 1080})) == 9);
    // The pictures of the stars follow the scale between the original's four.
    ui::MapViewport v{.scale = 16, .zoom_cap = 3};
    CHECK(v.sprite_step() == 2);
    v.scale = 25;
    CHECK(v.sprite_step() == 3);
}

TEST_CASE("tall map screen: stars, TURN, help and back to 480 rows", "[ui][galaxy][tall]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-tall"));
    ui::Assets assets(files);
    auto art = ui::load_galaxy_map_art(assets, tall_view());
    REQUIRE(art);
    auto screen = std::make_unique<ui::GalaxyMapScreen>(tall_view(), ui::MapViewport::whole_galaxy(15, 1), *art);
    ui::GalaxyMapScreen* map = screen.get();
    ui::MapCamera camera;
    map->set_camera(&camera);
    int turns = 0;
    std::optional<std::size_t> star;
    map->set_turn_handler([&] {
        ++turns;
        return ui::Transition::stay();
    });
    map->set_star_handler([&](std::size_t s, render::Point) {
        star = s;
        return ui::Transition::stay();
    });
    ui::ScreenStack stack;
    stack.push(std::move(screen));
    ui::Surface s;
    stack.draw(s);
    const std::vector<std::uint8_t> flat(s.pixels().pixels().begin(), s.pixels().pixels().end());

    for (const render::Size canvas : {render::Size{640, 540}, {960, 540}, {840, 525}, {1280, 600}}) {
        CAPTURE(canvas.w, canvas.h);
        stack.set_canvas(canvas);
        stack.draw(s);
        CHECK(s.pixels().size() == canvas);
        const render::Point low = map->viewport().to_screen(700, 580);
        CHECK(low.y > 400);
        CHECK(s.pixels().at(low) >= 100);  // drawn, also below row 421
        star.reset();
        click(stack, low);
        CHECK(star == std::optional<std::size_t>{1});
        const render::Rect turn = MapLayout::for_canvas(canvas).place(ui::kTurnButton);
        CHECK(turn.y == 441 + canvas.h - 480);
        turns = 0;
        for (const render::Point at :
             {middle(turn), render::Point{turn.x, turn.y}, {turn.x + turn.w - 1, turn.y + turn.h - 1}}) {
            click(stack, at);
        }
        CHECK(turns == 3);
        click(stack, {turn.x + 5, turn.y - 1});
        CHECK(turns == 3);
        // The three pixels of the star field come again below row 480.
        CHECK(s.pixels().at({30, 30}) == 10);
    }
    stack.set_canvas({640, 480});
    stack.draw(s);
    CHECK(std::ranges::equal(s.pixels().pixels(), flat));
}

TEST_CASE("tall map: the place of a box leaves the star's rows free where it can", "[ui][galaxy][tall]") {
    for (const std::int32_t h : {525, 540, 600, 720}) {
        const std::int32_t room = h - 480;
        for (std::int32_t y = 22; y <= 421 + room; ++y) {
            CAPTURE(h, y);
            const std::int32_t top = ui::frame_top(h, ui::map_frame_shift({640, h}, {300, y}).y);
            REQUIRE(top >= 0);
            REQUIRE(top <= room);
            const render::Point in{300, y - top};
            const std::int32_t box = ui::popup_origin(in).y;
            const std::int32_t covered = std::min(in.y - box, box + 272 - in.y);  // how deep in the box, < 0 = beside
            // The better of the two ends of the way the frame has.
            const auto depth = [](std::int32_t row) { return row < 200 ? row - 148 : 294 - row; };
            REQUIRE(covered <= std::max(0, std::min(depth(y), depth(y - room))) + 60);
            if (y <= 140 || y >= 296 + room || room >= 176) {
                REQUIRE(covered < 0);
            }
        }
    }
    CHECK(ui::map_frame_shift({640, 480}, {100, 400}) == render::Point{});
}

TEST_CASE("tall map: help areas, tooltips and the tutorial follow the parts", "[ui][help][tall]") {
    sim::MapValues values;
    values.treasury = 200;
    for (const std::int32_t width : {640, 960, 1280}) {
        for (const std::int32_t rows : {0, 45, 60, 120}) {
            CAPTURE(width, rows);
            const render::Size canvas{width, 480 + rows};
            const MapLayout l = MapLayout::for_canvas(canvas);
            const ui::ScreenHelp help = ui::help::galaxy_map(canvas);
            const ui::ScreenHelp flat = ui::help::galaxy_map({width, 480});
            REQUIRE(help.areas.size() == flat.areas.size());
            for (std::size_t k = 0; k < help.areas.size(); ++k) {
                CHECK(help.areas[k].y2 < canvas.h);
                CHECK(help.areas[k].y2 - help.areas[k].y1 == flat.areas[k].y2 - flat.areas[k].y1);
            }
            for (const render::Rect& field : fields()) {
                CHECK(help.record_at(middle(l.place(field))) ==
                      flat.record_at(middle(MapLayout::for_width(width).place(field))));
            }
            const render::Point money = middle(l.place(ui::kValueBoxes[0]));
            const render::Point frame{(width - 640) / 2, rows / 2};
            CHECK(ui::help::map_popup(canvas, frame).record_at({money.x - frame.x, money.y - frame.y}) == 286U);
            CHECK(ui::map_panel_tooltip(money, canvas, values, Language::english, 0).starts_with("Treasury"));
            CHECK(ui::map_panel_tooltip({money.x, 24}, canvas, values, Language::english, 0).empty());

            CHECK(ui::tutorial_place_rect(TutorialPlace::turn_button, canvas) == l.place(ui::kTurnButton));
            const ui::TutorialKeep keep = ui::tutorial_keep_free("galaxy-map", {}, canvas);
            const auto box = ui::tutorial_layout(l.place(ui::kTurnButton), keep, canvas, 2, 0);
            REQUIRE(box);
            CHECK(box->box.y + box->box.h <= l.place(ui::kColoniesButton).y);
        }
    }
}

TEST_CASE("tall map: the distance tool knows map, panel and buttons", "[ui][galaxy][tall]") {
    ui::ScreenStack stack;
    auto screen = std::make_unique<ui::GalaxyMapScreen>(tall_view(), ui::MapViewport::whole_galaxy(15, 1), nullptr);
    ui::GalaxyMapScreen& map = *screen;
    stack.push(std::move(screen));
    stack.push(
        std::make_unique<ui::MapDistanceScreen>(map, [](std::size_t, std::size_t) { return ui::StarDistance{}; }));
    stack.set_canvas({960, 540});
    const ui::Screen& tool = *stack.top();
    CHECK(tool.canvas_height() == 540);
    CHECK(tool.frame_y() == 0);
    CHECK(tool.pointer_cursor({300, 470}) == ui::kPointerFrom);
    CHECK(tool.pointer_cursor({300, 495}) == ui::kPointerNormal);
}
