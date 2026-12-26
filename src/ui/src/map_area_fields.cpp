// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The styles of the areas on the galaxy map (#698, docs/design/map-areas.md): each is one step from a plan to a field,
// whose every pixel is, how strong its shade is and how much of it a line covers. No colours here, and no game. This
// file has those that follow the distance to the stars (soft, glow, dust), map_area_shapes.cpp the others.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "map_area_styles.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/map_areas.hpp"

namespace openmoo2::ui {
namespace {

// ---- soft areas ----------------------------------------------------------------------------------------------------
// Every empire has a height at every place: the reach minus the distance to its nearest star, with the edges between
// its stars smoothed. An area is where the empire's height is above zero and above the others'. So two empires meet in
// one line, which bends smoothly, and a corner is rounded where a line meets the rim or a third empire.

constexpr double kJoin = 0.8;     // how far around the notch between two stars of an empire is filled, in reaches
constexpr double kCorner = 0.25;  // the same for the corners of an area
constexpr double kGlow = 0.2;     // how far the glow goes from the border into the area
constexpr int kCell = 4;          // the heights are worked out every so many pixels, between them they change evenly

// The larger of two heights, with a round edge where they are about the same; and the smaller one.
float smooth_max(float a, float b, float round) noexcept {
    const float near = std::max(round - std::abs(a - b), 0.0F) / round;
    return std::max(a, b) + near * near * round / 4.0F;
}
float smooth_min(float a, float b, float round) noexcept {
    return -smooth_max(-a, -b, round);
}

// The heights of the empires at the corners of the cells.
struct Heights {
    std::size_t columns = 0;
    std::vector<std::uint8_t> colours{};   // the empires that have one
    std::vector<std::vector<float>> of{};  // by empire, row by row
    float none = 0.0F;                     // where an empire has no star near
};

Heights heights_of(const AreaPlan& plan, std::size_t cells_x, std::size_t cells_y) {
    Heights out{.columns = cells_x + 1};
    const auto join = static_cast<float>(kJoin * plan.reach);
    out.none = -join - 2.0F * kCell;
    // In the order of the colours, not of the stars: where three empires meet the order counts a little, and it must
    // not change when a star far outside the window comes into the plan.
    for (const AreaStar& star : plan.stars) {
        if (std::ranges::find(out.colours, star.colour) == out.colours.end()) {
            out.colours.push_back(star.colour);
        }
    }
    std::ranges::sort(out.colours);
    out.of.assign(out.colours.size(), std::vector<float>((cells_x + 1) * (cells_y + 1), out.none));
    for (const AreaStar& star : plan.stars) {
        const auto at = std::ranges::find(out.colours, star.colour);
        std::vector<float>& height = out.of[static_cast<std::size_t>(at - out.colours.begin())];
        const double far = plan.reach - out.none;
        const auto node = [](double v, std::size_t most) {
            return static_cast<std::size_t>(std::clamp(v / kCell, 0.0, static_cast<double>(most)));
        };
        const double x0 = star.x - plan.box.x1;
        const double y0 = star.y - plan.box.y1;
        if (x0 + far < 0.0 || y0 + far < 0.0) {
            continue;
        }
        const std::size_t last_x = node(x0 + far, cells_x);
        const std::size_t last_y = node(y0 + far, cells_y);
        for (std::size_t j = node(y0 - far, cells_y); j <= last_y; ++j) {
            const auto dy = static_cast<float>(static_cast<double>(j * kCell) - y0);
            for (std::size_t i = node(x0 - far, cells_x); i <= last_x; ++i) {
                const auto dx = static_cast<float>(static_cast<double>(i * kCell) - x0);
                const float here = static_cast<float>(plan.reach) - std::sqrt(dx * dx + dy * dy);
                float& known = height[j * out.columns + i];
                if (here > out.none) {
                    // Far outside the area the edge gets sharp, or the height would jump where a star's reach ends.
                    const float deep = 2.0F * (std::min(known, here) - out.none);
                    known = smooth_max(known, here, std::clamp(deep, 0.01F, join));
                }
            }
        }
    }
    return out;
}

// One empire's heights at the four corners of a cell.
struct Corners {
    std::size_t empire = 0;
    float a = 0.0F, b = 0.0F, c = 0.0F, d = 0.0F;  // top left, top right, bottom left, bottom right

