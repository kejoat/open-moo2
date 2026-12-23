// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/wide_landscape.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"

namespace openmoo2::ui {
namespace {

// Widening a surface picture: constants of the search for the join, the shading and the dimming.
using Colour = std::array<std::int32_t, 3>;

constexpr std::int32_t kW = kScreenSize.w;
constexpr std::int32_t kH = kScreenSize.h;
constexpr std::int32_t kStepPitch = 8;   // the steps that are tried
constexpr std::int32_t kSearchRows = 2;  // every second row is enough to compare them
constexpr std::int32_t kSkyEdge = 400;   // ground beside sky
constexpr std::int32_t kBend = 2;        // columns the cut may move from one row to the next
constexpr std::int32_t kBendCost = 6;    // for each of them
constexpr std::int32_t kMeanX = 16;      // half the size of the area whose mean colour is the shade of a place
constexpr std::int32_t kMeanY = 5;
constexpr std::int32_t kShadeRows = 8;    // the difference in shade is the mean over so many rows above and below
constexpr std::int32_t kShadeFade = 128;  // columns over which the copy finds back to its own shade
constexpr std::int32_t kShadeSeen = 6;    // a smaller difference is not seen
constexpr std::int32_t kShadeFull = 32;   // from here on the two sides are different things (water and rock), not
constexpr std::int32_t kShadeNone = 64;   // one ground in different light: less and less is taken over
// A landmark (a bright hill) would be seen twice, so the copy shows less of what is lighter than its rows.
constexpr std::int32_t kRowsY = 10;         // rows above and below that count
constexpr std::int32_t kStandsOut = 12;     // so much lighter is ordinary ground; of the rest a part is left:
constexpr std::int32_t kStandsOutLeft = 5;  // one part of so many
constexpr std::int32_t kDimFade = 48;       // columns behind the cut over which this begins

// The picture as indices and colours, with fast mean colours of its ground.
class Ground {
public:
    Ground(const render::Sprite& picture, const formats::Vga6Palette& palette)
        : pixels_(kScreenSize, 0), is_ground_(cells(kW, kH), 0), shades_(cells(kW, kH)) {
        // A pixel that shows what was there before is sky.
        render::Framebuffer8 other(kScreenSize, 1);
        render::draw_sprite(pixels_, picture, {0, 0}, &kWholeScreen);
        render::draw_sprite(other, picture, {0, 0}, &kWholeScreen);
        for (std::size_t i = 0; i < colours_.size(); ++i) {
            colours_[i] = {formats::expand_6bit(palette[i].r), formats::expand_6bit(palette[i].g),
                           formats::expand_6bit(palette[i].b)};
        }
        std::vector<Sum> sums(cells(kW + 1, kH + 1));
        for (std::int32_t y = 0; y < kH; ++y) {
            Sum line{};
            for (std::int32_t x = 0; x < kW; ++x) {
                if (pixels_.at({x, y}) == other.at({x, y})) {
                    const std::uint8_t index = pixels_.at({x, y});
                    is_ground_[at(x, y)] = 1;
                    used_[index] = true;
                    for (std::size_t c = 0; c < 3; ++c) {
                        line[c] += colours_[index][c];
                    }
                    ++line[3];
                }
                for (std::size_t c = 0; c < line.size(); ++c) {
                    sums[sum_at(x + 1, y + 1)][c] = sums[sum_at(x + 1, y)][c] + line[c];
                }
            }
        }
        for (std::int32_t y = 0; y < kH; ++y) {
            for (std::int32_t x = 0; x < kW; ++x) {
                shades_[at(x, y)] = mean(sums, {x - kMeanX, x + kMeanX + 1}, {y - kMeanY, y + kMeanY + 1});
            }
            row_light_[static_cast<std::size_t>(y)] = light(mean(sums, {0, kW}, {y - kRowsY, y + kRowsY + 1}));
        }
    }

