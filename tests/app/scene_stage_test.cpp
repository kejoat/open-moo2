// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The window's picture of a scene in true colours (#904): where the screen stands on it, what shows through its texts
// and boxes, the fade, the pointer, and when it is made again.
#include "../../src/app/src/scene_stage.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <vector>

using namespace openmoo2;

namespace {

constexpr std::uint8_t kDark = 1, kLight = 2, kText = 3, kHalfDark = 4, kHalfLight = 5;

// A screen with a dark and a light hole colour, a text colour, and what a box makes of the holes that halves them.
ui::Surface screen(std::uint8_t hole) {
    ui::Surface s;
    formats::Vga6Palette p{};
    p[kDark] = {0, 0, 0};
    p[kLight] = {60, 60, 60};
    p[kText] = {63, 40, 0};
    p[kHalfDark] = {0, 0, 0};
    p[kHalfLight] = {30, 30, 30};
    s.set_palette(p);
    s.fill(hole);
    s.pixels().fill_rect({100, 100, 10, 10}, kText);
    s.pixels().fill_rect({200, 100, 10, 10}, hole == kDark ? kHalfDark : kHalfLight);
    return s;
}

std::array<int, 3> pixel(const render::Rgba32Image& picture, std::int32_t x, std::int32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * picture.pitch()) + (static_cast<std::size_t>(x) * 4);
    return {picture.bytes[at], picture.bytes[at + 1], picture.bytes[at + 2]};
}

bool about(std::array<int, 3> a, std::array<int, 3> b, int off = 4) {
    return std::abs(a[0] - b[0]) <= off && std::abs(a[1] - b[1]) <= off && std::abs(a[2] - b[2]) <= off;
}

render::ScalingSettings filled() {
    render::ScalingSettings s;
    s.mode = render::AspectMode::wide;
    s.fill = true;
    return s;
}

}  // namespace

TEST_CASE("true scene: it covers the window at every shape, the screen in its middle", "[app][own][scaling]") {
    for (const render::Size window : {render::Size{1920, 1080}, render::Size{1920, 1200}, render::Size{3440, 1440},
                                      render::Size{5120, 1440}, render::Size{640, 480}, render::Size{800, 1100}}) {
        INFO(window.w << "x" << window.h);
        const render::Presentation p = render::compute_presentation(window, filled());
        const app::SceneArea a = app::scene_area(p, window, ui::kScreenSize);
        CHECK(a.place == render::Rect{0, 0, window.w, window.h});
        CHECK(a.frame.area == window);
        // The same place the pointer is mapped to: the middle of the screen's pixel lies in its block.
        for (const render::Point on : {render::Point{0, 0}, render::Point{320, 240}, render::Point{639, 479}}) {
            const render::Point at{static_cast<std::int32_t>(a.frame.left + ((on.x + 0.5) * a.frame.scale)),
                                   static_cast<std::int32_t>(a.frame.top + ((on.y + 0.5) * a.frame.scale))};
            const render::Point logical = render::window_to_logical(p, at);
            const render::Point origin = app::picture_origin(p.logical, ui::kScreenSize);
            CHECK(logical == render::Point{on.x + origin.x, on.y + origin.y});
        }
    }
    CHECK(app::scene_area({}, {1920, 1080}, ui::kScreenSize).place.empty());
    // 8K: painted with fewer pixels, shown over the whole window.
    const render::Size large{7680, 4320};
    const app::SceneArea a = app::scene_area(render::compute_presentation(large, filled()), large, ui::kScreenSize);
    CHECK(a.place == render::Rect{0, 0, large.w, large.h});
    CHECK(std::int64_t{a.frame.area.w} * a.frame.area.h <= app::kMostScenePixels + 10000);
}

