// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The seamless zoom of the galaxy map (#600): the point under the pointer, even movement, limits, calm pictures, what a
// click hits on the way, and that without the setting and in Classic everything is as before. No game data.
#include "openmoo2/ui/map_glide.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/screen_stack.hpp"

using namespace openmoo2;

namespace {

// A huge galaxy with stars all over it, one of them exactly in the middle of nowhere special.
sim::GalaxyView galaxy() {
    sim::GalaxyView v;
    v.width = 1518;
    v.height = 1200;
    for (std::int32_t i = 0; i < 70; ++i) {
        v.stars.push_back({.x = static_cast<std::uint16_t>(20 + i * 389 % 1470),
                           .y = static_cast<std::uint16_t>(20 + i * 211 % 1150),
                           .size = static_cast<std::uint8_t>(i % 3),
                           .spectral = static_cast<sim::StarClass>(i % 6)});
    }
    v.nebulae.push_back({.x = 300, .y = 300, .kind = 1});
    v.fleets.push_back({.owner = 0, .star = 3, .members = {4}});
    return v;
}

ui::InputEvent wheel(render::Point at, std::int32_t rows, std::int32_t part = 0) {
    ui::InputEvent e;
    e.type = ui::InputEvent::Type::mouse_wheel;
    e.button = ui::MouseButton::middle;
    e.pos = at;
    e.wheel = rows;
    e.wheel_part = part;
    return e;
}

ui::InputEvent mouse(ui::InputEvent::Type type, render::Point at) {
    ui::InputEvent e;
    e.type = type;
    e.pos = at;
    return e;
}

ui::InputEvent letter(char c) {
    ui::InputEvent e;
    e.key = ui::Key::character;
    e.character = c;
    return e;
}

// The map with the setting, on a canvas of its own.
struct Map {
    bool on = true;
    ui::MapCamera camera{};
    std::unique_ptr<ui::GalaxyMapScreen> screen;

    explicit Map(render::Size canvas = {960, 540}, sim::GalaxyView view = galaxy(), std::uint16_t scale = 30,
                 std::int16_t cap = 3, std::shared_ptr<const ui::GalaxyMapArt> art = nullptr)
        : screen(std::make_unique<ui::GalaxyMapScreen>(std::move(view), ui::MapViewport::whole_galaxy(scale, cap),
                                                       std::move(art))) {
        screen->set_seamless(&on);
        screen->set_camera(&camera);
        screen->set_canvas(canvas);
    }
    [[nodiscard]] render::Point star(std::size_t i) const {
        const sim::StarSight& s = screen->view().stars[i];
        return screen->viewport().to_screen(s.x, s.y);
    }
    [[nodiscard]] double scale() const {
        const ui::MapViewport& v = screen->viewport();
        return v.fine ? v.fine->scale : static_cast<double>(v.scale);
    }
    // Ticks until the map stands; how many.
    int settle() {
        int n = 0;
        while (screen->gliding()) {
            (void)screen->tick();
            REQUIRE(++n < 200);
        }
        return n;
    }
};

// Calm pictures for one test.
struct Calm {
    Calm() {
        AccessSettings a;
        a.calm = true;
        ui::set_access_look(a);
    }
    ~Calm() { ui::set_access_look({}); }
    Calm(const Calm&) = delete;
    Calm& operator=(const Calm&) = delete;
};

}  // namespace

