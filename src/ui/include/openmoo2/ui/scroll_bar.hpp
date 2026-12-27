// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The scroll bars of the original (#275, docs/re/planets-list.md "Scroll bar", docs/re/colonies-list.md "Scroll
// position"). Two kinds exist: the planets list, the fleets screen, the ship officers and the fleet panel keep a bar
// whose centre follows the pointer and whose list follows the bar; the colonies list, the box with the colonies and the
// refit popup turn the pointer's height straight into a row, so that the bar's lower end follows the pointer.
#include <algorithm>
#include <cstdint>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/input.hpp"

namespace openmoo2::ui {

// A vertical scroll bar with the original's arithmetic.
struct ScrollBar {
    std::int32_t visible = 1;    // rows in the window
    std::int32_t track = 1;      // the track's height in pixels
    std::int32_t total = 0;      // rows in the list
    std::int32_t first = 0;      // the first visible row
    std::int32_t position = 0;   // the bar's centre, counted up from the track's lower end
    std::int32_t previous = -1;  // `position` at the last pass, -1 before the first one
    std::int32_t committed = 0;  // the position `first` was last taken from
    bool loose = false;          // `misplace` put it where it does not fit the first row
    // A list with more rows than the track has pixels (#1796): the original's bar moves by 0 pixels a row there, and
    // its height ends at 0. Such a list gets a bar that can be seen, with places and rows in proportion. Only the fleet
    // panel of Classic, with more than 306 ships at one star, can come so far there and keeps the original's way.
    bool whole = true;

    static constexpr std::int32_t kLeastHeight = 8;  // of the bar of such a list
    [[nodiscard]] bool long_list() const noexcept { return whole && total > track && total > visible; }
    [[nodiscard]] std::int32_t height() const noexcept;
    [[nodiscard]] std::int32_t top() const noexcept;  // the bar's upper end, counted down from the track's
    // One drawing pass: a bar moved more than half its height since the last commit moves the list with it, and a
    // position outside the track is pulled back into it.
    void pass() noexcept;
    void scroll(std::int32_t rows) noexcept;  // the arrows: row by row, the bar by whole steps of track / total
    // The pointer holds the bar's field, `y` pixels below the track's upper end.
    void hold(std::int32_t y) noexcept;
    // Another fleet is shown, as the original does it (docs/re/original-bugs.md V188): the place of the first row,
    // taken with the bar's height `bar_height`; `first_row` stays when the new list reaches that far, else 0.
    void misplace(std::int32_t rows, std::int32_t first_row, std::int32_t bar_height) noexcept;
    // The list was changed or scrolled without the bar: puts the bar where the arrows would have left it.
    void follow(std::int32_t rows, std::int32_t first_row) noexcept;
};

// The first row for a pointer `y` pixels below the upper end of a track of `height` pixels: the value counts the rows
// below the window from the track's lower end. `total` rows of which `visible` fit.
[[nodiscard]] constexpr std::int32_t row_at_height(std::int32_t y, std::int32_t height, std::int32_t total,
                                                   std::int32_t visible) noexcept {
    const std::int32_t last = std::max(total - visible, 0);
    return last - std::clamp((height - std::clamp(y, 0, height)) * total / height, 0, last);
}

// Whether the left button holds a bar: from a press on its field to the release. A pointer that leaves the field leaves
// the bar where it is until it comes back.
class BarHold {
public:
    // `field` stands `dx` columns further right (wide canvas).
    [[nodiscard]] bool takes(const InputEvent& event, render::Rect field, std::int32_t dx = 0) noexcept {
        field.x += dx;
        const bool left = event.button == MouseButton::left;
        if (event.type == InputEvent::Type::mouse_down) {
            held_ = left && field.contains(event.pos);
            return held_;
        }
        if (event.type == InputEvent::Type::mouse_up && left) {
            held_ = false;
        }
        return held_ && event.type == InputEvent::Type::mouse_move && field.contains(event.pos);
    }
    [[nodiscard]] bool held() const noexcept { return held_; }
    void let_go() noexcept { held_ = false; }

private:
    bool held_ = false;
};

}  // namespace openmoo2::ui
