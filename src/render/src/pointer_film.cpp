// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/render/pointer_film.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace openmoo2::render {

PointerPicture pointer_picture(const PointerFilm* once, const PointerFilm& then,
                               std::chrono::milliseconds since) noexcept {
    since = std::max(since, std::chrono::milliseconds{0});
    const auto at = [&since](const PointerFilm& film) {
        return static_cast<std::size_t>(since / std::max(film.each, std::chrono::milliseconds{1}));
    };
    if (once != nullptr && !once->pictures.empty()) {
        if (since < once->length()) {
            return {once, at(*once)};
        }
        since -= once->length();
    }
    return {&then, then.pictures.empty() ? 0 : at(then) % then.pictures.size()};
}

std::int32_t pointer_side(std::int32_t dots, std::int32_t rows, std::int32_t rows_shown, int percent) noexcept {
    constexpr double kNear = 0.125;
    constexpr double kLittle = 1e-9;  // of two whole numbers as near the smaller one counts
    // The size at 100 percent, and the others from it: so two of them are never drawn towards the same whole number.
    const double exact = static_cast<double>(std::max(rows_shown, 1)) / std::max(rows, 1);
    const double whole = std::max(std::ceil(exact - 0.5 - kLittle), 1.0);
    const double usual = std::abs(whole - exact) <= exact * kNear + kLittle ? whole : exact;
    const double side = usual * percent / 100 * std::max(dots, 1);
    // Too large: the most whole dots that fit. That is the end for every size, or one just below the limit would be
    // larger than the next one above it (#2728).
    const std::int32_t most = std::max(kMostPointerSide / std::max(dots, 1), 1) * std::max(dots, 1);
    return std::clamp(static_cast<std::int32_t>(std::lround(std::min(side, static_cast<double>(most)))),
                      std::min(kFewestPointerSide, most), most);
}

Rgba32Image pointer_in_size(const Rgba32Image& picture, std::int32_t side) {
    const std::int32_t from = picture.size.w;
    Rgba32Image out;
    if (from <= 0 || picture.size.h != from || side <= 0) {
        return out;
    }
    out.size = {side, side};
    out.bytes.assign(static_cast<std::size_t>(side) * out.pitch(), 0);
    const auto dot = [&](std::int32_t x, std::int32_t y) {
        return picture.bytes.data() + static_cast<std::size_t>(y) * picture.pitch() + static_cast<std::size_t>(x) * 4;
    };
    if (side % from == 0) {
        const std::int32_t block = side / from;
        for (std::int32_t y = 0; y < side; ++y) {
            std::uint8_t* to = out.bytes.data() + static_cast<std::size_t>(y) * out.pitch();
            for (std::int32_t x = 0; x < side; ++x, to += 4) {
                std::copy_n(dot(x / block, y / block), 4, to);
            }
        }
        return out;
    }
    // Lengths in parts of a dot: a dot is `side` long, a pixel `from`.
    const auto shared = [&](std::int32_t pixel, std::int32_t at) {
        return static_cast<std::uint64_t>(
            std::max(0, std::min((pixel + 1) * from, (at + 1) * side) - std::max(pixel * from, at * side)));
    };
    const std::uint64_t area = static_cast<std::uint64_t>(from) * static_cast<std::uint64_t>(from);
    for (std::int32_t y = 0; y < side; ++y) {
        std::uint8_t* to = out.bytes.data() + static_cast<std::size_t>(y) * out.pitch();
        for (std::int32_t x = 0; x < side; ++x, to += 4) {
            std::array<std::uint64_t, 4> sum{};
            for (std::int32_t v = y * from / side; v < from && v * side < (y + 1) * from; ++v) {
                for (std::int32_t u = x * from / side; u < from && u * side < (x + 1) * from; ++u) {
                    const std::uint8_t* p = dot(u, v);
                    const std::uint64_t weight = shared(x, u) * shared(y, v) * p[3];
                    for (std::size_t k = 0; k < 3; ++k) {
                        sum[k] += weight * p[k];
                    }
                    sum[3] += weight;
                }
            }
            if (sum[3] == 0) {
                continue;
            }
            for (std::size_t k = 0; k < 3; ++k) {
                to[k] = static_cast<std::uint8_t>((sum[k] + sum[3] / 2) / sum[3]);
            }
            to[3] = static_cast<std::uint8_t>((sum[3] + area / 2) / area);
        }
    }
    return out;
}

Point pointer_hot_in_size(Point hot, std::int32_t from, std::int32_t side) noexcept {
    const auto in_size = [&](std::int32_t dot) {
        return std::clamp((2 * dot + 1) * side / (2 * std::max(from, 1)), 0, std::max(side - 1, 0));
    };
    // A corner that clicks is the corner at every size.
    return {hot.x == 0 ? 0 : in_size(hot.x), hot.y == 0 ? 0 : in_size(hot.y)};
}

void lay_pointer_over(Rgba32Image& to, const Rgba32Image& pointer, Point at) noexcept {
    for (std::int32_t y = std::max(0, -at.y); y < pointer.size.h && at.y + y < to.size.h; ++y) {
        for (std::int32_t x = std::max(0, -at.x); x < pointer.size.w && at.x + x < to.size.w; ++x) {
            const std::uint8_t* from =
                pointer.bytes.data() + static_cast<std::size_t>(y) * pointer.pitch() + static_cast<std::size_t>(x) * 4;
            std::uint8_t* under = to.bytes.data() + static_cast<std::size_t>(at.y + y) * to.pitch() +
                                  static_cast<std::size_t>(at.x + x) * 4;
            for (std::size_t k = 0; k < 3; ++k) {
                under[k] = static_cast<std::uint8_t>((from[k] * from[3] + under[k] * (255 - from[3]) + 127) / 255);
            }
        }
    }
}

}  // namespace openmoo2::render
