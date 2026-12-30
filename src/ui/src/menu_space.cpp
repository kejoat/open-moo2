// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The space beside the main menu's painting: measured at its edge, computed in 16.16 whole numbers.
#include "openmoo2/ui/menu_space.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "openmoo2/core/covered_thread.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/render/scaling.hpp"
#include "openmoo2/ui/surface.hpp"
#include "openmoo2/ui/wide_lists.hpp"

namespace openmoo2::ui {
namespace {

// ---- whole-number arithmetic ----------------------------------------------------------------------------------

using Fixed = std::int64_t;  // 1 = 65536
constexpr Fixed kOne = 65536;

// A decimal constant: 62 hundredths = part(62, 100).
constexpr Fixed part(Fixed n, Fixed d) noexcept {
    return n * kOne / d;
}
constexpr Fixed mul(Fixed a, Fixed b) noexcept {
    return (a * b) >> 16;
}
constexpr Fixed whole(std::int64_t v) noexcept {
    return v * kOne;
}

// Square root of a number that is not negative.
Fixed root(Fixed v) noexcept {
    std::uint64_t rest = static_cast<std::uint64_t>(std::max<Fixed>(v, 0)) << 16U;
    std::uint64_t out = 0;
    for (std::uint64_t bit = std::uint64_t{1} << 46U; bit != 0; bit >>= 2U) {
        if (rest >= out + bit) {
            rest -= out + bit;
            out = (out >> 1U) + bit;
        } else {
            out >>= 1U;
        }
    }
    return static_cast<Fixed>(out);
}

// e to the power of -v, v not negative.
Fixed falling(Fixed v) noexcept {
    if (v >= whole(12)) {
        return 0;
    }
    const Fixed f = v & (kOne - 1);
    Fixed out = kOne;
    for (Fixed n = 7; n > 0; --n) {  // the series 1 - f (1 - f / 2 (1 - f / 3 ...))
        out = kOne - mul(f, out) / n;
    }
    constexpr Fixed kInverseE = 24109;
    for (Fixed n = v >> 16; n > 0; --n) {
        out = mul(out, kInverseE);
    }
    return out;
}

// 0 below a, 1 above b, a soft way between them.
Fixed step(Fixed a, Fixed b, Fixed v) noexcept {
    if (b <= a) {
        return v < a ? 0 : kOne;
    }
    const Fixed x = std::clamp<Fixed>((v - a) * kOne / (b - a), 0, kOne);
    return mul(mul(x, x), 3 * kOne - 2 * x);
}

// ---- chance and noise -----------------------------------------------------------------------------------------

constexpr std::uint32_t kStart = 438;  // the start number: another one is another sky

// A number of 32 bits from two coordinates and the number of its use.
std::uint32_t chance(std::int64_t a, std::int64_t b, std::uint32_t use) noexcept {
    std::uint32_t h = (static_cast<std::uint32_t>(a) * 0x9E3779B1U) ^ (static_cast<std::uint32_t>(b) * 0x85EBCA77U) ^
                      ((use + kStart) * 0xC2B2AE3DU);
    h = (h ^ (h >> 15U)) * 0x2C1B3C6DU;
    h = (h ^ (h >> 12U)) * 0x297A2D39U;
    return h ^ (h >> 15U);
}
Fixed chance_part(std::int64_t a, std::int64_t b, std::uint32_t use) noexcept {
    return static_cast<Fixed>(chance(a, b, use) >> 16U);
}

// Soft noise of `Octaves` layers, each about twice as fine and half as strong; 0..1.
template <std::size_t Octaves>
class Noise {
public:
    explicit Noise(std::uint32_t use) noexcept : use_(use) {}
    Fixed at(Fixed x, Fixed y) noexcept {
        Fixed sum = 0;
        for (std::size_t k = 0; k < Octaves; ++k) {
            sum = 2 * sum + layer(k, x, y);
            x = mul(x, part(203, 100)) + part(71, 10);
            y = mul(y, part(203, 100)) + part(37, 10);
        }
        return sum / ((Fixed{1} << Octaves) - 1);
    }

private:
    // The corners of the cell looked at last: neighbouring pixels mostly share it.
    struct Cell {
        Fixed i = INT64_MIN;
        Fixed j = 0;
        std::array<Fixed, 4> corner{};
    };
    Fixed layer(std::size_t k, Fixed x, Fixed y) noexcept {
        Cell& c = cells_[k];
        const Fixed i = x >> 16;
        const Fixed j = y >> 16;
        if (c.i != i || c.j != j) {
            const std::uint32_t use = use_ + static_cast<std::uint32_t>(k);
            c = {i,
                 j,
                 {chance_part(i, j, use), chance_part(i + 1, j, use), chance_part(i, j + 1, use),
                  chance_part(i + 1, j + 1, use)}};
        }
        const Fixed u = step(0, kOne, x & (kOne - 1));
        const Fixed v = step(0, kOne, y & (kOne - 1));
        const Fixed top = c.corner[0] + mul(c.corner[1] - c.corner[0], u);
        const Fixed bottom = c.corner[2] + mul(c.corner[3] - c.corner[2], u);
        return top + mul(bottom - top, v);
    }
    std::uint32_t use_;
    std::array<Cell, Octaves> cells_{};
};

// ---- what is measured in the painting --------------------------------------------------------------------------

constexpr std::int32_t kRows = kScreenSize.h;
constexpr std::int32_t kLeft = 42, kRight = 599;        // the columns of the painting inside the old frame
constexpr std::int32_t kTop = 38, kBottom = 445;        // its rows, some of them behind brackets and device
constexpr std::int32_t kArmFirst = 286, kArmEnd = 322;  // the station's long arm meets the right edge here
constexpr std::int32_t kMostExtra = render::kMaxWideWidth - kScreenSize.w;

using Colour = std::array<Fixed, 3>;
using Pixel = std::array<std::int32_t, 3>;

enum class Side : std::uint8_t { left, right };

// The painting in colours.
class Painting {
public:
    Painting(const render::Framebuffer8& picture, const formats::Palette& palette) noexcept
        : picture_(&picture), palette_(&palette) {}
    [[nodiscard]] Pixel at(std::int32_t x, std::int32_t y) const {
        const formats::Rgb c = palette_->colors[picture_->at({x, y})];
        return {c.r, c.g, c.b};
    }

private:
    const render::Framebuffer8* picture_;
    const formats::Palette* palette_;
};

// The middle value of every channel.
Pixel median(const std::vector<Pixel>& pixels) {
    Pixel out{};
    std::vector<std::int32_t> v(pixels.size());
    for (std::size_t c = 0; c < out.size() && !pixels.empty(); ++c) {
        std::ranges::transform(pixels, v.begin(), [c](const Pixel& p) { return p.at(c); });
        const auto middle = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
        std::ranges::nth_element(v, middle);
        out.at(c) = *middle;
    }
    return out;
}

// A pixel of the painting beside the middle colour round it: what it adds (a star), or how many percent lighter it is.
struct Grain {
    Pixel add{};
    std::int32_t lighter = 0;
};
// A little square of them: small stars and grain with their neighbours. One by one the same pixels would be as many as
// the painting's but look rougher (#1846).
constexpr std::int32_t kSquare = 5;
using Piece = std::array<Grain, static_cast<std::size_t>(kSquare) * static_cast<std::size_t>(kSquare)>;

// One edge of the painting: colours per row, engine flames that reach it, and the grain of the small stars.
struct Edge {
    std::array<Colour, kRows> fine{};  // right at the edge, every streak of the nebula
    std::array<Colour, kRows> soft{};  // the same without details, for farther away
    std::array<Colour, kRows> flame{};
    std::vector<Piece> dark{};   // of black space
    std::vector<Piece> cloud{};  // of the nebula
};

constexpr Fixed kRise = part(62, 100);  // rows the painting's streaks rise in a column to the right

Edge measure_edge(const Painting& p, Side side) {
    constexpr std::int32_t kFirst = 43, kEnd = 437;  // rows without bracket and device
    const auto open = [side](std::int32_t y) {
        return y >= kFirst && y < kEnd && (side == Side::left || y < kArmFirst || y >= kArmEnd);
    };
    const std::int32_t first = side == Side::left ? kLeft + 1 : kRight - 9;
    const auto block = [&](std::int32_t row, std::int32_t reach, std::int32_t x, std::int32_t columns) {
        std::vector<Pixel> out;
        for (std::int32_t y = row - reach; y <= row + reach; ++y) {
            for (std::int32_t n = 0; open(y) && n < columns; ++n) {
                out.push_back(p.at(x + n, y));
            }
        }
        return out;
    };
    // The middle colour of a short piece of a streak that ends at the edge in this row.
    const auto along_streak = [&](std::int32_t row) {
        constexpr std::int32_t kLong = 6;
        std::vector<Pixel> out;
        for (std::int32_t n = 0; n < kLong; ++n) {
            const auto rise = static_cast<std::int32_t>((n * kRise + kOne / 2) >> 16);
            const std::int32_t x = side == Side::left ? kLeft + 1 + n : kRight - 2 - n;
            for (std::int32_t k = -1; k <= 1; ++k) {
                if (const std::int32_t y = row + k + (side == Side::left ? -rise : rise); open(y)) {
                    out.push_back(p.at(x, y));
                }
            }
        }
        return median(out);
    };
    std::array<Pixel, kRows> soft{};
    std::array<Pixel, kRows> fine{};
    std::vector<std::int32_t> rows;
    for (std::int32_t y = kFirst; y < kEnd; ++y) {
        if (open(y)) {
            rows.push_back(y);
            soft.at(static_cast<std::size_t>(y)) = median(block(y, 5, first, 8));
            fine.at(static_cast<std::size_t>(y)) = along_streak(y);
        }
    }
    Edge out;
    for (std::int32_t y = 0; y < kRows; ++y) {
        const auto at = static_cast<std::size_t>(y);
        // Rows behind frame or arm take the colours of the nearest open one and lose them with the distance.
        const std::int32_t near =
            *std::ranges::min_element(rows, {}, [y](std::int32_t row) { return std::max(row - y, y - row); });
        const Fixed gone = falling(whole(std::max(near - y, y - near)) / 14);
        // The mean of the rows round it, the farther the less.
        const auto smooth = [&](const std::array<Pixel, kRows>& from, std::int32_t spread) {
            Colour sum{};
            Fixed weight = 0;
            for (std::int32_t k = near - 9; k <= near + 9; ++k) {
                if (open(k)) {
                    const Fixed w = falling(whole(std::int64_t{k - near} * (k - near)) / spread);
                    weight += w;
                    for (std::size_t c = 0; c < 3; ++c) {
                        sum.at(c) += w * from.at(static_cast<std::size_t>(k)).at(c);
                    }
                }
            }
            for (Fixed& c : sum) {
                c = mul(gone, c * kOne / weight);
            }
            sum[1] = std::min(sum[1], sum[0]);  // space has no green, lettering has
            return sum;
        };
        constexpr std::int32_t kSoftSpread = 32, kFineSpread = 2;
        Colour& s = out.soft.at(at);
        Colour& f = out.fine.at(at);
        s = smooth(soft, kSoftSpread);
        f = smooth(fine, kFineSpread);
        if (f[2] >= f[0] || 10 * f[1] >= 7 * f[0]) {
            f = s;  // no nebula, only the painting's dark grey and blue grain
        }
        if (!open(y)) {
            continue;
        }
        const Pixel raw = median(block(y, 0, first, 8));
        const bool blue = s[2] > s[0] + whole(5);  // blue at the edge is a flame: it goes on level
        for (std::size_t c = 0; c < 3; ++c) {
            if (blue) {
                out.flame.at(at).at(c) = whole(raw.at(c));
                s.at(c) = f.at(c) = 0;
            } else if (raw[2] > raw[0] + 6) {
                out.flame.at(at).at(c) = std::max<Fixed>(0, whole(raw.at(c)) - s.at(c));
                f.at(c) = s.at(c);
            }
        }
    }
    for (std::size_t n = 4; n + 4 < rows.size(); n += 2) {
        for (std::int32_t a = 1; a < 41; a += 5) {
            const std::int32_t x = side == Side::left ? kLeft + a : kRight - a - 5;
            const std::vector<Pixel> square = block(rows[n], kSquare / 2, x, kSquare);
            const Pixel m = median(square);
            const bool black = std::ranges::max(m) < 10;
            if (std::ranges::max(m) > 60 || m[1] > m[0] + 7 || m[2] > m[0] + 7 || (!black && 10 * m[1] >= 7 * m[0]) ||
                square.size() != Piece{}.size()) {
                continue;  // a ship or lettering
            }
            constexpr std::int32_t kStar = 30, kMostStars = 6;  // more of them are the edge of something painted
            Piece piece{};
            std::int32_t stars = 0;
            bool sky = true;
            for (std::size_t k = 0; k < piece.size(); ++k) {
                const Pixel& q = square[k];
                const Pixel e{q[0] - m[0], q[1] - m[1], q[2] - m[2]};
                const std::int32_t middle = std::ranges::max(m);
                const bool star = std::ranges::max(e) > kStar;
                if (black) {
                    piece.at(k).add = e;
                } else if (star) {  // it keeps its own colour before any nebula
                    piece.at(k).add = {q[0] - middle, q[1] - middle, q[2] - middle};
                } else {
                    piece.at(k).lighter = 100 * (std::ranges::max(q) - middle) / middle;
                }
                stars += star ? 1 : 0;
                // Green is lettering, blue a flame of the engines.
                sky = sky && std::ranges::max(e) < 150 && q[2] <= q[0] + 20 &&
                      (black ? e[1] <= e[0] + 24 : q[1] <= q[0] + 8);
            }
            if (sky && stars <= kMostStars) {
                (black ? out.dark : out.cloud).push_back(piece);
            }
        }
    }
    return out;
}

// The red and the violet of the painting's nebula: the mean of the stronger pieces in two of its corners.
std::pair<Colour, Colour> nebula_colours(const Painting& p) {
    std::array<Colour, 2> sum{};
    std::array<Fixed, 2> count{};
    const auto look = [&](std::int32_t left, std::int32_t right, std::int32_t top, std::int32_t bottom) {
        for (std::int32_t y = top; y < bottom; y += 4) {
            for (std::int32_t x = left; x < right; x += 4) {
                std::vector<Pixel> piece;
                for (std::int32_t n = 0; n < 16; ++n) {
                    piece.push_back(p.at(x + n % 4, y + n / 4));
                }
                const Pixel m = median(piece);
                if (m[0] >= 20 && m[0] < 90 && 10 * m[1] < 7 * m[0]) {
                    const std::size_t kind = 100 * m[2] < 35 * m[0] ? 0 : 1;
                    ++count.at(kind);
                    for (std::size_t c = 0; c < 3; ++c) {
                        sum.at(kind).at(c) += whole(m.at(c));
                    }
                }
            }
        }
    };
    look(44, 130, 330, 436);
    look(550, 596, 46, 134);
    std::array<Colour, 2> out{Colour{whole(40), whole(2), whole(2)}, Colour{whole(36), whole(16), whole(36)}};
    for (std::size_t kind = 0; kind < 2; ++kind) {
        for (std::size_t c = 0; count.at(kind) > 8 && c < 3; ++c) {
            out.at(kind).at(c) = sum.at(kind).at(c) / count.at(kind);
        }
    }
    return {out[0], out[1]};
}

// ---- the sky of one side ---------------------------------------------------------------------------------------

// Colours by distance from the painting (0 = beside it) and row: a wider canvas shows more of the same sky.
struct Sky {
    std::int32_t columns = 0;
    std::vector<std::array<std::int32_t, 3>> pixels{};  // 16.16
    [[nodiscard]] std::array<std::int32_t, 3>& at(std::int32_t d, std::int32_t y) {
        return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(columns) + static_cast<std::size_t>(d)];
    }
    void set(std::int32_t d, std::int32_t y, const Colour& c) {
        for (std::size_t i = 0; i < 3; ++i) {
            at(d, y).at(i) = static_cast<std::int32_t>(c.at(i));
        }
    }
};

// Nebula, the painting's own colours that get lost, and the grain of small stars. The painted nebula has flat colours
// with single stars on them, so ours has no noise of its own.
void paint_nebula(Sky& sky, const Edge& edge, const std::pair<Colour, Colour>& nebula, Side side) {
    const auto& [red, violet] = nebula;
    const std::int32_t base = side == Side::left ? 100 : 900;
    const std::int32_t away = side == Side::left ? -1 : 1;
    Noise<3> bend_x(10);
    Noise<3> bend_y(20);
    Noise<5> first(30);
    Noise<5> second(40);
    Noise<4> streaks(50);
    Noise<2> wide(60);
    constexpr Fixed kHalf = kOne / 2;
    for (std::int32_t y = 0; y < kRows; ++y) {
        const auto row = static_cast<std::size_t>(y);
        for (std::int32_t d = 0; d < sky.columns; ++d) {
            const std::int64_t x = base + std::int64_t{away} * d;
            const Fixed wx = bend_x.at(whole(x) / 60, whole(y) / 60) - kHalf;
            const Fixed wy = bend_y.at(whole(x) / 60, whole(y) / 60) - kHalf;
            // Long soft streaks in the painting's direction, bent by noise.
            const Fixed along = x * part(85, 100) - y * part(53, 100);
            const Fixed across = x * part(53, 100) + y * part(85, 100);
            const Fixed bent_x = mul(wx, part(9, 10));
            const Fixed bent_y = mul(wy, part(11, 10));
            const Fixed big = wide.at(whole(x) / 260, whole(y) / 230) - kHalf;
            const Fixed fine = part(55, 100) + mul(part(9, 10), streaks.at(along / 40, across / 13));
            const Fixed n1 = first.at(along / 210 + bent_x, across / 62 + bent_y) + mul(big, part(35, 100));
            const Fixed n2 = second.at(along / 170 + bent_x, across / 48 + bent_y) - mul(big, part(30, 100));
            const Fixed b = mul(step(kHalf, part(8, 10), n2), fine);
            const Fixed a = mul(mul(step(kHalf, part(8, 10), n1), fine), kOne - mul(part(75, 100), std::min(kOne, b)));
            const Fixed come = step(whole(4), whole(70), whole(d));
            // The colours at the edge go on along the streaks.
            const Fixed from = whole(y) + away * d * kRise + mul(wy * std::min(d, 40), part(9, 10));
            const auto k = static_cast<std::size_t>(std::clamp<Fixed>(from >> 16, 0, kRows - 1));
            const Fixed keep = kOne - step(0, whole(95) + 60 * wx, whole(d));
            const Fixed mix = step(whole(10), whole(60), whole(d));  // details get lost first
            const Fixed left = std::max<Fixed>(0, kOne - whole(d) / 55);
            const Fixed flame = mul(left, root(left));
            Colour c{};
            for (std::size_t i = 0; i < 3; ++i) {
                const Fixed own = mul(mul(a, violet.at(i)) + mul(b, red.at(i)), part(115, 100));
                const Fixed edge_colour = mul(edge.soft.at(k).at(i), mix) + mul(edge.fine.at(k).at(i), kOne - mix);
                c.at(i) = mul(own, come) + mul(edge_colour, keep) + mul(edge.flame.at(row).at(i), flame);
            }
            const Fixed light = std::ranges::max(c);
            // The squares of a column begin in another row than those beside them, so no grid is seen.
            const std::int32_t cell_x = d / kSquare;
            const std::int32_t down = y + static_cast<std::int32_t>(chance(cell_x, 0, 73) % kSquare);
            const std::int32_t cell_y = down / kSquare;
            // Black space has a grain that the nebula covers, the more the lighter it is.
            constexpr Fixed kFaint = 4, kCovered = 10;
            const bool cloud =
                edge.cloud.size() > 20 && whole(kFaint) + kCovered * chance_part(cell_x, cell_y, 72) < light;
            const std::vector<Piece>& stars = cloud ? edge.cloud : edge.dark;
            if (!stars.empty()) {
                // They lie in the order of their rows. Black space takes one from about the same height, for its grain
                // differs there; the nebula any, or the few of a height would be seen as a pattern.
                const auto n = static_cast<std::int64_t>(stars.size());
                const std::int64_t spread = n / 8 + 1;
                const std::int64_t lot = chance(cell_x, cell_y, 71);
                const std::int64_t near = n * std::int64_t{cell_y * kSquare} / kRows - spread + lot % (2 * spread + 1);
                const Piece& piece =
                    stars[static_cast<std::size_t>(cloud ? lot % n : std::clamp<std::int64_t>(near, 0, n - 1))];
                const Grain& grain = piece.at(static_cast<std::size_t>(down % kSquare * kSquare + d % kSquare));
                for (std::size_t i = 0; i < 3; ++i) {
                    c.at(i) += c.at(i) * grain.lighter / 100 + whole(grain.add.at(i));
                }
            }
            sky.set(d, y, c);
        }
    }
}

// Single brighter stars beside the small ones of the grain, few and not much brighter than the painting's: every cell
// of 17 pixels may hold one, anywhere in it, so no grid is seen.
void paint_stars(Sky& sky, Side side) {
    constexpr std::int32_t kCell = 17;
    constexpr std::array<Colour, 4> kTints{{{part(100, 100), part(97, 100), part(84, 100)},
                                            {part(86, 100), part(92, 100), part(100, 100)},
                                            {part(100, 100), part(90, 100), part(78, 100)},
                                            {part(95, 100), part(95, 100), part(95, 100)}}};
    const std::uint32_t use = side == Side::left ? 80 : 81;
    for (std::int32_t cy = -1; cy <= kRows / kCell; ++cy) {
        for (std::int32_t cx = -1; cx <= sky.columns / kCell; ++cx) {
            const std::uint32_t h = chance(cx + 50, cy, use);
            const bool bright = (h >> 11U) % 23 == 0;
            if (h % 100 >= (bright ? 44U : 12U)) {
                continue;
            }
            const Fixed sx = whole(cx * kCell) + part((h >> 7U) % 1700, 100);
            const Fixed sy = whole(cy * kCell) + part(chance(cx, cy, use + 2) % 1700, 100);
            const Fixed t = part((h >> 18U) % 1000, 1000);
            const Fixed light = bright ? whole(120) + 50 * t : whole(45) + 95 * mul(t, mul(t, t));
            const Fixed spread = bright ? part(10368, 10000) : part(3528, 10000);  // twice the square of its size
            const auto column = static_cast<std::int32_t>(sx >> 16);
            const auto line = static_cast<std::int32_t>(sy >> 16);
            for (std::int32_t y = std::max(line - 3, 0); y < std::min(line + 4, kRows); ++y) {
                for (std::int32_t x = std::max(column - 3, 0); x < std::min(column + 4, sky.columns); ++x) {
                    const Fixed dx = whole(x) - sx;
                    const Fixed dy = whole(y) - sy;
                    const Fixed far = mul(dx, dx) + mul(dy, dy);
                    Fixed v = mul(light, falling(far * kOne / spread));
                    if (bright) {  // a faint halo
                        v += mul(mul(light, part(9, 100)), falling(far / 5));
                    }
                    for (std::size_t i = 0; i < 3; ++i) {
                        sky.at(x, y).at(i) += static_cast<std::int32_t>(mul(v, kTints.at((h >> 5U) % 4).at(i)));
                    }
                }
            }
        }
    }
}

// ---- planet and moon --------------------------------------------------------------------------------------------

// A ball in the sky at the left; x counts from the painting to the left.
struct Ball {
    Fixed x = 0;
    Fixed y = 0;
    Fixed radius = 0;  // 0 = none
};

// Planet and moon for `half` new columns at each side.
std::array<Ball, 2> balls(std::int32_t half) noexcept {
    if (half < 48) {
        return {};
    }
    const Fixed r = std::min(whole(74), half * part(36, 100));
    const Fixed x = whole(12) + half * part(47, 100);
    return {{{x, whole(118) + mul(r, part(3, 10)), r},
             {x + mul(r, part(75, 100)), whole(118) + mul(r, part(21, 10)), mul(r, part(2, 10))}}};
}

// Paints a ball: noise as its surface, light from one side; the planet has bands and a thin rim of air.
void paint_ball(Sky& sky, const Ball& ball, const Colour& ground, std::uint32_t use, bool planet) {
    Noise<6> surface(use);
    const auto reach = static_cast<std::int32_t>(ball.radius >> 16) + 2;
    const auto middle_x = static_cast<std::int32_t>(ball.x >> 16);
    const auto middle_y = static_cast<std::int32_t>(ball.y >> 16);
    constexpr Colour kAir{part(6, 10), part(75, 100), kOne};
    for (std::int32_t y = std::max(middle_y - reach, 0); y <= std::min(middle_y + reach, kRows - 1); ++y) {
        for (std::int32_t x = std::max(middle_x - reach, 0); x <= std::min(middle_x + reach, sky.columns - 1); ++x) {
            const Fixed u = (whole(x) + kOne / 2 - ball.x) * kOne / ball.radius;
            const Fixed v = (whole(y) + kOne / 2 - ball.y) * kOne / ball.radius;
            const Fixed q = mul(u, u) + mul(v, v);
            const Fixed cover = std::clamp<Fixed>(ball.radius - mul(root(q), ball.radius) + kOne / 2, 0, kOne);
            if (cover == 0) {
                continue;
            }
            const Fixed z = root(kOne - q);
            const Fixed light =
                std::max<Fixed>(0, mul(z, part(64, 100)) - mul(u, part(62, 100)) - mul(v, part(45, 100)));
            const Fixed t = surface.at(mul(u, part(13, 10)) + whole(5) + z,
                                       mul(v, planet ? part(45, 10) : part(19, 10)) + whole(9) + u / 2);
            const Fixed shade = part(45, 100) + mul(part(11, 10), step(part(3, 10), part(72, 100), t));
            const Fixed lit = mul(mul(root(light), root(root(light))), part(125, 100));
            const Fixed edge = kOne - z;
            const Fixed rim = planet ? 60 * mul(mul(mul(edge, edge), edge), light) : 0;
            const Fixed grain = whole(static_cast<std::int64_t>(chance(x, y, 75) % 7) - 3);
            Colour c{};
            for (std::size_t i = 0; i < 3; ++i) {
                const Fixed own = mul(mul(ground.at(i), shade), lit) + mul(rim, kAir.at(i)) + grain;
                c.at(i) = mul(sky.at(x, y).at(i), kOne - cover) + mul(std::max<Fixed>(own, 0), cover);
            }
            sky.set(x, y, c);
        }
    }
}

// ---- back to the 256 colours -------------------------------------------------------------------------------------

// The nearest of the colours the painting uses.
class NearestColour {
public:
    NearestColour(const render::Framebuffer8& painting, const formats::Palette& palette) : palette_(&palette) {
        std::array<bool, formats::Palette::kColors> used{};
        for (const std::uint8_t index : painting.pixels()) {
            used.at(index) = true;
        }
        for (std::size_t i = 0; i < used.size(); ++i) {
            if (used.at(i)) {
                indices_.push_back(static_cast<std::uint8_t>(i));
            }
        }
    }
    std::uint8_t of(const std::array<std::int32_t, 3>& colour) {
        std::array<std::int32_t, 3> c{};
        for (std::size_t i = 0; i < 3; ++i) {
            c.at(i) = std::clamp(colour.at(i) >> 16, 0, 255);
        }
        const std::int32_t key = c[0] * 65536 + c[1] * 256 + c[2];
        const auto [found, fresh] = known_.try_emplace(key, std::uint8_t{0});
        if (fresh) {
            std::int32_t best = INT32_MAX;
            for (const std::uint8_t index : indices_) {
                const formats::Rgb p = palette_->colors[index];
                const std::int32_t r = p.r - c[0];
                const std::int32_t g = p.g - c[1];
                const std::int32_t b = p.b - c[2];
                if (const std::int32_t far = 3 * r * r + 4 * g * g + 2 * b * b; far < best) {
                    best = far;
                    found->second = index;
                }
            }
        }
        return found->second;
    }

private:
    const formats::Palette* palette_;
    std::vector<std::uint8_t> indices_{};
    std::unordered_map<std::int32_t, std::uint8_t> known_{};
};

// Both sides for the widest canvas.
struct Space {
    Sky left{};                      // still in colours: planet and moon come into it
    render::Framebuffer8 left_done;  // the same in the palette, column 0 beside the painting
    render::Framebuffer8 right_done;
};

render::Framebuffer8 to_indices(Sky& sky, NearestColour& nearest) {
    render::Framebuffer8 out({sky.columns, kRows}, 0);
    for (std::int32_t y = 0; y < kRows; ++y) {
        for (std::int32_t x = 0; x < sky.columns; ++x) {
            out.put({x, y}, nearest.of(sky.at(x, y)));
        }
    }
    return out;
}

Space make_space(const render::Framebuffer8& picture, const formats::Palette& palette) {
    const auto begun = std::chrono::steady_clock::now();
    const Painting painting(picture, palette);
    const auto nebula = nebula_colours(painting);
    NearestColour nearest(picture, palette);
    const auto side = [&](Side which, std::int32_t columns) {
        Sky sky{columns, {}};
        sky.pixels.resize(static_cast<std::size_t>(columns) * static_cast<std::size_t>(kRows));
        paint_nebula(sky, measure_edge(painting, which), nebula, which);
        paint_stars(sky, which);
        return sky;
    };
    Space out;
    out.left = side(Side::left, kMostExtra / 2 + kLeft);
    Sky right = side(Side::right, kMostExtra / 2 + kScreenSize.w - kRight);
    out.left_done = to_indices(out.left, nearest);
    out.right_done = to_indices(right, nearest);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun);
    OPENMOO2_LOG_DEBUG("ui", "main menu: space computed in {} ms", took.count());
    return out;
}

