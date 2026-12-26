// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The styles of the areas that are made of shapes (#698, docs/design/map-areas.md): hexagons, sectors, corridors. The
// two grids stand still in the galaxy, and whose a part is they ask in whole galaxy units: nothing swims and nothing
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
            for (std::size_t k = 0; k < out.size(); ++k) {
                const double inside = std::max(half - dx * out[k].x - dy * out[k].y, 0.0);
                double& least = border[k] ? outer : inner;
                least = std::min(least, inside);
            }
            field.line[index_of(plan, x, y)] = both_lines(plan, outer, inner);
        }
    }
}

// ---- sectors -------------------------------------------------------------------------------------------------------

constexpr std::int32_t kSectorParsecs = 6;  // about: the galaxy is cut into equal parts

struct Sectors {
    std::int32_t columns = 1;
    std::int32_t rows = 1;
    std::vector<std::vector<std::uint8_t>> owners{};  // row by row; several when as many stars belong to each

    [[nodiscard]] const std::vector<std::uint8_t>* at(std::int32_t column, std::int32_t row) const noexcept {
        return column < 0 || row < 0 || column >= columns || row >= rows
                   ? nullptr
                   : &owners[static_cast<std::size_t>(row * columns + column)];
    }
    // True when the whole neighbour belongs to that empire.
    [[nodiscard]] bool all_of(std::int32_t column, std::int32_t row, std::uint8_t colour) const noexcept {
        const std::vector<std::uint8_t>* o = at(column, row);
        return o != nullptr && o->size() == 1 && o->front() == colour;
    }
};

Sectors sectors_of(const AreaPlan& plan) {
    constexpr std::int32_t kSide = kSectorParsecs * sim::kUnitsPerParsec;
    Sectors out{.columns = std::max((plan.galaxy.w + kSide / 2) / kSide, 1),
                .rows = std::max((plan.galaxy.h + kSide / 2) / kSide, 1)};
    struct Count {
        std::int32_t stars = 0;
        std::int32_t x = 0;  // all their places added up
    };
    std::vector<std::array<Count, kAllColours>> sectors(static_cast<std::size_t>(out.columns * out.rows));
    for (const AreaStar& star : plan.stars) {
        const std::int32_t c = std::clamp(star.gx * out.columns / plan.galaxy.w, 0, out.columns - 1);
        const std::int32_t r = std::clamp(star.gy * out.rows / plan.galaxy.h, 0, out.rows - 1);
        if (star.colour < kAllColours) {
            Count& count = sectors[static_cast<std::size_t>(r * out.columns + c)][star.colour];
            ++count.stars;
            count.x += star.gx;
        }
    }
    for (const std::array<Count, kAllColours>& s : sectors) {
        const std::int32_t most = std::ranges::max(s, {}, &Count::stars).stars;
        std::vector<std::uint8_t>& owners = out.owners.emplace_back();
        for (std::size_t colour = 0; colour < kAllColours && most > 0; ++colour) {
            if (s[colour].stars == most) {
                owners.push_back(static_cast<std::uint8_t>(colour));
            }
        }
        // Several: from left to right as their stars are, so that a star rather stands in its empire's strip.
        std::ranges::stable_sort(owners, {}, [&](std::uint8_t colour) { return s[colour].x; });
    }
    return out;
}

// A part of a sector on the canvas and which of its sides are borders (left, right, top, bottom).
struct SectorPart {
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    std::array<bool, 4> border{};
    std::uint8_t colour = kNobodysArea;
};

void draw_part(const AreaPlan& plan, const SectorPart& part, AreaField& field) {
    const bool nobodys = part.colour == kNobodysArea;
    const Pixels rows = pixels(part.y1, part.y2, plan.box.y1, plan.box.y2);
    const Pixels columns = pixels(part.x1, part.x2, plan.box.x1, plan.box.x2);
    const double calm = plan.line + 1.0;
    for (std::int32_t y = rows.first; y <= rows.last; ++y) {
        if (!nobodys) {
            fill(plan, field, y, columns.first, columns.last, part.colour);
        }
        const double top = y + 0.5 - part.y1;
        const double bottom = part.y2 - y - 0.5;
        const bool quiet = top > calm && bottom > calm;
        for (std::int32_t x = columns.first; x <= columns.last; ++x) {
            const std::array<double, 4> off{x + 0.5 - part.x1, part.x2 - x - 0.5, top, bottom};
            if (quiet && off[0] > calm && off[1] > calm) {  // on to the right side
                x = std::max(x, std::min(columns.last, static_cast<std::int32_t>(std::floor(part.x2 - calm - 0.5))));
                continue;
            }
            const std::size_t at = index_of(plan, x, y);
            if (nobodys) {
                const double wide = std::max(plan.line / 2.0, 1.0);
                if (off[0] < wide || off[2] < wide || (part.border[1] && off[1] < wide) ||
                    (part.border[3] && off[3] < wide)) {
                    field.colour[at] = kGridArea;
                    field.line[at] = 1;
                }
                continue;
            }
            double outer = kFar;
            double inner = kFar;
            for (std::size_t k = 0; k < off.size(); ++k) {
                double& least = part.border[k] ? outer : inner;
                least = std::min(least, std::max(off[k], 0.0));
            }
            field.line[at] = both_lines(plan, outer, inner);
        }
    }
}

