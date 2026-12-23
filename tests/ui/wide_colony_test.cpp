// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The colony screen on a canvas wider than the original's 640 columns (#164): the groups of the panel, its frame, the
// help areas and the continued landscape. Clicks and drawing: colony_panel_test.cpp. Synthetic data only.
#include "openmoo2/ui/wide_colony.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <set>

#include "height_change.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/ui/colony_screen.hpp"
#include "openmoo2/ui/wide_landscape.hpp"

using namespace openmoo2;

namespace {

constexpr std::array<std::int32_t, 6> kWidths{704, 854, 960, 1066, 1120, 1280};

// A made-up 640x480 sprite, access to its pixels and drawing it alone.
render::Sprite screen_sprite() {
    render::Sprite s;
    s.size = {640, 480};
    s.coding = render::Sprite::Coding::raw;
    s.bytes.assign(std::size_t{640} * 480, 0);  // 0 = hole
    return s;
}
std::uint8_t& pixel(render::Sprite& s, std::int32_t x, std::int32_t y) {
    return s.bytes[static_cast<std::size_t>(y * 640 + x)];
}

// Colour n is the grey n / 4.
formats::Vga6Palette greys() {
    formats::Vga6Palette p;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const auto v = static_cast<std::uint8_t>(i / 4);
        p[i] = {v, v, v};
    }
    return p;
}

// Ground below row 200 with hills whose outline and colours repeat every `period` columns.
render::Sprite hills(std::int32_t period, std::int32_t slope) {
    render::Sprite s = screen_sprite();
    for (std::int32_t x = 0; x < 640; ++x) {
        const std::int32_t k = x % period;
        for (std::int32_t y = 200 + std::abs(k - period / 2); y < 480; ++y) {
            const std::int32_t light = 60 + (k * 37 + y * 11) % 64 + slope * x / 24;
            pixel(s, x, y) = static_cast<std::uint8_t>(light);
        }
    }
    return s;
}

render::Framebuffer8 drawn(const render::Sprite& s) {
    render::Framebuffer8 fb(s.size, 0);
    render::draw_sprite(fb, s, {0, 0}, nullptr);
    return fb;
}

}  // namespace

TEST_CASE("wide colony: 640 columns are the original's places, wider ones share the rest", "[ui][colony][wide]") {
    CHECK(ui::ColonyPlaces::for_width(640) == ui::ColonyPlaces{});
    CHECK(ui::ColonyPlaces::for_width(500) == ui::ColonyPlaces{});
    CHECK(ui::ColonyPlaces::for_width(855).width == 854);
    CHECK(ui::ColonyPlaces{}.send_box_x() == 0);
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto p = ui::ColonyPlaces::for_width(w);
        CHECK(p.system > 0);
        CHECK(p.production > 0);
        CHECK(p.colonists > p.production);
        CHECK(p.system + p.production + p.colonists == w - 640);
        CHECK(p.landscape_x() * 2 == w - 640);
        // The button below the colonists stays below them, the box with the colonies on the canvas.
        CHECK(p.transport_x() >= p.colonists_x());
        CHECK(p.send_box_x() >= 0);
        CHECK(p.send_box_x() + 472 <= w);
    }
}

