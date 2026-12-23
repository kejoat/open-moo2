// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Pictures made taller by repeating rows of their own.
#include "openmoo2/ui/tall_picture.hpp"

#include <algorithm>
#include <cstddef>

namespace openmoo2::ui {

std::vector<std::int32_t> inserted_rows(std::span<const RowInsert> inserts, std::int32_t height) {
    std::vector<std::int32_t> out;
    std::int32_t next = 0;
    const auto copy_to = [&](std::int32_t end) {
        for (; next < end; ++next) {
            out.push_back(next);
        }
    };
    for (const RowInsert& i : inserts) {
        copy_to(i.before);
        const std::int32_t length = std::max(i.last - i.first, 1);
        for (std::int32_t left = i.count; left > 0; --left) {  // rows still to come, this one included
            out.push_back(i.first + length - 1 - (left - 1) % length);
        }
    }
    copy_to(height);
    return out;
}

render::Framebuffer8 make_tall_picture(const render::Framebuffer8& picture, std::span<const PictureZone> zones,
                                       std::int32_t height) {
    if (height <= picture.height()) {
        return picture;
    }
    render::Framebuffer8 out({picture.width(), height}, 0);
    for (const PictureZone& zone : zones) {
        const std::vector<std::int32_t> from = inserted_rows(zone.inserts, picture.height());
        const std::int32_t left = std::clamp(zone.left, 0, picture.width());
        const std::int32_t right = std::clamp(zone.right, left, picture.width());
        const auto rows = std::min(static_cast<std::int32_t>(from.size()), height);
        for (std::int32_t y = 0; y < rows; ++y) {
            const auto source = picture.row(from[static_cast<std::size_t>(y)])
                                    .subspan(static_cast<std::size_t>(left), static_cast<std::size_t>(right - left));
            std::ranges::copy(source, out.row(y).begin() + left);
        }
    }
    return out;
}

std::int32_t row_shift(std::span<const RowInsert> inserts, std::int32_t row) noexcept {
    std::int32_t shift = 0;
    for (const RowInsert& i : inserts) {
        shift += row >= i.before ? i.count : 0;
    }
    return shift;
}

render::Rect tall_rect(render::Rect rect, std::span<const RowInsert> inserts) noexcept {
    if (rect.h <= 0) {
        return rect;
    }
    const std::int32_t top = rect.y + row_shift(inserts, rect.y);
    const std::int32_t last = rect.y + rect.h - 1;
    return {rect.x, top, rect.w, last + row_shift(inserts, last) - top + 1};
}

}  // namespace openmoo2::ui
