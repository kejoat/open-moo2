// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// How the canvas is placed and scaled in the window (render/scaling.hpp, ADR 0007).
#include "openmoo2/render/scaling.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <cstdlib>

namespace render = openmoo2::render;
using openmoo2::render::AspectMode;
using openmoo2::render::compute_presentation;
using openmoo2::render::Point;
using openmoo2::render::Presentation;
using openmoo2::render::Rect;
using openmoo2::render::ScalingSettings;
using openmoo2::render::Size;

TEST_CASE("auto zoom follows ADR 0007: max(1, floor(height / 540))", "[render][scaling]") {
    using openmoo2::render::auto_zoom;
    CHECK(auto_zoom(0) == 1);
    CHECK(auto_zoom(-5) == 1);
    CHECK(auto_zoom(480) == 1);
    CHECK(auto_zoom(768) == 1);
    CHECK(auto_zoom(1079) == 1);
    CHECK(auto_zoom(1080) == 2);
    CHECK(auto_zoom(1440) == 2);
    CHECK(auto_zoom(1620) == 3);
    CHECK(auto_zoom(2160) == 4);
    CHECK(auto_zoom(4320) == 8);
}

TEST_CASE("native mode: canvas = window / k, picture fills the window", "[render][scaling]") {
    const ScalingSettings s{};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {960, 540}, .dest = {0, 0, 1920, 1080}, .scale = 2, .smooth = false});
    CHECK(compute_presentation({2560, 1440}, s) ==
          Presentation{.logical = {1280, 720}, .dest = {0, 0, 2560, 1440}, .scale = 2, .smooth = false});
    CHECK(compute_presentation({3840, 2160}, s) ==
          Presentation{.logical = {960, 540}, .dest = {0, 0, 3840, 2160}, .scale = 4, .smooth = false});
    CHECK(compute_presentation({1366, 768}, s) ==
          Presentation{.logical = {1366, 768}, .dest = {0, 0, 1366, 768}, .scale = 1, .smooth = false});
    CHECK(compute_presentation({640, 480}, s) ==
          Presentation{.logical = {640, 480}, .dest = {0, 0, 640, 480}, .scale = 1, .smooth = false});
    // 4:3 monitor: equals the original layout at k = 2.
    CHECK(compute_presentation({1280, 960}, s).logical == Size{1280, 960});
    CHECK(compute_presentation({1600, 1200}, s) ==
          Presentation{.logical = {800, 600}, .dest = {0, 0, 1600, 1200}, .scale = 2, .smooth = false});
}

TEST_CASE("native mode: odd window sizes leave a centred border below k pixels", "[render][scaling]") {
    const ScalingSettings s{};
    CHECK(compute_presentation({1921, 1081}, s).dest == Rect{0, 0, 1920, 1080});
    const Presentation p = compute_presentation({1925, 1085}, s);
    CHECK(p.logical == Size{962, 542});
    CHECK(p.dest == Rect{0, 0, 1924, 1084});
    const Presentation q = compute_presentation({3843, 2163}, s);  // k = 4, 3 pixels left over
    CHECK(q.logical == Size{960, 540});
    CHECK(q.dest == Rect{1, 1, 3840, 2160});
}

TEST_CASE("native mode: zoom setting and minimum canvas", "[render][scaling]") {
    ScalingSettings s{};
    s.zoom = 1;
    CHECK(compute_presentation({1920, 1080}, s).logical == Size{1920, 1080});
    s.zoom = 3;  // 640x360 would be below 640x480: reduced to k = 2
    CHECK(compute_presentation({1920, 1080}, s).scale == 2);
    s.zoom = 4;
    CHECK(compute_presentation({3840, 2160}, s).scale == 4);
    s.zoom = 0;
    // Narrow window: the automatic k = 2 would give 500 columns, so k drops to 1.
    const Presentation narrow = compute_presentation({1000, 1080}, s);
    CHECK(narrow.scale == 1);
    CHECK(narrow.logical == Size{1000, 1080});
    // Smaller than 640x480: the canvas keeps the minimum, the picture is centred and cut off.
    CHECK(compute_presentation({600, 400}, s) ==
          Presentation{.logical = {640, 480}, .dest = {-20, -40, 640, 480}, .scale = 1, .smooth = false});
    CHECK(compute_presentation({601, 401}, s).dest == Rect{-20, -40, 640, 480});
}