TEST_CASE("wide colony: the frame is continued between the groups, the plates move with the right edge",
          "[ui][colony][wide]") {
    // Every column has a colour of its own in turn, with the holes of the real frame beside the plates.
    render::Sprite frame = screen_sprite();
    const auto colour = [](std::int32_t x) { return static_cast<std::uint8_t>(1 + x % 190); };
    for (std::int32_t y = 15; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            const bool tab = x >= 306 && x < 516 && y >= 159 && y < 191;
            const bool plate = x >= 551 && x < 638 && y >= 423;
            if (y < 159 || tab || plate) {
                pixel(frame, x, y) = colour(x);
            }
        }
    }
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto p = ui::ColonyPlaces::for_width(w);
        for (const ui::PictureBand& band : p.bands()) {
            CHECK(ui::inserted_columns(band.inserts).size() == static_cast<std::size_t>(w));
        }
        const render::Sprite wide = ui::make_wide_colony_frame(frame, p);
        REQUIRE(wide.size == render::Size{w, 480});
        const render::Framebuffer8 fb = drawn(wide);
        for (const std::int32_t y : {20, 40, 59, 70, 89, 100, 119, 130, 155}) {
            CAPTURE(y);
            CHECK(std::ranges::count(fb.row(y), std::uint8_t{0}) == 0);
            for (const std::int32_t x : {0, 30, 37}) {
                CHECK(fb.at({x, y}) == colour(x));
            }
            // The lines between the groups stay where the groups begin and end.
            for (const std::int32_t x : {118, 124}) {
                CHECK(fb.at({x + p.system, y}) == colour(x));
            }
            for (const std::int32_t x : {305, 308}) {
                CHECK(fb.at({x + p.colonists_x(), y}) == colour(x));
            }
            for (const std::int32_t x : {512, 520, 600, 639}) {
                CHECK(fb.at({x + p.right_x(), y}) == colour(x));
            }
        }
        for (std::int32_t x = 0; x < 640; ++x) {
            REQUIRE((x < 306 || x >= 516 || fb.at({x + p.transport_x(), 170}) == colour(x)));
            REQUIRE((x < 551 || x >= 638 || fb.at({x + p.right_x(), 440}) == colour(x)));
        }
        CHECK(std::ranges::count(fb.row(170), std::uint8_t{0}) == w - 210);
        CHECK(std::ranges::count(fb.row(300), std::uint8_t{0}) == w);
        CHECK(std::ranges::count(fb.row(440), std::uint8_t{0}) == w - 87);
    }
}

TEST_CASE("wide colony: the help areas lie over the parts they explain", "[ui][colony][wide]") {
    const auto record = [](const ui::ScreenHelp& help, render::Point at) { return help.record_at(at); };
    const ui::ScreenHelp old = ui::ColonyPlaces{}.help();
    CHECK(old.areas.size() == ui::help::colony().areas.size());
    for (const std::int32_t w : kWidths) {
        CAPTURE(w);
        const auto p = ui::ColonyPlaces::for_width(w);
        const ui::ScreenHelp help = p.help();
        struct Part {
            render::Point at;
            std::int32_t moves, grows;
        };
        for (const Part& part :
             {Part{{60, 80}, 0, p.system}, Part{{60, 8}, 0, p.system}, Part{{200, 40}, p.production_x(), p.production},
              Part{{200, 75}, p.production_x(), p.production}, Part{{200, 105}, p.production_x(), p.production},
              Part{{200, 135}, p.production_x(), p.production}, Part{{400, 40}, p.colonists_x(), p.colonists},
              Part{{400, 100}, p.colonists_x(), p.colonists}, Part{{600, 8}, p.right_x(), 0},
              Part{{580, 60}, p.right_x(), 0}, Part{{550, 133}, p.right_x(), 0}, Part{{610, 133}, p.right_x(), 0},
              Part{{590, 437}, p.right_x(), 0}, Part{{590, 468}, p.right_x(), 0}, Part{{50, 460}, 0, 0}}) {
            CAPTURE(part.at.x, part.at.y);
            const auto wanted = record(old, part.at);
            REQUIRE(wanted);
            CHECK(record(help, {part.at.x + part.moves, part.at.y}) == wanted);
            CHECK(record(help, {part.at.x + part.moves + part.grows, part.at.y}) == wanted);
        }
        CHECK(record(help, {w / 2, 8}) == record(old, {320, 8}));  // the colony's name
        CHECK_FALSE(record(help, {w / 2, 300}));
    }
}

TEST_CASE("wide landscape: a pattern that repeats goes on without a seam", "[ui][colony][wide]") {
    const render::Sprite picture = hills(40, 0);
    const formats::Vga6Palette palette = greys();
    const ui::LandscapeJoin join = ui::join_landscape(picture, palette);
    CHECK(join.step % 40 == 0);
    CHECK(join.step >= ui::kLandscapeStepMin);
    const render::Sprite wide = ui::continue_landscape(picture, palette);
    REQUIRE(wide.size == render::Size{640 + 2 * ui::kLandscapeRoom, 480});
    const render::Framebuffer8 original = drawn(picture);
    const render::Framebuffer8 fb = drawn(wide);
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < wide.size.w; ++x) {
            REQUIRE(fb.at({x, y}) == original.at({x % 40, y}));
        }
    }
}

