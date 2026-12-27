// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// A small map of a whole galaxy for the campaign editor (#1638): the stars with the pictures of the galaxy map, the
// homes of the empires and named places. It knows no game, only editor::GalaxyFacts.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openmoo2/editor/galaxy_facts.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/ui/native_look.hpp"

namespace openmoo2::ui {

// Pictures by class (blue to brown, then the black hole) and size, in the colours of the galaxy map.
struct StarMapArt {
    static constexpr std::size_t kClasses = 7;
    static constexpr std::size_t kSizes = 3;
    formats::Vga6Palette colours{};
    std::array<std::array<PixelImage, kSizes>, kClasses> stars{};
};
[[nodiscard]] Expected<StarMapArt, std::string> load_star_map_art(Assets& assets);

// The middle of a star on a map in `area`; the galaxy keeps its shape and stands in the middle.
[[nodiscard]] render::Point star_map_at(const editor::GalaxyFacts& galaxy, render::Rect area, int star) noexcept;
// The star a click means: the nearest one within a few pixels.
[[nodiscard]] std::optional<int> star_map_under(const editor::GalaxyFacts& galaxy, render::Rect area,
                                                render::Point at) noexcept;

// A star with a name beside it.
struct StarMapName {
    int star = -1;
    std::string text{};
    formats::Vga6 colour{};
    bool ring = false;  // somebody's home
};
void draw_star_map(NativePainter& painter, const StarMapArt& art, const editor::GalaxyFacts& galaxy, render::Rect area,
                   const std::vector<StarMapName>& names);

}  // namespace openmoo2::ui