TEST_CASE("ratio mode: chosen aspect ratio with bars", "[render][scaling]") {
    ScalingSettings s{.mode = AspectMode::ratio};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {720, 540}, .dest = {240, 0, 1440, 1080}, .scale = 2, .smooth = false});
    s.ratio_w = 16;
    s.ratio_h = 10;
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {864, 540}, .dest = {96, 0, 1728, 1080}, .scale = 2, .smooth = false});
    // Portrait screen: full width instead of full height; k drops until 640x480 fits.
    s.ratio_w = 4;
    s.ratio_h = 3;
    CHECK(compute_presentation({1080, 1920}, s) ==
          Presentation{.logical = {1080, 810}, .dest = {0, 555, 1080, 810}, .scale = 1, .smooth = false});
    // Invalid ratio falls back to native.
    s.ratio_w = 0;
    CHECK(compute_presentation({1920, 1080}, s).logical == Size{960, 540});
}

TEST_CASE("fixed mode: Classic 640x480 at the largest whole factor, centred", "[render][scaling]") {
    ScalingSettings s{.mode = AspectMode::fixed};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {640, 480}, .dest = {320, 60, 1280, 960}, .scale = 2, .smooth = false});
    CHECK(compute_presentation({3840, 2160}, s) ==
          Presentation{.logical = {640, 480}, .dest = {640, 120, 2560, 1920}, .scale = 4, .smooth = false});
    CHECK(compute_presentation({640, 480}, s).dest == Rect{0, 0, 640, 480});
    s.zoom = 1;
    CHECK(compute_presentation({1920, 1080}, s).dest == Rect{640, 300, 640, 480});
    s.zoom = 5;  // more than fits: capped
    CHECK(compute_presentation({1920, 1080}, s).scale == 2);
    s.zoom = 0;
    s.fixed_size = {0, 10};  // invalid: Classic
    CHECK(compute_presentation({1920, 1080}, s).logical == Size{640, 480});
}

TEST_CASE("fixed mode: a window smaller than the canvas shows the whole of it (#2270)", "[render][scaling]") {
    using openmoo2::render::window_to_logical;
    const Size output = GENERATE(Size{320, 240}, Size{600, 400}, Size{640, 400}, Size{500, 900}, Size{639, 479});
    const std::int32_t zoom = GENERATE(0, 3);
    CAPTURE(output.w, output.h, zoom);
    const Presentation p = compute_presentation(output, {.mode = AspectMode::fixed, .zoom = zoom});
    CHECK(p.logical == Size{640, 480});
    CHECK(p.sharp);
    CHECK_FALSE(p.smooth);
    CHECK(p.scale == 0);
    CHECK((p.dest.x >= 0 && p.dest.y >= 0 && p.dest.x + p.dest.w <= output.w && p.dest.y + p.dest.h <= output.h));
    CHECK((p.dest.w == output.w || p.dest.h == output.h));
    // Every corner of the canvas can be clicked.
    CHECK(window_to_logical(p, {p.dest.x, p.dest.y}) == Point{0, 0});
    // The last window pixel is up to one canvas step short of the canvas' last.
    const Point last = window_to_logical(p, {p.dest.x + p.dest.w - 1, p.dest.y + p.dest.h - 1});
    CHECK((last.x >= 638 && last.x <= 639 && last.y >= 478 && last.y <= 479));
}

TEST_CASE("fit mode: aspect-preserving stretch with smooth filtering", "[render][scaling]") {
    const ScalingSettings s{.mode = AspectMode::fit};
    CHECK(compute_presentation({1920, 1080}, s) ==
          Presentation{.logical = {640, 480}, .dest = {240, 0, 1440, 1080}, .scale = 0, .smooth = true});
    CHECK(compute_presentation({1000, 1000}, s).dest == Rect{0, 125, 1000, 750});
    CHECK(compute_presentation({1280, 960}, s).dest == Rect{0, 0, 1280, 960});
}

