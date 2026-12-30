// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The look at a star of the galaxy map (#1010): the clock of it, that the star keeps its place, that nothing jumps,
// that it ends exactly where it began, with and without the seamless zoom, and that Classic and calm pictures have
// none. No game data.
#include "openmoo2/ui/map_visit.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "galaxy_fixture.hpp"
#include "openmoo2/content/data_files.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/guide_places.hpp"
#include "openmoo2/ui/tutorial_marks.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kStar = 1;
constexpr int kLongest = 260;  // ticks

// A small galaxy; the star of the look stands near its border, where the limits of the view matter most.
sim::GalaxyView galaxy() {
    sim::GalaxyView v;
    v.width = 506;
    v.height = 400;
    for (std::int32_t i = 0; i < 20; ++i) {
        v.stars.push_back({.x = static_cast<std::uint16_t>(30 + i * 389 % 440),
                           .y = static_cast<std::uint16_t>(30 + i * 211 % 340),
                           .size = static_cast<std::uint8_t>(i % 3),
                           .spectral = static_cast<sim::StarClass>(i % 6)});
    }
    v.stars[kStar] = {.x = 34, .y = 370, .size = 1, .spectral = sim::StarClass::yellow};
    v.fleets.push_back({.owner = 0, .star = kStar, .members = {4}});
    return v;
}

struct Map {
    bool seamless = false;
    ui::MapCamera camera{};
    std::unique_ptr<ui::GalaxyMapScreen> screen;

    Map(render::Size canvas, bool on, std::shared_ptr<const ui::GalaxyMapArt> art = nullptr, ui::MapCamera start = {},
        std::uint16_t whole = 10)
        : seamless(on),
          camera(start),
          screen(std::make_unique<ui::GalaxyMapScreen>(galaxy(), ui::MapViewport::whole_galaxy(whole, 0),
                                                       std::move(art))) {
        screen->set_seamless(&seamless);
        screen->set_camera(&camera);
        screen->set_canvas(canvas);
    }
    [[nodiscard]] ui::FinePoint star() const {
        const sim::StarSight& s = screen->view().stars[kStar];
        return screen->viewport().to_screen_exactly(s.x, s.y);
    }
    [[nodiscard]] double scale() const {
        const ui::MapViewport& v = screen->viewport();
        return v.fine ? v.fine->scale : static_cast<double>(v.scale);
    }
    [[nodiscard]] std::vector<std::uint8_t> picture(render::Size canvas) {
        ui::Surface s;
        s.set_size(canvas);
        screen->draw(s);
        return {s.pixels().pixels().begin(), s.pixels().pixels().end()};
    }
};

}  // namespace

TEST_CASE("map visit: closer, three gentle pulses, back, about three seconds (#2614)", "[ui][galaxy][visit]") {
    const ui::FineView start{.scale = 10.0, .x = 250.0, .y = 200.0};
    ui::MapVisit v(7, {34.0, 370.0}, start, start);
    CHECK(v.star() == 7);
    CHECK(v.view() == start);
    int ticks = 0, blinks = 0;
    double share = 1.0, least = 1.0;
    bool falling = false;
    while (v.part() != ui::MapVisit::Part::over) {
        v.tick();
        const double now = v.star_share();
        CHECK(std::abs(now - share) < 0.03);  // soft, never a flash
        CHECK(now <= 1.0);
        least = std::min(least, now);
        if (falling && now > share) {
            ++blinks;
        }
        falling = now < share;
        share = now;
        if (v.part() == ui::MapVisit::Part::blink) {  // the star stands in the middle
            CHECK(std::abs(v.view().x - 34.0) < 1e-9);
            CHECK(std::abs(v.view().y - 370.0) < 1e-9);
            CHECK(std::abs(v.view().scale - ui::kClosestFineScale) < 1e-9);
        }
        REQUIRE(++ticks < kLongest);
    }
    CHECK(v.view() == start);
    CHECK(blinks == ui::MapVisit::kBlinks);
    CHECK((least > 0.75 && least < 0.9));  // before #2614 a tenth of its size was left
    CHECK((ticks > 160 && ticks < 200));
}

