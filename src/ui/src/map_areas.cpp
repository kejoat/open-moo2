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
#include "openmoo2/ui/access.hpp"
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

// The order in which the pixels of a square of 8 x 8 get a shade that is weaker than full: evenly spread at every
// strength.
constexpr std::size_t kSpreadSide = 8;
constexpr std::array<std::array<std::uint8_t, kSpreadSide>, kSpreadSide> kSpread = [] {
    std::array<std::array<std::uint8_t, kSpreadSide>, kSpreadSide> out{};
    for (std::size_t y = 0; y < kSpreadSide; ++y) {
        for (std::size_t x = 0; x < kSpreadSide; ++x) {
            std::size_t turn = 0;
            for (std::size_t bit = 0; bit < 3; ++bit) {
                turn = turn * 4 + ((((x ^ y) >> bit) & 1U) * 2 + ((y >> bit) & 1U));
            }
            out[y][x] = static_cast<std::uint8_t>(turn);
        }
    }
    return out;
}();

// With the signs of the accessibility settings an area is strewn with its empire's shape, the one beside the names: a
// square of 32 x 32 with two of them, so that two dark shades which look alike are told apart anywhere in the area.
constexpr std::int32_t kSignField = 32;
constexpr int kSignFrom = kFullShade / 4;  // a weaker shade has none
bool sign_at(std::size_t colour, std::int32_t x, std::int32_t y) noexcept {
    const std::int32_t row = y & (kSignField - 1);
    const std::int32_t half = kSignField / 2;
    const std::int32_t sx = (x + (row >= half ? half : 0)) & (kSignField - 1);
    const std::int32_t sy = row % half;
    return sx < kSignSize && sy < kSignSize && sign_pixel(colour, sx, sy);
}

// The nearest of the frame's colours; boxes over the map change some of the others.
std::uint8_t closest_steady(const formats::Vga6Palette& palette, const formats::Vga6& want) {
    constexpr std::size_t kSteady = 192;
    std::int32_t best = std::numeric_limits<std::int32_t>::max();
    std::size_t found = 0;
    for (std::size_t i = 0; i < kSteady; ++i) {
        const std::int32_t d = colour_distance(palette[i], want);
        if (d < best) {
            best = d;
            found = i;
        }
    }
    return static_cast<std::uint8_t>(found);
}

// The sectors' grid and numbers have no empire's colour.
constexpr formats::Vga6 kGridColour{13, 13, 16};
constexpr formats::Vga6 kNumberColour{25, 26, 30};
// Digits of 3 x 5 pixels, our own: rows from the top, the left pixel is the highest bit.
constexpr std::array<std::array<std::uint8_t, 5>, 10> kDigits{{{7, 5, 5, 5, 7},
                                                               {2, 6, 2, 2, 7},
                                                               {7, 1, 7, 4, 7},
                                                               {7, 1, 3, 1, 7},
                                                               {5, 5, 7, 1, 1},
                                                               {7, 4, 7, 1, 7},
                                                               {7, 4, 7, 5, 7},
                                                               {7, 1, 1, 2, 2},
                                                               {7, 5, 7, 5, 7},
                                                               {7, 5, 7, 1, 7}}};

// The number of a sector in two digits, inside the box.
void draw_number(Surface& surface, const AreaLabel& label, const render::ClipRect& box, std::int32_t dot,
                 std::uint8_t ink) {
    const auto digit = [&](std::int32_t left, int value) {
        for (std::int32_t y = 0; y < 5 * dot; ++y) {
            for (std::int32_t x = 0; x < 3 * dot; ++x) {
                const render::Point p{left + x, label.at.y + y};
                if (((kDigits[static_cast<std::size_t>(value)][static_cast<std::size_t>(y / dot)] >> (2 - x / dot)) &
                     1) != 0 &&
                    p.x >= box.x1 && p.x <= box.x2 && p.y >= box.y1 && p.y <= box.y2) {
                    surface.pixels().row(p.y)[static_cast<std::size_t>(p.x)] = ink;
                }
            }
        }
    };
    digit(label.at.x, label.number / 10 % 10);
    digit(label.at.x + 4 * dot, label.number % 10);
}

}  // namespace

