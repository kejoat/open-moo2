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
constexpr std::size_t kSpreadSide = 8;  // not an empire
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

}  // namespace

AreaShade area_shade(const formats::Vga6Palette& palette, std::uint8_t colour) {
    const EmpireInk ink(palette, kMapEmpires, colour);
    const std::uint8_t entry = kAreaShade[ink.row()];
    return {.entry = ink(entry), .bright = ink(kAreaBright[ink.row()]), .sparse = entry == kGreenShade};
}

// The colours of one empire's area. A look is a table from what lies under a pixel to what is shown there: the shade
// with 0 .. kLevels - 1 parts of the border line on top, the brighter shade, or nothing at all.
class AreaInk {
public:
    static constexpr std::uint8_t kBright = kLevels;
    static constexpr std::uint8_t kNothing = kLevels + 1;

    // `eighths`: of all pixels, what a sparse shade fills at full strength.
    AreaInk(const formats::Vga6Palette& palette, std::uint8_t colour, int eighths)
        : palette_(&palette), colour_(colour) {
        const EmpireInk ink(palette, kMapEmpires, colour);
        line_ = ink(kEmpireText[ink.row()][1]);
        const AreaShade area = area_shade(palette, colour);
        shade_ = area.entry;
        bright_ = area.bright;
        sparse_ = area.sparse;
        for (int strength = 0; strength <= kMostStrength; ++strength) {
            const int glow = std::max(strength - kFullShade, 0);
            // A glow has more dots of a sparse shade, of the others some brighter ones.
            const int dots = sparse_ ? std::min(strength, kFullShade) * eighths / 8 + glow / 2 : strength;
            for (int turn = 0; turn < static_cast<int>(kTurns); ++turn) {
                looks_[static_cast<std::size_t>(strength) * kTurns + static_cast<std::size_t>(turn)] =
                    !sparse_ && turn < glow ? kBright
                    : turn < dots           ? std::uint8_t{0}
                                            : kNothing;
            }
        }
        shown_.fill(kUnset);
        for (std::size_t i = 0; i < palette.size(); ++i) {
            shown_[std::size_t{kNothing} * 256 + i] = static_cast<std::int16_t>(i);
            if (palette[i].r + palette[i].g + palette[i].b == 0) {  // nothing behind: the shade itself
                shown_[i] = shade_;
                shown_[std::size_t{kBright} * 256 + i] = bright_;
            }
        }
    }
    [[nodiscard]] std::uint8_t line() const noexcept { return line_; }
    // The look of a pixel without a line at that strength. `turn` is its place in kSpread.
    [[nodiscard]] std::uint8_t look(int strength, int turn) const noexcept {
        return looks_.data()[static_cast<std::size_t>(strength) * kTurns + static_cast<std::size_t>(turn)];
    }
    // The same where the empire's sign may lie.
    [[nodiscard]] std::uint8_t look_with_sign(std::int32_t x, std::int32_t y, int strength, int turn) const noexcept {
        if (strength >= kSignFrom && sign_at(colour_, x, y)) {
            return sparse_ ? std::uint8_t{0} : kBright;
        }
        return look(strength, turn);
    }
    // What is shown where `under` lies. No question that depends on the pattern of the dots: this is asked for nearly
    // every pixel of the map, and a processor guesses such a pattern wrong.
    [[nodiscard]] std::uint8_t on(std::uint8_t under, std::uint8_t look) {
        const std::int16_t known = shown_.data()[std::size_t{look} * 256 + under];
        return known != kUnset ? static_cast<std::uint8_t>(known) : mix(under, look);
    }

private:
    static constexpr std::int16_t kUnset = -1;
    static constexpr std::size_t kTurns = kSpreadSide * kSpreadSide;

    std::uint8_t mix(std::uint8_t under, std::uint8_t look) {
        const int level = look == kBright ? 0 : look;
        const formats::Vga6& behind = (*palette_)[under];
        const formats::Vga6& shade = (*palette_)[look == kBright ? bright_ : shade_];
        const formats::Vga6& line = (*palette_)[line_];
        const auto part = [&](int back, int area, int top) {
            const int tinted = std::min(back * kBehindPercent / 100 + area, 63);
            return static_cast<std::uint8_t>((tinted * (kLevels - level) + top * level) / kLevels);
        };
        const std::uint8_t mixed = closest_steady(
            *palette_,
            {part(behind.r, shade.r, line.r), part(behind.g, shade.g, line.g), part(behind.b, shade.b, line.b)});
        shown_[std::size_t{look} * 256 + under] = mixed;
        return mixed;
    }

