// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The galaxy map's layer `areas` (#698, docs/design/overlays.md M10): the area every empire controls, with a border in
// its colour. A place belongs to the nearest star whose name stands in an empire's colour on the viewer's map, up to
// kAreaParsecs away. Remake only and off at first; it lies under the names, lines, stars and fleets.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "openmoo2/core/map_area_style.hpp"
#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/ui/galaxy_map.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::ui {

// How far an area reaches from a star. The same for every empire and star: a size that followed an empire's
// technology or colonies would tell something the map does not show.
inline constexpr std::int32_t kAreaParsecs = 4;

inline constexpr std::uint8_t kNobodysArea = 0xFF;

// A held star on the canvas.
struct AreaStar {
    double x = 0.0;  // exact places in pixels
    double y = 0.0;
    std::int32_t gx = 0;  // the same in the galaxy: a grid asks these, so nothing changes hands while the map glides
    std::int32_t gy = 0;
    std::uint8_t colour = 0;
    friend bool operator==(const AreaStar&, const AreaStar&) = default;
};

// A band between two stars of one empire (the style "corridors").
struct AreaBand {
    FinePoint from{};
    FinePoint to{};
    std::uint8_t colour = 0;
    friend bool operator==(const AreaBand&, const AreaBand&) = default;
};

// Everything the areas are worked out from. Two pictures with the same plan have the same areas.
struct AreaPlan {
    std::vector<AreaStar> stars{};  // from left to right
    std::vector<AreaBand> bands{};  // the lowest first
    FinePoint origin{};             // where the galaxy's top-left corner is on the canvas
    double unit = 1.0;              // pixels per galaxy unit
    render::ClipRect box{};         // inclusive
    double reach = 0.0;             // how far an area goes from its star, in pixels
    double line = 1.0;              // how wide the border is
    MapAreaStyle style = MapAreaStyle::soft;
    friend bool operator==(const AreaPlan&, const AreaPlan&) = default;
};
[[nodiscard]] AreaPlan area_plan(const sim::GalaxyView& view, const MapViewport& viewport, render::ClipRect box,
                                 MapAreaStyle style);

inline constexpr int kLineLevels = 8;  // steps between a pixel without the border line and one fully on it
// The level of a pixel `inside` pixels from the border, for a line that goes `line` pixels into the area.
[[nodiscard]] int line_level(float inside, float line) noexcept;

// How strong the shade is: up to kFullShade the share of pixels (of 64) that have it, above that all have it and so
// many more of 64 are brighter. The palette has no steps between a dark shade and black, so a soft edge is made of
// dots.
inline constexpr int kFullShade = 64;
inline constexpr int kMostStrength = 104;

// Whose area each pixel of the plan's box is, row by row, how strong its shade is and how much of it a line covers.
struct AreaField {
    render::ClipRect box{};
    std::vector<std::uint8_t> colour{};    // an empire colour number or kNobodysArea
    std::vector<std::uint8_t> line{};      // 0 .. kLineLevels
    std::vector<std::uint8_t> strength{};  // 0 .. kMostStrength
    // Memory of the styles, kept for the next time: asking for it anew costs more than the work in it.
    std::vector<float> work{};
    std::vector<std::vector<float>> heights{};
    std::vector<std::vector<float>> depths{};

    [[nodiscard]] std::uint8_t at(render::Point p) const noexcept {
        return colour[static_cast<std::size_t>(p.y - box.y1) * static_cast<std::size_t>(box.x2 - box.x1 + 1) +
                      static_cast<std::size_t>(p.x - box.x1)];
    }
};
// Works the field out anew in the plan's style (map_area_fields.cpp); it keeps the memory `field` has.
void make_area_field(const AreaPlan& plan, AreaField& field);

// How many of the next `most` pixels are nobody's: most of a map often is, so they are passed over eight at a time.
[[nodiscard]] std::size_t nobodys_run(const std::uint8_t* colour, std::size_t most) noexcept;

// The palette entry an empire's area is filled with where nothing is behind it, and the brighter one of a glow; sparse
// = the shade is bright itself, and fills one pixel in four.
struct AreaShade {
    std::uint8_t entry = 0;
    std::uint8_t bright = 0;
    bool sparse = false;
};
[[nodiscard]] AreaShade area_shade(const formats::Vga6Palette& palette, std::uint8_t colour);

class AreaInk;

// Draws the areas inside the surface's clip and keeps what stays the same: the field while its plan is the same (the
// map stands, or the letters of a zoom fade), the mixed colours while the palette is. One belongs to one map screen.
class AreaPainter {
public:
    AreaPainter();
    ~AreaPainter();
    AreaPainter(const AreaPainter&) = delete;
    AreaPainter& operator=(const AreaPainter&) = delete;
    void draw(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport, MapAreaStyle style);
    // How often the field was worked out (tests).
    [[nodiscard]] std::size_t fields_made() const noexcept { return made_; }

private:
    AreaPlan plan_{};
    AreaField field_{};
    formats::Vga6Palette palette_{};
    int eighths_ = 0;                               // how thick the inks lay a sparse shade
    std::vector<std::unique_ptr<AreaInk>> inks_{};  // by empire colour
    std::size_t made_ = 0;
};

}  // namespace openmoo2::ui