TEST_CASE("empty window: no destination, sensible canvas", "[render][scaling]") {
    CHECK(compute_presentation({0, 0}, {}).dest.empty());
    CHECK(compute_presentation({0, 0}, {}).logical == Size{640, 480});
    CHECK(compute_presentation({-1, 600}, {.mode = AspectMode::fixed}).dest.empty());
}

TEST_CASE("window to canvas mapping", "[render][scaling]") {
    using openmoo2::render::window_to_logical;
    SECTION("native k = 2") {
        const Presentation p = compute_presentation({1920, 1080}, {});
        CHECK(window_to_logical(p, {0, 0}) == Point{0, 0});
        CHECK(window_to_logical(p, {1, 1}) == Point{0, 0});
        CHECK(window_to_logical(p, {2, 3}) == Point{1, 1});
        CHECK(window_to_logical(p, {1919, 1079}) == Point{959, 539});
    }
    SECTION("fixed with bars: outside maps outside, floor for negatives") {
        const Presentation p = compute_presentation({1920, 1080}, {.mode = AspectMode::fixed});
        CHECK(window_to_logical(p, {319, 59}) == Point{-1, -1});
        CHECK(window_to_logical(p, {318, 58}) == Point{-1, -1});
        CHECK(window_to_logical(p, {317, 57}) == Point{-2, -2});
        CHECK(window_to_logical(p, {320, 60}) == Point{0, 0});
        CHECK(window_to_logical(p, {1599, 1019}) == Point{639, 479});
        CHECK(window_to_logical(p, {1600, 1020}) == Point{640, 480});
    }
    SECTION("fit") {
        const Presentation p = compute_presentation({1920, 1080}, {.mode = AspectMode::fit});
        CHECK(window_to_logical(p, {240, 0}) == Point{0, 0});
        CHECK(window_to_logical(p, {240 + 1439, 1079}) == Point{639, 479});
        CHECK(window_to_logical(p, {239, 0}).x == -1);
    }
    SECTION("cropped canvas (window smaller than 640x480)") {
        const Presentation p = compute_presentation({600, 400}, {});
        CHECK(window_to_logical(p, {0, 0}) == Point{20, 40});
        CHECK(window_to_logical(p, {599, 399}) == Point{619, 439});
    }
    SECTION("empty destination") {
        CHECK(window_to_logical(Presentation{}, {5, 5}) == Point{0, 0});
    }
}

TEST_CASE("every window pixel of a block maps back to its canvas pixel", "[render][scaling]") {
    using openmoo2::render::logical_to_window;
    using openmoo2::render::window_to_logical;
    const Size output = GENERATE(Size{1920, 1080}, Size{3843, 2163}, Size{1280, 1024}, Size{2560, 1440});
    const AspectMode mode = GENERATE(AspectMode::native, AspectMode::ratio, AspectMode::fixed);
    const Presentation p = compute_presentation(output, {.mode = mode});
    REQUIRE(p.scale >= 1);
    for (const std::int32_t lx : {0, 1, p.logical.w / 2, p.logical.w - 1}) {
        for (const std::int32_t ly : {0, 1, p.logical.h / 3, p.logical.h - 1}) {
            const Point top_left = logical_to_window(p, {lx, ly});
            CHECK(top_left == Point{p.dest.x + lx * p.scale, p.dest.y + ly * p.scale});
            for (std::int32_t d = 0; d < p.scale; ++d) {
                CHECK(window_to_logical(p, {top_left.x + d, top_left.y + d}) == Point{lx, ly});
            }
        }
    }
}

