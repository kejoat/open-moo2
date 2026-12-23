// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The canvas of palette indices the game draws on, and its conversion to the colours shown.
#include "openmoo2/render/framebuffer.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <stdexcept>

#include "openmoo2/core/log.hpp"

namespace openmoo2::render {
namespace {

// Number of pixels; a size outside the limits is logged and throws.
std::size_t checked_area(Size size) {
    if (size.w < 0 || size.h < 0 || size.w > kMaxFramebufferSide || size.h > kMaxFramebufferSide) {
        OPENMOO2_LOG_ERROR("render", "invalid framebuffer size {}x{} (allowed 0..{} per side)", size.w, size.h,
                           kMaxFramebufferSide);
        throw std::invalid_argument(std::format("invalid framebuffer size {}x{} (allowed 0..{} per side)", size.w,
                                                size.h, kMaxFramebufferSide));
    }
    return static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h);
}

}  // namespace

Framebuffer8::Framebuffer8(Size size, std::uint8_t fill_index) {
    resize(size, fill_index);
}

void Framebuffer8::resize(Size size, std::uint8_t fill_index) {
    const std::size_t area = checked_area(size);

    size_ = size;
    pixels_.assign(area, fill_index);
}

std::span<std::uint8_t> Framebuffer8::row(std::int32_t y) {
    if (y < 0 || y >= size_.h) {
        throw std::out_of_range(std::format("framebuffer row {} outside 0..{}", y, size_.h - 1));
    }
    const auto w = static_cast<std::size_t>(size_.w);
    return std::span{pixels_}.subspan(static_cast<std::size_t>(y) * w, w);
}

std::span<const std::uint8_t> Framebuffer8::row(std::int32_t y) const {
    if (y < 0 || y >= size_.h) {
        throw std::out_of_range(std::format("framebuffer row {} outside 0..{}", y, size_.h - 1));
    }
    const auto w = static_cast<std::size_t>(size_.w);
    return std::span{pixels_}.subspan(static_cast<std::size_t>(y) * w, w);
}

void Framebuffer8::fill(std::uint8_t index) noexcept {
    std::ranges::fill(pixels_, index);
}

void Framebuffer8::put(Point p, std::uint8_t index) noexcept {
    if (p.x >= 0 && p.y >= 0 && p.x < size_.w && p.y < size_.h) {
        pixels_[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(p.x)] =
            index;
    }
}

void Framebuffer8::fill_rect(Rect rect, std::uint8_t index) noexcept {
    // Clip in 64 bits so huge rectangles cannot overflow.
    const auto x0 = std::max<std::int64_t>(rect.x, 0);
    const auto y0 = std::max<std::int64_t>(rect.y, 0);
    const auto x1 = std::min<std::int64_t>(std::int64_t{rect.x} + rect.w, size_.w);
    const auto y1 = std::min<std::int64_t>(std::int64_t{rect.y} + rect.h, size_.h);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const auto w = static_cast<std::size_t>(size_.w);
    for (auto y = y0; y < y1; ++y) {
        auto* first = pixels_.data() + static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x0);
        std::memset(first, index, static_cast<std::size_t>(x1 - x0));
    }
}

void Framebuffer8::blit(const Framebuffer8& src, Point dst) noexcept {
    const auto x0 = std::max<std::int64_t>(dst.x, 0);
    const auto y0 = std::max<std::int64_t>(dst.y, 0);
    const auto x1 = std::min<std::int64_t>(std::int64_t{dst.x} + src.size_.w, size_.w);
    const auto y1 = std::min<std::int64_t>(std::int64_t{dst.y} + src.size_.h, size_.h);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    for (auto y = y0; y < y1; ++y) {
        const auto* from = src.pixels_.data() +
                           static_cast<std::size_t>(y - dst.y) * static_cast<std::size_t>(src.size_.w) +
                           static_cast<std::size_t>(x0 - dst.x);
        auto* to = pixels_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(size_.w) +
                   static_cast<std::size_t>(x0);
        std::memcpy(to, from, static_cast<std::size_t>(x1 - x0));
    }
}

std::uint8_t Framebuffer8::at(Point p) const {
    if (p.x < 0 || p.y < 0 || p.x >= size_.w || p.y >= size_.h) {
        throw std::out_of_range(std::format("framebuffer pixel ({}, {}) outside {}x{}", p.x, p.y, size_.w, size_.h));
    }
    return pixels_[static_cast<std::size_t>(p.y) * static_cast<std::size_t>(size_.w) + static_cast<std::size_t>(p.x)];
}

namespace {

// One 4-byte entry per index, copied with memcpy: endian-independent and fast enough for 8K canvases.
using Lut = std::array<std::array<std::uint8_t, 4>, formats::Palette::kColors>;

Lut make_lut(const formats::Palette& palette) noexcept {
    Lut lut{};
    for (std::size_t i = 0; i < lut.size(); ++i) {
        const formats::Rgb c = palette.colors[i];
        lut[i] = {c.r, c.g, c.b, 0xFF};
    }
    return lut;
}

}  // namespace

void to_rgba32(const Framebuffer8& src, const formats::Palette& palette, Rgba32Image& dst) {
    to_rgba32(src.pixels(), src.size(), palette, dst);
}

void to_rgba32(std::span<const std::uint8_t> indices, Size size, const formats::Palette& palette, Rgba32Image& dst) {
    // Each index becomes its palette colour, four bytes per pixel.
    const Lut lut = make_lut(palette);
    dst.size = size;
    dst.bytes.resize(indices.size() * 4);
    std::uint8_t* out = dst.bytes.data();
    for (const std::uint8_t index : indices) {
        std::memcpy(out, lut[index].data(), 4);
        out += 4;
    }
}

void draw_surround(Rgba32Image& picture, const Rgba32Image& surround, Rect hole, std::int32_t level) noexcept {
    // Outside the hole the other picture shows, dimmed to level/10; pictures of unequal size change nothing.
    if (surround.size != picture.size || surround.bytes.size() != picture.bytes.size()) {
        return;
    }
    const auto scale = static_cast<unsigned>(std::clamp(level, 0, 10));
    const std::size_t pitch = picture.pitch();
    for (std::size_t at = 0; at < picture.bytes.size(); at += 4) {
        const Point p{static_cast<std::int32_t>(at % pitch / 4), static_cast<std::int32_t>(at / pitch)};
        if (hole.contains(p)) {
            continue;
        }
        for (std::size_t c = 0; c < 3; ++c) {
            picture.bytes[at + c] = static_cast<std::uint8_t>(surround.bytes[at + c] * scale / 10);
        }
        picture.bytes[at + 3] = 255;
    }
}

}  // namespace openmoo2::render
