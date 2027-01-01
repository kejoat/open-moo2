// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The SDL window layer, headless with SDL's dummy video driver: presentation, scaling and error messages.
#include "openmoo2/platform/window.hpp"

#include <SDL3/SDL.h>

#include <catch2/catch_test_macros.hpp>
#include <utility>
#include <vector>

#include "../../src/app/src/pointer_size.hpp"
#include "../../src/platform/src/system_pointer.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/platform/platform.hpp"
#include "openmoo2/render/test_pattern.hpp"
#include "openmoo2/ui/key_map.hpp"
#include "openmoo2/ui/plain_arrow.hpp"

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

TEST_CASE("only a window asking for drops gets its own copy of the path (#2526)", "[platform][campaign]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .fullscreen = false, .vsync = false});
    (void)window.poll_events();
    for (const bool remake : {false, true}) {
        std::string path = "the file.omcampaign";
        SDL_Event drop{};
        drop.type = SDL_EVENT_DROP_FILE;
        drop.drop.data = path.c_str();
        REQUIRE(SDL_PushEvent(&drop));
        const auto events = window.poll_events(remake);
        path.front() = 'X';
        std::vector<std::string> files;
        for (const auto& event : events) {
            if (event.type == platform::EventType::drop_file) {
                files.push_back(event.file);
            }
        }
        if (remake) {
            CHECK(files == std::vector<std::string>{"the file.omcampaign"});
        } else {
            CHECK(files.empty());
        }
    }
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

TEST_CASE("the keys < and > reach the colony screens from every keyboard (#1387)", "[platform][keys]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    (void)window.poll_events();
    // One press as SDL hands it over, as the key the screens get.
    const auto press = [&](SDL_Keycode key, SDL_Scancode place, SDL_Keymod mod) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = key;
        e.key.scancode = place;
        e.key.mod = mod;
        REQUIRE(SDL_PushEvent(&e));
        for (const platform::Event& got : window.poll_events()) {
            if (got.type == platform::EventType::key_down) {
                return app::key_event(got.key, got.modifiers, got.sign);
            }
        }
        FAIL_CHECK("no key arrived");
        return ui::InputEvent{};
    };
    const auto on_colony = [](const ui::InputEvent& e) { return ui::with_sign("colony", e, false).character; };
    // The American keyboard: the comma and the point with Shift.
    CHECK(on_colony(press(SDLK_COMMA, SDL_SCANCODE_COMMA, SDL_KMOD_LSHIFT)) == '<');
    CHECK(on_colony(press(SDLK_PERIOD, SDL_SCANCODE_PERIOD, SDL_KMOD_RSHIFT | SDL_KMOD_NUM)) == '>');
    CHECK(on_colony(press(SDLK_COMMA, SDL_SCANCODE_COMMA, SDL_KMOD_NONE)) == ',');
    // The German one: a key of its own, > with Shift.
    CHECK(on_colony(press(SDLK_LESS, SDL_SCANCODE_UNKNOWN, SDL_KMOD_NONE)) == '<');
    CHECK(on_colony(press(SDLK_LESS, SDL_SCANCODE_UNKNOWN, SDL_KMOD_LSHIFT)) == '>');
    CHECK(platform::written_sign(',', ';', true) == 0);  // the comma with Shift of a German keyboard
    CHECK(platform::written_sign('<', '>', true) == '>');
}