// ---- corridors -----------------------------------------------------------------------------------------------------

constexpr double kBandHalf = 0.2 * sim::kUnitsPerParsec;  // half the width of a band, in galaxy units
constexpr double kNodeHalf = 0.6 * sim::kUnitsPerParsec;  // the disc round a star
constexpr double kLeastBand = 2.5;                        // the same in pixels, where the whole galaxy is shown
constexpr double kLeastNode = 8.0;
constexpr float kOutside = -1.0F;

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
            const auto inside = static_cast<float>(half - std::hypot(px - t * dx, py - t * dy));
            const std::size_t at = index_of(plan, x, y);
            float& known = field.work[at];
            if (field.colour[at] == colour ? inside > known : inside > 0.0F || (inside > -0.5F && known <= kOutside)) {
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

void sector_field(const AreaPlan& plan, AreaField& field) {
    if (plan.galaxy.w <= 0 || plan.galaxy.h <= 0) {
        return;
    }
    const Sectors sectors = sectors_of(plan);
    const auto x_of = [&](std::int32_t c) {
        return plan.origin.x + plan.unit * plan.galaxy.w * c / static_cast<double>(sectors.columns);
    };
    const auto y_of = [&](std::int32_t r) {
        return plan.origin.y + plan.unit * plan.galaxy.h * r / static_cast<double>(sectors.rows);
    };
    for (std::int32_t r = 0; r < sectors.rows; ++r) {
        for (std::int32_t c = 0; c < sectors.columns; ++c) {
            const std::vector<std::uint8_t>& owners = *sectors.at(c, r);
            const SectorPart whole{.x1 = x_of(c), .x2 = x_of(c + 1), .y1 = y_of(r), .y2 = y_of(r + 1)};
            if (owners.empty()) {  // only the grid, each line once
                SectorPart free = whole;
                free.border = {true, c + 1 == sectors.columns, true, r + 1 == sectors.rows};
                draw_part(plan, free, field);
            }
            // As many stars each: upright strips side by side.
            const double strip = (whole.x2 - whole.x1) / static_cast<double>(std::max<std::size_t>(owners.size(), 1));
            for (std::size_t k = 0; k < owners.size(); ++k) {
                SectorPart part = whole;
                part.colour = owners[k];
                part.x1 = whole.x1 + strip * static_cast<double>(k);
                part.x2 = whole.x1 + strip * static_cast<double>(k + 1);
                const std::vector<std::uint8_t>* left = sectors.at(c - 1, r);
                const std::vector<std::uint8_t>* right = sectors.at(c + 1, r);
                part.border = {
                    k > 0 || left == nullptr || left->empty() || left->back() != part.colour,
                    k + 1 < owners.size() || right == nullptr || right->empty() || right->front() != part.colour,
                    !sectors.all_of(c, r - 1, part.colour), !sectors.all_of(c, r + 1, part.colour)};
                draw_part(plan, part, field);
            }
            const auto gap = static_cast<std::int32_t>(std::lround(2.0 + 2.0 * plan.line));
            field.labels.push_back({.at = {static_cast<std::int32_t>(std::floor(whole.x1)) + gap,
                                           static_cast<std::int32_t>(std::floor(whole.y1)) + gap},
                                    .number = r * sectors.columns + c + 1});
        }
    }
}

void corridor_field(const AreaPlan& plan, AreaField& field) {
    field.work.assign(field.colour.size(), kOutside);
    const double half = std::max(kBandHalf * plan.unit, kLeastBand);
    for (const AreaBand& band : plan.bands) {
        draw_capsule(plan, field, band.from, band.to, half, band.colour);
    }
    const double node = std::max(kNodeHalf * plan.unit, kLeastNode);
    for (const AreaStar& star : plan.stars) {
        draw_capsule(plan, field, {star.x, star.y}, {star.x, star.y}, node, star.colour);
    }
    for (std::size_t i = 0; i < field.work.size(); ++i) {
        if (field.colour[i] != kNobodysArea) {
            const int level = line_level(field.work[i], static_cast<float>(plan.line));
            field.line[i] = static_cast<std::uint8_t>(level);
            field.strength[i] = static_cast<std::uint8_t>(field.work[i] > 0.0F ? kFullShade : 0);
            if (level == 0 && field.work[i] <= 0.0F) {
                field.colour[i] = kNobodysArea;
            }
        }
    }
}

}  // namespace openmoo2::ui
