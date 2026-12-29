// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The galaxy map on a wide canvas (docs/design/widescreen.md): frame columns, buttons, camera, popup places.
#include "openmoo2/ui/map_layout.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <string>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/sim/galaxy_generator.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_camera.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;
using ui::MapLayout;

TEST_CASE("map layout: 640 columns are the original's", "[ui][galaxy][wide]") {
    const MapLayout l = MapLayout::for_width(640);
    CHECK(l.area() == render::ClipRect{22, 22, 527, 421});
    for (const render::Rect& b : {ui::kColoniesButton, ui::kPlanetsButton, ui::kFleetsButton, ui::kLeadersButton,
                                  ui::kRacesButton, ui::kTurnButton, ui::kResearchReadout}) {
        CHECK(l.place(b) == b);
    }
    std::vector<std::int32_t> all(640);
    std::iota(all.begin(), all.end(), 0);
    for (const std::int32_t y : {0, 21, 22, 421, 422, 440, 450, 479}) {
        CHECK(l.columns(y) == all);
    }
    CHECK(MapLayout::for_width(0).width == 640);
    CHECK(MapLayout::for_width(-7).width == 640);
    CHECK(MapLayout::for_width(1001).width == 1000);
}

TEST_CASE("map layout: every original column stays and the rows fill the canvas", "[ui][galaxy][wide]") {
    const std::int32_t width = GENERATE(642, 768, 854, 960, 1120, 1148, 1280, 1708, 1920, 2560);
    const MapLayout l = MapLayout::for_width(width);
    CAPTURE(width);
    for (std::int32_t y = 0; y < 480; ++y) {
        const std::vector<std::int32_t> c = l.columns(y);
        REQUIRE(c.size() == static_cast<std::size_t>(width));
        std::vector<bool> seen(640);
        std::int32_t gaps = 0;
        for (const std::int32_t x : c) {
            REQUIRE(x >= -1);
            REQUIRE(x < 640);
            if (x < 0) {
                ++gaps;
            } else {
                seen[static_cast<std::size_t>(x)] = true;
            }
        }
        REQUIRE(std::ranges::find(seen, false) == seen.end());
        REQUIRE(gaps == (y >= 22 && y <= 421 ? width - 640 : 0));
        REQUIRE(c.front() == 0);
        REQUIRE(c.back() == 639);
    }
    // Both ends of every button show the same picture columns as in the original.
    for (const render::Rect& b : {ui::kColoniesButton, ui::kPlanetsButton, ui::kFleetsButton, ui::kLeadersButton,
                                  ui::kRacesButton, ui::kTurnButton, ui::kZoomInButton, ui::kZoomOutButton}) {
        const render::Rect now = l.place(b);
        const std::vector<std::int32_t> c = l.columns(b.y);  // not the lettered rows: they grow at the plate itself
        CAPTURE(b.x);
        CHECK(now.w >= b.w);
        CHECK(c[static_cast<std::size_t>(now.x)] == b.x);
        CHECK(c[static_cast<std::size_t>(now.x + now.w - 1)] == b.x + b.w - 1);
    }
    // ZOOM stays in the middle of the bar, the right panel at the right border.
    CHECK(l.place(ui::kZoomInButton).x == ui::kZoomInButton.x + (width - 640) / 2);
    CHECK(l.place(ui::kTurnButton) == render::Rect{544 + width - 640, 441, 65, 26});
    CHECK(l.place(ui::kResearchReadout) == render::Rect{545 + width - 640, 344, 69, 72});
}