TEST_CASE("a character counts once: as text while a field is open, else as a key (#874)", "[platform][keys]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    (void)window.poll_events();
    // What the keyboard sends for one press: the key, and the character the system's layout makes of it.
    const auto down = [](SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = key;
        e.key.mod = mod;
        e.key.repeat = repeat;
        REQUIRE(SDL_PushEvent(&e));
    };
    const auto up = [](SDL_Keycode key) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_UP;
        e.key.key = key;
        REQUIRE(SDL_PushEvent(&e));
    };
    const auto text = [](const char* utf8) {
        SDL_Event e{};
        e.type = SDL_EVENT_TEXT_INPUT;
        e.text.text = utf8;
        REQUIRE(SDL_PushEvent(&e));
    };
    // What the program gets: "k" and the code of a key, "t" and the code of a character.
    const auto got = [&window] {
        std::vector<std::pair<char, std::uint32_t>> out;
        for (const platform::Event& e : window.poll_events()) {
            if (e.type == platform::EventType::key_down || e.type == platform::EventType::text) {
                out.emplace_back(e.type == platform::EventType::text ? 't' : 'k', e.key);
            }
        }
        return out;
    };
    using Events = std::vector<std::pair<char, std::uint32_t>>;

    // No field: keys only, whatever the system sends.
    down(SDLK_A);
    text("a");
    CHECK(got() == Events{{'k', 'a'}});

    window.take_text(true);
    window.take_text(true);  // asked again before every round
    // English layout: Shift + 8. German layout: Shift + 7, the umlaut key, AltGr + Q.
    down(SDLK_8, SDL_KMOD_LSHIFT);
    text("*");
    CHECK(got() == Events{{'t', '*'}});
    down(SDLK_7, SDL_KMOD_LSHIFT);
    text("/");
    CHECK(got() == Events{{'t', '/'}});
    down(0xF6, SDL_KMOD_LSHIFT);
    text("\xC3\x96");
    CHECK(got() == Events{{'t', 0xD6}});
    down(SDLK_Q, SDL_KMOD_LCTRL | SDL_KMOD_RALT);
    text("@");
    CHECK(got() == Events{{'t', '@'}});
    // A dead key writes nothing, the letter after it one character, or two when they do not go together.
    down('^');
    CHECK(got().empty());
    down(SDLK_E);
    text("\xC3\xAA");
    CHECK(got() == Events{{'t', 0xEA}});
    down('^');
    down(SDLK_X);
    text("^x");
    CHECK(got() == Events{{'t', '^'}, {'t', 'x'}});
    // The number pad with Num Lock; its plus.
    down(SDLK_KP_7, SDL_KMOD_NUM);
    text("7");
    down(SDLK_KP_PLUS, SDL_KMOD_NUM);
    text("+");
    CHECK(got() == Events{{'t', '7'}, {'t', '+'}});
    // Keys that write nothing stay keys, also without Num Lock; Backspace repeats while it is held.
    down(SDLK_BACKSPACE);
    down(SDLK_BACKSPACE, SDL_KMOD_NONE, true);
    down(SDLK_KP_4);
    down(SDLK_RETURN);
    down(SDLK_ESCAPE);
    CHECK(got() == Events{{'k', 0x08}, {'k', 0x08}, {'k', platform::keys::left}, {'k', 0x0D}, {'k', 0x1B}});
    // Up and Down do not repeat: they go through lists and pages (#1459).
    down(SDLK_DOWN);
    down(SDLK_DOWN, SDL_KMOD_NONE, true);
    down(SDLK_LEFT, SDL_KMOD_NONE, true);
    CHECK(got() == Events{{'k', platform::keys::down}, {'k', platform::keys::left}});
    // A shortcut is a key, even when the system sends a character with it.
    down(SDLK_A, SDL_KMOD_LALT);
    text("a");
    CHECK(got() == Events{{'k', 'a'}});
    up(SDLK_A);
    // A held letter repeats as text.
    down(SDLK_B);
    text("b");
    down(SDLK_B, SDL_KMOD_NONE, true);
    text("b");
    CHECK(got() == Events{{'t', 'b'}, {'t', 'b'}});
    // The program is told which of them are new presses (#2559): a held Space presses a button once.
    const auto repeats = [&window] {
        std::vector<bool> out;
        for (const platform::Event& e : window.poll_events()) {
            if (e.type == platform::EventType::text) {
                out.push_back(e.repeat);
            }
        }
        return out;
    };
    down(SDLK_SPACE);
    text(" ");
    down(SDLK_SPACE, SDL_KMOD_NONE, true);
    text(" ");
    up(SDLK_SPACE);
    text("y");  // an on-screen keyboard after it
    CHECK(repeats() == std::vector<bool>{false, true, false});
    // An on-screen keyboard sends no keys.
    up(SDLK_B);
    text("z");
    CHECK(got() == Events{{'t', 'z'}});

    // The key that opened the field and is still held does not write into it.
    window.take_text(false);
    down(SDLK_N);
    text("n");
    CHECK(got() == Events{{'k', 'n'}});
    window.take_text(true);
    down(SDLK_N, SDL_KMOD_NONE, true);
    text("n");
    CHECK(got().empty());
    up(SDLK_N);
    down(SDLK_N);
    text("n");
    CHECK(got() == Events{{'t', 'n'}});

    // Test runs type the same way; without a field nothing arrives.
    window.type_unseen(0x23);
    window.press_unseen(platform::keys::keypad_1, 0, true);
    window.press_unseen(platform::keys::keypad_enter, 0, true);
    window.type_unseen('x');
    CHECK(got() == Events{{'t', '#'}, {'t', '1'}, {'k', 0x0D}, {'t', 'x'}});
    window.take_text(false);
    window.type_unseen('x');
    CHECK(got().empty());
    // And click: at a pixel of the window, as with the mouse (#454).
    window.click_unseen({100, 50});
    std::vector<platform::EventType> clicked;
    for (const platform::Event& e : window.poll_events()) {
        if (e.type == platform::EventType::mouse_move || e.type == platform::EventType::mouse_down ||
            e.type == platform::EventType::mouse_up) {
            clicked.push_back(e.type);
            CHECK(e.pos == render::Point{100, 50});
        }
    }
    CHECK(clicked ==
          std::vector{platform::EventType::mouse_move, platform::EventType::mouse_down, platform::EventType::mouse_up});
}