    [[nodiscard]] bool ground(std::int32_t x, std::int32_t y) const { return is_ground_[at(x, y)] != 0; }
    [[nodiscard]] std::uint8_t index(std::int32_t x, std::int32_t y) const { return pixels_.at({x, y}); }
    [[nodiscard]] const Colour& colour(std::uint8_t index) const { return colours_[index]; }

    // The mean colour of the ground round a place.
    [[nodiscard]] const Colour& shade(std::int32_t x, std::int32_t y) const { return shades_[at(x, y)]; }

    // The ground round a place and how much a copy of it is toned down.
    // How light a place is and how light it is in a copy, both 0 .. 255 and the same for ordinary ground.
    struct Dimmed {
        std::int32_t from = 0;
        std::int32_t to = 0;
    };
    [[nodiscard]] Dimmed dimmed(std::int32_t x, std::int32_t y) const {
        const std::int32_t own = light(shade(x, y));
        const std::int32_t ordinary = row_light_[static_cast<std::size_t>(y)] + kStandsOut;
        return {own, own <= ordinary ? own : ordinary + (own - ordinary) / kStandsOutLeft};
    }

    // The picture's own colour that is closest.
    [[nodiscard]] std::uint8_t closest(const Colour& wanted) const {
        std::size_t best = 0;
        std::int32_t distance = std::numeric_limits<std::int32_t>::max();
        for (std::size_t i = 0; i < colours_.size(); ++i) {
            if (!used_[i]) {
                continue;
            }
            const Colour& c = colours_[i];
            const std::int32_t d =
                2 * std::abs(c[0] - wanted[0]) + 3 * std::abs(c[1] - wanted[1]) + std::abs(c[2] - wanted[2]);
            if (d < distance) {
                distance = d;
                best = i;
            }
        }
        return static_cast<std::uint8_t>(best);
    }

private:
    using Sum = std::array<std::int32_t, 4>;  // red, green, blue, ground pixels
    static std::int32_t light(const Colour& c) { return (2 * c[0] + 5 * c[1] + c[2]) / 8; }
    static std::size_t cells(std::int32_t w, std::int32_t h) {
        return static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    }
    static std::size_t at(std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(kW) + static_cast<std::size_t>(x);
    }
    static std::size_t sum_at(std::int32_t x, std::int32_t y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(kW + 1) + static_cast<std::size_t>(x);
    }

    struct Range {
        std::int32_t from = 0;
        std::int32_t end = 0;
    };
    static Colour mean(const std::vector<Sum>& sums, Range columns, Range rows) {
        const std::int32_t x1 = std::max(0, columns.from);
        const std::int32_t x2 = std::min(kW, columns.end);
        const std::int32_t y1 = std::max(0, rows.from);
        const std::int32_t y2 = std::min(kH, rows.end);
        Sum s{};
        for (std::size_t c = 0; c < s.size(); ++c) {
            s[c] =
                sums[sum_at(x2, y2)][c] - sums[sum_at(x2, y1)][c] - sums[sum_at(x1, y2)][c] + sums[sum_at(x1, y1)][c];
        }
        const std::int32_t n = std::max(1, s[3]);
        return {s[0] / n, s[1] / n, s[2] / n};
    }

