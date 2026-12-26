// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The styles of the areas that are made of shapes (#698, docs/design/map-areas.md): hexagons and corridors. The grid of
// hexagons stands still in the galaxy, and whose one is it asks in whole galaxy units: nothing swims and nothing
// changes hands while the map glides or grows.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "map_area_styles.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/ui/empire_look.hpp"

namespace openmoo2::ui {
namespace {

constexpr double kEdge = 1e-6;  // two shapes side by side leave no pixel between them

// The pixels from `from` to `to` (exact places on the canvas) inside the box, as columns or rows of it.
struct Pixels {
    std::int32_t first = 0;
    std::int32_t last = -1;
};
Pixels pixels(double from, double to, std::int32_t low, std::int32_t high) noexcept {
    const double a = std::max(std::ceil(from - 0.5 - kEdge), static_cast<double>(low));
    const double b = std::min(std::floor(to - 0.5 + kEdge), static_cast<double>(high));
    return a > b ? Pixels{} : Pixels{static_cast<std::int32_t>(a), static_cast<std::int32_t>(b)};
}

// Where the pixel is in the field.
std::size_t index_of(const AreaPlan& plan, std::int32_t x, std::int32_t y) noexcept {
    return static_cast<std::size_t>(y - plan.box.y1) * row_length(plan) + static_cast<std::size_t>(x - plan.box.x1);
}

void fill(const AreaPlan& plan, AreaField& field, std::int32_t y, std::int32_t first, std::int32_t last,
          std::uint8_t colour) {
    if (first <= last) {
        const std::size_t from = index_of(plan, first, y);
        const auto count = static_cast<std::size_t>(last - first + 1);
        std::fill_n(field.colour.begin() + static_cast<std::ptrdiff_t>(from), count, colour);
        std::fill_n(field.strength.begin() + static_cast<std::ptrdiff_t>(from), count,
                    static_cast<std::uint8_t>(kFullShade));
    }
}

// The line of a pixel that far from the nearest border and from the nearest edge inside the same area.
std::uint8_t both_lines(const AreaPlan& plan, double border, double inner) noexcept {
    const int strong = line_level(static_cast<float>(border), static_cast<float>(plan.line));
    const int weak =
        line_level(static_cast<float>(inner), static_cast<float>(plan.line) / 2.0F) * kInnerLine / kLineLevels;
    return static_cast<std::uint8_t>(std::max(strong, weak));
}
constexpr double kFar = 1e9;

// ---- hexagons ------------------------------------------------------------------------------------------------------
// One stands on its tip, two parsecs from side to side. Every second row is moved by half a hexagon.

constexpr double kHexWide = 2.0 * sim::kUnitsPerParsec;
const double kRoot3 = std::sqrt(3.0);

struct Hexagon {
    std::int32_t column = 0;
    std::int32_t row = 0;
    friend bool operator==(const Hexagon&, const Hexagon&) = default;
};
FinePoint middle_of(Hexagon h) noexcept {
    return {(h.column + 0.5 * (h.row & 1)) * kHexWide, h.row * kHexWide * kRoot3 / 2.0};
}
// The hexagon a galaxy place is in: the one with the nearest middle.
Hexagon hexagon_at(double x, double y) noexcept {
    const auto row = static_cast<std::int32_t>(std::lround(y / (kHexWide * kRoot3 / 2.0)));
    Hexagon best{};
    double least = 1e18;
    for (std::int32_t r = row - 1; r <= row + 1; ++r) {
        const Hexagon h{static_cast<std::int32_t>(std::lround(x / kHexWide - 0.5 * (r & 1))), r};
        const FinePoint m = middle_of(h);
        const double d = (m.x - x) * (m.x - x) + (m.y - y) * (m.y - y);
        if (d < least) {
            least = d;
            best = h;
        }
    }
    return best;
}
// The neighbours, beginning in the east and going round over the south.
std::array<Hexagon, 6> neighbours(Hexagon h) noexcept {
    const std::int32_t right = h.column + (h.row & 1);
    return {{{h.column + 1, h.row},
             {right, h.row + 1},
             {right - 1, h.row + 1},
             {h.column - 1, h.row},
             {right - 1, h.row - 1},
             {right, h.row - 1}}};
}

// Whose hexagons are, for all that can be seen and one more on every side.
class HexagonOwners {
public:
    HexagonOwners(const AreaPlan& plan, Hexagon first, Hexagon last)
        : first_(first), columns_(last.column - first.column + 1), rows_(last.row - first.row + 1) {
        owner_.assign(static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_), kNobodysArea);
        constexpr double kReach = kAreaParsecs * sim::kUnitsPerParsec;
        for (std::int32_t r = first.row; r <= last.row; ++r) {
            for (std::int32_t c = first.column; c <= last.column; ++c) {
                const FinePoint m = middle_of({c, r});
                double least = kReach * kReach;
                for (const AreaStar& star : plan.stars) {
                    const double d = (star.gx - m.x) * (star.gx - m.x) + (star.gy - m.y) * (star.gy - m.y);
                    if (d < least) {
                        least = d;
                        owner_[place({c, r})] = star.colour;
                    }
                }
            }
        }
        by_stars(plan);
    }
    [[nodiscard]] std::uint8_t of(Hexagon h) const noexcept { return inside(h) ? owner_[place(h)] : kNobodysArea; }

private:
    [[nodiscard]] bool inside(Hexagon h) const noexcept {
        return h.column >= first_.column && h.row >= first_.row && h.column < first_.column + columns_ &&
               h.row < first_.row + rows_;
    }
    [[nodiscard]] std::size_t place(Hexagon h) const noexcept {
        return static_cast<std::size_t>(h.row - first_.row) * static_cast<std::size_t>(columns_) +
               static_cast<std::size_t>(h.column - first_.column);
    }
    // A hexagon with stars in it belongs to the empire that has most of them, so no star stands in the area of
    // another; with as many stars each the star nearest to the middle decides.
    void by_stars(const AreaPlan& plan) {
        struct Seat {
            Hexagon hexagon{};
            std::uint8_t colour = 0;
            double off = 0.0;  // from the middle, squared
        };
        std::vector<Seat> seats;
        seats.reserve(plan.stars.size());
        for (const AreaStar& star : plan.stars) {
            const Hexagon h = hexagon_at(star.gx, star.gy);
            const FinePoint m = middle_of(h);
            seats.push_back({h, star.colour, (star.gx - m.x) * (star.gx - m.x) + (star.gy - m.y) * (star.gy - m.y)});
        }
        const auto same = [&](const Seat& seat) {
            return std::ranges::count_if(
                seats, [&](const Seat& s) { return s.hexagon == seat.hexagon && s.colour == seat.colour; });
        };
        for (const Seat& seat : seats) {
            const auto mine = same(seat);
            if (inside(seat.hexagon) && std::ranges::none_of(seats, [&](const Seat& s) {
                    const auto theirs = s.hexagon == seat.hexagon && s.colour != seat.colour ? same(s) : 0;
                    return theirs > mine || (theirs == mine && s.off < seat.off);
                })) {
                owner_[place(seat.hexagon)] = seat.colour;
            }
        }
    }

