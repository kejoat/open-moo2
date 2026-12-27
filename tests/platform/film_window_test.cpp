// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Films in the window (#520): headless with SDL's software renderer, and by hand the cost per picture in a window that
// is never shown.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/app/src/film_stage.hpp"
#include "card.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"
#include "openmoo2/render/film.hpp"

using namespace openmoo2;

namespace {

// A picture of one colour.
render::Rgba32Image flat(render::Size size, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    render::Rgba32Image p{.size = size, .bytes = {}};
    for (int i = 0; i < size.w * size.h; ++i) {
        p.bytes.insert(p.bytes.end(), {r, g, b, 255});
    }
    return p;
}

// What the window shows after the call.
template <class Present>
render::Rgba32Image shown(platform::Window& window, Present present) {
    render::Rgba32Image got;
    window.grab_next_frame([&got](const render::Rgba32Image& image) { got = image; });
    present();
    return got;
}

std::vector<int> colour(const render::Rgba32Image& p, int x, int y) {
    const std::size_t at = (static_cast<std::size_t>(y) * p.pitch()) + (static_cast<std::size_t>(x) * 4);
    return {p.bytes[at], p.bytes[at + 1], p.bytes[at + 2]};
}

}  // namespace

TEST_CASE("a film touches the sides of the window, black above and below, and changes with its picture",
          "[platform][film]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {900, 700}, .resizable = true, .vsync = false});
    const render::Size out = window.output_size();
    REQUIRE(out == render::Size{900, 700});
    const render::Rect place = render::film_place({48, 16}, out);
    CHECK(place == render::Rect{0, 200, 900, 300});
    const std::vector<int> black{0, 0, 0};
    const std::vector<int> red{200, 10, 20};
    const std::vector<int> blue{10, 20, 200};
    const render::Rgba32Image first = flat({192, 64}, 200, 10, 20);
    const render::Rgba32Image second = flat({192, 64}, 10, 20, 200);

    const auto a = shown(window, [&] { window.present_film(&first, place, true); });
    REQUIRE(a.size == out);
    for (const render::Point p : {render::Point{0, 200}, {899, 200}, {0, 499}, {899, 499}, {450, 350}}) {
        CAPTURE(p.x, p.y);
        CHECK(colour(a, p.x, p.y) == red);
    }
    CHECK(colour(a, 450, 199) == black);
    CHECK(colour(a, 450, 500) == black);
    // The same picture is not uploaded again; a new one is; without a picture the window is black.
    CHECK(shown(window, [&] { window.present_film(&first, place, false); }).bytes == a.bytes);
    CHECK(colour(shown(window, [&] { window.present_film(&second, place, true); }), 450, 350) == blue);
    CHECK(colour(shown(window, [&] { window.present_film(nullptr, {}, false); }), 450, 350) == black);
}

TEST_CASE("the look of an old monitor lies over a film as over a full screen", "[platform][film][monitor][card]") {
    if (content::environment_variable("SDL_VIDEO_DRIVER") == "offscreen") {
        REQUIRE_FALSE(test::card_required());
        SKIP("no graphics card in this run");
    }
    platform::Platform platform({.app_name = "openmoo2-test"});
    platform::Window window(
        {.title = "test", .size = {1920, 1440}, .resizable = false, .vsync = false, .hidden = true});
    if (window.output_size() != render::Size{1920, 1440}) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no hidden window of the wanted size here");
    }
    const render::Rgba32Image grey = flat({1920, 640}, 128, 128, 128);
    const render::Rect place = render::film_place({480, 160}, window.output_size());
    window.set_monitor_look({.scanlines = 60});
    if (window.monitor_state() == platform::MonitorState::unavailable) {
        REQUIRE_FALSE(test::card_required());
        SKIP("no graphics card with shaders here");
    }
    const auto film = shown(window, [&] { window.present_film(&grey, place, true); });
    REQUIRE(film.size == render::Size{1920, 1440});
    // Lines three window pixels apart: those of a 480 row screen, not of the film's 160 rows.
    CHECK(colour(film, 960, 721)[0] > colour(film, 960, 720)[0] + 20);
    CHECK(colour(film, 960, 724)[0] > colour(film, 960, 723)[0] + 20);
    CHECK(colour(film, 960, 300)[0] == 0);
}

// The cost per picture of a film, by hand: `[film-bench]`, for the renderer without a card SDL_RENDER_DRIVER=software.
TEST_CASE("cost per picture of a film", "[.][film-bench]") {
    platform::Platform platform({.app_name = "openmoo2-test"});
    const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
    using Clock = std::chrono::steady_clock;
    formats::Palette palette{};
    for (std::size_t i = 0; i < palette.colors.size(); ++i) {
        palette.colors[i] = {static_cast<std::uint8_t>(i), static_cast<std::uint8_t>(255 - i), 90};
    }
    for (const render::Size size : {render::Size{1920, 1080}, {3440, 1440}, {5120, 2160}}) {
        platform::Window window({.title = "test", .size = size, .resizable = false, .vsync = false, .hidden = true});
        const bool look = content::environment_variable("OPENMOO2_FILM_LOOK") == "strong";
        window.set_monitor_look(look ? kMonitorStrong : MonitorValues{});
        for (const render::Size film : {render::Size{480, 160}, {640, 480}}) {
            std::vector<std::uint8_t> pixels(static_cast<std::size_t>(film.w) * static_cast<std::size_t>(film.h));
            for (std::size_t i = 0; i < pixels.size(); ++i) {
                pixels[i] = static_cast<std::uint8_t>((i * 7) + (i / 480));
            }
            app::FilmStage stage;
            constexpr int kPictures = 300;
            std::vector<double> make;
            std::vector<double> show;
            std::vector<double> again;
            for (int i = 0; i < kPictures; ++i) {
                const auto t0 = Clock::now();
                const auto s = stage.compose(
                    {.size = film, .pixels = pixels, .palette = &palette, .number = static_cast<std::uint64_t>(i) + 1},
                    window.output_size());
                const auto t1 = Clock::now();
                window.present_film(s.picture, s.place, true);
                const auto t2 = Clock::now();
                window.present_film(s.picture, s.place, false);
                const auto t3 = Clock::now();
                make.push_back(ms(t0, t1));
                show.push_back(ms(t1, t2));
                again.push_back(ms(t2, t3));
            }
            const auto line = [](const char* what, std::vector<double>& v) {
                std::ranges::sort(v);
                std::cout << ", " << what << " median " << v[v.size() / 2] << " / 99 % " << v[v.size() * 99 / 100];
            };
            std::cout << film.w << "x" << film.h << " in " << window.output_size().w << "x" << window.output_size().h
                      << ", " << window.renderer_name() << (look ? ", old monitor strong" : "") << " [ms]";
            line("enlarge", make);
            line("upload and show", show);
            line("show again", again);
            std::cout << std::endl;
        }
    }
}
