// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Where a film stands in the window, and its smooth enlargement.
#include "openmoo2/render/film.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define OPENMOO2_FILM_SSE2
#endif

namespace openmoo2::render {
namespace {

constexpr std::size_t kTaps = 4;
constexpr std::size_t kChannels = 4;
constexpr std::int32_t kOne = 1 << 12;  // the sum of the weights of one pixel
constexpr std::int32_t kRowShift = 6;   // the rows between the two passes keep 6 bits below a whole step

using Weights = std::array<std::int16_t, kTaps>;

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
        r.weights[i] = static_cast<std::int16_t>(
            std::lround(curve(centre - (left - 1.0 + static_cast<double>(i))) * static_cast<double>(kOne)));
        sum += r.weights[i];
    }
    std::int16_t& nearest = r.weights[centre - left < 0.5 ? 1 : 2];
    nearest = static_cast<std::int16_t>(nearest + kOne - sum);  // what rounding lost goes to the nearest pixel
    return r;
}

// Sums of values and weights, moved down by kShift bits and rounded. The compilers do not find the processor's own way
// for this by themselves: written out where there is one (every 64-bit PC), a plain loop with the same results
// elsewhere.
#if defined(OPENMOO2_FILM_SSE2)
template <int kShift>
inline __m128i four_sums(__m128i ab, __m128i cd, __m128i weights_ab, __m128i weights_cd) {
    const __m128i sum = _mm_add_epi32(_mm_madd_epi16(ab, weights_ab), _mm_madd_epi16(cd, weights_cd));
    return _mm_srai_epi32(_mm_add_epi32(sum, _mm_set1_epi32(1 << (kShift - 1))), kShift);
}
inline __m128i weight_pair(std::int16_t first, std::int16_t second) {
    return _mm_set_epi16(second, first, second, first, second, first, second, first);
}
inline __m128i load(const void* from) {
    return _mm_loadu_si128(static_cast<const __m128i*>(from));
}
#endif

// One new pixel of a wide row from the four source pixels at `from`.
inline void blend_pixel(const std::int16_t* from, const Weights& w, std::int16_t* out) {
#if defined(OPENMOO2_FILM_SSE2)
    const __m128i ab = load(from);  // two pixels each
    const __m128i cd = load(from + (2 * kChannels));
    const __m128i sums = four_sums<kRowShift>(_mm_unpacklo_epi16(ab, _mm_srli_si128(ab, 8)),
                                              _mm_unpacklo_epi16(cd, _mm_srli_si128(cd, 8)), weight_pair(w[0], w[1]),
                                              weight_pair(w[2], w[3]));
    _mm_storel_epi64(reinterpret_cast<__m128i*>(out),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                     _mm_packs_epi32(sums, sums));
#else
    for (std::size_t c = 0; c < kChannels; ++c) {
        out[c] = static_cast<std::int16_t>(((from[c] * w[0]) + (from[c + kChannels] * w[1]) +
                                            (from[c + (2 * kChannels)] * w[2]) + (from[c + (3 * kChannels)] * w[3]) +
                                            (1 << (kRowShift - 1))) >>
                                           kRowShift);
    }
#endif
}