TEST_CASE("clamp to canvas", "[render][scaling]") {
    using openmoo2::render::clamp_to_logical;
    const Presentation p = compute_presentation({1920, 1080}, {});
    CHECK(clamp_to_logical(p, {-5, -1}) == Point{0, 0});
    CHECK(clamp_to_logical(p, {960, 540}) == Point{959, 539});
    CHECK(clamp_to_logical(p, {100, 200}) == Point{100, 200});
}

TEST_CASE("aspect mode names", "[render][scaling]") {
    CHECK(openmoo2::render::to_string(AspectMode::native) == "native");
    CHECK(openmoo2::render::to_string(AspectMode::fit) == "fit");
}

TEST_CASE("wide mode: crisp whole numbers where they cover the window, sharp scaling otherwise", "[render][scaling]") {
    using openmoo2::render::widescreen_canvas_width;
    struct Row {
        Size window;
        bool fill;
        Size stage;
        std::int32_t scale;  // 0 = sharp
        std::int32_t canvas;
    };
    const Row r = GENERATE(Row{{640, 480}, false, {640, 480}, 1, 640}, Row{{854, 480}, false, {854, 480}, 1, 854},
                           Row{{1920, 1080}, false, {960, 540}, 2, 960}, Row{{1920, 1080}, true, {854, 480}, 0, 854},
                           Row{{2560, 1440}, false, {854, 480}, 3, 854}, Row{{2560, 1440}, true, {854, 480}, 3, 854},
                           Row{{3840, 2160}, false, {960, 540}, 4, 960}, Row{{3440, 1440}, false, {1148, 480}, 3, 1148},
                           Row{{2560, 1080}, false, {1280, 540}, 2, 1280}, Row{{1920, 1200}, false, {960, 600}, 2, 960},
                           Row{{1920, 1200}, true, {768, 480}, 0, 768}, Row{{1366, 768}, false, {854, 480}, 0, 854},
                           Row{{1280, 960}, false, {640, 480}, 2, 640}, Row{{5120, 1440}, false, {1708, 480}, 3, 1280},
                           Row{{1280, 1024}, false, {640, 512}, 2, 640}, Row{{800, 1200}, false, {640, 960}, 0, 640},
                           Row{{400, 300}, false, {640, 480}, 0, 640});
    const Presentation p = compute_presentation(r.window, {.mode = AspectMode::wide, .fill = r.fill});
    CAPTURE(r.window.w, r.window.h, r.fill);
    CHECK(p.logical == r.stage);
    CHECK(p.scale == r.scale);
    CHECK(p.sharp == (r.scale == 0));
    CHECK_FALSE(p.smooth);
    CHECK(widescreen_canvas_width(p.logical) == r.canvas);
    // The stage covers the whole window: no bars that nobody draws.
    CHECK(p.dest.x <= 0);
    CHECK(p.dest.y <= 0);
    CHECK(p.dest.x + p.dest.w >= r.window.w);
    CHECK(p.dest.y + p.dest.h >= r.window.h);
}

TEST_CASE("wide mode: every window of the table in docs/design/tall-screens.md", "[render][scaling][tall]") {
    struct Row {
        Size window;
        std::int32_t scale;  // 0 = softened, 480 rows
        Size canvas;
    };
    const Row r =
        GENERATE(Row{{1680, 1050}, 2, {840, 526}}, Row{{1920, 1080}, 2, {960, 540}}, Row{{1920, 1200}, 2, {960, 600}},
                 Row{{2560, 1080}, 2, {1280, 540}}, Row{{2560, 1440}, 3, {854, 480}}, Row{{2560, 1600}, 3, {854, 534}},
                 Row{{2880, 1800}, 3, {960, 600}}, Row{{3440, 1440}, 3, {1148, 480}}, Row{{3840, 1600}, 3, {1280, 534}},
                 Row{{3840, 2160}, 4, {960, 540}}, Row{{5120, 2160}, 4, {1280, 540}}, Row{{1280, 720}, 0, {854, 480}},
                 Row{{1366, 768}, 0, {854, 480}}, Row{{1600, 900}, 0, {854, 480}});
    CAPTURE(r.window.w, r.window.h);
    const Presentation p = compute_presentation(r.window, {.mode = AspectMode::wide});
    CHECK(p.scale == r.scale);
    CHECK(p.sharp == (r.scale == 0));
    CHECK(Size{render::widescreen_canvas_width(p.logical), render::widescreen_canvas_height(p.logical)} == r.canvas);
    // At most one dot is cut off at an edge, and nothing stays empty.
    const std::int32_t dot = (r.window.h + 479) / 480;
    CHECK((p.dest.x <= 0 && p.dest.x > -dot));
    CHECK((p.dest.y <= 0 && p.dest.y > -dot));
    CHECK(p.dest.x + p.dest.w >= r.window.w);
    CHECK(p.dest.y + p.dest.h >= r.window.h);
    // `fill`: always 480 rows as high as the window.
    const Presentation filled = compute_presentation(r.window, {.mode = AspectMode::wide, .fill = true});
    CHECK(filled.logical.h == 480);
    CHECK(filled.dest.h == r.window.h);
}

