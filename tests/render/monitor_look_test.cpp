// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The geometry and the choices of the monitor look (render/monitor_look.hpp): curve, mouse mapping, what is left out on
// small windows and slow cards.
#include "openmoo2/render/monitor_look.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdlib>

#include "openmoo2/render/scaling.hpp"

using namespace openmoo2;

namespace {

// The window pixel that shows `canvas` in a curved picture: the pixel of the screen whose unbent position falls on it
// (found by walking towards it, as a player's eye does).
render::Point seen_at(const render::Presentation& p, render::Point canvas) {
    render::Point at = render::logical_to_window(p, canvas);
    const render::Point middle{(p.dest.w / p.logical.w) / 2, (p.dest.h / p.logical.h) / 2};
    at = {at.x + middle.x, at.y + middle.y};
    const render::Point flat = at;
    for (int i = 0; i < 16; ++i) {
        const render::Point bent = render::unbend(p, at);
        at = {at.x + flat.x - bent.x, at.y + flat.y - bent.y};
    }
    return at;
}

}  // namespace

TEST_CASE("the mouse maps to what a curved picture shows, at several window sizes", "[render][monitor]") {
    struct Case {
        render::Size window;
        render::ScalingSettings settings;
    };
    const Case cases[] = {
        {{1280, 960}, {.mode = render::AspectMode::fixed}},
        {{1920, 1080}, {.mode = render::AspectMode::fixed}},  // full screen with bars
        {{1366, 768}, {.mode = render::AspectMode::wide}},
        {{2560, 1440}, {.mode = render::AspectMode::wide, .fill = true}},
        {{3840, 2160}, {.mode = render::AspectMode::native}},
        {{1500, 1100}, {.mode = render::AspectMode::fit}},
    };
    for (const Case& c : cases) {
        render::Presentation p = render::compute_presentation(c.window, c.settings);
        for (const int curve : {0, 40, 100}) {
            p.curve = curve;
            INFO("window " << c.window.w << "x" << c.window.h << " curve " << curve);
            std::int32_t wrong = 0;
            for (std::int32_t y = 0; y < p.logical.h; y += 7) {
                for (std::int32_t x = 0; x < p.logical.w; x += 7) {
                    const render::Point back = render::window_to_logical(p, seen_at(p, {x, y}));
                    // One canvas pixel of play: the two roundings to whole window pixels.
                    wrong += std::abs(back.x - x) > 1 || std::abs(back.y - y) > 1 ? 1 : 0;
                }
            }
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("the curve keeps the middle, pushes the corners out and does nothing when off", "[render][monitor]") {
    render::Presentation p{.logical = {640, 480}, .dest = {0, 0, 1280, 960}, .scale = 2};
    CHECK(render::unbend(p, {3, 5}) == render::Point{3, 5});
    p.curve = 100;
    CHECK(render::unbend(p, {640, 480}) == render::Point{640, 480});
    const render::Point corner = render::unbend(p, {0, 0});
    CHECK(corner.x < -40);  // 8 % of half the width: black there, outside the canvas
    CHECK(corner.y < -30);
    CHECK(render::window_to_logical(p, {0, 0}).x < 0);
    const render::Point far = render::unbend(p, {1279, 959});
    CHECK(far.x > 1279 + 40);
}

TEST_CASE("small windows lose the scanlines and stripes, slow cards the stripes and the curve", "[render][monitor]") {
    const MonitorValues all{30, 40, 50, 60, 70};
    CHECK(render::monitor_values_for(all, 1920, 640, false) == all);
    CHECK(render::monitor_values_for(all, 1280, 640, false) == MonitorValues{30, 0, 50, 60, 70});
    CHECK(render::monitor_values_for(all, 960, 640, false) == MonitorValues{0, 0, 50, 60, 70});
    CHECK(render::monitor_values_for(all, 1920, 640, true) == MonitorValues{30, 0, 50, 60, 0});
    CHECK(render::glow_geometry(1080, false) == render::GlowGeometry{8, 4});
    CHECK(render::glow_geometry(2160, false) == render::GlowGeometry{16, 8});
    CHECK(render::glow_geometry(1080, true) == render::GlowGeometry{16, 2});
}

TEST_CASE("a look reduced for a slow card is tried again in a smaller window that stands still", "[render][monitor]") {
    constexpr render::Size kFull{3840, 2160}, kSmall{1280, 720};
    render::ReducedLook look;
    CHECK_FALSE(look.smaller_now(kSmall, 0));  // nothing is reduced
    CHECK_FALSE(look.smaller_now(kSmall, 5000));
    look.start(kFull);
    for (std::int64_t ms = 0; ms < 5000; ms += 100) {
        REQUIRE_FALSE(look.smaller_now(kFull, ms));  // the same size
    }
    for (std::int64_t ms = 0; ms < 5000; ms += 100) {
        REQUIRE_FALSE(look.smaller_now({5120, 2160}, ms));  // larger
    }
    for (std::int64_t ms = 5000; ms < 9000; ms += 100) {
        REQUIRE_FALSE(look.smaller_now({3600, 2100}, ms));  // hardly smaller
    }
    std::int32_t width = 2000;
    for (std::int64_t ms = 9000; ms < 14'000; ms += 100) {
        REQUIRE_FALSE(look.smaller_now({--width, 900}, ms));  // its edge is dragged
    }
    CHECK_FALSE(look.smaller_now({}, 14'000));  // minimised
    CHECK_FALSE(look.smaller_now(kSmall, 14'100));
    CHECK_FALSE(look.smaller_now(kSmall, 15'000));
    CHECK(look.smaller_now(kSmall, 15'100));
    look.clear();
    CHECK_FALSE(look.smaller_now(kSmall, 20'000));
    // Too slow there as well: only an even smaller window is another try.
    look.start(kSmall);
    CHECK_FALSE(look.smaller_now(kSmall, 21'000));
    CHECK_FALSE(look.smaller_now(kSmall, 25'000));
}

TEST_CASE("slow frames ask for the cheap form first, then for no effect", "[render][monitor]") {
    render::MonitorWatchdog watch(40'000, 4, 2);
    using Action = render::MonitorWatchdog::Action;
    const auto run = [&watch](std::int64_t us, int frames) {
        Action last = Action::none;
        for (int i = 0; i < frames; ++i) {
            last = watch.feed(us);
        }
        return last;
    };
    CHECK(run(16'000, 20) == Action::none);
    CHECK(run(900'000, 20) == Action::none);  // a turn's work does not count
    watch.reset(false);
    CHECK(run(60'000, 6) == Action::go_cheap);
    CHECK(watch.last_mean_us() == 60'000);
    watch.reset(true);
    CHECK(run(60'000, 6) == Action::switch_off);
    // A television with 24 pictures a second is no slow graphics card, one with 20 looks like one (#1277).
    render::MonitorWatchdog as_built;
    for (int i = 0; i < 1000; ++i) {
        REQUIRE(as_built.feed(41'708) == Action::none);
    }
    as_built.reset(false);
    int asked = 0;
    for (int i = 0; i < 150; ++i) {
        asked += as_built.feed(50'000) == Action::go_cheap ? 1 : 0;
    }
    CHECK(asked == 1);
}