TEST_CASE("seamless zoom: a star under the pointer stays there over the whole glide", "[ui][galaxy][seamless]") {
    const render::Size canvas = GENERATE(render::Size{640, 480}, render::Size{960, 540}, render::Size{1280, 540});
    const std::size_t star = GENERATE(std::size_t{0}, std::size_t{17}, std::size_t{42});
    Map m(canvas);
    const render::Point at = m.star(star);
    double last = m.scale();
    for (const std::int32_t rows : {3, 5, -3, -5}) {
        REQUIRE(m.screen->navigate(wheel(at, rows)));
        CHECK(m.star(star) == at);  // nothing jumps at the notch itself
        while (m.screen->gliding()) {
            (void)m.screen->tick();
            const render::Point now = m.star(star);
            INFO("scale " << m.scale() << ", star at " << now.x << "," << now.y << " pointer " << at.x << "," << at.y);
            CHECK(now == at);
            CHECK((rows > 0 ? m.scale() <= last : m.scale() >= last));
            last = m.scale();
        }
    }
    CHECK(m.camera == ui::MapCamera{});  // all the way out is the whole galaxy, as without the setting
    CHECK_FALSE(m.screen->viewport().fine);
}

TEST_CASE("seamless zoom: neighbours keep order and distance to a pixel, and nothing jumps", "[ui][galaxy][seamless]") {
    Map m;
    const render::Point at{500, 200};
    const std::size_t count = m.screen->view().stars.size();
    std::vector<render::Point> before;
    for (std::size_t i = 0; i < count; ++i) {
        before.push_back(m.star(i));
    }
    REQUIRE(m.screen->navigate(wheel(at, 4)));
    while (m.screen->gliding()) {
        (void)m.screen->tick();
        for (std::size_t i = 0; i < count; ++i) {
            const render::Point a = m.star(i);
            const sim::StarSight& sa = m.screen->view().stars[i];
            // Every star moves away from the pointer, never back.
            CHECK(std::abs(a.x - at.x) + 1 >= std::abs(before[i].x - at.x));
            CHECK(std::abs(a.y - at.y) + 1 >= std::abs(before[i].y - at.y));
            before[i] = a;
            const std::size_t k = (i + 1) % count;
            const sim::StarSight& sb = m.screen->view().stars[k];
            const render::Point b = m.star(k);
            const double exact_x = (sb.x - sa.x) * 10.0 / m.scale();
            const double exact_y = (sb.y - sa.y) * 10.0 / m.scale();
            CHECK(std::abs((b.x - a.x) - exact_x) < 1.001);
            CHECK(std::abs((b.y - a.y) - exact_y) < 1.001);
        }
    }
}

TEST_CASE("seamless zoom: a notch takes about a fifth of a second, more notches add up", "[ui][galaxy][seamless]") {
    Map one;
    REQUIRE(one.screen->navigate(wheel({500, 200}, 1)));
    const int ticks = one.settle();
    CHECK(ticks >= 9);
    CHECK(ticks <= 15);  // 60 a second
    CHECK(std::abs(one.scale() - 24.0) < 1e-6);

    Map many;
    double fastest = 0.0;
    double last = many.scale();
    for (int n = 0; n < 4; ++n) {
        REQUIRE(many.screen->navigate(wheel({500, 200}, 1)));
        for (int t = 0; t < 3; ++t) {
            (void)many.screen->tick();
            fastest = std::max(fastest, last / many.scale());
            last = many.scale();
        }
    }
    CHECK(many.settle() <= 18);
    CHECK(std::abs(many.scale() - 30.0 / std::pow(1.25, 4)) < 1e-6);
    CHECK(fastest < 1.15);  // no single step of the picture is a leap
}

TEST_CASE("seamless zoom: small steps of a touch pad act directly", "[ui][galaxy][seamless]") {
    Map m;
    REQUIRE(m.screen->navigate(wheel({500, 200}, 1, 12)));
    CHECK_FALSE(m.screen->gliding());
    CHECK(std::abs(m.scale() - 30.0 / std::pow(1.25, 0.1)) < 1e-9);
    // While a notch is under way too: the glide goes on.
    REQUIRE(m.screen->navigate(wheel({500, 200}, 1)));
    (void)m.screen->tick();
    const double before = m.scale();
    REQUIRE(m.screen->navigate(wheel({500, 200}, 1, 12)));
    CHECK(std::abs(m.scale() - before / std::pow(1.25, 0.1)) < 1e-9);
    CHECK(m.screen->gliding());
    m.settle();
    CHECK(std::abs(m.scale() - 30.0 / std::pow(1.25, 1.2)) < 1e-6);
}

