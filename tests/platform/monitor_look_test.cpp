// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The look of an old monitor (#307) on a real graphics card, in a window that is never shown. Skipped where there is no
// desktop or no card that can do it, so in every ctest run: how to start these cases, see card.hpp.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>

#include "card.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/framebuffer.hpp"

using namespace openmoo2;

namespace {

// A 640x480 canvas in a window three times as large.
constexpr render::Size kCanvas{640, 480};
constexpr render::Size kWindow{1920, 1440};  // three window pixels for each of the canvas: everything is drawn

// A picture of one grey level, and the red value of one of its pixels.
render::Rgba32Image flat(std::uint8_t level) {
    render::Rgba32Image picture{.size = kCanvas, .bytes = {}};
    picture.bytes.assign(static_cast<std::size_t>(kCanvas.w) * static_cast<std::size_t>(kCanvas.h) * 4, level);
    for (std::size_t i = 3; i < picture.bytes.size(); i += 4) {
        picture.bytes[i] = 255;
    }
    return picture;
}

int red_at(const render::Rgba32Image& picture, int x, int y) {
    return picture.bytes[((static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.size.w)) +
                          static_cast<std::size_t>(x)) *
                         4];
}

// Presents a picture with the monitor look and reads the window back.
render::Rgba32Image shown(platform::Window& window, const render::Rgba32Image& picture, int curve_expected) {
    render::Presentation p{.logical = kCanvas, .dest = {0, 0, kWindow.w, kWindow.h}, .scale = 3};
    p.curve = window.layout({.mode = render::AspectMode::fixed}).curve;
    CHECK(p.curve == curve_expected);
    render::Rgba32Image got;
    window.grab_next_frame([&got](const render::Rgba32Image& image) { got = image; });
    window.present(picture, p);
    return got;
}

// A platform with a window, or nothing where no video driver draws.
struct Rig {
    std::unique_ptr<platform::Platform> platform;
    std::unique_ptr<platform::Window> window;
};

Rig open_rig() {
    Rig rig;
    if (content::environment_variable("SDL_VIDEO_DRIVER") == "offscreen") {
        return rig;  // no card is used there, and the system's OpenGL library leaks when it is only tried
    }
    try {
        rig.platform = std::make_unique<platform::Platform>(platform::InitOptions{.app_name = "openmoo2-test"});
        rig.window = std::make_unique<platform::Window>(platform::WindowOptions{
            .title = "test", .size = kWindow, .resizable = false, .vsync = false, .hidden = true});
    } catch (const platform::PlatformError& e) {
        std::cerr << "no window here: " << e.what() << '\n';
    }
    return rig;
}

}  // namespace

TEST_CASE("the old monitor look is drawn by the graphics card and can be taken off again",
          "[platform][monitor][card]") {
    const Rig rig = open_rig();
    if (!rig.window || rig.window->output_size() != kWindow) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no hidden window of the wanted size here");
    }
    platform::Window& window = *rig.window;
    const render::Rgba32Image grey = flat(128);
    const render::Rgba32Image plain = shown(window, grey, 0);
    if (plain.size != kWindow) {
        REQUIRE_FALSE(test::card_required());
        SKIP("this renderer cannot read its window back");
    }
    CHECK(red_at(plain, 960, 720) == 128);
    CHECK(window.monitor_state() == platform::MonitorState::off);

    window.set_monitor_look({.scanlines = 60});  // switched on while the window is open
    if (window.monitor_state() == platform::MonitorState::unavailable) {
        CHECK(shown(window, grey, 0).bytes == plain.bytes);  // never a black picture
        REQUIRE_FALSE(test::card_required());
        SKIP("no graphics card with shaders here");
    }
    const render::Rgba32Image lines = shown(window, grey, 0);
    REQUIRE(lines.size == kWindow);
    CHECK(window.monitor_state() == platform::MonitorState::on);
    CHECK(red_at(lines, 960, 721) > red_at(lines, 960, 720) + 20);  // middle of a row against its edge

    window.set_monitor_look({.stripes = 100});
    const render::Rgba32Image stripes = shown(window, grey, 0);
    CHECK(red_at(stripes, 960, 720) > red_at(stripes, 961, 720) + 20);

    window.set_monitor_look({.corners = 100});
    const render::Rgba32Image corners = shown(window, grey, 0);
    CHECK(red_at(corners, 960, 720) > red_at(corners, 4, 4) + 40);

    // Glow: a bright square lights up the dark beside it.
    render::Rgba32Image square = flat(0);
    for (int y = 220; y < 260; ++y) {
        std::fill_n(square.bytes.begin() + (((y * 640) + 300) * 4), 40 * 4, std::uint8_t{255});
    }
    window.set_monitor_look({.glow = 100});
    const render::Rgba32Image glow = shown(window, square, 0);
    CHECK(red_at(glow, (340 * 3) + 4, 720) > 2);  // black without the glow

    window.set_monitor_look({});
    CHECK(window.monitor_state() == platform::MonitorState::off);
    CHECK(shown(window, grey, 0).bytes == plain.bytes);  // off again: the very same picture
}

