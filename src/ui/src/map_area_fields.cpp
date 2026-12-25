// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The styles of the areas on the galaxy map (#698, docs/design/map-areas.md): each is one step from a plan to a field,
// whose every pixel is, how strong its shade is and how much of it a line covers. No colours here, and no game.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "openmoo2/ui/empire_look.hpp"
#include "openmoo2/ui/map_areas.hpp"

namespace openmoo2::ui {
namespace {

// ---- soft areas ----------------------------------------------------------------------------------------------------
// Every empire has a height at every place: the reach minus the distance to its nearest star, with the edges between
// its stars smoothed. An area is where the empire's height is above zero and above the others'. So two empires meet in
// one line, which bends smoothly, and a corner is rounded where a line meets the rim or a third empire.

constexpr double kJoin = 0.8;     // how far around the notch between two stars of an empire is filled, in reaches
constexpr double kCorner = 0.35;  // the same for the corners of an area
constexpr double kGlow = 0.35;    // how far the glow goes from the border into the area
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
    for (const AreaStar& star : plan.stars) {
        auto at = std::ranges::find(out.colours, star.colour);
        if (at == out.colours.end()) {
            out.colours.push_back(star.colour);
            out.of.emplace_back((cells_x + 1) * (cells_y + 1), out.none);
            at = out.colours.end() - 1;
        }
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
                    known = known <= out.none ? here : smooth_max(known, here, join);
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

// How fast the difference of two heights grows, per pixel: what turns it into a distance to the line between them.
float steepness(const Corners& p, const Corners& q) noexcept {
    const float dx = (p.b - q.b) - (p.a - q.a) + (p.d - q.d) - (p.c - q.c);
    const float dy = (p.c - q.c) - (p.a - q.a) + (p.d - q.d) - (p.b - q.b);
    return std::max(std::hypot(dx, dy) / (2.0F * kCell), 0.05F);
}

void soft_field(const AreaPlan& plan, std::size_t width, std::size_t height, AreaField& field) {
    const std::size_t cells_x = (width + kCell - 1) / kCell;
    const std::size_t cells_y = (height + kCell - 1) / kCell;
    const Heights heights = heights_of(plan, cells_x, cells_y);
    const auto corner = static_cast<float>(kCorner * plan.reach);
    const auto line = static_cast<float>(plan.line);
    const float glow = std::max(static_cast<float>(kGlow * plan.reach), 1.0F);
    const float calm = line + glow + 1.0F;              // so far from every border there is only the even shade
    const float rival = 2.0F * std::max(calm, corner);  // an empire that much lower does not matter
    std::array<Corners, kAllColours> near{};
    std::array<std::array<float, kAllColours>, kAllColours> steep{};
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
            for (std::size_t p = 0; p < n; ++p) {
                for (std::size_t q = 0; q < p; ++q) {
                    steep[p][q] = steep[q][p] = steepness(near[p], near[q]);
                }
            }
            for (std::size_t y = j * kCell; y < bottom; ++y) {
                const float fy = (static_cast<float>(y - j * kCell) + 0.5F) / kCell;
                for (std::size_t x = i * kCell; x < right; ++x) {
                    const float fx = (static_cast<float>(x - i * kCell) + 0.5F) / kCell;
                    std::array<float, kAllColours> here{};
                    std::size_t own = 0;
                    for (std::size_t p = 0; p < n; ++p) {
                        here[p] = near[p].at(fx, fy);
                        own = here[p] > here[own] ? p : own;
                    }
                    float inside = here[own];  // pixels to the border
                    for (std::size_t p = 0; p < n; ++p) {
                        if (p != own) {
                            inside = smooth_min(inside, (here[own] - here[p]) / steep[own][p], corner);
                        }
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
    if (field.colour.empty()) {
        return;
    }
    switch (plan.style) {
        case MapAreaStyle::off:
            break;
        case MapAreaStyle::soft:
            soft_field(plan, width, height, field);
            break;
    }
}

}  // namespace openmoo2::ui