TEST_CASE("seamless zoom: how close and how far, also in a small galaxy", "[ui][galaxy][seamless]") {
    sim::GalaxyView small = galaxy();
    small.width = 506;
    small.height = 400;
    Map m({960, 540}, small, 10, 0);
    CHECK_FALSE(m.screen->viewport().fine);
    REQUIRE(m.screen->navigate(wheel({400, 200}, 50)));
    m.settle();
    CHECK(std::abs(m.scale() - ui::kClosestFineScale) < 1e-9);
    CHECK(m.screen->viewport().scale == 10);  // the largest pictures of the original
    REQUIRE(m.screen->navigate(wheel({400, 200}, -50)));
    m.settle();
    CHECK(m.camera == ui::MapCamera{});

    // ZOOM + stops at the original's scales, which are drawn from its own pictures, and goes on behind them.
    Map huge({640, 480});
    for (const double stop : {20.0, 15.0, 10.0, 7.0, 5.0, 5.0}) {
        huge.screen->handle(letter('+'));
        huge.settle();
        CHECK(std::abs(huge.scale() - stop) < 1e-9);
    }
    for (const double stop : {7.0, 10.0, 15.0, 20.0, 30.0, 30.0}) {
        huge.screen->handle(letter('-'));
        huge.settle();
        CHECK(std::abs(huge.scale() - stop) < 1e-9);
    }
    CHECK(huge.camera == ui::MapCamera{});
}

TEST_CASE("seamless zoom: dragging moves every star by the same pixels, also on the way", "[ui][galaxy][seamless]") {
    Map m;
    REQUIRE(m.screen->navigate(wheel({500, 200}, 3)));
    m.settle();
    using Type = ui::InputEvent::Type;
    render::Point ground{};
    for (ground = {300, 200}; m.screen->star_at(ground) || m.screen->icon_at(ground); ++ground.x) {
    }
    REQUIRE(m.screen->navigate(mouse(Type::mouse_down, ground)));
    for (const render::Point step : {render::Point{1, 0}, render::Point{7, -3}, render::Point{-2, 5}}) {
        std::vector<render::Point> before;
        for (std::size_t i = 0; i < m.screen->view().stars.size(); ++i) {
            before.push_back(m.star(i));
        }
        ground = {ground.x + step.x, ground.y + step.y};
        REQUIRE(m.screen->navigate(mouse(Type::mouse_move, ground)));
        for (std::size_t i = 0; i < before.size(); ++i) {
            CHECK(m.star(i) == render::Point{before[i].x + step.x, before[i].y + step.y});
        }
    }
    CHECK(m.screen->drag_from({}));
    REQUIRE(m.screen->navigate(mouse(Type::mouse_up, ground)));
    // On the way the drag counts and the zoom still arrives.
    REQUIRE(m.screen->navigate(wheel(ground, 1)));
    (void)m.screen->tick();
    ui::InputEvent arrow;
    arrow.key = ui::Key::right;
    const render::Point star = m.star(5);
    REQUIRE(m.screen->navigate(arrow));
    CHECK(m.star(5) == render::Point{star.x - ui::kMapScrollStep, star.y});
    CHECK(m.screen->gliding());
    m.settle();
    CHECK(std::abs(m.scale() - 30.0 / std::pow(1.25, 4)) < 1e-6);
}