AreaShade area_shade(const formats::Vga6Palette& palette, std::uint8_t colour) {
    const EmpireInk ink(palette, kMapEmpires, colour);
    const std::uint8_t entry = kAreaShade[ink.row()];
    return {.entry = ink(entry), .bright = ink(kAreaBright[ink.row()]), .sparse = entry == kGreenShade};
}

// The colours of one empire's area.
class AreaInk {
public:
    AreaInk(const formats::Vga6Palette& palette, std::uint8_t colour, bool signs)
        : palette_(&palette), colour_(colour), signs_(signs) {
        const EmpireInk ink(palette, kMapEmpires, colour);
        line_ = ink(kEmpireText[ink.row()][1]);
        const AreaShade area = area_shade(palette, colour);
        shade_ = area.entry;
        bright_ = area.bright;
        sparse_ = area.sparse;
        known_.fill(kUnset);
        for (std::size_t i = 0; i < palette.size(); ++i) {  // nothing behind: the shade itself
            if (palette[i].r + palette[i].g + palette[i].b == 0) {
                known_[i] = shade_;
                known_[static_cast<std::size_t>(kLevels) * 256 + i] = bright_;
            }
        }
    }
    // How a pixel of the area looks at that strength: not at all, in the shade, or in the brighter one. `eighths`: of
    // all pixels, what a sparse shade fills at full strength.
    enum class Tone : std::uint8_t { none, shade, bright };
    [[nodiscard]] Tone tone(std::int32_t x, std::int32_t y, int strength, int eighths) const noexcept {
        const int turn = kSpread[static_cast<std::size_t>(y & 7)][static_cast<std::size_t>(x & 7)];
        const int glow = std::max(strength - kFullShade, 0);
        if (signs_ && strength >= kSignFrom && sign_at(colour_, x, y)) {
            return sparse_ ? Tone::shade : Tone::bright;
        }
        if (sparse_) {  // a glow has more dots of the one shade
            return turn < std::min(strength, kFullShade) * eighths / 8 + glow / 2 ? Tone::shade : Tone::none;
        }
        return turn < glow ? Tone::bright : turn < strength ? Tone::shade : Tone::none;
    }
    // What is under the area in the area's shade, and `level` of kLevels parts of the border line on top.
    [[nodiscard]] std::uint8_t on(std::uint8_t under, int level, bool bright = false) {
        if (level >= kLevels) {
            return line_;
        }
        const bool glows = bright && level <= 0;
        const auto kind = static_cast<std::size_t>(glows ? kLevels : level);
        std::int16_t& known = known_[kind * 256 + under];
        if (known == kUnset) {
            const formats::Vga6& behind = (*palette_)[under];
            const formats::Vga6& shade = (*palette_)[glows ? bright_ : shade_];
            const formats::Vga6& line = (*palette_)[line_];
            const auto part = [&](int back, int area, int top) {
                const int tinted = std::min(back * kBehindPercent / 100 + area, 63);
                return static_cast<std::uint8_t>((tinted * (kLevels - level) + top * level) / kLevels);
            };
            known = closest_steady(*palette_, {part(behind.r, shade.r, line.r), part(behind.g, shade.g, line.g),
                                               part(behind.b, shade.b, line.b)});
        }
        return static_cast<std::uint8_t>(known);
    }

private:
    static constexpr std::int16_t kUnset = -1;

