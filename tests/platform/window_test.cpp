// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The SDL window layer, headless with SDL's dummy video driver: presentation, scaling and error messages.
#include "openmoo2/platform/window.hpp"

#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/render/test_pattern.hpp"

using namespace openmoo2;

TEST_CASE("headless platform opens a window and presents the indexed canvas in both modes", "[platform]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    CHECK(platform.info().video_driver == "dummy");
    platform::Window window(
        {.title = "test", .size = {1280, 960}, .resizable = true, .fullscreen = false, .vsync = false});
    CHECK(window.renderer_name() == "software");
    CHECK(window.output_size().w > 0);

    const formats::Palette palette = render::test_palette();
    for (const auto mode : {app::Presentation::classic, app::Presentation::modern}) {
        const render::Presentation p = window.layout(app::scaling_for(mode));
        render::Framebuffer8 canvas(p.logical);
        app::draw_scene(canvas);
        CHECK_NOTHROW(window.present(canvas, palette, p));
    }
    CHECK(window.poll_events().size() < 100);  // drains without blocking
}

TEST_CASE("only the system's own quit leaves no time for a question (#603)", "[platform]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .fullscreen = false, .vsync = false});
    window.on_session_end([] {});  // nothing to watch here: no window of Windows
    (void)window.poll_events();
    for (const auto type : {SDL_EVENT_WINDOW_CLOSE_REQUESTED, SDL_EVENT_QUIT}) {
        SDL_Event e{};
        e.type = type;
        REQUIRE(SDL_PushEvent(&e));
        std::vector<bool> quits;
        for (const platform::Event& got : window.poll_events()) {
            if (got.type == platform::EventType::quit) {
                quits.push_back(got.by_system);
            }
        }
        CHECK(quits == std::vector<bool>{type == SDL_EVENT_QUIT});
    }
}

TEST_CASE("a finished picture is presented with whole-number and with sharp scaling", "[platform][wide]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window(
        {.title = "test", .size = {1366, 768}, .resizable = true, .fullscreen = false, .vsync = false});
    for (const render::Size stage : {render::Size{854, 480}, render::Size{640, 480}}) {
        for (const bool sharp : {true, false}) {
            const render::Presentation p{
                .logical = stage, .dest = {0, 0, stage.w * 8 / 5, 768}, .scale = 0, .smooth = false, .sharp = sharp};
            render::Rgba32Image picture{.size = stage, .bytes = {}};
            picture.bytes.assign(static_cast<std::size_t>(stage.w) * static_cast<std::size_t>(stage.h) * 4, 90);
            CHECK_NOTHROW(window.present(picture, p));
            CHECK_NOTHROW(window.present(picture, p));  // the textures are kept
        }
    }
    const render::Presentation p{.logical = {640, 480}, .dest = {0, 0, 640, 480}, .scale = 1};
    CHECK_THROWS_AS(window.present(render::Rgba32Image{}, p), platform::PlatformError);
}

TEST_CASE("present rejects a canvas of the wrong size with the sizes in the message", "[platform]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window(
        {.title = "test", .size = {640, 480}, .resizable = false, .fullscreen = false, .vsync = false});
    const render::Presentation p = window.layout(app::scaling_for(app::Presentation::classic));
    render::Framebuffer8 wrong({100, 100});
    CHECK_THROWS_AS(window.present(wrong, render::test_palette(), p), platform::PlatformError);
}

TEST_CASE("a window nobody sees has the size asked for, also a new one (#625)", "[platform][display]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    for (const render::Size size : {render::Size{1920, 1080}, {5120, 2160}, {1280, 720}, {400, 300}}) {
        CAPTURE(size.w, size.h);
        platform::Window window({.title = "test", .size = size, .vsync = false, .unseen = true});
        CHECK(window.output_size() == size);
        const render::Rgba32Image picture{.size = {1, 1}, .bytes = {9, 9, 9, 255}};
        CHECK_NOTHROW(window.present(picture, {.logical = {1, 1}, .dest = {0, 0, size.w, size.h}, .scale = 0}));
        for (const render::Size next : {render::Size{3840, 2160}, {640, 480}, {1921, 1201}}) {
            window.resize_unseen(next);
            CHECK_FALSE(window.poll_events().empty());
            CHECK(window.output_size() == next);
            CHECK(window.display().window_size() == next);
            CHECK_NOTHROW(window.present(picture, {.logical = {1, 1}, .dest = {0, 0, next.w, next.h}, .scale = 0}));
        }
        window.resize_unseen({10, 10});
        CHECK(window.output_size() == platform::kSmallestWindow);
    }
    // A window for a player still fits its screen.
    platform::Window seen({.title = "test", .size = {1920, 1080}, .vsync = false});
    CHECK(seen.output_size().w <= 1024);
}

TEST_CASE("a second Platform at the same time is refused", "[platform]") {
    platform::Platform first({.app_name = "a", .headless = true});
    CHECK_THROWS_AS(platform::Platform({.app_name = "b", .headless = true}), platform::PlatformError);
}

