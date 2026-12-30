// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/pointer.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/assets.hpp"

namespace openmoo2::ui {

bool has_pointer_picture(const formats::PaletteEntry& images, int number) noexcept {
    return number >= 1 && number <= kPointerCount &&
           std::ranges::any_of(images.cursors[static_cast<std::size_t>(number - 1)],
                               [](std::uint8_t dot) { return dot != 0; });
}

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

bool draw_pointer(render::Framebuffer8& target, const formats::PaletteEntry& images, int number, render::Point at,
                  int percent, std::int32_t hot) noexcept {
    if (percent == 100) {
        return draw_pointer(target, images, number, at);
    }
    if (number < 1 || number > kPointerCount || percent <= 0) {
        return false;
    }
    const auto& image = images.cursors[static_cast<std::size_t>(number - 1)];
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    const std::int32_t side = kSide * percent / 100;
    const std::int32_t back = hot == 0 ? 0 : hot - ((2 * hot + 1) * percent / 200);  // the middle of the dot stays
    const auto of = [percent](std::int32_t i) { return std::min(((2 * i + 1) * 100 - 1) / (2 * percent), kSide - 1); };
    for (std::int32_t y = 0; y < side; ++y) {
        for (std::int32_t x = 0; x < side; ++x) {
            const std::uint8_t index = image[static_cast<std::size_t>(of(y) * kSide + of(x))];
            if (index != 0) {
                target.put({at.x + back + x, at.y + back + y}, index);
            }
        }
    }
    return true;
}

std::shared_ptr<const formats::PaletteEntry> pointer_from(const render::Sprite& picture) {
    auto out = std::make_shared<formats::PaletteEntry>();
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    render::Framebuffer8 image(picture.size);
    render::draw_sprite(image, picture, {0, 0}, nullptr);
    for (auto& cursor : out->cursors) {
        for (std::int32_t y = 0; y < std::min(image.height(), kSide); ++y) {
            for (std::int32_t x = 0; x < std::min(image.width(), kSide); ++x) {
                cursor[static_cast<std::size_t>(y * kSide + x)] = image.at({x, y});
            }
        }
    }
    return out;
}

std::shared_ptr<const formats::PaletteEntry> pointer_of_palette(Assets& assets, std::size_t palette) {
    auto images = assets.font_palette(palette);
    if (!images) {
        OPENMOO2_LOG_WARN("ui", "mouse pointer of palette {}: {}", palette, images.error());
        return nullptr;
    }
    return *images;
}

std::shared_ptr<const formats::PaletteEntry> pointer_of_picture(Assets& assets, std::string_view archive,
                                                                std::size_t entry) {
    auto picture = assets.sprite(archive, entry, 0);
    if (!picture) {
        OPENMOO2_LOG_WARN("ui", "mouse pointer of {} {}: {}", archive, entry, picture.error());
        return nullptr;
    }
    return pointer_from(**picture);
}

}  // namespace openmoo2::ui
