// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The real window with the game's loop beside it (#2408), without a screen: what the loop hands over is what the window
// shows, and input, size, full screen, a lost driver and errors work from there as they do without.
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <thread>
#include <vector>

#include "../flash_check.hpp"
#include "openmoo2/audio/stream.hpp"
#include "openmoo2/platform/audio_stream.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;
using namespace std::chrono_literals;

namespace {

constexpr render::Size kSize{640, 480};
constexpr render::Presentation kPlain{.logical = kSize, .dest = {0, 0, 640, 480}, .scale = 1};

render::Rgba32Image picture_of(std::uint8_t shade, render::Size size = kSize) {
    render::Rgba32Image out{.size = size, .bytes = {}};
    out.bytes.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4, shade);
    for (std::size_t i = 3; i < out.bytes.size(); i += 4) {
        out.bytes[i] = 255;
    }
    return out;
}

// The shade of the next picture of the window; -1 = it has more than one.
int next_shade(platform::Window& window) {
    std::atomic<int> shade = -2;
    window.grab_next_frame([&](const render::Rgba32Image& shown) {
        int found = shown.bytes.front();
        for (std::size_t i = 0; i < shown.bytes.size(); ++i) {
            found = i % 4 != 3 && shown.bytes[i] != shown.bytes.front() ? -1 : found;
        }
        shade = found;
    });
    for (int n = 0; n < 1000 && shade == -2; ++n) {
        window.await_picture();
    }
    return shade;
}

// Catch2 counts on one thread: what the loop finds is looked at after it.
struct Found {
    std::vector<int> shades;
    std::vector<bool> right;
};

}  // namespace

TEST_CASE("side loop: the window shows what the loop beside it hands over", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    for (const bool vsync : {false, true}) {
        platform::Window window({.title = "test", .size = kSize, .vsync = vsync, .unseen = true});
        Found found;
        window.run_beside([&] {
            found.right.push_back(!window.has_shown());
            for (const std::uint8_t shade : {std::uint8_t{10}, std::uint8_t{20}, std::uint8_t{20}, std::uint8_t{30}}) {
                window.set_screen_name("test");
                window.present(picture_of(shade), kPlain);
                found.shades.push_back(next_shade(window));
            }
            found.right.push_back(window.has_shown());
            // A film and a scene, once more without another picture, black, and a screen again.
            const auto film = picture_of(40, {320, 240});
            window.present_film(&film, {0, 0, 640, 480}, true);
            found.shades.push_back(next_shade(window));
            window.present_film(&film, {0, 0, 640, 480}, false);
            found.shades.push_back(next_shade(window));
            const auto scene = picture_of(50);
            window.present_scene(scene, {0, 0, 640, 480}, true, kPlain);
            found.shades.push_back(next_shade(window));
            window.present_film(nullptr, {}, false);
            found.shades.push_back(next_shade(window));
            window.present(picture_of(30), kPlain);
            found.shades.push_back(next_shade(window));
        });
        CHECK(found.shades == std::vector<int>{10, 20, 20, 30, 40, 40, 50, 0, 30});
        CHECK(found.right == std::vector<bool>{true, true});
    }
}

TEST_CASE("side loop: a large picture goes to the graphics card in parts and is shown whole", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    const render::Size large{2560, 1440};
    platform::Window window({.title = "test", .size = large, .vsync = false, .unseen = true});
    const render::Rect place{0, 0, large.w, large.h};
    const render::Presentation on{.logical = kSize, .dest = place, .scale = 3};
    Found found;
    window.run_beside([&] {
        for (const std::uint8_t shade : {std::uint8_t{10}, std::uint8_t{20}, std::uint8_t{30}}) {
            window.present_scene(picture_of(shade, large), place, true, on);
            // The next one waits until it has been taken, so this one is shown by then.
            window.present_scene(picture_of(shade, large), place, false, on);
            found.shades.push_back(next_shade(window));
        }
        // A screen of the same size between them, and hidden in the middle of the parts.
        window.present(picture_of(90, large), {.logical = large, .dest = place, .scale = 1});
        found.shades.push_back(next_shade(window));
        window.present_scene(picture_of(40, large), place, true, on);
        window.minimise_unseen(true);
        window.await_picture();
        window.minimise_unseen(false);
        for (int n = 0; n < 2; ++n) {
            window.present_scene(picture_of(41, large), place, n == 0, on);
        }
        found.shades.push_back(next_shade(window));
        window.fail_uploads_unseen(1);
        for (int n = 0; n < 2; ++n) {
            window.present_scene(picture_of(42, large), place, n == 0, on);
        }
        found.shades.push_back(next_shade(window));
    });
    CHECK(found.shades == std::vector<int>{10, 20, 30, 90, 41, 42});
}

