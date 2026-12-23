// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Where the rows of a screen drawn at 640 columns stand in a picture with more than 480 rows (issue #438,
// docs/design/tall-screens.md). Drawing and the pointer both ask here, so they cannot differ.
#include <algorithm>
#include <cstdint>

#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// The rows above `top` stay at the upper edge of the picture, those from `bottom` on at the lower edge, the others
// stand in the middle. `all`: the screen draws every row of the picture itself.
struct FrameRows {
    std::int32_t top = 0;
    std::int32_t bottom = kScreenSize.h;
    bool all = false;

    // The rows the screen draws in a picture of `picture` rows.
    [[nodiscard]] constexpr std::int32_t height(std::int32_t picture) const noexcept {
        return all ? std::max(picture, kScreenSize.h) : kScreenSize.h;
    }
    // The picture's row for a row of the screen.
    [[nodiscard]] constexpr std::int32_t in_picture(std::int32_t row, std::int32_t picture) const noexcept {
        const std::int32_t more = picture - height(picture);
        return row < top ? row : (row >= bottom ? row + more : row + more / 2);
    }
    // The screen's row for a row of the picture. In the empty space beside the middle: the nearest row of the middle.
    [[nodiscard]] constexpr std::int32_t in_screen(std::int32_t row, std::int32_t picture) const noexcept {
        const std::int32_t more = picture - height(picture);
        if (row < top) {
            return row;
        }
        if (bottom < kScreenSize.h && row >= bottom + more) {
            return row - more;
        }
        const std::int32_t middle = row - more / 2;
        const std::int32_t from = top > 0 ? std::max(middle, top) : middle;
        return bottom < kScreenSize.h ? std::min(from, bottom - 1) : from;
    }
};

}  // namespace openmoo2::ui
