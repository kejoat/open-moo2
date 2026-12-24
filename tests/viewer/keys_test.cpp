// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The viewer's keys and the frame order of animations.
#include "openmoo2/viewer/keys.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/platform/window.hpp"
#include "openmoo2/viewer/animation.hpp"

using namespace openmoo2::viewer;

TEST_CASE("SDL keycodes map to the viewer's keys", "[viewer][keys]") {
    CHECK(key_from_sdl(0x0D).key == Key::enter);
    CHECK(key_from_sdl(0x1B).key == Key::escape);
    CHECK(key_from_sdl(0x08).key == Key::backspace);
    CHECK(key_from_sdl(0x40000052).key == Key::up);
    CHECK(key_from_sdl(0x40000051).key == Key::down);
    CHECK(key_from_sdl(0x40000050).key == Key::left);
    CHECK(key_from_sdl(0x4000004F).key == Key::right);
    CHECK(key_from_sdl(0x4000004B).key == Key::page_up);
    CHECK(key_from_sdl(0x4000004E).key == Key::page_down);
    CHECK(key_from_sdl(0x4000003A).key == Key::f1);
    CHECK(key_from_sdl(0x40000044).key == Key::f11);
    CHECK(key_from_sdl('p') == KeyPress{Key::character, 'p'});
    CHECK(key_from_sdl('P') == KeyPress{Key::character, 'p'});
    CHECK(key_from_sdl('[') == KeyPress{Key::character, '['});
    CHECK(key_from_sdl(0x40000099).key == Key::none);
}

TEST_CASE("the viewer takes the number pad as the window reports it (#810)", "[viewer][keys]") {
    namespace k = openmoo2::platform::keys;
    const auto pad = [](std::uint32_t key, bool num_lock) {
        return key_from_sdl(openmoo2::platform::pad_key(key, num_lock, false).key);
    };
    CHECK(pad(k::keypad_1 + 4, true) == KeyPress{Key::character, '5'});
    CHECK(pad(k::keypad_1 + 7, false).key == Key::up);
    CHECK(pad(k::keypad_1 + 2, false).key == Key::page_down);
    CHECK(pad(k::keypad_1 + 4, false).key == Key::none);
    CHECK(pad(k::keypad_enter, false).key == Key::enter);
    CHECK(pad(k::keypad_plus, true) == KeyPress{Key::character, '='});  // as before: zooms like the key beside it
    CHECK(pad(k::keypad_minus, true) == KeyPress{Key::character, '-'});
}

TEST_CASE("scripted key names parse", "[viewer][keys]") {
    CHECK(parse_key_name("enter")->key == Key::enter);
    CHECK(parse_key_name("pgdn")->key == Key::page_down);
    CHECK(parse_key_name("esc")->key == Key::escape);
    CHECK(*parse_key_name("p") == KeyPress{Key::character, 'p'});
    CHECK(*parse_key_name("plus") == KeyPress{Key::character, '='});
    CHECK(*parse_key_name("[") == KeyPress{Key::character, '['});
    CHECK_FALSE(parse_key_name("sideways").has_value());
    CHECK_FALSE(parse_key_name("").has_value());
}

namespace {
// A picture header with that many frames.
openmoo2::formats::Picture anim(std::uint16_t frames, std::uint8_t loop, std::uint8_t flags) {
    openmoo2::formats::Picture p;
    p.frame_count = frames;
    p.loop_frame = loop;
    p.flags = flags;
    return p;
}
}  // namespace

TEST_CASE("frame advance follows the documented loop rules", "[viewer][animation]") {
    using enum LoopRule;
    SECTION("single frame") {
        CHECK(next_frame(anim(1, 0, 0), 0, memory) == 0);
        CHECK(next_frame(anim(1, 0, 0), 0, stream) == 0);
    }
    SECTION("memory, no loop flag: back to the loop frame") {
        const auto p = anim(4, 2, 0);
        CHECK(next_frame(p, 0, memory) == 1);
        CHECK(next_frame(p, 3, memory) == 2);
    }
    SECTION("memory, loop flag: frames 0..loop repeat, later frames stay on the last") {
        const auto p = anim(5, 2, 0x20);
        CHECK(next_frame(p, 1, memory) == 2);
        CHECK(next_frame(p, 2, memory) == 0);
        CHECK(next_frame(p, 3, memory) == 4);
        CHECK(next_frame(p, 4, memory) == 4);
    }
    SECTION("stream, no loop flag: stop on the last frame") {
        const auto p = anim(3, 1, 0);
        CHECK(next_frame(p, 1, stream) == 2);
        CHECK(next_frame(p, 2, stream) == 2);
    }
    SECTION("stream, loop flag: back to the loop frame, or to 0 when it is the last") {
        CHECK(next_frame(anim(4, 1, 0x20), 3, stream) == 1);
        CHECK(next_frame(anim(4, 3, 0x20), 3, stream) == 0);
    }
}