TEST_CASE("wide mode: no window gets more rows than allowed, or a softer picture than the 480 rows need",
          "[render][scaling][tall]") {
    for (std::int32_t w = 320; w <= 5200; w += 40) {
        for (std::int32_t h = 240; h <= 2200; h += 7) {
            CAPTURE(w, h);
            const Presentation p = compute_presentation({w, h}, {.mode = AspectMode::wide});
            const Presentation filled = compute_presentation({w, h}, {.mode = AspectMode::wide, .fill = true});
            if (w * 3 >= h * 4) {
                REQUIRE(p.logical.h <= 480 + render::kMaxAddedRows);
            }
            if (p.scale == 0) {
                REQUIRE(p == filled);
                const std::int32_t k = std::min(w / 640, h / 480);
                REQUIRE((k == 0 || (h + k - 1) / k > 480 + render::kMaxAddedRows));
            }
        }
    }
}

TEST_CASE("picture size: the steps of every window of the table in docs/design/tall-screens.md (#454)",
          "[render][scaling][picture-size]") {
    using render::PictureSteps;
    struct Row {
        Size window;
        PictureSteps steps;
    };
    const Row r = GENERATE(Row{{1280, 720}, {1, 1}}, Row{{1366, 768}, {1, 1}}, Row{{1920, 1080}, {1, 2}},
                           Row{{1920, 1200}, {1, 2}}, Row{{2560, 1080}, {1, 2}}, Row{{2560, 1440}, {2, 3}},
                           Row{{3440, 1440}, {2, 3}}, Row{{3840, 2160}, {2, 4}}, Row{{5120, 2160}, {2, 4}},
                           Row{{5120, 2880}, {3, 6}}, Row{{640, 480}, {1, 1}}, Row{{639, 480}, {0, 0}},
                           Row{{0, 0}, {0, 0}}, Row{{20000, 480}, {0, 0}});
    CAPTURE(r.window.w, r.window.h);
    CHECK(render::picture_steps(r.window) == r.steps);
    const Presentation automatic = compute_presentation(r.window, {.mode = AspectMode::wide});
    CHECK_FALSE(automatic.chosen);
    for (std::int32_t k = std::max(r.steps.smallest, 1); k <= r.steps.largest; ++k) {
        const Presentation p = compute_presentation(r.window, {.mode = AspectMode::wide, .zoom = k});
        CAPTURE(k);
        CHECK(p.chosen == (k != automatic.scale));  // else it is the automatic one
        CHECK((p.chosen || p == automatic));
        CHECK(p.scale == k);
        CHECK_FALSE(p.sharp);
        CHECK(p.logical.w % 2 == 0);
        CHECK(p.logical.w >= 640);
        CHECK(p.logical.h >= 480);
        CHECK(std::int64_t{p.logical.w} * p.logical.h <= render::kMostChosenDots);
        CHECK(p.dest.w == p.logical.w * k);
        CHECK(p.dest.h == p.logical.h * k);
        // The window is covered, and less than one dot is cut off at an edge.
        CHECK((p.dest.x <= 0 && p.dest.x > -k && p.dest.x + p.dest.w >= r.window.w));
        CHECK((p.dest.y <= 0 && p.dest.y > -k && p.dest.y + p.dest.h >= r.window.h));
        CHECK(render::scale_in_tenths(p) == 10 * k);
    }
    // Beyond the largest: automatic. Below the smallest: that one.
    CHECK(compute_presentation(r.window, {.mode = AspectMode::wide, .zoom = r.steps.largest + 1}) == automatic);
    if (r.steps.smallest > 1) {
        CHECK(compute_presentation(r.window, {.mode = AspectMode::wide, .zoom = 1}) ==
              compute_presentation(r.window, {.mode = AspectMode::wide, .zoom = r.steps.smallest}));
    }
    // A step is the same picture with "Fill" (#1117); without one it fills the window as ever.
    CHECK(compute_presentation(r.window, {.mode = AspectMode::wide, .zoom = 0, .fill = true}) ==
          compute_presentation(r.window, {.mode = AspectMode::wide, .fill = true}));
}

