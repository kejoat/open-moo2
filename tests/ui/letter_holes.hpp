// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The holes of drawn letters (A, B, P, R ...), as a player sees them: places that the strokes close in on all sides.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace letter_holes {

// How many pixels inside closed letters are free: no more than `most` of 16 parts covered. `cover` gives the cover of
// a pixel; one that is covered by half or more is a stroke.
inline std::int32_t free_pixels(std::int32_t w, std::int32_t h,
                                const std::function<std::int32_t(std::int32_t, std::int32_t)>& cover,
                                std::int32_t most = 1) {
    constexpr std::int32_t kStroke = 8;
    const auto index = [&](std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
    };
    std::vector<bool> seen(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), false);
    std::int32_t out = 0;
    for (std::int32_t y0 = 0; y0 < h; ++y0) {
        for (std::int32_t x0 = 0; x0 < w; ++x0) {
            // All places that hang together with this one, and whether they reach the edge.
            std::vector<std::pair<std::int32_t, std::int32_t>> todo{{x0, y0}};
            bool closed = true;
            std::int32_t free = 0;
            while (!todo.empty()) {
                const auto [x, y] = todo.back();
                todo.pop_back();
                if (x < 0 || y < 0 || x >= w || y >= h) {
                    closed = false;
                    continue;
                }
                if (seen[index(x, y)] || cover(x, y) >= kStroke) {
                    continue;
                }
                seen[index(x, y)] = true;
                free += cover(x, y) <= most ? 1 : 0;
                todo.insert(todo.end(), {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}});
            }
            out += closed ? free : 0;
        }
    }
    return out;
}

}  // namespace letter_holes
