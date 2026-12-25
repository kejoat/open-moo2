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

constexpr double kHalfPixel = 0.5;
// The dark shade of each old empire colour that an area has where nothing is behind it: entries of the map's palette
// chosen by their hue, dark enough for the names in the same colour. A tint mixed from the bright colour finds no dark
// green and no dark brown in it and shows another empire's colour. None is the colour of a line (map_lines.hpp), or the
// line would be gone inside the area.
constexpr std::uint8_t kGreenShade = 113;
constexpr std::array<std::uint8_t, 8> kAreaShade{148, 98, kGreenShade, 3, 61, 137, 46, 85};
// All darker greens of the palette are colours of lines, so this one is brighter than the other shades and fills only
// one pixel in four of the area. The new colours are made from the green row, as everywhere (EmpireInk): the same for
// them.
constexpr int kBehindPercent = 80;  // how much of a star or nebula behind the area is left
constexpr int kLevels = kLineLevels;

// The nearest star on a part of a row.
struct Part {
    double from = 0.0;
    std::size_t star = 0;
};

constexpr float kDeep = 1e9F;  // no border near

// The first pixel whose middle is at or after `x`.
std::int32_t pixel_from(double x) noexcept {
    return static_cast<std::int32_t>(std::ceil(std::clamp(x, -1e6, 1e6) - kHalfPixel));
}

}  // namespace

AreaShade area_shade(const formats::Vga6Palette& palette, std::uint8_t colour) {
    const EmpireInk ink(palette, kMapEmpires, colour);
    const std::uint8_t entry = kAreaShade[ink.row()];
    return {.entry = ink(entry), .sparse = entry == kGreenShade};
}