TEST_CASE("map visit: the star goes to the middle and back to its place without a jump", "[ui][galaxy][visit]") {
    const render::Size canvas =
        GENERATE(render::Size{640, 480}, render::Size{1024, 768}, render::Size{1280, 720}, render::Size{2560, 720});
    const bool seamless = GENERATE(false, true);
    INFO("canvas " << canvas.w << "x" << canvas.h << ", seamless zoom " << seamless);
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-visit"));
    ui::Assets assets(files);
    const auto art = ui::load_galaxy_map_art(assets, galaxy());
    REQUIRE(art);
    Map quiet(canvas, seamless, *art), m(canvas, seamless, *art);
    const auto area = ui::MapLayout::for_canvas(canvas).area();
    const ui::FinePoint middle{(area.x1 + area.x2) / 2.0, (area.y1 + area.y2) / 2.0}, place = m.star();
    REQUIRE(m.screen->visit(kStar));
    CHECK(m.screen->visiting());
    ui::FinePoint star = m.star();
    CHECK((std::abs(star.x - place.x) < 1.0 && std::abs(star.y - place.y) < 1.0));
    double scale = m.scale(), closest = scale, away = 1e9;
    int ticks = 0;
    while (m.screen->visiting()) {
        (void)m.screen->tick();
        (void)quiet.screen->tick();
        CHECK(m.camera == ui::MapCamera{});  // the player's view is not touched meanwhile
        const ui::FinePoint now = m.star();
        CHECK((std::abs(now.x - star.x) < canvas.w / 24.0 && std::abs(now.y - star.y) < canvas.h / 24.0));
        CHECK(std::abs(std::log(m.scale() / scale)) < 0.05);  // at most five percent in one tick
        star = now;
        scale = m.scale();
        closest = std::min(closest, scale);
        away = std::min(away, std::hypot(now.x - middle.x, now.y - middle.y));
        REQUIRE(++ticks < kLongest);
    }
    CHECK(closest < 5.01);
    CHECK(away < 2.0);
    CHECK((std::abs(star.x - place.x) < 1.0 && std::abs(star.y - place.y) < 1.0));
    CHECK(m.camera == quiet.camera);
    CHECK_FALSE(m.screen->viewport().fine);
    CHECK(m.picture(canvas) == quiet.picture(canvas));
}

TEST_CASE("map visit: the star stays in sight and nearly as large, also where the whole galaxy is as close (#2614)",
          "[ui][galaxy][visit]") {
    // On the large picture the whole galaxy is closer than the look gets: nothing but the star moves.
    const bool large = GENERATE(false, true);
    const render::Size canvas = large ? render::Size{5120, 2160} : render::Size{640, 480};
    INFO("canvas " << canvas.w << "x" << canvas.h);
    content::DataFiles files(test::make_galaxy_data("openmoo2-galaxy-pulse"));
    ui::Assets assets(files);
    const auto loaded = ui::load_galaxy_map_art(assets, galaxy());
    REQUIRE(loaded);
    // A white star as wide as one of the game, the only light thing on the map.
    constexpr std::uint8_t kWhite = 60;
    constexpr std::uint16_t kSide = 31;
    auto star = std::make_shared<render::Sprite>();
    star->size = {kSide, kSide};
    star->coding = render::Sprite::Coding::raw;
    star->bytes.assign(std::size_t{kSide} * kSide, kWhite);
    auto art = std::make_shared<ui::GalaxyMapArt>(**loaded);
    art->base_palette = {};
    art->base_palette[kWhite] = {63, 63, 63};
    for (auto& sizes : art->stars) {
        sizes.fill(star);
    }
    Map m(canvas, false, art, {}, large ? 3 : 10);
    REQUIRE(m.screen->visit(kStar));
    int least = 1 << 20, most = 0, ticks = 0;
    while (m.screen->visiting()) {
        (void)m.screen->tick();
        REQUIRE(++ticks < kLongest);
        if (!m.screen->viewport().blink_star || ticks < ui::MapVisit::kMoveTicks ||
            ticks >= ui::MapVisit::kMoveTicks + ui::MapVisit::kBlinks * ui::MapVisit::kBlinkTicks || ticks % 5 != 0) {
            continue;
        }
        CHECK(m.screen->viewport().fine.has_value() == !large);
        ui::Surface s;
        s.set_size(canvas);
        m.screen->draw(s);
        // The row of dots through the middle of the star.
        const ui::FinePoint at = m.star();
        const auto y = static_cast<std::int32_t>(std::floor(at.y));
        int wide = 0;
        for (std::int32_t x = static_cast<std::int32_t>(at.x) - 100; x < static_cast<std::int32_t>(at.x) + 100; ++x) {
            if (x >= 0 && x < canvas.w) {
                wide += s.palette()[s.pixels().at({x, y})].g > 31 ? 1 : 0;
            }
        }
        least = std::min(least, wide);
        most = std::max(most, wide);
    }
    CAPTURE(least, most);
    CHECK((large ? most == kSide : most > kSide));
    CHECK(least < most);
    CHECK(least * 10 >= most * 7);
}

