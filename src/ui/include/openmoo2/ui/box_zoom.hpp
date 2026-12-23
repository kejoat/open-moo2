// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Larger boxes (#297, docs/design/accessibility.md): a small box over a screen is shown at a whole-number zoom where
// the picture has room for it. Nothing is drawn anew: the box draws as ever, its pixels are found and repeated, and the
// pointer is mapped back onto it.
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// What of the box's frame is enlarged: everything in it but the see-through corners round its outline (#413), or only
// what the box has painted (a panel with a gap beside its handle would take the map behind it along).
enum class ZoomCopy : std::uint8_t { box, painted };

// A box and where its enlarged picture stands.
struct BoxZoom {
    render::Rect box{};   // where the box draws itself, canvas pixels
    render::Rect dest{};  // where it is shown
    std::int32_t factor = 1;
};

// The screens that are boxes with their own clicks only: nothing below them is used while they are open.
[[nodiscard]] bool is_zoomable_box(std::string_view screen) noexcept;

// The largest factor (2 or 3) at which `box` fits into a picture of `picture`, placed round the box's middle and kept
// inside; nullopt = no room, the box stays as it is.
[[nodiscard]] std::optional<BoxZoom> zoom_for(render::Rect box, render::Size picture) noexcept;

// Draws the box (`draw` draws it onto the surface it is given) over what `surface` holds, enlarged if it fits.
[[nodiscard]] std::optional<BoxZoom> draw_zoomed_box(Surface& surface, const std::function<void(Surface&)>& draw,
                                                     ZoomCopy copy = ZoomCopy::box);

// The point of the box that is shown at `at`; points beside the enlarged box stay as they are (they are beside the
// box).
[[nodiscard]] render::Point zoom_source(const BoxZoom& zoom, render::Point at) noexcept;

}  // namespace openmoo2::ui