// The colours of one empire's area.
class AreaInk {
public:
    AreaInk(const formats::Vga6Palette& palette, std::uint8_t colour) : palette_(&palette) {
        const EmpireInk ink(palette, kMapEmpires, colour);
        line_ = ink(kEmpireText[ink.row()][1]);
        const AreaShade area = area_shade(palette, colour);
        shade_ = area.entry;
        sparse_ = area.sparse;
        known_.fill(kUnset);
    }
    // Whether this pixel of the area shows its shade.
    [[nodiscard]] bool fills(std::int32_t x, std::int32_t y) const noexcept {
        return !sparse_ || (x % 2 == 0 && y % 2 == 0);
    }
    // What is under the area in the area's shade, and `level` of kLevels parts of the border line on top.
    [[nodiscard]] std::uint8_t on(std::uint8_t under, int level) {
        if (level >= kLevels) {
            return line_;
        }
        const formats::Vga6& behind = (*palette_)[under];
        if (level <= 0 && behind.r + behind.g + behind.b == 0) {
            return shade_;
        }
        std::int16_t& known = known_[static_cast<std::size_t>(level) * 256 + under];
        if (known == kUnset) {
            const formats::Vga6& shade = (*palette_)[shade_];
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
    std::array<std::int16_t, static_cast<std::size_t>(kLevels) * 256> known_{};
};

AreaPlan area_plan(const sim::GalaxyView& view, const MapViewport& viewport, render::ClipRect box) {
    AreaPlan out{.box = box, .line = line_width(viewport)};
    const double scale =
        viewport.fine ? viewport.fine->scale : static_cast<double>(std::max<std::uint16_t>(viewport.scale, 1));
    out.reach = kAreaParsecs * sim::kUnitsPerParsec * 10.0 / scale;
    for (const sim::HeldStar& held : sim::held_stars(view)) {
        const sim::StarSight& star = view.stars[held.star];
        const FinePoint c = growing_place(viewport, star.x, star.y);
        const double far = out.reach + 1.0;
        if (c.x + far >= box.x1 && c.x - far <= box.x2 + 1.0 && c.y + far >= box.y1 && c.y - far <= box.y2 + 1.0) {
            out.stars.push_back({c.x, c.y, held.colour});
        }
    }
    std::ranges::stable_sort(out.stars, {}, &AreaStar::x);
    return out;
}

// Row by row. Along a row the squares of the distances to the stars are parabolas of the same shape, so the nearest
// star changes at one place between two of them: the row falls into parts, one per star. The distance to the line in
// the middle between two stars grows evenly along a row, so the pixels near a border are found without looking at the
// others.
void make_area_field(const AreaPlan& plan, AreaField& field) {
    const render::ClipRect& box = plan.box;
    field.box = box;
    const std::int32_t width = box.x2 - box.x1 + 1;
    const std::int32_t height = box.y2 - box.y1 + 1;
    if (width <= 0 || height <= 0) {
        field.colour.clear();
        field.line.clear();
        return;
    }
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    field.colour.assign(pixels, kNobodysArea);
    field.line.assign(pixels, 0);
    const std::vector<AreaStar>& stars = plan.stars;
    const double rim = plan.reach + kHalfPixel;  // half a pixel more, for the soft edge of the line
    const double near = plan.line + kHalfPixel;  // from the border: farther in there is no line
    // The stars of other empires near enough to share a border.
    struct Rival {
        std::size_t star = 0;
        double apart = 1.0;
    };
    std::vector<std::vector<Rival>> rivals(stars.size());
    for (std::size_t a = 0; a < stars.size(); ++a) {
        for (std::size_t b = 0; b < stars.size(); ++b) {
            const double apart = std::hypot(stars[a].x - stars[b].x, stars[a].y - stars[b].y);
            if (stars[a].colour != stars[b].colour && apart >= 1.0 && apart < 2.0 * rim) {
                rivals[a].push_back({b, apart});
            }
        }
    }
    std::vector<Part> parts;
    std::vector<float> inside(static_cast<std::size_t>(width), kDeep);  // pixels to the border, where it is near
    for (std::int32_t y = box.y1; y <= box.y2; ++y) {
        const double row = y + kHalfPixel;
        const auto high = [&](std::size_t k) { return (row - stars[k].y) * (row - stars[k].y); };
        parts.clear();
        for (std::size_t k = 0; k < stars.size(); ++k) {
            if (high(k) >= rim * rim) {
                continue;
            }
            // Where this star becomes nearer than the last part's; a part that would begin behind that place is gone.
            double from = -std::numeric_limits<double>::infinity();
            bool nowhere = false;
            while (!parts.empty()) {
                const AreaStar& last = stars[parts.back().star];
                const double step = stars[k].x - last.x;
                if (step <= 0.0) {  // exactly above each other
                    if (high(k) >= high(parts.back().star)) {
                        nowhere = true;
                        break;
                    }
                    parts.pop_back();
                    continue;
                }
                from = (last.x + stars[k].x) / 2.0 + (high(k) - high(parts.back().star)) / (2.0 * step);
                if (from > parts.back().from) {
                    break;
                }
                parts.pop_back();
                from = -std::numeric_limits<double>::infinity();
            }
            if (!nowhere) {
                parts.push_back({from, k});
            }
        }
        const std::size_t begin = static_cast<std::size_t>(y - box.y1) * static_cast<std::size_t>(width);
        for (std::size_t p = 0; p < parts.size(); ++p) {
            const AreaStar& own = stars[parts[p].star];
            const double high_here = high(parts[p].star);
            const double half = std::sqrt(rim * rim - high_here);
            const double to = p + 1 < parts.size() ? parts[p + 1].from : std::numeric_limits<double>::infinity();
            const std::int32_t first = std::max(box.x1, pixel_from(std::max(own.x - half, parts[p].from)));
            const std::int32_t last = std::min(box.x2, pixel_from(std::min(own.x + half, to)) - 1);
            if (first > last) {
                continue;
            }
            const auto at = [&](std::int32_t x) { return static_cast<std::size_t>(x - box.x1); };
            std::fill_n(field.colour.begin() + static_cast<std::ptrdiff_t>(begin + at(first)), last - first + 1,
                        own.colour);
            const auto closer = [&](std::int32_t x, double distance) {
                inside[at(x)] = std::min(inside[at(x)], static_cast<float>(distance));
            };
            // The rim of the disc, on both sides.
            const double deep = plan.reach - near;
            const double calm = deep > 0.0 && deep * deep > high_here ? std::sqrt(deep * deep - high_here) : 0.0;
            const auto rim_at = [&](std::int32_t x) {
                closer(x, plan.reach - std::hypot(x + kHalfPixel - own.x, row - own.y));
            };
            const std::int32_t left_end = std::min(last, pixel_from(own.x - calm));
            const std::int32_t right_start = std::max(first, pixel_from(own.x + calm) - 1);
            for (std::int32_t x = first; x <= left_end; ++x) {
                rim_at(x);
            }
            for (std::int32_t x = std::max(right_start, left_end + 1); x <= last; ++x) {
                rim_at(x);
            }
            // The lines in the middle to the stars of other empires.
            for (const Rival& r : rivals[parts[p].star]) {
                const AreaStar& other = stars[r.star];
                const double slope = (own.x - other.x) / r.apart;
                const double at_zero = (other.x * other.x - own.x * own.x + high(r.star) - high_here) / (2.0 * r.apart);
                std::int32_t a = first;
                std::int32_t b = last;
                if (std::abs(slope) > 1e-9) {
                    const double edge = (near - at_zero) / slope;  // here the line is just out of reach
                    if (slope > 0.0) {
                        b = std::min(b, pixel_from(edge));
                    } else {
                        a = std::max(a, pixel_from(edge) - 1);
                    }
                } else if (at_zero >= near) {
                    continue;
                }
                for (std::int32_t x = a; x <= b; ++x) {
                    closer(x, at_zero + slope * (x + kHalfPixel));
                }
            }
            // How much of a pixel the line covers: it reaches from the border `line` pixels into the area.
            for (std::int32_t x = first; x <= last; ++x) {
                float& distance = inside[at(x)];
                if (distance >= kDeep) {
                    continue;
                }
                const float cover = std::min(distance + 0.5F, static_cast<float>(plan.line) - distance + 0.5F);
                const int level = std::clamp(static_cast<int>(std::lround(cover * kLevels)), 0, kLevels);
                field.line[begin + at(x)] = static_cast<std::uint8_t>(level);
                if (level == 0 && distance < 0.0F) {
                    field.colour[begin + at(x)] = kNobodysArea;
                }
                distance = kDeep;
            }
        }
    }
}

AreaPainter::AreaPainter() = default;
AreaPainter::~AreaPainter() = default;

void AreaPainter::draw(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport) {
    if (!surface.clip()) {
        return;
    }
    AreaPlan plan = area_plan(view, viewport, *surface.clip());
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
            if (level > 0 || ink->fills(x, y)) {
                *out = ink->on(*out, level);
            }
        }
    }
}

}  // namespace openmoo2::ui
