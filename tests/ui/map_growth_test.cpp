// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Everything on the map grows with the seamless zoom (#905): one even curve from today's sizes, no jump, no trembling,
// and clicks that hit what is seen. The trembling is measured over a whole series of pictures. No game data.
#include "openmoo2/ui/map_growth.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <memory>
#include <vector>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"

using namespace openmoo2;

namespace {

// The seamless view of a galaxy whose whole scale is `whole`, at `scale`.
ui::MapViewport look(std::uint16_t whole, double scale) {
    ui::MapViewport v = ui::MapViewport::whole_galaxy(whole, 3);
    v.scale = ui::picture_scale(scale, whole);
    v.fine = ui::FineLook{.scale = scale, .corner = {0.0, 0.0}};
    return v;
}

// A palette of greys: entry i is i / 4, so a colour tells how much of a picture covers its pixel.
formats::Vga6Palette greys() {
    formats::Vga6Palette p{};
    for (std::size_t i = 0; i < 64; ++i) {
        const auto v = static_cast<std::uint8_t>(i);
        p[i] = {v, v, v};
    }
    return p;
}

// Middle, amount and width of what a picture shows on black.
struct Seen {
    double x = 0.0;
    double y = 0.0;
    double light = 0.0;
};
Seen seen(const render::Framebuffer8& fb) {
    Seen out;
    for (std::int32_t y = 0; y < fb.height(); ++y) {
        for (std::int32_t x = 0; x < fb.width(); ++x) {
            const double v = fb.at({x, y});
            out.light += v;
            out.x += v * (x + 0.5);
            out.y += v * (y + 0.5);
        }
    }
    out.x /= out.light;
    out.y /= out.light;
    return out;
}

// A round star, bright in the middle.
render::Sprite star(std::int32_t side) {
    render::Sprite s;
    s.size = {side, side};
    s.coding = render::Sprite::Coding::raw;
    const double middle = (side - 1) / 2.0;
    for (std::int32_t y = 0; y < side; ++y) {
        for (std::int32_t x = 0; x < side; ++x) {
            const double far = std::hypot(x - middle, y - middle) / (middle + 0.5);
            s.bytes.push_back(far < 1.0 ? static_cast<std::uint8_t>(std::lround(8 + 55 * (1.0 - far)))
                                        : std::uint8_t{0});
        }
    }
    return s;
}

}  // namespace

TEST_CASE("map growth: from the original's size to the same size in every galaxy, on an even curve",
          "[ui][galaxy][seamless]") {
    const std::uint16_t whole =
        GENERATE(std::uint16_t{10}, std::uint16_t{15}, std::uint16_t{20}, std::uint16_t{30}, std::uint16_t{42});
    CAPTURE(whole);
    CHECK(ui::map_growth(ui::MapViewport::whole_galaxy(whole, 3)) == 0.0);  // without the seamless zoom
    const ui::MapViewport start = look(whole, whole);
    CHECK(ui::map_growth(start) == 0.0);
    CHECK(std::abs(ui::map_growth(look(whole, ui::kClosestFineScale)) - 1.0) < 1e-9);
    for (const std::uint8_t size : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}}) {
        CHECK(ui::shown_star_side(start, size) == ui::shown_star_side(ui::MapViewport::whole_galaxy(whole, 3), size));
        CHECK(std::abs(ui::exact_star_side(look(whole, ui::kClosestFineScale), size) -
                       ui::kClosestGrowth * ui::star_sprite_width(0, size)) < 1e-9);
    }
    // Always larger, by nearly the same factor for the same part of the way, and never faster than the distances: stars
    // that lie apart in the whole galaxy stay apart.
    constexpr int kParts = 60;
    const double factor = std::pow(ui::kClosestFineScale / whole, 1.0 / kParts);
    double before = ui::exact_star_side(start, 0);
    const double first = ui::exact_star_side(look(whole, whole * factor), 0) / before;
    double scale = whole;
    for (int n = 0; n < kParts; ++n) {
        scale *= factor;
        const double now = ui::exact_star_side(look(whole, scale), 0);
        CHECK(now > before);
        CHECK(std::abs(now / before - first) < 1e-6);
        CHECK(now / before <= 1.0 / factor + 1e-9);
        before = now;
    }
}

TEST_CASE("map growth: a click reaches as far as the star is large, and as far as before in the whole galaxy",
          "[ui][galaxy][seamless]") {
    CHECK(ui::star_reach(ui::MapViewport::whole_galaxy(30, 3), 0) == 12);
    CHECK(ui::star_reach(look(30, 30.0), 0) == 12);
    CHECK(ui::star_reach(look(30, 5.0), 0) > 18);
    CHECK(ui::star_reach(look(30, 5.0), 2) > 12);
}

