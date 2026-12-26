// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The styles of the areas on the galaxy map (#698, docs/design/map-areas.md): each is one step from a plan to a field,
// whose every pixel is, how strong its shade is and how much of it a line covers. No colours here, and no game. This
// file has those that follow the distance to the stars (soft, glow, dust), map_area_shapes.cpp the others.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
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

// The heights are worked out at the corners of cells of so many pixels, between them they change evenly. The closer
// the map, the flatter they are, so the cells grow with the reach: the error stays a small part of a pixel. A very
// large picture (one window pixel per dot, or two on a large monitor) has larger cells, or it would take too long.
bool large_picture(const AreaPlan& plan) noexcept {
    constexpr std::int64_t kLargeDots = 1200000;
    return std::int64_t{plan.box.x2 - plan.box.x1 + 1} * (plan.box.y2 - plan.box.y1 + 1) > kLargeDots;
}
std::size_t cell_of(const AreaPlan& plan) noexcept {
    if (large_picture(plan)) {
        return plan.reach < 40.0 ? 4 : plan.reach < 110.0 ? 8 : 16;
    }
    return plan.reach < 56.0 ? 4 : plan.reach < 320.0 ? 8 : 16;
}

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
    std::size_t cell = 4;
    std::size_t columns = 0;
    std::vector<std::uint8_t> colours{};  // the empires that have one
    std::span<std::vector<float>> of{};   // by empire, row by row
    float none = 0.0F;                    // where an empire has no star near
};

// `count` grids of `size` numbers in memory that may have been used before.
std::span<std::vector<float>> grids(std::vector<std::vector<float>>& memory, std::size_t count, std::size_t size,
                                    float value) {
    memory.resize(std::max(memory.size(), count));
    for (std::size_t i = 0; i < count; ++i) {
        memory[i].assign(size, value);
    }
    return std::span(memory).first(count);
}

