// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A made-up painting of a hall for the tests of the player's own pictures (#904): a brown wall, dark round windows,
// black doors that touch some of them. Drawn here; nothing of it comes from a real picture.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openmoo2/formats/png.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/picture_windows.hpp"

namespace openmoo2::test {

// Sets a pixel of an RGB picture.
inline void set_pixel(formats::RgbImage& picture, std::int32_t x, std::int32_t y, std::uint8_t r, std::uint8_t g,
                      std::uint8_t b) {
    if (x < 0 || y < 0 || x >= static_cast<std::int32_t>(picture.width) ||
        y >= static_cast<std::int32_t>(picture.height)) {
        return;
    }
    const std::size_t at = ((static_cast<std::size_t>(y) * picture.width) + static_cast<std::size_t>(x)) * 3;
    picture.rgb[at] = r;
    picture.rgb[at + 1] = g;
    picture.rgb[at + 2] = b;
}

// `pairs` windows on each side, the outer ones larger, in the order of the seats.
inline std::vector<render::PictureWindow> hall_windows(render::Size size, int pairs = 6) {
    std::vector<render::PictureWindow> out;
    for (int k = 0; k < pairs; ++k) {
        const std::int32_t x = size.w * (5 + (7 * k)) / 100;
        const std::int32_t w = size.w * (7 - (k / 2)) / 100;
        const std::int32_t h = size.h * (20 - (2 * k)) / 100;
        const std::int32_t y = size.h * (20 + (2 * k)) / 100;
        out.push_back({x, y, w, h, 150});
        out.push_back({size.w - 1 - x, y, w, h, -150});
    }
    return out;
}

// The painting with those windows.
inline formats::RgbImage painted_hall(render::Size size, const std::vector<render::PictureWindow>& windows) {
    formats::RgbImage out{static_cast<std::uint32_t>(size.w), static_cast<std::uint32_t>(size.h), {}};
    out.rgb.resize(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 3);
    for (std::int32_t y = 0; y < size.h; ++y) {
        for (std::int32_t x = 0; x < size.w; ++x) {
            const auto shade = static_cast<std::uint8_t>(((x * 7) + (y * 13)) % 23);
            set_pixel(out, x, y, static_cast<std::uint8_t>(120 + shade), static_cast<std::uint8_t>(90 + shade), 60);
        }
    }
    for (const render::PictureWindow& w : windows) {
        // A door below the window, black, and a thin dark grey line that joins the two.
        for (std::int32_t y = w.y; y < size.h * 8 / 10; ++y) {
            for (std::int32_t x = w.x - (w.w / 4); y > size.h / 2 && x < w.x + (w.w / 4); ++x) {
                set_pixel(out, x, y, 6, 6, 6);
            }
            set_pixel(out, w.x, y, 36, 36, 38);
        }
        const double a = w.w / 2.0;
        const double b = w.h / 2.0;
        const double lean = w.lean / 1000.0;
        for (std::int32_t y = w.y - w.h; y <= w.y + w.h; ++y) {
            for (std::int32_t x = w.x - w.w; x <= w.x + w.w; ++x) {
                const double u = (x - w.x) / a;
                const double v = (y - w.y) / b;
                if (((u * u) - (2 * lean * u * v) + (v * v)) <= 1 - (lean * lean)) {
                    set_pixel(out, x, y, 36, 36, 38);
                }
            }
        }
    }
    return out;
}

}  // namespace openmoo2::test
