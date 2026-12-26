// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Picture files a player brings along (#1177, docs/design/own-pictures.md): PNG with our own reader (png.hpp), JPEG,
// WebP, GIF, BMP and TGA with the library Wuffs. The file may hold anything: its size is known and within the limits
// before memory for the picture is taken, and a damaged file is an error, never half a picture.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/formats/png.hpp"

namespace openmoo2::formats {

enum class PictureKind : std::uint8_t { png, jpeg, webp, gif, bmp, tga };

// Why a picture cannot be used.
enum class PictureFault : std::uint8_t {
    unknown_kind,  // no format we read
    too_large,     // more than the limits allow
    cut_off,       // the file ends too early
    damaged,       // its content contradicts itself
    unsupported,   // a rare variant of its format
};
struct PictureError {
    PictureFault fault = PictureFault::damaged;
    std::string detail{};  // English, for the log
};

// Largest accepted side, of every format, and the pixels of the largest picture with such sides.
inline constexpr std::uint32_t kMostPictureSide = kMaxPngSide;
inline constexpr std::uint64_t kMostSidePixels = std::uint64_t{kMostPictureSide} * kMostPictureSide;

// The format by the first bytes, whatever the name of the file is. TGA has no mark of its own: it is taken for one when
// its header can be one and no other format fits.
[[nodiscard]] std::optional<PictureKind> picture_kind(std::span<const std::uint8_t> data);

// Width and height without unpacking; the first bytes of a file are enough. `cut_off`: the size stands further behind.
// More than `most_pixels` is an error.
[[nodiscard]] Expected<PngSize, PictureError> picture_size(std::span<const std::uint8_t> data,
                                                           std::uint64_t most_pixels = kMostSidePixels);

// Reads a whole picture; of an animation the first picture. Transparent pixels keep the colour that is stored for them
// (in a GIF they are black).
// Needs up to 20 bytes for each pixel while it works.
[[nodiscard]] Expected<RgbImage, PictureError> decode_picture(std::span<const std::uint8_t> data,
                                                              std::uint64_t most_pixels = kMostSidePixels);

}  // namespace openmoo2::formats