// FNV-1a over the picture and its colours.
std::uint64_t picture_hash(const render::Framebuffer8& painting, const formats::Palette& palette) {
    std::uint64_t h = 14695981039346656037ULL;
    const auto mix = [&h](std::uint8_t v) { h = (h ^ v) * 1099511628211ULL; };
    std::ranges::for_each(painting.pixels(), mix);
    for (const formats::Rgb& c : palette.colors) {
        mix(c.r);
        mix(c.g);
        mix(c.b);
    }
    return h;
}

// The space of a painting, computed on another thread and kept for the whole run.
std::shared_future<Space> space_of(const render::Framebuffer8& painting, const formats::Palette& palette) {
    static std::mutex guard;
    static std::uint64_t kept = 0;
    static std::shared_future<Space> space;
    const std::uint64_t hash = picture_hash(painting, palette);
    const std::scoped_lock lock(guard);
    if (!space.valid() || kept != hash) {
        kept = hash;
        space = covered_async([painting, palette] { return make_space(painting, palette); }).share();
    }
    return space;
}

// ---- the parts of the painting ------------------------------------------------------------------------------------

// The row whose pixels stand for a row that brackets or the device hide.
std::int32_t shown_row(std::int32_t x, std::int32_t y) noexcept {
    const bool bracket = x < 90 || x >= 550;
    if (y < 43 && bracket) {
        return 85 - y;
    }
    if (y >= 438 && bracket) {
        return 875 - y;
    }
    if (y >= 432 && x >= 160 && x < 480) {
        return 863 - y;
    }
    return y >= kBottom - 2 ? 2 * kBottom - 5 - y : y;
}

