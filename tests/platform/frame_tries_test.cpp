// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A graphics driver that is reset while the program runs: what is made anew, how often and with which pauses; and the
// window, headless, with uploads that fail as after such a reset.
#include "openmoo2/platform/frame_tries.hpp"

#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include "openmoo2/platform/platform.hpp"
#include "openmoo2/platform/window.hpp"

using namespace openmoo2;
using platform::Renewal;

namespace {

// A graphics card whose next uploads fail.
struct MadeUpCard {
    int failing = 0;
    int failing_renewals = 0;
    int draws = 0;
    std::vector<Renewal> renewed{};
    std::chrono::milliseconds waited{0};

    void show() {
        platform::draw_with_tries(
            [this] {
                ++draws;
                if (failing > 0) {
                    --failing;
                    throw platform::PlatformError("upload", "gone", "the upload failed");
                }
            },
            [this](Renewal what) {
                renewed.push_back(what);
                if (what == Renewal::renderer && failing_renewals > 0) {
                    --failing_renewals;
                    throw platform::PlatformError("renderer", "gone", "no renderer yet");
                }
            },
            [this](std::chrono::milliseconds wait) { waited += wait; });
    }
};

// A picture of one colour, and the window's pixel in the middle after a frame of it.
render::Rgba32Image flat(render::Size size, std::uint8_t red) {
    render::Rgba32Image p{.size = size, .bytes = {}};
    for (int i = 0; i < size.w * size.h; ++i) {
        p.bytes.insert(p.bytes.end(), {red, 20, 30, 255});
    }
    return p;
}

template <class Present>
int middle_red(platform::Window& window, Present present) {
    render::Rgba32Image got;
    window.grab_next_frame([&got](const render::Rgba32Image& image) { got = image; });
    present();
    REQUIRE_FALSE(got.bytes.empty());
    const auto x = static_cast<std::size_t>(got.size.w / 2);
    return got.bytes[(static_cast<std::size_t>(got.size.h / 2) * got.pitch()) + (x * 4)];
}

}  // namespace

TEST_CASE("a frame that fails is drawn again: first with new textures, then with a new renderer", "[platform]") {
    const std::size_t tries = platform::kFramePauses.size() + 1;
    MadeUpCard card;
    SECTION("nothing is wrong: nothing is made anew") {
        card.show();
        CHECK(card.draws == 1);
        CHECK(card.renewed.empty());
        CHECK(card.waited.count() == 0);
    }
    SECTION("a reset the driver got over costs no pause") {
        card.failing = 1;
        card.show();
        CHECK(card.renewed == std::vector{Renewal::pictures});
        CHECK(card.waited.count() == 0);
    }
    SECTION("the device is gone for a while, also for the first new renderer") {
        card.failing = 2;
        card.failing_renewals = 1;
        card.show();
        CHECK(card.renewed == std::vector{Renewal::pictures, Renewal::renderer, Renewal::renderer});
        CHECK(card.draws == 3);
        CHECK(card.waited == platform::kFramePauses[1] + platform::kFramePauses[2]);
    }
    SECTION("the last try succeeds") {
        card.failing = static_cast<int>(tries) - 1;
        CHECK_NOTHROW(card.show());
        CHECK(card.draws == static_cast<int>(tries));
    }
    SECTION("it never comes back: the error reaches the caller") {
        card.failing = 1000;
        CHECK_THROWS_AS(card.show(), platform::PlatformError);
        CHECK(card.draws == static_cast<int>(tries));
        CHECK(card.waited <= std::chrono::seconds(3));  // the game is saved soon after
    }
}

TEST_CASE("only a failed drawing is tried again", "[platform]") {
    int draws = 0;
    const auto wrong = [&] {
        ++draws;
        throw std::logic_error("something else");
    };
    CHECK_THROWS_AS(
        platform::draw_with_tries(wrong, [](Renewal) {}, [](std::chrono::milliseconds) {}), std::logic_error);
    CHECK(draws == 1);
}