    const formats::Vga6Palette* palette_;
    std::uint8_t colour_ = 0;
    bool signs_ = false;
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
    out.unit = 10.0 / scale;
    out.reach = kAreaParsecs * sim::kUnitsPerParsec * out.unit;
    out.origin = viewport.to_screen_exactly(0, 0);
    out.galaxy = {view.width, view.height};
    const std::vector<sim::HeldStar> held = sim::held_stars(view);
    for (const sim::HeldStar& h : held) {
        const sim::StarSight& star = view.stars[h.star];
        const FinePoint c = growing_place(viewport, star.x, star.y);
        const double far = 2.0 * out.reach;  // a star outside the window still shapes the edges inside
        // A sector counts all its stars, however far they are.
        if (style == MapAreaStyle::sectors ||
            (c.x + far >= box.x1 && c.x - far <= box.x2 + 1.0 && c.y + far >= box.y1 && c.y - far <= box.y2 + 1.0)) {
            out.stars.push_back({.x = c.x, .y = c.y, .gx = star.x, .gy = star.y, .colour = h.colour});
        }
    }
    std::ranges::stable_sort(out.stars, {}, &AreaStar::x);
    if (style == MapAreaStyle::corridors) {
        for (const sim::StarLink& link : sim::star_links(view, held)) {
            const sim::StarSight& a = view.stars[link.from];
            const sim::StarSight& b = view.stars[link.to];
            out.bands.push_back({growing_place(viewport, a.x, a.y), growing_place(viewport, b.x, b.y), link.colour});
        }
    }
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
    if (inks_.empty() || !(palette_ == surface.palette()) || signs_ != access_signs()) {
        palette_ = surface.palette();
        signs_ = access_signs();
        inks_.clear();
        inks_.resize(kAllColours);
    }
    const render::ClipRect& box = plan_.box;
    // The dots go with the galaxy, so an area does not flicker while the map glides.
    const auto left = static_cast<std::int32_t>(std::floor(plan_.origin.x));
    const auto top = static_cast<std::int32_t>(std::floor(plan_.origin.y));
    const std::uint8_t grid = closest_steady(palette_, kGridColour);
    const auto empty = [&](std::uint8_t entry) {
        const formats::Vga6& behind = palette_[entry];
        return behind.r + behind.g + behind.b == 0;
    };
    // Glow and dust have no line and are weak at most places, so there a sparse shade gets more dots.
    const int eighths = style == MapAreaStyle::glow || style == MapAreaStyle::dust ? 3 : 2;
    const std::uint8_t* colour = field_.colour.data();
    const std::uint8_t* lines = field_.line.data();
    const std::uint8_t* strengths = field_.strength.data();
    AreaInk* ink = nullptr;  // of the pixel before: mostly it stays the same
    std::uint8_t inked = kNobodysArea;
    for (std::int32_t y = box.y1; y <= box.y2; ++y) {
        std::uint8_t* out = surface.pixels().row(y).data() + box.x1;
        for (std::int32_t x = box.x1; x <= box.x2; ++x, ++out) {
            const std::uint8_t mine = *colour++;
            const std::uint8_t level = *lines++;
            const std::uint8_t strength = *strengths++;
            if (mine >= kAllColours) {
                // The grid lies behind everything the sky has, too.
                if (mine == kGridArea && level > 0 && empty(*out)) {
                    *out = grid;
                }
                continue;
            }
            if (mine != inked) {
                std::unique_ptr<AreaInk>& kept = inks_[mine];
                if (!kept) {
                    kept = std::make_unique<AreaInk>(palette_, mine, signs_);
                }
                ink = kept.get();
                inked = mine;
            }
            const AreaInk::Tone tone = ink->tone(x - left, y - top, strength, eighths);
            if (level > 0 || tone != AreaInk::Tone::none) {
                *out = ink->on(*out, level, tone == AreaInk::Tone::bright);
            }
        }
    }
    if (!field_.labels.empty()) {
        const std::uint8_t figure = closest_steady(palette_, kNumberColour);
        const auto dot = static_cast<std::int32_t>(std::max(std::lround(plan_.line), 1L));
        for (const AreaLabel& label : field_.labels) {
            draw_number(surface, label, box, dot, figure);
        }
    }
}

}  // namespace openmoo2::ui