TEST_CASE("the wheel: a notch is a row at once, the small steps of a touch pad add up to rows", "[platform]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    (void)window.poll_events();
    // Rows and 120ths of each event the program gets.
    const auto scroll = [&](std::vector<float> steps, bool flipped = false) {
        for (const float y : steps) {
            SDL_Event e{};
            e.type = SDL_EVENT_MOUSE_WHEEL;
            e.wheel.y = y;
            e.wheel.direction = flipped ? SDL_MOUSEWHEEL_FLIPPED : SDL_MOUSEWHEEL_NORMAL;
            REQUIRE(SDL_PushEvent(&e));
        }
        std::vector<std::pair<int, int>> got;
        for (const platform::Event& e : window.poll_events()) {
            if (e.type == platform::EventType::mouse_wheel) {
                got.emplace_back(e.wheel, e.wheel_part);
            }
        }
        return got;
    };
    using Rows = std::vector<std::pair<int, int>>;
    CHECK(scroll({1.0F, -1.0F, 3.0F}) == Rows{{1, 120}, {-1, -120}, {3, 360}});
    CHECK(scroll({1.0F}, true) == Rows{{-1, -120}});
    CHECK(scroll({0.25F, 0.25F, 0.25F, 0.25F, 0.25F}) == Rows{{0, 30}, {0, 30}, {0, 30}, {1, 30}, {0, 30}});
    // The other direction does not have to take back what was left.
    CHECK(scroll({-0.5F, -0.5F}) == Rows{{0, -60}, {-1, -60}});
    CHECK(scroll({1.5F, 0.5F}) == Rows{{1, 180}, {1, 60}});
    // Fingers that drift to the side: such a step is none, and takes nothing away, upwards as downwards.
    CHECK(scroll({0.5F, 0.0F, 0.5F}) == Rows{{0, 60}, {1, 60}});
    CHECK(scroll({-0.5F, 0.0F, -0.5F}) == Rows{{0, -60}, {-1, -60}});
}

TEST_CASE("the clipboard goes both ways, a long text is cut (#1459)", "[platform][keys]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});  // SDL's own, not the player's
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    CHECK(window.copied_text(100).empty());
    window.copy_text("Wer? \xC3\xA4\n");
    CHECK(window.copied_text(100) == "Wer? \xC3\xA4\n");
    CHECK(window.copied_text(3) == "Wer");
}

