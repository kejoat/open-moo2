// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Smooth scaling to any size, layers with transparency and fades on 32-bit pictures.
#include "openmoo2/render/true_colour.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace openmoo2::render {
namespace {

constexpr std::size_t kChannels = 4;

// The curve of Mitchell and Netravali with B = C = 1/3 at the distance x.
double curve(double x) {
    x = std::abs(x);
    if (x < 1) {
        return ((7 * x * x * x) - (12 * x * x) + (16.0 / 3)) / 6;
    }
    return x < 2 ? ((-7 * x * x * x / 3) + (12 * x * x) - (20 * x) + (32.0 / 3)) / 6 : 0;
}

// The source pixels that make one target pixel: `count` weights from `first` on.
struct Reaches {
    std::size_t taps = 0;
    std::vector<std::int32_t> first;
    std::vector<float> weights;  // taps for each target pixel
};

// `count` target pixels along one side of the picture.
Reaches reaches_of(std::int32_t count, double start, double step) {
    const double wide = std::max(step, 1.0);  // a smaller picture takes the mean of more pixels
    Reaches out;
    out.taps = static_cast<std::size_t>(std::ceil(4 * wide)) + 1;
    out.first.reserve(static_cast<std::size_t>(count));
    out.weights.reserve(static_cast<std::size_t>(count) * out.taps);
    std::vector<double> w(out.taps);
    for (std::int32_t i = 0; i < count; ++i) {
        const double middle = start + ((i + 0.5) * step) - 0.5;
        const auto first = static_cast<std::int32_t>(std::floor(middle - (2 * wide))) + 1;
        double sum = 0;
        for (std::size_t k = 0; k < out.taps; ++k) {
            w[k] = curve((first + static_cast<double>(k) - middle) / wide);
            sum += w[k];
        }
        out.first.push_back(first);
        for (const double v : w) {
            out.weights.push_back(static_cast<float>(v / sum));
        }
    }
    return out;
}

// The rows of the source with the target's columns; the last few are kept.
class Rows {
public:
    Rows(const PixelView& src, const Reaches& columns, std::size_t kept)
        : src_(src), columns_(columns), rows_(kept), held_(kept, -1) {
        for (auto& row : rows_) {
            row.resize(columns.first.size() * kChannels);
        }
    }
    const float* row(std::int32_t y) {
        y = std::clamp(y, 0, src_.size.h - 1);
        const std::size_t slot = static_cast<std::size_t>(y) % rows_.size();
        if (held_[slot] != y) {
            held_[slot] = y;
            widen(y, rows_[slot].data());
        }
        return rows_[slot].data();
    }

private:
    void widen(std::int32_t y, float* out) const {
        const auto channels = static_cast<std::size_t>(src_.channels);
        const std::uint8_t* row =
            src_.bytes.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(src_.size.w) * channels);
        const float* weight = columns_.weights.data();
        for (const std::int32_t first : columns_.first) {
            float sum[kChannels] = {0, 0, 0, channels == 3 ? 255.0F : 0.0F};
            for (std::size_t k = 0; k < columns_.taps; ++k, ++weight) {
                const std::int32_t x = std::clamp(first + static_cast<std::int32_t>(k), 0, src_.size.w - 1);
                const std::uint8_t* from = row + (static_cast<std::size_t>(x) * channels);
                for (std::size_t c = 0; c < channels; ++c) {
                    sum[c] += *weight * static_cast<float>(from[c]);
                }
            }
            out = std::copy_n(sum, kChannels, out);
        }
    }

    const PixelView& src_;
    const Reaches& columns_;
    std::vector<std::vector<float>> rows_;
    std::vector<std::int32_t> held_;
};

}  // namespace

void resample(const PixelView& src, const SourcePlace& place, Size size, Rgba32Image& dst) {
    dst.size = {std::max(size.w, 0), std::max(size.h, 0)};
    dst.bytes.assign(dst.pitch() * static_cast<std::size_t>(dst.size.h), 0);
    const auto pixels = static_cast<std::size_t>(std::max(src.size.w, 0)) *
                        static_cast<std::size_t>(std::max(src.size.h, 0)) * static_cast<std::size_t>(src.channels);
    if (dst.bytes.empty() || pixels == 0 || src.bytes.size() < pixels || !(place.step > 0)) {
        return;
    }
    const Reaches columns = reaches_of(dst.size.w, place.left, place.step);
    const Reaches lines = reaches_of(dst.size.h, place.top, place.step);
    Rows rows(src, columns, lines.taps + 1);
    std::vector<float> sum(dst.pitch());
    for (std::int32_t y = 0; y < dst.size.h; ++y) {
        const auto line = static_cast<std::size_t>(y);
        std::ranges::fill(sum, 0.5F);  // rounds to the nearest value
        for (std::size_t k = 0; k < lines.taps; ++k) {
            const float weight = lines.weights[(line * lines.taps) + k];
            const float* from = rows.row(lines.first[line] + static_cast<std::int32_t>(k));
            for (std::size_t i = 0; i < sum.size(); ++i) {
                sum[i] += weight * from[i];
            }
        }
        std::uint8_t* out = dst.bytes.data() + (line * dst.pitch());
        for (std::size_t i = 0; i < sum.size(); ++i) {
            out[i] = static_cast<std::uint8_t>(std::clamp(sum[i], 0.0F, 255.0F));
        }
    }
}

void lay_over(Rgba32Image& picture, const Rgba32Image& layer, Point at) noexcept {
    const Rect part = intersect({at.x, at.y, layer.size.w, layer.size.h}, {0, 0, picture.size.w, picture.size.h});
    for (std::int32_t y = part.y; y < part.y + part.h; ++y) {
        std::uint8_t* to = picture.bytes.data() + (static_cast<std::size_t>(y) * picture.pitch()) +
                           (static_cast<std::size_t>(part.x) * 4);
        const std::uint8_t* from = layer.bytes.data() + (static_cast<std::size_t>(y - at.y) * layer.pitch()) +
                                   (static_cast<std::size_t>(part.x - at.x) * 4);
        for (std::int32_t x = 0; x < part.w; ++x, to += 4, from += 4) {
            const int under = 255 - from[3];
            if (under == 255) {
                continue;
            }
            for (std::size_t c = 0; c < 3; ++c) {
                to[c] = static_cast<std::uint8_t>(std::min(255, from[c] + (((to[c] * under) + 127) / 255)));
            }
        }
    }
}

void dim(Rgba32Image& picture, std::int32_t level) noexcept {
    const auto part = static_cast<unsigned>(std::clamp(level, 0, 10));
    if (part == 10) {
        return;
    }
    const unsigned factor = (part * 256) / 10;
    for (std::size_t i = 0; i < picture.bytes.size(); ++i) {
        if (i % 4 != 3) {
            picture.bytes[i] = static_cast<std::uint8_t>((picture.bytes[i] * factor) >> 8);
        }
    }
}

}  // namespace openmoo2::render
