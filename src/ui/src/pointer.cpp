// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {

// Draws a mouse pointer of the data; false for an unknown number.
bool draw_pointer(render::Framebuffer8& target, const formats::PaletteEntry& images, int number,
                  render::Point at) noexcept {
    if (number < 1 || number > kPointerCount) {
        return false;
    }
    const auto& image = images.cursors[static_cast<std::size_t>(number - 1)];
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    for (std::int32_t y = 0; y < kSide; ++y) {
        for (std::int32_t x = 0; x < kSide; ++x) {
            const std::uint8_t index = image[static_cast<std::size_t>(y * kSide + x)];
            if (index != 0) {
                target.put({at.x + x, at.y + y}, index);  // put() ignores pixels outside the target
            }
        }
    }
    return true;
}

}  // namespace openmoo2::ui