    [[nodiscard]] float high() const noexcept { return std::max({a, b, c, d}); }
    [[nodiscard]] float low() const noexcept { return std::min({a, b, c, d}); }
    [[nodiscard]] float at(float x, float y) const noexcept {  // x and y from 0 to 1
        const float top = a + (b - a) * x;
        return top + (c + (d - c) * x - top) * y;
    }
};

// How deep a place of a cell is inside the area of empire `own` (an index of `near`), in about pixels: its height above
// the rim, or half of what it is above another empire, whichever is less, with round corners. It changes without a jump
// from cell to cell, also where a far empire's height begins.
float depth_at(const std::array<Corners, kAllColours>& near, std::size_t n, std::size_t own, float x, float y,
               float corner) noexcept {
    const float mine = near[own].at(x, y);
    float inside = mine;
    for (std::size_t p = 0; p < n; ++p) {
        if (p != own) {
            inside = smooth_min(inside, (mine - near[p].at(x, y)) / 2.0F, corner);
        }
    }
    return inside;
}

void soft_field(const AreaPlan& plan, std::size_t width, std::size_t height, AreaField& field) {
    const std::size_t cells_x = (width + kCell - 1) / kCell;
    const std::size_t cells_y = (height + kCell - 1) / kCell;
    const Heights heights = heights_of(plan, cells_x, cells_y);
    const auto corner = static_cast<float>(kCorner * plan.reach);
    const auto line = static_cast<float>(plan.line);
    const float glow = std::max(static_cast<float>(kGlow * plan.reach), 1.0F);
    const float calm = line + glow + 1.0F;       // so far from every border there is only the even shade
    const float rival = 2.0F * (calm + corner);  // an empire that much lower does not matter
    std::array<Corners, kAllColours> near{};
    for (std::size_t j = 0; j < cells_y; ++j) {
        const std::size_t bottom = std::min(height, (j + 1) * kCell);
        for (std::size_t i = 0; i < cells_x; ++i) {
            // Who matters in this cell.
            std::size_t n = 0;
            float best = 0.0F;
            for (std::size_t e = 0; e < heights.of.size() && n < near.size(); ++e) {
                const float* at = heights.of[e].data() + j * heights.columns + i;
                const Corners c{e, at[0], at[1], at[heights.columns], at[heights.columns + 1]};
                if (c.high() > heights.none) {
                    near[n++] = c;
                    best = std::max(best, c.low());
                }
            }
            const auto gone = std::remove_if(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(n),
                                             [&](const Corners& c) { return c.high() < best - rival; });
            n = static_cast<std::size_t>(gone - near.begin());
            if (std::none_of(near.begin(), gone, [](const Corners& c) { return c.high() > -1.0F; })) {
                continue;
            }
            const std::size_t right = std::min(width, (i + 1) * kCell);
            if (n == 1 && near[0].low() > calm) {
                for (std::size_t y = j * kCell; y < bottom; ++y) {
                    const auto from = static_cast<std::ptrdiff_t>(y * width + i * kCell);
                    const auto count = static_cast<std::ptrdiff_t>(right - i * kCell);
                    std::fill_n(field.colour.begin() + from, count, heights.colours[near[0].empire]);
                    std::fill_n(field.strength.begin() + from, count, static_cast<std::uint8_t>(kFullShade));
                }
                continue;
            }
            for (std::size_t y = j * kCell; y < bottom; ++y) {
                const float fy = (static_cast<float>(y - j * kCell) + 0.5F) / kCell;
                for (std::size_t x = i * kCell; x < right; ++x) {
                    const float fx = (static_cast<float>(x - i * kCell) + 0.5F) / kCell;
                    std::size_t own = 0;
                    for (std::size_t p = 1; p < n; ++p) {
                        own = near[p].at(fx, fy) > near[own].at(fx, fy) ? p : own;
                    }
                    float inside = depth_at(near, n, own, fx, fy, corner);
                    if (inside < line + 2.0F) {  // the exact distance to the border, for a line as wide everywhere
                        constexpr float kPixel = 1.0F / kCell;
                        const float right_of = depth_at(near, n, own, fx + kPixel, fy, corner) - inside;
                        const float below = depth_at(near, n, own, fx, fy + kPixel, corner) - inside;
                        inside /= std::clamp(std::hypot(right_of, below), 0.25F, 1.5F);
                    }
                    const int level = line_level(inside, line);
                    if (inside < 0.0F && level == 0) {
                        continue;
                    }
                    const std::size_t at = y * width + x;
                    const float dark = std::clamp((inside - line) / glow, 0.0F, 1.0F);
                    const float light = (1.0F - dark) * (1.0F - dark) * (kMostStrength - kFullShade);
                    field.colour[at] = heights.colours[near[own].empire];
                    field.line[at] = static_cast<std::uint8_t>(level);
                    field.strength[at] = static_cast<std::uint8_t>(kFullShade + std::lround(light));
                }
            }
        }
    }
}

// ---- glow and dust -------------------------------------------------------------------------------------------------
// Both change slowly from place to place, so whose a place is and how strong its shade is are worked out only at the
// corners of the cells and change evenly between them.

// The two highest empires at a corner.
struct Highest {
    std::size_t own = 0;
    float height = 0.0F;
    float other = 0.0F;
};
Highest highest_at(const Heights& heights, std::size_t node) noexcept {
    Highest out{.height = heights.none, .other = heights.none};
    for (std::size_t e = 0; e < heights.of.size(); ++e) {
        const float h = heights.of[e][node];
        if (h > out.height) {
            out = {.own = e, .height = h, .other = out.height};
        } else {
            out.other = std::max(out.other, h);
        }
    }
    return out;
}

// Makes the field of a style without lines. `strength_at(highest, column, row)` says how strong the shade is at a
// corner; it has to fall to nothing where two empires meet.
template <typename Strength>
void cloud_field(const AreaPlan& plan, std::size_t width, std::size_t height, AreaField& field,
                 const Strength& strength_at) {
    const std::size_t cells_x = (width + kCell - 1) / kCell;
    const std::size_t cells_y = (height + kCell - 1) / kCell;
    const Heights heights = heights_of(plan, cells_x, cells_y);
    if (heights.of.empty()) {
        return;
    }
    std::vector<std::uint8_t> own((cells_x + 1) * (cells_y + 1), kNobodysArea);
    std::vector<float> strong(own.size(), 0.0F);
    for (std::size_t j = 0, node = 0; j <= cells_y; ++j) {
        for (std::size_t i = 0; i <= cells_x; ++i, ++node) {
            const Highest high = highest_at(heights, node);
            if (high.height > heights.none) {
                strong[node] = strength_at(high, i, j);
                own[node] = static_cast<std::uint8_t>(high.own);
            }
        }
    }
    const std::size_t columns = cells_x + 1;
    for (std::size_t j = 0; j < cells_y; ++j) {
        const std::size_t bottom = std::min(height, (j + 1) * kCell);
        for (std::size_t i = 0; i < cells_x; ++i) {
            const std::size_t node = j * columns + i;
            const std::array<std::size_t, 4> at{node, node + 1, node + columns, node + columns + 1};
            const Corners s{0, strong[at[0]], strong[at[1]], strong[at[2]], strong[at[3]]};
            if (s.high() < 0.5F) {
                continue;
            }
            // The empires at the corners; where there is only one, no pixel has to ask.
            std::array<Corners, 4> near{};
            std::size_t n = 0;
            for (const std::size_t corner : at) {
                const std::size_t e = own[corner];
                if (e != kNobodysArea && std::none_of(near.begin(), near.begin() + static_cast<std::ptrdiff_t>(n),
                                                      [&](const Corners& c) { return c.empire == e; })) {
                    const std::vector<float>& h = heights.of[e];
                    near[n++] = {e, h[at[0]], h[at[1]], h[at[2]], h[at[3]]};
                }
            }
            const std::size_t right = std::min(width, (i + 1) * kCell);
            for (std::size_t y = j * kCell; y < bottom; ++y) {
                const float fy = (static_cast<float>(y - j * kCell) + 0.5F) / kCell;
                const float left = s.a + (s.c - s.a) * fy;
                const float step = (s.b + (s.d - s.b) * fy - left) / kCell;
                for (std::size_t x = i * kCell; x < right; ++x) {
                    const float fx = static_cast<float>(x - i * kCell) + 0.5F;
                    const auto shade = static_cast<int>(left + step * fx + 0.5F);
                    if (shade <= 0) {
                        continue;
                    }
                    std::size_t mine = 0;
                    for (std::size_t p = 1; p < n; ++p) {
                        mine = near[p].at(fx / kCell, fy) > near[mine].at(fx / kCell, fy) ? p : mine;
                    }
                    field.colour[y * width + x] = heights.colours[near[mine].empire];
                    field.strength[y * width + x] = static_cast<std::uint8_t>(std::min(shade, kMostStrength));
                }
            }
        }
    }
}

// From 0 to 1 between `from` and `to`, without a corner.
float smooth_step(float from, float to, float v) noexcept {
    const float t = std::clamp((v - from) / (to - from), 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

// A light round every star that falls to nothing at the reach. Where two empires meet, each is weakened by the other's
// and both end in the middle.
constexpr float kBrightest = 92.0F;  // beside the star

void glow_field(const AreaPlan& plan, std::size_t width, std::size_t height, AreaField& field) {
    const auto reach = static_cast<float>(plan.reach);
    const auto light = [&](float h) {
        const float near = std::clamp(h / reach, 0.0F, 1.0F);
        return near * near * kBrightest;
    };
    cloud_field(plan, width, height, field,
                [&](const Highest& high, std::size_t, std::size_t) { return light(high.height) - light(high.other); });
}

// Dust: the soft area without a line, torn by a cloud of our own that stands still in the galaxy.
constexpr float kDustiest = 70.0F;
constexpr double kLargestCloud = 5.0;  // parsecs from one thick place to the next
constexpr int kOctaves = 6;            // each half as large as the one before
constexpr double kFinest = 2.5;        // cells: a finer cloud would flicker between the corners, so it fades out

// A number from 0 to 1 for a corner of the cloud's grid, always the same one.
float cloud_corner(std::int32_t x, std::int32_t y, std::uint32_t octave) noexcept {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x9E3779B1U ^ static_cast<std::uint32_t>(y) * 0x85EBCA77U ^
                      (octave + 1U) * 0xC2B2AE3DU;
    h = (h ^ (h >> 15U)) * 0x2C1B3C6DU;
    h = (h ^ (h >> 12U)) * 0x297A2D39U;
    return static_cast<float>((h ^ (h >> 15U)) & 0xFFFFU) / 65535.0F;
}
float cloud_layer(double x, double y, std::uint32_t octave) noexcept {
    const double x0 = std::floor(x);
    const double y0 = std::floor(y);
    const float fx = smooth_step(0.0F, 1.0F, static_cast<float>(x - x0));
    const float fy = smooth_step(0.0F, 1.0F, static_cast<float>(y - y0));
    const auto cx = static_cast<std::int32_t>(x0);
    const auto cy = static_cast<std::int32_t>(y0);
    const float top = std::lerp(cloud_corner(cx, cy, octave), cloud_corner(cx + 1, cy, octave), fx);
    const float low = std::lerp(cloud_corner(cx, cy + 1, octave), cloud_corner(cx + 1, cy + 1, octave), fx);
    return std::lerp(top, low, fy);
}

void dust_field(const AreaPlan& plan, std::size_t width, std::size_t height, AreaField& field) {
    const auto reach = static_cast<float>(plan.reach);
    // How much each layer of the cloud counts at this zoom.
    std::array<float, kOctaves> weight{};
    std::array<double, kOctaves> size{};  // in galaxy units
    float all = 0.0F;
    for (int o = 0; o < kOctaves; ++o) {
        const auto k = static_cast<std::size_t>(o);
        size[k] = kLargestCloud * sim::kUnitsPerParsec / std::exp2(o);
        const double cells = size[k] * plan.unit / kCell;
        const auto seen = static_cast<float>(std::clamp(cells / kFinest - 1.0, 0.0, 1.0));
        weight[k] = seen * std::pow(0.62F, static_cast<float>(o));
        all += weight[k];
    }
    const auto cloud = [&](std::size_t i, std::size_t j) {
        const double gx =
            (static_cast<double>(plan.box.x1) + static_cast<double>(i * kCell) - plan.origin.x) / plan.unit;
        const double gy =
            (static_cast<double>(plan.box.y1) + static_cast<double>(j * kCell) - plan.origin.y) / plan.unit;
        float sum = 0.0F;
        for (std::size_t k = 0; k < weight.size(); ++k) {
            if (weight[k] > 0.0F) {
                sum += weight[k] * cloud_layer(gx / size[k], gy / size[k], static_cast<std::uint32_t>(k));
            }
        }
        return all > 0.0F ? sum / all : 0.5F;
    };
    cloud_field(plan, width, height, field, [&](const Highest& high, std::size_t i, std::size_t j) {
        if (high.height < -0.35F * reach) {
            return 0.0F;
        }
        // Round a star there is always some, so that every one shows whose it is.
        const float n = std::max(cloud(i, j), 0.7F * smooth_step(0.3F * reach, 0.9F * reach, high.height));
        const float rim = smooth_step(0.0F, 0.75F * reach, high.height + (n - 0.5F) * 1.4F * reach);
        const float peace = smooth_step(0.0F, 0.3F * reach, (high.height - high.other) / 2.0F);
        return kDustiest * rim * peace * smooth_step(0.12F, 0.8F, n);
    });
}

}  // namespace

int line_level(float inside, float line) noexcept {
    const float cover = std::min(inside + 0.5F, line - inside + 0.5F);
    return std::clamp(static_cast<int>(std::lround(cover * kLineLevels)), 0, kLineLevels);
}

void make_area_field(const AreaPlan& plan, AreaField& field) {
    const render::ClipRect& box = plan.box;
    field.box = box;
    const std::size_t width = box.x2 < box.x1 ? 0 : static_cast<std::size_t>(box.x2 - box.x1 + 1);
    const std::size_t height = box.y2 < box.y1 ? 0 : static_cast<std::size_t>(box.y2 - box.y1 + 1);
    field.colour.assign(width * height, kNobodysArea);
    field.line.assign(width * height, 0);
    field.strength.assign(width * height, 0);
    field.labels.clear();
    if (field.colour.empty()) {
        return;
    }
    switch (plan.style) {
        case MapAreaStyle::off:
            break;
        case MapAreaStyle::soft:
            soft_field(plan, width, height, field);
            break;
        case MapAreaStyle::hexagons:
            hexagon_field(plan, field);
            break;
        case MapAreaStyle::glow:
            glow_field(plan, width, height, field);
            break;
        case MapAreaStyle::corridors:
            corridor_field(plan, field);
            break;
        case MapAreaStyle::dust:
            dust_field(plan, width, height, field);
            break;
        case MapAreaStyle::sectors:
            sector_field(plan, field);
            break;
    }
}

}  // namespace openmoo2::ui