TEST_CASE("F11 and Alt+Enter switch full screen in the window and reach no screen", "[platform][display]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    REQUIRE(platform.info().video_driver == "dummy");
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false, .key_repeat = true});
    REQUIRE_FALSE(window.display().full_screen());
    (void)window.poll_events();
    const auto press = [&](SDL_Keycode key, SDL_Keymod mod, bool repeat) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = key;
        e.key.mod = mod;
        e.key.repeat = repeat;
        REQUIRE(SDL_PushEvent(&e));
        std::size_t keys = 0;
        for (const platform::Event& got : window.poll_events()) {
            keys += got.type == platform::EventType::key_down ? 1 : 0;
        }
        return keys;
    };
    const render::Size before = window.display().window_size();
    CHECK(press(SDLK_RETURN, SDL_KMOD_LALT, false) == 0);
    CHECK(window.display().full_screen());
    CHECK(press(SDLK_RETURN, SDL_KMOD_LALT, true) == 0);  // held down: no switching to and fro
    CHECK(window.display().full_screen());
    CHECK(press(SDLK_F11, SDL_KMOD_NONE, false) == 0);
    CHECK_FALSE(window.display().full_screen());
    CHECK(window.display().window_size() == before);
    CHECK(press(SDLK_RETURN, SDL_KMOD_NONE, false) == 1);
    CHECK_FALSE(window.display().full_screen());
}

TEST_CASE("the number pad: digits with Num Lock, cursor keys without, as SDL reports the presses (#810)",
          "[platform][keys]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    (void)window.poll_events();
    // One press as SDL hands it over, as the key the screens get.
    const auto press = [&](SDL_Keycode key, SDL_Keymod mod) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = key;
        e.key.mod = mod;
        REQUIRE(SDL_PushEvent(&e));
        std::vector<ui::InputEvent> keys;
        for (const platform::Event& got : window.poll_events()) {
            if (got.type == platform::EventType::key_down) {
                keys.push_back(app::key_event(got.key, got.modifiers));
            }
        }
        REQUIRE(keys.size() == 1);
        return keys.front();
    };
    // With Num Lock the pad is the row of digits above the letters.
    const SDL_Keycode digits[] = {SDLK_KP_0, SDLK_KP_1, SDLK_KP_2, SDLK_KP_3, SDLK_KP_4,
                                  SDLK_KP_5, SDLK_KP_6, SDLK_KP_7, SDLK_KP_8, SDLK_KP_9};
    for (int i = 0; i < 10; ++i) {
        CAPTURE(i);
        const ui::InputEvent got = press(digits[i], SDL_KMOD_NUM);
        CHECK(got.key == ui::Key::character);
        CHECK(got.character == static_cast<char>('0' + i));
        CHECK(press(static_cast<SDL_Keycode>('0' + i), SDL_KMOD_NUM).character == got.character);
    }
    CHECK(press(SDLK_KP_PERIOD, SDL_KMOD_NUM).character == '.');
    // Without it (or with Shift, which turns Num Lock round) the pad is the block of cursor keys; 5 and 0 are nothing.
    const std::pair<SDL_Keycode, ui::Key> moves[] = {
        {SDLK_KP_7, ui::Key::home},  {SDLK_KP_8, ui::Key::up},        {SDLK_KP_9, ui::Key::page_up},
        {SDLK_KP_4, ui::Key::left},  {SDLK_KP_6, ui::Key::right},     {SDLK_KP_1, ui::Key::end},
        {SDLK_KP_2, ui::Key::down},  {SDLK_KP_3, ui::Key::page_down}, {SDLK_KP_PERIOD, ui::Key::del},
        {SDLK_KP_5, ui::Key::other}, {SDLK_KP_0, ui::Key::other}};
    for (const auto& [key, meant] : moves) {
        CAPTURE(key);
        CHECK(press(key, SDL_KMOD_NONE).key == meant);
        CHECK(press(key, SDL_KMOD_NUM | SDL_KMOD_LSHIFT).key == meant);
    }
    // These do not care about Num Lock.
    for (const bool on : {true, false}) {
        const SDL_Keymod num = on ? SDL_KMOD_NUM : SDL_KMOD_NONE;
        CHECK(press(SDLK_KP_ENTER, num).key == ui::Key::enter);
        CHECK(press(SDLK_KP_PLUS, num).character == '+');
        CHECK(press(SDLK_KP_MINUS, num).character == '-');
        CHECK(press(SDLK_KP_DIVIDE, num).character == '/');
        CHECK(press(SDLK_KP_MULTIPLY, num).character == '*');
    }
    // The block of cursor keys of its own stays what it is, whatever Num Lock says.
    CHECK(press(SDLK_LEFT, SDL_KMOD_NUM).key == ui::Key::left);
    // Alt with the pad's Enter is full screen, no key of a screen.
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = SDLK_KP_ENTER;
    e.key.mod = SDL_KMOD_LALT | SDL_KMOD_NUM;
    REQUIRE(SDL_PushEvent(&e));
    for (const platform::Event& got : window.poll_events()) {
        CHECK(got.type != platform::EventType::key_down);
    }
    CHECK(window.display().full_screen());
}