TEST_CASE("map camera: zoom and scroll stay inside the galaxy", "[ui][galaxy][wide]") {
    const ui::MapExtent big{.width = 1518, .height = 1200, .whole_scale = 30};
    const MapLayout l = MapLayout::for_width(GENERATE(640, 854, 1120));
    CAPTURE(l.width);
    CHECK(ui::map_scales(30) == std::vector<std::uint16_t>{10, 15, 20, 30});
    CHECK(ui::map_scales(10) == std::vector<std::uint16_t>{10});

    // The whole galaxy: in the middle of the window.
    const ui::MapCamera all{};
    CHECK(ui::view_corner(all, big, l) == render::Point{-(l.extra() / 2) * 3, 0});
    CHECK(ui::scrolled(all, big, l, {100, 100}) == all);
    CHECK(ui::zoomed(all, big, l, -1, {100, 100}) == all);

    // Zooming in keeps the galaxy point under the pointer (up to the rounding of the scales).
    const ui::MapViewport whole = ui::MapViewport::whole_galaxy(30, 3);
    const render::Point at{l.extra() / 2 + 275, 221};  // the middle of the galaxy
    ui::MapCamera c = ui::zoomed(all, big, l, 3, at);
    CHECK(c.scale == 10);
    const render::Point p = whole.seen_by(c, big, l).to_screen(759, 600);
    CHECK(std::abs(p.x - at.x) <= 6);
    CHECK(std::abs(p.y - at.y) <= 6);

    // Scrolling ends at the borders.
    const render::ClipRect a = l.area();
    c = ui::scrolled(c, big, l, {100000, 100000});
    CHECK(ui::view_corner(c, big, l) == render::Point{1518 - (a.x2 - a.x1 + 1), 1200 - 400});
    c = ui::scrolled(c, big, l, {-100000, -100000});
    CHECK(ui::view_corner(c, big, l) == render::Point{0, 0});
    c = ui::scrolled(c, big, l, {10, 20});
    CHECK(ui::view_corner(c, big, l) == render::Point{10, 20});
    CHECK(ui::zoomed(c, big, l, -3, at) == ui::MapCamera{});  // back to the whole galaxy
}

TEST_CASE("map camera: a wide galaxy fills a wide window and fits into a narrow one (#432)", "[ui][galaxy][wide]") {
    const ui::MapExtent huge{.width = 1821, .height = 1000, .whole_scale = 36};
    struct Case {
        std::int32_t width;
        std::uint16_t scale;
    };
    // 640 columns: the scale of the save; 16:9: larger than the normal huge galaxy's 30; 21:9: the height decides.
    for (const Case& c : {Case{640, 36}, Case{854, 26}, Case{960, 25}, Case{1148, 25}, Case{1280, 25}}) {
        CAPTURE(c.width);
        const MapLayout l = MapLayout::for_width(c.width);
        const std::uint16_t scale = ui::whole_scale_for(huge, l);
        CHECK(scale == c.scale);
        ui::MapExtent fitted = huge;
        fitted.whole_scale = scale;
        CHECK(ui::whole_scale_for(fitted, l) == scale);  // asked again: the same
        const render::ClipRect a = l.area();
        const ui::MapViewport v = ui::MapViewport::whole_galaxy(36, 3).seen_by({}, fitted, l);
        CHECK(v.scale == scale);
        CHECK(v.whole_scale == scale);
        const render::Point first = v.to_screen(0, 0);
        const render::Point last = v.to_screen(1821, 1000);
        CHECK(first.x >= a.x1 - 1);
        CHECK(first.y >= a.y1 - 1);
        CHECK(last.x <= a.x2 + 1);
        CHECK(last.y <= a.y2 + 1);
        CHECK(std::abs((first.x - a.x1) - (a.x2 - last.x)) <= 2);  // in the middle
        CHECK(std::abs((first.y - a.y1) - (a.y2 - last.y)) <= 2);
        // zoomed in and back; a view further away than the whole galaxy is the whole galaxy
        const ui::MapCamera near = ui::zoomed({}, fitted, l, 1, {200, 200});
        CHECK(near.scale == (scale > 30 ? 30 : 20));
        CHECK(ui::zoomed(near, fitted, l, -1, {200, 200}) == ui::MapCamera{});
        CHECK(ui::scale_of({.scale = 40, .middle = {}}, fitted) == scale);
    }
    // Every other galaxy keeps the scale of its save in every window.
    const ui::MapExtent normal{.width = 1518, .height = 1200, .whole_scale = 30};
    CHECK(ui::whole_scale_for(normal, MapLayout::for_width(1280)) == 30);
}

// The generator makes a wide galaxy for the map window of its shape (#1683): both must mean the same window.
TEST_CASE("map camera: a wide galaxy fills the window its shape is made for", "[ui][galaxy][wide]") {
    constexpr std::array<std::int32_t, 4> kCanvas{640, 854, 1148, 1280};
    for (std::size_t k = 0; k < kCanvas.size(); ++k) {
        CAPTURE(kCanvas[k]);
        const MapLayout l = MapLayout::for_width(kCanvas[k]);
        const render::ClipRect a = l.area();
        CHECK(a.x2 - a.x1 + 1 == sim::kShapeColumns[k]);
        CHECK(a.y2 - a.y1 + 1 == sim::kShapeLines);
        const int scale = 17;
        const ui::MapExtent made{
            .width = sim::kShapeColumns[k] * scale / 10, .height = sim::kShapeLines * scale / 10, .whole_scale = 60};
        CHECK((k == 0 || ui::whole_scale_for(made, l) == scale));
    }
}

