// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the pointer and the open boxes mark on the galaxy map (docs/re/galaxy-map.md "Marked names and icons"): the name
// of the star under the pointer and of the star whose box is open glows, the fleet icon under the pointer and the one
// whose panel is open play their frames. The original moves these counters while it draws; `MapMarks` holds them as
// they are before one pass, and the drawing works on a copy, so drawing twice shows the same picture.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::ui {

inline constexpr std::size_t kIconFrames = 8;  // frames of a fleet icon
inline constexpr auto kMarkedPictures = static_cast<std::size_t>(sim::kPictureNumbers);

// What the map marks, and the counters of its animations.
struct MapMarks {
    std::optional<std::size_t> hover_star{};
    std::optional<std::size_t> box_star{};  // the star whose box is open
    std::optional<std::size_t> hover_fleet{};
    std::int8_t name = 0;  // -1..3: brightness of a marked name; one step with every marked name drawn
    std::int8_t name_step = 1;
    std::int8_t glow = 0;  // 0..3: the same for a name in the colours of several empires
    std::int8_t glow_step = 1;
    // The next frame of each icon picture: icons of one picture share it, and an unmarked one sets it back.
    std::array<std::uint8_t, kMarkedPictures> icon_frame{1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};

    // Brightness of one marked name, one colour or several.
    struct Shine {
        std::int8_t name = 0;
        std::int8_t glow = 0;
    };
    // A marked name is drawn: its brightness; the counters go on. `several` = in the colours of several empires.
    Shine take_name(bool several) noexcept;
    // An icon is drawn: the frame it shows.
    std::uint8_t take_icon(std::uint8_t picture, bool marked) noexcept;
    // One pass of the map without drawing. `trip_star` = the star the fleet panel's line runs to: its name is drawn as
    // a marked one too.
    void pass(const sim::GalaxyView& view, std::optional<std::size_t> trip_star) noexcept;
};

}  // namespace openmoo2::ui