// The plain renderer of a run without a screen: the tone needs no graphics card.
TEST_CASE("the colour tone multiplies the three colours, for screens and films, and no more (#3008)",
          "[platform][monitor]") {
    const platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kCanvas, .fullscreen = false, .vsync = false, .unseen = true});
    REQUIRE(window.output_size() == kCanvas);
    const render::Rgba32Image light = flat(200);
    const auto colours = [&](bool film) {
        render::Rgba32Image got;
        window.grab_next_frame([&got](const render::Rgba32Image& image) { got = image; });
        if (film) {
            window.present_film(&light, {0, 0, kCanvas.w, kCanvas.h}, true);
        } else {
            window.present(light, {.logical = kCanvas, .dest = {0, 0, kCanvas.w, kCanvas.h}});
        }
        REQUIRE(got.size == kCanvas);
        CHECK(std::equal(got.bytes.begin(), got.bytes.begin() + 4, got.bytes.end() - 4));  // all of the window
        return std::array<int, 3>{got.bytes[0], got.bytes[1], got.bytes[2]};
    };
    const auto near_to = [](std::array<int, 3> is, std::array<int, 3> wanted) {
        return std::equal(is.begin(), is.end(), wanted.begin(), [](int a, int b) { return std::abs(a - b) <= 1; });
    };
    for (const bool film : {false, true}) {
        CAPTURE(film);
        window.set_monitor_look({});
        CHECK(colours(film) == std::array{200, 200, 200});
        window.set_monitor_look({.tone = 50});
        CHECK(near_to(colours(film), {185, 188, 200}));
        window.set_monitor_look({.tone = 100});
        CHECK(near_to(colours(film), {170, 176, 200}));
        CHECK(window.monitor_state() == platform::MonitorState::off);  // no message about the card or the window
    }
    window.set_monitor_look({});
    CHECK(colours(false) == std::array{200, 200, 200});
}

TEST_CASE("the colour tone lies over the other parts of the look, too (#3008)", "[platform][monitor][card]") {
    const Rig rig = open_rig();
    if (!rig.window || rig.window->output_size() != kWindow) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no hidden window of the wanted size here");
    }
    platform::Window& window = *rig.window;
    window.set_monitor_look({.corners = 1, .tone = 100});
    if (window.monitor_state() != platform::MonitorState::on) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no graphics card with shaders here");
    }
    const render::Rgba32Image got = shown(window, flat(200), 0);
    const std::size_t middle = ((static_cast<std::size_t>(720) * kWindow.w) + 960) * 4;
    CHECK(std::abs(got.bytes[middle] - 170) <= 2);
    CHECK(std::abs(got.bytes[middle + 1] - 176) <= 2);
    CHECK(std::abs(got.bytes[middle + 2] - 200) <= 2);
}

TEST_CASE("a click on a curved picture hits what is seen under the pointer", "[platform][monitor][card]") {
    const Rig rig = open_rig();
    if (!rig.window || rig.window->output_size() != kWindow) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no hidden window of the wanted size here");
    }
    platform::Window& window = *rig.window;
    window.set_monitor_look({.curve = 100});
    if (window.monitor_state() != platform::MonitorState::on) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no graphics card with shaders here");
    }
    // Small white squares near the corners and the edges; where the card draws them, the mapping must lead back.
    for (const render::Point spot : {render::Point{40, 30}, {600, 30}, {40, 450}, {600, 450}, {320, 20}, {320, 240}}) {
        render::Rgba32Image picture = flat(0);
        for (int y = spot.y - 2; y <= spot.y + 2; ++y) {
            std::fill_n(picture.bytes.begin() + (((y * 640) + spot.x - 2) * 4), 5 * 4, std::uint8_t{255});
        }
        const render::Rgba32Image got = shown(window, picture, 100);
        REQUIRE(got.size == kWindow);
        std::int64_t sum_x = 0;
        std::int64_t sum_y = 0;
        std::int64_t count = 0;
        for (int y = 0; y < got.size.h; ++y) {
            for (int x = 0; x < got.size.w; ++x) {
                if (red_at(got, x, y) > 128) {
                    sum_x += x;
                    sum_y += y;
                    ++count;
                }
            }
        }
        REQUIRE(count > 50);
        render::Presentation p{.logical = kCanvas, .dest = {0, 0, kWindow.w, kWindow.h}, .scale = 3};
        p.curve = 100;
        const render::Point back = render::window_to_logical(
            p, {static_cast<std::int32_t>(sum_x / count), static_cast<std::int32_t>(sum_y / count)});
        INFO("square at " << spot.x << "," << spot.y << " mapped to " << back.x << "," << back.y);
        CHECK(std::abs(back.x - spot.x) <= 1);
        CHECK(std::abs(back.y - spot.y) <= 1);
    }
}

// The cost per picture: set OPENMOO2_MONITOR_BENCH=1. Every picture is read back once at the end, so the card is done.
TEST_CASE("cost per picture of the old monitor look", "[.][monitor-bench]") {
    const Rig rig = open_rig();
    REQUIRE(rig.window);
    platform::Window& window = *rig.window;
    const render::Rgba32Image grey = flat(128);
    window.set_monitor_look({.glow = 1});
    REQUIRE(window.monitor_state() != platform::MonitorState::unavailable);
    const std::pair<const char*, MonitorValues> looks[] = {
        {"off", {}}, {"light", kMonitorLight}, {"strong", kMonitorStrong}};
    for (const auto& [name, values] : looks) {
        window.set_monitor_look(values);
        const render::Presentation p = window.layout({.mode = render::AspectMode::fixed});
        window.present(grey, p);
        constexpr int kFrames = 600;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < kFrames; ++i) {
            window.present(grey, p);
        }
        window.grab_next_frame([](const render::Rgba32Image&) {});
        window.present(grey, p);
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
        std::cout << name << ": " << static_cast<double>(us.count()) / kFrames / 1000.0 << " ms per picture at "
                  << p.dest.w << "x" << p.dest.h << ", renderer " << window.renderer_name() << '\n';
    }
}
