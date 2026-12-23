// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Palette helpers (formats/palette.hpp).
#include "openmoo2/formats/palette.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace openmoo2::formats;

TEST_CASE("6-bit DAC values widen to 8 bits by rounding", "[formats][palette]") {
    CHECK(expand_6bit(0) == 0);
    CHECK(expand_6bit(63) == 255);
    CHECK(expand_6bit(32) == 130);   // round(32 * 255 / 63)
    CHECK(expand_6bit(200) == 255);  // clamped
}

TEST_CASE("greyscale ramp", "[formats][palette]") {
    const Palette p = greyscale_palette();
    CHECK(p.colors[0] == Rgb{0, 0, 0});
    CHECK(p.colors[255] == Rgb{255, 255, 255});
    CHECK(p.colors[77] == Rgb{77, 77, 77});
}
