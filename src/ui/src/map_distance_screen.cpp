// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_distance_screen.hpp"

#include "map_star_names.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/ui/map_lines.hpp"

namespace openmoo2::ui {
namespace {

constexpr std::size_t kTextFont = 2;
constexpr std::size_t kBlockedFont = 1;
constexpr std::int32_t kTextGap = 10;         // from the second star's centre to the text
constexpr std::int32_t kTextRightMargin = 5;  // the text ends this far left of the map window's right edge at most
// Colour slots 0, 1, 2 and the others.
constexpr std::uint8_t kDistanceText[3] = {112, 114, 113};
constexpr std::uint8_t kBlockedText[3] = {76, 80, 78};
}  // namespace

// The first star's box stays live while the second one is picked.
std::optional<Screen::LiveBox> MapDistanceScreen::live_box() const {
    // The first star's name glows as with its box open, but the pointer marks nothing.
    return LiveBox{.box = {0, 0, canvas_width(), canvas_height()}, .star = from_};
}

// Pointer shape: "from" or "to" over the map.
int MapDistanceScreen::pointer_cursor(render::Point at) const noexcept {
    // The original's regions with the normal pointer: the top, the right panel, the buttons and the very first column
    // (of the left border only that one).
    const MapLayout layout = MapLayout::for_canvas({canvas_width(), canvas_height()});
    const render::ClipRect area = layout.area();
    const bool buttons = at.x >= 11 && at.x <= area.x2 + 90 && at.y >= 434 + layout.extra_rows();
    if (at.y <= 21 || at.x >= area.x2 || at.x <= 0 || buttons) {
        return kPointerNormal;
    }
    return from_ ? kPointerTo : kPointerFrom;
}

// Left click picks the first star, hovering the second; Esc, F9 or right click leave.
Transition MapDistanceScreen::handle(const InputEvent& event) {
    if (event.type == InputEvent::Type::key_down) {
        const bool again = event.key == Key::function && event.number == 9 && !event.alt;
        OPENMOO2_LOG_DEBUG("ui", "star distance: key, leaving {}", event.key == Key::escape || again);
        return event.key == Key::escape || again ? Transition::pop() : Transition::stay();
    }
    if (event.type == InputEvent::Type::mouse_down && event.button == MouseButton::right) {
        OPENMOO2_LOG_DEBUG("ui", "star distance: closed by right click");
        return Transition::pop();
    }
    const auto star = map_.star_at(event.pos);
    if (star && event.type == InputEvent::Type::mouse_down && event.button == MouseButton::left) {
        from_ = star;
        OPENMOO2_LOG_DEBUG("ui", "star distance: from star {}", *star);
    }
    if (star && from_ && star != from_) {
        to_ = star;
    }
    distance_ = from_ && to_ && from_ != to_ ? measure_(*from_, *to_) : StarDistance{};
    return Transition::stay();
}

// The distance text and the running line between the two stars.
void MapDistanceScreen::draw(Surface& surface) {
    const GalaxyMapArt* art = map_.art();
    if (art == nullptr || !art->fonts || !from_ || !to_ || from_ == to_) {
        return;
    }
    const render::ClipRect area = MapLayout::for_canvas(surface.pixels().size()).area();
    const auto at = [&](std::size_t star) {
        const sim::StarSight& s = map_.view().stars[star];
        return map_.viewport().to_screen(s.x, s.y);
    };
    const render::Point to = at(*to_);
    render::TextStyle style;
    style.font = distance_.blocked ? kBlockedFont : kTextFont;
    const std::uint8_t* colours = distance_.blocked ? kBlockedText : kDistanceText;
    style.colours.fill(colours[1]);
    style.colours[0] = colours[0];
    style.colours[2] = colours[2];
    style.outline_style = 4;  // black around every letter
    const std::int32_t width = render::text_width(*art->fonts, style, distance_.text);
    const std::int32_t last = area.x2 - kTextRightMargin;
    const std::int32_t left = to.x + kTextGap + width <= last ? to.x + kTextGap : last + 1 - width;
    render::draw_text(surface.pixels(), *art->fonts, style, {left, to.y}, distance_.text, &area);
    // The original draws this line with the map's own pattern variable (one step a pass, 18.2 a second, measured
    // 2026-12-20: 56 steps in 56 timer ticks), so it moves with the map's lines.
    render::movement_line(surface.pixels(), at(*from_), to, kOwnLinePattern, map_.viewport().animation, &area);
}

}  // namespace openmoo2::ui
