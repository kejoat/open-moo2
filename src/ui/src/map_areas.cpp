// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/map_areas.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>

#include "map_star_names.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/ui/colour_finder.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/map_growth.hpp"

namespace openmoo2::ui {
namespace {

// The dark shade of each old empire colour that an area has where nothing is behind it: entries of the map's palette
// chosen by their hue, dark enough for the names in the same colour. A tint mixed from the bright colour finds no dark
// green and no dark brown in it and shows another empire's colour. None is the colour of a line (map_lines.hpp), or the
// line would be gone inside the area.
constexpr std::uint8_t kGreenShade = 113;
constexpr std::array<std::uint8_t, 8> kAreaShade{148, 98, kGreenShade, 3, 61, 137, 46, 85};
// All darker greens of the palette are colours of lines, so this one is brighter than the other shades and fills only
// one pixel in four of the area. The new colours are made from the green row, as everywhere (EmpireInk): the same for
// them.
// The brighter entries of the same hues for a glow; no colours of lines either.
constexpr std::array<std::uint8_t, 8> kAreaBright{78, 102, kGreenShade, 11, 66, 153, 50, 89};
constexpr int kBehindPercent = 80;  // how much of a star or nebula behind the area is left
constexpr int kLevels = kLineLevels;

// The order in which the pixels of a square of 4 x 4 get a shade that is weaker than full: evenly spread at every
// strength.
constexpr std::array<std::array<std::uint8_t, 4>, 4> kSpread{
    {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}}};

}  // namespace

AreaShade area_shade(const formats::Vga6Palette& palette, std::uint8_t colour) {
    const EmpireInk ink(palette, kMapEmpires, colour);
    const std::uint8_t entry = kAreaShade[ink.row()];
    return {.entry = ink(entry), .bright = ink(kAreaBright[ink.row()]), .sparse = entry == kGreenShade};
}

// The colours of one empire's area.
class AreaInk {
public:
    AreaInk(const formats::Vga6Palette& palette, std::uint8_t colour) : palette_(&palette) {
        const EmpireInk ink(palette, kMapEmpires, colour);
        line_ = ink(kEmpireText[ink.row()][1]);
        const AreaShade area = area_shade(palette, colour);
        shade_ = area.entry;
        bright_ = area.bright;
        sparse_ = area.sparse;
        known_.fill(kUnset);
    }
    // How a pixel of the area looks at that strength: not at all, in the shade, or in the brighter one.
    enum class Tone : std::uint8_t { none, shade, bright };
    [[nodiscard]] Tone tone(std::int32_t x, std::int32_t y, int strength) const noexcept {
        const int turn = kSpread[static_cast<std::size_t>(y & 3)][static_cast<std::size_t>(x & 3)];
        const int glow = std::max(strength - kFullShade, 0);
        if (sparse_) {  // a glow has more dots of the one shade
            return turn < std::min(strength, kFullShade) / 4 + glow / 2 ? Tone::shade : Tone::none;
        }
        return turn < glow ? Tone::bright : turn < strength ? Tone::shade : Tone::none;
    }
    // What is under the area in the area's shade, and `level` of kLevels parts of the border line on top.
    [[nodiscard]] std::uint8_t on(std::uint8_t under, int level, bool bright = false) {
        if (level >= kLevels) {
            return line_;
        }
        const formats::Vga6& behind = (*palette_)[under];
        if (level <= 0 && behind.r + behind.g + behind.b == 0) {
            return bright ? bright_ : shade_;
        }
        const bool glows = bright && level <= 0;
        const auto kind = static_cast<std::size_t>(glows ? kLevels : level);
        std::int16_t& known = known_[kind * 256 + under];
        if (known == kUnset) {
            const formats::Vga6& shade = (*palette_)[glows ? bright_ : shade_];
            const formats::Vga6& line = (*palette_)[line_];
            const auto part = [&](int back, int area, int top) {
                const int tinted = std::min(back * kBehindPercent / 100 + area, 63);
                return static_cast<std::uint8_t>((tinted * (kLevels - level) + top * level) / kLevels);
            };
            known = closest(
                {part(behind.r, shade.r, line.r), part(behind.g, shade.g, line.g), part(behind.b, shade.b, line.b)});
        }
        return static_cast<std::uint8_t>(known);
    }

private:
    static constexpr std::int16_t kUnset = -1;
    static constexpr std::size_t kSteady = 192;  // the frame's colours; boxes over the map change some of the others