TEST_CASE("picture size: how large an automatic picture is, in tenths (#454)", "[render][scaling][picture-size]") {
    const auto tenths = [](Size window) {
        return render::scale_in_tenths(compute_presentation(window, {.mode = AspectMode::wide}));
    };
    CHECK(tenths({1280, 720}) == 15);
    CHECK(tenths({1366, 768}) == 16);
    CHECK(tenths({1600, 900}) == 19);
    CHECK(tenths({1920, 1080}) == 20);
    CHECK(tenths({320, 240}) == 5);
    CHECK(render::scale_in_tenths({}) == 0);
}

// The rule of the automatic size as docs/design/tall-screens.md and widescreen.md word it, written once more: the size
// a player who chooses nothing had before there was a choice.
TEST_CASE("picture size: automatic is the size of before in every window (#454)", "[render][scaling][picture-size]") {
    const auto up = [](std::int32_t v, std::int32_t k) {
        const std::int32_t n = (v + k - 1) / k;
        return n + n % 2;
    };
    for (std::int32_t w = 640; w <= 5200; w += 40) {
        for (std::int32_t h = 480; h <= 2900; h += 20) {
            const std::int32_t k = std::min(w / 640, h / 480);
            const bool landscape = w * 480 >= h * 640;
            const std::int32_t covered = k * (landscape ? 480 : 640);
            const bool whole = up(h, k) <= 600 || covered * 8 >= (landscape ? h : w) * 7;
            const Presentation p = compute_presentation({w, h}, {.mode = AspectMode::wide});
            CAPTURE(w, h, k);
            REQUIRE_FALSE(p.chosen);
            REQUIRE(p.scale == (whole ? k : 0));
            const Size stage = whole       ? Size{up(w, k), up(h, k)}
                               : landscape ? Size{std::max(up(w * 480, h), 640), 480}
                                           : Size{640, std::max(up(h * 640, w), 480)};
            REQUIRE(p.logical == stage);
        }
    }
}

TEST_CASE("wide mode: every window size gives an even canvas and maps clicks back", "[render][scaling]") {
    using openmoo2::render::logical_to_window;
    using openmoo2::render::widescreen_canvas_width;
    using openmoo2::render::window_to_logical;
    for (std::int32_t w = 640; w <= 4000; w += 37) {
        for (std::int32_t h = 480; h <= 2200; h += 53) {
            const Presentation p = compute_presentation({w, h}, {.mode = AspectMode::wide});
            const std::int32_t canvas = widescreen_canvas_width(p.logical);
            CAPTURE(w, h);
            REQUIRE(p.logical.w % 2 == 0);
            REQUIRE(p.logical.h % 2 == 0);
            REQUIRE(p.logical.h >= 480);
            REQUIRE(canvas >= 640);
            REQUIRE(canvas <= p.logical.w);
            for (const Point at : {Point{0, 0}, Point{p.logical.w / 2, p.logical.h / 2}, Point{333, 111}}) {
                REQUIRE(window_to_logical(p, logical_to_window(p, at)) == at);
            }
        }
    }
    CHECK(compute_presentation({0, 0}, {.mode = AspectMode::wide}).logical == Size{640, 480});
    CHECK(widescreen_canvas_width({100, 100}) == 640);
    CHECK(openmoo2::render::widescreen_canvas_height({100, 100}) == 480);
    CHECK(openmoo2::render::widescreen_canvas_height({960, 525}) == 525);
}

