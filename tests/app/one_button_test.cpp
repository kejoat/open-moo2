// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Playing with one mouse button (#1601): Ctrl + left is the right button in the Remake, never in Classic.
#include "openmoo2/app/one_button.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>

using namespace openmoo2;

namespace {
constexpr std::uint8_t kLeft = 1, kMiddle = 2, kRight = 3;
}

TEST_CASE("one button: the press decides, the release belongs to it", "[app][access]") {
    app::OneButton b;
    CHECK(b.button(kLeft, true, true, false) == kRight);
    CHECK(b.button(kLeft, false, false, false) == kRight);  // Ctrl was let go first
    CHECK(b.button(kLeft, true, false, false) == kLeft);
    CHECK(b.button(kLeft, false, true, false) == kLeft);  // Ctrl came while the button was down
    CHECK(b.button(kLeft, true, true, false) == kRight);  // a release that got lost (another window)
    CHECK(b.button(kLeft, true, false, false) == kLeft);
}

TEST_CASE("one button: the other buttons and Classic stay as they are", "[app][access]") {
    app::OneButton b;
    for (const bool ctrl : {false, true}) {
        for (const bool press : {true, false}) {
            CHECK(b.button(kRight, press, ctrl, false) == kRight);
            CHECK(b.button(kMiddle, press, ctrl, false) == kMiddle);
            CHECK(b.button(kLeft, press, ctrl, true) == kLeft);
            CHECK(b.button(kRight, press, ctrl, true) == kRight);
        }
    }
}