TEST_CASE("side loop: pictures go on while the loop works", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kSize, .vsync = true, .unseen = true});
    int shade = 0;
    window.run_beside([&] {
        window.present(picture_of(70), kPlain);
        window.await_picture();
        std::atomic<bool> shown = false;
        window.grab_next_frame([&](const render::Rgba32Image& picture) {
            shade = picture.bytes.front();
            shown = true;
        });
        for (int n = 0; n < 500 && !shown; ++n) {  // the loop asks for nothing
            std::this_thread::sleep_for(10ms);
        }
    });
    CHECK(shade == 70);
}

TEST_CASE("side loop: input, size and full screen reach the loop beside the window", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kSize, .vsync = false, .unseen = true});
    std::vector<platform::EventType> types;
    std::vector<render::Point> places;
    Found found;
    window.run_beside([&] {
        (void)window.poll_events();
        window.click_unseen({30, 40});
        window.press_unseen('a', 0, false);
        for (const platform::Event& e : window.poll_events()) {
            types.push_back(e.type);
            if (e.type == platform::EventType::mouse_down) {
                places.push_back(e.pos);
            }
        }
        window.resize_unseen({1280, 720});
        (void)window.poll_events();
        found.right.push_back(window.output_size() == render::Size{1280, 720});
        found.right.push_back(window.display().window_size() == render::Size{1280, 720});
        window.press_unseen(platform::keys::f11, 0, false);
        (void)window.poll_events();
        found.right.push_back(window.display().full_screen());
        window.display().set_full_screen(false);
        (void)window.poll_events();
        found.right.push_back(!window.display().full_screen());
        window.minimise_unseen(true);
        found.right.push_back(window.unseen());
        window.rest();
        window.present(picture_of(5), kPlain);  // nobody sees it, and nothing waits for ever
        window.present(picture_of(6), kPlain);
        window.minimise_unseen(false);
        found.right.push_back(!window.unseen());
        window.copy_text("words");
        found.right.push_back(window.copied_text(100) == "words");
    });
    CHECK(types == std::vector{platform::EventType::mouse_move, platform::EventType::mouse_down,
                               platform::EventType::mouse_up, platform::EventType::key_down});
    CHECK(places == std::vector{render::Point{30, 40}});
    CHECK(found.right == std::vector<bool>(7, true));
}

TEST_CASE("side loop: a lost driver and errors beside the window", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kSize, .vsync = false, .unseen = true});
    int shade = 0;
    int after_rest = 0;
    window.run_beside([&] {
        window.present(picture_of(10), kPlain);
        window.await_picture();
        window.fail_uploads_unseen(2);
        window.present(picture_of(20), kPlain);  // the window makes everything anew by itself
        shade = next_shade(window);
        window.minimise_unseen(true);
        window.present(picture_of(25), kPlain);
        window.await_picture();
        window.minimise_unseen(false);
        window.present(picture_of(25), kPlain);  // the same picture, but the window has never got it
        after_rest = next_shade(window);
    });
    CHECK(shade == 20);
    CHECK(after_rest == 25);

    CHECK_THROWS_AS(window.run_beside([] { throw std::out_of_range("the game"); }), std::out_of_range);
    CHECK_THROWS_AS(window.run_beside([&] {
        window.fail_uploads_unseen(1000);
        for (std::uint8_t n = 0;; ++n) {
            window.present(picture_of(n), kPlain);
        }
    }),
                    platform::PlatformError);
    window.fail_uploads_unseen(0);
    CHECK_NOTHROW(window.present(picture_of(1), kPlain));  // without a loop as before
}

TEST_CASE("side loop: another size of the window shows nothing dark before the game has laid out its picture",
          "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    for (const bool scene : {false, true}) {
        CAPTURE(scene);
        platform::Window window({.title = "test", .size = kSize, .vsync = false, .unseen = true, .refresh = 60});
        test::FlashCheck check(60);
        std::vector<int> shades;
        std::vector<render::Size> sizes;
        window.watch_unseen([&](const render::Rgba32Image& shown) {
            check.add(shown.bytes.data(), shown.size.w, shown.size.h, 4);
            sizes.push_back(shown.size);
        });
        const std::vector<render::Size> steps{{1280, 960}, {640, 480}, {1600, 700}, {500, 900}};
        window.run_beside([&] {
            const auto give = [&](render::Size size) {
                if (scene) {
                    window.present_scene(picture_of(120, size), {0, 0, size.w, size.h}, true,
                                         {.logical = kSize, .dest = {0, 0, size.w, size.h}, .scale = 0});
                } else {
                    window.present(picture_of(120), {.logical = kSize, .dest = {0, 0, size.w, size.h}, .scale = 0});
                }
            };
            give(kSize);
            for (const render::Size step : steps) {
                for (int n = 0; n < 8; ++n) {
                    window.await_picture();
                }
                window.resize_unseen(step);
                shades.push_back(next_shade(window));  // the game still works on the new size
                (void)window.poll_events();
                give(window.output_size());
                shades.push_back(next_shade(window));
            }
        });
        CHECK(shades == std::vector<int>(2 * steps.size(), 120));
        CHECK(check.blink() < 0.001);
        CHECK(check.worst() == 0);
        CHECK(std::ranges::count(sizes, render::Size{1600, 700}) > 0);
    }
}