    const formats::Vga6Palette* palette_;
    std::uint8_t colour_ = 0;
    bool sparse_ = false;
    std::uint8_t line_ = 0;
    std::uint8_t shade_ = 0;
    std::uint8_t bright_ = 0;
    std::array<std::int16_t, (std::size_t{kNothing} + 1) * 256> shown_{};
    std::array<std::uint8_t, (static_cast<std::size_t>(kMostStrength) + 1) * kTurns> looks_{};
};

AreaPlan area_plan(const sim::GalaxyView& view, const MapViewport& viewport, render::ClipRect box, MapAreaStyle style) {
    AreaPlan out{.box = box, .line = line_width(viewport), .style = style};
    const double scale =
        viewport.fine ? viewport.fine->scale : static_cast<double>(std::max<std::uint16_t>(viewport.scale, 1));
    out.unit = 10.0 / scale;
    out.reach = kAreaParsecs * sim::kUnitsPerParsec * out.unit;
    out.origin = viewport.to_screen_exactly(0, 0);
    const std::vector<sim::HeldStar> held = sim::held_stars(view);
    for (const sim::HeldStar& h : held) {
        const sim::StarSight& star = view.stars[h.star];
        const FinePoint c = growing_place(viewport, star.x, star.y);
        const double far = 2.0 * out.reach;  // a star outside the window still shapes the edges inside
        if (c.x + far >= box.x1 && c.x - far <= box.x2 + 1.0 && c.y + far >= box.y1 && c.y - far <= box.y2 + 1.0) {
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
    // Glow and dust have no line and are weak at most places, so there a sparse shade gets more dots.
    const int eighths = style == MapAreaStyle::glow || style == MapAreaStyle::dust ? 3 : 2;
    if (inks_.empty() || !(palette_ == surface.palette()) || eighths_ != eighths) {
        palette_ = surface.palette();
        eighths_ = eighths;
        inks_.clear();
        inks_.resize(kAllColours);
    }
    const render::ClipRect& box = plan_.box;
    // The dots go with the galaxy, so an area does not flicker while the map glides.
    const auto left = static_cast<std::int32_t>(std::floor(plan_.origin.x));
    const auto top = static_cast<std::int32_t>(std::floor(plan_.origin.y));
    const std::size_t length = box.x2 < box.x1 ? 0 : static_cast<std::size_t>(box.x2 - box.x1 + 1);
    const bool signs = access_signs();
    AreaInk* ink = nullptr;  // of the pixel before: mostly it stays the same
    std::uint8_t inked = kNobodysArea;
    for (std::int32_t y = box.y1; y <= box.y2; ++y) {
        std::uint8_t* row = surface.pixels().row(y).data() + box.x1;
        const std::uint8_t* turns = kSpread[static_cast<std::size_t>((y - top) & 7)].data();
        const std::size_t first = static_cast<std::size_t>(y - box.y1) * length;
        const std::uint8_t* colour = field_.colour.data() + first;
        const std::uint8_t* lines = field_.line.data() + first;
        const std::uint8_t* strengths = field_.strength.data() + first;
        for (std::size_t i = nobodys_run(colour, length); i < length; ++i) {
            const std::uint8_t mine = colour[i];
            if (mine >= kAllColours) {
                i += nobodys_run(colour + i + 1, length - i - 1);
                continue;
            }
            if (mine != inked) {
                std::unique_ptr<AreaInk>& kept = inks_[mine];
                if (!kept) {
                    kept = std::make_unique<AreaInk>(palette_, mine, eighths);
                }
                ink = kept.get();
                inked = mine;
            }
            if (const std::uint8_t level = lines[i]; level > 0) {
                row[i] = level >= kLevels ? ink->line() : ink->on(row[i], level);
                continue;
            }
            const std::int32_t x = box.x1 + static_cast<std::int32_t>(i) - left;
            const int turn = turns[x & 7];
            const std::uint8_t look =
                signs ? ink->look_with_sign(x, y - top, strengths[i], turn) : ink->look(strengths[i], turn);
            row[i] = ink->on(row[i], look);
        }
    }
}

}  // namespace openmoo2::ui