TEST_CASE("keys that mean nothing alone are no press, and the loss of the focus is told (#1506, #1507)",
          "[platform][keys]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    (void)window.poll_events();
    const auto send = [](SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.key = key;
        e.key.mod = mod;
        REQUIRE(SDL_PushEvent(&e));
    };
    const auto types = [&window] {
        std::vector<platform::EventType> out;
        for (const platform::Event& e : window.poll_events()) {
            out.push_back(e.type);
        }
        return out;
    };
    for (const SDL_Keycode key :
         {SDLK_LALT, SDLK_RALT, SDLK_LSHIFT, SDLK_RSHIFT, SDLK_LCTRL, SDLK_RCTRL, SDLK_LGUI, SDLK_RGUI, SDLK_MODE,
          SDLK_CAPSLOCK, SDLK_NUMLOCKCLEAR, SDLK_SCROLLLOCK, SDLK_PRINTSCREEN, SDLK_MUTE, SDLK_VOLUMEUP,
          SDLK_VOLUMEDOWN, SDLK_MEDIA_PLAY, SDLK_MEDIA_PLAY_PAUSE, SDLK_MEDIA_NEXT_TRACK}) {
        INFO("key " << SDL_GetKeyName(key));
        send(key);
        CHECK(types().empty());
    }
    // Every other key still arrives, with what is held beside it.
    for (const SDL_Keycode key : {SDLK_A, SDLK_ESCAPE, SDLK_SPACE, SDLK_F5, SDLK_TAB, SDLK_KP_ENTER}) {
        INFO("key " << SDL_GetKeyName(key));
        send(key, SDL_KMOD_LSHIFT);
        const std::vector<platform::Event> events = window.poll_events();
        REQUIRE(events.size() == 1);
        CHECK(events[0].type == platform::EventType::key_down);
        CHECK(events[0].modifiers == platform::kModShift);
    }
    // The pointer that only leaves the window comes back with its button held; the focus may not.
    SDL_Event e{};
    e.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
    REQUIRE(SDL_PushEvent(&e));
    CHECK(types() == std::vector{platform::EventType::mouse_leave});
    e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    REQUIRE(SDL_PushEvent(&e));
    CHECK(types() == std::vector{platform::EventType::mouse_leave, platform::EventType::focus_lost});
}

// Read late, the queue holds the click and what came after it: the press counts, not the state of now (#1601).
TEST_CASE("the mouse: a press knows whether Ctrl was down at that moment", "[platform][access]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .vsync = false});
    (void)window.poll_events();
    const auto ctrl = [](bool down) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.key = SDLK_LCTRL;
        e.key.mod = down ? SDL_KMOD_LCTRL : SDL_KMOD_NONE;
        e.key.down = down;
        REQUIRE(SDL_PushEvent(&e));
    };
    const auto presses = [&window] {
        std::vector<bool> out;
        for (const platform::Event& e : window.poll_events()) {
            if (e.type == platform::EventType::mouse_down) {
                out.push_back((e.modifiers & platform::kModCtrl) != 0);
            }
        }
        return out;
    };
    ctrl(true);
    window.click_unseen({100, 50});
    ctrl(false);
    window.click_unseen({100, 50});
    ctrl(true);
    CHECK(presses() == std::vector{true, false});
    window.click_unseen({100, 50});  // still held from the look before
    CHECK(presses() == std::vector{true});
    ctrl(false);
    window.click_unseen({100, 50});
    CHECK(presses() == std::vector{false});
}

TEST_CASE("wait pointer: the system's own one comes and goes, also over an arrow of ours (#2506)",
          "[platform][pointer]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .fullscreen = false, .vsync = false});
    // A system without such a pointer keeps the one it has.
    SDL_Cursor* const any = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
    app::PointerSize size;
    for (const int percent : {100, 200}) {
        INFO(percent << " percent");
        size.follow(window, percent, false);
        SDL_Cursor* const usual = SDL_GetCursor();
        for (int turn = 0; turn < 2; ++turn) {
            window.show_wait_pointer(true);
            CHECK((SDL_GetCursor() != usual) == (any != nullptr));
            window.show_wait_pointer(false);
            CHECK(SDL_GetCursor() == usual);
        }
    }
    SDL_DestroyCursor(any);
}

