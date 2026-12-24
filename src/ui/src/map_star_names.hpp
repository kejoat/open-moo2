// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The texts and small marks at the stars of the galaxy map (docs/re/galaxy-map.md "Star names", "Marks at a star").
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/map_marks.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::ui {

// Palette indices of colour slots 0 and 1 (the other slots repeat slot 1) per empire colour number, read from DOSBox
// captures, and of the plain names of explored stars.
inline constexpr std::uint8_t kPlainText[2] = {1, 12};
inline constexpr std::uint8_t kEmpireText[8][2] = {{74, 79}, {99, 104},  {111, 116}, {12, 22},
                                                   {63, 67}, {149, 154}, {46, 51},   {86, 91}};

// Pattern of the viewer's own movement lines and of every other green line (docs/re/galaxy-map.md "Movement lines").
inline constexpr render::LinePattern kOwnLinePattern = {110, 111, 114, 116, 116, 114, 111, 110};

[[nodiscard]] std::size_t name_font(std::uint16_t scale) noexcept;
// How wide a star's name is.
[[nodiscard]] std::int32_t map_name_width(const GalaxyMapArt& art, const MapViewport& viewport,
                                          const sim::StarSight& star);
[[nodiscard]] bool has_map_name(const sim::GalaxyView& view, std::size_t star) noexcept;
// Where a star's name stands; for a star without one an empty box where it would begin.
[[nodiscard]] render::Rect map_name_box(render::Size screen, const GalaxyMapArt& art, const sim::GalaxyView& view,
                                        const MapViewport& viewport, std::size_t star);

// The signs beside the colours at one star (#297): where the class letter and the empire shapes go, chosen so that
// they cover no other star's name (#516).
struct StarSigns {
    std::optional<render::Point> letter{};                         // top left corner of the class letter
    std::vector<std::pair<render::Point, std::uint8_t>> shapes{};  // centre and empire colour
};

// One entry per star of the view; none at all without the switch `signs`.
[[nodiscard]] std::vector<StarSigns> layout_map_signs(render::Size screen, const GalaxyMapArt& art,
                                                      const sim::GalaxyView& view, const MapViewport& viewport,
                                                      std::span<const render::Rect> rather_not);

// The letter of a star's class in the language of the signs; empty for a black hole.
[[nodiscard]] std::string_view class_letter(sim::StarClass spectral) noexcept;

// Names go under the star: centred on x + 1, top at y + half the star sprite's width - the star size. `shine` = the
// name is marked. Draws the line under the name of a star the viewer has promised to another empire, too.
void draw_star_name(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, const MapViewport& viewport,
                    std::size_t star, std::span<const StarSigns> signs,
                    const std::optional<MapMarks::Shine>& shine = std::nullopt);

// The words in the upper right corner of the map window during a hyperspace flux, between red lines. `pulse` = the glow
// of the panel's negative values.
void draw_flux_label(Surface& surface, const GalaxyMapArt& art, const sim::GalaxyView& view, std::uint8_t pulse);

// The viewer's gate buildings at a star: small pictures left and right below it.
// `painter`: only while the seamless zoom looks, else null.
void draw_gate_marks(Surface& surface, render::SmoothPainter* painter, const GalaxyMapArt& art,
                     const sim::GalaxyView& view, const MapViewport& viewport);

}  // namespace openmoo2::ui