TEST_CASE("seamless zoom: a click on the way hits what is seen, and the map stays under the box",
          "[ui][galaxy][seamless]") {
    Map m;
    std::vector<render::Point> opened;
    m.screen->set_star_handler([&](std::size_t star, render::Point at) {
        CHECK(star == 17);
        opened.push_back(at);
        return ui::Transition::stay();
    });
    REQUIRE(m.screen->navigate(wheel({500, 200}, 2)));
    for (int t = 0; t < 4; ++t) {
        (void)m.screen->tick();
    }
    REQUIRE(m.screen->gliding());
    const render::Point at = m.star(17);
    REQUIRE(m.screen->star_at(at) == 17U);
    (void)m.screen->handle(mouse(ui::InputEvent::Type::mouse_down, at));
    REQUIRE(opened.size() == 1);
    CHECK(opened[0] == at);
    CHECK_FALSE(m.screen->gliding());
    (void)m.screen->tick();
    CHECK(m.star(17) == at);
    CHECK(m.screen->viewport().to_galaxy(at).x <= m.screen->view().stars[17].x);
}

TEST_CASE("seamless zoom: calm pictures go to the goal at once", "[ui][galaxy][seamless][access]") {
    const Calm calm;
    Map m;
    REQUIRE(m.screen->navigate(wheel({500, 200}, 2)));
    CHECK_FALSE(m.screen->gliding());
    CHECK(std::abs(m.scale() - 19.2) < 1e-9);
    m.screen->handle(letter('+'));
    CHECK_FALSE(m.screen->gliding());
    CHECK(std::abs(m.scale() - 15.0) < 1e-9);
}

TEST_CASE("seamless zoom: a new map shows the goal of the old one, a new window size keeps the middle",
          "[ui][galaxy][seamless]") {
    Map m;
    REQUIRE(m.screen->navigate(wheel({500, 200}, 6)));
    (void)m.screen->tick();
    ui::GalaxyMapScreen next(galaxy(), ui::MapViewport::whole_galaxy(30, 3), nullptr);
    next.set_seamless(&m.on);
    next.set_camera(&m.camera);  // after a turn
    next.set_canvas({960, 540});
    m.settle();
    CHECK(next.viewport().to_screen(700, 500) == m.screen->viewport().to_screen(700, 500));
    next.set_canvas({1280, 540});
    REQUIRE(next.viewport().fine);
    CHECK(std::abs(next.viewport().fine->scale - m.scale()) < 1e-9);
}

TEST_CASE("seamless zoom: finding a star brings it to the middle at the same scale", "[ui][galaxy][seamless]") {
    Map m;
    m.screen->centre_on({700, 500});
    CHECK(m.camera == ui::MapCamera{});  // the whole galaxy does not move
    REQUIRE(m.screen->navigate(wheel({500, 200}, 6)));
    m.settle();
    const double scale = m.scale();
    m.screen->centre_on({700, 500});
    const render::ClipRect a = m.screen->map_area();
    const render::Point at = m.screen->viewport().to_screen(700, 500);
    CHECK(std::abs(at.x - (a.x1 + a.x2) / 2) <= 1);
    CHECK(std::abs(at.y - (a.y1 + a.y2) / 2) <= 1);
    CHECK(std::abs(m.scale() - scale) < 1e-9);
    CHECK_FALSE(m.screen->gliding());
}

TEST_CASE("seamless zoom: switched off the map goes to the nearest step; without it nothing is new",
          "[ui][galaxy][seamless][classic]") {
    CHECK_FALSE(ComfortFeatures{}.seamless_zoom);        // off at first
    CHECK_FALSE(ComfortFeatures::none().seamless_zoom);  // what Classic gets
    ComfortSettings stored;
    stored.comforts.seamless_zoom = true;
    CHECK_FALSE(effective_comfort_settings(stored, true).comforts.seamless_zoom);
    CHECK(effective_comfort_settings(stored, false).comforts.seamless_zoom);

    Map m;
    REQUIRE(m.screen->navigate(wheel({500, 200}, 3)));
    m.settle();
    m.on = false;
    (void)m.screen->tick();
    CHECK(m.camera.scale == 15);
    CHECK_FALSE(m.camera.fine);
    CHECK_FALSE(m.screen->viewport().fine);

    // Classic's map has no camera: the switch alone changes nothing.
    bool on = true;
    ui::MapZoomView zoom;
    ui::GalaxyMapScreen classic(galaxy(), ui::MapViewport::whole_galaxy(30, 3), nullptr);
    classic.set_seamless(&on);
    classic.set_zoom(&zoom);
    CHECK_FALSE(classic.navigate(wheel({300, 200}, 1)));
    (void)classic.tick();
    CHECK(classic.viewport().scale == 30);
    CHECK_FALSE(classic.viewport().fine);
    CHECK(zoom == ui::MapZoomView{});
}

