// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
//
// Screens whose landscape stands at the bottom of a higher canvas (#506): what is compared with the same screen at 480
// rows, and the change of the height while the screen is open.
#pragma once

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>

#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/screen_stack.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::test {

// More rows than 480: the common monitors, one row, the largest.
inline constexpr std::array<std::int32_t, 6> kMoreRows{1, 45, 53, 60, 120, 240};

// The pixels in which two pictures differ: rows first .. last - 1 of `low`, `shift` rows further down in `high`.
inline int differing(const ui::Surface& low, const ui::Surface& high, std::int32_t first, std::int32_t last,
                     std::int32_t shift) {
    int count = 0;
    for (std::int32_t y = first; y < last; ++y) {
        for (std::int32_t x = 0; x < low.width(); ++x) {
            count += low.pixels().at({x, y}) != high.pixels().at({x, y + shift}) ? 1 : 0;
        }
    }
    return count;
}

// `make` gives a new screen. After every change of the height it draws as one that was opened at that height.
template <class Make>
void check_height_change(Make make) {
    for (const std::int32_t width : {640, 960}) {
        ui::ScreenStack kept;
        kept.set_canvas({width, 720});
        kept.push(make());
        for (const std::int32_t height : {720, 533, 480, 600, 900}) {
            CAPTURE(width, height);
            kept.set_canvas({width, height});
            ui::ScreenStack fresh;
            fresh.set_canvas({width, height});
            fresh.push(make());
            ui::Surface a;
            ui::Surface b;
            kept.draw(a);
            fresh.draw(b);
            REQUIRE(a.pixels().size() == b.pixels().size());
            CHECK(differing(a, b, 0, a.height(), 0) == 0);
        }
    }
}

}  // namespace openmoo2::test
