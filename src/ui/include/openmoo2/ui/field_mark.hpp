// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Playing without a mouse (Remake, docs/design/play-without-mouse.md): the places of a window a mark can stand on, the
// way from one to the next, and the mark itself. The screen stack moves it and presses; a window only names its places.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

class Surface;

// The colour of the mark: that of the window's own lettering, metal for windows of grey buttons.
enum class MarkLight : std::uint8_t { metal, green, orange };

// Where the mark can stand on a screen now, in the coordinates of Screen::handle(). A press clicks the middle of the
// place, so only what a click may do belongs here.
struct MarkFields {
    std::vector<render::Rect> places{};  // in the order of Tab
    std::size_t first = 0;               // where the mark appears
    // What Page Up and Page Down click; none = the window gets these keys itself.
    std::optional<render::Rect> page_up{};
    std::optional<render::Rect> page_down{};
    MarkLight light = MarkLight::metal;
    bool own_light = false;  // the window lights the pointed place itself: only the corners are added
    bool anywhere = false;   // no places, a click wherever it is goes on: Enter, Space and Escape do that
};

// The ways the mark can go.
enum class MarkStep : std::uint8_t { left, right, up, down, next, previous };

// What a key means for the mark: arrows, Tab, Shift + Tab; none for every other key and with Ctrl or Alt.
[[nodiscard]] std::optional<MarkStep> mark_step(const InputEvent& event) noexcept;
// Enter or Space, without Ctrl or Alt.
[[nodiscard]] bool mark_presses(const InputEvent& event) noexcept;

// The place the mark goes to from `from`: the nearest in that direction, all those in its row or column before others.
// With none there it goes round to the far end of the same row or column, and stays when there is none either.
[[nodiscard]] std::size_t next_place(std::span<const render::Rect> places, std::size_t from, MarkStep step) noexcept;

// Ticks of the screen clock: a window that has just come up does not take the Enter that was meant for the one before;
// every such press begins them anew.
inline constexpr std::int32_t kMarkRestTicks = 20;

inline constexpr std::int32_t kMarkReach = 3;  // so many pixels the mark takes outside of its place

// Draws the mark: the place as if its lamp were on, and four corners round it that fade towards their ends, as the
// original draws them round the planet under the pointer (docs/re/star-system-popup.md "Brackets").
void draw_field_mark(Surface& surface, const render::Rect& place, MarkLight light = MarkLight::metal,
                     bool own_light = false);

}  // namespace openmoo2::ui