// The station's long arm ended at the old frame: from there on it repeats its own columns, up and down again, to the
// new frame. The monitor hides its end; it is seen while the monitor still moves in.
void put_arm(render::Framebuffer8& out, const render::Framebuffer8& painting, std::int32_t half) {
    constexpr std::int32_t kLast = 579, kPiece = 18;
    for (std::int32_t x = kRight; half + x < out.width() - (kScreenSize.w - kRight); ++x) {
        const std::int32_t k = (x - kRight) % (2 * kPiece);
        const std::int32_t from = kLast - (k < kPiece ? k : 2 * kPiece - 1 - k);
        const std::int32_t top = 292 + (x - 560) * 50 / 1000;
        const std::int32_t bottom = (312'500 + (x - 560) * 65) / 1000 + 1;
        for (std::int32_t y = top; y <= bottom; ++y) {
            out.put({half + x, y}, painting.at({from, (y * 1000 - 57 * (x - from) + 500) / 1000}));
        }
    }
}

// The frame round the whole canvas: rails in their own pattern, sides, corner brackets, the device at the bottom.
void put_frame(render::Framebuffer8& out, const render::Framebuffer8& painting, const formats::Palette& palette) {
    const std::int32_t width = out.width();
    const std::int32_t extra = width - kScreenSize.w;
    const std::int32_t half = extra / 2;
    const std::array<PictureBand, 2> rails{{{0,
                                             kTop,
                                             {{.at = 130, .count = half, .from = 99, .length = 31},
                                              {.at = 509, .count = extra - half, .from = 509, .length = 29}}},
                                            {kBottom,
                                             kRows,
                                             {{.at = 135, .count = half, .from = 118, .length = 17},
                                              {.at = 490, .count = extra - half, .from = 490, .length = 16}}}}};
    const render::Framebuffer8 frame = make_wide_picture(painting, rails, width);
    constexpr std::int32_t kSideEnd = kRight + 4;
    constexpr std::int32_t kBracketLeft = 38, kBracketRight = 86, kOtherBracket = 554;
    const auto metal = [&](std::int32_t x, std::int32_t y) {  // grey, not the space between the bars
        const formats::Rgb c = palette.colors[painting.at({x, y})];
        const auto [low, high] = std::minmax({c.r, c.g, c.b});
        return low >= 18 && high - low <= 17;
    };
    for (std::int32_t y = 0; y < kRows; ++y) {
        if (y < kTop || y >= kBottom) {
            for (std::int32_t x = 0; x < width; ++x) {
                out.put({x, y}, frame.at({x, y}));
            }
            continue;
        }
        const std::int32_t side = y < 88 || y >= 392 ? 40 : 38;
        for (std::int32_t x = 0; x < side; ++x) {
            out.put({x, y}, painting.at({x, y}));
        }
        for (std::int32_t x = y < 74 || y >= 406 ? kRight + 1 : kSideEnd; x < kScreenSize.w;
             ++x) {  // with the brackets
            out.put({extra + x, y}, painting.at({x, y}));
        }
        if (y < 42 || y >= 438) {
            for (std::int32_t x = kBracketLeft; x < kSideEnd; x = x + 1 == kBracketRight ? kOtherBracket : x + 1) {
                if (metal(x, y)) {
                    out.put({x < kBracketRight ? x : extra + x, y}, painting.at({x, y}));
                }
            }
        }
        for (std::int32_t x = 182; y >= 432 && x < 460; ++x) {
            out.put({half + x, y}, painting.at({x, y}));
        }
    }
}

}  // namespace