TEST_CASE("map camera: wheel, drag and arrow keys", "[ui][galaxy][wide]") {
    const ui::MapExtent big{.width = 1518, .height = 1200, .whole_scale = 30};
    const MapLayout l = MapLayout::for_width(854);
    ui::MapCamera c{};
    ui::MapNavigator nav;
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_wheel;
    e.button = ui::MouseButton::middle;
    e.wheel = 1;
    e.pos = {840, 200};  // the right panel
    CHECK_FALSE(nav.handle(e, c, big, l, true));
    e.pos = {300, 200};
    CHECK(nav.handle(e, c, big, l, true));
    CHECK(c.scale == 20);
    const render::Point before = ui::view_corner(c, big, l);

    e = {};
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = {300, 200};
    CHECK_FALSE(nav.handle(e, c, big, l, false));  // a star or an icon is there
    CHECK(nav.handle(e, c, big, l, true));
    CHECK(nav.dragging());
    e.type = ui::InputEvent::Type::mouse_move;
    e.pos = {290, 195};
    CHECK(nav.handle(e, c, big, l, true));
    CHECK(ui::view_corner(c, big, l) == render::Point{before.x + 20, before.y + 10});
    e.type = ui::InputEvent::Type::mouse_up;
    CHECK(nav.handle(e, c, big, l, true));
    CHECK_FALSE(nav.dragging());
    e.type = ui::InputEvent::Type::mouse_move;
    CHECK_FALSE(nav.handle(e, c, big, l, true));

    e = {};
    e.key = ui::Key::up;
    CHECK(nav.handle(e, c, big, l, true));
    CHECK(ui::view_corner(c, big, l).y == before.y + 10 - ui::kMapScrollStep * 2);
    e.key = ui::Key::enter;
    CHECK_FALSE(nav.handle(e, c, big, l, true));
}

TEST_CASE("map popups: the frame moves beside the star, never at 640 columns", "[ui][galaxy][wide]") {
    for (std::int32_t x = 22; x < 528; ++x) {
        REQUIRE(ui::map_frame_shift({640, 480}, {x, 200}) == render::Point{});
    }
    for (const std::int32_t w : {960, 1120, 1280}) {
        for (std::int32_t x = 22; x <= 527 + w - 640; ++x) {
            const std::int32_t left = ui::frame_left(w, ui::map_frame_shift({w, 480}, {x, 200}).x);
            CAPTURE(w, x, left);
            REQUIRE(left >= 0);
            REQUIRE(left <= w - 640);
            // The star lies left of a box at the right end (column 180 on) or right of one at the left end (up to 369).
            const std::int32_t in_frame = x - left;
            REQUIRE((in_frame <= 150 || in_frame >= 370));
        }
    }
}

namespace {

// A galaxy view and a press for the wide map.
sim::GalaxyView wide_view() {
    sim::GalaxyView v;
    v.width = 759;
    v.height = 600;
    v.stars.push_back({.x = 150, .y = 150, .size = 0, .spectral = sim::StarClass::yellow});
    v.stars.push_back({.x = 700, .y = 300, .size = 0, .spectral = sim::StarClass::yellow});
    return v;
}

ui::InputEvent left_press(render::Point at) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_down;
    e.pos = at;
    return e;
}

// Pressed and let go: the buttons act on the release (docs/re/input-fields.md).
void click(ui::ScreenStack& stack, const ui::InputEvent& down) {
    stack.handle(down);
    ui::InputEvent up = down;
    up.type = ui::InputEvent::Type::mouse_up;
    stack.handle(up);
}

}  // namespace

