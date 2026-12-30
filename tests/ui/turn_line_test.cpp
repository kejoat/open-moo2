// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The line that says that a turn is being worked out (#2506): where it stands, and that it is letters without a box.
#include "openmoo2/ui/turn_line.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#include "openmoo2/ui/galaxy_map.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint8_t kOld = 250;

// Letters of our own: every sign is an upright stroke of two columns and nine rows.
render::FontSet strokes() {
    render::FontSet fonts;
    for (render::FontFace& face : fonts.faces) {
        face.height = 12;
        face.hspace = 1;
        face.advance.fill(5);
        for (auto& glyph : face.glyphs) {
            for (std::int16_t y = 1; y < 10; ++y) {
                glyph.push_back({1, y, 1});
                glyph.push_back({2, y, 0});
            }
        }
    }
    return fonts;
}

render::Rgba32Image light(render::Size size) {
    render::Rgba32Image picture{.size = size, .bytes = {}};
    picture.bytes.assign(picture.pitch() * static_cast<std::size_t>(size.h), kOld);
    return picture;
}

// The dots that are no longer as they were: inside the place, and outside of it.
struct Changed {
    int inside = 0;
    int outside = 0;
};
Changed changed(const render::Rgba32Image& picture, const render::Rect& place) {
    Changed out;
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        for (std::int32_t x = 0; x < picture.size.w; ++x) {
            const std::size_t at = static_cast<std::size_t>(y) * picture.pitch() + static_cast<std::size_t>(x) * 4;
            if (picture.bytes[at] != kOld) {
                ++(place.contains({x, y}) ? out.inside : out.outside);
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("turn line: under GAME or above ZOOM in every window, inside the map (#2506)", "[ui][turn-line]") {
    const render::FontSet fonts = strokes();
    for (const render::Size size : {render::Size{640, 480}, render::Size{854, 480}, render::Size{1138, 480},
                                    render::Size{1280, 540}, render::Size{2560, 1080}}) {
        for (const bool long_bar : {false, true}) {
            if (long_bar && size.w < 840) {
                continue;
            }
            ui::MapLayout map = ui::MapLayout::for_canvas(size);
            map.long_bar = long_bar;
            const render::ClipRect area = map.area();
            for (const ui::LineSide side : {ui::LineSide::top, ui::LineSide::bottom}) {
                const bool top = side == ui::LineSide::top;
                INFO(size.w << "x" << size.h << (long_bar ? " long bar" : "") << (top ? " top" : " bottom"));
                render::Rgba32Image picture = light(size);
                const render::Rect line =
                    ui::lay_turn_line(picture, fonts, "Calculating", ui::turn_line_on_map(map, side), 1);
                REQUIRE_FALSE(line.empty());
                const render::Rect button = map.place(top ? ui::kGameButton : ui::kZoomInButton);
                CHECK(std::abs((2 * line.x + line.w) - (2 * button.x + button.w)) <= 2);
                CHECK(line.y >= area.y1);
                CHECK(line.y + line.h - 1 <= area.y2);
                const std::int32_t between = top ? line.y - (button.y + button.h) : button.y - (line.y + line.h);
                CHECK(between >= 0);
                CHECK(between <= 16);
            }
        }
    }
}

TEST_CASE("turn line: letters with a dark rim and no box, everything else stays (#2506)", "[ui][turn-line]") {
    const render::FontSet fonts = strokes();
    for (const render::Size size : {render::Size{640, 480}, render::Size{1920, 1080}, render::Size{90, 30}}) {
        for (const std::int32_t factor : {1, 2, 50}) {
            for (const ui::LineSide side : {ui::LineSide::top, ui::LineSide::bottom}) {
                INFO(size.w << " factor " << factor);
                render::Rgba32Image picture = light(size);
                const render::Rect line =
                    ui::lay_turn_line(picture, fonts, "a line of it", ui::turn_line_on(size, side), factor);
                REQUIRE_FALSE(line.empty());
                CHECK(render::intersect(line, {0, 0, size.w, size.h}) == line);
                const Changed dots = changed(picture, line);
                CHECK(dots.outside == 0);
                CHECK(dots.inside > 0);
                CHECK(dots.inside < line.w * line.h * 3 / 4);
            }
        }
    }
    // A picture that is smaller than the letters stays as it is.
    render::Rgba32Image tiny = light({20, 8});
    CHECK(ui::lay_turn_line(tiny, fonts, "a line of it", ui::turn_line_on({20, 8}, ui::LineSide::top), 1).empty());
    CHECK(changed(tiny, {}).outside == 0);
}
