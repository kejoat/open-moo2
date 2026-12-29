// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "sharp_layer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/ui/pointer.hpp"

namespace openmoo2::app {
namespace {

// The one or two pixels of the screen under a pixel of the window, and the part of the second one (of 256).
struct Under {
    std::int32_t first = 0;
    std::int32_t second_part = 0;
};

// Pixels of the screen are enlarged to blocks with sharp edges, as in every other window size (render::Presentation):
// a window pixel on the edge of two blocks takes a part of both.
std::vector<Under> under(std::int32_t count, double start, double scale) {
    std::vector<Under> out(static_cast<std::size_t>(std::max(count, 0)));
    for (std::int32_t i = 0; i < count; ++i) {
        const double from = (i - start) / scale;
        const double to = (i + 1 - start) / scale;
        const double first = std::floor(from + 1e-6);
        const double part = to > first + 1 + 1e-6 ? (to - (first + 1)) / (to - from) : 0;
        out[static_cast<std::size_t>(i)] = {static_cast<std::int32_t>(first),
                                            static_cast<std::int32_t>(std::lround(std::min(part, 1.0) * 256))};
    }
    return out;
}

// The pointer's picture with transparency.
render::Rgba32Image pointer_layer(const WideStage::Pointer& pointer, const formats::Palette& palette) {
    constexpr auto kSide = static_cast<std::int32_t>(formats::kCursorSize);
    render::Framebuffer8 patch({kSide, kSide}, 0);
    ui::draw_pointer(patch, *pointer.images, pointer.number, {0, 0});
    render::Rgba32Image out;
    render::to_rgba32(patch, palette, out);
    for (std::size_t i = 0; i < patch.pixels().size(); ++i) {
        if (patch.pixels()[i] == 0) {
            std::fill_n(out.bytes.begin() + static_cast<std::ptrdiff_t>(i * 4), 4, std::uint8_t{0});
        }
    }
    return out;
}

}  // namespace

// Lays a small picture with transparency over the scene, enlarged with sharp edges.
void lay_sharp(render::Rgba32Image& picture, const render::Rgba32Image& layer, double left, double top, double scale) {
    static constexpr std::array<std::uint8_t, 4> kClear{};
    const std::vector<Under> columns = under(picture.size.w, left, scale);
    const std::vector<Under> rows = under(picture.size.h, top, scale);
    // Rows of the layer with nothing in them cost nothing.
    std::vector<std::uint8_t> used(static_cast<std::size_t>(layer.size.h), 0);
    for (std::size_t y = 0; y < used.size(); ++y) {
        const std::uint8_t* row = layer.bytes.data() + (y * layer.pitch());
        for (std::size_t i = 3; i < layer.pitch(); i += 4) {
            used[y] |= static_cast<std::uint8_t>(row[i] != 0 ? 1 : 0);
        }
    }
    const auto row_used = [&](std::int32_t y) {
        return y >= 0 && y < layer.size.h && used[static_cast<std::size_t>(y)] != 0;
    };
    const auto at = [&](std::int32_t x, std::int32_t y) {
        return x < 0 || y < 0 || x >= layer.size.w || y >= layer.size.h
                   ? kClear.data()
                   : layer.bytes.data() + (static_cast<std::size_t>(y) * layer.pitch()) +
                         (static_cast<std::size_t>(x) * 4);
    };
    for (std::int32_t y = 0; y < picture.size.h; ++y) {
        const Under row = rows[static_cast<std::size_t>(y)];
        if (!row_used(row.first) && (row.second_part == 0 || !row_used(row.first + 1))) {
            continue;
        }
        std::uint8_t* to = picture.bytes.data() + (static_cast<std::size_t>(y) * picture.pitch());
        for (std::int32_t x = 0; x < picture.size.w; ++x, to += 4) {
            const Under column = columns[static_cast<std::size_t>(x)];
            if (column.first < -1 || column.first >= layer.size.w) {
                continue;
            }
            const std::uint8_t* a = at(column.first, row.first);
            const std::uint8_t* b = at(column.first + 1, row.first);
            const std::uint8_t* c = at(column.first, row.first + 1);
            const std::uint8_t* d = at(column.first + 1, row.first + 1);
            const std::int32_t u = column.second_part;
            const std::int32_t v = row.second_part;
            std::array<std::int32_t, 4> sum{};
            for (std::size_t k = 0; k < 4; ++k) {
                sum[k] = ((((a[k] * (256 - u)) + (b[k] * u)) * (256 - v)) + (((c[k] * (256 - u)) + (d[k] * u)) * v) +
                          (1 << 15)) >>
                         16;
            }
            if (sum[3] == 0) {
                continue;
            }
            for (std::size_t k = 0; k < 3; ++k) {
                to[k] = static_cast<std::uint8_t>(std::min(255, sum[k] + (((to[k] * (255 - sum[3])) + 127) / 255)));
            }
        }
    }
}

void lay_pointer(render::Rgba32Image& picture, const WideStage::Pointer& pointer, const formats::Palette& palette,
                 double left, double top, double scale) {
    const double size = pointer.percent / 100.0;
    // The middle of the dot that clicks stays; a corner that clicks is the corner at every size.
    const double back = pointer.hot == 0 ? 0 : (pointer.hot + 0.5) * pointer.factor * (1 - size);
    lay_sharp(picture, pointer_layer(pointer, palette), left + ((pointer.at.x + back) * scale),
              top + ((pointer.at.y + back) * scale), scale * pointer.factor * size);
}

}  // namespace openmoo2::app