TEST_CASE("wide landscape: the picture keeps its pixels between the cuts and gets no new colours",
          "[ui][colony][wide]") {
    const render::Sprite picture = hills(97, 1);  // no step repeats it, and it is lighter at the right
    const formats::Vga6Palette palette = greys();
    const ui::LandscapeJoin join = ui::join_landscape(picture, palette);
    REQUIRE(join.step >= ui::kLandscapeStepMin);
    REQUIRE(join.step <= ui::kLandscapeStepMax);
    const render::Framebuffer8 original = drawn(picture);
    const render::Framebuffer8 fb = drawn(ui::continue_landscape(picture, palette));
    const auto pixels = original.pixels();
    const std::set<std::uint8_t> colours(pixels.begin(), pixels.end());
    std::int64_t straight = 0;
    std::int64_t joined = 0;
    for (std::int32_t y = 0; y < 480; ++y) {
        const std::int32_t cut = join.cut[static_cast<std::size_t>(y)];
        REQUIRE(cut > join.step);
        REQUIRE(cut < 640);
        for (std::int32_t x = cut - join.step; x < cut; ++x) {
            REQUIRE(fb.at({x + ui::kLandscapeRoom, y}) == original.at({x, y}));
        }
        for (const std::uint8_t c : fb.row(y)) {
            REQUIRE(colours.contains(c));
        }
        // The copy starts in the shade of the ground at the cut: the mean of 40 columns on both sides.
        for (std::int32_t k = 0; y >= 300 && k < 40; ++k) {
            straight += original.at({cut - join.step + k, y}) - original.at({cut - 1 - k, y});
            joined += fb.at({ui::kLandscapeRoom + cut + k, y}) - original.at({cut - 1 - k, y});
        }
    }
    CHECK(std::abs(straight) > 3 * std::abs(joined));
}

TEST_CASE("wide landscape: a bright hill is less bright in the copies", "[ui][colony][wide]") {
    render::Sprite picture = hills(97, 0);
    const auto at_hill = [](std::int32_t x, std::int32_t y) { return x >= 120 && x < 200 && y >= 270 && y < 310; };
    for (std::int32_t y = 270; y < 310; ++y) {
        for (std::int32_t x = 120; x < 200; ++x) {
            pixel(picture, x, y) = static_cast<std::uint8_t>(pixel(picture, x, y) + 120);
        }
    }
    const formats::Vga6Palette palette = greys();
    const ui::LandscapeJoin join = ui::join_landscape(picture, palette);
    const render::Framebuffer8 original = drawn(picture);
    const render::Framebuffer8 fb = drawn(ui::continue_landscape(picture, palette));
    std::int64_t hill = 0;
    std::int64_t ground = 0;
    std::int64_t hill_copy = 0;
    std::int64_t pixels = 0;
    for (std::int32_t y = 280; y < 300; ++y) {
        const std::int32_t cut = join.cut[static_cast<std::size_t>(y)];
        for (std::int32_t x = 140; x < 180; ++x) {
            REQUIRE(at_hill(x, y));
            if (x + join.step < cut + 48) {
                continue;  // the change begins at the cut
            }
            ++pixels;
            hill += original.at({x, y});
            ground += original.at({x + 194, y});  // the same place of the pattern
            hill_copy += fb.at({ui::kLandscapeRoom + x + join.step, y});
            REQUIRE(fb.at({ui::kLandscapeRoom + x, y}) == original.at({x, y}));
        }
    }
    REQUIRE(pixels > 100);
    CHECK(hill - ground > 100 * pixels);
    CHECK(hill_copy - ground < 60 * pixels);
    CHECK(hill_copy > ground);  // still a hill
}