Heights heights_of(const AreaPlan& plan, std::size_t cells_x, std::size_t cells_y, AreaField& field) {
    Heights out{.cell = cell_of(plan), .columns = cells_x + 1};
    const std::size_t cell = out.cell;
    const auto join = static_cast<float>(kJoin * plan.reach);
    out.none = -join - 2.0F * static_cast<float>(cell);
    // In the order of the colours, not of the stars: where three empires meet the order counts a little, and it must
    // not change when a star far outside the window comes into the plan.
    for (const AreaStar& star : plan.stars) {
        if (std::ranges::find(out.colours, star.colour) == out.colours.end()) {
            out.colours.push_back(star.colour);
        }
    }
    std::ranges::sort(out.colours);
    out.of = grids(field.heights, out.colours.size(), (cells_x + 1) * (cells_y + 1), out.none);
    for (const AreaStar& star : plan.stars) {
        const auto at = std::ranges::find(out.colours, star.colour);
        std::vector<float>& height = out.of[static_cast<std::size_t>(at - out.colours.begin())];
        const double far = plan.reach - out.none;
        const auto node = [cell](double v, std::size_t most) {
            return static_cast<std::size_t>(std::clamp(v / static_cast<double>(cell), 0.0, static_cast<double>(most)));
        };
        const double x0 = star.x - plan.box.x1;
        const double y0 = star.y - plan.box.y1;
        if (x0 + far < 0.0 || y0 + far < 0.0) {
            continue;
        }
        const std::size_t last_y = node(y0 + far, cells_y);
        for (std::size_t j = node(y0 - far, cells_y); j <= last_y; ++j) {
            const double dy = static_cast<double>(j * cell) - y0;
            const double half = std::sqrt(std::max(far * far - dy * dy, 0.0));
            if (x0 + half < 0.0) {
                continue;
            }
            const std::size_t first = node(x0 - half, cells_x);
            const std::size_t last = node(x0 + half, cells_x);
            float* const row = height.data() + j * out.columns;
            const auto reach = static_cast<float>(plan.reach);
            const auto up = static_cast<float>(dy * dy);
            const auto off = static_cast<float>(-x0);
            const float none = out.none;
            const auto side = static_cast<float>(cell);
            // Far outside the area the edge gets sharp, or the height would jump where a star's reach ends. Without
            // branches: this is the innermost loop of the whole layer.
            for (std::size_t i = first; i <= last; ++i) {
                const float dx = static_cast<float>(static_cast<std::int32_t>(i)) * side + off;
                const float raw = reach - std::sqrt(dx * dx + up);
                const float here = raw > none ? raw : none;
                const float known = row[i];
                const float low = known < here ? known : here;
                const float high = known < here ? here : known;
                const float deep = 2.0F * (low - none);
                const float wide = deep < 0.01F ? 0.01F : deep;
                const float round = wide > join ? join : wide;
                const float gap = round - (high - low);
                const float near = gap > 0.0F ? gap : 0.0F;
                row[i] = high + near * near / (4.0F * round);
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

// The empires that have a corner of a cell, with their values at all four; where there is only one, no pixel asks.
struct CellOwners {
    std::array<Corners, 4> heights{};
    std::size_t count = 0;

    // The number in `heights` of the empire a place of the cell belongs to.
    [[nodiscard]] std::size_t at(float x, float y) const noexcept {
        std::size_t best = 0;
        for (std::size_t p = 1; p < count; ++p) {
            best = heights[p].at(x, y) > heights[best].at(x, y) ? p : best;
        }
        return best;
    }
};
CellOwners owners_of(const Heights& heights, const std::vector<std::uint8_t>& own,
                     const std::array<std::size_t, 4>& at) noexcept {
    CellOwners out;
    for (const std::size_t corner : at) {
        const std::size_t e = own[corner];
        bool known = e == kNobodysArea;
        for (std::size_t p = 0; p < out.count; ++p) {
            known = known || out.heights[p].empire == e;
        }
        if (!known) {
            const std::vector<float>& h = heights.of[e];
            out.heights[out.count++] = {e, h[at[0]], h[at[1]], h[at[2]], h[at[3]]};
        }
    }
    return out;
}

// How deep every corner of the cells is inside the area of every empire, in about pixels: its height above the rim, or
// half of what it is above another empire, whichever is less, with round corners. It changes without a jump from cell
// to cell, also where a far empire's height begins. Below zero = outside.
struct Depths {
    std::vector<std::uint8_t> own{};     // the highest empire at a corner, or kNobodysArea
    std::span<std::vector<float>> of{};  // by empire
};
Depths depths_of(const Heights& heights, float corner, AreaField& field) {
    Depths out;
    const std::size_t nodes = heights.of.front().size();
    out.own.assign(nodes, kNobodysArea);
    out.of = grids(field.depths, heights.of.size(), nodes, heights.none);
    const float far = 8.0F * static_cast<float>(heights.cell);
    std::array<std::size_t, kAllColours> near{};
    for (std::size_t node = 0; node < nodes; ++node) {
        float best = heights.none;
        std::size_t n = 0;
        for (std::size_t e = 0; e < heights.of.size() && n < near.size(); ++e) {
            const float h = heights.of[e][node];
            if (h > heights.none) {
                near[n++] = e;
                if (h > best) {
                    best = h;
                    out.own[node] = static_cast<std::uint8_t>(e);
                }
            }
        }
        for (std::size_t p = 0; p < n; ++p) {
            const float mine = heights.of[near[p]][node];
            if (mine < best - far) {
                continue;  // it has none of the corners around
            }
            float inside = mine;
            for (std::size_t q = 0; q < n; ++q) {
                if (q != p) {
                    inside = smooth_min(inside, (mine - heights.of[near[q]][node]) / 2.0F, corner);
                }
            }
            out.of[near[p]][node] = inside;
        }
    }
    return out;
}

// A cell of the picture: its first pixel in the field and how many pixels of it are inside.
struct CellPixels {
    std::size_t first = 0;
    std::size_t row = 0;  // from one row of the field to the next
    std::size_t wide = 0;
    std::size_t high = 0;
    std::size_t cell = 0;
};

// Fills a cell with a shade that changes evenly from corner to corner. Where it is nothing or less, the pixel stays as
// it was. In whole numbers: this touches nearly every pixel of the map.
void shade_cell(const CellPixels& at, const Corners& shade, std::uint8_t colour, AreaField& field) noexcept {
    constexpr float kPart = 65536.0F;
    const auto side = static_cast<float>(at.cell);
    const bool even = shade.low() >= 1.0F;  // every pixel has some
    for (std::size_t y = 0; y < at.high; ++y) {
        const float fy = (static_cast<float>(y) + 0.5F) / side;
        const float left = shade.at(0.0F, fy);
        const float step = (shade.at(1.0F, fy) - left) / side;
        std::uint8_t* const colours = field.colour.data() + at.first + y * at.row;
        std::uint8_t* const strengths = field.strength.data() + at.first + y * at.row;
        auto now = static_cast<std::int32_t>((left + step * 0.5F + 0.5F) * kPart);
        const auto more = static_cast<std::int32_t>(step * kPart);
        if (even) {
            std::fill_n(colours, at.wide, colour);
            for (std::size_t x = 0; x < at.wide; ++x, now += more) {
                strengths[x] = static_cast<std::uint8_t>(now / 65536);
            }
            continue;
        }
        for (std::size_t x = 0; x < at.wide; ++x, now += more) {
            if (now >= 65536) {
                colours[x] = colour;
                strengths[x] = static_cast<std::uint8_t>(now / 65536);
            }
        }
    }
}

void soft_field(const AreaPlan& plan, std::size_t width, std::size_t height, AreaField& field) {
    const std::size_t cell = cell_of(plan);
    const auto side = static_cast<float>(cell);
    const std::size_t cells_x = (width + cell - 1) / cell;
    const std::size_t cells_y = (height + cell - 1) / cell;
    const Heights heights = heights_of(plan, cells_x, cells_y, field);
    if (heights.of.empty()) {
        return;
    }
    const Depths depths = depths_of(heights, static_cast<float>(kCorner * plan.reach), field);
    const auto line = static_cast<float>(plan.line);
    const float glow = std::max(static_cast<float>(kGlow * plan.reach), 1.0F);
    // How strong the shade is that far inside: a glow along the border, then the even shade.
    const auto strength_at = [&](float inside) {
        const float dark = std::clamp((inside - line) / glow, 0.0F, 1.0F);
        return static_cast<float>(kFullShade) + (1.0F - dark) * (1.0F - dark) * (kMostStrength - kFullShade);
    };
    for (std::size_t j = 0; j < cells_y; ++j) {
        const std::size_t bottom = std::min(height, (j + 1) * cell);
        for (std::size_t i = 0; i < cells_x; ++i) {
            const std::size_t node = j * heights.columns + i;
            const std::array<std::size_t, 4> at{node, node + 1, node + heights.columns, node + heights.columns + 1};
            const CellOwners owners = owners_of(heights, depths.own, at);
            std::array<Corners, 4> deep{};
            bool outside = true;
            for (std::size_t p = 0; p < owners.count; ++p) {
                const std::vector<float>& d = depths.of[owners.heights[p].empire];
                deep[p] = {owners.heights[p].empire, d[at[0]], d[at[1]], d[at[2]], d[at[3]]};
                outside = outside && deep[p].high() < -1.0F;
            }
            if (outside) {
                continue;
            }
            const std::size_t right = std::min(width, (i + 1) * cell);
            if (owners.count == 1 && deep[0].low() > line + 1.0F) {  // no line: the shade changes evenly, too
                const Corners& d = deep[0];
                const Corners shade{0, strength_at(d.a), strength_at(d.b), strength_at(d.c), strength_at(d.d)};
                const std::uint8_t colour = heights.colours[d.empire];
                shade_cell({.first = j * cell * width + i * cell,
                            .row = width,
                            .wide = right - i * cell,
                            .high = bottom - j * cell,
                            .cell = cell},
                           shade, colour, field);
                continue;
            }
            for (std::size_t y = j * cell; y < bottom; ++y) {
                const float fy = (static_cast<float>(y - j * cell) + 0.5F) / side;
                for (std::size_t x = i * cell; x < right; ++x) {
                    const float fx = (static_cast<float>(x - i * cell) + 0.5F) / side;
                    const Corners& d = deep[owners.at(fx, fy)];
                    float inside = d.at(fx, fy);
                    if (inside < line + 2.0F) {  // the exact distance to the border, for a line as wide everywhere
                        const float right_of = (d.b - d.a) + (d.d - d.c - d.b + d.a) * fy;
                        const float below = (d.c - d.a) + (d.d - d.c - d.b + d.a) * fx;
                        const float steep = std::sqrt(right_of * right_of + below * below) / side;
                        inside /= std::clamp(steep, 0.25F, 1.5F);
                    }
                    const int level = inside > line + 1.0F ? 0 : line_level(inside, line);
                    if (inside < 0.0F && level == 0) {
                        continue;
                    }
                    const std::size_t pixel = y * width + x;
                    field.colour[pixel] = heights.colours[d.empire];
                    field.line[pixel] = static_cast<std::uint8_t>(level);
                    field.strength[pixel] = static_cast<std::uint8_t>(strength_at(inside) + 0.5F);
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
    const std::size_t cell = cell_of(plan);
    const std::size_t cells_x = (width + cell - 1) / cell;
    const std::size_t cells_y = (height + cell - 1) / cell;
    const Heights heights = heights_of(plan, cells_x, cells_y, field);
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
        const std::size_t bottom = std::min(height, (j + 1) * cell);
        for (std::size_t i = 0; i < cells_x; ++i) {
            const std::size_t node = j * columns + i;
            const std::array<std::size_t, 4> at{node, node + 1, node + columns, node + columns + 1};
            const Corners s{0, strong[at[0]], strong[at[1]], strong[at[2]], strong[at[3]]};
            if (s.high() < 0.5F) {
                continue;
            }
            const CellOwners owners = owners_of(heights, own, at);
            const std::size_t right = std::min(width, (i + 1) * cell);
            // Each empire takes the others' corners for negative, so all of them end where they meet.
            std::array<Corners, 4> shades{};
            for (std::size_t p = 0; p < owners.count; ++p) {
                const std::size_t e = owners.heights[p].empire;
                const auto seen = [&](std::size_t corner) {
                    return own[corner] == e ? strong[corner] : -strong[corner];
                };
                shades[p] = {e, seen(at[0]), seen(at[1]), seen(at[2]), seen(at[3])};
            }
            for (std::size_t p = 0; p < owners.count; ++p) {
                const std::uint8_t colour = heights.colours[shades[p].empire];
                shade_cell({.first = j * cell * width + i * cell,
                            .row = width,
                            .wide = right - i * cell,
                            .high = bottom - j * cell,
                            .cell = cell},
                           shades[p], colour, field);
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
    // A cloud finer than two and a half cells would flicker between their corners, so it fades out before.
    const double finest = large_picture(plan) ? 40.0 * std::sqrt(std::max(plan.reach, 20.0) / 110.0)
                                              : 20.0 * std::sqrt(std::max(plan.reach, 20.0) / 80.0);
    std::array<float, kOctaves> weight{};
    std::array<double, kOctaves> size{};  // in galaxy units
    float all = 0.0F;
    for (int o = 0; o < kOctaves; ++o) {
        const auto k = static_cast<std::size_t>(o);
        size[k] = kLargestCloud * sim::kUnitsPerParsec / std::exp2(o);
        const auto seen = static_cast<float>(std::clamp(size[k] * plan.unit / finest - 1.0, 0.0, 1.0));
        weight[k] = seen * std::pow(0.62F, static_cast<float>(o));
        all += weight[k];
    }
    const std::size_t cell = cell_of(plan);
    const auto cloud = [&](std::size_t i, std::size_t j) {
        const double gx =
            (static_cast<double>(plan.box.x1) + static_cast<double>(i * cell) - plan.origin.x) / plan.unit;
        const double gy =
            (static_cast<double>(plan.box.y1) + static_cast<double>(j * cell) - plan.origin.y) / plan.unit;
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
    // Limited first: far from every border the number does not fit into an int.
    return static_cast<int>(std::clamp(cover * kLineLevels + 0.5F, 0.0F, static_cast<float>(kLineLevels)));
}

std::size_t nobodys_run(const std::uint8_t* colour, std::size_t most) noexcept {
    constexpr std::uint64_t kEight = 0xFFFFFFFFFFFFFFFFU;  // eight times kNobodysArea
    std::size_t n = 0;
    for (std::uint64_t next = 0; n + sizeof(next) <= most; n += sizeof(next)) {
        std::memcpy(&next, colour + n, sizeof(next));
        if (next != kEight) {
            break;
        }
    }
    while (n < most && colour[n] == kNobodysArea) {
        ++n;
    }
    return n;
}

void make_area_field(const AreaPlan& plan, AreaField& field) {
    const render::ClipRect& box = plan.box;
    field.box = box;
    const std::size_t width = box.x2 < box.x1 ? 0 : static_cast<std::size_t>(box.x2 - box.x1 + 1);
    const std::size_t height = box.y2 < box.y1 ? 0 : static_cast<std::size_t>(box.y2 - box.y1 + 1);
    field.colour.assign(width * height, kNobodysArea);
    field.line.assign(width * height, 0);
    field.strength.assign(width * height, 0);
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
    }
}

}  // namespace openmoo2::ui