TEST_CASE("side loop: the window's edge is dragged while the system keeps the program", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kSize, .vsync = false, .unseen = true});
    std::vector<int> corners;
    std::size_t before = 0;
    std::size_t during = 0;
    window.run_beside([&] {
        window.present(picture_of(80), kPlain);
        window.await_picture();
        window.watch_unseen(
            [&](const render::Rgba32Image& shown) { corners.push_back(shown.bytes[shown.bytes.size() - 4]); });
        window.on_window_thread([&] {  // the program does not come out of the system's loop here
            window.resize_unseen({1000, 700});
            before = corners.size();
            SDL_Event e{};
            e.type = SDL_EVENT_WINDOW_EXPOSED;
            e.window.windowID = SDL_GetWindowID(static_cast<SDL_Window*>(window.native_handle()));
            e.window.data1 = 1;
            SDL_PushEvent(&e);
            during = corners.size();
        });
    });
    CHECK(during == before + 1);
    CHECK(std::ranges::count(corners, 80) == std::ssize(corners));
}

TEST_CASE("side loop: a reset or lost driver gives the picture back while the loop works", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    for (const bool scene : {false, true}) {
        platform::Window window({.title = "test", .size = kSize, .vsync = false, .unseen = true});
        std::vector<int> shades;
        std::vector<int> renderers;
        window.run_beside([&] {
            if (scene) {
                window.present_scene(picture_of(60), {0, 0, kSize.w, kSize.h}, true, kPlain);
            } else {
                window.present(picture_of(60), kPlain);
            }
            shades.push_back(next_shade(window));
            renderers.push_back(window.renderers_unseen());
            for (const auto what : {SDL_EVENT_RENDER_DEVICE_RESET, SDL_EVENT_RENDER_DEVICE_LOST}) {
                window.on_window_thread([&] {
                    SDL_Event e{};
                    e.type = what;
                    e.render.windowID = SDL_GetWindowID(static_cast<SDL_Window*>(window.native_handle()));
                    SDL_PushEvent(&e);
                });
                window.await_picture();
                shades.push_back(next_shade(window));  // no new picture comes, and nobody asks for events
                renderers.push_back(window.renderers_unseen());
            }
        });
        CHECK(shades == std::vector<int>{60, 60, 60});
        CHECK(renderers[1] == renderers[0]);
        CHECK(renderers[2] == renderers[0] + 1);
    }
}

TEST_CASE("side loop: every step of a fade is seen, also of a picture that is sent in parts", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    const render::Size large{2560, 1440};
    platform::Window window({.title = "test", .size = large, .vsync = false, .unseen = true, .refresh = 60});
    const auto picture = picture_of(200, large);
    const render::Rect place{0, 0, large.w, large.h};
    const render::Presentation on{.logical = kSize, .dest = place, .scale = 0};
    std::vector<int> lights;
    window.run_beside([&] {
        window.present_scene(picture, place, true, on, 1);
        window.present_scene(picture, place, false, on, 1);  // waits until the first one has been sent
        window.watch_unseen([&](const render::Rgba32Image& shown) {
            if (lights.empty() || lights.back() != shown.bytes.front()) {
                lights.push_back(shown.bytes.front());
            }
        });
        for (int level = 2; level <= 10; ++level) {
            window.present_scene(picture, place, false, on, level);
            window.await_picture();
        }
        window.await_picture();
        window.await_picture();
    });
    REQUIRE(lights.size() == 10);
    for (int level = 1; level <= 10; ++level) {  // as render::dim, one more or less by rounding
        const int as_dimmed = (200 * ((level * 256) / 10)) >> 8;
        CHECK(std::abs(lights[static_cast<std::size_t>(level - 1)] - as_dimmed) <= 1);
    }
}

TEST_CASE("side loop: a first picture that takes long says nothing about the pace", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kSize, .vsync = true, .unseen = true, .refresh = 240});
    bool clock = true;
    window.run_beside([&] {
        std::this_thread::sleep_for(400ms);
        clock = window.paced_by_clock_unseen();
        window.present(picture_of(1), kPlain);
    });
    CHECK_FALSE(clock);
}

TEST_CASE("side loop: the sound starts and stops beside the window, and a second loop runs", "[platform][side_loop]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = kSize, .vsync = false, .unseen = true});
    for (int run = 0; run < 2; ++run) {
        int shade = 0;
        window.run_beside([&] {
            const platform::SoundOutput sound;
            for (int n = 0; n < 40; ++n) {
                const auto sink = sound.stream();  // the first user starts the sound, the last one stops it
                (void)sink->open({.rate = 22050, .channels = 1});
                window.present(picture_of(static_cast<std::uint8_t>(n)), kPlain);
            }
            shade = next_shade(window);
        });
        CHECK(shade == 39);
    }
}
