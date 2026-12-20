// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The race relations screen on a canvas wider than 640 columns (issue #164, docs/design/widescreen.md): the portraits
// with their mood bars stay at the outer edges in their size, the plates with the treaties and the spies become wider.
// At 640 columns everything is the original's.
#include <cstddef>
#include <cstdint>

#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/help_areas.hpp"

namespace openmoo2::ui {

// By how much the original's positions move. Panels 0..3 stand at the left, 4..6 at the right.
struct RacesPlaces {
    std::int32_t width = 640;

    // Odd or too small widths are corrected.
    [[nodiscard]] static RacesPlaces for_width(std::int32_t canvas_width) noexcept;
    [[nodiscard]] std::int32_t extra() const noexcept { return width - 640; }
    // Each half of the screen is wider by this.
    [[nodiscard]] std::int32_t half() const noexcept { return extra() / 2; }

    // The portrait, the mood bar and its knob.
    [[nodiscard]] std::int32_t portrait_x(std::size_t panel) const noexcept { return panel < 4 ? 0 : extra(); }
    // The left edge of the plates, the middle of the treaty text ...
    [[nodiscard]] std::int32_t plate_x(std::size_t panel) const noexcept { return panel < 4 ? 0 : half(); }
    [[nodiscard]] std::int32_t text_x(std::size_t panel) const noexcept { return plate_x(panel) + half() / 2; }
    // ... and the three spy mode buttons: at the left end of the plate, in the middle and at the right end.
    [[nodiscard]] std::int32_t mode_x(std::size_t panel, std::size_t mode) const noexcept {
        return plate_x(panel) + half() * static_cast<std::int32_t>(mode) / 2;
    }
    // Bottom right: the four buttons, the spy and the agent value, RETURN.
    [[nodiscard]] std::int32_t buttons_x() const noexcept { return half(); }
    [[nodiscard]] std::int32_t spy_x() const noexcept { return half() + half() / 4; }
    [[nodiscard]] std::int32_t agent_x() const noexcept { return half() + half() / 2 + half() / 4; }
    [[nodiscard]] std::int32_t return_x() const noexcept { return extra(); }

    [[nodiscard]] ScreenHelp help() const;

    friend bool operator==(const RacesPlaces&, const RacesPlaces&) = default;
};

// The background in the layout's width. Its holes stay holes.
[[nodiscard]] render::Sprite make_wide_races_background(const render::Sprite& background, const RacesPlaces& places);

}  // namespace openmoo2::ui
