// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Lines with a colour pattern (render/pattern_line.hpp), as the map draws movement lines.
#include "openmoo2/render/pattern_line.hpp"

#include <catch2/catch_test_macros.hpp>
#include <vector>

using namespace openmoo2::render;

namespace {
// The line pattern of the tests and the pixels a line set.
constexpr LinePattern kPat = {10, 11, 12, 13, 14, 15, 16, 17};

std::vector<Point> lit(const Framebuffer8& fb) {
    std::vector<Point> out;
    for (std::int32_t y = 0; y < fb.height(); ++y) {
        for (std::int32_t x = 0; x < fb.width(); ++x) {
            if (fb.at({x, y}) != 0) {
                out.push_back({x, y});
            }
        }
    }
    return out;
}
}  // namespace

TEST_CASE("pattern line: vertical and horizontal lines carry the pattern from the lower end", "[render][line]") {
    Framebuffer8 fb({20, 20});
    draw_pattern_line(fb, {5, 12}, {5, 3}, kPat, 2, nullptr);  // the upper end (y 3) is the start
    CHECK(fb.at({5, 3}) == 12);
    CHECK(fb.at({5, 4}) == 13);
    CHECK(fb.at({5, 12}) == 12 + 9 - 8);  // pixel 9 -> entry (2 + 9) & 7 = 3
    CHECK(lit(fb).size() == 10);
    Framebuffer8 h({20, 20});
    draw_pattern_line(h, {2, 6}, {9, 6}, kPat, 0, nullptr);
    CHECK(h.at({2, 6}) == 10);
    CHECK(h.at({9, 6}) == 17);
    CHECK(lit(h).size() == 8);
}

TEST_CASE("pattern line: shallow and steep lines have one pixel per column or row", "[render][line]") {
    Framebuffer8 a({40, 40});
    draw_pattern_line(a, {1, 1}, {30, 8}, kPat, 0, nullptr);
    CHECK(lit(a).size() == 30);  // 30 columns
    Framebuffer8 b({40, 40});
    draw_pattern_line(b, {1, 1}, {8, 30}, kPat, 0, nullptr);
    CHECK(lit(b).size() == 30);  // 30 rows
    Framebuffer8 d({40, 40});
    draw_pattern_line(d, {3, 3}, {13, 13}, kPat, 0, nullptr);
    CHECK(d.at({13, 13}) == 10 + 10 % 8);
}

TEST_CASE("pattern line: the clip moves the start, so the pattern starts at the clipped end", "[render][line]") {
    Framebuffer8 fb({30, 30});
    const ClipRect clip{0, 5, 29, 29};
    draw_pattern_line(fb, {10, 0}, {10, 20}, kPat, 0, &clip);
    CHECK(fb.at({10, 5}) == 10);
    CHECK(fb.at({10, 4}) == 0);
    Framebuffer8 none({30, 30});
    draw_pattern_line(none, {10, 0}, {10, 3}, kPat, 0, &clip);  // fully outside
    CHECK(lit(none).empty());
}

TEST_CASE("movement line: the pattern direction follows the line's direction", "[render][line]") {
    Framebuffer8 down({20, 20});
    movement_line(down, {5, 2}, {5, 9}, kPat, 0, nullptr);
    CHECK(down.at({5, 2}) == 17);  // phase 7 - 0, as is
    Framebuffer8 up({20, 20});
    movement_line(up, {5, 9}, {5, 2}, kPat, 0, nullptr);
    CHECK(up.at({5, 2}) == 17);  // mirrored, phase 0: first entry of the reversed pattern
}

TEST_CASE("colour line: one colour a pixel from the upper end, none left over", "[render][line]") {
    const std::vector<std::uint8_t> colours{21, 22, 23};
    Framebuffer8 down({10, 10});
    draw_colour_line(down, {4, 2}, {4, 7}, colours, nullptr);
    CHECK(lit(down).size() == 3);
    CHECK(down.at({4, 2}) == 21);
    CHECK(down.at({4, 4}) == 23);
    Framebuffer8 up({10, 10});
    draw_colour_line(up, {4, 7}, {4, 2}, colours, nullptr);
    CHECK(up.at({4, 2}) == 21);
}