bool is_known_menu_painting(const render::Framebuffer8& painting, const formats::Palette& palette) {
    constexpr std::uint64_t kKnown = 0x096E7133EA81FC55ULL;
    if (painting.size() != kScreenSize) {
        return false;
    }
    const std::uint64_t h = picture_hash(painting, palette);
    if (h != kKnown) {
        OPENMOO2_LOG_DEBUG("ui", "main menu: another painting ({:016x}), the plain wide layout is used", h);
    }
    return h == kKnown;
}

void prepare_menu_space(const render::Framebuffer8& painting, const formats::Palette& palette) {
    static_cast<void>(space_of(painting, palette));
}

MenuWorlds menu_worlds(std::int32_t width) noexcept {
    const std::int32_t half = (width - kScreenSize.w) / 2;
    const std::array<Ball, 2> both = balls(half);
    const auto square = [half](const Ball& b) {
        const auto r = static_cast<std::int32_t>(b.radius >> 16) + 1;
        const std::int32_t x = half + kLeft - 1 - static_cast<std::int32_t>(b.x >> 16);
        return b.radius == 0 ? render::Rect{}
                             : render::Rect{x - r, static_cast<std::int32_t>(b.y >> 16) - r, 2 * r + 1, 2 * r + 1};
    };
    return {square(both[0]), square(both[1])};
}