    Hexagon first_{};
    std::int32_t columns_ = 0;
    std::int32_t rows_ = 0;
    std::vector<std::uint8_t> owner_{};
};

// One hexagon: its even shade, a full line where the neighbour is somebody else's and a weak one where it is not.
void draw_hexagon(const AreaPlan& plan, const HexagonOwners& owners, Hexagon h, AreaField& field) {
    const std::uint8_t mine = owners.of(h);
    if (mine == kNobodysArea) {
        return;
    }
    const FinePoint g = middle_of(h);
    const FinePoint m{plan.origin.x + g.x * plan.unit, plan.origin.y + g.y * plan.unit};
    const double half = kHexWide * plan.unit / 2.0;  // from the middle to a side
    const double tip = half * 2.0 / kRoot3;
    std::array<bool, 6> border{};
    const std::array<Hexagon, 6> around = neighbours(h);
    std::ranges::transform(around, border.begin(), [&](Hexagon n) { return owners.of(n) != mine; });
    constexpr double kCos = 0.5;
    const double sin = kRoot3 / 2.0;
    const std::array<FinePoint, 6> out{{{1, 0}, {kCos, sin}, {-kCos, sin}, {-1, 0}, {-kCos, -sin}, {kCos, -sin}}};
    const double calm = plan.line + 1.0;  // that far from the edges there is no line
    const Pixels rows = pixels(m.y - tip, m.y + tip, plan.box.y1, plan.box.y2);
    for (std::int32_t y = rows.first; y <= rows.last; ++y) {
        const double dy = y + 0.5 - m.y;
        const double wide = std::min(half, (tip - std::abs(dy)) * kRoot3);
        const Pixels row = pixels(m.x - wide, m.x + wide, plan.box.x1, plan.box.x2);
        fill(plan, field, y, row.first, row.last, mine);
        const double quiet = std::min(half - calm, (tip - calm * 2.0 / kRoot3 - std::abs(dy)) * kRoot3);
        for (std::int32_t x = row.first; x <= row.last; ++x) {
            const double dx = x + 0.5 - m.x;
            if (std::abs(dx) < quiet) {  // on to the other side
                x = std::max(x, std::min(row.last, static_cast<std::int32_t>(std::floor(m.x + quiet - 0.5))));
                continue;
            }
            double outer = kFar;
            double inner = kFar;
            // Only the upright side and the two slanted ones above or below the middle can be near.
            for (const std::size_t k : dy < 0.0 ? std::array<std::size_t, 3>{dx < 0.0 ? 3U : 0U, 4, 5}
                                                : std::array<std::size_t, 3>{dx < 0.0 ? 3U : 0U, 1, 2}) {
                const double inside = std::max(half - dx * out[k].x - dy * out[k].y, 0.0);
                double& least = border[k] ? outer : inner;
                least = std::min(least, inside);
            }
            field.line[index_of(plan, x, y)] = both_lines(plan, outer, inner);
        }
    }
}

// ---- corridors -----------------------------------------------------------------------------------------------------

constexpr double kBandHalf = 0.2 * sim::kUnitsPerParsec;  // half the width of a band, in galaxy units
constexpr double kNodeHalf = 0.6 * sim::kUnitsPerParsec;  // the disc round a star
constexpr double kLeastBand = 2.5;                        // the same in pixels, where the whole galaxy is shown
constexpr double kLeastNode = 8.0;

// Marks the pixels nearer than `half` to the line from a to b. field.work holds how deep inside a shape of its empire
// each pixel is. Shapes of one empire grow together, one of another empire lies above what was there.
void draw_capsule(const AreaPlan& plan, AreaField& field, FinePoint a, FinePoint b, double half, std::uint8_t colour) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length = std::hypot(dx, dy);
    const Pixels rows =
        pixels(std::min(a.y, b.y) - half - 1.0, std::max(a.y, b.y) + half + 1.0, plan.box.y1, plan.box.y2);
    for (std::int32_t y = rows.first; y <= rows.last; ++y) {
        const double py = y + 0.5 - a.y;
        double from = std::min(a.x, b.x) - half - 1.0;
        double to = std::max(a.x, b.x) + half + 1.0;
        if (std::abs(dy) > 0.1 * length) {  // the part of the row near the line
            const double at = a.x + py * dx / dy;
            const double wide = (half + 1.0) * length / std::abs(dy);
            from = std::max(from, at - wide);
            to = std::min(to, at + wide);
        }
        const Pixels row = pixels(from, to, plan.box.x1, plan.box.x2);
        for (std::int32_t x = row.first; x <= row.last; ++x) {
            const double px = x + 0.5 - a.x;
            const double t = length > 0.0 ? std::clamp((px * dx + py * dy) / (length * length), 0.0, 1.0) : 0.0;
            const auto inside =
                static_cast<float>(half - std::sqrt((px - t * dx) * (px - t * dx) + (py - t * dy) * (py - t * dy)));
            const std::size_t at = index_of(plan, x, y);
            float& known = field.work[at];
            const std::uint8_t there = field.colour[at];  // nobody's: what `work` holds is from an older picture
            if (there == colour ? inside > known : inside > 0.0F || (inside > -0.5F && there == kNobodysArea)) {
                known = inside;
                field.colour[at] = colour;
            }
        }
    }
}

}  // namespace

