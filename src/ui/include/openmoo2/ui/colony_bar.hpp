// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scroll bar of the colonies list in the Remake (#2987): the original's blue bar, tidied. Buttons, track and handle
// stand on one axis, the metal goes from end to end, and the ends of the track are round and lie over the handle. The
// arrows are moved and mended at run time from the player's own pictures, the metal is drawn in greys of our own. It
// only draws: the list says which row is the first one.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {

class Surface;

inline constexpr render::Size kColonyBarButton{9, 18};
inline constexpr std::int32_t kColonyBarLeast = 7;  // rows of the handle in a very long list

// The arrows and colours for one palette.
struct ColonyBarArt {
    std::shared_ptr<const render::Sprite> up{}, down{}, up_pressed{}, down_pressed{};
    std::array<std::uint8_t, 256> greys{};  // the palette's number for a grey of 8 bits
    // The silver of the round ends over the black track and the light, middle and dark blue of the handle: by the
    // silver's own grey (0..121).
    std::array<std::array<std::uint8_t, 122>, 4> ends{};
};
// Null when the arrows are not as large as those of the game: then the list keeps the original's bar.
[[nodiscard]] std::shared_ptr<const ColonyBarArt> make_colony_bar(const formats::Vga6Palette& palette,
                                                                  const render::Sprite& up,
                                                                  const render::Sprite& up_pressed);

// Where its parts stand on a canvas.
struct ColonyBarPlace {
    std::int32_t left = 0;             // the first column of the track
    std::int32_t top = 0, bottom = 0;  // the first and the last open row of the track
    [[nodiscard]] render::Point up() const noexcept { return {left, top - 24}; }
    [[nodiscard]] render::Point down() const noexcept { return {left, bottom + 7}; }
    [[nodiscard]] render::Rect field() const noexcept { return {left, top, kColonyBarButton.w, bottom - top + 1}; }
};
[[nodiscard]] ColonyBarPlace colony_bar_place(const ColoniesListLayout& layout) noexcept;

// The first and the last row of the handle; it touches the ends of the track at the ends of the list. Nothing to draw
// (last < first) for a list that fits.
struct ColonyBarHandle {
    std::int32_t first = 0, last = -1;
};
[[nodiscard]] ColonyBarHandle colony_bar_handle(const ColoniesListLayout& layout, std::size_t count,
                                                std::size_t first) noexcept;

// The metal, the track and the handle; the buttons are the list's.
void draw_colony_bar(Surface& surface, const ColonyBarArt& art, const ColoniesListLayout& layout, std::size_t count,
                     std::size_t first);

}  // namespace openmoo2::ui