TEST_CASE("map growth: a star neither trembles nor pulses over a whole zoom", "[render][seamless]") {
    render::SmoothPainter painter;
    painter.use(greys());
    const render::Sprite small = star(23);
    const render::Sprite large = star(33);
    const render::ClipRect clip{0, 0, 199, 199};
    double light = 0.0;
    double last_x = 0.0;
    constexpr int kPictures = 240;
    for (int n = 0; n <= kPictures; ++n) {
        const double part = static_cast<double>(n) / kPictures;
        const double side = 23.0 + part * 36.0;
        const double x = 60.0 + 47.3 * part;  // an even movement by parts of a pixel
        const double y = 90.0 + 11.9 * part;
        render::Framebuffer8 fb({200, 200}, 0);
        painter.picture(fb, clip, small, &large, ui::detail_share(part), {x - side / 2, y - side / 2, side, side});
        const Seen now = seen(fb);
        INFO("picture " << n << " side " << side);
        CHECK(std::abs(now.x - x) < 0.12);
        CHECK(std::abs(now.y - y) < 0.12);
        if (n > 0) {
            CHECK(now.x > last_x - 0.05);      // never back
            CHECK(now.light > light * 0.997);  // never smaller
            CHECK(now.light < light * 1.03);   // never by a jump
        }
        light = now.light;
        last_x = now.x;
    }
}

TEST_CASE("smooth pictures: at their own size and on whole pixels they are the picture itself", "[render][seamless]") {
    render::SmoothPainter painter;
    painter.use(greys());
    const render::Sprite s = star(21);
    const render::ClipRect clip{0, 0, 59, 59};
    render::Framebuffer8 plain({60, 60}, 5);
    render::draw_sprite(plain, s, {12, 17}, &clip);
    render::Framebuffer8 smooth({60, 60}, 5);
    painter.picture(smooth, clip, s, nullptr, 0.0, {12.0, 17.0, 21.0, 21.0});
    CHECK(std::ranges::equal(plain.pixels(), smooth.pixels()));
    // Nothing outside the clip rectangle.
    const render::ClipRect part{15, 20, 24, 27};
    render::Framebuffer8 cut({60, 60}, 5);
    painter.picture(cut, part, s, nullptr, 0.0, {10.3, 14.2, 40.0, 40.0});
    painter.line(cut, part, {.x1 = 2.0, .y1 = 3.0, .x2 = 57.0, .y2 = 50.0, .width = 2.5}, {9, 9, 9, 9, 9, 9, 9, 9}, 0);
    for (std::int32_t y = 0; y < 60; ++y) {
        for (std::int32_t x = 0; x < 60; ++x) {
            if (x < part.x1 || x > part.x2 || y < part.y1 || y > part.y2) {
                REQUIRE(cut.at({x, y}) == 5);
            }
        }
    }
}

TEST_CASE("map growth: a nebula grows with every step of the zoom, also where the original changes its picture",
          "[ui][galaxy][seamless]") {
    // Four pictures that are not in the ratio of their scales, as the original's.
    const auto cloud = [](std::int32_t side) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {side, side};
        s->coding = render::Sprite::Coding::raw;
        s->bytes.assign(static_cast<std::size_t>(side) * static_cast<std::size_t>(side), 60);
        return s;
    };
    ui::GalaxyMapArt art;
    art.base_palette = greys();
    art.nebulae[0] = {cloud(185), cloud(138), cloud(87), cloud(61)};
    sim::GalaxyView view;
    view.nebulae.push_back({.x = 20, .y = 20, .kind = 0});
    const std::uint16_t whole = GENERATE(std::uint16_t{15}, std::uint16_t{30}, std::uint16_t{42});
    double before = 0.0;
    double scale = whole;
    for (int n = 0; scale > 5.5; ++n, scale *= 0.98) {
        ui::Surface s;
        ui::draw_galaxy_map(s, art, view, look(whole, scale));
        double width = 0.0;  // the lit part of one row through the cloud, border pixels by their light
        for (std::int32_t x = 21; x < 527; ++x) {
            width += s.pixels().at({x, 60}) / 60.0;
        }
        INFO("scale " << scale << " width " << width << " before " << before);
        if (n > 0) {
            CHECK(width > before);
            CHECK(width < before * 1.03 + 0.2);
        }
        before = width;
    }
}
