// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy map's layer `areas` (#698, docs/design/overlays.md M10): the area every empire controls, with a border in
// its colour. A place belongs to the nearest star whose name stands in an empire's colour on the viewer's map, up to
// kAreaParsecs away. Remake only and off at first; it lies under the names, lines, stars and fleets.
#include <cstdint>
#include <vector>

#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// How far an area reaches from a star. The same for every empire and star: a size that followed an empire's
// technology or colonies would tell something the map does not show.
inline constexpr std::int32_t kAreaParsecs = 4;

inline constexpr std::uint8_t kNobodysArea = 0xFF;

// Whose area each pixel of a rectangle is and how far its middle lies from the area's border.
struct AreaField {
    render::ClipRect box{};              // inclusive
    std::vector<std::uint8_t> colour{};  // row by row: an empire colour number or kNobodysArea
    std::vector<float> inside{};         // pixels to the border; at the outer rim down to -0.5

    [[nodiscard]] std::uint8_t at(render::Point p) const noexcept {
        return colour[static_cast<std::size_t>(p.y - box.y1) * static_cast<std::size_t>(box.x2 - box.x1 + 1) +
                      static_cast<std::size_t>(p.x - box.x1)];
    }
};
[[nodiscard]] AreaField area_field(const sim::GalaxyView& view, const MapViewport& viewport, render::ClipRect box);

// Draws the areas inside the surface's clip.
void draw_map_areas(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport);

}  // namespace openmoo2::ui