TEST_CASE("true scene: texts cover it, a box that darkens lets it through, the rest is the scene", "[app][own]") {
    render::Rgba32Image painted{{1280, 960}, std::vector<std::uint8_t>(std::size_t{1280} * 960 * 4, 200)};
    const ui::TrueScene scene{.picture = &painted, .number = 1, .holes = {kDark, kLight}};
    const ui::SceneFrame frame{{1280, 960}, 0, 0, 2};
    app::SceneStage stage;
    stage.first_drawing(screen(kDark));
    const ui::Surface second = screen(kLight);
    auto shown = stage.compose(scene, frame, second, 10, std::nullopt, {0, 0});
    REQUIRE(shown.picture != nullptr);
    CHECK(shown.fresh);
    CHECK(about(pixel(*shown.picture, 10, 10), {200, 200, 200}, 0));
    CHECK(about(pixel(*shown.picture, 210, 210), {255, 162, 0}, 1));
    CHECK(about(pixel(*shown.picture, 410, 210), {100, 100, 100}));
    CHECK(about(pixel(*shown.picture, 199, 200), {200, 200, 200}, 0));  // sharp edges at a whole scale
    CHECK(about(pixel(*shown.picture, 200, 200), {255, 162, 0}, 1));
    // The same again is not made again; anything else is.
    stage.first_drawing(screen(kDark));
    CHECK_FALSE(stage.compose(scene, frame, second, 10, std::nullopt, {0, 0}).fresh);
    shown = stage.compose(scene, frame, second, 5, std::nullopt, {0, 0});
    CHECK(shown.fresh);
    CHECK(about(pixel(*shown.picture, 10, 10), {100, 100, 100}, 1));
    shown = stage.compose(scene, frame, second, 0, std::nullopt, {0, 0});
    CHECK(pixel(*shown.picture, 210, 210) == std::array<int, 3>{0, 0, 0});
    ui::TrueScene next = scene;
    next.number = 2;
    CHECK(stage.compose(next, frame, second, 0, std::nullopt, {0, 0}).fresh);
    CHECK_FALSE(stage.compose(next, frame, second, 0, std::nullopt, {0, 0}).fresh);
    stage.forget();
    CHECK(stage.compose(next, frame, second, 0, std::nullopt, {0, 0}).fresh);
    // Between whole scales an edge is a mixture of both sides, one pixel wide.
    const ui::SceneFrame between{{1280, 960}, 0.5, 0, 1.5};
    shown = stage.compose(scene, between, second, 10, std::nullopt, {0, 0});
    CHECK(about(pixel(*shown.picture, 149, 155), {200, 200, 200}, 0));
    CHECK(about(pixel(*shown.picture, 150, 155), {227, 181, 100}, 3));
    CHECK(about(pixel(*shown.picture, 151, 155), {255, 162, 0}, 1));
}

TEST_CASE("true scene: another size of the pointer makes the picture anew (#2425)", "[app][own][pointer]") {
    render::Rgba32Image painted{{1280, 960}, std::vector<std::uint8_t>(std::size_t{1280} * 960 * 4, 200)};
    const ui::TrueScene scene{.picture = &painted, .number = 1, .holes = {kDark, kLight}};
    const ui::SceneFrame frame{{1280, 960}, 0, 0, 2};
    formats::PaletteEntry images{};
    images.cursors[0].fill(kText);
    app::SceneStage stage;
    stage.first_drawing(screen(kDark));
    const ui::Surface second = screen(kLight);
    app::WideStage::Pointer pointer{&images, 1, {300, 200}, 1, 100, 0};
    const auto shown = [&] { return stage.compose(scene, frame, second, 10, pointer, {0, 0}); };
    // Two pixels a dot: 48 pixels at 100, 96 at 200, from the same corner.
    CHECK(about(pixel(*shown().picture, 600, 400), {255, 162, 0}, 1));
    CHECK(about(pixel(*shown().picture, 647, 447), {255, 162, 0}, 1));
    CHECK(about(pixel(*shown().picture, 648, 400), {200, 200, 200}, 0));
    CHECK_FALSE(shown().fresh);
    pointer.percent = 200;
    const auto larger = shown();
    CHECK(larger.fresh);
    CHECK(about(pixel(*larger.picture, 600, 400), {255, 162, 0}, 1));
    CHECK(about(pixel(*larger.picture, 695, 495), {255, 162, 0}, 1));
    CHECK(about(pixel(*larger.picture, 696, 400), {200, 200, 200}, 0));
    CHECK(about(pixel(*larger.picture, 599, 400), {200, 200, 200}, 0));
}
