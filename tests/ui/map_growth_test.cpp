// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Everything on the map grows with the seamless zoom (#905): one even curve from today's sizes, no jump, no trembling,
// and clicks that hit what is seen. The trembling is measured over a whole series of pictures. No game data.
#include "openmoo2/ui/map_growth.hpp"

#include <algorithm>
#include <array>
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

// Three stars, large to small, far from each other.
sim::GalaxyView three_stars() {
    sim::GalaxyView v;
    for (std::uint8_t size = 0; size < 3; ++size) {
        v.stars.push_back({.x = static_cast<std::uint16_t>(100 + 300 * size), .y = 100, .size = size});
    }
    return v;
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
    const sim::GalaxyView view = three_stars();
    for (std::size_t star = 0; star < 3; ++star) {
        CHECK(ui::shown_star_side(start, view, star) ==
              ui::shown_star_side(ui::MapViewport::whole_galaxy(whole, 3), view, star));
        CHECK(std::abs(ui::exact_star_side(look(whole, ui::kClosestFineScale), view, star) -
                       ui::kClosestGrowth * ui::star_sprite_width(0, view.stars[star].size)) < 1e-9);
    }
    // Always larger, by the same factor for the same part of the way.
    constexpr int kParts = 60;
    const double factor = std::pow(ui::kClosestFineScale / whole, 1.0 / kParts);
    double before = ui::exact_star_side(start, view, 0);
    const double first = ui::exact_star_side(look(whole, whole * factor), view, 0) / before;
    double scale = whole;
    for (int n = 0; n < kParts; ++n) {
        scale *= factor;
        const double now = ui::exact_star_side(look(whole, scale), view, 0);
        CHECK(now > before);
        CHECK(std::abs(now / before - first) < 1e-6);
        before = now;
    }
}

TEST_CASE("map growth: a click reaches as far as the star is large, and as far as before in the whole galaxy",
          "[ui][galaxy][seamless]") {
    const sim::GalaxyView view = three_stars();
    CHECK(ui::star_reach(ui::MapViewport::whole_galaxy(30, 3), view, 0) == 12);
    CHECK(ui::star_reach(look(30, 30.0), view, 0) == 12);
    CHECK(ui::star_reach(look(30, 5.0), view, 0) > 18);
    CHECK(ui::star_reach(look(30, 5.0), view, 2) > 12);
}

TEST_CASE("map growth: neighbours and their names never come to cover each other (#1005)", "[ui][galaxy][seamless]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-map-limits"));
    ui::Assets assets(files);
    sim::GalaxyView view = three_stars();
    // Closer than any pair of the recorded games (33 galaxy units): one beside the other, one below the other.
    constexpr double kPair = 25.0;
    view.stars.push_back({.x = 100, .y = 600, .size = 0});
    view.stars.push_back({.x = 125, .y = 600, .size = 0});
    view.stars.push_back({.x = 500, .y = 600, .size = 0, .name = "ABABAB", .name_tone = sim::NameTone::plain});
    view.stars.push_back({.x = 505, .y = 625, .size = 1});
    const auto art = ui::load_galaxy_map_art(assets, view);
    REQUIRE(art);
    const std::vector<float> most = ui::star_limits(**art, view);
    REQUIRE(most.size() == view.stars.size());
    CHECK(std::abs(static_cast<double>(most[0]) - ui::kClosestGrowth) < 1e-6);  // alone: no limit
    CHECK(static_cast<double>(most[3]) < ui::kClosestGrowth);
    CHECK(static_cast<double>(most[5]) < ui::kClosestGrowth - 0.2);  // its name needs room
    for (const float m : most) {
        CHECK(m >= 1.0F);
    }
    constexpr double kSeen = 0.8;  // of a star's picture; the rest is its faint tips
    for (const std::uint16_t whole : {std::uint16_t{10}, std::uint16_t{15}, std::uint16_t{30}, std::uint16_t{42}}) {
        // How much of their distance the two stars fill. So close together the original's own pictures overlap in the
        // whole galaxy; on the way it only gets better, and in the closest view they are free.
        const auto filled = [&](double scale) {
            ui::MapViewport v = look(whole, scale);
            v.star_most = &most;
            const double both = kSeen * (ui::exact_star_side(v, view, 3) + ui::exact_star_side(v, view, 4)) / 2.0;
            return both / (kPair * 10.0 / scale);
        };
        const double most_filled = std::max(filled(whole), 1.0);
        for (double scale = ui::kClosestFineScale; scale < whole; scale *= 1.05) {
            INFO("whole " << whole << " scale " << scale << " filled " << filled(scale));
            CHECK(filled(scale) <= most_filled + 1e-9);
        }
        CHECK(filled(ui::kClosestFineScale) <= 1.0);
        // Clicks do not reach the neighbour's middle.
        ui::MapViewport v = look(whole, ui::kClosestFineScale);
        v.star_most = &most;
        CHECK(ui::star_reach(v, view, 3) < kPair * 10.0 / ui::kClosestFineScale);
    }
    // The name below star 5 ends above star 6 in the closest view.
    ui::MapViewport close = look(10, ui::kClosestFineScale);
    close.star_most = &most;
    const double name_end = ui::exact_star_side(close, view, 5) / 2.0 + ui::map_name_height(**art, close);
    CHECK(name_end <= kPair * 10.0 / ui::kClosestFineScale - kSeen * ui::exact_star_side(close, view, 6) / 2.0);
}

