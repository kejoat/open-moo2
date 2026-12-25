// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Drawing in true colours with the window's own pixels (#904): a picture of any size smoothly to any size, layers with
// transparency on top, and the screen's 256-colour picture as such a layer. Presentation only. No SDL.
#include <cstdint>
#include <span>
#include <vector>

#include "openmoo2/formats/palette.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"

namespace openmoo2::render {

// Pixels to read: 3 bytes (red, green, blue) or 4 (with transparency, the colours already multiplied by it).
struct PixelView {
    std::span<const std::uint8_t> bytes{};
    Size size{};
    int channels = 3;
};

// Which part of a picture is read: the target's left and top edge in source pixels, and source pixels per target pixel.
struct SourcePlace {
    double left = 0;
    double top = 0;
    double step = 1;
};

// The source pixels that make each target pixel along one side: `taps` weights (together 1) from `first` on, which may
// begin before the picture and end behind it.
struct Reaches {
    std::size_t taps = 0;
    std::vector<std::int32_t> first{};
    std::vector<float> weights{};  // taps for each target pixel
};
// `count` target pixels from the source pixel `start` on, `step` source pixels each: a soft cubic curve.
[[nodiscard]] Reaches reaches_of(std::int32_t count, double start, double step);

// `size` pixels of the picture, larger or smaller, with a soft cubic curve (Mitchell and Netravali, as the films).
// Beyond the picture's edge its last pixels go on. `dst` is resized; 3 channels give an opaque picture.
void resample(const PixelView& src, const SourcePlace& place, Size size, Rgba32Image& dst);

// Lays a layer (colours multiplied by its transparency) over an opaque picture; what lies outside is left out.
void lay_over(Rgba32Image& picture, const Rgba32Image& layer, Point at) noexcept;

// Every colour multiplied by level / 10, as a fade does (10 = unchanged).
void dim(Rgba32Image& picture, std::int32_t level) noexcept;

}  // namespace openmoo2::render