render::Framebuffer8 make_middle_menu_painting(const render::Framebuffer8& painting, const formats::Palette& palette,
                                               std::int32_t width) {
    const std::int32_t half = (width - kScreenSize.w) / 2;
    if (half <= 0) {
        return painting;
    }
    const std::shared_future<Space> made = space_of(painting, palette);
    const Space& space = made.get();
    const auto begun = std::chrono::steady_clock::now();
    render::Framebuffer8 out({width, kRows}, 0);
    // Space at both sides; the left one with planet and moon.
    const std::int32_t left = std::min(half + kLeft, space.left_done.width());
    const std::int32_t right = std::min(half + kScreenSize.w - kRight, space.right_done.width());
    for (std::int32_t y = 0; y < kRows; ++y) {
        for (std::int32_t d = 0; d < left; ++d) {
            out.put({half + kLeft - 1 - d, y}, space.left_done.at({d, y}));
        }
        for (std::int32_t d = 0; d < right; ++d) {
            out.put({half + kRight + d, y}, space.right_done.at({d, y}));
        }
    }
    const std::array<Ball, 2> both = balls(half);
    if (both[0].radius != 0) {
        Sky sky = space.left;
        paint_ball(sky, both[0], {whole(96), whole(74), whole(60)}, 300, true);
        paint_ball(sky, both[1], {whole(84), whole(84), whole(88)}, 340, false);
        NearestColour nearest(painting, palette);
        const MenuWorlds places = menu_worlds(width);
        for (const render::Rect& r : {places.planet, places.moon}) {
            for (std::int32_t y = std::max(r.y, 0); y < std::min(r.y + r.h, kRows); ++y) {
                for (std::int32_t x = std::max(r.x, 0); x < r.x + r.w; ++x) {
                    const std::int32_t d = half + kLeft - 1 - x;
                    if (d >= 0 && d < sky.columns) {
                        out.put({x, y}, nearest.of(sky.at(d, y)));
                    }
                }
            }
        }
    }
    for (std::int32_t y = kTop; y < kBottom; ++y) {
        for (std::int32_t x = kLeft; x < kRight; ++x) {
            out.put({half + x, y}, painting.at({x, shown_row(x, y)}));
        }
    }
    put_arm(out, painting, half);
    put_frame(out, painting, palette);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun);
    OPENMOO2_LOG_DEBUG("ui", "main menu: {} columns put together in {} ms", width, took.count());
    return out;
}