TEST_CASE("map visit: it can be ended at any moment", "[ui][galaxy][visit]") {
    const int moment = GENERATE(0, 1, 20, 50, 70, 100, 140, 160, 180);
    INFO("after " << moment << " ticks");
    Map m({640, 480}, false);
    REQUIRE(m.screen->visit(kStar));
    for (int i = 0; i < moment; ++i) {
        (void)m.screen->tick();
    }
    m.screen->end_visit();
    CHECK_FALSE(m.screen->visiting());
    CHECK(m.camera == ui::MapCamera{});
    CHECK_FALSE(m.screen->viewport().fine);
    CHECK_FALSE(m.screen->viewport().blink_star);
    CHECK(m.scale() == 10.0);
    (void)m.screen->tick();
    CHECK(m.scale() == 10.0);
    // Another size of the window ends it as well.
    REQUIRE(m.screen->visit(kStar));
    m.screen->set_canvas({1280, 720});
    CHECK_FALSE(m.screen->visiting());
}

TEST_CASE("map visit: a star outside the window is shown on the whole galaxy", "[ui][galaxy][visit]") {
    const bool seamless = GENERATE(false, true);
    INFO("seamless zoom " << seamless);
    // Closer than the whole galaxy, at the other end of it.
    Map m({640, 480}, true, nullptr, {.scale = 5, .middle = {480, 40}, .fine = ui::FineView{5.0, 480.0, 40.0}});
    const render::ClipRect area = ui::MapLayout::for_canvas({640, 480}).area();
    const auto in_window = [&] { return m.star().x > area.x1 && m.star().y < area.y2; };
    REQUIRE_FALSE(in_window());
    m.seamless = seamless;
    REQUIRE(m.screen->visit(kStar));
    int ticks = 0;
    double before = m.scale();
    while (m.screen->visiting()) {
        (void)m.screen->tick();
        CHECK(std::abs(std::log(m.scale() / before)) < 0.25);
        before = m.scale();
        REQUIRE(++ticks < kLongest);
    }
    CHECK(in_window());
    CHECK(m.camera == ui::MapCamera{});
}

TEST_CASE("map visit: none in Classic, with calm pictures or for an unknown star", "[ui][galaxy][visit]") {
    Map m({640, 480}, true);
    CHECK_FALSE(m.screen->visit(99));
    AccessSettings calm;
    calm.calm = true;
    ui::set_access_look(calm);
    CHECK_FALSE(m.screen->visit(kStar));
    ui::set_access_look({});
    CHECK(m.screen->visit(kStar));

    // Classic's map has its own zoom and no camera.
    ui::MapZoomView zoom;
    ui::GalaxyMapScreen classic(galaxy(), ui::MapViewport::whole_galaxy(10, 0), nullptr);
    classic.set_zoom(&zoom);
    CHECK_FALSE(classic.visit(kStar));
    CHECK_FALSE(classic.visiting());
    CHECK(zoom == ui::MapZoomView{});
}

TEST_CASE("map visit: a resize during the look at a star outside the window ends on the whole galaxy (#1920)",
          "[ui][galaxy][visit]") {
    Map m({640, 480}, true, nullptr, {.scale = 5, .middle = {480, 40}, .fine = ui::FineView{5.0, 480.0, 40.0}});
    REQUIRE(m.screen->visit(kStar));
    for (int k = 0; k < 20; ++k) {
        (void)m.screen->tick();
    }
    m.screen->set_canvas({800, 600});
    CHECK_FALSE(m.screen->visiting());
    CHECK(m.camera == ui::MapCamera{});
}

TEST_CASE("map visit: with calm pictures the box of a step leaves the star's ring free, which stays on the map (#2463)",
          "[ui][galaxy][visit][access]") {
    const render::Size canvas = GENERATE(render::Size{640, 480}, render::Size{1280, 720});
    Map m(canvas, true);
    const auto asked = [&m] {
        ui::GuideAnswer out;
        m.screen->guide_place({.part = ui::GuidePart::star, .star = static_cast<int>(kStar)}, out);
        REQUIRE(out.mark);
        return out;
    };
    const auto area = ui::MapLayout::for_canvas(canvas).area();
    const ui::GuideAnswer lively = asked();
    CHECK(lively.rather.empty());
    ui::GuideAnswer light;  // the player's choice of light brings the ring as well (#2501)
    m.screen->guide_place({.part = ui::GuidePart::star, .star = static_cast<int>(kStar), .light = true}, light);
    REQUIRE(light.rather.size() == 1);
    CHECK(light.rather.front() == ui::star_ring_area(lively.mark->place));
    AccessSettings calm;
    calm.calm = true;
    ui::set_access_look(calm);
    const ui::GuideAnswer still = asked();
    ui::set_access_look({});
    CHECK(still.mark->ring_in == render::Rect{area.x1, area.y1, area.x2 - area.x1 + 1, area.y2 - area.y1 + 1});
    REQUIRE(still.rather.size() == 1);
    CHECK(still.rather.front() == ui::star_ring_area(still.mark->place));
    CHECK(still.keep == lively.keep);
}
