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
// green and no dark brown in it and shows another empire's colour.
constexpr std::array<std::uint8_t, 8> kAreaShade{148, 98, 111, 4, 61, 137, 46, 85};
// The new colours are made from the green row, as everywhere (EmpireInk). The palette has an exact shade of all five
// only for this entry of it, a brighter one: it fills one pixel in four of the area.
constexpr std::uint8_t kNewAreaShade = 113;
constexpr int kBehindPercent = 80;  // how much of a star or nebula behind the area is left
constexpr int kLevels = 8;          // steps between a pixel without the border line and one fully on it

// The colours of one empire's area.
class AreaInk {
public:
    AreaInk(const formats::Vga6Palette& palette, std::uint8_t colour)
        : palette_(&palette), sparse_(is_new_colour(colour)) {
        const EmpireInk ink(palette, kMapEmpires, colour);
        line_ = ink(kEmpireText[ink.row()][1]);
        shade_ = ink(sparse_ ? kNewAreaShade : kAreaShade[ink.row()]);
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

// A held star on the canvas.
struct Holder {
    float x = 0.0F;
    float y = 0.0F;
    std::uint8_t colour = 0;
};
constexpr std::uint16_t kNone = 0xFFFF;

// The nearest star of a pixel and the nearest one of another empire, with the squares of their distances.
struct Nearest {
    float first = std::numeric_limits<float>::max();
    float other = std::numeric_limits<float>::max();
    std::uint16_t star = kNone;
    std::uint16_t rival = kNone;
};

}  // namespace

// Every star claims the pixels of its disc that no nearer star has.
AreaField area_field(const sim::GalaxyView& view, const MapViewport& viewport, render::ClipRect box) {
    AreaField out{.box = box};
    const std::int32_t width = box.x2 - box.x1 + 1;
    const std::int32_t height = box.y2 - box.y1 + 1;
    if (width <= 0 || height <= 0) {
        return out;
    }
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<Nearest> nearest(pixels);
    std::vector<Holder> holders;
    const double scale =
        viewport.fine ? viewport.fine->scale : static_cast<double>(std::max<std::uint16_t>(viewport.scale, 1));
    const double reach = kAreaParsecs * sim::kUnitsPerParsec * 10.0 / scale;
    const double rim = reach + kHalfPixel;  // half a pixel more, for the soft edge of the line
    for (const sim::HeldStar& held : sim::held_stars(view)) {
        const sim::StarSight& star = view.stars[held.star];
        const FinePoint c = growing_place(viewport, star.x, star.y);
        const auto id = static_cast<std::uint16_t>(holders.size());
        holders.push_back({static_cast<float>(c.x), static_cast<float>(c.y), held.colour});
        const auto pixel = [](double v) { return static_cast<std::int32_t>(std::floor(std::clamp(v, -1e6, 1e6))); };
        const std::int32_t top = std::max(box.y1, pixel(c.y - rim));
        const std::int32_t bottom = std::min(box.y2, pixel(c.y + rim));
        for (std::int32_t y = top; y <= bottom; ++y) {
            const double dy = y + kHalfPixel - c.y;
            const double left_over = rim * rim - dy * dy;
            if (left_over <= 0.0) {
                continue;
            }
            const double half = std::sqrt(left_over);
            const std::int32_t first = std::max(box.x1, pixel(c.x - half + kHalfPixel));
            const std::int32_t last = std::min(box.x2, pixel(c.x + half - kHalfPixel));
            Nearest* n = nearest.data() + static_cast<std::size_t>(y - box.y1) * static_cast<std::size_t>(width);
            n += std::max(first - box.x1, 0);
            const auto high = static_cast<float>(dy * dy);
            auto dx = static_cast<float>(first + kHalfPixel - c.x);
            for (std::int32_t x = first; x <= last; ++x, ++n, dx += 1.0F) {
                const float d = dx * dx + high;
                const bool same = n->star != kNone && holders[n->star].colour == held.colour;
                if (d < n->first) {
                    if (!same) {
                        n->other = n->first;
                        n->rival = n->star;
                    }
                    n->first = d;
                    n->star = id;
                } else if (!same && d < n->other) {
                    n->other = d;
                    n->rival = id;
                }
            }
        }
    }
    // The border: the rim of the disc or the line in the middle between the two stars, whichever is nearer.
    out.colour.assign(pixels, kNobodysArea);
    out.inside.assign(pixels, 0.0F);
    for (std::size_t i = 0; i < pixels; ++i) {
        const Nearest& n = nearest[i];
        if (n.star == kNone) {
            continue;
        }
        const Holder& own = holders[n.star];
        float inside = static_cast<float>(reach) - std::sqrt(n.first);
        if (n.rival != kNone) {
            const Holder& rival = holders[n.rival];
            const float apart = std::hypot(own.x - rival.x, own.y - rival.y);
            inside = std::min(inside, (n.other - n.first) / (2.0F * std::max(apart, 1.0F)));
        }
        out.colour[i] = own.colour;
        out.inside[i] = inside;
    }
    return out;
}

void draw_map_areas(Surface& surface, const sim::GalaxyView& view, const MapViewport& viewport) {
    if (!surface.clip()) {
        return;
    }
    const render::ClipRect clip = *surface.clip();
    const AreaField field = area_field(view, viewport, clip);
    const auto width = static_cast<float>(line_width(viewport));
    std::array<std::unique_ptr<AreaInk>, kAllColours> inks{};
    std::size_t i = 0;
    for (std::int32_t y = clip.y1; y <= clip.y2; ++y) {
        std::uint8_t* out = surface.pixels().row(y).data() + clip.x1;
        for (std::int32_t x = clip.x1; x <= clip.x2; ++x, ++i, ++out) {
            const std::uint8_t mine = field.colour[i];
            if (mine >= kAllColours) {
                continue;
            }
            if (!inks[mine]) {
                inks[mine] = std::make_unique<AreaInk>(surface.palette(), mine);
            }
            // How much of the pixel the line covers: it reaches from the border `width` pixels into the area.
            const float inside = field.inside[i];
            const float cover = std::min(inside + 0.5F, width - inside + 0.5F);
            const int level = std::clamp(static_cast<int>(std::lround(cover * kLevels)), 0, kLevels);
            if (level > 0 || (inside >= 0.0F && inks[mine]->fills(x, y))) {
                *out = inks[mine]->on(*out, level);
            }
        }
    }
}

}  // namespace openmoo2::ui
