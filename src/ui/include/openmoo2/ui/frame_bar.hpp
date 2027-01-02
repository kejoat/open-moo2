// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A scroll bar built into the metal frame of a screen (Remake, #2986; docs/design/native-look.md "The bar in a frame"):
// a button of 25 rows at each end, a dark well between them without a gap, and a silver handle with three grooves. It
// is our own drawing. Its shades are looked up in the palette of the screen, so nothing of the game is in here. It only
// draws: where the handle stands and what a click does is the business of the list (scroll_bar.hpp).
#include <array>
#include <cstdint>
#include <memory>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::ui {

class Surface;

inline constexpr std::int32_t kFrameBarWidth = 19;         // with the two rails of 3 columns
inline constexpr std::int32_t kFrameBarButtonHeight = 25;  // of each button
inline constexpr std::int32_t kFrameBarLeastHandle = 19;   // both ends, the three grooves and a plain row beside them

// The bar in the colours of one palette.
struct FrameBarArt {
    std::array<std::uint8_t, 128> inks{};  // the palette's number by the letter of a shade (frame_bar.cpp)
    std::shared_ptr<const render::Sprite> up{}, down{}, up_pressed{}, down_pressed{};  // solid, with the rails
};
[[nodiscard]] std::shared_ptr<const FrameBarArt> make_frame_bar(const formats::Vga6Palette& palette);

// Where a bar stands. The handle's track has one row of the well above and below it.
struct FrameBarPlace {
    render::Point at{};      // the upper left corner of the upper button
    std::int32_t track = 0;  // rows the handle moves in
    [[nodiscard]] render::Point up() const noexcept { return at; }
    [[nodiscard]] std::int32_t track_top() const noexcept { return at.y + kFrameBarButtonHeight + 1; }
    [[nodiscard]] render::Point down() const noexcept { return {at.x, track_top() + track + 1}; }
    [[nodiscard]] std::int32_t height() const noexcept { return down().y + kFrameBarButtonHeight - at.y; }
};

// The handle as the list counts it, `top` rows below the track's upper end.
struct FrameBarHandle {
    std::int32_t top = 0;
    std::int32_t height = 0;
    friend bool operator==(const FrameBarHandle&, const FrameBarHandle&) = default;
};
// As it is drawn: never lower than its grooves need, and still from one end of the track to the other.
[[nodiscard]] FrameBarHandle shown_handle(FrameBarHandle handle, std::int32_t track) noexcept;

// Draws the well, the handle (lighter while the mouse holds it) and both buttons as they are when nothing presses them.
void draw_frame_bar(Surface& surface, const FrameBarArt& art, const FrameBarPlace& place, FrameBarHandle handle,
                    bool held);

}  // namespace openmoo2::ui
