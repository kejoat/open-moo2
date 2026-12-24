// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The painted rooms carried on beside the painting (ui/scene_sides.hpp), on a made-up painting.
#include "openmoo2/ui/scene_sides.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>

using namespace openmoo2;

namespace {

constexpr std::array kScenes{ui::PaintedScene::council, ui::PaintedScene::audience, ui::PaintedScene::news,
                             ui::PaintedScene::invaders_cave, ui::PaintedScene::invaders_room};

// Slanting stripes over a slow change of light.
render::Framebuffer8 made_up_painting() {
    render::Framebuffer8 p({640, 480});
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            p.put({x, y}, static_cast<std::uint8_t>(40 + (x + 2 * y) / 12 % 16 * 8 + x / 16));
        }
    }
    return p;
}

// The canvas of a wide window: the painting in the middle, white beside it.
render::Rgba32Image white_stage(std::int32_t columns) {
    render::Rgba32Image s;
    s.size = {640 + 2 * columns, 480};
    s.bytes.assign(static_cast<std::size_t>(s.size.w) * static_cast<std::size_t>(s.size.h) * 4, 255);
    return s;
}

}  // namespace

TEST_CASE("scene sides: the same picture every time", "[ui][wide][scenesides]") {
    const render::Framebuffer8 painting = made_up_painting();
    const formats::Palette palette = formats::greyscale_palette();
    for (const ui::PaintedScene scene : kScenes) {
        INFO("scene " << static_cast<int>(scene));
        const ui::SceneSides a = ui::make_scene_sides(scene, painting, palette, 64);
        const ui::SceneSides b = ui::make_scene_sides(scene, painting, palette, 64);
        REQUIRE(a.columns == 64);
        REQUIRE(a.left.size() == 64U * 480U);
        REQUIRE(a.right.size() == 64U * 480U);
        const auto same = [](const ui::SidePixel& p, const ui::SidePixel& q) {
            return p.at == q.at && p.second == q.second && p.share == q.share && p.light == q.light;
        };
        CHECK(std::equal(a.left.begin(), a.left.end(), b.left.begin(), same));
        CHECK(std::equal(a.right.begin(), a.right.end(), b.right.begin(), same));
        // Every colour comes from inside the painting.
        CHECK(std::all_of(a.left.begin(), a.left.end(), [](const ui::SidePixel& p) {
            return p.at[0] >= 0 && p.at[0] <= 639 * 32 && p.at[1] >= 0 && p.at[1] <= 479 * 32;
        }));
    }
}

TEST_CASE("scene sides: drawn only beside the painting, and they follow a fade", "[ui][wide][scenesides]") {
    const render::Framebuffer8 painting = made_up_painting();
    const formats::Palette palette = formats::greyscale_palette();
    for (const ui::PaintedScene scene : kScenes) {
        INFO("scene " << static_cast<int>(scene));
        const ui::SceneSides sides = ui::make_scene_sides(scene, painting, palette, 40);
        render::Rgba32Image stage = white_stage(40);
        ui::draw_scene_sides(stage, {40, 0, 640, 480}, painting, formats::Palette{}, sides);  // faded out
        bool inside_white = true, outside_black = true;
        for (std::int32_t y = 0; y < 480; ++y) {
            for (std::int32_t x = 0; x < stage.size.w; ++x) {
                const std::size_t at = static_cast<std::size_t>(y) * stage.pitch() + static_cast<std::size_t>(x) * 4;
                if (x >= 40 && x < 680) {
                    inside_white = inside_white && stage.bytes[at] == 255;
                } else {
                    outside_black = outside_black && stage.bytes[at] == 0;
                }
            }
        }
        CHECK(inside_white);
        CHECK(outside_black);
    }
}

TEST_CASE("scene sides: nothing for a picture of another size", "[ui][wide][scenesides]") {
    const formats::Palette palette = formats::greyscale_palette();
    const ui::SceneSides none =
        ui::make_scene_sides(ui::PaintedScene::council, render::Framebuffer8({320, 200}), palette, 40);
    CHECK(none.columns == 0);
    CHECK(none.left.empty());
    CHECK(ui::make_scene_sides(ui::PaintedScene::council, made_up_painting(), palette, 0).left.empty());
    render::Rgba32Image stage = white_stage(40);
    ui::draw_scene_sides(stage, {40, 0, 640, 480}, made_up_painting(), palette, none);
    CHECK(std::all_of(stage.bytes.begin(), stage.bytes.end(), [](std::uint8_t b) { return b == 255; }));
}