TEST_CASE("wide colony: roads and buildings that the picture's edge cuts off get their other end",
          "[ui][colony][wide]") {
    ui::ColonyLayout layout;
    layout.roads = {20, 5, 36};
    const auto ends = ui::colony_edge_roads(layout);
    REQUIRE(ends.size() == 2);
    CHECK(ends[0].entry == 4);
    CHECK_FALSE(ends[0].right);
    CHECK(ends[0].x < 0);
    CHECK(ends[1].entry == 30);
    CHECK(ends[1].right);
    CHECK(ends[1].x > 0);
    const auto cells = ui::colony_edge_cells();
    CHECK((cells[0].a == 0 && cells[0].b == 5 && cells[0].x < 0));
    CHECK((cells[1].a == 5 && cells[1].b == 0 && cells[1].x > 0));
}

TEST_CASE("tall colony: places and help areas follow the one cut in the sky", "[ui][colony][tall]") {
    for (const std::int32_t w : {640, 854, 1280}) {
        const auto low = ui::ColonyPlaces::for_width(w);
        CHECK(ui::ColonyPlaces::for_canvas({w, 400}) == low);
        const auto before = low.help();
        for (const std::int32_t rows : test::kMoreRows) {
            CAPTURE(w, rows);
            const auto p = ui::ColonyPlaces::for_canvas({w, 480 + rows});
            CHECK(p.rows == rows);
            CHECK(p.landscape() == render::Point{low.landscape_x(), rows});
            const auto help = p.help();
            REQUIRE(help.areas.size() == before.areas.size());
            for (std::size_t k = 0; k < help.areas.size(); ++k) {
                const ui::HelpArea& a = before.areas[k];
                const ui::HelpArea& b = help.areas[k];
                const std::int32_t by = a.y1 > 200 ? rows : 0;
                CHECK(std::array{b.x1, b.x2} == std::array{a.x1, a.x2});
                CHECK(b.y1 == a.y1 + by);
                CHECK(b.y2 == a.y2 + by);
            }
        }
    }
}

TEST_CASE("tall landscape: a hole stays a hole, a plain sky goes on in its colour", "[ui][colony][tall]") {
    CHECK(ui::continue_sky(hills(640, 0), greys(), false) == nullptr);
    CHECK(ui::continue_sky(hills(640, 0), greys(), true) == nullptr);
    render::Sprite plain = hills(640, 0);
    for (std::uint8_t& v : plain.bytes) {
        v = v == 0 ? std::uint8_t{7} : v;
    }
    for (const bool wide : {false, true}) {
        const auto sky = ui::continue_sky(plain, greys(), wide);
        REQUIRE(sky);
        CHECK(sky->size == render::Size{wide ? 640 + 2 * ui::kLandscapeRoom : 640, ui::kSkyRoom});
        CHECK(std::ranges::count(sky->bytes, 7) == static_cast<std::ptrdiff_t>(sky->bytes.size()));
    }
}

TEST_CASE("tall landscape: rays of light in a painted sky go on in their own direction", "[ui][colony][tall]") {
    // Rays that lean more to the right: 1/16 of a column for each row at the left edge, 4/16 at the right one.
    const auto root = [](std::int32_t x, std::int32_t y) { return (x * 10240 + 640 * y) / (10240 - 3 * y); };
    const auto light = [](std::int32_t ray) { return static_cast<std::uint8_t>(40 + (ray / 9 * 53) % 160); };
    render::Sprite picture = screen_sprite();
    for (std::int32_t y = 0; y < 480; ++y) {
        for (std::int32_t x = 0; x < 640; ++x) {
            pixel(picture, x, y) = light(root(x, y));
        }
    }
    const auto sky = ui::continue_sky(picture, greys(), false);
    REQUIRE(sky);
    REQUIRE(sky->size == render::Size{640, ui::kSkyRoom});
    // Above the picture's first row the same rays are found where the straight lines lead.
    int right = 0;
    int all = 0;
    for (const std::int32_t up : {1, 30, 90, 200}) {
        for (std::int32_t x = 80; x < 640; ++x) {
            const std::uint8_t v = sky->bytes[static_cast<std::size_t>((ui::kSkyRoom - up) * 640 + x)];
            right += v == light(root(x, -up)) ? 1 : 0;
            ++all;
        }
    }
    CHECK(right * 100 / all >= 60);
}
