// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The bar of the replay on the map's frame (#1894): its places at every size of the window, and its metal.
#include "openmoo2/ui/replay_bar.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_values.hpp"

using namespace openmoo2;

namespace {

bool inside(const render::Rect& r, const render::Rect& in) {
    return r.x >= in.x && r.y >= in.y && r.x + r.w <= in.x + in.w && r.y + r.h <= in.y + in.h;
}
bool apart(const render::Rect& a, const render::Rect& b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

// A frame picture of 640x480 whose colour tells the column: x % 200 + 1.
render::Sprite column_picture() {
    render::Sprite s;
    s.size = {640, 480};
    s.coding = render::Sprite::Coding::raw;
    for (int i = 0; i < 640 * 480; ++i) {
        s.bytes.push_back(static_cast<std::uint8_t>(i % 640 % 200 + 1));
    }
    return s;
}

}  // namespace

TEST_CASE("replay bar: nothing overlaps and nothing of the map is covered at any size", "[ui][replay]") {
    std::vector<render::Size> sizes{{640, 480},  {854, 480},  {960, 540},  {1138, 480},
                                    {1280, 540}, {1280, 720}, {1720, 720}, {2560, 1080}};
    for (std::int32_t w = 640; w <= 1300; w += 2) {
        sizes.push_back({w, 480 + (w - 640) / 6});
    }
    for (const render::Size size : sizes) {
        INFO(size.w << " x " << size.h);
        const auto map = ui::MapLayout::for_canvas(size);
        const auto p = ui::ReplayBarPlaces::for_map(map);
        REQUIRE(inside(p.bar, {0, 0, size.w, size.h}));
        REQUIRE(inside(p.field, p.bar));
        REQUIRE(inside(p.line, p.field));
        REQUIRE(p.bar.y > map.area().y2);  // the sky stays free
        for (const render::Rect& box : ui::kValueBoxes) {
            REQUIRE(apart(p.bar, map.place(box)));
            REQUIRE(apart(p.turn, map.place(box)));
        }
        REQUIRE(p.turn == map.place(ui::kTurnButton));
        REQUIRE(inside(p.buttons.back(), p.turn));
        for (std::size_t i = 0; i + 1 < p.buttons.size(); ++i) {
            // With the socket around it: 6 columns to each side, 7 rows above, 6 below. The slanted ends stay free.
            const render::Rect& b = p.buttons.at(i);
            const render::Rect socket{b.x - 6, b.y - 7, b.w + 12, b.h + 13};
            REQUIRE(inside(socket, {p.bar.x + 14, p.bar.y, p.bar.w - 14 - 8, p.bar.h}));
            REQUIRE(apart(socket, p.field));
            REQUIRE(b.x + b.w < p.buttons.at(i + 1).x);
        }
        // The row stands under the middle of ZOOM.
        const render::Rect zoom = map.place(ui::kZoomInButton);
        const std::int32_t middle = (p.buttons[0].x + p.buttons[6].x + p.buttons[6].w) / 2;
        REQUIRE(std::abs(middle - (zoom.x + zoom.w / 2)) <= 1);
    }
}

TEST_CASE("replay bar: the metal is that of the map's bar, its ends in their places", "[ui][replay]") {
    const render::Sprite frame = column_picture();
    for (const std::int32_t w : {640, 854, 1138}) {
        const auto map = ui::MapLayout::for_width(w);
        const auto p = ui::ReplayBarPlaces::for_map(map);
        const ui::PixelImage bar = ui::make_replay_bar(frame, map);
        REQUIRE(bar.size == render::Size{p.bar.w, p.bar.h});
        const auto colour = [](std::int32_t column) { return column % 200 + 1; };
        for (const std::int32_t y : {2, 20, 48}) {
            CHECK(bar.at(0, y) == colour(0));
            CHECK(bar.at(10, y) == colour(10));
            CHECK(bar.at(p.bar.w - 1, y) == colour(539));
            CHECK(bar.at(p.bar.w - 20, y) == colour(520));
        }
        // The field has the ends of the date's recess.
        CHECK(bar.at(p.field.x, p.field.y - p.bar.y + 5) == colour(541));
        CHECK(bar.at(p.field.x + p.field.w - 1, p.field.y - p.bar.y + 5) == colour(618));
        // With room beside the field the plate ends there as a button beside ZOOM does.
        if (w > 640) {
            CHECK(bar.at(p.field.x - 1, 40) == colour(233));
            CHECK(bar.at(p.field.x + p.field.w, 40) == colour(308));
        }
    }
    CHECK(ui::make_replay_bar({}, ui::MapLayout{}).empty());
}