TEST_CASE("galaxy map screen on a wide canvas: stars, buttons, zoom and a resize", "[ui][galaxy][wide]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-wide"));
    ui::Assets assets(files);
    const sim::GalaxyView view = wide_view();
    auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    auto screen = std::make_unique<ui::GalaxyMapScreen>(view, ui::MapViewport::whole_galaxy(15, 1), *art);
    ui::GalaxyMapScreen* map = screen.get();
    ui::MapCamera camera;
    map->set_camera(&camera);
    int turns = 0;
    std::optional<std::size_t> star;
    render::Point star_at{};
    map->set_turn_handler([&] {
        ++turns;
        return ui::Transition::stay();
    });
    map->set_star_handler([&](std::size_t s, render::Point at) {
        star = s;
        star_at = at;
        return ui::Transition::stay();
    });
    ui::ScreenStack stack;
    stack.push(std::move(screen));
    ui::Surface s;
    stack.draw(s);
    const std::vector<std::uint8_t> narrow(s.pixels().pixels().begin(), s.pixels().pixels().end());
    ui::Surface plain;
    ui::draw_galaxy_map(plain, **art, view, ui::MapViewport::whole_galaxy(15, 1));
    CHECK(std::ranges::equal(narrow, plain.pixels().pixels()));  // the camera changes nothing by itself

    stack.set_canvas_width(854);
    stack.draw(s);
    CHECK(s.width() == 854);
    CHECK(s.pixels().at({0, 0}) == 1);
    CHECK(s.pixels().at({853, 19}) == 1);  // the frame's bar reaches the right border
    // The galaxy stays in the middle: 106 columns further right, a whole number of galaxy units, and looks the same.
    for (std::int32_t y = 22; y <= 421; ++y) {
        for (std::int32_t x = 60; x <= 527; ++x) {  // right of the star field's pixels
            REQUIRE(s.pixels().at({x + 106, y}) == narrow[static_cast<std::size_t>(y * 640 + x)]);
        }
    }
    CHECK(s.pixels().at({121 + 106, 121}) == 100 + 12 + 1);
    click(stack, left_press({121 + 106, 121}));
    REQUIRE(star);
    CHECK(*star == 0);
    CHECK(star_at == render::Point{227, 121});
    click(stack, left_press({590, 450}));  // where the button was at 640 columns
    CHECK(turns == 0);
    click(stack, left_press({590 + 214, 450}));
    CHECK(turns == 1);

    click(stack, left_press({270 + 107, 433}));  // ZOOM +
    CHECK(camera.scale == 10);
    CHECK(map->viewport().scale == 10);
    stack.set_canvas_width(640);
    CHECK(map->viewport().scale == 10);    // the window size does not change the zoom
    click(stack, left_press({270, 465}));  // ZOOM -
    CHECK(camera == ui::MapCamera{});
    stack.draw(s);
    CHECK(std::ranges::equal(s.pixels().pixels(), narrow));
}

TEST_CASE("galaxy map screen: opening a fleet from the keyboard brings its star into the zoomed window (#234)",
          "[ui][galaxy][wide]") {
    sim::GalaxyView view = wide_view();
    view.fleets.push_back({.star = 1, .x = 700, .y = 300});
    ui::GalaxyMapScreen map(view, ui::MapViewport::whole_galaxy(15, 1), nullptr);
    ui::MapCamera camera{.scale = 10, .middle = {0, 0}};
    map.set_camera(&camera);
    std::optional<render::Point> at;
    map.set_fleet_handler([&](ui::GalaxyMapScreen&, std::size_t, render::Point anchor) {
        at = anchor;
        return ui::Transition::stay();
    });
    CHECK_FALSE(ui::MapLayout{}.area().x2 >= map.viewport().to_screen(700, 300).x);  // outside before
    (void)map.open_fleet(0);
    REQUIRE(at);
    CHECK(camera.middle == render::Point{700, 300});
    CHECK(*at == map.viewport().to_screen(700, 300));
    CHECK(at->x <= ui::MapLayout{}.area().x2);
    // The whole galaxy needs no camera movement.
    camera = {};
    map.set_camera(&camera);
    (void)map.open_fleet(0);
    CHECK(camera == ui::MapCamera{});
}

TEST_CASE("galaxy map: TURN presses itself once when the empire surrendered", "[ui][map]") {
    ui::GalaxyMapScreen map(wide_view(), ui::MapViewport::whole_galaxy(15, 1), nullptr);
    int turns = 0;
    bool surrendered = false;
    map.set_turn_handler([&] {
        ++turns;
        return ui::Transition::stay();
    });
    map.set_turn_demand([&] { return surrendered; });
    (void)map.tick();
    CHECK(turns == 0);
    surrendered = true;
    (void)map.tick();
    (void)map.tick();
    CHECK(turns == 1);
}