TEST_CASE("a minimised window draws nothing, leaves the processor alone and comes back with the picture of now (#1271)",
          "[platform][film]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false, .unseen = true});
    const render::Presentation p{.logical = {64, 48}, .dest = {0, 0, 640, 480}, .scale = 10};
    const render::Rgba32Image before = flat({64, 48}, 200);
    const render::Rgba32Image after = flat({64, 48}, 90);
    const render::Rect place{0, 0, 640, 480};
    REQUIRE(middle_red(window, [&] { window.present_film(&before, place, true); }) == 200);
    CHECK(window.in_front());
    window.minimise_unseen(true);
    CHECK_FALSE(window.in_front());
    bool drawn = false;
    window.grab_next_frame([&drawn](const render::Rgba32Image&) { drawn = true; });
    const auto from = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; ++i) {
        window.present(before, p);
        window.present_film(nullptr, {}, true);  // the black end of a film
        window.present_film(&after, place, i == 0);
    }
    CHECK(std::chrono::steady_clock::now() - from >= std::chrono::milliseconds(250));
    CHECK_FALSE(drawn);
    window.minimise_unseen(false);
    // The scene has not changed since, so nothing says that it is new.
    CHECK(middle_red(window, [&] { window.present_film(&after, place, false); }) == 90);
}

TEST_CASE("the window goes on after a reset of the graphics driver, also in a film", "[platform][film]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false, .unseen = true});
    const render::Presentation p{.logical = {64, 48}, .dest = {0, 0, 640, 480}, .scale = 10};
    const render::Rgba32Image red = flat({64, 48}, 200);
    const render::Rgba32Image film = flat({48, 16}, 90);
    const render::Rect place{0, 133, 640, 213};
    REQUIRE(middle_red(window, [&] { window.present(red, p); }) == 200);
    REQUIRE(middle_red(window, [&] { window.present_film(&film, place, true); }) == 90);
    // One failure takes new textures, two a new renderer.
    for (const int failures : {1, 2}) {
        CAPTURE(failures);
        window.fail_uploads_unseen(failures);
        CHECK(middle_red(window, [&] { window.present(red, p); }) == 200);
        window.fail_uploads_unseen(failures);
        CHECK(middle_red(window, [&] { window.present_film(&film, place, true); }) == 90);
        CHECK(window.renderer_name() == "software");
        CHECK(window.output_size() == render::Size{640, 480});
    }
    // What SDL reports after a reset. The film's picture is not a new one, but its texture is.
    for (const auto type : {SDL_EVENT_RENDER_DEVICE_RESET, SDL_EVENT_RENDER_DEVICE_LOST}) {
        SDL_Event e{};
        e.type = type;
        REQUIRE(SDL_PushEvent(&e));
        (void)window.poll_events();
        CHECK(middle_red(window, [&] { window.present_film(&film, place, false); }) == 90);
        CHECK(middle_red(window, [&] { window.present(red, p); }) == 200);
    }
}

TEST_CASE("the screen is left on while a film or a scene is seen, and only then (#1850)", "[platform][film]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false, .unseen = true});
    const render::Presentation p{.logical = {64, 48}, .dest = {0, 0, 640, 480}, .scale = 10};
    const render::Rgba32Image picture = flat({64, 48}, 200);
    const render::Rect place{0, 0, 640, 480};
    CHECK_FALSE(window.keeps_screen_awake());  // the start: the window library would ask for it by itself
    window.present(picture, p);
    CHECK_FALSE(window.keeps_screen_awake());
    window.present_film(&picture, place, true);
    CHECK(window.keeps_screen_awake());
    window.present_film(nullptr, {}, false);  // its black end
    CHECK(window.keeps_screen_awake());
    window.present(picture, p);
    CHECK_FALSE(window.keeps_screen_awake());
    window.present_scene(picture, place, true, p);
    CHECK(window.keeps_screen_awake());
    window.idle_unseen(std::chrono::minutes(6));  // a scene that only waits for a click
    window.present_scene(picture, place, false, p);
    CHECK_FALSE(window.keeps_screen_awake());
    window.present_film(&picture, place, false);  // a film goes on by itself
    CHECK(window.keeps_screen_awake());
    window.press_unseen(platform::keys::space, 0, true);
    static_cast<void>(window.poll_events());
    window.present_scene(picture, place, false, p);
    CHECK(window.keeps_screen_awake());
    CHECK_FALSE(window.unseen());
    window.minimise_unseen(true);
    CHECK(window.unseen());
    window.present_film(&picture, place, true);  // nobody watches it
    CHECK_FALSE(window.keeps_screen_awake());
    window.minimise_unseen(false);
    window.present_film(&picture, place, false);
    CHECK(window.keeps_screen_awake());
}