// At 100 percent, too, since the system's own is much smaller than every other pointer (#2619). Never in Classic.
// On a screen with two real pixels for each unit an arrow of 72 is 144 pixels large, and tooltips begin below that.
TEST_CASE("pointer size: a tooltip knows how high the arrow is on a dense screen (#2619)", "[platform][pointer]") {
    app::PointerSize size;
    REQUIRE(size.news(32, 100) == 72);
    CHECK(size.rows(540, platform::detail::pointer_units(2160, 1.0F)) == 12);
    CHECK(size.rows(540, platform::detail::pointer_units(2160, 2.0F)) == 24);
    CHECK(platform::detail::pointer_units(2160, 0.0F) == 2160);  // not known
    // Runs without a screen count with the same arrow everywhere.
    CHECK(platform::detail::without_screen("dummy"));
    CHECK(platform::detail::without_screen("offscreen"));
    CHECK_FALSE(platform::detail::without_screen("windows"));
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    const platform::Window window({.title = "test", .size = {640, 480}, .fullscreen = false, .vsync = false});
    CHECK(window.pointer_units(480) == 480);
}

TEST_CASE("pointer size: the window gets an arrow of ours, in Classic the system's own (#2425, #2619)",
          "[platform][pointer][classic]") {
    platform::Platform platform({.app_name = "openmoo2-test", .headless = true});
    platform::Window window({.title = "test", .size = {640, 480}, .fullscreen = false, .vsync = false});
    CHECK(window.system_pointer_side() == 32);  // without a screen the same on every PC
    SDL_Cursor* const systems = SDL_GetDefaultCursor();
    CHECK(SDL_GetCursor() == systems);
    app::PointerSize classic;
    classic.follow(window, 100, true);
    CHECK(SDL_GetCursor() == systems);
    app::PointerSize size;
    size.follow(window, 100, false);
    SDL_Cursor* const usual = SDL_GetCursor();
    CHECK(usual != systems);
    size.follow(window, 100, false);  // nothing new, nothing made
    CHECK(SDL_GetCursor() == usual);
    size.follow(window, 200, false);
    CHECK(SDL_GetCursor() != systems);
    size.follow(window, 200, true);
    CHECK(SDL_GetCursor() == systems);
    CHECK(app::arrow_side(32, 100) == 72);   // what 150 percent was before #2981: 48 and half of it
    CHECK(app::arrow_side(48, 100) == 108);  // a monitor at 150 %
    CHECK(app::arrow_side(48, 200) == 216);
    CHECK(app::arrow_side(96, 200) == 256);
    // A system pointer that is large already: never smaller for asking for a larger one.
    CHECK(app::arrow_side(384, 100) == 384);
    CHECK(app::arrow_side(256, 125) == 256);
    CHECK(app::arrow_side(256, 25) == 144);
    // Every size of the list is another one, up to a monitor at 200 % (#2615); above that the largest ones are equal.
    for (const std::int32_t system : {24, 32, 40, 48, 64}) {
        std::int32_t last = 0;
        for (const int percent : {50, 75, 100, 125, 150, 200}) {
            INFO(system << ", " << percent << " percent");
            CHECK(app::arrow_side(system, percent) > last);
            last = app::arrow_side(system, percent);
        }
    }
    // A pointer of another kind stood there meanwhile (#2426): the arrow, or the system's own, is set anew.
    app::PointerSize after;
    after.forget();
    CHECK(after.news(32, 100, true) == 0);
    after.forget();
    CHECK(after.news(32, 200) == 144);
    CHECK_FALSE(after.news(32, 200));
    // Another arrow on a monitor with another scale, none while nothing changes.
    app::PointerSize moved;
    CHECK_FALSE(moved.news(32, 100, true));
    CHECK(moved.news(32, 100) == 72);
    CHECK_FALSE(moved.news(32, 100));
    CHECK(moved.news(64, 100) == 144);
    CHECK(moved.rows(540, 1080) == 48);  // 95 pixels, two for each dot
    CHECK(moved.news(64, 100, true) == 0);
    CHECK(moved.rows(540, 1080) == 0);
    CHECK(moved.news(64, 200) == 256);
    CHECK(moved.rows(540, 1080) == 84);
    // The arrow is not higher than that.
    for (const std::int32_t side : {24, 48, 192, 256}) {
        app::PointerSize one;
        CHECK(one.news(side, 101).has_value());
        CHECK(one.rows(1, 1) >= ui::plain_arrow(side).size.h);
    }
}