TEST_CASE("wide mode: a very flat or very high window keeps black beside a stage of the longest size (#1272)",
          "[render][scaling]") {
    for (const Size window :
         {Size{9000, 240}, Size{11520, 200}, Size{30000, 480}, Size{100000, 500}, Size{320, 9000}, Size{640, 30000}}) {
        for (const std::int32_t zoom : {0, 1}) {
            CAPTURE(window.w, window.h, zoom);
            const Presentation p = compute_presentation(window, {.mode = AspectMode::wide, .zoom = zoom});
            CHECK(p.logical.w <= render::kLongestStage);
            CHECK(p.logical.h <= render::kLongestStage);
            CHECK(std::max(p.logical.w, p.logical.h) == render::kLongestStage);
            // In the middle, and a click still hits what is seen.
            CHECK(std::abs(2 * p.dest.x + p.dest.w - window.w) <= 1);
            CHECK(std::abs(2 * p.dest.y + p.dest.h - window.h) <= 1);
            const Point middle{p.logical.w / 2, p.logical.h / 2};
            const Point there = render::window_to_logical(p, render::logical_to_window(p, middle));
            CHECK(std::abs(there.x - middle.x) <= 2);
            CHECK(std::abs(there.y - middle.y) <= 2);
        }
    }
    // Three large monitors side by side are far from it.
    CHECK(compute_presentation({11520, 2160}, {.mode = AspectMode::wide}).logical.w == 2880);
}

TEST_CASE("a chosen resolution is laid out at its size and enlarged once", "[render][display]") {
    using render::present_at;
    const render::ScalingSettings fixed{.mode = render::AspectMode::fixed};
    const render::ScalingSettings wide{.mode = render::AspectMode::wide};
    // Nothing chosen, or the screen's own: as always.
    CHECK(present_at({}, {2560, 1440}, wide) == render::compute_presentation({2560, 1440}, wide));
    CHECK(present_at({2560, 1440}, {2560, 1440}, wide) == render::compute_presentation({2560, 1440}, wide));
    // Exactly twice: whole dots.
    const render::Presentation twice = present_at({1280, 960}, {2560, 1920}, fixed);
    CHECK(twice.dest == render::Rect{0, 0, 2560, 1920});
    CHECK(twice.scale == 4);
    CHECK_FALSE(twice.sharp);
    // 4:3 on 16:9: bars at the sides, the edges of the dots stay sharp.
    const render::Presentation bars = present_at({1024, 768}, {1920, 1080}, fixed);
    CHECK(bars.logical == render::Size{640, 480});
    CHECK(bars.dest.x > 240);
    CHECK(bars.dest.w == 900);
    CHECK(bars.scale == 0);
    CHECK(bars.sharp);
    // The mouse still finds the corners of the picture.
    CHECK(render::window_to_logical(bars, {bars.dest.x, bars.dest.y}) == render::Point{0, 0});
    CHECK(render::window_to_logical(bars, {bars.dest.x + bars.dest.w - 1, bars.dest.y + bars.dest.h - 1}) ==
          render::Point{639, 479});
    for (const render::Size chosen : {render::Size{1920, 1080}, {1280, 720}, {800, 600}, {640, 480}, {1080, 1920}}) {
        const render::Presentation p = present_at(chosen, {3440, 1440}, wide);
        const render::Presentation at_size = render::compute_presentation(chosen, wide);
        CHECK(p.logical == at_size.logical);
        CHECK(p.dest.w > 0);
        CHECK(p.dest.h <= 1440 + (2 * 1440 / chosen.h) * 2);
    }
}