std::vector<bool> menu_monitor_pixels(const render::Framebuffer8& painting, const render::Framebuffer8& picture) {
    const auto number = [](render::Point p) {
        return static_cast<std::size_t>(p.y) * static_cast<std::size_t>(kScreenSize.w) + static_cast<std::size_t>(p.x);
    };
    if (painting.size() != kScreenSize || picture.size() != kScreenSize) {
        return {};
    }
    const auto same = painting.pixels();
    const auto shown = picture.pixels();
    // Equal pixels that can be reached from the other three edges are background, the rest belongs to the monitor.
    std::vector<bool> monitor(same.size(), true);
    std::vector<render::Point> open;
    const auto visit = [&](render::Point p) {
        if (p.x >= 0 && p.y >= 0 && p.x < kScreenSize.w && p.y < kScreenSize.h && monitor[number(p)] &&
            same[number(p)] == shown[number(p)]) {
            monitor[number(p)] = false;
            open.push_back(p);
        }
    };
    for (std::int32_t x = 0; x < kScreenSize.w; ++x) {
        visit({x, 0});
        visit({x, kRows - 1});
    }
    for (std::int32_t y = 0; y < kRows; ++y) {
        visit({0, y});
    }
    while (!open.empty()) {
        const render::Point p = open.back();
        open.pop_back();
        visit({p.x - 1, p.y});
        visit({p.x + 1, p.y});
        visit({p.x, p.y - 1});
        visit({p.x, p.y + 1});
    }
    return monitor;
}

void put_menu_monitor(render::Framebuffer8& wide, const render::Framebuffer8& painting,
                      const render::Framebuffer8& picture) {
    constexpr std::int32_t kMonitorEnd = 400;  // below there is only its shadow on the device, which stands elsewhere
    const std::int32_t extra = wide.width() - kScreenSize.w;
    const std::vector<bool> monitor = menu_monitor_pixels(painting, picture);
    if (monitor.empty()) {
        return;
    }
    std::size_t n = 0;
    for (std::int32_t y = 0; y < kMonitorEnd; ++y) {
        for (std::int32_t x = 0; x < kScreenSize.w; ++x, ++n) {
            if (monitor[n]) {
                wide.put({extra + x, y}, picture.at({x, y}));
            }
        }
    }
}

}  // namespace openmoo2::ui
