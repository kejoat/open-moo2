// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_zoom_screen.hpp"

#include <algorithm>

#include "openmoo2/ui/map_zoom.hpp"

namespace openmoo2::ui {
namespace {

// The original moves the pattern at every third picture: forward for the first twelve pictures, then back. How long a
// picture stays depends on the machine; three screen ticks come close to what the captures show.
constexpr std::uint32_t kTicksPerPicture = 3;
constexpr std::uint32_t kForward = 12;

std::uint8_t pattern_phase(std::uint32_t ticks) noexcept {
    const std::uint32_t pictures = ticks / kTicksPerPicture;
    if (pictures < kForward) {
        return static_cast<std::uint8_t>(pictures / 3);
    }
    return static_cast<std::uint8_t>((kForward / 3 - (pictures - kForward) / 3) & 0xFFU);
}

}  // namespace

render::ClipRect MapZoomScreen::frame() const noexcept {
    const MapViewport& v = map_.viewport();
    return zoom_frame(pointer_, v.scale, zoom_step_scale(map_.zoom_step(), v.whole_scale));
}

Transition MapZoomScreen::handle(const InputEvent& event) {
    if (event.type != InputEvent::Type::key_down) {
        pointer_ = event.pos;
    }
    const bool click = event.type == InputEvent::Type::mouse_down;
    if (click && event.button == MouseButton::right) {
        return Transition::pop();
    }
    switch (map_.zoom_request(event)) {
        case 1:
            map_.set_zoom_step(std::max(map_.zoom_step() - 1, 0));
            return Transition::stay();
        case -1:
            map_.set_zoom_step(map_.zoom_step() + 1);
            return map_.zoom_step() >= static_cast<std::int32_t>(map_.viewport().sprite_step()) ? Transition::pop()
                                                                                                : Transition::stay();
        default:
            break;
    }
    const render::ClipRect area = MapLayout::for_width(canvas_width()).area();
    if (click && event.button == MouseButton::left && event.pos.x >= area.x1 && event.pos.x <= area.x2 &&
        event.pos.y >= area.y1 && event.pos.y <= area.y2) {
        map_.zoom_into(frame());
        return Transition::pop();
    }
    return Transition::stay();
}

Transition MapZoomScreen::tick() {
    ++ticks_;
    return map_.tick();
}

void MapZoomScreen::draw(Surface& surface) {
    draw_zoom_frame(surface, frame(), pattern_phase(ticks_));
}

}  // namespace openmoo2::ui