    render::Framebuffer8 pixels_;
    std::vector<std::uint8_t> is_ground_;
    std::vector<Colour> shades_;
    std::array<std::int32_t, static_cast<std::size_t>(kH)> row_light_{};
    std::array<Colour, 256> colours_{};
    std::array<bool, 256> used_{};
};

// A way from top to bottom where the picture and its copy meet, with its cost.
struct Cut {
    std::int64_t cost = 0;
    std::vector<std::int32_t> columns{};  // one for each row that was looked at
};

// The cheapest way from the top to the bottom through the columns that both pictures have, for one step.
Cut find_cut(const Ground& g, std::int32_t step, std::int32_t row_pitch) {
    const std::int32_t wide = kW - step;  // column k stands for column step + k of the picture and k of its copy
    const std::int32_t rows = (kH + row_pitch - 1) / row_pitch;
    const auto n = static_cast<std::size_t>(wide);
    std::vector<std::int64_t> sum(n, 0);
    std::vector<std::int64_t> last(n, 0);
    std::vector<std::int32_t> differs(n, 0);
    std::vector<std::int8_t> bend(n * static_cast<std::size_t>(rows), 0);
    for (std::int32_t r = 0; r < rows; ++r) {
        const std::int32_t y = r * row_pitch;
        for (std::int32_t k = 0; k < wide; ++k) {
            const bool a = g.ground(step + k, y);
            const bool b = g.ground(k, y);
            std::int32_t d = a == b ? 0 : kSkyEdge;
            if (a && b) {
                // The shade counts half: the copy takes it over afterwards.
                const Colour& shade_a = g.shade(step + k, y);
                const Colour& shade_b = g.shade(k, y);
                const Colour& own = g.colour(g.index(step + k, y));
                const Colour& copy = g.colour(g.index(k, y));
                for (std::size_t c = 0; c < 3; ++c) {
                    const std::int32_t light = shade_a[c] - shade_b[c];
                    d += std::abs(own[c] - copy[c] - light) + std::abs(light) / 2;
                }
            }
            differs[static_cast<std::size_t>(k)] = d;
        }
        std::swap(sum, last);
        for (std::int32_t k = 1; k < wide; ++k) {
            const auto i = static_cast<std::size_t>(k);
            std::int64_t from = std::numeric_limits<std::int64_t>::max();
            for (std::int32_t b = -kBend; r > 0 && b <= kBend; ++b) {
                if (k + b < 1 || k + b >= wide) {
                    continue;
                }
                const std::int64_t t = last[static_cast<std::size_t>(k + b)] + std::abs(b) * kBendCost;
                if (t < from) {
                    from = t;
                    bend[static_cast<std::size_t>(r) * n + i] = static_cast<std::int8_t>(b);
                }
            }
            sum[i] = (r > 0 ? from : 0) + differs[i] + differs[i - 1];
        }
    }
    Cut cut;
    const auto best = std::min_element(sum.begin() + 1, sum.end());
    cut.cost = *best;
    cut.columns.resize(static_cast<std::size_t>(rows));
    auto k = static_cast<std::int32_t>(best - sum.begin());
    for (std::int32_t r = rows; r-- > 0;) {
        cut.columns[static_cast<std::size_t>(r)] = step + k;
        k += bend[static_cast<std::size_t>(r) * n + static_cast<std::size_t>(k)];
    }
    return cut;
}

// The step and cut with the cheapest join.
LandscapeJoin best_join(const Ground& g) {
    LandscapeJoin join;
    std::int64_t best = std::numeric_limits<std::int64_t>::max();
    for (std::int32_t step = kLandscapeStepMin; step <= kLandscapeStepMax; step += kStepPitch) {
        // A landmark should come back as far away as possible: a short step has to be clearly better.
        const std::int64_t cost = find_cut(g, step, kSearchRows).cost * (1000 + 3 * (kLandscapeStepMax - step));
        if (cost <= best) {
            best = cost;
            join.step = step;
        }
    }
    const Cut cut = find_cut(g, join.step, 1);
    std::ranges::copy(cut.columns, join.cut.begin());
    return join;
}

// How much lighter or darker the picture is left of the cut than the copy right of it, for every row.
std::vector<Colour> shade_steps(const Ground& g, const LandscapeJoin& join) {
    std::vector<std::optional<Colour>> rows(static_cast<std::size_t>(kH));
    for (std::int32_t y = 0; y < kH; ++y) {
        const std::int32_t x = join.cut[static_cast<std::size_t>(y)];
        if (g.ground(x, y) && g.ground(x - join.step, y)) {
            const Colour& a = g.shade(x, y);
            const Colour& b = g.shade(x - join.step, y);
            rows[static_cast<std::size_t>(y)] = Colour{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
        }
    }
    std::vector<Colour> out(rows.size());
    for (std::int32_t y = 0; y < kH; ++y) {
        Colour sum{};
        std::int32_t n = 0;
        for (std::int32_t k = std::max(0, y - kShadeRows); k <= std::min(kH - 1, y + kShadeRows); ++k) {
            if (const auto& row = rows[static_cast<std::size_t>(k)]) {
                for (std::size_t c = 0; c < 3; ++c) {
                    sum[c] += (*row)[c];
                }
                ++n;
            }
        }
        std::int32_t most = 0;
        for (std::int32_t& c : sum) {
            c /= std::max(1, n);
            most = std::max(most, std::abs(c));
        }
        const std::int32_t part = most < kShadeSeen ? 0 : std::clamp(kShadeNone - most, 0, kShadeNone - kShadeFull);
        for (std::int32_t& c : sum) {
            c = c * part / (kShadeNone - kShadeFull);
        }
        out[static_cast<std::size_t>(y)] = sum;
    }
    return out;
}

// The colour of the copy of a place, `away` columns behind the cut.
std::uint8_t shaded(const Ground& g, render::Point place, const Colour& light, std::int32_t away) {
    const std::uint8_t index = g.index(place.x, place.y);
    const Ground::Dimmed dim = g.dimmed(place.x, place.y);
    const std::int32_t fade = std::max(0, kShadeFade - away);
    const std::int32_t part = std::min(away, kDimFade);
    Colour wanted = g.colour(index);
    std::int32_t most = 0;
    for (std::size_t c = 0; c < 3; ++c) {
        const std::int32_t less = wanted[c] * (dim.from - dim.to) * part / (std::max(1, dim.from) * kDimFade);
        const std::int32_t change = light[c] * fade / kShadeFade - less;
        wanted[c] = std::clamp(wanted[c] + change, 0, 255);
        most = std::max(most, std::abs(change));
    }
    return most < kShadeSeen / 2 ? index : g.closest(wanted);
}

// The light in a painted sky comes from one far point: its rays are straight and lean a little more from column to
// column. All slopes are columns to the left for each row down, in 1 / kLeanUnit.
constexpr std::int32_t kLeanUnit = 1024;
constexpr std::int32_t kLeanMost = 40;   // the steepest that is tried, in 1 / 64
constexpr std::int32_t kLeanRows = 64;   // rows below the first one that are compared with it
constexpr std::int32_t kLeanHalf = 28;   // half the columns that are compared
constexpr std::int32_t kLeanPitch = 16;  // from one place to the next
constexpr std::int32_t kGrainRows = 40;  // the rows of the sky whose grain the new rows show, to and fro
struct Lean {
    std::int32_t at_left = 0;  // the slope at column 0
    std::int32_t growth = 0;   // how much more it is at column kW

    // The column in row `down` of the ray that passes `up` rows above the first row at column `x`. Rounded only once: a
    // ray would get steps of its own otherwise.
    [[nodiscard]] std::int32_t source(std::int32_t x, std::int32_t up, std::int32_t down) const {
        constexpr std::int64_t kWhole = std::int64_t{kLeanUnit} * kW;
        const std::int64_t root =
            (std::int64_t{x} * kLeanUnit - std::int64_t{at_left} * up) * kWhole /
            (kWhole + std::int64_t{growth} * up);  // its column in the first row, in 1 / kLeanUnit
        const std::int64_t at = root - (at_left + growth * root / kWhole) * down;
        return static_cast<std::int32_t>(std::clamp<std::int64_t>((at + kLeanUnit / 2) / kLeanUnit, 0, kW - 1));
    }
    // Where the ray of column `x` of the first row is `down` rows below it (negative: above).
    [[nodiscard]] std::int32_t along(std::int32_t x, std::int32_t down) const {
        const std::int64_t slope = at_left + std::int64_t{growth} * x / kW;
        return x - static_cast<std::int32_t>((slope * down + (down >= 0 ? kLeanUnit / 2 : -kLeanUnit / 2)) / kLeanUnit);
    }
};

// The slope at which the rows below the first one fit it best round a column.
std::int32_t lean_at(const Ground& g, std::int32_t column) {
    const auto light = [&g](std::int32_t x, std::int32_t y) {
        const Colour& c = g.colour(g.index(x, y));
        return 2 * c[0] + 5 * c[1] + c[2];
    };
    std::int64_t best = std::numeric_limits<std::int64_t>::max();
    std::int32_t slope = 0;
    for (std::int32_t s = 0; s <= 2 * kLeanMost; ++s) {
        const std::int32_t lean = s % 2 == 0 ? s / 2 : -(s + 1) / 2;  // the smallest first: a plain sky has none
        std::int64_t differs = 0;
        std::int32_t n = 1;
        for (std::int32_t y = 8; y <= kLeanRows; y += 8) {
            for (std::int32_t x = column - kLeanHalf; x <= column + kLeanHalf; x += 2) {
                const std::int32_t below = x - lean * y / 64;
                if (x >= 0 && x < kW && below >= 0 && below < kW) {
                    differs += std::abs(light(x, 0) - light(below, y));
                    ++n;
                }
            }
        }
        if (differs * 256 / n < best) {
            best = differs * 256 / n;
            slope = lean;
        }
    }
    return slope * (kLeanUnit / 64);
}

// The straight line that lies closest to the slopes found.
Lean sky_lean(const Ground& g) {
    std::int64_t n = 0;
    std::int64_t sum_x = 0;
    std::int64_t sum_s = 0;
    std::int64_t sum_xx = 0;
    std::int64_t sum_xs = 0;
    for (std::int32_t x = 0; x < kW; x += kLeanPitch) {
        const std::int64_t s = lean_at(g, x);
        ++n;
        sum_x += x;
        sum_s += s;
        sum_xx += std::int64_t{x} * x;
        sum_xs += x * s;
    }
    const std::int64_t spread = n * sum_xx - sum_x * sum_x;
    const std::int64_t rise = (n * sum_xs - sum_x * sum_s) * kW / spread;
    return {.at_left = static_cast<std::int32_t>((sum_s - rise * sum_x / kW) / n),
            .growth = static_cast<std::int32_t>(rise)};
}

}  // namespace

// The best join of a picture with a copy of itself.
LandscapeJoin join_landscape(const render::Sprite& picture, const formats::Vga6Palette& palette) {
    return best_join(Ground(picture, palette));
}

// The picture with copies to the left and right, joined along the cut and shaded.
render::Sprite continue_landscape(const render::Sprite& picture, const formats::Vga6Palette& palette) {
    const Ground g(picture, palette);
    const LandscapeJoin join = best_join(g);
    const std::vector<Colour> steps = shade_steps(g, join);

    render::Sprite out;
    out.size = {kW + 2 * kLandscapeRoom, kH};
    for (std::int32_t y = 0; y < kH; ++y) {
        const std::int32_t cut = join.cut[static_cast<std::size_t>(y)];
        const Colour& light = steps[static_cast<std::size_t>(y)];
        const Colour back{-light[0], -light[1], -light[2]};
        std::int32_t skip = 0;
        bool open = false;  // a run is being written
        for (std::int32_t column = 0; column < out.size.w; ++column) {
            const std::int32_t x = column - kLandscapeRoom;
            const bool right = x >= cut;
            const bool left = x < cut - join.step;
            const std::int32_t from = right ? x - join.step : (left ? x + join.step : x);
            if (!g.ground(from, y)) {
                skip = open ? column : skip;
                open = false;
                continue;
            }
            if (!open) {
                out.runs.push_back({.row = y,
                                    .skip_from = skip,
                                    .column = column,
                                    .offset = static_cast<std::uint32_t>(out.bytes.size()),
                                    .count = 0});
                open = true;
            }
            out.bytes.push_back(right  ? shaded(g, {from, y}, light, x - cut)
                                : left ? shaded(g, {from, y}, back, cut - join.step - 1 - x)
                                       : g.index(from, y));
            ++out.runs.back().count;
        }
    }
    return out;
}

// See the header. Each new pixel follows its ray down into the first rows of the sky.
std::shared_ptr<const render::Sprite> continue_sky(const render::Sprite& picture, const formats::Vga6Palette& palette,
                                                   bool wide) {
    const Ground g(picture, palette);
    for (std::int32_t y = 0; y <= kLeanRows; ++y) {
        for (std::int32_t x = 0; x < kW; ++x) {
            if (!g.ground(x, y)) {
                return nullptr;
            }
        }
    }
    const Lean lean = sky_lean(g);
    // Above the continued picture its copies meet along the ray that begins at their cut; above the picture itself the
    // other end of its first row goes on where its rays leave room at the edge.
    LandscapeJoin join{.step = kW};
    join.cut.fill(kW);
    std::vector<Colour> steps(static_cast<std::size_t>(kH));
    if (wide) {
        join = best_join(g);
        steps = shade_steps(g, join);
    }
    const std::int32_t cut = join.cut[0];
    const Colour& light = steps[0];
    const Colour back{-light[0], -light[1], -light[2]};
    const std::int32_t room = wide ? kLandscapeRoom : 0;
    auto out = std::make_shared<render::Sprite>();
    out->size = {kW + 2 * room, kSkyRoom};
    out->coding = render::Sprite::Coding::raw;
    out->bytes.reserve(static_cast<std::size_t>(out->size.w) * static_cast<std::size_t>(out->size.h));
    for (std::int32_t row = 0; row < kSkyRoom; ++row) {
        const std::int32_t up = kSkyRoom - row;
        const std::int32_t round = up % (2 * kGrainRows);
        const std::int32_t down = std::min(round, 2 * kGrainRows - round);
        const std::int32_t edge = lean.along(cut, -up);  // where the picture ends in this row, and the copy at its left
        for (std::int32_t column = 0; column < out->size.w; ++column) {
            const std::int32_t x = column - room;
            const std::int32_t copy = x >= edge ? 1 : (x < edge - join.step ? -1 : 0);
            const std::int32_t from = lean.source(x - copy * join.step, up, down);
            const std::int32_t away = copy > 0 ? x - edge : edge - join.step - 1 - x;
            out->bytes.push_back(!wide || copy == 0 ? g.index(from, down)
                                                    : shaded(g, {from, down}, copy > 0 ? light : back, away));
        }
    }
    return out;
}

// See the header.
void draw_landscape_pictures(Surface& surface, const LandscapePictures& pictures, render::Point at) {
    const std::int32_t left = pictures.wide != nullptr ? at.x - kLandscapeRoom : at.x;
    if (const render::Sprite* ground = pictures.wide != nullptr ? pictures.wide : pictures.picture) {
        surface.draw(*ground, {left, at.y});
    }
    if (pictures.sky != nullptr && at.y > 0) {
        surface.draw(*pictures.sky, {left, at.y - kSkyRoom});
    }
}

// See the header.
void draw_landscape_stars(Surface& surface, const render::Sprite& stars, render::Point corner) {
    for (std::int32_t y = corner.y; y + kScreenSize.h > 0; y -= kScreenSize.h) {
        for (std::int32_t x = corner.x > 0 ? corner.x - kScreenSize.w : 0; x < surface.width(); x += kScreenSize.w) {
            surface.draw(stars, {x, y});
        }
    }
}

}  // namespace openmoo2::ui
