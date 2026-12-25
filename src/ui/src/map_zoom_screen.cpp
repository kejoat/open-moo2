// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_zoom_screen.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/map_zoom.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::ui {
namespace {

// The original moves the pattern at every third picture: forward for the first twelve pictures, then back. A picture is
// one pass of its loop, one timer tick (18.2 a second), as on the galaxy map.
constexpr std::uint32_t kForward = 12;

std::uint8_t pattern_phase(std::uint32_t pictures) noexcept {
    if (pictures < kForward) {
        return static_cast<std::uint8_t>(pictures / 3);
    }
    return static_cast<std::uint8_t>((kForward / 3 - (pictures - kForward) / 3) & 0xFFU);
}

}  // namespace

// The rectangle under the pointer for the next zoom step.
render::ClipRect MapZoomScreen::frame() const noexcept {
    const MapViewport& v = map_.viewport();
    return zoom_frame(pointer_, v.scale, zoom_step_scale(map_.zoom_step(), v.whole_scale));
}

// The original's table of regions ends the map one column and one row before the window does (0x17A175).
int MapZoomScreen::pointer_cursor(render::Point at) const noexcept {
    const render::ClipRect area = MapLayout::for_canvas({canvas_width(), canvas_height()}).area();
    return at.x >= area.x1 && at.x < area.x2 && at.y >= area.y1 && at.y < area.y2 ? kPointerNone : kPointerNormal;
}

// Right click leaves; zoom keys change the step; a click in the map zooms in.
Transition MapZoomScreen::handle(const InputEvent& event) {
    if (event.type != InputEvent::Type::key_down) {
        pointer_ = event.pos;
    }
    const bool click = event.type == InputEvent::Type::mouse_down;
    if (click && event.button == MouseButton::right) {
        OPENMOO2_LOG_DEBUG("ui", "zoom: closed by right click");
        return Transition::pop();
    }
    switch (map_.zoom_request(event)) {
        case 1:
            map_.set_zoom_step(std::max(map_.zoom_step() - 1, 0));
            OPENMOO2_LOG_DEBUG("ui", "zoom: step {}", map_.zoom_step());
            return Transition::stay();
        case -1:
            map_.set_zoom_step(map_.zoom_step() + 1);
            OPENMOO2_LOG_DEBUG("ui", "zoom: step {}", map_.zoom_step());
            return map_.zoom_step() >= static_cast<std::int32_t>(map_.viewport().sprite_step()) ? Transition::pop()
                                                                                                : Transition::stay();
        default:
            break;
    }
    const render::ClipRect area = MapLayout::for_canvas({canvas_width(), canvas_height()}).area();
    if (click && event.button == MouseButton::left && event.pos.x >= area.x1 && event.pos.x <= area.x2 &&
        event.pos.y >= area.y1 && event.pos.y <= area.y2) {
        OPENMOO2_LOG_DEBUG("ui", "zoom: into the frame, step {}", map_.zoom_step());
        map_.zoom_into(frame());
        return Transition::pop();
    }
    return Transition::stay();
}

// Keeps the frame's pattern and the map moving.
Transition MapZoomScreen::tick() {
    if (passes_.tick()) {
        ++pictures_;
    }
    return map_.tick();
}

void MapZoomScreen::draw(Surface& surface) {
    draw_zoom_frame(surface, frame(), pattern_phase(pictures_), map_.left_palette());
}

}  // namespace openmoo2::ui
