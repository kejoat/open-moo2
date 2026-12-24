// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Pictures and lines at any size and at any part of a pixel (#905, the seamless zoom of the galaxy map): smooth instead
// of in squares, in the colours of the screen's palette. Nothing of this is used where the original's look counts.
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "openmoo2/formats/palette_entry.hpp"
#include "openmoo2/render/framebuffer.hpp"
#include "openmoo2/render/geometry.hpp"
#include "openmoo2/render/pattern_line.hpp"
#include "openmoo2/render/sprite.hpp"

namespace openmoo2::render {

// A rectangle on the canvas with parts of pixels: pixel 3 reaches from 3.0 to 4.0.
struct ExactRect {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
    friend bool operator==(const ExactRect&, const ExactRect&) = default;
};

// Draws smoothly on one palette. It keeps what is costly to work out: the pictures' colours and the nearest palette
// entry of every mixed colour. One belongs to one set of pictures, which must outlive it.
class SmoothPainter {
public:
    // The palette of the pictures and of the canvas. Mixed colours use only its first `steady` entries.
    void use(const formats::Vga6Palette& palette, std::size_t steady = 256);

    // `first` stretched to `to`, mixed with `share` (0..1) of `second`, for a picture that turns into another one. Null
    // or a share of 0 = `first` alone. Pixels of value 0 are transparent; blend classes are not supported.
    void picture(Framebuffer8& fb, const ClipRect& clip, const Sprite& first, const Sprite* second, double share,
                 const ExactRect& to);
    // A picture stretched to `to` as a veil: darker than itself, `strength` (0..1) in its middle and fading out to
    // nothing at the edge of an ellipse inside `to`. It is a fine grain: the fainter, the fewer pixels are drawn, in a
    // fixed pattern of the canvas (the palette has too few dark colours for an even fade). It never makes a pixel
    // darker.
    void veil(Framebuffer8& fb, const ClipRect& clip, const Sprite& picture, const ExactRect& to, double strength);

    // A line from (x1, y1) to (x2, y2) of any width, its pattern moving towards the second point as `counter` rises.
    struct Line {
        double x1 = 0.0;
        double y1 = 0.0;
        double x2 = 0.0;
        double y2 = 0.0;
        double width = 1.0;
    };
    void line(Framebuffer8& fb, const ClipRect& clip, const Line& line, const LinePattern& pattern,
              std::int32_t counter);

    // The lit pixels of a picture that is mostly empty (far stars).
    struct Dot {
        std::int16_t x = 0;
        std::int16_t y = 0;
        std::uint8_t colour = 0;
    };
    [[nodiscard]] const std::vector<Dot>& dots(const Sprite& sprite);

private:
    // A picture's colours, each times its cover (0 or 1), and the cover: four numbers per pixel.
    using Colours = std::vector<float>;
    [[nodiscard]] const Colours& colours_of(const Sprite& sprite);
    void add(std::vector<float>& sum, const Sprite& sprite, float share, const ExactRect& to, const ClipRect& part);
    // A picture at its new size, ready to be laid on the canvas.
    struct Ready {
        const Sprite* first = nullptr;
        const Sprite* second = nullptr;
        float share = 0.0F;
        ExactRect to{};
        ClipRect part{};
        std::vector<float> sum{};
    };
    [[nodiscard]] ClipRect part_of(const Framebuffer8& fb, const ClipRect& clip, const Sprite& first,
                                   const ExactRect& to) const noexcept;
    [[nodiscard]] const std::vector<float>& ready(const Sprite& first, const Sprite* second, float share,
                                                  const ExactRect& to, const ClipRect& part);
    [[nodiscard]] std::uint8_t nearest(float r, float g, float b);

    formats::Vga6Palette palette_{};
    std::size_t steady_ = 0;               // 0: no palette yet
    std::vector<std::int16_t> nearest_{};  // by 6 bits each of red, green and blue; -1 = not worked out
    std::unordered_map<const Sprite*, Colours> colours_{};
    std::unordered_map<const Sprite*, std::vector<Dot>> dots_{};
    Ready small_{};               // the last small picture
    std::vector<Ready> large_{};  // the last large ones: at rest and while letters fade they stay the same
    std::size_t oldest_ = 0;      // the next one of them to give up
    std::vector<float> rows_{};   // on the way: new columns, old rows
};

}  // namespace openmoo2::render