TEST_CASE("map depth: nothing in the whole galaxy, veils close up, and the cloud itself keeps its place (#1005)",
          "[ui][galaxy][seamless]") {
    const auto cloud = [](std::int32_t side) {
        auto s = std::make_shared<render::Sprite>();
        s->size = {side, side};
        s->coding = render::Sprite::Coding::raw;
        s->bytes.assign(static_cast<std::size_t>(side) * static_cast<std::size_t>(side), 60);
        return s;
    };
    ui::GalaxyMapArt art;
    art.base_palette = greys();
    art.nebulae[0] = {cloud(120), cloud(80), cloud(60), cloud(40)};
    sim::GalaxyView view;
    view.nebulae.push_back({.x = 60, .y = 60, .kind = 0});
    const auto draw = [&](double scale, bool depth) {
        ui::MapViewport v = look(30, scale);
        v.fine->depth = depth;
        auto s = std::make_unique<ui::Surface>();
        ui::draw_galaxy_map(*s, art, view, v);
        return s;
    };
    const auto differ = [](const ui::Surface& a, const ui::Surface& b) {
        const auto p = a.pixels().pixels();
        const auto q = b.pixels().pixels();
        int n = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            n += p[i] != q[i] ? 1 : 0;
        }
        return n;
    };
    CHECK(differ(*draw(30.0, false), *draw(30.0, true)) == 0);
    const auto off = draw(6.0, false);
    const auto deep = draw(6.0, true);
    CHECK(differ(*off, *deep) > 0);
    // The cloud is what it was, the veil beside it is weaker everywhere, and nothing gets darker.
    const ui::MapViewport v = look(30, 6.0);
    const render::Point corner = v.to_screen(60, 60);
    int beside = 0;
    for (std::int32_t y = 21; y < 420; ++y) {
        for (std::int32_t x = 21; x < 527; ++x) {
            const int a = off->pixels().at({x, y});
            const int b = deep->pixels().at({x, y});
            REQUIRE(b >= a);
            if (a == 60) {
                REQUIRE(b == 60);
            } else if (b != a && (x < corner.x - 2 || y < corner.y - 2 || a == 0)) {
                REQUIRE(b <= 30);
                ++beside;
            }
        }
    }
    CHECK(beside > 50);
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

TEST_CASE("map growth: the last step to the whole galaxy changes no pixel of the pictures", "[ui][galaxy][seamless]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-map-arrival"));
    ui::Assets assets(files);
    sim::GalaxyView view;
    view.width = 1518;
    view.height = 1200;
    // Stars of every size and class, a black hole, nebulae, gates and fleets, at places between two pixels.
    for (std::uint16_t i = 0; i < 24; ++i) {
        view.stars.push_back({.x = static_cast<std::uint16_t>(107 + i % 6 * 211),
                              .y = static_cast<std::uint16_t>(121 + i / 6 * 253),
                              .size = static_cast<std::uint8_t>(i % 3),
                              .spectral = static_cast<sim::StarClass>(i % 7),
                              .name = "AB",
                              .name_tone = sim::NameTone::plain,
                              .gate_first = i % 4 == 0,
                              .gate_second = i % 5 == 0});
    }
    view.nebulae = {{.x = 311, .y = 302, .kind = 1}, {.x = 802, .y = 700, .kind = 4}};
    view.fleets.push_back({.owner = 0, .picture = 2, .spot = sim::FleetSpot::star_primary, .star = 3});
    view.fleets.push_back({.owner = 0, .picture = 1, .spot = sim::FleetSpot::star_ordered, .star = 9});
    view.fleets.push_back({.owner = 1, .picture = 4, .spot = sim::FleetSpot::in_transit, .x = 611, .y = 547});
    const auto loaded = ui::load_galaxy_map_art(assets, view);
    REQUIRE(loaded);
    // The stars and black holes as large as the original's.
    ui::GalaxyMapArt art = **loaded;
    art.base_palette = greys();
    art.frame_palette.reset();
    for (auto& sizes : art.stars) {
        for (std::size_t i = 0; i < sizes.size(); ++i) {
            sizes[i] = std::make_shared<render::Sprite>(star(ui::star_sprite_width(i, 0)));
        }
    }
    constexpr std::array<std::int32_t, 4> kHoles{40, 34, 34, 25};
    for (std::size_t step = 0; step < kHoles.size(); ++step) {
        art.black_holes[step][0] = std::make_shared<render::Sprite>(star(kHoles[step]));
        art.black_hole_frames[step] = 1;
    }
    const std::uint16_t whole = GENERATE(std::uint16_t{20}, std::uint16_t{30}, std::uint16_t{42});
    if (whole == 42) {
        view.nebulae
            .clear();  // between the original's scales the standing map makes them smaller in its own, coarser way
    }
    ui::MapViewport last = ui::MapViewport::whole_galaxy(whole, 3);
    last.x = -31;  // a wide window: empty space beside the galaxy
    last.y = -7;
    ui::MapViewport before = last;
    before.fine = ui::FineLook{
        .scale = static_cast<double>(whole), .corner = {-31.0, -7.0}, .whole_corner = render::Point{-31, -7}};
    ui::Surface a;
    ui::Surface b;
    ui::draw_galaxy_map(a, art, view, last);
    ui::draw_galaxy_map(b, art, view, before);
    const render::ClipRect area = ui::MapLayout{}.area();
    const auto& colours = a.palette();
    int other = 0;
    render::Point first{};
    // Stars at the very border are cut instead of left out.
    for (std::int32_t y = area.y1 + 20; y <= area.y2 - 20; ++y) {
        for (std::int32_t x = area.x1 + 20; x <= area.x2 - 20; ++x) {
            const formats::Vga6& p = colours[a.pixels().at({x, y})];
            const formats::Vga6& q = colours[b.pixels().at({x, y})];
            if (p.r != q.r || p.g != q.g || p.b != q.b) {
                first = other++ == 0 ? render::Point{x, y} : first;
            }
        }
    }
    INFO("whole " << whole << ", first at " << first.x << "," << first.y);
    CHECK(other == 0);
}