// One new row from four wide ones.
void blend_rows(const std::array<const std::int16_t*, kTaps>& rows, const Weights& w, std::uint8_t* out,
                std::size_t values) {
    constexpr int kShift = 12 + 12 - kRowShift;
    std::size_t v = 0;
#if defined(OPENMOO2_FILM_SSE2)
    const __m128i weights_ab = weight_pair(w[0], w[1]);
    const __m128i weights_cd = weight_pair(w[2], w[3]);
    for (; v + 8 <= values; v += 8) {
        const __m128i a = load(rows[0] + v);
        const __m128i b = load(rows[1] + v);
        const __m128i c = load(rows[2] + v);
        const __m128i d = load(rows[3] + v);
        const __m128i low =
            four_sums<kShift>(_mm_unpacklo_epi16(a, b), _mm_unpacklo_epi16(c, d), weights_ab, weights_cd);
        const __m128i high =
            four_sums<kShift>(_mm_unpackhi_epi16(a, b), _mm_unpackhi_epi16(c, d), weights_ab, weights_cd);
        const __m128i words = _mm_packs_epi32(low, high);
        _mm_storel_epi64(reinterpret_cast<__m128i*>(out + v),  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
                         _mm_packus_epi16(words, words));
    }
#endif
    for (; v < values; ++v) {
        const std::int32_t sum = (rows[0][v] * w[0]) + (rows[1][v] * w[1]) + (rows[2][v] * w[2]) + (rows[3][v] * w[3]);
        out[v] = static_cast<std::uint8_t>(std::clamp((sum + (1 << (kShift - 1))) >> kShift, 0, 255));
    }
}

// The rows of the source made wider, of which only the four in use are kept.
class WideRows {
public:
    WideRows(const Rgba32Image& src, const std::vector<Reach>& reaches)
        : src_(src), reaches_(reaches), padded_((static_cast<std::size_t>(src.size.w) + 4) * kChannels) {
        for (auto& row : rows_) {
            row.resize(static_cast<std::size_t>(src.size.w) * reaches.size() * kChannels);
        }
    }
    // Row y of the source; at the edges the last row goes on.
    const std::int16_t* row(std::int32_t y) {
        y = std::clamp(y, 0, src_.size.h - 1);
        const auto slot = static_cast<std::size_t>(y) % kTaps;
        if (held_[slot] != y) {
            held_[slot] = y;
            widen(y, rows_[slot].data());
        }
        return rows_[slot].data();
    }

private:
    void widen(std::int32_t y, std::int16_t* out) {
        const std::int32_t w = src_.size.w;
        const std::uint8_t* row = src_.bytes.data() + (static_cast<std::size_t>(y) * src_.pitch());
        for (std::int32_t x = -2; x < w + 2; ++x) {
            const std::uint8_t* from = row + (static_cast<std::size_t>(std::clamp(x, 0, w - 1)) * kChannels);
            std::copy_n(from, kChannels, padded_.data() + (static_cast<std::size_t>(x + 2) * kChannels));
        }
        for (std::int32_t x = 0; x < w; ++x) {
            for (const Reach& r : reaches_) {
                const std::int16_t* from = padded_.data() + (static_cast<std::size_t>(x + r.first + 2) * kChannels);
                blend_pixel(from, r.weights, out);
                out += kChannels;
            }
        }
    }

    const Rgba32Image& src_;
    const std::vector<Reach>& reaches_;
    std::vector<std::int16_t> padded_;  // one row with two more pixels at each end
    std::array<std::vector<std::int16_t>, kTaps> rows_;
    std::array<std::int32_t, kTaps> held_{-1, -1, -1, -1};
};

// Every row of the enlarged picture.
void enlarge_rows(const Rgba32Image& src, const std::vector<Reach>& reaches, Rgba32Image& dst) {
    WideRows rows(src, reaches);
    const std::size_t values = dst.pitch();
    std::uint8_t* out = dst.bytes.data();
    for (std::int32_t y = 0; y < src.size.h; ++y) {
        for (const Reach& r : reaches) {
            blend_rows({rows.row(y + r.first), rows.row(y + r.first + 1), rows.row(y + r.first + 2),
                        rows.row(y + r.first + 3)},
                       r.weights, out, values);
            out += values;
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
    std::vector<Reach> reaches;
    for (std::int32_t phase = 0; phase < factor; ++phase) {
        reaches.push_back(reach_of(phase, factor));
    }
    dst.size = {src.size.w * factor, src.size.h * factor};
    dst.bytes.resize(dst.pitch() * static_cast<std::size_t>(dst.size.h));
    enlarge_rows(src, reaches, dst);
}

}  // namespace openmoo2::render
