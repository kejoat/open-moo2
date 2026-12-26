// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Reads picture files of the player: finds the format, checks the size, and calls our PNG reader or Wuffs. The only
// file that knows the library.
#include "openmoo2/formats/picture_file.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "wuffs_parts.hpp"

namespace openmoo2::formats {
namespace {

using Data = std::span<const std::uint8_t>;

// Memory the library may ask for beside the picture: a progressive JPEG needs 9 bytes for each pixel, and small
// pictures a little more because of whole blocks.
constexpr std::uint64_t kMostWorkPerPixel = 16;
constexpr std::uint64_t kMostWorkExtra = 16 * 1024 * 1024;

bool starts_with(Data data, std::string_view mark, std::size_t at = 0) {
    return data.size() >= at + mark.size() &&
           std::equal(mark.begin(), mark.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                      [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// Whether the bytes can be the header of a TGA file: kind of the palette, kind of the picture, bits of a pixel.
bool maybe_tga(Data data) {
    constexpr std::size_t kHeader = 18;
    if (data.size() < kHeader || data[1] > 1) {
        return false;
    }
    const int kind = data[2] & ~8;  // 8: packed
    const int bits = data[16];
    return kind >= 1 && kind <= 3 && (bits == 8 || bits == 15 || bits == 16 || bits == 24 || bits == 32);
}

Unexpected<PictureError> fault(PictureFault what, std::string detail) {
    return Unexpected<PictureError>{PictureError{what, std::move(detail)}};
}

// What the PNG reader says, with the kind of the fault.
Unexpected<PictureError> png_fault(const std::string& why) {
    const auto says = [&why](std::string_view word) { return why.find(word) != std::string::npos; };
    return fault(says("unsupported") ? PictureFault::unsupported
                 : says("outside")   ? PictureFault::too_large
                                     : PictureFault::damaged,
                 why);
}

// What the library says. Its messages begin with a sign: '#' an error, '@' a note, '$' it wants more data.
Unexpected<PictureError> library_fault(wuffs_base__status status) {
    const std::string_view text = status.repr != nullptr ? status.repr : "#no picture";
    const auto says = [text](std::string_view word) { return text.find(word) != std::string_view::npos; };
    const PictureFault what = says("truncated") || says("short") ? PictureFault::cut_off
                              // "redirect": a BMP with a JPEG or PNG inside
                              : says("unsupported") || says("redirect") ? PictureFault::unsupported
                                                                        : PictureFault::damaged;
    return fault(what, std::string{text.substr(1)});
}

// The size against the limits.
std::optional<PictureError> outside_limits(std::uint64_t width, std::uint64_t height, std::uint64_t most_pixels) {
    if (width == 0 || height == 0) {
        return PictureError{PictureFault::damaged, std::format("the size is {}x{}", width, height)};
    }
    if (width > kMostPictureSide || height > kMostPictureSide) {
        return PictureError{PictureFault::too_large,
                            std::format("is {}x{}, at most {} on a side are read", width, height, kMostPictureSide)};
    }
    if (width * height > most_pixels) {
        return PictureError{PictureFault::too_large,
                            std::format("is {}x{}, at most {} pixels are shown", width, height, most_pixels)};
    }
    return std::nullopt;
}

// Whether the header of a JPEG that was just read has four colours. The library stands behind that header, whose end is
// its length (2 bytes), 8 bits, height, width, the number of colours and three bytes for each. With three colours or
// one the mark before the header (FF) lies on one of the bytes compared here, so they cannot match.
bool four_colours(Data data, std::size_t behind) {
    constexpr std::size_t kHeader = 20;
    return behind >= kHeader && behind <= data.size() && data[behind - kHeader] == 0 &&
           data[behind - kHeader + 1] == kHeader && data[behind - kHeader + 7] == 4;
}

// Whether a WebP is an animation: a bit in its extended header, which the library passes over.
bool animated_webp(Data data) {
    constexpr std::size_t kFlags = 20;
    return starts_with(data, "VP8X", 12) && data.size() > kFlags && (data[kFlags] & 2) != 0;
}

// Reads with one of the library's readers: the header, the limits, and only then the picture (not when only the size is
// wanted). The readers are called by their own names: the library's common interface calls functions through pointers
// of another type, which the check for undefined behaviour refuses.
template <class Reader>
Expected<RgbImage, PictureError> read_with(Data data, std::uint64_t most_pixels, PictureKind kind, bool only_size) {
    const auto reader = Reader::alloc();
    if (!reader) {
        return fault(PictureFault::too_large, "no memory for the reader");
    }
    // The library only reads from this buffer; its type has no form for that.
    auto* const bytes = const_cast<std::uint8_t*>(data.data());  // NOLINT(cppcoreguidelines-pro-type-const-cast)
    wuffs_base__io_buffer source = wuffs_base__ptr_u8__reader(bytes, data.size(), true);
    wuffs_base__image_config config{};
    if (const wuffs_base__status status = reader->decode_image_config(&config, &source); !status.is_ok()) {
        return library_fault(status);
    }
    RgbImage out{config.pixcfg.width(), config.pixcfg.height(), {}};
    if (auto outside = outside_limits(out.width, out.height, most_pixels)) {
        return Unexpected<PictureError>{std::move(*outside)};
    }
    if (kind == PictureKind::jpeg && four_colours(data, source.meta.ri)) {
        return fault(PictureFault::unsupported, "JPEG with four colours for printing (CMYK)");
    }
    if (kind == PictureKind::webp && animated_webp(data)) {
        return fault(PictureFault::unsupported, "animated WebP");
    }
    if (only_size) {
        return out;
    }
    const std::size_t pixels = std::size_t{out.width} * out.height;
    const std::uint64_t work_size = reader->workbuf_len().max_incl;
    if (work_size > kMostWorkPerPixel * pixels + kMostWorkExtra) {
        return fault(PictureFault::too_large, std::format("needs {} bytes of memory to unpack", work_size));
    }
    constexpr std::size_t kColours = 4;  // blue, green, red and how solid the pixel is
    std::vector<std::uint8_t> colours(pixels * kColours);
    {
        std::vector<std::uint8_t> work(static_cast<std::size_t>(work_size));
        config.pixcfg.set(WUFFS_BASE__PIXEL_FORMAT__BGRA_NONPREMUL, WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, out.width,
                          out.height);
        wuffs_base__pixel_buffer target{};
        if (const wuffs_base__status status =
                target.set_from_slice(&config.pixcfg, wuffs_base__make_slice_u8(colours.data(), colours.size()));
            !status.is_ok()) {
            return library_fault(status);
        }
        if (const wuffs_base__status status =
                reader->decode_frame(&target, &source, WUFFS_BASE__PIXEL_BLEND__SRC,
                                     wuffs_base__make_slice_u8(work.data(), work.size()), nullptr);
            !status.is_ok()) {
            return library_fault(status);
        }
    }
    // Every pixel of a JPEG is solid; the library says nothing when the file ends properly without any picture data.
    if (kind == PictureKind::jpeg && colours[kColours - 1] == 0) {
        return fault(PictureFault::damaged, "JPEG without picture data");
    }
    out.rgb.resize(pixels * 3);
    for (std::size_t i = 0; i < pixels; ++i) {
        out.rgb[i * 3] = colours[(i * kColours) + 2];
        out.rgb[(i * 3) + 1] = colours[(i * kColours) + 1];
        out.rgb[(i * 3) + 2] = colours[i * kColours];
    }
    OPENMOO2_LOG_TRACE("formats", "picture decoded: {}x{}, format {}, {} bytes", out.width, out.height,
                       static_cast<int>(kind), data.size());
    return out;
}

// Reads any format but PNG.
Expected<RgbImage, PictureError> read_other(Data data, std::uint64_t most_pixels, PictureKind kind, bool only_size) {
    switch (kind) {
        case PictureKind::jpeg:
            return read_with<wuffs_jpeg__decoder>(data, most_pixels, kind, only_size);
        case PictureKind::webp:
            return read_with<wuffs_webp__decoder>(data, most_pixels, kind, only_size);
        case PictureKind::gif:
            return read_with<wuffs_gif__decoder>(data, most_pixels, kind, only_size);
        case PictureKind::bmp:
            return read_with<wuffs_bmp__decoder>(data, most_pixels, kind, only_size);
        case PictureKind::tga:
            return read_with<wuffs_targa__decoder>(data, most_pixels, kind, only_size);
        case PictureKind::png:
            break;
    }
    return fault(PictureFault::unknown_kind, "is no picture of this reader");
}

Unexpected<PictureError> no_picture() {
    return fault(PictureFault::unknown_kind, "is no PNG, JPEG, WebP, GIF, BMP or TGA picture");
}

}  // namespace

std::optional<PictureKind> picture_kind(std::span<const std::uint8_t> data) {
    if (starts_with(data, "\x89PNG\r\n\x1A\n")) {
        return PictureKind::png;
    }
    if (starts_with(data, "\xFF\xD8\xFF")) {
        return PictureKind::jpeg;
    }
    if (starts_with(data, "RIFF") && starts_with(data, "WEBP", 8)) {
        return PictureKind::webp;
    }
    if (starts_with(data, "GIF87a") || starts_with(data, "GIF89a")) {
        return PictureKind::gif;
    }
    if (starts_with(data, "BM")) {
        return PictureKind::bmp;
    }
    return maybe_tga(data) ? std::optional{PictureKind::tga} : std::nullopt;
}

Expected<PngSize, PictureError> picture_size(std::span<const std::uint8_t> data, std::uint64_t most_pixels) {
    const auto kind = picture_kind(data);
    if (!kind) {
        return no_picture();
    }
    if (*kind != PictureKind::png) {
        const auto head = read_other(data, most_pixels, *kind, true);
        if (!head) {
            return Unexpected<PictureError>{head.error()};
        }
        return PngSize{head->width, head->height};
    }
    const auto size = png_size(data);
    if (!size) {
        return png_fault(size.error());
    }
    if (auto outside = outside_limits(size->width, size->height, most_pixels)) {
        return Unexpected<PictureError>{std::move(*outside)};
    }
    return *size;
}

Expected<RgbImage, PictureError> decode_picture(std::span<const std::uint8_t> data, std::uint64_t most_pixels) {
    const auto kind = picture_kind(data);
    if (!kind) {
        return no_picture();
    }
    if (*kind != PictureKind::png) {
        return read_other(data, most_pixels, *kind, false);
    }
    if (const auto size = picture_size(data, most_pixels); !size) {
        return Unexpected<PictureError>{size.error()};
    }
    auto picture = decode_png(data);
    if (!picture) {
        return png_fault(picture.error());
    }
    return std::move(*picture);
}

}  // namespace openmoo2::formats