    [[nodiscard]] std::int16_t closest(const formats::Vga6& want) const {
        std::int32_t best = std::numeric_limits<std::int32_t>::max();
        std::int16_t found = 0;
        for (std::size_t i = 0; i < kSteady; ++i) {
            const std::int32_t d = colour_distance((*palette_)[i], want);
            if (d < best) {
                best = d;
                found = static_cast<std::int16_t>(i);
            }
        }
        return found;
    }

    const formats::Vga6Palette* palette_;
    bool sparse_ = false;
    std::uint8_t line_ = 0;
    std::uint8_t shade_ = 0;
    std::uint8_t bright_ = 0;
    std::array<std::int16_t, static_cast<std::size_t>(kLevels + 1) * 256> known_{};
};

AreaPlan area_plan(const sim::GalaxyView& view, const MapViewport& viewport, render::ClipRect box, MapAreaStyle style) {
    AreaPlan out{.box = box, .line = line_width(viewport), .style = style};
    const double scale =
        viewport.fine ? viewport.fine->scale : static_cast<double>(std::max<std::uint16_t>(viewport.scale, 1));
    out.reach = kAreaParsecs * sim::kUnitsPerParsec * 10.0 / scale;
    for (const sim::HeldStar& held : sim::held_stars(view)) {
        const sim::StarSight& star = view.stars[held.star];
        const FinePoint c = growing_place(viewport, star.x, star.y);
        const double far = 2.0 * out.reach;  // a star outside the window still shapes the edges inside
        if (c.x + far >= box.x1 && c.x - far <= box.x2 + 1.0 && c.y + far >= box.y1 && c.y - far <= box.y2 + 1.0) {
            out.stars.push_back({c.x, c.y, held.colour});
        }
    }
    std::ranges::stable_sort(out.stars, {}, &AreaStar::x);
    return out;
}

AreaPainter::AreaPainter() = default;
AreaPainter::~AreaPainter() = default;

void AreaPainter::draw(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport, MapAreaStyle style) {
    if (!surface.clip()) {
        return;
    }
    AreaPlan plan = area_plan(view, viewport, *surface.clip(), style);
    if (made_ == 0 || !(plan == plan_)) {
        plan_ = std::move(plan);
        make_area_field(plan_, field_);
        ++made_;
    }
    if (inks_.empty() || !(palette_ == surface.palette())) {
        palette_ = surface.palette();
        inks_.clear();
        inks_.resize(kAllColours);
    }
    const render::ClipRect& box = plan_.box;
    std::size_t i = 0;
    for (std::int32_t y = box.y1; y <= box.y2; ++y) {
        std::uint8_t* out = surface.pixels().row(y).data() + box.x1;
        for (std::int32_t x = box.x1; x <= box.x2; ++x, ++i, ++out) {
            const std::uint8_t mine = field_.colour[i];
            if (mine >= kAllColours) {
                continue;
            }
            std::unique_ptr<AreaInk>& ink = inks_[mine];
            if (!ink) {
                ink = std::make_unique<AreaInk>(palette_, mine);
            }
            const std::uint8_t level = field_.line[i];
            const AreaInk::Tone tone = ink->tone(x, y, field_.strength[i]);
            if (level > 0 || tone != AreaInk::Tone::none) {
                *out = ink->on(*out, level, tone == AreaInk::Tone::bright);
            }
        }
    }
}

}  // namespace openmoo2::ui