void hexagon_field(const AreaPlan& plan, AreaField& field) {
    const auto galaxy = [&](std::int32_t x, std::int32_t y) {
        return hexagon_at((x - plan.origin.x) / plan.unit, (y - plan.origin.y) / plan.unit);
    };
    const Hexagon a = galaxy(plan.box.x1, plan.box.y1);
    const Hexagon b = galaxy(plan.box.x2 + 1, plan.box.y2 + 1);
    const Hexagon first{a.column - 2, a.row - 2};
    const Hexagon last{b.column + 2, b.row + 2};
    const HexagonOwners owners(plan, first, last);
    for (std::int32_t r = first.row + 1; r < last.row; ++r) {
        for (std::int32_t c = first.column + 1; c < last.column; ++c) {
            draw_hexagon(plan, owners, {c, r}, field);
        }
    }
}

void corridor_field(const AreaPlan& plan, AreaField& field) {
    field.work.resize(field.colour.size());
    const double half = std::max(kBandHalf * plan.unit, kLeastBand);
    for (const AreaBand& band : plan.bands) {
        draw_capsule(plan, field, band.from, band.to, half, band.colour);
    }
    const double node = std::max(kNodeHalf * plan.unit, kLeastNode);
    for (const AreaStar& star : plan.stars) {
        draw_capsule(plan, field, {star.x, star.y}, {star.x, star.y}, node, star.colour);
    }
    const std::size_t all = field.colour.size();
    for (std::size_t i = nobodys_run(field.colour.data(), all); i < all;
         i += 1 + nobodys_run(field.colour.data() + i + 1, all - i - 1)) {
        const int level = line_level(field.work[i], static_cast<float>(plan.line));
        field.line[i] = static_cast<std::uint8_t>(level);
        field.strength[i] = static_cast<std::uint8_t>(field.work[i] > 0.0F ? kFullShade : 0);
        if (level == 0 && field.work[i] <= 0.0F) {
            field.colour[i] = kNobodysArea;
        }
    }
}

}  // namespace openmoo2::ui
