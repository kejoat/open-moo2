// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where a film stands in the window, and its smooth enlargement.
#include "openmoo2/render/film.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace openmoo2::render {
namespace {

constexpr std::size_t kTaps = 4;
constexpr std::size_t kChannels = 4;
constexpr std::int32_t kOne = 1 << 12;  // the sum of the weights of one pixel
constexpr std::int32_t kRowShift = 6;   // the rows between the two passes keep 6 bits below a whole step

using Weights = std::array<std::int32_t, kTaps>;

// The curve of Mitchell and Netravali with B = C = 1/3 at a distance of 0 to 2 pixels.
double curve(double x) {
    x = std::abs(x);
    if (x < 1.0) {
        return ((7.0 * x * x * x) - (12.0 * x * x) + (16.0 / 3.0)) / 6.0;
    }
    return x < 2.0 ? ((-7.0 / 3.0 * x * x * x) + (12.0 * x * x) - (20.0 * x) + (32.0 / 3.0)) / 6.0 : 0.0;
}

// The four source pixels of one new pixel: the first one and the weights, which add up to kOne.
struct Reach {
    std::int32_t first = 0;
    Weights weights{};
};

// The reach of new pixel `at` when every pixel becomes `factor` ones.
Reach reach_of(std::int32_t at, std::int32_t factor) {
    const double centre = ((at + 0.5) / factor) - 0.5;
    const double left = std::floor(centre);
    Reach r{.first = static_cast<std::int32_t>(left) - 1};
    std::int32_t sum = 0;
    for (std::size_t i = 0; i < kTaps; ++i) {
        r.weights[i] = static_cast<std::int32_t>(
            std::lround(curve(centre - (left - 1.0 + static_cast<double>(i))) * static_cast<double>(kOne)));
        sum += r.weights[i];
    }
    r.weights[centre - left < 0.5 ? 1 : 2] += kOne - sum;  // what rounding lost goes to the nearest pixel
    return r;
}

// One row of the source, made as many times as wide as there are reaches; `padded` holds it with two more pixels at
// each end.
void widen_row(const std::vector<std::int32_t>& padded, std::int32_t width, const std::vector<Reach>& reaches,
               std::int32_t* out) {
    for (std::int32_t x = 0; x < width; ++x) {
        for (const Reach& r : reaches) {
            const std::int32_t* from = padded.data() + (static_cast<std::size_t>(x + r.first + 2) * kChannels);
            for (std::size_t c = 0; c < kChannels; ++c) {
                out[c] = ((from[c] * r.weights[0]) + (from[c + kChannels] * r.weights[1]) +
                          (from[c + (2 * kChannels)] * r.weights[2]) + (from[c + (3 * kChannels)] * r.weights[3]) +
                          (1 << (kRowShift - 1))) >>
                         kRowShift;
            }
            out += kChannels;
        }
    }
}

}  // namespace

Rect film_place(Size film, Size window) noexcept {
    if (film.w <= 0 || film.h <= 0 || window.w <= 0 || window.h <= 0) {
        return {};
    }
    const auto part = [](std::int64_t side, std::int64_t by, std::int64_t of) {  // rounded to the nearest pixel
        return static_cast<std::int32_t>(std::max<std::int64_t>(((side * by) + (of / 2)) / of, 1));
    };
    Size size = window;
    if (std::int64_t{window.w} * film.h <= std::int64_t{window.h} * film.w) {
        size.h = std::min(part(window.w, film.h, film.w), window.h);
    } else {
        size.w = std::min(part(window.h, film.w, film.h), window.w);
    }
    return {(window.w - size.w) / 2, (window.h - size.h) / 2, size.w, size.h};
}

std::int32_t film_factor(Size film, Rect place) noexcept {
    return film.w <= 0 ? 1 : std::clamp((place.w + film.w - 1) / film.w, 1, kFilmFactorMax);
}

void enlarge_smooth(const Rgba32Image& src, std::int32_t factor, Rgba32Image& dst) {
    factor = std::clamp(factor, 1, kFilmFactorMax);
    if (factor == 1 || src.size.w <= 0 || src.size.h <= 0) {
        dst = src;
        return;
    }
    const std::int32_t w = src.size.w;
    const std::int32_t h = src.size.h;
    std::vector<Reach> reaches;
    for (std::int32_t phase = 0; phase < factor; ++phase) {
        reaches.push_back(reach_of(phase, factor));
    }
    dst.size = {w * factor, h * factor};
    const std::size_t row_values = dst.pitch();
    dst.bytes.resize(row_values * static_cast<std::size_t>(dst.size.h));

    // Every source row, widened; then every new row from four of them. At the edges the last pixel goes on.
    std::vector<std::int32_t> wide(row_values * static_cast<std::size_t>(h));
    std::vector<std::int32_t> padded(static_cast<std::size_t>(w + 4) * kChannels);
    for (std::int32_t y = 0; y < h; ++y) {
        const std::uint8_t* row = src.bytes.data() + (static_cast<std::size_t>(y) * src.pitch());
        for (std::int32_t x = -2; x < w + 2; ++x) {
            const std::uint8_t* from = row + (static_cast<std::size_t>(std::clamp(x, 0, w - 1)) * kChannels);
            std::copy_n(from, kChannels, padded.data() + (static_cast<std::size_t>(x + 2) * kChannels));
        }
        widen_row(padded, w, reaches, wide.data() + (static_cast<std::size_t>(y) * row_values));
    }
    constexpr std::int32_t kShift = 12 + 12 - kRowShift;
    for (std::int32_t y = 0; y < dst.size.h; ++y) {
        const Reach& r = reaches[static_cast<std::size_t>(y % factor)];
        std::array<const std::int32_t*, kTaps> rows{};
        for (std::size_t i = 0; i < kTaps; ++i) {
            const std::int32_t from = std::clamp((y / factor) + r.first + static_cast<std::int32_t>(i), 0, h - 1);
            rows[i] = wide.data() + (static_cast<std::size_t>(from) * row_values);
        }
        std::uint8_t* out = dst.bytes.data() + (static_cast<std::size_t>(y) * row_values);
        for (std::size_t v = 0; v < row_values; ++v) {
            const std::int32_t sum = (rows[0][v] * r.weights[0]) + (rows[1][v] * r.weights[1]) +
                                     (rows[2][v] * r.weights[2]) + (rows[3][v] * r.weights[3]);
            out[v] = static_cast<std::uint8_t>(std::clamp((sum + (1 << (kShift - 1))) >> kShift, 0, 255));
        }
    }
}

}  // namespace openmoo2::render
