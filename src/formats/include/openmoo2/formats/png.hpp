// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// PNG reader and writer (moved from the viewer in #61 so the game can write screenshots too): a reader for DOSBox
// captures and test images (8-bit grey, RGB, palette and RGBA, no interlacing; no third-party library) and
// a writer (stored deflate blocks, valid but large). Errors are values.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/core/expected.hpp"

namespace openmoo2::formats {

// 8-bit RGB picture.
struct RgbImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgb{};  // width * height * 3, row-major
};

// The same with how far each pixel covers (0 = clear, 255 = solid).
struct RgbaImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba{};  // width * height * 4, row-major
};

// Largest accepted side (a hostile header must not ask for gigabytes).
inline constexpr std::uint32_t kMaxPngSide = 8192;

// Width and height from the first bytes of a file, without reading the picture; within the limits of decode_png.
inline constexpr std::size_t kPngHeadBytes = 24;
struct PngSize {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};
[[nodiscard]] Expected<PngSize, std::string> png_size(std::span<const std::uint8_t> data);

// Reads a non-interlaced PNG with 8 bits for each value, or with 1, 2 or 4 for a list of colours or greys.
[[nodiscard]] Expected<RgbImage, std::string> decode_png(std::span<const std::uint8_t> data);
// The same with its transparency, which decode_png leaves out: an alpha channel, or a list of clear colours.
[[nodiscard]] Expected<RgbaImage, std::string> decode_png_rgba(std::span<const std::uint8_t> data);
// How a picture is written: as it is, at once, or as a small file, for the pictures the player keeps (#2819).
enum class PngPacking : std::uint8_t { stored, small };
// rgb holds width * height * 3 bytes; a mismatch gives an empty result.
[[nodiscard]] std::vector<std::uint8_t> encode_png_rgb(std::uint32_t width, std::uint32_t height,
                                                       std::span<const std::uint8_t> rgb,
                                                       PngPacking packing = PngPacking::stored);

// Raw zlib stream (RFC 1950/1951) to bytes; `max_size` bounds the output.
[[nodiscard]] Expected<std::vector<std::uint8_t>, std::string> inflate_zlib(std::span<const std::uint8_t> data,
                                                                            std::size_t max_size);

}  // namespace openmoo2::formats