TEST_CASE("the word of a pressed map button is not repeated on a wide canvas", "[ui][map][wide]") {
    // The word has sunk: only the pressed button's rows are cut beside the word there, its neighbours keep theirs.
    const ui::MapLayout l = ui::MapLayout::for_width(960);
    const auto once = [&](std::int32_t y, std::optional<std::size_t> pressed, std::int32_t from, std::int32_t to) {
        const std::vector<std::int32_t> c = l.columns(y, pressed);
        CHECK(c.size() == 960);
        bool all = true;
        for (std::int32_t x = from; x < to; ++x) {
            all = all && std::ranges::count(c, x) == 1;
        }
        return all;
    };
    CHECK(once(455, 0, 18, 79));        // the first button is down: its word stands here
    CHECK_FALSE(once(455, 1, 18, 79));  // the second is down: here the first shows its ribs
    CHECK(once(446, 1, 18, 79));        // and its word here
    CHECK_FALSE(once(446, 0, 18, 79));  // the lamps go on over the whole width
    CHECK(once(455, 1, 92, 154));
    CHECK(l.columns(446) == l.columns(446, std::nullopt));
}

TEST_CASE("a pressed part of the map's frame is widened like the frame", "[ui][map][wide]") {
    // A part over the first button group whose pixels tell their column.
    render::Sprite frame;
    frame.size = {640, 480};
    frame.coding = render::Sprite::Coding::raw;
    render::Sprite part;
    part.size = {239, 52};
    part.coding = render::Sprite::Coding::raw;
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const auto value = static_cast<std::uint8_t>(1 + (x * 7 + y) % 250);
            frame.bytes.push_back(value);
            if (x < 239 && y >= 425 && y < 477) {
                part.bytes.push_back(value);
            }
        }
    }
    for (const std::int32_t width : {854, 1066}) {
        const ui::MapLayout layout = ui::MapLayout::for_width(width);
        const ui::WideFrame wide = ui::make_wide_frame(frame, layout);
        const render::Sprite pressed = ui::make_wide_part(part, layout, {0, 425});
        render::Framebuffer8 on(wide.pixels.size(), 0);
        render::draw_sprite(on, pressed, {0, 0}, nullptr);
        int drawn = 0;
        int wrong = 0;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < width; ++x) {
                if (const std::uint8_t c = on.at({x, y}); c != 0) {
                    ++drawn;
                    wrong += c != wide.pixels.at({x, y}) ? 1 : 0;
                }
            }
        }
        CHECK(drawn > 239 * 52);
        CHECK(wrong == 0);
    }
}

TEST_CASE("wide map: the ornament of the rail goes to the middle whole", "[ui][galaxy][layout]") {
    // Its last two rows hang into the map window (#2420). All else of these rows is transparent.
    render::Sprite frame;
    frame.size = {640, 480};
    frame.coding = render::Sprite::Coding::raw;
    frame.bytes.assign(std::size_t{640} * 480, 0);
    const auto dot = [&](std::int32_t x, std::int32_t y) -> std::uint8_t& {
        return frame.bytes[static_cast<std::size_t>(y * 640 + x)];
    };
    for (std::int32_t x = 247; x < 312; ++x) {
        for (std::int32_t y = 20; y < 24; ++y) {
            dot(x, y) = 9;
        }
    }
    dot(530, 22) = 7;  // the right panel moves by all new columns as before
    dot(530, 24) = 7;
    for (const render::Size canvas : {render::Size{768, 480}, {854, 480}, {1146, 480}, {1280, 720}, {1706, 480}}) {
        const ui::MapLayout layout = ui::MapLayout::for_canvas(canvas);
        const ui::WideFrame wide = ui::make_wide_frame(frame, layout);
        CAPTURE(canvas.w, canvas.h);
        const std::int32_t middle = layout.extra() / 2;
        for (std::int32_t y = 20; y < 24; ++y) {
            for (std::int32_t x = 0; x < 527; ++x) {
                const bool ornament = x >= 247 + middle && x < 312 + middle;
                REQUIRE(wide.pixels.at({x, y}) == (ornament ? 9 : 0));
            }
        }
        CHECK(wide.pixels.at({530 + layout.extra(), 22}) == 7);
        CHECK(wide.pixels.at({530 + layout.extra(), 24}) == 7);
    }
}
