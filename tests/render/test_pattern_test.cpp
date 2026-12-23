// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The built-in test picture and palette (render/test_pattern.hpp).
#include "openmoo2/render/test_pattern.hpp"

#include <catch2/catch_test_macros.hpp>

#include "openmoo2/render/scaling.hpp"

using namespace openmoo2::render;
using openmoo2::render::kClassicSize;

TEST_CASE("test palette has the documented anchor colours", "[render][pattern]") {
    const auto p = test_palette();
    CHECK(p.colors[kPatternBackground] == openmoo2::formats::Rgb{0, 0, 0});
    CHECK(p.colors[kPatternBorder] == openmoo2::formats::Rgb{255, 255, 255});
    CHECK(p.colors[kPatternRampFirst] == openmoo2::formats::Rgb{0, 0, 0});
    CHECK(p.colors[kPatternRampFirst + 63] == openmoo2::formats::Rgb{255, 255, 255});
}

TEST_CASE("test pattern at 640x480: frame, ramp and checkerboard", "[render][pattern]") {
    Framebuffer8 fb(kClassicSize);
    draw_test_pattern(fb);
    CHECK(fb.at({0, 0}) == kPatternBorder);
    CHECK(fb.at({639, 479}) == kPatternBorder);
    CHECK(fb.at({3, 10}) == kPatternRampFirst);
    CHECK(fb.at({300, 10}) == kPatternRampFirst + 29);
    CHECK(fb.at({637, 10}) == kPatternRampFirst + 63);
    // Checkerboard cell (0,0) is white, (1,0) black.
    CHECK(fb.at({4, 480 - 20}) == kPatternBorder);
    CHECK(fb.at({5, 480 - 20}) == kPatternBackground);
}

TEST_CASE("test pattern is deterministic", "[render][pattern]") {
    Framebuffer8 a(kClassicSize);
    Framebuffer8 b(kClassicSize);
    draw_test_pattern(a);
    draw_test_pattern(b);
    CHECK(std::vector<std::uint8_t>(a.pixels().begin(), a.pixels().end()) ==
          std::vector<std::uint8_t>(b.pixels().begin(), b.pixels().end()));
}