TEST_CASE("seamless zoom: pictures at the original's scales equal those of the steps, the fade ends",
          "[ui][galaxy][seamless]") {
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-seamless"));
    ui::Assets assets(files);
    const auto art = ui::load_galaxy_map_art(assets, galaxy());
    REQUIRE(art);
    const render::Size canvas{960, 540};
    const auto picture = [](Map& m) {
        ui::Surface s;
        s.set_size({960, 540});
        m.screen->draw(s);
        return std::vector<std::uint8_t>(s.pixels().pixels().begin(), s.pixels().pixels().end());
    };
    Map fine(canvas, galaxy(), 30, 3, *art);
    Map steps(canvas, galaxy(), 30, 3, *art);
    steps.on = false;
    (void)steps.screen->tick();
    (void)fine.screen->tick();
    CHECK(picture(fine) == picture(steps));  // the whole galaxy

    // ZOOM + to 20, 15 and 10: the same place, so the same picture but for the far stars, which follow another rule.
    for (int n = 0; n < 3; ++n) {
        fine.screen->handle(letter('+'));
        while (fine.screen->gliding()) {
            (void)fine.screen->tick();
            (void)picture(fine);
        }
        for (int t = 0; t < 10; ++t) {  // the fade is over
            (void)fine.screen->tick();
        }
        REQUIRE(fine.screen->viewport().fine);
        // The steps know whole galaxy units only: the same corner for both.
        ui::MapViewport exact = fine.screen->viewport();
        exact.fine->corner = {static_cast<double>(exact.x), static_cast<double>(exact.y)};
        ui::MapViewport plain = exact;
        plain.fine.reset();
        ui::Surface a;
        ui::Surface b;
        a.set_size(canvas);
        b.set_size(canvas);
        ui::draw_galaxy_map(a, **art, galaxy(), plain);
        ui::draw_galaxy_map(b, **art, galaxy(), exact);
        std::size_t inside = 0;
        // Stars at the very border are cut instead of left out.
        for (std::int32_t y = 50; y < 440; ++y) {
            for (std::int32_t x = 50; x < 800; ++x) {
                inside += a.pixels().at({x, y}) != b.pixels().at({x, y}) ? std::size_t{1} : std::size_t{0};
            }
        }
        CHECK(inside == 0);
    }
}

TEST_CASE("seamless zoom: a resized picture drawn directly equals the one made first", "[render][seamless]") {
    render::Sprite s;
    s.size = {13, 9};
    s.coding = render::Sprite::Coding::raw;
    for (int i = 0; i < 13 * 9; ++i) {
        s.bytes.push_back(static_cast<std::uint8_t>(i % 5 == 0 ? 0 : i));
    }
    const render::ClipRect clip{5, 4, 44, 35};
    for (const auto& [to, from] : {std::pair{10, 10}, std::pair{15, 7}, std::pair{10, 23}, std::pair{20000, 7131}}) {
        for (const render::Point at : {render::Point{8, 6}, render::Point{-7, -3}, render::Point{39, 30}}) {
            render::Framebuffer8 a({50, 40}, 1);
            render::Framebuffer8 b({50, 40}, 1);
            render::draw_sprite(a, render::make_resized_sprite(s, to, from), at, &clip);
            render::draw_resized_sprite(b, s, at, to, from, clip);
            CHECK(std::ranges::equal(a.pixels(), b.pixels()));
        }
    }
}
