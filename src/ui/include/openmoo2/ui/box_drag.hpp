// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The two boxes over the original's map can be pulled aside by their title (Classic, #986, 0x91349,
// docs/re/star-system-popup.md "Interaction"): while the mouse button is held the box follows the pointer and stays
// inside the map window. With the right button the star box goes further down, until only its title looks out.
#include <algorithm>
#include <cstdint>
#include <optional>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/sprite.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

class BoxDrag {
public:
    // The box and where it may stand. `title_rows`: how much of it stays in sight with the right button, 0 = all.
    struct Room {
        render::Rect title{};
        render::Size box{};
        render::ClipRect window{};
        std::int32_t title_rows = 0;
    };
    // True when the event belongs to a drag; `place` is the box's corner and moves with the pointer.
    bool takes(const InputEvent& event, const Room& room, render::Point& place) {
        if (event.type == InputEvent::Type::mouse_down && !hold_ && event.button != MouseButton::middle &&
            room.title.contains(event.pos)) {
            hold_ = Hold{.button = event.button, .from = event.pos, .place = place};
            return true;
        }
        if (!hold_ || event.type == InputEvent::Type::key_down || event.type == InputEvent::Type::mouse_wheel) {
            return false;
        }
        const bool low = hold_->button == MouseButton::right && room.title_rows > 0;
        const render::ClipRect& w = room.window;
        const std::int32_t last_y = w.y2 - (low ? room.title_rows : room.box.h);
        place = {std::clamp(hold_->place.x + event.pos.x - hold_->from.x, w.x1, std::max(w.x1, w.x2 - room.box.w)),
                 std::clamp(hold_->place.y + event.pos.y - hold_->from.y, w.y1, std::max(w.y1, last_y))};
        if (event.type == InputEvent::Type::mouse_up && event.button == hold_->button) {
            hold_.reset();
        }
        return true;
    }
    [[nodiscard]] bool held() const noexcept { return hold_.has_value(); }
    void let_go() noexcept { hold_.reset(); }  // the box stays where it is

private:
    struct Hold {
        MouseButton button = MouseButton::left;
        render::Point from{};   // the press
        render::Point place{};  // the box's corner then
    };
    std::optional<Hold> hold_{};
};

}  // namespace openmoo2::ui
